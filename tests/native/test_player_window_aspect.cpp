#include "player/window_aspect.hpp"

#include <array>
#include <cmath>
#include <iostream>
#include <limits>

namespace {
LONG width(RECT r) { return r.right - r.left; }
LONG height(RECT r) { return r.bottom - r.top; }
bool same(RECT a, RECT b) {
    return a.left == b.left && a.right == b.right && a.top == b.top && a.bottom == b.bottom;
}
bool inside(RECT r, RECT bounds) {
    return width(r) > 0 && height(r) > 0 && r.left >= bounds.left && r.right <= bounds.right &&
           r.top >= bounds.top && r.bottom <= bounds.bottom;
}
bool aspectMatches(RECT r, double ratio) {
    return ratio >= 1 ? std::abs(height(r) - width(r) / ratio) <= 1
                      : std::abs(width(r) - height(r) * ratio) <= 1;
}
// In the pinned renderer's default fit, a full-width destination can lose its
// last row; the height-fit branch can instead lose its last column. Use the
// renderer's actual float precision, independently of the window size solver.
bool fillsClient(RECT r, SIZE display, int rasterHeight) {
    const auto w = width(r), h = height(r);
    const auto heightFromWidth = static_cast<LONG>(static_cast<float>(w) / display.cx * display.cy);
    const auto widthFromHeight = static_cast<LONG>(static_cast<float>(h) / display.cy * display.cx);
    if ((heightFromWidth > h || heightFromWidth < rasterHeight) && widthFromHeight <= w)
        return widthFromHeight == w;
    return heightFromWidth == h;
}
} // namespace

int main() {
    using lp::ui::WindowAspect;
    int failures = 0;
    const auto check = [&](bool value, const char *name) {
        if (!value) {
            ++failures;
            std::cerr << name << '\n';
        }
    };
    constexpr RECT work{-1920, -900, 0, 180}, frame{-1360, -620, -720, -260};
    constexpr SIZE small{160, 90}, screen{1920, 1080};
    constexpr double wide = 16.0 / 9.0, portrait = 9.0 / 16.0;
    const WindowAspect landscape(wide, small, screen), vertical(portrait, small, screen);
    struct Drag {
        WPARAM edge;
        int x, y;
    };
    constexpr std::array directions{Drag{WMSZ_LEFT, -1, 0},       Drag{WMSZ_RIGHT, 1, 0},
                                    Drag{WMSZ_TOP, 0, -1},        Drag{WMSZ_BOTTOM, 0, 1},
                                    Drag{WMSZ_TOPLEFT, -1, -1},   Drag{WMSZ_TOPRIGHT, 1, -1},
                                    Drag{WMSZ_BOTTOMLEFT, -1, 1}, Drag{WMSZ_BOTTOMRIGHT, 1, 1}};
    for (const auto &d : directions) {
        for (const int amount : {37, -37}) {
            RECT proposed = frame;
            (d.x < 0 ? proposed.left : proposed.right) += d.x * amount;
            (d.y < 0 ? proposed.top : proposed.bottom) += d.y * (amount / 2);
            const auto result = landscape.drag(proposed, d.edge);
            check(aspectMatches(result, wide), "resized shape follows video");
            check((width(result) - width(frame)) * amount > 0 &&
                      (height(result) - height(frame)) * amount > 0,
                  "requested shrink and enlargement both change the size");
            check(d.x == 0 || (d.x < 0 ? result.right == frame.right : result.left == frame.left),
                  "horizontal anchor remains fixed");
            check(d.y == 0 || (d.y < 0 ? result.bottom == frame.bottom : result.top == frame.top),
                  "vertical anchor remains fixed");
            auto repeat = result;
            for (int i = 0; i < 64; ++i)
                repeat = landscape.drag(repeat, d.edge);
            check(same(result, repeat), "repeated native proposals do not move settled edges");
        }
    }
    // With opposite-sign diagonal changes, the resulting point must stay between the
    // two single-axis solutions along the permitted aspect line.
    const RECT diagonal{frame.left, frame.top, frame.right + 180, frame.bottom - 40};
    const auto mixed = landscape.drag(diagonal, WMSZ_BOTTOMRIGHT);
    check(aspectMatches(mixed, wide) && height(mixed) > height(diagonal) && width(mixed) < width(diagonal) &&
              mixed.left == frame.left && mixed.top == frame.top,
          "a mixed-axis corner drag respects both axes and its fixed corner");

    constexpr double area = 640.0 * 360.0;
    const auto tall = vertical.centered(area, frame, work);
    check(width(tall) == 360 && height(tall) == 640 && inside(tall, work), "portrait retains picture area");
    check(same(landscape.centered(area, tall, work), frame), "source round trip restores preferred size");
    constexpr RECT outside{80, 200, 720, 560};
    const auto clamped = vertical.centered(area, outside, work);
    check(inside(clamped, work) && clamped.right == work.right && clamped.bottom == work.bottom,
          "automatic positioning respects negative work-area origins and far edges");
    constexpr RECT tiny{-255, 8, -95, 97};
    const WindowAspect constrained(4.0 / 3.0, {600, 355}, {width(tiny), height(tiny)});
    const auto fit = constrained.centered(area, frame, tiny);
    const auto minimum = constrained.minimumSize();
    check(inside(fit, tiny) && aspectMatches(fit, 4.0 / 3.0) && minimum.cx == width(fit) &&
              minimum.cy == height(fit),
          "minimum yields to a smaller monitor without changing the ratio");
    constexpr RECT ample{-2400, 0, 1440, 2160};
    for (const int dpi : {96, 120, 144, 192}) {
        const double scale = dpi / 96.0;
        const WindowAspect scaled(wide, {360 * dpi / 96, 202 * dpi / 96}, {width(ample), height(ample)});
        const auto result = scaled.centered(960.0 * 540.0 * scale * scale, frame, ample);
        check(width(result) == std::lround(960 * scale) && height(result) == std::lround(540 * scale) &&
                  inside(result, ample),
              "preferred device-independent area maps to monitor pixels");
    }
    const double inf = std::numeric_limits<double>::infinity();
    for (const double invalid : {0.0, -2.0, inf, -inf, std::numeric_limits<double>::quiet_NaN()})
        check(same(WindowAspect(invalid, small, screen).centered(area, frame, work), frame),
              "unusable ratio falls back to 16:9");
    for (const double extreme :
         {std::numeric_limits<double>::denorm_min(), std::numeric_limits<double>::max()}) {
        const auto result = WindowAspect(extreme, small, screen).centered(inf, frame, work);
        check(inside(result, work) && (extreme < 1 ? width(result) == 1 : height(result) == 1),
              "extreme finite metadata stays representable in the available work area");
    }

    struct EdgeFixture {
        SIZE display;
        int rasterHeight;
        LONG w, h;
    };
    constexpr std::array borderCases{
        EdgeFixture{{240, 320}, 360, 1091, 1455}, EdgeFixture{{1080, 1440}, 1620, 523, 697},
        EdgeFixture{{384, 216}, 216, 883, 497}, EdgeFixture{{1920, 1080}, 1080, 877, 493}};
    for (const auto &sample : borderCases) {
        const RECT proposed{-1200, -1600, -1200 + sample.w, -1600 + sample.h};
        const double ratio = static_cast<double>(sample.display.cx) / sample.display.cy;
        const auto pictureArea = static_cast<double>(sample.w) * sample.h;
        const WindowAspect window(ratio, {1, 1}, {1920, 1900}, sample.display, sample.rasterHeight);
        check(!fillsClient(proposed, sample.display, sample.rasterHeight),
              "fixture really loses a row or column at the naive rounded size");
        for (const auto &d : directions) {
            const auto result = window.drag(proposed, d.edge);
            check(fillsClient(result, sample.display, sample.rasterHeight),
                  "renderer covers every client pixel");
            check(aspectMatches(result, ratio) && std::abs(width(result) - sample.w) <= 2 &&
                      std::abs(height(result) - sample.h) <= 2,
                  "one missing outside row or column causes only a local geometry adjustment");
            check((!d.x || (d.x < 0 ? result.right == proposed.right : result.left == proposed.left)) &&
                      (!d.y || (d.y < 0 ? result.bottom == proposed.bottom : result.top == proposed.top)),
                  "outer-edge adjustment preserves opposite drag anchors");
            auto again = result;
            for (int i = 0; i < 64; ++i)
                again = window.drag(again, d.edge);
            if (!same(result, again))
                std::cerr << "Drag edge " << d.edge << " changed from " << width(result) << 'x'
                          << height(result) << " to " << width(again) << 'x' << height(again)
                          << " without input\n";
            check(same(result, again), "renderer-aware drags do not accumulate changes at rest");
        }
        // Constrain both axes to the exact old bezel-producing dimensions.
        // The solution must stay within this work area, even when its same-size
        // or outward-rounded neighbor would be a better fit to the source.
        const WindowAspect bounded(ratio, {1, 1}, {sample.w, sample.h}, sample.display, sample.rasterHeight);
        const auto limit = bounded.centered(pictureArea * 4, proposed, proposed);
        check(inside(limit, proposed) && fillsClient(limit, sample.display, sample.rasterHeight) &&
                  std::abs(width(limit) - sample.w) <= 3 && std::abs(height(limit) - sample.h) <= 3,
              "outer-edge fill respects an odd-sized negative-origin monitor work area");
    }

    // Thin bars after a resize the player did not make: the measured 1880x1065 case for a 1920x1080 picture.
    const WindowAspect hd(wide, small, {2560, 1600}, {1920, 1080}, 1080);
    const RECT thin{100, 50, 1980, 1115};
    const auto trimmed = hd.trim(thin, 0.05);
    // The renderer fits 1880x1057 by height and would lose a column, so one column may go too.
    check(width(trimmed) >= 1879 && width(trimmed) <= 1880 && height(trimmed) < 1065 &&
              height(trimmed) >= 1057 && fillsClient(trimmed, {1920, 1080}, 1080),
          "thin horizontal bars are trimmed to a filled client");
    check(trimmed.top - thin.top == thin.bottom - trimmed.bottom ||
              trimmed.top - thin.top + 1 == thin.bottom - trimmed.bottom,
          "trim keeps the window centered");
    check(same(hd.trim(trimmed, 0.05), trimmed), "a trimmed window is stable");
    const RECT side{0, 0, 1900, 1057};
    const auto narrowed = hd.trim(side, 0.05);
    check(width(narrowed) < 1900 && height(narrowed) == 1057 && fillsClient(narrowed, {1920, 1080}, 1080),
          "thin vertical bars are trimmed");
    const RECT wideBars{0, 0, 1600, 1065}; // About 15% bars: an intentional placement stays.
    check(same(hd.trim(wideBars, 0.05), wideBars), "large mismatches are left as placed");
    check(same(WindowAspect(wide, small, screen).trim(thin, 0.05), thin), "no picture geometry, no trim");
    const WindowAspect large(wide, {1900, 1070}, {2560, 1600}, {1920, 1080}, 1080);
    check(same(large.trim(thin, 0.05), thin), "trim never goes below the minimum size");
    return failures ? 1 : 0;
}
