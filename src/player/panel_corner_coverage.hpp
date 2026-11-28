#pragma once

namespace lp::ui::theme::detail {
// Coordinates are reflected into the top-left radius square. Keep every completely covered pixel
// in the actual control HWND. Only the thin set of pixels crossed by the curve needs compositing.
constexpr bool solidCornerPixel(int radius, int x, int y) {
    const int dx = radius - x, dy = radius - y;
    return dx * dx + dy * dy <= radius * radius;
}

constexpr unsigned fringeAlpha(int radius, int x, int y) {
    if (solidCornerPixel(radius, x, y))
        return 0;
    const int nearX = radius - x - 1, nearY = radius - y - 1;
    if (nearX * nearX + nearY * nearY >= radius * radius)
        return 0;
    // An 8-by-8 lattice of subpixel centers, expressed in sixteenths of a physical pixel.
    const int edge = 16 * radius;
    unsigned samples = 0;
    for (int row = 0; row < 8; ++row) {
        const int dy = edge - (16 * y + 2 * row + 1);
        for (int col = 0; col < 8; ++col) {
            const int dx = edge - (16 * x + 2 * col + 1);
            samples += dx * dx + dy * dy <= edge * edge;
        }
    }
    return (255 * samples + 32) / 64;
}
} // namespace lp::ui::theme::detail
