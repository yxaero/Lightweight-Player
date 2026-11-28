#include "speed_panel.hpp"
#include "commands.hpp"

#include <algorithm>

namespace lp::ui {
namespace {
constexpr wchar_t className[] = L"LightweightPlayerSpeed";
}

bool SpeedPanel::create(HWND parent) {
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = className;
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    window_ = CreateWindowExW(WS_EX_CONTROLPARENT, className, L"Playback speed",
                              WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 1, 1, parent, nullptr,
                              instance, this);
    if (!window_)
        return false;
    auto child = [&](const wchar_t *type, const wchar_t *name, int id, DWORD style) {
        return CreateWindowExW(0, type, name, WS_CHILD | WS_VISIBLE | style, 0, 0, 1, 1, window_,
                               reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, nullptr);
    };
    label_ = child(L"STATIC", L"Playback speed", 1, SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX);
    down_ = child(L"BUTTON", L"\u221210%", commands::slower, BS_PUSHBUTTON | WS_TABSTOP);
    normal_ = child(L"BUTTON", L"Normal speed", commands::normalSpeed, BS_PUSHBUTTON | WS_TABSTOP);
    up_ = child(L"BUTTON", L"+10%", commands::faster, BS_PUSHBUTTON | WS_TABSTOP);
    done_ = child(L"BUTTON", L"Done", IDCANCEL, BS_PUSHBUTTON | WS_TABSTOP);
    if (!label_ || !theme::styleButton(down_, theme::ButtonRole::Normal) ||
        !theme::styleButton(normal_, theme::ButtonRole::Normal) ||
        !theme::styleButton(up_, theme::ButtonRole::Normal) ||
        !theme::styleButton(done_, theme::ButtonRole::Primary)) {
        DestroyWindow(window_);
        return false;
    }
    return true;
}

bool SpeedPanel::show(HWND parent, HWND anchor, UINT dpi, const std::wstring &rate) {
    if (!window_ && !create(parent))
        return false;
    anchor_ = anchor;
    update(rate);
    layout(dpi);
    SetWindowPos(window_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_NOACTIVATE);
    SetFocus(up_);
    return true;
}

void SpeedPanel::layout(UINT dpi) {
    if (!anchor_)
        return;
    dpi_ = dpi;
    fonts_.apply(dpi, label_, {down_, normal_, up_, done_});
    const HWND parent = GetParent(window_);
    RECT area{}, anchor{}, dock{};
    GetClientRect(parent, &area);
    GetWindowRect(anchor_, &anchor);
    GetWindowRect(GetParent(anchor_), &dock);
    MapWindowPoints(nullptr, parent, reinterpret_cast<POINT *>(&anchor), 2);
    MapWindowPoints(nullptr, parent, reinterpret_cast<POINT *>(&dock), 2);
    auto d = [dpi](int value) { return theme::px(value, dpi); };
    const int inset = d(12), gap = d(8), action = d(48);
    const int margin = std::min(d(8), std::max(0, (static_cast<int>(area.bottom) - d(44)) / 2));
    // A very tall or wide picture can make one window dimension smaller than the normal minimum.
    const bool shallow = area.bottom < 2 * margin + 2 * inset + d(44) + gap + action;
    const int w = std::min(d(shallow ? 432 : 304), std::max(1, static_cast<int>(area.right) - 2 * margin));
    const bool narrow = w < d(270) && !shallow;
    const bool column = narrow && w < d(224);
    int h = 2 * inset + d(44) + gap + action;
    if (narrow)
        h = 2 * inset + d(36) + (column ? 4 : 2) * (gap + action);
    if (shallow)
        h = std::clamp(static_cast<int>(area.bottom) - 2 * margin, 1, action + 2 * inset);
    const int x = std::clamp(static_cast<int>(anchor.right) - w, margin,
                             std::max(margin, static_cast<int>(area.right) - w - margin));
    const int y = std::clamp(static_cast<int>(dock.top) - gap - h, margin,
                             std::max(margin, static_cast<int>(area.bottom) - h - margin));
    SetWindowPos(window_, HWND_TOP, x, y, w, h, SWP_NOACTIVATE);
    const int content = w - 2 * inset, done = d(66);
    if (shallow) {
        const int buttonH = std::min(action, h), row = (h - buttonH) / 2;
        const int reset = d(102), step = d(52), start = w - inset - done - reset - 2 * step - 3 * gap;
        MoveWindow(label_, inset, row, std::max(1, start - inset - gap), buttonH, TRUE);
        MoveWindow(down_, start, row, step, buttonH, TRUE);
        MoveWindow(normal_, start + step + gap, row, reset, buttonH, TRUE);
        MoveWindow(up_, w - inset - done - gap - step, row, step, buttonH, TRUE);
        MoveWindow(done_, w - inset - done, row, done, buttonH, TRUE);
    } else if (narrow) {
        MoveWindow(label_, inset, inset, content, d(36), TRUE);
        const int columns = column ? 1 : 2, tile = (content - (columns - 1) * gap) / columns;
        int i = 0;
        for (const HWND button : {down_, up_, normal_, done_}) {
            MoveWindow(button, inset + (i % columns) * (tile + gap),
                       inset + d(36) + gap + (i / columns) * (action + gap), tile, action, TRUE);
            ++i;
        }
    } else {
        MoveWindow(label_, inset, inset, content - gap - done, d(44), TRUE);
        MoveWindow(done_, w - inset - done, inset, done, d(44), TRUE);
        const int side = (content - 2 * gap - d(102)) / 2;
        const int middle = content - 2 * (side + gap), row = inset + d(44) + gap;
        MoveWindow(down_, inset, row, side, action, TRUE);
        MoveWindow(normal_, inset + side + gap, row, middle, action, TRUE);
        MoveWindow(up_, w - inset - side, row, side, action, TRUE);
    }
    const bool valueOnly = shallow || (narrow && content < d(168));
    if (valueOnly_ != valueOnly) {
        valueOnly_ = valueOnly;
        update(rate_);
    }
    theme::roundPanel(window_, dpi_);
}

void SpeedPanel::update(const std::wstring &rate) {
    rate_ = rate;
    if (window_)
        SetWindowTextW(label_, valueOnly_ ? rate_.c_str() : (L"Playback speed  " + rate_).c_str());
}

bool SpeedPanel::visible() const { return anchor_ && IsWindowVisible(window_); }
bool SpeedPanel::owns(HWND target) const {
    return window_ && (target == window_ || IsChild(window_, target));
}

void SpeedPanel::hide(FocusAfterHide after) {
    if (!anchor_)
        return;
    const auto anchor = anchor_;
    anchor_ = nullptr;
    const bool focused = owns(GetFocus());
    ShowWindow(window_, SW_HIDE);
    if (!focused || after == FocusAfterHide::Keep)
        return;
    // Hiding does not move focus. Left on a hidden button, Space would still click it and Escape
    // and Tab would never reach the player.
    if (after == FocusAfterHide::Anchor && IsWindowVisible(anchor) && IsWindowEnabled(anchor))
        SetFocus(anchor);
    else
        SetFocus(GetAncestor(window_, GA_ROOT));
}

bool SpeedPanel::handleMessage(const MSG &message) {
    if (!visible())
        return false;
    if (!owns(message.hwnd)) {
        if (message.message == WM_LBUTTONDOWN || message.message == WM_LBUTTONDBLCLK ||
            message.message == WM_POINTERDOWN || message.message == WM_NCLBUTTONDOWN) {
            hide();
            return true;
        }
        return false;
    }
    if (message.message != WM_KEYDOWN || (GetKeyState(VK_CONTROL) & 0x8000) ||
        (GetKeyState(VK_MENU) & 0x8000))
        return false;
    // Holding Space on the Speed control opens the panel and moves focus to a step button. The
    // auto-repeat must not press that button, or releasing Space changes the speed.
    if (message.wParam == VK_SPACE && (message.lParam & (1L << 30)))
        return true;
    if (message.wParam == VK_ESCAPE) {
        hide();
        return true;
    }
    if (message.wParam == VK_TAB) {
        if (const auto next = GetNextDlgTabItem(window_, GetFocus(), GetKeyState(VK_SHIFT) < 0))
            SetFocus(next);
        return true;
    }
    if (message.wParam == VK_RETURN) {
        if (!(message.lParam & (1L << 30)) && message.hwnd != window_ && message.hwnd != label_)
            SendMessageW(message.hwnd, BM_CLICK, 0, 0);
        return true;
    }
    return false;
}

LRESULT CALLBACK SpeedPanel::proc(HWND w, UINT m, WPARAM wp, LPARAM lp) try {
    auto *self = reinterpret_cast<SpeedPanel *>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (m == WM_NCCREATE) {
        self = static_cast<SpeedPanel *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
        SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (!self)
        return DefWindowProcW(w, m, wp, lp);
    switch (m) {
    case WM_COMMAND:
        if (HIWORD(wp) == BN_CLICKED) {
            if (reinterpret_cast<HWND>(lp) == self->done_)
                self->hide();
            else
                SendMessageW(GetParent(w), WM_COMMAND, wp, lp);
        }
        return 0;
    case WM_CTLCOLORSTATIC: {
        const auto p = theme::palette();
        return reinterpret_cast<LRESULT>(
            theme::panelLabel(reinterpret_cast<HWND>(lp), reinterpret_cast<HDC>(wp), p.text, p));
    }
    case WM_ERASEBKGND:
        return TRUE;
    case WM_PRINTCLIENT:
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        const auto dc = m == WM_PAINT ? BeginPaint(w, &paint) : reinterpret_cast<HDC>(wp);
        theme::panelBackground(w, dc, theme::palette());
        if (m == WM_PAINT)
            EndPaint(w, &paint);
        return 0;
    }
    case WM_THEMECHANGED:
    case WM_SYSCOLORCHANGE:
    case WM_SETTINGCHANGE:
        theme::roundPanel(w, self->dpi_);
        RedrawWindow(w, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        return 0;
    case WM_NCDESTROY:
        self->window_ = self->anchor_ = nullptr;
        SetWindowLongPtrW(w, GWLP_USERDATA, 0);
        break;
    }
    return DefWindowProcW(w, m, wp, lp);
} catch (...) {
    return DefWindowProcW(w, m, wp, lp);
}
} // namespace lp::ui
