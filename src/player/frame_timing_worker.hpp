#pragma once

#include "mp4_frame_times.hpp"
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <windows.h>

namespace lp {
// Only the newest open source can publish a timestamp table. Reading media headers never
// holds the command worker or the GUI. The detached worker owns its last read until it exits.
class FrameTimingWorker {
    struct State {
        std::mutex mutex;
        std::condition_variable wake;
        std::atomic<uint64_t> revision{};
        bool closed{};
        uint64_t finished{};
        HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        std::optional<Mp4FrameSource> pending;
        std::shared_ptr<const Mp4FrameTimes> result;
        ~State() {
            if (ready)
                CloseHandle(ready);
        }

        void run() {
            for (;;) {
                std::unique_lock lock(mutex);
                wake.wait(lock, [&] { return closed || pending.has_value(); });
                if (closed)
                    return;
                const auto id = revision.load();
                auto source = std::move(*pending);
                pending.reset();
                lock.unlock();
                std::shared_ptr<const Mp4FrameTimes> table;
                try {
                    auto parsed = Mp4FrameTimes::load(source, [&] { return revision.load() != id; });
                    if (parsed)
                        table = std::make_shared<Mp4FrameTimes>(std::move(*parsed));
                } catch (const std::exception &) {
                    // An unreadable or unsupported timing table leaves the marker unavailable.
                }
                lock.lock();
                if (id == revision.load()) {
                    result = std::move(table);
                    finished = id;
                    if (ready)
                        SetEvent(ready);
                }
            }
        }
    };
    std::shared_ptr<State> state_ = std::make_shared<State>();

  public:
    FrameTimingWorker() {
        try {
            std::thread([s = state_] { s->run(); }).detach();
        } catch (const std::system_error &) {
            state_->closed = true;
        }
    }
    ~FrameTimingWorker() {
        std::lock_guard lock(state_->mutex);
        state_->closed = true;
        ++state_->revision;
        state_->pending.reset();
        state_->wake.notify_one();
    }
    uint64_t inspect(std::optional<Mp4FrameSource> source) {
        std::lock_guard lock(state_->mutex);
        const auto id = ++state_->revision;
        state_->result.reset();
        if (!state_->closed && source)
            state_->pending = std::move(source);
        else {
            state_->pending.reset();
            state_->finished = id;
            if (state_->ready)
                SetEvent(state_->ready);
        }
        state_->wake.notify_one();
        return id;
    }
    std::shared_ptr<const Mp4FrameTimes> get(uint64_t id) const {
        std::lock_guard lock(state_->mutex);
        return state_->revision == id ? state_->result : nullptr;
    }
    HANDLE event() const { return state_->ready; }
    bool done(uint64_t id) const {
        std::lock_guard lock(state_->mutex);
        return state_->finished == id;
    }
};
} // namespace lp
