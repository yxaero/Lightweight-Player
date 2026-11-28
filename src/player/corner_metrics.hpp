#pragma once

namespace lp::ui::corner {
// Logical pixels at 96 DPI. Convert only at the raster or HWND boundary.
inline constexpr int panel = 12;
inline constexpr int dock = panel;
inline constexpr int control = 9;
inline constexpr int button = 8;
inline constexpr int field = 6;
inline constexpr int compact = 6;
inline constexpr int row = 5;
inline constexpr int chip = 4;

constexpr float inset(float radius, float distance) { return radius > distance ? radius - distance : 0.0f; }
} // namespace lp::ui::corner
