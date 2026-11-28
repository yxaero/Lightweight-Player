#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>
#include <optional>

namespace lp {

enum class RateCommand { Slower, Faster, Reset, ShuttleForward, ShuttleStop, ShuttleReverse };

struct RateChange {
    std::optional<double> speed;
    std::optional<bool> paused;
    bool seekBack = false;
    bool notifyReverse = false;
};

class PlaybackRate {
  public:
    RateChange apply(RateCommand command, double speed, bool paused) {
        static constexpr auto speeds = [] {
            std::array<double, 81> values{};
            values[0] = 0.05;
            for (size_t tenth = 1; tenth < values.size(); ++tenth)
                values[tenth] = static_cast<double>(tenth) / 10;
            return values;
        }();
        constexpr std::array shuttle{1.0, 2.0, 4.0, 8.0};
        RateChange change{};
        switch (command) {
        case RateCommand::Faster:
        case RateCommand::Slower:
        case RateCommand::Reset:
            beforeShuttle_.reset();
            change.speed =
                command == RateCommand::Reset ? 1.0 : step(speeds, speed, command == RateCommand::Faster);
            break;
        case RateCommand::ShuttleForward:
            if (!beforeShuttle_)
                beforeShuttle_ = speed;
            change.speed = paused ? 1.0 : step(shuttle, speed, true);
            change.paused = false;
            break;
        case RateCommand::ShuttleStop:
            change.speed = beforeShuttle_;
            beforeShuttle_.reset();
            change.paused = true;
            break;
        case RateCommand::ShuttleReverse:
            if (!paused && speed > 1.0) {
                if (!beforeShuttle_)
                    beforeShuttle_ = speed;
                change.speed = step(shuttle, speed, false);
            } else {
                change.seekBack = true;
                change.notifyReverse = !reverseNoticeShown_;
                reverseNoticeShown_ = true;
            }
            break;
        }
        return change;
    }

  private:
    template <std::size_t N> static double step(const std::array<double, N> &ladder, double speed, bool up) {
        if (up) {
            const auto next = std::upper_bound(ladder.begin(), ladder.end(), speed);
            return next == ladder.end() ? ladder.back() : *next;
        }
        const auto next = std::lower_bound(ladder.begin(), ladder.end(), speed);
        return next == ladder.begin() ? ladder.front() : *std::prev(next);
    }

    std::optional<double> beforeShuttle_;
    bool reverseNoticeShown_ = false;
};

} // namespace lp
