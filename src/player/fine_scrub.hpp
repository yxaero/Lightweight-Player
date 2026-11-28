#pragma once

// Variable-rate timeline scrubbing: moving the pointer away from the rail while dragging slows the
// scrub, as on iOS. Near the rail the thumb follows the pointer exactly. Each slower band moves the
// position by a fraction of the horizontal motion, re-anchored when the rate changes so the thumb never
// jumps. Pure arithmetic; distances are in device-independent pixels.
#include <algorithm>
#include <cmath>

namespace lp::ui {

class FineScrub {
  public:
    static constexpr double bandDip = 56; // Vertical distance per rate band.

    // 1, 1/2, 1/4 or 1/8 for the vertical distance from the rail.
    static double rateFor(double distanceDip) {
        const double d = std::abs(distanceDip);
        return d < bandDip ? 1.0 : d < 2 * bandDip ? 0.5 : d < 3 * bandDip ? 0.25 : 0.125;
    }

    void begin(double fraction, double x) {
        value_ = std::clamp(fraction, 0.0, 1.0);
        anchorValue_ = value_;
        anchorX_ = x;
        rate_ = 1;
        relative_ = false;
    }

    // Returns the new position as a fraction of the rail. `absolute` is the fraction under the pointer.
    double move(double x, double absolute, double distanceDip, double railPixels) {
        const double rate = rateFor(distanceDip);
        if (rate != rate_) {
            // Continue from the current position at the new rate.
            anchorValue_ = value_;
            anchorX_ = x;
            rate_ = rate;
            relative_ = true;
        }
        if (!relative_)
            value_ = std::clamp(absolute, 0.0, 1.0);
        else if (railPixels > 0 && std::isfinite(x))
            value_ = std::clamp(anchorValue_ + (x - anchorX_) / railPixels * rate_, 0.0, 1.0);
        return value_;
    }

    double value() const { return value_; }
    double rate() const { return rate_; }

  private:
    double value_ = 0, anchorValue_ = 0, anchorX_ = 0, rate_ = 1;
    bool relative_ = false;
};

inline const wchar_t *scrubRateLabel(double rate) {
    return rate >= 1      ? L"Hi-speed scrubbing"
           : rate >= 0.5  ? L"Half-speed scrubbing"
           : rate >= 0.25 ? L"Quarter-speed scrubbing"
                          : L"Fine scrubbing";
}

} // namespace lp::ui
