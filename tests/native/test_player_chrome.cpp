#include "player/chrome.hpp"
#include "player/time_label.hpp"
#include "player/window_aspect.hpp"

#include <objidl.h>

#include <gdiplus.h>

#include <algorithm>
#include <array>
#include <iostream>
#include <vector>

using namespace lp::ui;

bool checkLayout(int windowWidth, int windowHeight, UINT dpi, bool playing, bool touch,
                 const wchar_t *decoder) {
    View view;
    view.touch = touch;
    view.hasMedia = view.seekable = view.hasVideo = playing;
    view.duration = playing ? 120 : 0;
    view.rate = playing ? L"1\u00d7" : L"";
    view.decoderLabel = decoder;
    view.title = L"A long generated title used to check the available drag and caption areas";
    constexpr std::array actions{Action::Open,       Action::OpenMenu, Action::Minimize,  Action::Maximize,
                                 Action::Close,      Action::Back,     Action::PlayPause, Action::Forward,
                                 Action::Seek,       Action::Mute,     Action::Volume,    Action::Decoder,
                                 Action::Fullscreen, Action::Speed};
    for (auto layer : {Layer::Canvas, Layer::Title, Layer::Transport}) {
        const auto plane = band(layer, windowWidth, windowHeight, dpi, view);
        const auto w = plane.right - plane.left, h = plane.bottom - plane.top;
        if (plane.left < 0 || plane.top < 0 || plane.right > windowWidth || plane.bottom > windowHeight)
            return false;
        if (layer == Layer::Transport) {
            const int expectedWidth = std::clamp(windowWidth - MulDiv(24, dpi, 96), 0, MulDiv(560, dpi, 96));
            if (std::abs(w - expectedWidth) > 1 || h > MulDiv(touch ? 112 : 68, dpi, 96) + 1 ||
                std::abs(plane.left - (windowWidth - plane.right)) > 1 ||
                std::abs(windowHeight - plane.bottom - MulDiv(12, dpi, 96)) > 1)
                return false;
        }
        auto islands = titleIslands(w, h, dpi, view);
        if (layer == Layer::Title) {
            if (playing) {
                if (islands[0].top <= 0 || islands[1].top <= 0 || islands[0].left <= 0 ||
                    islands[1].right >= w || islands[1].left - islands[0].right < MulDiv(50, dpi, 96))
                    return false;
                if (touch && (islands[0].bottom - islands[0].top < MulDiv(44, dpi, 96) ||
                              islands[0].right - islands[0].left < MulDiv(44, dpi, 96)))
                    return false;
            } else if (!IsRectEmpty(&islands[0]) || !IsRectEmpty(&islands[1]))
                return false;
        }
        std::vector<RECT> controls;
        for (auto action : actions) {
            const auto r = bounds(action, layer, w, h, dpi, view);
            if (IsRectEmpty(&r))
                continue;
            if (r.left < 0 || r.top < 0 || r.right > w || r.bottom > h)
                return false;
            int minTarget = MulDiv(44, dpi, 96);
            if (touch && (r.right - r.left < minTarget || r.bottom - r.top < minTarget))
                return false;
            if (playing && layer == Layer::Title &&
                (r.left < islands[1].left || r.right > islands[1].right || r.top < islands[1].top ||
                 r.bottom > islands[1].bottom))
                return false;
            if (playing && action == Action::Decoder && r.right - r.left < MulDiv(94, dpi, 96) - 1)
                return false;
            for (const auto &other : controls) {
                RECT overlap{};
                if (IntersectRect(&overlap, &r, &other))
                    return false;
            }
            controls.push_back(r);
            if (playing || action == Action::Open || layer == Layer::Title) {
                const POINT center{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
                if (hitTest(center, layer, w, h, dpi, view) != action)
                    return false;
                if (touch && (hitTest({r.left + 1, center.y}, layer, w, h, dpi, view) != action ||
                              hitTest({r.right - 2, center.y}, layer, w, h, dpi, view) != action ||
                              hitTest({center.x, r.top + 1}, layer, w, h, dpi, view) != action ||
                              hitTest({center.x, r.bottom - 2}, layer, w, h, dpi, view) != action))
                    return false;
            }
        }
        const auto expected = layer == Layer::Canvas ? (playing ? 0u : 1u) : layer == Layer::Title ? 4u : 9u;
        if (controls.size() != expected)
            return false;
    }
    return true;
}

bool checkDockTransitions(int widthDip, int heightDip, UINT dpi, bool touch) {
    const int width = MulDiv(widthDip, dpi, 96), height = MulDiv(heightDip, dpi, 96);
    constexpr std::array actions{Action::Seek,    Action::Back,       Action::PlayPause,
                                 Action::Forward, Action::Mute,       Action::Volume,
                                 Action::Decoder, Action::Fullscreen, Action::Speed};
    constexpr std::array names{"dock", "seek",   "back",    "play/pause", "forward",
                               "mute", "volume", "decoder", "fullscreen", "speed"};
    // Compare in main-client pixels. Each control's bounds start in dock-local pixels.
    auto geometry = [&](const View &view) {
        std::array<RECT, actions.size() + 1> rects{};
        const RECT dock = band(Layer::Transport, width, height, dpi, view);
        rects[0] = dock;
        for (size_t i = 0; i < actions.size(); ++i) {
            auto r = bounds(actions[i], Layer::Transport, dock.right - dock.left, dock.bottom - dock.top, dpi,
                            view);
            OffsetRect(&r, dock.left, dock.top);
            rects[i + 1] = r;
        }
        return rects;
    };
    View idle;
    idle.touch = touch;
    idle.decoderLabel = L"Decoder";
    const auto baseline = geometry(idle);
    bool stable = true;
    auto compare = [&](const char *state, const View &view) {
        const auto actual = geometry(view);
        const auto badge = band(Layer::RateBadge, width, height, dpi, view);
        if (!EqualRect(&badge, &actual.back())) {
            std::cerr << "Floating and expanded speed targets differ in " << state << '\n';
            stable = false;
        }
        for (size_t i = 0; i < actual.size(); ++i) {
            if (!IsRectEmpty(&actual[i]) && EqualRect(&actual[i], &baseline[i]))
                continue;
            const auto &a = actual[i], &b = baseline[i];
            std::cerr << names[i] << " changed in " << state << ", " << widthDip << 'x' << heightDip
                      << " DIP, " << dpi << " DPI, touch=" << touch << ": idle [" << b.left << ',' << b.top
                      << ',' << b.right << ',' << b.bottom << "] vs [" << a.left << ',' << a.top << ','
                      << a.right << ',' << a.bottom << "]\n";
            stable = false;
            break;
        }
    };
    compare("launch", idle);
    View view = idle;
    view.title = L"Generated fixture";
    view.message = L"Opening media\u2026";
    view.decoderLabel = L"Detecting";
    compare("opening", view);
    view.hasMedia = view.seekable = true;
    view.message.clear();
    view.position = 1;
    view.duration = 120;
    view.decoderLabel = L"Decoder";
    compare("audio only", view);
    view.hasVideo = true;
    view.decoderLabel = L"H/W \u00b7 H.264 High";
    compare("playing video", view);
    view.partialUrl = true;
    compare("partially downloaded video", view);
    view.partialUrl = false;
    view.paused = true;
    compare("paused", view);
    view.focus = Action::Seek;
    view.hot = Action::Seek;
    view.position = 87;
    compare("seeking", view);
    view.range.apply(lp::RangeCommand::SetIn, 12.375);
    compare("one range marker", view);
    view.range.apply(lp::RangeCommand::SetB, 75.625);
    compare("active range", view);
    view.range.apply(lp::RangeCommand::SetOut, 9.125);
    compare("crossed markers", view);
    view.range.apply(lp::RangeCommand::SetEndOfMedia, view.duration);
    compare("end-of-media marker", view);
    view.range.apply(lp::RangeCommand::Clear);
    compare("cleared markers", view);
    view.duration = 7325;
    compare("hour-plus duration", view);
    view.position = 4140;
    compare("hour-plus position", view);
    view.title = L"A long generated source title that must not resize the transport";
    view.decoderLabel = L"S/W \u00b7 HEVC Main 4:4:4 12 Intra, long generated stream profile description";
    compare("long metadata", view);
    view = idle;
    compare("source cleared", view);
    return stable;
}

bool checkNarrowDock(UINT dpi, bool touch, int windowWidthDip) {
    View view;
    view.hasMedia = view.hasVideo = view.seekable = true;
    view.duration = 120;
    view.touch = touch;
    view.rate = L"1.1\u00d7";
    const auto dock =
        band(Layer::Transport, MulDiv(windowWidthDip, dpi, 96), MulDiv(640, dpi, 96), dpi, view);
    const auto width = dock.right - dock.left, height = dock.bottom - dock.top;
    const int minimum = touch ? MulDiv(44, dpi, 96) : 1;
    std::vector<RECT> targets;
    for (const auto action : {Action::Seek, Action::Back, Action::PlayPause, Action::Forward, Action::Mute,
                              Action::Volume, Action::Decoder, Action::Fullscreen, Action::Speed}) {
        const auto r = bounds(action, Layer::Transport, width, height, dpi, view);
        if (r.left < 0 || r.top < 0 || r.right > width || r.bottom > height || r.right - r.left < minimum ||
            r.bottom - r.top < minimum)
            return false;
        const POINT center{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
        if (hitTest(center, Layer::Transport, width, height, dpi, view) != action)
            return false;
        for (const auto &other : targets) {
            RECT overlap{};
            if (IntersectRect(&overlap, &r, &other))
                return false;
        }
        targets.push_back(r);
    }
    // Both ends of the track center the thumb on the actual window's input endpoints.
    // The whole 11-DIP touch thumb (9 DIP on mouse hover) must fit inside the dock.
    const RECT volume = bounds(Action::Volume, Layer::Transport, width, height, dpi, view);
    const int thumbRadius = MulDiv(touch ? 11 : 9, dpi, 192);
    if (volume.left < thumbRadius || width - volume.right < thumbRadius)
        return false;
    return true;
}

std::vector<DWORD> transportPixels(const View &view, int width, int height, UINT dpi) {
    BITMAPINFO bitmap{};
    bitmap.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmap.bmiHeader.biWidth = width;
    bitmap.bmiHeader.biHeight = -height;
    bitmap.bmiHeader.biPlanes = 1;
    bitmap.bmiHeader.biBitCount = 32;
    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc)
        return {};
    void *pixels{};
    auto dib = CreateDIBSection(dc, &bitmap, DIB_RGB_COLORS, &pixels, nullptr, 0);
    std::vector<DWORD> image;
    if (dib && pixels) {
        auto original = SelectObject(dc, dib);
        if (original && original != HGDI_ERROR) {
            paint(dc, Layer::Transport, width, height, dpi, view);
            GdiFlush();
            const auto *begin = static_cast<const DWORD *>(pixels);
            image.assign(begin, begin + width * height);
            SelectObject(dc, original);
        }
    }
    if (dib)
        DeleteObject(dib);
    DeleteDC(dc);
    return image;
}

bool checkTimelineClocks(UINT dpi, bool touch, int windowWidthDip) {
    View view;
    view.touch = touch;
    view.hasMedia = view.hasVideo = view.seekable = true;
    view.duration = 120;
    view.rate = L"1\u00d7";
    const auto dock =
        band(Layer::Transport, MulDiv(windowWidthDip, dpi, 96), MulDiv(400, dpi, 96), dpi, view);
    const int width = dock.right - dock.left, height = dock.bottom - dock.top;
    const RECT seek = bounds(Action::Seek, Layer::Transport, width, height, dpi, view);
    const int margin = MulDiv(12, dpi, 96);
    if (std::abs(seek.left - margin) > 1 || std::abs(width - seek.right - margin) > 1)
        return false;
    std::vector<RECT> controls;
    for (auto a : {Action::Back, Action::Forward, Action::PlayPause, Action::Decoder, Action::Speed,
                   Action::Volume, Action::Mute, Action::Fullscreen})
        controls.push_back(bounds(a, Layer::Transport, width, height, dpi, view));

    // Change each displayed time independently. The thumb also moves when changing elapsed time.
    // Compare the other pixels to check that the two strings actually paint below the rail.
    auto changesOnlyInClock = [&](const auto &before, const auto &after, bool elapsed) {
        if (before.empty() || after.size() != before.size())
            return false;
        size_t ink = 0;
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const auto i = static_cast<size_t>(y) * width + x;
                if (before[i] == after[i])
                    continue;
                if (elapsed && y >= seek.top && y < seek.bottom)
                    continue;
                const POINT point{x, y};
                const bool clocksStack = width < MulDiv(170, dpi, 96);
                const bool inElapsedTime =
                    clocksStack ? y < seek.bottom + MulDiv(18, dpi, 96) : x < width / 2;
                if (y < seek.bottom || elapsed != inElapsedTime ||
                    std::any_of(
                        controls.begin(), controls.end(), [&](const RECT &r) { return PtInRect(&r, point); }))
                    return false;
                ++ink;
            }
        }
        return ink >= 10;
    };
    const auto initial = transportPixels(view, width, height, dpi);
    if (windowWidthDip == 167) {
        // Sample the outside half of the thumb at zero and full volume in the stacked portrait row.
        const RECT volume = bounds(Action::Volume, Layer::Transport, width, height, dpi, view);
        View volumeView = view;
        volumeView.hot = Action::Volume;
        volumeView.volume = 0;
        const auto zero = transportPixels(volumeView, width, height, dpi);
        volumeView.volume = 100;
        const auto full = transportPixels(volumeView, width, height, dpi);
        const int offset = MulDiv(touch ? 4 : 3, dpi, 96);
        const int y = (volume.top + volume.bottom) / 2;
        for (int x : {volume.left - offset, volume.right + offset}) {
            if (x < 0 || x >= width || zero.empty() || full.size() != zero.size())
                return false;
            const auto pixel = static_cast<size_t>(y) * width + x;
            if (zero[pixel] == full[pixel])
                return false;
        }
    }
    view.duration = 7325;
    const auto longVideo = transportPixels(view, width, height, dpi);
    view.position = 3661;
    const auto advanced = transportPixels(view, width, height, dpi);
    view.partialUrl = true;
    view.availableUntil = 3662.375;
    const auto downloading = transportPixels(view, width, height, dpi);
    view.waitingForDownload = true;
    const auto waiting = transportPixels(view, width, height, dpi);
    return changesOnlyInClock(initial, longVideo, false) && changesOnlyInClock(longVideo, advanced, true) &&
           changesOnlyInClock(downloading, waiting, false);
}

bool checkMarkerPictures(UINT dpi, bool touch, bool atEdges) {
    View view;
    view.touch = touch;
    view.duration = 8;
    view.position = 4;
    view.hasMedia = view.hasVideo = view.seekable = true;
    const auto dock = band(Layer::Transport, MulDiv(800, dpi, 96), MulDiv(450, dpi, 96), dpi, view);
    const int width = dock.right - dock.left, height = dock.bottom - dock.top;
    const auto seek = bounds(Action::Seek, Layer::Transport, width, height, dpi, view);
    const auto baseline = transportPixels(view, width, height, dpi);
    view.range.apply(lp::RangeCommand::SetIn, atEdges ? 0 : 2);
    view.range.apply(atEdges ? lp::RangeCommand::SetEndOfMedia : lp::RangeCommand::SetOut, atEdges ? 8 : 6);
    const auto marked = transportPixels(view, width, height, dpi);
    view.range.apply(lp::RangeCommand::Toggle);
    const auto active = transportPixels(view, width, height, dpi);
    if (baseline.empty() || marked.size() != baseline.size() || active.size() != baseline.size())
        return false;
    const int inX = seek.left + (atEdges ? 0 : (seek.right - seek.left) / 4);
    const int outX = atEdges ? seek.right : seek.left + (seek.right - seek.left) * 3 / 4;
    const int middle = (seek.top + seek.bottom) / 2;
    const int radius = MulDiv(9, dpi, 96);
    bool drawIn = false, drawOut = false, activeIn = false, activeOut = false;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const auto i = static_cast<size_t>(y * width + x);
            if (baseline[i] == marked[i] && marked[i] == active[i])
                continue;
            if (y < middle && y >= middle - radius && std::abs(x - inX) <= radius) {
                drawIn |= baseline[i] != marked[i];
                activeIn |= marked[i] != active[i];
            } else if (y > middle && y <= middle + radius && std::abs(x - outX) <= radius) {
                drawOut |= baseline[i] != marked[i];
                activeOut |= marked[i] != active[i];
            } else {
                std::cerr << "Unexpected range paint outside marker regions at " << x << ',' << y << '\n';
                return false;
            }
        }
    return drawIn && drawOut && activeIn && activeOut;
}

int main() {
    if (timeLabel(0.042) != L"00:00.042" || timeLabel(0.084) != L"00:00.084" ||
        timeLabel(3599.9997) != L"1:00:00.000")
        return 1;
    for (UINT dpi : {96u, 120u, 144u, 168u, 192u}) {
        for (bool touch : {false, true})
            for (int width : {120, 167, 240, 310, 360})
                if (!checkNarrowDock(dpi, touch, width) || !checkDockTransitions(width, 640, dpi, touch)) {
                    std::cerr << "Portrait dock targets failed at " << width << " DIP, " << dpi
                              << " DPI, touch=" << touch << '\n';
                    return 1;
                }
        View empty;
        empty.touch = true;
        const SIZE minimum{MulDiv(minimumWindowDip.cx, dpi, 96), MulDiv(minimumWindowDip.cy, dpi, 96)};
        const auto size = WindowAspect(defaultWindowAspect, minimum, {3840, 2160}).minimumSize();
        const auto open = bounds(Action::Open, Layer::Canvas, size.cx, size.cy, dpi, empty);
        const auto dock = band(Layer::Transport, size.cx, size.cy, dpi, empty);
        if (IsRectEmpty(&open) || open.bottom >= dock.top) {
            std::cerr << "The dock covers Open at the minimum window size\n";
            return 1;
        }
        for (int width : {600, 768, 960, 1366}) {
            for (bool touch : {false, true})
                if (!checkDockTransitions(width, 355, dpi, touch))
                    return 1;
            for (bool playing : {false, true}) {
                for (const auto *label :
                     {L"Decoder pending", L"S/W \u00b7 H.264 High 4:2:2",
                      L"H/W \u00b7 HEVC Main 4:4:4 12 Intra",
                      L"S/W \u00b7 A deliberately long format and profile description for an input stream"}) {
                    for (bool touch : {false, true}) {
                        if (!checkLayout(MulDiv(width, dpi, 96), MulDiv(355, dpi, 96), dpi, playing, touch,
                                         label)) {
                            std::cerr << "Control layout failed at " << width << " DIP, " << dpi
                                      << " DPI, playing=" << playing << ", touch=" << touch << '\n';
                            return 1;
                        }
                    }
                }
            }
        }
    }
    Gdiplus::GdiplusStartupInput startup;
    ULONG_PTR token{};
    if (Gdiplus::GdiplusStartup(&token, &startup, nullptr) != Gdiplus::Ok)
        return 1;
    bool painted = true;
    for (UINT dpi : {96u, 168u, 192u})
        for (int width : {167, 360, 600})
            for (bool touch : {false, true})
                if (!checkTimelineClocks(dpi, touch, width)) {
                    std::cerr << "Full-width seek or clock placement failed at " << width
                              << " DIP, DPI=" << dpi << ", touch=" << touch << '\n';
                    painted = false;
                }
    for (UINT dpi : {96u, 192u})
        for (bool touch : {false, true})
            for (bool atEdges : {false, true})
                if (!checkMarkerPictures(dpi, touch, atEdges)) {
                    std::cerr << "Range rail pixels failed at DPI=" << dpi << ", touch=" << touch
                              << ", endpoints=" << atEdges << '\n';
                    painted = false;
                }
    {
        // Passthrough hands volume to the receiver: Mute and Volume stop hit-testing as operable, and
        // repeated paints reuse cached fonts without changing pixels.
        View locked;
        locked.hasMedia = locked.seekable = locked.hasVideo = true;
        locked.duration = 120;
        locked.volumeLocked = true;
        constexpr int w = 960, h = 540;
        const auto dock = band(Layer::Transport, w, h, 96, locked);
        const int dw = dock.right - dock.left, dh = dock.bottom - dock.top;
        for (auto action : {Action::Mute, Action::Volume}) {
            const auto r = bounds(action, Layer::Transport, dw, dh, 96, locked);
            const POINT center{(r.left + r.right) / 2, (r.top + r.bottom) / 2};
            if (hitTest(center, Layer::Transport, dw, dh, 96, locked) != Action::None) {
                std::cerr << "Locked volume control remained operable\n";
                painted = false;
            }
        }
        const auto first = transportPixels(locked, dw, dh, 96);
        const auto second = transportPixels(locked, dw, dh, 96);
        if (first.empty() || first != second) {
            std::cerr << "Cached fonts changed repeated dock pixels\n";
            painted = false;
        }
    }
    releasePaintCache();
    Gdiplus::GdiplusShutdown(token);
    return painted ? 0 : 1;
}
