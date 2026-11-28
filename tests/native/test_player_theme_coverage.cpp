#include "player/player_theme.hpp"
#include "player/rounded_path.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <stdexcept>

namespace {
void require(bool result, const char *reason) {
    if (!result)
        throw std::runtime_error(reason);
}

struct Raster {
    static constexpr int side = 160;
    HDC dc{};
    HBITMAP bitmap{};
    HGDIOBJ old{};
    DWORD *pixels{};

    void create() {
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = side;
        info.bmiHeader.biHeight = -side;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        dc = CreateCompatibleDC(nullptr);
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, reinterpret_cast<void **>(&pixels), nullptr, 0);
        require(dc && bitmap && pixels, "Could not allocate the DIB for the themed control.");
        old = SelectObject(dc, bitmap);
        require(old && old != HGDI_ERROR, "Could not select the control's backing bitmap.");
    }
    ~Raster() {
        if (old && old != HGDI_ERROR)
            SelectObject(dc, old);
        if (bitmap)
            DeleteObject(bitmap);
        if (dc)
            DeleteDC(dc);
    }
    void clear() { std::fill_n(pixels, side * side, 0u); }
    DWORD at(int x, int y) const { return pixels[y * side + x] & 0xffffff; }
};

void exercise(Raster &control, Raster &printed, UINT dpi) {
    using namespace lp::ui::theme;
    const auto d = [dpi](int value) { return px(value, dpi); };
    const RECT box{d(4), d(4), d(64), d(36)};
    const float radius = static_cast<float>(d(10));
    const COLORREF white = RGB(255, 255, 255);
    const auto face = [&](HDC dc) { roundedFace(dc, box, radius, white, white, white, 0); };
    control.clear();
    face(control.dc);
    int intermediate = 0;
    for (int y = box.top; y < box.top + d(10); ++y)
        for (int x = box.left; x < box.left + d(10); ++x) {
            const DWORD rgb = control.at(x, y);
            intermediate += rgb > 0 && rgb < 0xffffff;
        }
    require(intermediate >= 4, "A rounded corner lost its fractional edge coverage.");
    require(control.at(d(20), d(20)) == 0xffffff && control.at(box.left, box.top) == 0,
            "The corner or interior of the rounded control has the wrong fill.");

    // Win32 can supply a translated DC for a child print and a partial invalidation clip.
    constexpr int offsetX = 7, offsetY = 11;
    const int clipLeft = d(14);
    printed.clear();
    const int saved = SaveDC(printed.dc);
    require(saved != 0, "Could not save the print DC state.");
    SetViewportOrgEx(printed.dc, offsetX, offsetY, nullptr);
    IntersectClipRect(printed.dc, clipLeft, 0, box.right, box.bottom);
    face(printed.dc);
    RestoreDC(printed.dc, saved);
    for (int y = 0; y < Raster::side; ++y)
        for (int x = 0; x < Raster::side; ++x) {
            const int u = x - offsetX, v = y - offsetY;
            const auto expected =
                u >= clipLeft && u < box.right && v >= 0 && v < box.bottom ? control.at(u, v) : 0;
            require(printed.at(x, y) == expected, "A translated or clipped print moved the vector artwork.");
        }

    control.clear();
    indicator(control.dc, {{{d(6), d(12)}, {d(14), d(19)}, {d(28), d(5)}}}, white, dpi / 48.f);
    int smooth = 0, solid = 0;
    for (int y = 0; y < d(24); ++y)
        for (int x = 0; x < d(32); ++x) {
            const auto rgb = control.at(x, y);
            smooth += rgb > 0 && rgb < 0xffffff;
            solid += rgb == 0xffffff;
        }
    require(smooth >= 4 && solid >= 2, "The checkmark lost its smooth edge or solid stroke.");
    std::printf("%u DPI: %d corner and %d checkmark pixels with fractional coverage.\n", dpi, intermediate,
                smooth);
}
} // namespace

int main() {
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token{};
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok)
        return 1;
    int result = 0;
    try {
        Raster control, printed;
        control.create();
        printed.create();
        for (const UINT dpi : {96u, 144u, 192u})
            exercise(control, printed, dpi);
    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what());
        result = 1;
    }
    Gdiplus::GdiplusShutdown(token);
    return result;
}
