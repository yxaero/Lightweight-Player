#pragma once

#include "player_theme.hpp"

#include <algorithm>
#include <commctrl.h>
#include <uxtheme.h>

namespace lp::ui::theme {
namespace scroll_detail {
// Paint only the existing nonclient bar. Windows still owns scrolling, thumb tracking and accessibility.
inline bool paint(HWND window, HDC supplied, const Palette &colors) {
    if (!(GetWindowLongPtrW(window, GWL_STYLE) & WS_VSCROLL) || !IsWindowVisible(window))
        return false;
    if (colors.contrast)
        return false;
    SCROLLBARINFO info{};
    info.cbSize = sizeof(info);
    RECT bounds{};
    if (!GetScrollBarInfo(window, OBJID_VSCROLL, &info) ||
        (info.rgstate[0] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_OFFSCREEN)) ||
        !GetWindowRect(window, &bounds))
        return false;
    RECT bar = info.rcScrollBar;
    OffsetRect(&bar, -bounds.left, -bounds.top);
    HDC dc = supplied ? supplied : GetWindowDC(window);
    if (!dc)
        return false;
    const int saved = SaveDC(dc);
    IntersectClipRect(dc, bar.left, bar.top, bar.right, bar.bottom);
    FillRect(dc, &bar, brush(dc, colors.field));
    SCROLLINFO range{};
    range.cbSize = sizeof(range);
    range.fMask = SIF_RANGE | SIF_PAGE;
    const bool scrollable = !(info.rgstate[0] & STATE_SYSTEM_UNAVAILABLE) &&
                            (!GetScrollInfo(window, SB_VERT, &range) ||
                             static_cast<long long>(range.nMax) - range.nMin >= std::max(1u, range.nPage));
    const UINT dpi = GetDpiForWindow(window);
    const int center = (bar.left + bar.right) / 2;
    const int arrow = std::max(1, px(3, dpi));
    const int button = std::min<LONG>(info.dxyLineButton, (bar.bottom - bar.top) / 2);
    if (scrollable && button > 0) {
        const auto drawArrow = [&](int y, int dir, DWORD state) {
            indicator(dc,
                      {{{center - arrow, y - dir * arrow / 2},
                        {center + arrow, y - dir * arrow / 2},
                        {center, y + dir * arrow}}},
                      state & STATE_SYSTEM_UNAVAILABLE ? colors.disabled
                      : state & STATE_SYSTEM_PRESSED   ? colors.accent
                                                       : colors.muted);
        };
        drawArrow(bar.top + button / 2, -1, info.rgstate[1]);
        drawArrow(bar.bottom - button / 2, 1, info.rgstate[5]);
    }
    if (scrollable && info.xyThumbBottom > info.xyThumbTop &&
        !(info.rgstate[3] & (STATE_SYSTEM_INVISIBLE | STATE_SYSTEM_UNAVAILABLE))) {
        // Match the native bar's odd/even width so the two side gutters stay exactly equal.
        const LONG gutter = std::max(0L, (bar.right - bar.left - px(7, dpi) + 1) / 2);
        const auto ink = info.rgstate[3] & STATE_SYSTEM_PRESSED ? colors.accent : colors.muted;
        const RECT thumb{bar.left + gutter, bar.top + info.xyThumbTop, bar.right - gutter,
                         bar.top + info.xyThumbBottom};
        roundedFace(dc, thumb, (thumb.right - thumb.left) * .5f, ink, ink, ink, 0);
    }
    RestoreDC(dc, saved);
    if (!supplied)
        ReleaseDC(window, dc);
    return true;
}

inline LRESULT CALLBACK procedure(HWND window, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id,
                                  DWORD_PTR previousContrast) {
    if (msg == WM_NCDESTROY)
        RemoveWindowSubclass(window, procedure, id);
    if (msg == WM_NCPAINT || msg == WM_PRINT || msg == WM_THEMECHANGED || msg == WM_SETTINGCHANGE ||
        msg == WM_SYSCOLORCHANGE) {
        const auto colors = palette();
        if (static_cast<bool>(previousContrast) != colors.contrast) {
            // SetWindowTheme sends WM_THEMECHANGED synchronously. Store the new mode before calling it.
            SetWindowSubclass(window, procedure, id, colors.contrast);
            SetWindowTheme(window, colors.contrast ? nullptr : L"", colors.contrast ? nullptr : L"");
        }
        if (msg == WM_NCPAINT && paint(window, nullptr, colors))
            return 0; // These borderless controls have only the native scrollbar in their nonclient area.
        if (msg == WM_PRINT && (lp & PRF_NONCLIENT) && !colors.contrast) {
            const auto dc = reinterpret_cast<HDC>(wp);
            const int saved = SaveDC(dc);
            const auto result = DefSubclassProc(window, msg, wp, lp);
            if (saved)
                RestoreDC(dc, saved);
            paint(window, dc, colors);
            return result;
        }
    }
    const auto result = DefSubclassProc(window, msg, wp, lp);
    switch (msg) {
    case WM_PAINT:
    case WM_NCMOUSEMOVE:
    case WM_NCMOUSELEAVE:
    case WM_NCLBUTTONDOWN:
    case WM_NCLBUTTONUP:
    case WM_VSCROLL:
    case WM_MOUSEWHEEL:
    case WM_KEYDOWN:
    case WM_CHAR:
    case WM_SIZE:
    case WM_SETTEXT:
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
    case WM_CAPTURECHANGED:
    case EM_LINESCROLL:
    case EM_SCROLLCARET:
    case LB_SETTOPINDEX:
    case LB_SETCURSEL:
        paint(window, nullptr, palette());
        break;
    }
    return result;
}
} // namespace scroll_detail

inline bool styleVerticalScroll(HWND window) {
    if (!window)
        return false;
    const bool contrast = palette().contrast;
    // Prevent the v6 visual-style renderer from repainting its light nonclient gutter after our paint.
    if (!contrast)
        SetWindowTheme(window, L"", L"");
    return SetWindowSubclass(window, scroll_detail::procedure, 1, contrast) != FALSE;
}
} // namespace lp::ui::theme
