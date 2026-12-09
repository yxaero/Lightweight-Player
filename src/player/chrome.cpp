#include "chrome.hpp"
#include "player_theme.hpp"
#include "time_label.hpp"

#include <objidl.h>

// The lean Windows headers require the COM property types before GDI+.
#include "corner_metrics.hpp"
#include "rounded_path.hpp"
#include <gdiplus.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cwchar>
#include <initializer_list>
#include <memory>
#include <string_view>
#include <vector>

namespace lp::ui {
namespace {
using namespace Gdiplus;

// All drawing and layout below use DIPs. Only the public HWND boundary uses physical pixels.
using Box = RectF;
using Ink = ARGB;
using theme::argb;
using theme::mix;
using theme::Palette;
constexpr float touchTarget = 44;
constexpr float dockWidth = 560;
constexpr float dockBottom = 12;
constexpr float railMargin = 12;
constexpr float stackedPadding = 3, stackedGap = 2;
constexpr float stackedThumbInset = 6; // The touch volume thumb extends 5.5 DIP beyond either endpoint.
bool wrapTransportControls(float w, bool touch) { return w < (touch ? 496.0f : 400.0f); }
bool stackTransportControls(float w, bool touch) { return w < (touch ? 320.0f : 300.0f); }
int stackedColumns(float w, bool touch) {
    const float target = touch ? touchTarget : 30.0f;
    return std::clamp(static_cast<int>((w - 2 * stackedPadding + stackedGap) / (target + stackedGap)), 1, 4);
}
int rowsFor(int count, int columns) { return (count + columns - 1) / columns; }
float stackedControlsTop(float w, bool touch) {
    // The narrowest clocks get separate lines so hour and download timestamps can use the full width.
    return 2 + (touch ? touchTarget : 16.0f) + (w < 170 ? 40.0f : 22.0f);
}
float transportHeight(float w, bool touch) {
    if (stackTransportControls(w, touch)) {
        const int columns = stackedColumns(w, touch);
        const int audioColumns = stackedColumns(w - 2 * stackedThumbInset, touch);
        const int rows = rowsFor(3, columns) + 1 + rowsFor(4, audioColumns);
        return stackedControlsTop(w, touch) + rows * ((touch ? touchTarget : 30.0f) + stackedGap);
    }
    if (touch)
        return wrapTransportControls(w, true) ? 140.0f : 112.0f;
    return wrapTransportControls(w, false) ? 76.0f : 68.0f;
}
constexpr std::array actions{Action::Open,    Action::OpenMenu,   Action::PlayPause, Action::Back,
                             Action::Forward, Action::Seek,       Action::Mute,      Action::Volume,
                             Action::Decoder, Action::Fullscreen, Action::Minimize,  Action::Maximize,
                             Action::Close,   Action::Speed};
constexpr auto slotCount = static_cast<size_t>(Action::Speed) + 1;
struct Layout {
    std::array<Box, slotCount> controls{};
    Box clock{}, endClock{}, art{}, hint{}, identity{}, captions{};
    Box &operator[](Action a) { return controls[static_cast<size_t>(a)]; }
    const Box &operator[](Action a) const { return controls[static_cast<size_t>(a)]; }
};

float scale(UINT dpi) { return dpi ? static_cast<float>(dpi) / 96.0f : 1.0f; }
bool visible(const Box &r) { return r.Width > 0 && r.Height > 0; }
float middleX(const Box &r) { return r.X + r.Width / 2; }
float middleY(const Box &r) { return r.Y + r.Height / 2; }
Box inset(Box r, float x, float y) { return {r.X + x, r.Y + y, r.Width - 2 * x, r.Height - 2 * y}; }
RECT physical(const Box &box, float s) {
    if (!visible(box))
        return {};
    return {std::lround(box.X * s), std::lround(box.Y * s), std::lround(box.GetRight() * s),
            std::lround(box.GetBottom() * s)};
}
bool operable(Action action, const View &v) {
    if (v.disabledControls & (1u << static_cast<unsigned>(action)))
        return false;
    switch (action) {
    case Action::Back:
    case Action::Forward:
    case Action::Seek:
        return v.hasMedia && v.seekable && v.duration > 0;
    case Action::PlayPause:
        return v.hasMedia;
    case Action::Mute:
    case Action::Volume:
        return v.hasMedia && !v.volumeLocked;
    default:
        return true;
    }
}

bool videoOverlay(const View &v) { return v.hasMedia && v.hasVideo; }
struct DecoderText {
    std::wstring_view mode, codec;
};
DecoderText decoderText(const View &v) {
    std::wstring_view label = v.decoderLabel;
    if (label.empty())
        return {{}, L"Decoder pending"};
    constexpr std::wstring_view divider = L" \u00b7 ";
    auto split = label.find(divider);
    if (split != label.npos && (label.substr(0, split) == L"H/W" || label.substr(0, split) == L"S/W"))
        return {label.substr(0, split), label.substr(split + divider.size())};
    return {{}, label};
}
void arrangeVideoTitle(Layout &l, float w, float h, const View &v) {
    float height = std::min(h, v.touch ? touchTarget + 6 : 34.0f);
    float y = std::max(0.0f, h - height - 3);
    float key = v.touch ? touchTarget + 2 : (w < 650 ? 30.0f : 34.0f);
    float right = w - 12;
    float x = right - 5;
    for (auto a : {Action::Close, Action::Maximize, Action::Minimize}) {
        x -= key;
        l[a] = {x, y + 3, key - 1, height - 6};
    }
    l[Action::OpenMenu] = {x - 65, y + 3, 61, height - 6};
    float capLeft = l[Action::OpenMenu].X - 4;
    l.captions = {capLeft, y, right - capLeft, height};
    const auto &caption = v.notice.empty() ? v.title : v.notice;
    float preferred =
        caption.empty() ? 155.0f : 42.0f + 7.2f * static_cast<float>(std::min<size_t>(60, caption.size()));
    float identityWidth = std::min({preferred, w * .42f, capLeft - 42});
    if (identityWidth >= 30)
        l.identity = {12, y, identityWidth, height};
}
void arrangeTimeline(Layout &l, float w, bool touch, float clockBottom, float middleWidth) {
    auto &seek = l[Action::Seek];
    seek = {railMargin, 2, w - 2 * railMargin, touch ? touchTarget : 16.0f};
    const float timeWidth = std::max(0.0f, (w - middleWidth) / 2 - railMargin - 4);
    const float y = seek.GetBottom();
    l.clock = {railMargin, y, timeWidth, clockBottom - y};
    l.endClock = {w - railMargin - timeWidth, y, timeWidth, clockBottom - y};
}

void arrangeStackedTransport(Layout &l, float w, bool touch) {
    float y = stackedControlsTop(w, touch);
    arrangeTimeline(l, w, touch, y, 0);
    if (w < 170) {
        l.clock = {railMargin, l[Action::Seek].GetBottom(), w - 2 * railMargin, 18};
        l.endClock = {railMargin, l.clock.GetBottom(), l.clock.Width, y - l.clock.GetBottom()};
    }
    const float target = touch ? touchTarget : 30.0f;
    auto group = [&](std::initializer_list<Action> actionsInGroup, float lastControlInset = 0.0f) {
        const int columns = stackedColumns(w - 2 * lastControlInset, touch);
        auto next = actionsInGroup.begin();
        int remaining = static_cast<int>(actionsInGroup.size());
        while (remaining) {
            const int rows = rowsFor(remaining, columns);
            // Balance the last two rows instead of leaving one oversized control on its own.
            const int count = (remaining + rows - 1) / rows;
            const float inset = count == remaining ? lastControlInset : 0.0f;
            const float cell = (w - 2 * (stackedPadding + inset) - (count - 1) * stackedGap) / count;
            for (int i = 0; i < count; ++i) {
                float x = stackedPadding + i * (cell + stackedGap);
                if (i == count - 1)
                    x += inset;
                l[*next++] = {x, y, cell, target};
            }
            remaining -= count;
            y += target + stackedGap;
        }
    };
    group({Action::Back, Action::PlayPause, Action::Forward});
    group({Action::Decoder});
    group({Action::Speed, Action::Fullscreen, Action::Mute, Action::Volume}, stackedThumbInset);
}

void arrangeMouseTransport(Layout &l, float w, float h) {
    constexpr float margin = 11;
    const bool wrap = wrapTransportControls(w, false);
    const float y = h - 34;
    arrangeTimeline(l, w, false, y, wrap ? 52.0f : 0.0f);
    float x = margin;
    l[Action::Back] = {x, y + 1, 25, 26};
    x += 27;
    l[Action::PlayPause] = {x, y, 30, 30};
    x += 32;
    l[Action::Forward] = {x, y + 1, 25, 26};
    x += 29;
    float right = w - margin;
    l[Action::Fullscreen] = {right - 26, y + 1, 26, 28};
    right -= 30;
    constexpr float volumeWidth = 32;
    l[Action::Volume] = {right - volumeWidth, y + 5, volumeWidth, 20};
    right -= volumeWidth + 2;
    l[Action::Mute] = {right - 25, y + 1, 25, 28};
    right -= 30;
    if (wrap) {
        l[Action::Speed] = {(w - 52) / 2, y - 23, 52, 22};
    } else {
        l[Action::Speed] = {right - 48, y, 48, 30};
        right -= 52;
    }
    l[Action::Decoder] = {x, y, std::max(0.0f, right - x), 30};
}

void arrangeTouchTransport(Layout &l, float w, float h) {
    constexpr float margin = 8;
    const float row = h - touchTarget - 4;
    const bool wrap = wrapTransportControls(w, true);
    constexpr float skipPair = 2 * touchTarget + 4;
    arrangeTimeline(l, w, true, row, wrap ? skipPair : 0.0f);
    float left = margin;
    if (wrap) {
        const float pairLeft = (w - skipPair) / 2;
        l[Action::Back] = {pairLeft, row - touchTarget - 2, touchTarget, touchTarget};
        l[Action::Forward] = {pairLeft + touchTarget + 4, row - touchTarget - 2, touchTarget, touchTarget};
    } else {
        l[Action::Back] = {left, row, touchTarget, touchTarget};
        left += touchTarget + 4;
    }
    l[Action::PlayPause] = {left, row, touchTarget, touchTarget};
    left += touchTarget + 4;
    if (!wrap) {
        l[Action::Forward] = {left, row, touchTarget, touchTarget};
        left += touchTarget + 4;
    }
    float right = w - margin;
    l[Action::Fullscreen] = {right - touchTarget, row, touchTarget, touchTarget};
    right -= touchTarget + 4;
    constexpr float volumeWidth = 52;
    l[Action::Volume] = {right - volumeWidth, row, volumeWidth, touchTarget};
    right -= volumeWidth + 2;
    l[Action::Mute] = {right - touchTarget, row, touchTarget, touchTarget};
    right = l[Action::Mute].X - 4;
    l[Action::Speed] = {right - 48, row, 48, touchTarget};
    right = l[Action::Speed].X - 4;
    l[Action::Decoder] = {left, row, std::max(0.0f, right - left), touchTarget};
}

Layout arrange(Layer layer, float w, float h, const View &v) {
    Layout layout;
    if (layer == Layer::Transport) {
        if (stackTransportControls(w, v.touch))
            arrangeStackedTransport(layout, w, v.touch);
        else if (v.touch)
            arrangeTouchTransport(layout, w, h);
        else
            arrangeMouseTransport(layout, w, h);
        return layout;
    }
    if (videoOverlay(v) && layer == Layer::Title) {
        arrangeVideoTitle(layout, w, h, v);
        return layout;
    }
    if (layer == Layer::Canvas) {
        const float dock = std::clamp(w - 2 * dockBottom, 0.0f, dockWidth);
        float stageCenter = ((v.touch ? 64 : 48) + h - transportHeight(dock, v.touch) - dockBottom) / 2;
        float side = std::clamp(h * 0.18f, 56.0f, 110.0f);
        float center = stageCenter - 36;
        layout.art = {w / 2 - side / 2, center - side / 2, side, side};
        float top = layout.art.GetBottom() + std::clamp(h * 0.035f, 8.0f, 22.0f);
        if (!v.hasMedia)
            layout[Action::Open] = {w / 2 - 65, top, 130, v.touch ? touchTarget : 38};
        float hintTop = v.hasMedia ? top : layout[Action::Open].GetBottom() + 6;
        layout.hint = {18, hintTop, w - 36, 34};
    } else if (layer == Layer::Title) {
        float captionW = v.touch ? touchTarget + 2 : (w >= 540 ? 42.0f : 35.0f);
        float buttonHeight = v.touch ? touchTarget : 30.0f;
        float x = w - 6;
        for (Action a : {Action::Close, Action::Maximize, Action::Minimize}) {
            x -= captionW;
            layout[a] = {x, (h - buttonHeight) / 2, captionW - 2, buttonHeight};
        }
        layout[Action::OpenMenu] = {x - 84, (h - buttonHeight) / 2, 70, buttonHeight};
    }
    return layout;
}

void rounded(Graphics &g, Box r, float radius, Ink fill, Ink edge = 0, float weight = 1) {
    if (!visible(r))
        return;
    GraphicsPath p;
    roundedPath(p, r, radius);
    if (fill) {
        SolidBrush b{Color(fill)};
        g.FillPath(&b, &p);
    }
    if (edge) {
        Pen pen{Color(edge), weight};
        g.DrawPath(&pen, &p);
    }
}
float actionRadius(Action action, Box box) {
    switch (action) {
    case Action::Open:
    case Action::Decoder:
        return corner::button;
    case Action::PlayPause:
        return std::min(box.Width, box.Height) / 2;
    case Action::Minimize:
    case Action::Maximize:
    case Action::Close:
        return corner::row;
    default:
        return corner::compact;
    }
}

// Keep centered strokes inside the native hit target, including during child-window printing.
void actionFace(Graphics &g, Box box, Action action, Ink fill, Ink edge) {
    float distance = edge ? .5f : 0.0f;
    rounded(g, inset(box, distance, distance), corner::inset(actionRadius(action, box), distance), fill,
            edge);
}

// Light from above picks out the polished lip; the lower half settles into a quiet ink-colored surface.
void glass(Graphics &g, Box r, float radius, const Palette &p) {
    r = inset(r, .5f, .5f);
    radius = corner::inset(radius, .5f);
    if (!visible(r))
        return;
    if (p.contrast) {
        rounded(g, r, radius, argb(p.surface), argb(p.border));
        return;
    }
    GraphicsPath path;
    roundedPath(path, r, radius);
    LinearGradientBrush depth(PointF{r.X, r.Y}, PointF{r.X, r.GetBottom()}, Color(argb(p.sheen)),
                              Color(argb(p.field)));
    const REAL weights[]{0, .66f, 1};
    const REAL stops[]{0, .45f, 1};
    depth.SetBlend(weights, stops, 3);
    g.FillPath(&depth, &path);
    LinearGradientBrush rim(PointF{r.X, r.Y}, PointF{r.X, r.GetBottom()}, Color(argb(p.rim)),
                            Color(argb(p.border)));
    Pen edge(&rim, 1);
    g.DrawPath(&edge, &path);
}
void line(Graphics &g, float x1, float y1, float x2, float y2, Ink tone, float width = 1.5f) {
    Pen p{Color(tone), width};
    p.SetStartCap(LineCapRound);
    p.SetEndCap(LineCapRound);
    g.DrawLine(&p, x1, y1, x2, y2);
}
template <size_t N> void polygon(Graphics &g, const std::array<PointF, N> &points, Ink fill) {
    SolidBrush brush{Color(fill)};
    g.FillPolygon(&brush, points.data(), static_cast<INT>(N));
}
// Fonts and string formats are resolved once per style instead of on every label. The UI thread is the
// only painter, so the cache needs no lock. releasePaintCache() frees it before GDI+ shuts down.
struct PaintCache {
    struct FontEntry {
        bool numeric{}, bold{};
        float size{};
        std::unique_ptr<Font> font;
    };
    std::vector<FontEntry> fonts;
    std::array<std::unique_ptr<StringFormat>, 3> formats; // Near, Center, Far
};
PaintCache &paintCache() {
    static PaintCache cache;
    return cache;
}
const Font *cachedFont(float size, bool bold, bool numeric) {
    auto &fonts = paintCache().fonts;
    for (const auto &entry : fonts)
        if (entry.size == size && entry.bold == bold && entry.numeric == numeric)
            return entry.font.get();
    auto font = std::make_unique<Font>(numeric ? L"Consolas" : L"Segoe UI", size,
                                       bold ? FontStyleBold : FontStyleRegular, UnitPixel);
    if (font->GetLastStatus() != Ok)
        return nullptr;
    fonts.push_back({numeric, bold, size, std::move(font)});
    return fonts.back().font.get();
}
const StringFormat *cachedFormat(StringAlignment align) {
    const auto slot = static_cast<size_t>(align);
    auto &formats = paintCache().formats;
    if (slot >= formats.size())
        return nullptr;
    if (!formats[slot]) {
        auto format = std::make_unique<StringFormat>(StringFormat::GenericTypographic());
        format->SetAlignment(align);
        format->SetLineAlignment(StringAlignmentCenter);
        format->SetFormatFlags(StringFormatFlagsNoWrap);
        format->SetTrimming(StringTrimmingEllipsisCharacter);
        if (format->GetLastStatus() != Ok)
            return nullptr;
        formats[slot] = std::move(format);
    }
    return formats[slot].get();
}
void label(Graphics &g, std::wstring_view s, const Box &r, float size, Ink tone,
           StringAlignment align = StringAlignmentNear, bool bold = false, bool numeric = false) {
    if (s.empty() || !visible(r))
        return;
    const auto *face = cachedFont(size, bold, numeric);
    const auto *format = cachedFormat(align);
    if (!face || !format)
        return;
    SolidBrush ink{Color(tone)};
    g.DrawString(s.data(), static_cast<INT>(s.size()), face, r, format, &ink);
}
void codecLabel(Graphics &g, std::wstring_view text, Box box, Ink ink) {
    if (!visible(box) || text.empty())
        return;
    constexpr float standard = 12.5f;
    const auto *face = cachedFont(standard, true, false);
    const auto *format = cachedFormat(StringAlignmentNear);
    Box measured;
    const bool fits = face && format &&
                      g.MeasureString(text.data(), static_cast<INT>(text.size()), face, PointF{}, format,
                                      &measured) == Ok &&
                      measured.Width <= box.Width;
    // Keep the hit targets fixed. Narrower regular type leaves room for common full profiles.
    label(g, text, box, fits ? standard : 11.5f, ink, StringAlignmentNear, fits);
}
void arrow(Graphics &g, float x, float y, float s, Ink tone) {
    polygon(g,
            std::array{PointF{x - s * 0.34f, y - s * 0.47f}, PointF{x + s * 0.48f, y},
                       PointF{x - s * 0.34f, y + s * 0.47f}},
            tone);
}
void mark(Graphics &g, Box r, bool hero, const Palette &p) {
    const auto amber = argb(p.accent);
    auto state = g.Save();
    g.TranslateTransform(r.X, r.Y);
    g.ScaleTransform(r.Width / 100, r.Height / 100);
    if (hero) {
        // Offset film frames around a clean aperture. The back frames pick up the title mark's amber edge.
        auto tilted = g.Save();
        g.TranslateTransform(50.0f, 49.0f);
        g.RotateTransform(-13.0f);
        rounded(g, {-40, -29, 72, 54}, 9, argb(p.field), argb(p.border), 1.45f);
        g.Restore(tilted);
        tilted = g.Save();
        g.TranslateTransform(51.0f, 51.0f);
        g.RotateTransform(-6.0f);
        rounded(g, {-38, -26, 75, 54}, 9, argb(p.surface),
                argb(p.contrast ? p.border : mix(p.rim, p.accent, 22)), 1.5f);
        g.Restore(tilted);
        glass(g, {15, 29, 77, 54}, 9, p);
        line(g, 26, 36, 39, 36, argb(p.contrast ? p.border : mix(p.rim, p.accent, 45)), 1.5f);
        arrow(g, 53, 56, 24, amber);
    } else {
        rounded(g, {3, 12, 92, 75}, 19, amber);
        arrow(g, 49, 50, 44, argb(p.onAccent));
    }
    g.Restore(state);
}
void folder(Graphics &g, float x, float y, Ink c) {
    GraphicsPath path;
    PointF p[] = {{x - 8, y - 5}, {x - 3, y - 5}, {x - 1, y - 3}, {x + 7, y - 3}, {x + 7, y - 1}};
    path.AddLines(p, 5);
    PointF lip[] = {{x - 8, y - 5}, {x - 8, y + 5}, {x + 6, y + 5}, {x + 9, y - 1}, {x - 5, y - 1}};
    path.StartFigure();
    path.AddLines(lip, 5);
    Pen pen{Color(c), 1.5f};
    pen.SetLineJoin(LineJoinRound);
    pen.SetEndCap(LineCapRound);
    g.DrawPath(&pen, &path);
}
void chevron(Graphics &g, float x, float y, Ink ink) {
    line(g, x - 3, y - 1, x, y + 2, ink, 1.25f);
    line(g, x, y + 2, x + 3, y - 1, ink, 1.25f);
}
void icon(Graphics &g, Action a, Box r, Ink c, const View &v) {
    float x = middleX(r), y = middleY(r);
    switch (a) {
    case Action::PlayPause:
        if (v.paused || !v.hasMedia)
            arrow(g, x + 0.5f, y, 16, c);
        else {
            rounded(g, {x - 5.5f, y - 6.5f, 3.5f, 13}, 1, c);
            rounded(g, {x + 2.0f, y - 6.5f, 3.5f, 13}, 1, c);
        }
        break;
    case Action::Back:
    case Action::Forward: {
        float dir = a == Action::Forward ? -1.0f : 1.0f;
        line(g, x + dir * 4.5f, y - 5, x - dir * 1.5f, y, c);
        line(g, x - dir * 1.5f, y, x + dir * 4.5f, y + 5, c);
        line(g, x - dir * 1.5f, y - 5, x - dir * 7.5f, y, c);
        line(g, x - dir * 7.5f, y, x - dir * 1.5f, y + 5, c);
        break;
    }
    case Action::Mute: {
        polygon(g,
                std::array{PointF{x - 8, y - 2.5f}, PointF{x - 5, y - 2.5f}, PointF{x, y - 6.5f},
                           PointF{x, y + 6.5f}, PointF{x - 5, y + 2.5f}, PointF{x - 8, y + 2.5f}},
                c);
        if (v.muted || v.volume <= 0) {
            line(g, x + 4, y - 2, x + 9, y + 3, c);
            line(g, x + 9, y - 2, x + 4, y + 3, c);
        } else {
            Pen pen{Color(c), 1.45f};
            g.DrawArc(&pen, x - 3, y - 4, 9.0f, 8.0f, -53.0f, 106.0f);
            if (v.volume > 45)
                g.DrawArc(&pen, x - 6, y - 7, 16.0f, 14.0f, -52.0f, 104.0f);
        }
        break;
    }
    case Action::Fullscreen: {
        float sign = v.fullscreen ? -1.0f : 1.0f;
        for (float dx : {-1.0f, 1.0f})
            for (float dy : {-1.0f, 1.0f}) {
                float x0 = x + dx * (v.fullscreen ? 2.5f : 7.0f);
                float y0 = y + dy * (v.fullscreen ? 1.5f : 6.0f);
                line(g, x0, y0, x0 - dx * 4 * sign, y0, c);
                line(g, x0, y0, x0, y0 - dy * 4 * sign, c);
            }
        break;
    }
    case Action::Minimize:
        line(g, x - 5, y, x + 5, y, c, 1.2f);
        break;
    case Action::Maximize:
        if (v.maximized) {
            line(g, x - 2, y - 5, x + 5, y - 5, c, 1.1f);
            line(g, x + 5, y - 5, x + 5, y + 2, c, 1.1f);
            rounded(g, {x - 5, y - 2, 7.5f, 7.5f}, 0.5f, 0, c, 1.1f);
        } else
            rounded(g, {x - 4.5f, y - 4.5f, 9, 9}, 0.65f, 0, c, 1.1f);
        break;
    case Action::Close:
        line(g, x - 4.5f, y - 4.5f, x + 4.5f, y + 4.5f, c, 1.3f);
        line(g, x + 4.5f, y - 4.5f, x - 4.5f, y + 4.5f, c, 1.3f);
        break;
    default:
        break;
    }
}
void halo(Graphics &g, const Box &r, Ink center, Ink outer) {
    if (!visible(r))
        return;
    GraphicsPath curve;
    curve.AddEllipse(r);
    PathGradientBrush glow(&curve);
    glow.SetCenterColor(Color(center));
    Color edge(outer);
    INT count = 1;
    glow.SetSurroundColors(&edge, &count);
    g.FillPath(&glow, &curve);
}
void paintCanvas(Graphics &g, const Layout &l, float w, float h, const View &v, const Palette &p) {
    const auto ground = p.contrast ? p.surface : mix(p.field, RGB(0, 0, 0), 29);
    g.Clear(Color(argb(ground)));
    if (v.hasMedia && v.hasVideo && v.message.empty()) {
        g.Clear(Color(0xff000000));
        return;
    }
    if (!p.contrast) {
        const float cx = w * .44f, cy = middleY(l.art);
        const float glowWidth = std::max(460.0f, w * 1.25f), glowHeight = std::max(330.0f, h * 1.65f);
        halo(g, {cx - glowWidth / 2, cy - glowHeight / 2, glowWidth, glowHeight},
             argb(mix(p.surface, p.sheen, 68)), argb(ground));
    }
    mark(g, l.art, true, p);
    Box c = l[Action::Open];
    if (visible(c)) {
        const bool enabled = operable(Action::Open, v);
        auto fill = p.accent;
        if (!enabled)
            fill = p.field;
        else if (!p.contrast && v.pressed == Action::Open)
            fill = mix(p.accent, p.onAccent, 24);
        else if (!p.contrast && v.hot == Action::Open)
            fill = mix(p.accent, p.text, 32);
        const auto ink = argb(enabled ? p.onAccent : p.disabled);
        actionFace(g, c, Action::Open, argb(fill), argb(p.contrast ? p.border : mix(fill, p.text, 39)));
        folder(g, c.X + 26, middleY(c), ink);
        label(g, L"Open file", {c.X + 44, c.Y, c.Width - 47, c.Height}, 14, ink, StringAlignmentNear, true);
    }
    std::wstring text = v.message.empty() ? (v.hasMedia ? v.title : L"Drop a video here") : v.message;
    label(g, text, l.hint, 13, argb(v.message.empty() ? p.muted : p.text), StringAlignmentCenter);
}
void paintTitle(Graphics &g, const Layout &l, float w, float h, const View &v, const Palette &p) {
    const auto paper = argb(p.text), quiet = argb(p.muted);
    if (videoOverlay(v)) {
        glass(g, l.identity, corner::control, p);
        glass(g, l.captions, corner::control, p);
        if (visible(l.identity)) {
            mark(g, {l.identity.X + 9, middleY(l.identity) - 8.5f, 17, 17}, false, p);
            const auto &caption = v.notice.empty() ? v.title : v.notice;
            label(g, caption.empty() ? std::wstring_view(L"Lightweight Player") : std::wstring_view(caption),
                  {l.identity.X + 34, l.identity.Y, l.identity.Width - 43, l.identity.Height}, 12.5f, paper);
        }
    } else {
        if (!p.contrast) {
            LinearGradientBrush shade(PointF{0, 0}, PointF{0, h}, Color(argb(mix(p.surface, p.sheen, 50))),
                                      Color(argb(p.surface)));
            g.FillRectangle(&shade, Box{0, 0, w, h});
        }
        line(g, 0, h - .5f, w, h - .5f, argb(p.border), 1);
        mark(g, {17, (h - 22) / 2, 22, 22}, false, p);
        label(g, L"Lightweight Player", {48, 0, 128, h}, 13.5f, paper, StringAlignmentNear, true);
        if (!v.title.empty() && w >= 580) {
            line(g, 180, h / 2 - 7, 180, h / 2 + 7, argb(p.border), 1);
            label(g, v.title, {193, 0, l[Action::OpenMenu].X - 206, h}, 12.5f, quiet);
        }
    }
    const Box menu = l[Action::OpenMenu];
    const bool menuEnabled = operable(Action::OpenMenu, v);
    const bool menuHot = menuEnabled && v.hot == Action::OpenMenu;
    const bool menuDown = menuEnabled && v.pressed == Action::OpenMenu;
    if (!videoOverlay(v) || menuHot || menuDown)
        actionFace(g, menu, Action::OpenMenu,
                   argb(menuDown  ? p.pressed
                        : menuHot ? p.hover
                                  : p.field),
                   argb(menuDown || menuHot ? p.rim : p.border));
    const auto menuInk = argb(!menuEnabled                          ? p.disabled
                              : p.contrast && (menuHot || menuDown) ? p.selectedText
                                                                    : p.text);
    label(g, L"Menu", {menu.X + 9, menu.Y, menu.Width - 25, menu.Height}, 12.5f, menuInk);
    chevron(g, menu.GetRight() - 11, middleY(menu), menuInk);
    float x = l[Action::Minimize].X - (videoOverlay(v) ? 2 : 6);
    float y = middleY(l[Action::Minimize]);
    line(g, x, y - 7, x, y + 7, argb(p.border), 1);
    for (Action a : {Action::Minimize, Action::Maximize, Action::Close}) {
        Box r = l[a];
        const bool enabled = operable(a, v);
        const bool down = enabled && v.pressed == a, hot = enabled && v.hot == a;
        if (hot || down) {
            auto fill = down ? p.pressed : p.hover;
            if (a == Action::Close && !p.contrast)
                fill = down ? RGB(127, 46, 62) : RGB(158, 62, 75);
            actionFace(g, r, a, argb(fill), down ? argb(p.rim) : 0);
        }
        icon(g, a, r,
             !enabled      ? argb(p.disabled)
             : down || hot ? argb(p.contrast ? p.selectedText : p.text)
                           : quiet,
             v);
    }
}
std::wstring transportTime(double value) {
    if (!std::isfinite(value) || value < 0 || value > 35999999)
        return L"--:--";
    auto sec = static_cast<unsigned>(value);
    wchar_t text[24]{};
    if (sec >= 3600)
        std::swprintf(text, 24, L"%u:%02u:%02u", sec / 3600, (sec / 60) % 60, sec % 60);
    else
        std::swprintf(text, 24, L"%02u:%02u", sec / 60, sec % 60);
    return text;
}
void rail(Graphics &g, Box r, double fraction, bool enabled, bool active, bool volume, bool touch,
          const Palette &p, double availableFraction = -1) {
    if (!visible(r))
        return;
    float ratio = std::isfinite(fraction) ? static_cast<float>(std::clamp(fraction, 0.0, 1.0)) : 0;
    float y = middleY(r), end = r.X + r.Width * ratio;
    float thick = touch ? 5.0f : (active ? 4.0f : 3.0f);
    line(g, r.X, y, r.GetRight(), y, argb(enabled ? p.rim : p.border), thick);
    if (enabled && availableFraction > 0)
        line(g, r.X, y, r.X + r.Width * static_cast<float>(std::min(1.0, availableFraction)), y,
             argb(p.muted), thick);
    if (enabled && ratio > 0)
        line(g, r.X, y, end, y, argb(volume ? p.muted : p.accent), thick);
    if (enabled && (touch || active || volume || ratio > 0)) {
        float d = touch ? 11.0f : (active ? 9.0f : (volume ? 6.0f : 7.0f));
        SolidBrush brush{Color(argb(volume ? p.text : p.accent))};
        g.FillEllipse(&brush, end - d / 2, y - d / 2, d, d);
    }
}
void paintTransport(Graphics &g, const Layout &l, float w, float h, const View &v, const Palette &p) {
    const auto paper = argb(p.text), quiet = argb(p.muted), disabled = argb(p.disabled),
               amber = argb(p.accent);
    glass(g, {0, 0, w, h}, corner::dock, p);
    bool seekable = operable(Action::Seek, v);
    rail(g, l[Action::Seek], seekable ? v.position / v.duration : 0, seekable,
         v.hot == Action::Seek || v.pressed == Action::Seek, false, v.touch, p,
         v.partialUrl && seekable ? v.availableUntil / v.duration : -1);
    if (seekable && (v.range.start || v.range.end)) {
        const auto &r = l[Action::Seek];
        const auto mark = [&](double seconds, bool start) {
            const float x = r.X + static_cast<float>(std::clamp(seconds / v.duration, 0.0, 1.0)) * r.Width;
            const float y = middleY(r) + (start ? -3.0f : 3.0f);
            const float tip = start ? 4.0f : -4.0f;
            polygon(g, std::array{PointF{x, y}, PointF{x, y - tip}, PointF{x + tip, y - tip}},
                    v.range.looping ? amber : paper);
        };
        if (v.range.start)
            mark(*v.range.start, true);
        if (v.range.end)
            mark(*v.range.end, false);
    }
    for (Action a : {Action::Back, Action::PlayPause, Action::Forward, Action::Mute, Action::Fullscreen}) {
        Box r = l[a];
        if (!visible(r))
            continue;
        bool enabled = operable(a, v);
        bool active = v.hot == a && enabled;
        bool down = v.pressed == a && enabled;
        Ink ink = enabled ? paper : disabled;
        if (a == Action::PlayPause) {
            const auto fill = !enabled     ? p.field
                              : p.contrast ? p.accent
                              : down       ? mix(p.accent, p.onAccent, 24)
                              : active     ? mix(p.accent, p.text, 32)
                                           : p.accent;
            actionFace(g, r, a, argb(fill),
                       argb(enabled ? p.contrast ? p.border : mix(fill, p.text, 35) : p.border));
            ink = enabled ? argb(p.onAccent) : disabled;
        } else if (active || down) {
            actionFace(g, r, a, argb(down ? p.pressed : p.hover), down ? argb(p.rim) : 0);
            if (p.contrast)
                ink = argb(p.selectedText);
        }
        icon(g, a, r, ink, v);
    }
    if (visible(l.clock)) {
        auto pos = transportTime(v.hasMedia ? v.position : 0);
        label(g, pos, l.clock, 11.5f, v.hasMedia ? paper : disabled, StringAlignmentNear, false, true);
        auto endClock = l.endClock;
        auto dur = v.liveStream                   ? std::wstring(L"Live")
                   : v.hasMedia && v.duration > 0 ? transportTime(v.duration)
                                                  : std::wstring(L"--:--");
        if (v.partialUrl) {
            dur = timeLabel(v.availableUntil);
            const std::wstring_view detail = v.waitingForDownload ? L"Waiting" : L"Available";
            if (endClock.Height >= 24) {
                endClock.Height *= 0.52f;
                auto secondLine = endClock;
                secondLine.Y += endClock.Height;
                label(g, detail, secondLine, 10.5f, amber, StringAlignmentFar, false, true);
            } else {
                dur = std::wstring(detail) + L" " + dur;
            }
        }
        label(g, dur, endClock, 11.5f, v.partialUrl ? amber : quiet, StringAlignmentFar, false,
              !v.partialUrl);
    }
    if (!v.rate.empty()) {
        const auto &r = l[Action::Speed];
        const bool hot = v.hot == Action::Speed, down = v.pressed == Action::Speed;
        actionFace(g, r, Action::Speed,
                   argb(down  ? p.pressed
                        : hot ? p.hover
                              : p.field),
                   argb(down || hot ? p.rim : p.border));
        label(g, v.rate, r, 11.5f, p.contrast && (hot || down) ? argb(p.selectedText) : amber,
              StringAlignmentCenter, true, true);
    }
    Box d = l[Action::Decoder];
    if (visible(d)) {
        auto caption = decoderText(v);
        const bool enabled = operable(Action::Decoder, v);
        const bool down = enabled && v.pressed == Action::Decoder, hot = enabled && v.hot == Action::Decoder;
        const auto fill = down ? p.pressed : hot ? p.hover : p.field;
        const auto ink = argb(!enabled ? p.disabled : p.contrast && (hot || down) ? p.selectedText : p.text);
        actionFace(g, d, Action::Decoder, argb(fill), argb(down || hot ? p.rim : p.border));
        if (videoOverlay(v)) {
            float start = d.X + 8;
            if (!caption.mode.empty()) {
                float verticalInset = v.touch ? 8.0f : 4.0f;
                Box mode{d.X + 4, d.Y + verticalInset, 39, d.Height - 2 * verticalInset};
                rounded(g, mode, corner::chip, argb(p.selection),
                        argb(p.contrast ? p.border : mix(p.selection, p.accent, 30)));
                label(g, caption.mode, mode, 11.5f,
                      argb(!enabled     ? p.disabled
                           : p.contrast ? p.selectedText
                                        : p.accent),
                      StringAlignmentCenter, true, true);
                start = mode.GetRight() + 6;
            }
            codecLabel(g, caption.codec, {start, d.Y, d.GetRight() - start - 16, d.Height}, ink);
            chevron(g, d.GetRight() - 10, middleY(d), p.contrast || !enabled ? ink : amber);
        } else {
            label(g, v.decoderLabel.empty() ? L"Decoder" : std::wstring_view(v.decoderLabel),
                  {d.X + 8, d.Y, d.Width - 25, d.Height}, 12, ink);
            chevron(g, d.GetRight() - 10, middleY(d), ink);
        }
    }
    rail(g, l[Action::Volume], v.muted ? 0 : v.volume / 100, operable(Action::Volume, v),
         v.hot == Action::Volume || v.pressed == Action::Volume, true, v.touch, p);
}
} // namespace

RECT band(Layer layer, int width, int height, UINT dpi, const View &view) {
    const auto s = scale(dpi);
    const float w = width / s, h = height / s;
    switch (layer) {
    case Layer::Canvas:
        return {0, 0, width, height};
    case Layer::Title:
        return physical({0, 0, w, std::min(view.touch ? 64.0f : 48.0f, h)}, s);
    case Layer::Transport: {
        const float dw = std::clamp(w - 2 * dockBottom, 0.0f, dockWidth);
        const float x = (w - dw) / 2;
        // Wrapping must use the same rounded HWND width that the input and paint layouts receive.
        const auto pixelWidth = std::lround((x + dw) * s) - std::lround(x * s);
        const float dh = std::min(h, transportHeight(pixelWidth / s, view.touch));
        return physical({x, std::max(0.0f, h - dh - dockBottom), dw, dh}, s);
    }
    case Layer::RateBadge: {
        // Pointer motion can reveal the dock while the user approaches the floating badge. Both forms
        // occupy the same physical rectangle, so the click still reaches playback speed after the reveal.
        const RECT dock = band(Layer::Transport, width, height, dpi, view);
        auto rate = bounds(Action::Speed, Layer::Transport, dock.right - dock.left, dock.bottom - dock.top,
                           dpi, view);
        OffsetRect(&rate, dock.left, dock.top);
        return rate;
    }
    }
    return {};
}
std::array<RECT, 2> titleIslands(int width, int height, UINT dpi, const View &view) {
    if (!videoOverlay(view))
        return {};
    float s = scale(dpi);
    auto layout = arrange(Layer::Title, width / s, height / s, view);
    return {physical(layout.identity, s), physical(layout.captions, s)};
}
RECT bounds(Action action, Layer layer, int width, int height, UINT dpi, const View &view) {
    float s = scale(dpi);
    return physical(arrange(layer, width / s, height / s, view)[action], s);
}
Action hitTest(POINT pt, Layer layer, int width, int height, UINT dpi, const View &view) {
    float s = scale(dpi);
    auto layout = arrange(layer, width / s, height / s, view);
    for (auto action : actions) {
        auto r = physical(layout[action], s);
        if (PtInRect(&r, pt) && operable(action, view))
            return action;
    }
    return Action::None;
}
void releasePaintCache() {
    auto &cache = paintCache();
    cache.fonts.clear();
    for (auto &format : cache.formats)
        format.reset();
}
namespace {
void renderPlane(Graphics &g, Layer layer, int width, int height, UINT dpi, const View &view, bool alpha) {
    float s = scale(dpi), w = width / s, h = height / s;
    g.SetPageUnit(UnitPixel);
    g.ScaleTransform(s, s);
    g.SetSmoothingMode(SmoothingModeAntiAlias8x8);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.SetTextRenderingHint(alpha ? TextRenderingHintAntiAliasGridFit : TextRenderingHintClearTypeGridFit);
    auto layout = arrange(layer, w, h, view);
    if (layer == Layer::Title && videoOverlay(view)) {
        // The fallback window regions and hit targets use physical rectangles. Place the
        // glass perimeter on those same pixel boundaries, including fractional desktop scales.
        const auto snap = [s](Box box) {
            RECT r = physical(box, s);
            return Box{r.left / s, r.top / s, (r.right - r.left) / s, (r.bottom - r.top) / s};
        };
        layout.identity = snap(layout.identity);
        layout.captions = snap(layout.captions);
    }
    const auto colors = theme::palette();
    if (layer != Layer::Canvas)
        g.Clear(Color(alpha ? 0 : argb(colors.surface)));
    switch (layer) {
    case Layer::Canvas:
        paintCanvas(g, layout, w, h, view, colors);
        break;
    case Layer::Title:
        paintTitle(g, layout, w, h, view, colors);
        break;
    case Layer::Transport:
        paintTransport(g, layout, w, h, view, colors);
        break;
    case Layer::RateBadge:
        glass(g, {0, 0, w, h}, corner::compact, colors);
        if (view.hot == Action::Speed || view.pressed == Action::Speed)
            rounded(g, inset({0, 0, w, h}, 2, 2), corner::compact - 2,
                    argb(view.pressed == Action::Speed ? colors.pressed : colors.hover));
        label(g, view.rate, {0, 0, w, h}, 11.5f,
              argb(colors.contrast ? view.hot == Action::Speed || view.pressed == Action::Speed
                                         ? colors.selectedText
                                         : colors.text
                                   : colors.accent),
              StringAlignmentCenter, true, true);
        return;
    }
    Box focused = layout[view.focus];
    if (visible(focused)) {
        // Keep the keyline inside the accessible child's bounds for direct paint and print as well.
        auto r = inset(focused, 1.5f, 1.5f);
        const auto ink =
            view.focus == Action::Open || view.focus == Action::PlayPause ? colors.onAccent : colors.text;
        rounded(g, r, corner::inset(actionRadius(view.focus, focused), 1.5f), 0, argb(ink), 1.5f);
    }
}
} // namespace
void paint(HDC dc, Layer layer, int width, int height, UINT dpi, const View &view) {
    if (width > 0 && height > 0) {
        Graphics g(dc);
        renderPlane(g, layer, width, height, dpi, view, false);
    }
}
bool paintAlpha(BYTE *pixels, Layer layer, int width, int height, UINT dpi, const View &view) {
    if (!pixels || width <= 0 || height <= 0 || width > INT_MAX / 4)
        return false;
    Bitmap image(width, height, width * 4, PixelFormat32bppPARGB, pixels);
    if (image.GetLastStatus() != Ok)
        return false;
    Graphics g(&image);
    if (g.GetLastStatus() != Ok)
        return false;
    renderPlane(g, layer, width, height, dpi, view, true);
    g.Flush(FlushIntentionSync);
    return g.GetLastStatus() == Ok;
}
bool paintTaskbarGlyph(BYTE *pixels, int size, TaskbarGlyph glyph, COLORREF ink) {
    if (!pixels || size <= 0 || size > 256)
        return false;
    Bitmap image(size, size, size * 4, PixelFormat32bppARGB, pixels);
    if (image.GetLastStatus() != Ok)
        return false;
    Graphics g(&image);
    if (g.GetLastStatus() != Ok)
        return false;
    g.Clear(Color(0, 0, 0, 0));
    g.SetPageUnit(UnitPixel);
    g.SetSmoothingMode(SmoothingModeAntiAlias8x8);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    // The dock glyphs fit a 20-unit square; scale that square to the icon.
    const float unit = static_cast<float>(size) / 20.0f;
    g.ScaleTransform(unit, unit);
    const Box box{0, 0, 20, 20};
    const float x = middleX(box), y = middleY(box);
    const Ink c = argb(ink);
    View v;
    v.hasMedia = true;
    switch (glyph) {
    case TaskbarGlyph::Play:
    case TaskbarGlyph::Pause:
        v.paused = glyph == TaskbarGlyph::Play;
        icon(g, Action::PlayPause, box, c, v);
        break;
    case TaskbarGlyph::Back:
        icon(g, Action::Back, box, c, v);
        break;
    case TaskbarGlyph::Forward:
        icon(g, Action::Forward, box, c, v);
        break;
    case TaskbarGlyph::PreviousFile:
        rounded(g, {x - 6.5f, y - 6.0f, 2.4f, 12.0f}, 1, c);
        polygon(g, std::array{PointF{x + 6.0f, y - 6.0f}, PointF{x - 3.0f, y}, PointF{x + 6.0f, y + 6.0f}},
                c);
        break;
    case TaskbarGlyph::NextFile:
        rounded(g, {x + 4.1f, y - 6.0f, 2.4f, 12.0f}, 1, c);
        polygon(g, std::array{PointF{x - 6.0f, y - 6.0f}, PointF{x + 3.0f, y}, PointF{x - 6.0f, y + 6.0f}},
                c);
        break;
    }
    g.Flush(FlushIntentionSync);
    return g.GetLastStatus() == Ok;
}
} // namespace lp::ui
