#include "notice_dialog.h"
#include "dialog_style.hpp"
#include "vertical_scroll.hpp"

namespace lp::ui {
namespace {
struct Notice {
    const wchar_t *title;
    const wchar_t *message;
    theme::PanelFonts fonts;
    DialogField field;
    UINT dpi = 96;

    void layout(HWND dialog, RECT anchor) {
        MONITORINFO monitor{sizeof(MONITORINFO), {}, {}, 0};
        if (!GetMonitorInfoW(MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST), &monitor))
            return;
        const auto px = [&](int dips) { return theme::px(dips, dpi); };
        RECT work = monitor.rcWork;
        const int margin =
            std::min<LONG>(px(8), std::min(work.right - work.left, work.bottom - work.top) / 16);
        InflateRect(&work, -margin, -margin);
        const int w = std::min<LONG>(px(460), work.right - work.left);
        const int maxH = std::min<LONG>(px(460), work.bottom - work.top);
        const int pad = std::min({px(16), w / 12, maxH / 14});
        const int gap = std::min(px(8), maxH / 20);
        const int heading = std::min(px(30), maxH / 6), button = std::min(px(44), maxH / 6);
        const int content = w - 2 * pad, bodyY = pad + heading + gap;
        const int fixedHeight = bodyY + gap + button + pad;
        const int maxBody = std::max(1, maxH - fixedHeight);
        HWND label = GetDlgItem(dialog, IDC_NOTICE_TITLE), body = GetDlgItem(dialog, IDC_NOTICE_BODY);
        HWND ok = GetDlgItem(dialog, IDOK);
        fonts.apply(dpi, label, {body, ok});

        // Count lines in the real EDIT. Its word wrapping handles unbroken tokens and explicit newlines.
        field.place(body, pad, bodyY, content, maxBody, dpi);
        int lineHeight = px(20);
        if (HDC dc = GetDC(body)) {
            const auto old = SelectObject(dc, reinterpret_cast<HFONT>(SendMessageW(body, WM_GETFONT, 0, 0)));
            TEXTMETRICW tm{};
            if (GetTextMetricsW(dc, &tm))
                lineHeight = std::max(1L, tm.tmHeight);
            SelectObject(dc, old);
            ReleaseDC(body, dc);
        }
        const auto lines = std::clamp<LRESULT>(SendMessageW(body, EM_GETLINECOUNT, 0, 0), 1,
                                               1 + maxBody / std::max(1, lineHeight));
        const int bodyHeight = std::min(maxBody, 2 * px(5) + px(4) + static_cast<int>(lines) * lineHeight);
        const int h = fixedHeight + bodyHeight;
        const LONG x =
            std::clamp(anchor.left + (anchor.right - anchor.left - w) / 2, work.left, work.right - w);
        const LONG y =
            std::clamp(anchor.top + (anchor.bottom - anchor.top - h) / 2, work.top, work.bottom - h);
        SetWindowPos(dialog, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        MoveWindow(label, pad, pad, content, heading, TRUE);
        field.place(body, pad, bodyY, content, bodyHeight, dpi);
        const int buttonW = std::min(px(88), content);
        MoveWindow(ok, w - pad - buttonW, h - pad - button, buttonW, button, TRUE);
        theme::roundPanel(dialog, dpi);
        InvalidateRect(dialog, nullptr, FALSE);
    }
};

INT_PTR CALLBACK noticeProc(HWND dialog, UINT message, WPARAM wp, LPARAM lp) {
    auto *notice = reinterpret_cast<Notice *>(GetWindowLongPtrW(dialog, DWLP_USER));
    if (message == WM_INITDIALOG) {
        notice = reinterpret_cast<Notice *>(lp);
        SetWindowLongPtrW(dialog, DWLP_USER, reinterpret_cast<LONG_PTR>(notice));
        notice->dpi = GetDpiForWindow(dialog);
        SetDialogDpiChangeBehavior(dialog, DDC_DISABLE_ALL, DDC_DISABLE_ALL);
        SetWindowTextW(dialog, notice->title);
        SetDlgItemTextW(dialog, IDC_NOTICE_TITLE, notice->title);
        SetDlgItemTextW(dialog, IDC_NOTICE_BODY, notice->message);
        theme::styleButton(GetDlgItem(dialog, IDOK), theme::ButtonRole::Primary);
        theme::styleVerticalScroll(GetDlgItem(dialog, IDC_NOTICE_BODY));
        RECT owner{};
        GetWindowRect(GetWindow(dialog, GW_OWNER), &owner);
        notice->layout(dialog, owner);
        SetFocus(GetDlgItem(dialog, IDOK));
        return FALSE;
    }
    if (!notice)
        return FALSE;
    switch (message) {
    case WM_ERASEBKGND:
        return TRUE;
    case WM_PAINT:
    case WM_PRINTCLIENT: {
        PAINTSTRUCT ps{};
        HDC dc = message == WM_PAINT ? BeginPaint(dialog, &ps) : reinterpret_cast<HDC>(wp);
        const auto p = theme::palette();
        theme::panelBackground(dialog, dc, p);
        notice->field.paint(dc, notice->dpi, p);
        if (message == WM_PAINT)
            EndPaint(dialog, &ps);
        return TRUE;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT: {
        const auto p = theme::palette();
        const auto child = reinterpret_cast<HWND>(lp);
        if (GetDlgCtrlID(child) == IDC_NOTICE_BODY)
            return fieldColor(wp, p.text, p.field);
        return reinterpret_cast<INT_PTR>(theme::panelLabel(child, reinterpret_cast<HDC>(wp), p.text, p));
    }
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK || LOWORD(wp) == IDCANCEL) {
            EndDialog(dialog, LOWORD(wp));
            return TRUE;
        }
        if (LOWORD(wp) == IDC_NOTICE_BODY && (HIWORD(wp) == EN_SETFOCUS || HIWORD(wp) == EN_KILLFOCUS))
            InvalidateRect(dialog, &notice->field.box, FALSE);
        break;
    case WM_CLOSE:
        EndDialog(dialog, IDCANCEL);
        return TRUE;
    case WM_LBUTTONDOWN:
        return notice->field.focusAt(lp);
    case WM_NCHITTEST: {
        POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(dialog, &point);
        if (point.y >= 0 && point.y < theme::px(42, notice->dpi)) {
            SetWindowLongPtrW(dialog, DWLP_MSGRESULT, HTCAPTION);
            return TRUE;
        }
        break;
    }
    case WM_DPICHANGED:
        notice->dpi = HIWORD(wp);
        notice->layout(dialog, *reinterpret_cast<const RECT *>(lp));
        return TRUE;
    case WM_THEMECHANGED:
    case WM_SYSCOLORCHANGE:
    case WM_SETTINGCHANGE:
        RedrawWindow(dialog, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        break;
    }
    return FALSE;
}
} // namespace

void showNotice(HWND owner, const wchar_t *title, const wchar_t *message) {
    Notice notice{title, message, {}, {}};
    if (DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_PLAYER_NOTICE), owner, noticeProc,
                        reinterpret_cast<LPARAM>(&notice)) == -1)
        MessageBoxW(owner, message, title, MB_OK | MB_ICONINFORMATION);
}
} // namespace lp::ui
