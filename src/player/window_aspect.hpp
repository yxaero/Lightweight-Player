#pragma once

#include <algorithm>
#include <cmath>
#include <limits>
#include <windows.h>

namespace lp::ui {
constexpr double defaultWindowAspect = 16.0 / 9.0;
constexpr SIZE minimumWindowDip{360, 355};

// All dimensions are physical client pixels. WM_NCCALCSIZE gives the player the full window.
class WindowAspect {
    double x, y, lower, upper;
    SIZE display;
    LONG rasterHeight;

    SIZE pictureIn(SIZE box) const {
        if (display.cx <= 0 || display.cy <= 0 || rasterHeight <= 0)
            return box;
        // Match the pinned renderer's float scaling and integer truncation in aspect_calc_panscan.
        const auto pixels = [](LONG viewport, LONG from, LONG to) {
            const double result =
                static_cast<float>(viewport) / static_cast<float>(from) * static_cast<float>(to);
            return static_cast<LONG>(
                std::clamp(result, 1.0, static_cast<double>(std::numeric_limits<LONG>::max())));
        };
        const auto h = pixels(box.cx, display.cx, display.cy);
        if (h > box.cy || h < rasterHeight) {
            const auto w = pixels(box.cy, display.cy, display.cx);
            if (w <= box.cx)
                return {w, box.cy};
        }
        return {box.cx, std::min(h, box.cy)};
    }

    SIZE size(double scale) const {
        scale = std::clamp(scale, lower, upper);
        const SIZE box{std::max(1L, std::lround(x * scale)), std::max(1L, std::lround(y * scale))};
        // Removing a fractional row may let the renderer fit by height instead of width.
        // Fit that second dimension too, so its final viewport contains only picture pixels.
        return pictureIn(pictureIn(box));
    }

  public:
    WindowAspect(double ratio, SIZE minimum, SIZE work, SIZE display = {}, LONG rasterHeight = 0)
        : display(display), rasterHeight(rasterHeight) {
        if (!std::isfinite(ratio) || ratio <= 0)
            ratio = defaultWindowAspect;
        x = std::min(1.0, ratio);
        y = std::min(1.0, 1.0 / ratio);
        upper = std::min(std::max(1L, work.cx) / x, std::max(1L, work.cy) / y);
        lower = std::min(upper, std::max(minimum.cx / x, minimum.cy / y));
    }

    SIZE minimumSize() const { return size(lower); }

    // Retain the user's preferred picture area across source changes; cap it on this monitor.
    RECT centered(double area, RECT previous, RECT work) const {
        const auto [w, h] = size(std::sqrt(std::max(1.0, area) / (x * y)));
        const auto left =
            std::clamp(previous.left + (previous.right - previous.left - w) / 2, work.left, work.right - w);
        const auto top =
            std::clamp(previous.top + (previous.bottom - previous.top - h) / 2, work.top, work.bottom - h);
        return {left, top, left + w, top + h};
    }

    // Remove thin bars left by a resize the player did not make (another app, a restored placement).
    // The barred dimension shrinks to the picture when its bars are at most `tolerance` of that
    // dimension; larger mismatches are left as placed. The rectangle stays centered.
    RECT trim(RECT r, double tolerance) const {
        const LONG w = r.right - r.left, h = r.bottom - r.top;
        if (display.cx <= 0 || display.cy <= 0 || rasterHeight <= 0 || w <= 0 || h <= 0)
            return r;
        const auto picture = pictureIn(pictureIn({w, h}));
        const auto minimum = size(lower);
        if ((picture.cx == w && picture.cy == h) || picture.cx < minimum.cx || picture.cy < minimum.cy ||
            w - picture.cx > tolerance * w || h - picture.cy > tolerance * h)
            return r;
        const LONG left = r.left + (w - picture.cx) / 2, top = r.top + (h - picture.cy) / 2;
        return {left, top, left + picture.cx, top + picture.cy};
    }

    RECT drag(RECT r, WPARAM edge) const {
        const bool left = edge == WMSZ_LEFT || edge == WMSZ_TOPLEFT || edge == WMSZ_BOTTOMLEFT;
        const bool right = edge == WMSZ_RIGHT || edge == WMSZ_TOPRIGHT || edge == WMSZ_BOTTOMRIGHT;
        const bool top = edge == WMSZ_TOP || edge == WMSZ_TOPLEFT || edge == WMSZ_TOPRIGHT;
        const bool bottom = edge == WMSZ_BOTTOM || edge == WMSZ_BOTTOMLEFT || edge == WMSZ_BOTTOMRIGHT;
        const auto w = r.right - r.left, h = r.bottom - r.top;
        if (display.cx > 0 && display.cy > 0 && rasterHeight > 0) {
            const auto minimum = size(lower), maximum = size(upper);
            if (w >= minimum.cx && h >= minimum.cy && w <= maximum.cx && h <= maximum.cy) {
                const auto picture = pictureIn({w, h});
                if (picture.cx == w && picture.cy == h)
                    return r;
            }
        }
        // Project a corner drag onto the ratio line so horizontal and vertical motion both contribute.
        const double scale = !(top || bottom)   ? w / x
                             : !(left || right) ? h / y
                                                : (w * x + h * y) / (x * x + y * y);
        const auto fitted = size(scale);
        const LONG newLeft = left ? r.right - fitted.cx : right ? r.left : r.left + (w - fitted.cx) / 2;
        const LONG newTop = top ? r.bottom - fitted.cy : bottom ? r.top : r.top + (h - fitted.cy) / 2;
        return {newLeft, newTop, newLeft + fitted.cx, newTop + fitted.cy};
    }
};
} // namespace lp::ui
