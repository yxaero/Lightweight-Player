#include "player/chrome.hpp"
#include "player/corner_metrics.hpp"

#include <objidl.h>

#include <gdiplus.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <vector>

namespace {
using namespace lp::ui;

struct Plane {
    int width, height;
    std::vector<BYTE> bytes;

    Plane(int w, int h) : width(w), height(h), bytes(static_cast<size_t>(w) * h * 4) {}
    void render(Layer layer, UINT dpi, const View &view) {
        if (!paintAlpha(bytes.data(), layer, width, height, dpi, view))
            throw std::runtime_error("Could not render the production plane.");
    }
    const BYTE *pixel(int x, int y) const { return bytes.data() + (y * width + x) * 4; }
};

// Compare the four silhouettes with an analytic quarter-circle. Independently require
// transparent, fully opaque and blended samples in every quadrant of the actual compositor input.
void checkCorners(const Plane &plane, RECT box, float radius) {
    const int side = static_cast<int>(std::ceil(radius));
    if (box.right - box.left < side * 2 || box.bottom - box.top < side * 2)
        throw std::runtime_error("Invalid test surface.");
    for (int corner = 0; corner < 4; ++corner) {
        int blended = 0, clear = 0, opaque = 0;
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x) {
                const auto *p = plane.pixel(corner & 1 ? box.right - 1 - x : box.left + x,
                                            corner & 2 ? box.bottom - 1 - y : box.top + y);
                const int alpha = p[3];
                const float distance = std::hypot(radius - x - .5f, radius - y - .5f) - radius;
                // The native hit rectangles are rounded to whole physical pixels. Allow that snap
                // plus the rasterizer's edge sample, while rejecting shadows, clipped arcs and halos.
                if ((distance > 1.5f && alpha > 4) || (distance < -1.5f && alpha < 251) ||
                    std::max({p[0], p[1], p[2]}) > alpha) {
                    std::fprintf(stderr, "corner %d, sample %d,%d, distance %.2f, alpha %d\n", corner, x, y,
                                 distance, alpha);
                    throw std::runtime_error("Incorrect edge coverage or premultiplication.");
                }
                clear += alpha == 0;
                opaque += alpha == 255;
                blended += alpha > 0 && alpha < 255;
            }
        if (!clear || !opaque || blended < 3)
            throw std::runtime_error("A corner lost its smooth transparent transition.");
    }
}

void checkFocus(const Plane &base, Layer layer, UINT dpi, View view, Action action) {
    RECT target = bounds(action, layer, base.width, base.height, dpi, view);
    if (IsRectEmpty(&target))
        throw std::runtime_error("Missing keyboard target.");
    Plane focused(base.width, base.height);
    view.focus = action;
    focused.render(layer, dpi, view);
    unsigned changed = 0;
    for (int y = 0; y < base.height; ++y)
        for (int x = 0; x < base.width; ++x) {
            const auto *p = base.pixel(x, y);
            if (std::equal(p, p + 4, focused.pixel(x, y)))
                continue;
            if (!PtInRect(&target, {x, y}))
                throw std::runtime_error("Focus ink crossed its native hit target.");
            ++changed;
        }
    if (changed < 8)
        throw std::runtime_error("Missing keyboard focus ink.");
}

void exercise(UINT dpi, bool touch) {
    View view;
    view.touch = touch;
    view.hasMedia = view.hasVideo = view.seekable = true;
    view.duration = 30;
    view.position = 12;
    view.title = L"Generated video";
    view.rate = L"1.5\u00d7";
    view.decoderLabel = L"S/W \u00b7 H.264 High 4:2:2";
    const int width = MulDiv(651, dpi, 96) + 1, height = MulDiv(367, dpi, 96);
    for (const auto layer : {Layer::Transport, Layer::Title, Layer::RateBadge, Layer::Canvas}) {
        if (layer == Layer::Canvas)
            view.hasMedia = view.hasVideo = false;
        const RECT rect = band(layer, width, height, dpi, view);
        Plane plane(rect.right - rect.left, rect.bottom - rect.top);
        plane.render(layer, dpi, view);
        const float scale = static_cast<float>(dpi) / 96;
        if (layer == Layer::Title) {
            for (const RECT island : titleIslands(plane.width, plane.height, dpi, view))
                checkCorners(plane, island, scale * corner::control);
            for (auto action : {Action::OpenMenu, Action::Minimize, Action::Maximize, Action::Close})
                checkFocus(plane, layer, dpi, view, action);
        } else if (layer == Layer::Canvas) {
            checkFocus(plane, layer, dpi, view, Action::Open);
        } else {
            checkCorners(plane, {0, 0, plane.width, plane.height},
                         scale * (layer == Layer::Transport ? corner::dock : corner::compact));
            if (layer == Layer::Transport)
                for (auto action : {Action::PlayPause, Action::Back, Action::Forward, Action::Seek,
                                    Action::Decoder, Action::Mute, Action::Volume, Action::Fullscreen})
                    checkFocus(plane, layer, dpi, view, action);
        }
    }
}
} // namespace

int main() {
    Gdiplus::GdiplusStartupInput startup;
    ULONG_PTR token{};
    if (Gdiplus::GdiplusStartup(&token, &startup, nullptr) != Gdiplus::Ok)
        return 1;
    int result = 0;
    for (UINT dpi : {96u, 120u, 144u, 168u, 192u, 288u}) {
        for (bool touch : {false, true}) {
            try {
                exercise(dpi, touch);
            } catch (const std::exception &err) {
                std::fprintf(stderr, "%u DPI (%s): %s\n", dpi, touch ? "touch" : "mouse", err.what());
                result = 1;
            }
        }
    }
    lp::ui::releasePaintCache();
    Gdiplus::GdiplusShutdown(token);
    return result;
}
