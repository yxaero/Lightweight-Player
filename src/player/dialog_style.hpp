#pragma once

#include "corner_metrics.hpp"
#include "player_theme.hpp"

#include <algorithm>
#include <windowsx.h>

namespace lp::ui {
// Let EDIT and LISTBOX keep their native accessibility, keyboard and text behavior.
// The dialog paints the padding around each native field and makes it clickable.
struct DialogField {
    HWND child{};
    RECT box{};

    void place(HWND control, int x, int y, int w, int h, UINT dpi, bool singleLine = false) {
        box = {x, y, x + w, y + h};
        child = control;
        const int side = std::min(theme::px(10, dpi), std::max(0, (w - 1) / 4));
        int vertical = theme::px(5, dpi);
        if (singleLine) {
            HDC dc = GetDC(child);
            if (dc) {
                const auto old =
                    SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(child, WM_GETFONT, 0, 0)));
                TEXTMETRICW metrics{};
                if (GetTextMetricsW(dc, &metrics))
                    vertical = (h - metrics.tmHeight - 2) / 2;
                SelectObject(dc, old);
                ReleaseDC(child, dc);
            }
        }
        vertical = std::clamp(vertical, 0, std::max(0, (h - 1) / 2));
        MoveWindow(child, x + side, y + vertical, std::max(1, w - side * 2), std::max(1, h - vertical * 2),
                   TRUE);
    }
    void paint(HDC dc, UINT dpi, const theme::Palette &p) const {
        const bool focus = child && GetFocus() == child;
        const float stroke = focus ? std::max(2.f, 1.5f * dpi / 96.f) : 1.f;
        theme::roundedFace(dc, box, static_cast<float>(theme::px(corner::field, dpi)), p.field, p.field,
                           focus ? p.accent : p.border, stroke);
    }
    bool focusAt(LPARAM point) const {
        const POINT p{GET_X_LPARAM(point), GET_Y_LPARAM(point)};
        if (!PtInRect(&box, p) || !IsWindowEnabled(child))
            return false;
        SetFocus(child);
        return true;
    }
};

inline INT_PTR fieldColor(WPARAM wp, COLORREF text, COLORREF fill) {
    const auto dc = reinterpret_cast<HDC>(wp);
    SetTextColor(dc, text);
    SetBkColor(dc, fill);
    return reinterpret_cast<INT_PTR>(theme::brush(dc, fill));
}
} // namespace lp::ui
