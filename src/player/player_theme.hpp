#pragma once

#include <array>
#include <initializer_list>
#include <windows.h>

namespace lp::ui::theme {
// The canvas, panels and popup menus share these sRGB values.
inline constexpr COLORREF charcoal = RGB(23, 30, 38), paper = RGB(241, 242, 239), quiet = RGB(178, 191, 202),
                          amber = RGB(245, 201, 127), edge = RGB(66, 80, 94), inactive = RGB(129, 144, 157);

constexpr unsigned long argb(COLORREF color, BYTE alpha = 255) {
    return (static_cast<unsigned long>(alpha) << 24) | (static_cast<unsigned long>(GetRValue(color)) << 16) |
           (static_cast<unsigned long>(GetGValue(color)) << 8) | GetBValue(color);
}
constexpr COLORREF mix(COLORREF from, COLORREF to, unsigned percent) {
    const auto channel = [percent](unsigned a, unsigned b) {
        return (a * (100 - percent) + b * percent + 50) / 100;
    };
    return RGB(channel(GetRValue(from), GetRValue(to)), channel(GetGValue(from), GetGValue(to)),
               channel(GetBValue(from), GetBValue(to)));
}

struct Palette {
    COLORREF surface, field, hover, pressed, text, muted, disabled, border, accent, onAccent, selection,
        selectedText;
    bool contrast;
    COLORREF sheen, rim;
};
Palette palette();
int px(int dips, UINT dpi);
HFONT createFont(UINT dpi, int sizeDips, int weight = FW_NORMAL);
class PanelFonts {
  public:
    PanelFonts() = default;
    PanelFonts(const PanelFonts &) = delete;
    PanelFonts &operator=(const PanelFonts &) = delete;
    ~PanelFonts();
    void apply(UINT dpi, HWND title, std::initializer_list<HWND> children);

  private:
    HFONT body_{}, heading_{};
    UINT dpi_{};
};
HBRUSH brush(HDC dc, COLORREF color);
// Bounds are the exclusive client-pixel rectangle on the supplied (possibly translated) paint DC.
void roundedFace(HDC dc, const RECT &bounds, float radius, COLORREF top, COLORREF bottom, COLORREF rim,
                 float stroke = 1.f);
void roundedOutline(HDC dc, const RECT &bounds, float radius, COLORREF ink, float stroke = 1.f);
void indicator(HDC dc, const std::array<POINT, 3> &points, COLORREF ink, float stroke = 0.f);
void surfaceBackdrop(HDC dc, RECT bounds, UINT dpi, const Palette &colors);
void panelBackground(HWND window, HDC dc, const Palette &colors);
HBRUSH panelLabel(HWND child, HDC dc, COLORREF ink, const Palette &colors);
void selectionRow(HDC dc, RECT area, UINT dpi, const Palette &colors);
void rowFocus(HDC dc, RECT area, UINT dpi, const Palette &colors);
void roundPanel(HWND window, UINT dpi);

enum class ButtonRole { Normal, Primary, Check };
bool styleButton(HWND button, ButtonRole role);
bool styleOwnerDrawStatic(HWND child);
} // namespace lp::ui::theme
