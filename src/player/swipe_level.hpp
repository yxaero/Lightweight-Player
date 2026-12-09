#pragma once

#include "touch.hpp"

#include <algorithm>
#include <cmath>
#include <optional>

namespace lp::ui {

// One-finger vertical swipes over the picture: brightness on the left half, volume on the right.
enum class SwipeKind { Pending, Brightness, Volume, None };

// Decide once the finger leaves the drag rectangle. Vertical motion must clearly dominate, so a
// horizontal or diagonal drag never changes a level.
inline SwipeKind classifySwipe(TouchPoint start, TouchPoint now, double width, double dragX, double dragY) {
    const double dx = std::abs(now.x - start.x), dy = std::abs(now.y - start.y);
    if (dx < dragX && dy < dragY)
        return SwipeKind::Pending;
    if (dy < dx * 1.5)
        return SwipeKind::None;
    return start.x < width / 2 ? SwipeKind::Brightness : SwipeKind::Volume;
}

// Moving up by `travel` pixels raises the level from `base` by 100 points; moving down lowers it.
inline int swipeLevel(double base, double anchorY, double y, double travel) {
    const double value = base + (anchorY - y) / std::max(1.0, travel) * 100.0;
    return static_cast<int>(std::lround(std::clamp(value, 0.0, 100.0)));
}

enum class MouseDragAxis { Pending, Horizontal, Vertical };

// The press fixes the side and volume baseline. A delayed brightness result uses all the
// displacement since the press, including the final sample of a quick, already released drag.
class MouseDragLevel {
  public:
    MouseDragLevel() = default;
    MouseDragLevel(bool tryPanel, double volume) : panel_(tryPanel), volume_(volume) {}

    bool usesPanel() const { return panel_; }
    bool awaitingPanel() const { return panel_ && !brightness_; }
    void panelResult(std::optional<int> level) {
        brightness_ = level;
        panel_ = level.has_value();
    }
    std::optional<int> at(double startY, double y, double travel) const {
        if (awaitingPanel())
            return {};
        return swipeLevel(panel_ ? *brightness_ : volume_, startY, y, travel);
    }

  private:
    bool panel_{};
    double volume_{};
    std::optional<int> brightness_;
};

inline MouseDragAxis mouseDragAxis(double dx, double dy, double threshold) {
    if (std::max(std::abs(dx), std::abs(dy)) < threshold)
        return MouseDragAxis::Pending;
    return std::abs(dx) > std::abs(dy) ? MouseDragAxis::Horizontal : MouseDragAxis::Vertical;
}

// Media seconds per held second. The center is neutral and half a picture width reaches 64x.
inline double shuttleVelocity(double dx, double width, double deadZone) {
    const double distance = std::max(0.0, std::abs(dx) - deadZone);
    const double fraction = std::min(1.0, distance / std::max(1.0, width / 2 - deadZone));
    return std::copysign(64.0 * fraction * fraction, dx);
}

class WheelDetents {
  public:
    int take(int delta) {
        // A full notch the other way starts fresh, so a leftover partial scroll cannot swallow it. Small
        // opposite deltas (touchpad jitter) still net out against the remainder.
        if (std::abs(delta) >= 120 && ((delta > 0 && remainder_ < 0) || (delta < 0 && remainder_ > 0)))
            remainder_ = 0;
        remainder_ += delta;
        const int whole = remainder_ / 120;
        remainder_ %= 120;
        return whole;
    }

  private:
    int remainder_{};
};

} // namespace lp::ui
