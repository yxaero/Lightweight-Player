#include "player/corner_metrics.hpp"
#include "player/rounded_path.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <stdexcept>

namespace {
using namespace Gdiplus;

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}

Color pixel(Bitmap &bitmap, int x, int y) {
    Color value;
    require(bitmap.GetPixel(x, y, &value) == Ok, "Could not sample the thumbnail bitmap.");
    return value;
}

Color pattern(int x, int y) {
    return Color(255, static_cast<BYTE>((x * 47 + y * 61) % 256), static_cast<BYTE>((x * 73 + y * 17) % 256),
                 static_cast<BYTE>((x * 37 + y * 97) % 256));
}

void render(Bitmap &target, Bitmap &source, int x, int y, float radius) {
    Graphics canvas(&target);
    require(canvas.SetPageUnit(UnitPixel) == Ok && canvas.Clear(Color::Black) == Ok,
            "Could not prepare the thumbnail paint surface.");
    lp::ui::drawRoundedImage(canvas, source, x, y, radius);
}

void exercise(int dpi) {
    using namespace lp::ui;
    const auto px = [dpi](int dips) { return (dips * dpi + 48) / 96; };
    const int pad = px(4), x = pad, y = pad + 2;
    const int w = px(71), h = px(41);
    const int radius = static_cast<int>(corner::inset(static_cast<float>(px(corner::panel)), pad));
    Bitmap source(w, h, PixelFormat32bppRGB);
    Bitmap target(w + 2 * x, h + 2 * y, PixelFormat32bppRGB);
    {
        Graphics fill(&source);
        require(fill.Clear(Color::White) == Ok, "Could not prepare a white thumbnail.");
    }
    render(target, source, x, y, static_cast<float>(radius));
    std::array<int, 4> partial{};
    for (int v = 0; v < radius; ++v) {
        std::array<int, 4> solid{};
        for (int u = 0; u < radius; ++u) {
            for (size_t i = 0; i < partial.size(); ++i) {
                const int sx = x + (i % 2 ? w - 1 - u : u);
                const int sy = y + (i / 2 ? h - 1 - v : v);
                const auto coverage = pixel(target, sx, sy).GetR();
                partial[i] += coverage > 0 && coverage < 255;
                solid[i] += coverage >= 128;
            }
        }
        const auto [minimum, maximum] = std::minmax_element(solid.begin(), solid.end());
        require(*maximum - *minimum <= 1, "Thumbnail corners differ by more than one physical pixel.");
    }
    require(*std::min_element(partial.begin(), partial.end()) >= 4, "A thumbnail corner lost antialiasing.");
    for (int v = -1; v <= h; ++v)
        require(pixel(target, x - 1, y + v).GetR() == 0 && pixel(target, x + w, y + v).GetR() == 0,
                "The thumbnail spills into a side inset.");
    for (int u = 0; u < w; ++u)
        require(pixel(target, x + u, y - 1).GetR() == 0 && pixel(target, x + u, y + h).GetR() == 0,
                "The thumbnail spills into a horizontal inset.");
    for (int v = 0; v < h; ++v)
        for (int u = 0; u < w; ++u)
            require(source.SetPixel(u, v, pattern(u, v)) == Ok, "Could not prepare the test pattern.");
    render(target, source, x, y, static_cast<float>(radius));
    for (int v = 0; v < h; ++v) {
        for (int u = 0; u < w; ++u) {
            if ((u >= radius && u < w - radius) || (v >= radius && v < h - radius))
                require(pixel(target, x + u, y + v).GetValue() == pattern(u, v).GetValue(),
                        "Painting the cached thumbnail changed, filtered or displaced its interior pixels.");
        }
    }
    std::printf("%d DPI, %d x %d, corner coverage %d/%d/%d/%d\n", dpi, w, h, partial[0], partial[1],
                partial[2], partial[3]);
}
} // namespace

int main() {
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token{};
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok)
        return 1;
    int result = 0;
    try {
        for (int dpi : {96, 120, 144, 168, 192, 288})
            exercise(dpi);
    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what());
        result = 1;
    }
    Gdiplus::GdiplusShutdown(token);
    return result;
}
