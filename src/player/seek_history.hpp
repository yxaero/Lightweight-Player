#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace lp {
enum class SeekHistoryAction { Record, Undo, Redo };

// One instance belongs to one playback session. Only the result of the matching,
// completed engine seek advances its cursor. Ordinary playback never writes here.
class SeekHistory {
  public:
    static constexpr size_t capacity = 32;

    std::optional<double> target(bool redo) const {
        if (redo && applied_ < size_)
            return entry(applied_).after;
        if (!redo && applied_ > 0)
            return entry(applied_ - 1).before;
        return {};
    }

    void begin(int request, SeekHistoryAction action, double from, std::uint64_t gesture = 0) {
        pending_.reset();
        if (request < 0 || !std::isfinite(from) || from < 0 ||
            (action != SeekHistoryAction::Record && !target(action == SeekHistoryAction::Redo)))
            return;
        pending_ = Pending{request, action, from, gesture};
    }

    void cancel() { pending_.reset(); }

    void complete(int request, double arrived) {
        if (!pending_ || pending_->request != request)
            return;
        const auto move = *pending_;
        pending_.reset();
        if (!std::isfinite(arrived) || arrived < 0 || std::abs(arrived - move.from) < 0.000001)
            return;
        if (move.action == SeekHistoryAction::Undo) {
            --applied_;
        } else if (move.action == SeekHistoryAction::Redo) {
            ++applied_;
        } else {
            // Repeated seeks while one mouse button is held are a single undoable navigation.
            if (move.gesture && applied_ && applied_ == size_) {
                auto &last = jumps_[(first_ + applied_ - 1) % capacity];
                if (last.gesture == move.gesture) {
                    last.after = arrived;
                    if (std::abs(arrived - last.before) < 0.000001)
                        size_ = --applied_;
                    return;
                }
            }
            // A new committed seek drops the redo branch. A full history drops its oldest jump.
            if (applied_ == capacity) {
                first_ = (first_ + 1) % capacity;
                --applied_;
            }
            jumps_[(first_ + applied_) % capacity] = {move.from, arrived, move.gesture};
            size_ = ++applied_;
        }
    }

  private:
    struct Jump {
        double before, after;
        std::uint64_t gesture;
    };
    struct Pending {
        int request;
        SeekHistoryAction action;
        double from;
        std::uint64_t gesture;
    };
    const Jump &entry(size_t index) const { return jumps_[(first_ + index) % capacity]; }
    std::array<Jump, capacity> jumps_{};
    size_t first_{}, size_{}, applied_{};
    std::optional<Pending> pending_;
};
} // namespace lp
