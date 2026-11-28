#include "thumbnail_service.hpp"
#include "thumbnail_proxy.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <list>
#include <mutex>
#include <thread>
#include <utility>
#include <windows.h>

namespace lp {
namespace {
constexpr size_t maxCacheBytes = 16 * 1024 * 1024, maxCacheEntries = 64;
struct Work {
    uint64_t id;
    ThumbnailSource source;
    int64_t key; // Bin start in milliseconds. Independent of the bin width that produced it.
    double seconds;
};
struct Cached {
    int64_t key;
    ThumbnailResult result;
};
} // namespace

struct ThumbnailService::Impl {
    explicit Impl(std::function<void()> notify) : notify(std::move(notify)) {}
    ~Impl() {
        if (cancelEvent)
            CloseHandle(cancelEvent);
    }
    std::function<void()> notify;
    std::mutex mutex;
    std::condition_variable wake;
    std::atomic<uint64_t> generation{};
    std::optional<Work> pending;
    std::optional<int64_t> requestedKey;
    std::optional<ThumbnailResult> ready;
    ThumbnailSource current;
    std::list<Cached> cache;
    size_t cacheBytes{};
    // The proxy decision depends only on the source. It is reused while the pointer stays on the
    // rail and dropped when the preview is dismissed, so verified files are only pinned while in use.
    std::optional<ThumbnailProxyChoice> proxyChoice;
    bool releaseRuntime{};
    bool closing{}, workerAvailable{};
    HANDLE worker{};
    // Manual-reset. Signaled by every invalidation so the decoder wakes immediately.
    HANDLE cancelEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);

    void invalidate() {
        ++generation;
        if (cancelEvent)
            SetEvent(cancelEvent);
        if (worker)
            CancelSynchronousIo(worker);
        requestedKey.reset();
        pending.reset();
        ready.reset();
        wake.notify_one();
    }
    void clear() {
        cache.clear();
        cacheBytes = 0;
        current = {};
        proxyChoice.reset();
        releaseRuntime = true;
    }
    void run() noexcept {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        {
            std::lock_guard lock(mutex);
            DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &worker, 0, FALSE,
                            DUPLICATE_SAME_ACCESS);
        }
        // Allocation failure inside the loop body is contained per request. Only an exception from
        // the decoder's construction or the lock itself could leave this frame, which ends the worker.
        try {
            ThumbnailDecoder decoder;
            for (;;) {
                std::unique_lock lock(mutex);
                if (releaseRuntime && !pending) {
                    releaseRuntime = false;
                    decoder.releaseRuntime();
                }
                wake.wait(lock, [&] { return closing || pending.has_value() || releaseRuntime; });
                if (closing) {
                    if (worker)
                        CloseHandle(std::exchange(worker, nullptr));
                    return;
                }
                if (!pending)
                    continue;
                const auto id = pending->id;
                if (wake.wait_for(lock, std::chrono::milliseconds(35),
                                  [&] { return closing || generation.load() != id; }))
                    continue;
                auto work = std::move(*pending);
                pending.reset();
                // Still current under the lock: any later invalidation sets the event again.
                if (cancelEvent)
                    ResetEvent(cancelEvent);
                auto cachedChoice = work.source == current ? proxyChoice : std::nullopt;
                // A source change re-acquires the verified runtime instead of keeping an old image locked.
                const bool refreshRuntime = std::exchange(releaseRuntime, false);
                lock.unlock();
                if (refreshRuntime)
                    decoder.releaseRuntime();
                const auto cancelled = [&] { return generation.load() != id; };
                ThumbnailResult result{id, work.seconds, {}, false};
                try {
                    auto load = [&](const ThumbnailSource &s) {
                        auto pixels = decoder.decode(s.path, work.seconds, s.videoTrack, s.width, s.height,
                                                     s.gamma, cancelled, cancelEvent);
                        result.retryable = !pixels && !cancelled() && decoder.retryable();
                        if (pixels && pixels->width && pixels->width <= 320 && pixels->height &&
                            pixels->height <= 320 &&
                            pixels->bgra.size() == size_t(pixels->width) * pixels->height * 4)
                            result.image = std::make_shared<ThumbnailPixels>(std::move(*pixels));
                    };
                    if (!cachedChoice) {
                        auto choice = findThumbnailProxy(work.source, cancelled);
                        // A cancelled search can return an incomplete rejection. Never remember it.
                        if (!cancelled()) {
                            std::lock_guard store(mutex);
                            if (!closing && work.source == current)
                                proxyChoice = choice;
                        }
                        cachedChoice = std::move(choice);
                    }
                    const auto &choice = *cachedChoice;
                    result.route = choice.route;
                    if (choice.match && !cancelled()) {
                        load(choice.match->source);
                        result.proxy = static_cast<bool>(result.image);
                        if (!result.proxy)
                            result.route = ThumbnailPreviewRoute::OriginalAfterProxyRejection;
                    }
                    if (!result.image && result.route != ThumbnailPreviewRoute::UnsupportedSourceColor &&
                        !cancelled())
                        load(work.source);
                } catch (const std::exception &) {
                    // The original playback session is independent. A failed preview retains the target
                    // clock.
                    result.image.reset();
                    result.retryable = false;
                }
                cachedChoice.reset();
                lock.lock();
                if (closing || generation.load() != id)
                    continue;
                requestedKey.reset();
                try {
                    if (result.image) {
                        cache.push_front({work.key, result});
                        cacheBytes += result.image->bgra.size();
                        while (cacheBytes > maxCacheBytes || cache.size() > maxCacheEntries) {
                            cacheBytes -= cache.back().result.image->bgra.size();
                            cache.pop_back();
                        }
                    }
                    ready = std::move(result);
                } catch (const std::exception &) {
                    ready = ThumbnailResult{id, work.seconds, {}, false};
                }
                notify();
            }
        } catch (...) {
            // Leave the service usable for time-only previews. Requests no longer reach a worker.
            try {
                std::lock_guard lock(mutex);
                workerAvailable = false;
                pending.reset();
                requestedKey.reset();
                if (worker)
                    CloseHandle(std::exchange(worker, nullptr));
                // Answer the newest request with a final empty result so the card falls back to the target
                // time instead of waiting for a picture that will never arrive.
                if (!closing) {
                    ready = ThumbnailResult{generation.load(), 0.0, {}, false};
                    notify();
                }
            } catch (...) {
            }
        }
    }
};

ThumbnailService::ThumbnailService(std::function<void()> notify)
    : impl_(std::make_shared<Impl>(std::move(notify))) {
    try {
        // The worker owns its cancellation state until any outstanding Windows I/O returns.
        std::thread([s = impl_] { s->run(); }).detach();
        impl_->workerAvailable = true;
    } catch (const std::system_error &) {
        // A failed worker start leaves time-only previews available.
    }
}
ThumbnailService::~ThumbnailService() {
    std::lock_guard lock(impl_->mutex);
    impl_->closing = true;
    impl_->invalidate();
    impl_->clear();
}
uint64_t ThumbnailService::request(const ThumbnailSource &source, double seconds, double duration,
                                   double binSeconds) {
    auto &s = *impl_;
    std::lock_guard lock(s.mutex);
    if (source != s.current) {
        s.invalidate();
        s.clear();
        s.current = source;
    }
    if (source.path.empty() || !std::isfinite(seconds) || !std::isfinite(duration) || duration <= 0 ||
        duration > 1.0e10 || !s.workerAvailable) {
        s.invalidate();
        s.ready = ThumbnailResult{s.generation.load(), 0, {}, false};
        s.notify();
        return s.generation.load();
    }
    // Never finer than the original quarter second; a caller may coarsen it to the rail's resolution.
    const double width = std::isfinite(binSeconds)
                             ? std::clamp(binSeconds, defaultThumbnailBinSeconds, 3600.0)
                             : defaultThumbnailBinSeconds;
    // At the right endpoint choose a bucket inside the source. The UI labels the exact pointer time.
    const auto target = std::clamp(seconds, 0.0, std::nextafter(duration, 0.0));
    const auto start = std::floor(target / width) * width;
    const auto key = static_cast<int64_t>(std::llround(start * 1000.0));
    if (s.requestedKey == key)
        return s.generation.load();
    s.invalidate();
    const auto id = s.generation.load();
    auto hit =
        std::find_if(s.cache.begin(), s.cache.end(), [key](const Cached &entry) { return entry.key == key; });
    if (hit != s.cache.end()) {
        s.ready = hit->result;
        s.ready->id = id;
        s.cache.splice(s.cache.begin(), s.cache, hit);
        s.notify();
    } else {
        s.pending.emplace(Work{id, source, key, static_cast<double>(key) / 1000.0});
        s.requestedKey = key;
        s.wake.notify_one();
    }
    return id;
}
void ThumbnailService::cancel() {
    std::lock_guard lock(impl_->mutex);
    impl_->invalidate();
    // Dismissing the preview releases pinned proxy files. Returning re-verifies once.
    impl_->proxyChoice.reset();
}
void ThumbnailService::reset() {
    std::lock_guard lock(impl_->mutex);
    impl_->invalidate();
    impl_->clear();
    impl_->wake.notify_one();
}
std::optional<ThumbnailResult> ThumbnailService::take() {
    std::lock_guard lock(impl_->mutex);
    return std::exchange(impl_->ready, std::nullopt);
}
} // namespace lp
