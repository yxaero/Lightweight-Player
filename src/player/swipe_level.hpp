#pragma once

#include "touch.hpp"

#include <algorithm>
#include <cmath>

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

} // namespace lp::ui
