#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "media_range.hpp"
#include <array>
#include <string>

namespace lp::ui {

enum class Action {
    None,
    Open,
    OpenMenu,
    PlayPause,
    Back,
    Forward,
    Seek,
    Mute,
    Volume,
    Decoder,
    Fullscreen,
    Minimize,
    Maximize,
    Close,
    Speed
};
enum class Layer { Canvas, Title, Transport, RateBadge };

struct View {
    bool hasMedia{}, paused{}, muted{}, fullscreen{}, maximized{}, seekable{}, hasVideo{};
    bool partialUrl{}, waitingForDownload{}, liveStream{};
    double position{}, duration{}, availableUntil{}, volume{100};
    MediaRange range;
    std::wstring title, decoderLabel, message, notice, rate;
    Action hot{Action::None}, focus{Action::None}, pressed{Action::None};
    unsigned disabledControls{};
    bool touch{};
    bool volumeLocked{}; // Compressed passthrough is active; the receiver owns volume.
};

// Band uses main-client pixels. Painting and control geometry use band-local pixels.
RECT band(Layer layer, int width, int height, UINT dpi, const View &view);
// Title-local rounded regions for active video, ordered identity/drag, then window commands.
std::array<RECT, 2> titleIslands(int width, int height, UINT dpi, const View &view);
RECT bounds(Action action, Layer layer, int width, int height, UINT dpi, const View &view);
Action hitTest(POINT pt, Layer layer, int width, int height, UINT dpi, const View &view);
void paint(HDC dc, Layer layer, int width, int height, UINT dpi, const View &view);
// A top-down 32-bit premultiplied BGRA plane for Windows per-pixel composition.
bool paintAlpha(BYTE *pixels, Layer layer, int width, int height, UINT dpi, const View &view);
// Painting caches GDI+ fonts and string formats. Call before GdiplusShutdown.
void releasePaintCache();

// Glyphs for the Windows taskbar thumbnail buttons, drawn with the dock's strokes.
enum class TaskbarGlyph { PreviousFile, Back, Play, Pause, Forward, NextFile };
// A top-down 32-bit BGRA square with straight alpha, as icon color bitmaps expect.
bool paintTaskbarGlyph(BYTE *pixels, int size, TaskbarGlyph glyph, COLORREF ink);

} // namespace lp::ui
