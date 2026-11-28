#include "player/playback_rate.hpp"

#include <array>
#include <iostream>

int main() {
    using lp::RateCommand;
    int failures = 0;
    const auto check = [&](bool pass, const char *message) {
        if (!pass) {
            std::cerr << message << '\n';
            ++failures;
        }
    };
    lp::PlaybackRate rate;
    for (int tenth = 1; tenth <= 80; ++tenth) {
        const auto up = rate.apply(RateCommand::Faster, tenth / 10., true);
        const auto down = rate.apply(RateCommand::Slower, tenth / 10., false);
        check(up.speed == std::min(tenth + 1, 80) / 10. && !up.paused && !up.seekBack,
              "ten percentage points faster, clamped to 8x");
        check(down.speed == std::max((tenth - 1) / 10., .05) && !down.paused && !down.seekBack,
              "ten percentage points slower, clamped to .05x");
    }
    check(rate.apply(RateCommand::Slower, .05, false).speed == .05, "clamp at minimum");
    check(rate.apply(RateCommand::Faster, .05, false).speed == .1, "leave minimum");
    check(rate.apply(RateCommand::Faster, 1.32, false).speed == 1.4, "step up from custom rate");
    check(rate.apply(RateCommand::Slower, 1.32, false).speed == 1.3, "step down from custom rate");
    const auto reset = rate.apply(RateCommand::Reset, 3.0, true);
    check(reset.speed == 1.0 && !reset.paused && !reset.seekBack, "reset changes only rate");

    auto step = rate.apply(RateCommand::ShuttleForward, 0.4, true);
    check(step.speed == 1.0 && step.paused == false, "paused L starts at one");
    for (double target : {2., 4., 8., 8.}) {
        step = rate.apply(RateCommand::ShuttleForward, step.speed.value_or(0), false);
        check(step.speed == target && step.paused == false, "L advances through shuttle steps");
    }
    for (double target : {4., 2., 1.}) {
        step = rate.apply(RateCommand::ShuttleReverse, step.speed.value_or(0), false);
        check(step.speed == target && !step.paused && !step.seekBack, "J slows forward shuttle");
    }
    const auto stop = rate.apply(RateCommand::ShuttleStop, 1.0, false);
    check(stop.speed == 0.4 && stop.paused == true, "K restores rate from before first L");
    check(!rate.apply(RateCommand::ShuttleStop, .4, true).speed, "subsequent K retains rate");
    const auto reverse = rate.apply(RateCommand::ShuttleReverse, 1.0, false);
    check(!reverse.speed && !reverse.paused && reverse.seekBack && reverse.notifyReverse,
          "unsupported reverse preserves rate and pause, requests fine seek and first notice");
    const auto repeated = rate.apply(RateCommand::ShuttleReverse, 4.0, true);
    check(repeated.seekBack && !repeated.notifyReverse, "paused J fine seeks with no repeat notice");
    rate.apply(RateCommand::ShuttleForward, 1.75, true);
    rate.apply(RateCommand::Reset, 1.0, false);
    check(!rate.apply(RateCommand::ShuttleStop, 1.0, false).speed, "manual change clears restore point");

    lp::PlaybackRate replacement;
    check(!replacement.apply(RateCommand::ShuttleStop, 1.0, true).speed, "fresh source has no prior shuttle");
    check(replacement.apply(RateCommand::ShuttleReverse, 1.0, false).notifyReverse,
          "fresh source has own notice");
    return failures ? 1 : 0;
}
