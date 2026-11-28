#include "player_theme.hpp"
#include "corner_metrics.hpp"
#include "rounded_path.hpp"

#include <algorithm>
#include <array>
#include <commctrl.h>

namespace lp::ui::theme {
Palette palette() {
    HIGHCONTRASTW settings{sizeof(HIGHCONTRASTW), 0, nullptr};
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(settings), &settings, 0) &&
        (settings.dwFlags & HCF_HIGHCONTRASTON)) {
        const auto window = GetSysColor(COLOR_WINDOW), text = GetSysColor(COLOR_WINDOWTEXT);
        const auto selected = GetSysColor(COLOR_HIGHLIGHT), selectedText = GetSysColor(COLOR_HIGHLIGHTTEXT);
        return {window, window,   selected,     selected, text,         text, GetSysColor(COLOR_GRAYTEXT),
                text,   selected, selectedText, selected, selectedText, true, window,
                text};
    }
    return {charcoal, RGB(21, 28, 36), RGB(51, 65, 79),   RGB(31, 42, 54),
            paper,    quiet,           inactive,          edge,
            amber,    charcoal,        RGB(61, 52, 39),   paper,
            false,    RGB(43, 57, 71), RGB(106, 127, 145)};
}
int px(int dips, UINT dpi) { return MulDiv(dips, static_cast<int>(dpi ? dpi : 96), 96); }
HFONT createFont(UINT dpi, int sizeDips, int weight) {
    NONCLIENTMETRICSW metrics{};
    metrics.cbSize = sizeof(metrics);
    LOGFONTW font{};
    if (SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi))
        font = metrics.lfMessageFont;
    else
        lstrcpynW(font.lfFaceName, L"Segoe UI", LF_FACESIZE);
    font.lfHeight = -px(sizeDips, dpi);
    font.lfWeight = weight;
    return CreateFontIndirectW(&font);
}
HBRUSH brush(HDC dc, COLORREF color) {
    SetDCBrushColor(dc, color);
    return static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
}
PanelFonts::~PanelFonts() {
    if (heading_)
        DeleteObject(heading_);
    if (body_)
        DeleteObject(body_);
}
void PanelFonts::apply(UINT dpi, HWND title, std::initializer_list<HWND> children) {
    if (dpi_ == dpi && body_ && heading_)
        return;
    dpi_ = dpi;
    const auto body = createFont(dpi, 14), heading = createFont(dpi, 17, FW_SEMIBOLD);
    const auto fallback = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    for (const auto child : children)
        SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(body ? body : fallback), TRUE);
    SendMessageW(title, WM_SETFONT, reinterpret_cast<WPARAM>(heading ? heading : fallback), TRUE);
    if (body_)
        DeleteObject(body_);
    if (heading_)
        DeleteObject(heading_);
    body_ = body;
    heading_ = heading;
}
namespace {
void gradient(HDC dc, const RECT &r, COLORREF top, COLORREF bottom) {
    const auto vertex = [](LONG x, LONG y, COLORREF c) -> TRIVERTEX {
        return {x,
                y,
                static_cast<COLOR16>(GetRValue(c) * 257),
                static_cast<COLOR16>(GetGValue(c) * 257),
                static_cast<COLOR16>(GetBValue(c) * 257),
                0};
    };
    TRIVERTEX stops[]{vertex(r.left, r.top, top), vertex(r.right, r.bottom, bottom)};
    GRADIENT_RECT span{0, 1};
    if (!GdiGradientFill(dc, stops, 2, &span, 1, GRADIENT_FILL_RECT_V))
        FillRect(dc, &r, brush(dc, bottom));
}

// Keep Win32's actual child controls and paint into the DC it supplied. GDI+ blends coverage into
// the existing pixels, so curved fills and their strokes share an edge even on a glass gradient.
bool paintRound(HDC dc, const RECT &r, float radius, bool filled, COLORREF top, COLORREF bottom, COLORREF rim,
                float stroke) {
    using namespace Gdiplus;
    const REAL inset = stroke * .5f;
    const RectF box(static_cast<REAL>(r.left) + inset, static_cast<REAL>(r.top) + inset,
                    static_cast<REAL>(r.right - r.left) - stroke,
                    static_cast<REAL>(r.bottom - r.top) - stroke);
    if (box.Width <= 0 || box.Height <= 0)
        return true;
    Graphics graphics(dc);
    if (graphics.SetPageUnit(UnitPixel) != Ok || graphics.SetSmoothingMode(SmoothingModeAntiAlias) != Ok)
        return false;
    graphics.SetPixelOffsetMode(PixelOffsetModeHalf);
    GraphicsPath path;
    roundedPath(path, box, std::max(0.f, radius - inset));
    if (filled) {
        if (top == bottom) {
            SolidBrush fill(Color(argb(top)));
            if (graphics.FillPath(&fill, &path) != Ok)
                return false;
        } else {
            LinearGradientBrush fill(box, Color(argb(top)), Color(argb(bottom)), LinearGradientModeVertical);
            if (graphics.FillPath(&fill, &path) != Ok)
                return false;
        }
    }
    if (stroke <= 0)
        return true;
    Pen edge(Color(argb(rim)), stroke);
    return graphics.DrawPath(&edge, &path) == Ok;
}
void fallbackRound(HDC dc, const RECT &r, float radius, HBRUSH fill, COLORREF rim) {
    const auto oldBrush = SelectObject(dc, fill);
    const auto oldPen = SelectObject(dc, GetStockObject(DC_PEN));
    const auto oldColor = SetDCPenColor(dc, rim);
    const auto diameter = static_cast<int>(radius * 2);
    RoundRect(dc, r.left, r.top, r.right, r.bottom, diameter, diameter);
    SetDCPenColor(dc, oldColor);
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
}
} // namespace
void roundedFace(HDC dc, const RECT &r, float radius, COLORREF top, COLORREF bottom, COLORREF rim,
                 float stroke) {
    if (!paintRound(dc, r, radius, true, top, bottom, rim, stroke))
        fallbackRound(dc, r, radius, brush(dc, bottom), rim);
}
void roundedOutline(HDC dc, const RECT &r, float radius, COLORREF ink, float stroke) {
    if (!paintRound(dc, r, radius, false, 0, 0, ink, stroke))
        fallbackRound(dc, r, radius, static_cast<HBRUSH>(GetStockObject(NULL_BRUSH)), ink);
}
void indicator(HDC dc, const std::array<POINT, 3> &points, COLORREF ink, float stroke) {
    using namespace Gdiplus;
    {
        Graphics graphics(dc);
        if (graphics.SetPageUnit(UnitPixel) == Ok &&
            graphics.SetSmoothingMode(SmoothingModeAntiAlias) == Ok) {
            graphics.SetPixelOffsetMode(PixelOffsetModeHalf);
            std::array<Point, 3> vertices;
            for (size_t i = 0; i < points.size(); ++i)
                vertices[i] = Point(points[i].x, points[i].y);
            if (stroke > 0) {
                Pen pen(Color(argb(ink)), stroke);
                pen.SetLineJoin(LineJoinRound);
                pen.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
                if (graphics.DrawLines(&pen, vertices.data(), static_cast<INT>(vertices.size())) == Ok)
                    return;
            } else {
                SolidBrush fill(Color(argb(ink)));
                if (graphics.FillPolygon(&fill, vertices.data(), static_cast<INT>(vertices.size())) == Ok)
                    return;
            }
        }
    }
    const int saved = SaveDC(dc);
    SelectObject(dc, GetStockObject(DC_PEN));
    SetDCPenColor(dc, ink);
    if (stroke > 0)
        Polyline(dc, points.data(), static_cast<int>(points.size()));
    else {
        SelectObject(dc, brush(dc, ink));
        Polygon(dc, points.data(), static_cast<int>(points.size()));
    }
    RestoreDC(dc, saved);
}

void surfaceBackdrop(HDC dc, RECT bounds, UINT dpi, const Palette &p) {
    if (!p.contrast) {
        RECT header = bounds;
        header.bottom = std::min(header.bottom, header.top + px(116, dpi));
        gradient(dc, header, p.sheen, p.surface);
        bounds.top = header.bottom;
    }
    FillRect(dc, &bounds, brush(dc, p.surface));
}
namespace {
// Render the panel-relative reflection behind the child, including when printed into an independent DC.
void childBackdrop(HWND child, HDC dc, const Palette &p) {
    const HWND parent = GetParent(child);
    RECT bounds{}, client{};
    GetClientRect(child, &client);
    GetClientRect(parent, &bounds);
    MapWindowPoints(parent, child, reinterpret_cast<POINT *>(&bounds), 2);
    const int saved = SaveDC(dc);
    if (!saved) {
        FillRect(dc, &client, brush(dc, p.surface));
        return;
    }
    IntersectClipRect(dc, client.left, client.top, client.right, client.bottom);
    surfaceBackdrop(dc, bounds, GetDpiForWindow(child), p);
    RestoreDC(dc, saved);
}

void paintButton(HWND w, HDC dc, ButtonRole role, bool hot, const Palette &p) {
    const int saved = SaveDC(dc);
    RECT box{};
    GetClientRect(w, &box);
    const UINT dpi = GetDpiForWindow(w);
    const auto d = [dpi](int value) { return px(value, dpi); };
    const auto state = SendMessageW(w, BM_GETSTATE, 0, 0);
    const auto cues = SendMessageW(w, WM_QUERYUISTATE, 0, 0);
    const bool enabled = IsWindowEnabled(w) != FALSE;
    const bool focus = GetFocus() == w && !(cues & UISF_HIDEFOCUS);
    const bool pressed = enabled && (state & BST_PUSHED);
    const bool primary = role == ButtonRole::Primary && enabled;
    auto fill = !enabled ? p.field : pressed ? p.pressed : hot ? p.hover : p.field;
    auto ink = enabled ? p.text : p.disabled;
    if (primary) {
        fill = pressed ? mix(p.accent, p.onAccent, 14) : hot ? mix(p.accent, p.text, 22) : p.accent;
        ink = p.onAccent;
    }
    childBackdrop(w, dc, p);
    auto text = box;
    const bool check = role == ButtonRole::Check;
    const float faceRadius = static_cast<float>(d(corner::control));
    if (check) {
        if (hot || pressed)
            roundedFace(dc, box, faceRadius, fill, fill, fill, 0);
        const int side = std::min<LONG>(d(18), box.bottom);
        const int top = (box.bottom - side) / 2;
        RECT mark{d(7), top, d(7) + side, top + side};
        const bool checked = SendMessageW(w, BM_GETCHECK, 0, 0) == BST_CHECKED;
        const auto square = checked ? (enabled ? p.accent : p.disabled) : p.field;
        roundedFace(dc, mark, static_cast<float>(d(corner::chip)), square, square,
                    checked ? square : p.muted);
        if (checked) {
            indicator(dc,
                      {{{mark.left + side / 5, top + side / 2},
                        {mark.left + side * 2 / 5, top + side * 7 / 10},
                        {mark.left + side * 4 / 5, top + side * 3 / 10}}},
                      p.onAccent, std::max(1.f, dpi / 48.f));
        }
        text.left = mark.right + d(10);
    } else {
        const auto top = primary ? mix(fill, p.text, 23) : mix(fill, p.rim, enabled && !pressed ? 28 : 14);
        const auto bottom = primary ? fill : mix(fill, p.sheen, 15);
        roundedFace(dc, box, faceRadius, top, bottom, primary ? top : hot && enabled ? p.rim : p.border);
    }
    if (focus) {
        RECT ring = box;
        const int inset = d(2);
        InflateRect(&ring, -inset, -inset);
        roundedOutline(dc, ring, corner::inset(faceRadius, static_cast<float>(inset)),
                       primary ? p.onAccent : p.accent, std::max(1.f, dpi / 96.f));
    }
    const auto font = reinterpret_cast<HFONT>(SendMessageW(w, WM_GETFONT, 0, 0));
    if (font)
        SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, ink);
    std::array<wchar_t, 256> label{};
    GetWindowTextW(w, label.data(), static_cast<int>(label.size()));
    DrawTextW(dc, label.data(), -1, &text,
              DT_SINGLELINE | DT_VCENTER | (check ? DT_LEFT : DT_CENTER) |
                  ((cues & UISF_HIDEACCEL) ? DT_HIDEPREFIX : 0));
    RestoreDC(dc, saved);
}

LRESULT CALLBACK buttonProc(HWND w, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    // Native BUTTON owns capture, check state, keyboard activation, accessibility and dialog defaults.
    const auto role = static_cast<ButtonRole>(data & 3);
    const bool hot = (data & 4) != 0;
    if (msg == WM_PAINT || msg == WM_PRINTCLIENT || msg == WM_PRINT || msg == WM_ERASEBKGND) {
        const auto colors = palette();
        if (!colors.contrast) {
            if (msg == WM_ERASEBKGND)
                return TRUE;
            if (msg == WM_PRINT && (!(lp & PRF_CLIENT) || ((lp & PRF_CHECKVISIBLE) && !IsWindowVisible(w))))
                return 0;
            PAINTSTRUCT paint{};
            const bool own = msg == WM_PAINT;
            HDC dc = own ? BeginPaint(w, &paint) : reinterpret_cast<HDC>(wp);
            if (dc)
                paintButton(w, dc, role, hot, colors);
            if (own)
                EndPaint(w, &paint);
            return 0;
        }
    }
    bool repaint = false;
    if (msg == WM_MOUSEMOVE && !hot) {
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, w, 0};
        if (TrackMouseEvent(&track))
            repaint = SetWindowSubclass(w, buttonProc, id, data | 4) != FALSE;
    } else if (msg == WM_MOUSELEAVE && hot) {
        repaint = SetWindowSubclass(w, buttonProc, id, data & ~DWORD_PTR{4}) != FALSE;
    }
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(w, buttonProc, id);
    const auto result = DefSubclassProc(w, msg, wp, lp);
    switch (msg) {
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
    case BM_SETSTATE:
    case BM_SETCHECK:
    case WM_ENABLE:
    case WM_UPDATEUISTATE:
    case WM_SETTEXT:
    case WM_THEMECHANGED:
    case WM_SETTINGCHANGE:
    case WM_SYSCOLORCHANGE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_CAPTURECHANGED:
    case WM_CANCELMODE:
        repaint = true;
        break;
    case BM_SETSTYLE:
    case WM_SETFONT:
        repaint = LOWORD(lp) != 0;
        break;
    case WM_KEYDOWN:
    case WM_KEYUP:
        repaint = wp == VK_SPACE;
        break;
    }
    // Classic BUTTON can draw directly into its DC during these messages without issuing WM_PAINT.
    // Restore the themed surface before control returns to the input loop, including during a held press.
    if (repaint && IsWindowVisible(w) && !palette().contrast)
        RedrawWindow(w, nullptr, nullptr, RDW_INVALIDATE | RDW_NOERASE | RDW_UPDATENOW);
    return result;
}
LRESULT CALLBACK ownerDrawStaticProc(HWND child, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR) {
    if (msg == WM_ERASEBKGND)
        return TRUE;
    if (msg == WM_PAINT || msg == WM_PRINTCLIENT || msg == WM_PRINT) {
        if (msg == WM_PRINT && (!(lp & PRF_CLIENT) || ((lp & PRF_CHECKVISIBLE) && !IsWindowVisible(child))))
            return 0;
        PAINTSTRUCT ps{};
        DRAWITEMSTRUCT item{};
        item.CtlType = ODT_STATIC;
        item.CtlID = static_cast<UINT>(GetDlgCtrlID(child));
        item.itemAction = ODA_DRAWENTIRE;
        item.itemState = IsWindowEnabled(child) ? 0 : ODS_DISABLED;
        item.hwndItem = child;
        item.hDC = msg == WM_PAINT ? BeginPaint(child, &ps) : reinterpret_cast<HDC>(wp);
        GetClientRect(child, &item.rcItem);
        if (item.hDC)
            SendMessageW(GetParent(child), WM_DRAWITEM, item.CtlID, reinterpret_cast<LPARAM>(&item));
        if (msg == WM_PAINT)
            EndPaint(child, &ps);
        return 0;
    }
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(child, ownerDrawStaticProc, id);
    return DefSubclassProc(child, msg, wp, lp);
}
} // namespace

void panelBackground(HWND window, HDC dc, const Palette &p) {
    RECT r{};
    GetClientRect(window, &r);
    const int saved = SaveDC(dc);
    const auto dpi = GetDpiForWindow(window);
    surfaceBackdrop(dc, r, dpi, p);
    // The physical-pixel inset separates the bright keyline from the composited outer edge.
    if (!p.contrast)
        InflateRect(&r, -1, -1);
    const auto radius = p.contrast ? 0 : std::max(0, px(corner::panel, dpi) - 1);
    roundedOutline(dc, r, static_cast<float>(radius), p.border);
    if (!p.contrast) {
        // A single illuminated upper edge, kept clear of content and focus rings.
        IntersectClipRect(dc, r.left, r.top, r.right, r.top + radius);
        roundedOutline(dc, r, static_cast<float>(radius), p.rim);
    }
    RestoreDC(dc, saved);
}
HBRUSH panelLabel(HWND child, HDC dc, COLORREF ink, const Palette &p) {
    childBackdrop(child, dc, p);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, ink);
    return static_cast<HBRUSH>(GetStockObject(NULL_BRUSH));
}
void selectionRow(HDC dc, RECT area, UINT dpi, const Palette &p) {
    if (p.contrast) {
        FillRect(dc, &area, brush(dc, p.selection));
        return;
    }
    const int saved = SaveDC(dc);
    InflateRect(&area, -px(3, dpi), -px(1, dpi));
    roundedFace(dc, area, static_cast<float>(px(corner::row, dpi)), mix(p.selection, p.accent, 8),
                p.selection, mix(p.selection, p.accent, 16));
    const LONG middle = (area.top + area.bottom) / 2;
    const RECT marker{area.left + px(3, dpi), middle - px(6, dpi), area.left + px(5, dpi),
                      middle + px(6, dpi)};
    roundedFace(dc, marker, (marker.right - marker.left) * .5f, p.accent, p.accent, p.accent, 0);
    RestoreDC(dc, saved);
}
void rowFocus(HDC dc, RECT area, UINT dpi, const Palette &colors) {
    if (colors.contrast) {
        DrawFocusRect(dc, &area);
        return;
    }
    InflateRect(&area, -px(3, dpi), -px(1, dpi));
    roundedOutline(dc, area, static_cast<float>(px(corner::row, dpi)), colors.accent,
                   std::max(1.f, dpi / 96.f));
}
bool styleButton(HWND button, ButtonRole role) {
    return button && SetWindowSubclass(button, buttonProc, 1, static_cast<DWORD_PTR>(role));
}
bool styleOwnerDrawStatic(HWND child) { return child && SetWindowSubclass(child, ownerDrawStaticProc, 1, 0); }
} // namespace lp::ui::theme
