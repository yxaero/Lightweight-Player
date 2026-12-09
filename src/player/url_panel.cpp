#include "url_panel.hpp"
#include "clipboard_address.hpp"
#include "direct_url.hpp"
#include "engine.hpp"
#include "url_dialog.h"

#include <algorithm>
#include <commctrl.h>
#include <utility>

namespace lp::ui {
namespace {
constexpr wchar_t instructions[] =
    L"RTMP/RTMPS plays live. HTTP(S) MP4 plays after the full download (64 MiB, 30 seconds).";
} // namespace

const wchar_t *downloadStatus(const PlayerState &state) {
    if (!state.remote || (!state.loading && !state.fetching))
        return nullptr;
    if (state.liveStream)
        return L"Connecting to live stream…";
    if (!state.fetching)
        return L"Opening downloaded video…";
    if (state.reconnecting)
        return L"Reconnecting download…";
    return state.partialUrl ? L"Downloading the rest of the video. Choose Cancel to stop."
                            : L"Downloading video…";
}

bool UrlPanel::show(HWND parent, const PlayerState &state, std::function<void(std::wstring, bool)> submit,
                    std::function<void()> cancel) {
    parent_ = parent;
    submit_ = std::move(submit);
    cancel_ = std::move(cancel);
    if (!window_)
        window_ = CreateDialogParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_DIRECT_URL), parent_,
                                     dialogProc, reinterpret_cast<LPARAM>(this));
    if (!window_ || !address_)
        return false;
    if (!IsWindowVisible(window_)) {
        const auto *status = downloadStatus(state);
        pending_ = status != nullptr;
        errorStatus_ = false;
        reopenedDuringPartial_ = state.partialUrl && state.fetching;
        CheckDlgButton(window_, IDC_URL_EARLY_PLAYBACK, BST_UNCHECKED);
        SetDlgItemTextW(window_, IDC_URL_STATUS, status ? status : instructions);
        EnableWindow(GetDlgItem(window_, IDOK), FALSE);
        EnableWindow(GetDlgItem(window_, IDC_URL_CLEAR), FALSE);
    }
    RECT bounds{};
    GetClientRect(parent_, &bounds);
    layout(bounds, GetDpiForWindow(parent_));
    SetWindowPos(window_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_NOACTIVATE);
    SetFocus(address_);
    return true;
}
void UrlPanel::clearAddress() {
    SetWindowTextW(address_, L"");
    SendMessageW(address_, EM_EMPTYUNDOBUFFER, 0, 0);
}
void UrlPanel::hide() {
    if (!window_ || !IsWindowVisible(window_))
        return;
    const bool restore = owns(GetFocus());
    pending_ = composing_ = false;
    ShowWindow(window_, SW_HIDE);
    clearAddress();
    SetDlgItemTextW(window_, IDC_URL_STATUS, L"");
    if (restore)
        SetFocus(parent_);
}
bool UrlPanel::owns(HWND child) const {
    return window_ && child && (child == window_ || IsChild(window_, child));
}
bool UrlPanel::handleMessage(MSG &message) {
    return owns(message.hwnd) && !composing_ && IsDialogMessageW(window_, &message);
}
void UrlPanel::layout(RECT bounds, UINT dpi) {
    if (!window_)
        return;
    auto px = [dpi](int dip) { return theme::px(dip, dpi); };
    const int width = std::max(1L, bounds.right - bounds.left),
              height = std::max(1L, bounds.bottom - bounds.top);
    const int gutter = std::min({px(12), width / 32, height / 32});
    const int w = std::min(px(456), width - 2 * gutter), h = std::min(px(292), height - 2 * gutter);
    const int x = (width - w) / 2, y = (height - h) / 2;
    const RECT next{x, y, x + w, y + h};
    const bool visible = IsWindowVisible(window_) != FALSE;
    // The player rearranges its video and chrome first, even when this card's bounds stay the same.
    if (EqualRect(&next, &panelBounds_) && dpi_ == dpi) {
        if (visible && GetWindow(window_, GW_HWNDPREV))
            SetWindowPos(window_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        return;
    }
    const bool resize = w != panelBounds_.right - panelBounds_.left ||
                        h != panelBounds_.bottom - panelBounds_.top || dpi != dpi_;
    panelBounds_ = next;
    SetWindowPos(window_, HWND_TOP, x, y, w, h, SWP_NOACTIVATE | (visible ? 0u : SWP_NOZORDER));
    if (!resize)
        return;
    dpi_ = dpi;
    const auto control = [&](int id) { return GetDlgItem(window_, id); };
    fonts_.apply(dpi, control(IDC_URL_TITLE),
                 {address_, control(IDC_URL_LABEL), control(IDC_URL_STATUS), control(IDC_URL_EARLY_PLAYBACK),
                  control(IDOK), control(IDC_URL_CLEAR), control(IDCANCEL)});
    theme::roundPanel(window_, dpi);
    const int inset = std::min({px(20), w / 14, h / 18});
    const int content = std::max(1, w - inset * 2);
    const int title = std::min(px(32), h / 9);
    const int gap = std::min(px(8), h / 32);
    const int label = std::min(px(23), h / 12);
    const int edit = std::min(px(44), h / 6);
    const int button = std::min(px(44), h / 6);
    const int footerY = h - inset - button;
    const int labelY = inset + title + gap;
    const int editY = labelY + label;
    const int optionY = editY + edit + gap / 2;
    const int statusY = optionY + button;
    auto move = [&](int id, int x, int top, int cx, int cy) {
        MoveWindow(GetDlgItem(window_, id), x, top, cx, std::max(cy, 1), TRUE);
    };
    move(IDC_URL_TITLE, inset, inset, content, title);
    move(IDC_URL_LABEL, inset, labelY, content, label);
    field_.place(address_, inset, editY, content, edit, dpi, true);
    move(IDC_URL_EARLY_PLAYBACK, inset, optionY, content, button);
    move(IDC_URL_STATUS, inset, statusY, content, footerY - statusY - gap);
    const int cell = std::min(px(90), std::max(1, (content - 2 * gap) / 3));
    move(IDC_URL_CLEAR, inset, footerY, cell, button);
    move(IDOK, w - inset - 2 * cell - gap, footerY, cell, button);
    move(IDCANCEL, w - inset - cell, footerY, cell, button);
    InvalidateRect(window_, nullptr, FALSE);
}
void UrlPanel::submit() {
    const int length = GetWindowTextLengthW(address_);
    std::wstring address;
    if (length > 0 && length <= addressLimit) {
        address.resize(static_cast<size_t>(length) + 1);
        address.resize(static_cast<size_t>(GetWindowTextW(address_, address.data(), length + 1)));
    }
    const bool live = validRtmpUrl(address);
    if (!live && !validDirectUrl(address)) {
        errorStatus_ = true;
        SetDlgItemTextW(window_, IDC_URL_STATUS,
                        L"Enter an RTMP, RTMPS or direct HTTP(S) MP4 link without a username or password.");
        SetFocus(address_);
        return;
    }
    clearAddress();
    pending_ = true;
    errorStatus_ = false;
    reopenedDuringPartial_ = false;
    SetDlgItemTextW(window_, IDC_URL_STATUS, live ? L"Connecting to live stream…" : L"Downloading video…");
    SetFocus(GetDlgItem(window_, IDCANCEL));
    submit_(std::move(address), !live && IsDlgButtonChecked(window_, IDC_URL_EARLY_PLAYBACK) == BST_CHECKED);
}
void UrlPanel::update(const PlayerState &state) {
    if (!pending_ || !state.remote)
        return;
    if (!state.error.empty()) {
        pending_ = false;
        errorStatus_ = true;
        SetDlgItemTextW(window_, IDC_URL_STATUS, state.error.c_str());
        SetFocus(address_);
    } else if (state.loaded &&
               (!state.fetching || (state.partialUrl && state.playbackStarted && !reopenedDuringPartial_))) {
        pending_ = false;
        if (!GetWindowTextLengthW(address_))
            hide();
        else
            SetDlgItemTextW(window_, IDC_URL_STATUS, instructions);
    } else if (const auto *status = downloadStatus(state))
        SetDlgItemTextW(window_, IDC_URL_STATUS, status);
}
LRESULT CALLBACK UrlPanel::editProc(HWND w, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    auto &self = *reinterpret_cast<UrlPanel *>(data);
    if (m == WM_IME_STARTCOMPOSITION)
        self.composing_ = true;
    if (m == WM_IME_ENDCOMPOSITION || m == WM_KILLFOCUS)
        self.composing_ = false;
    if (m == WM_KEYDOWN && wp == 'A' && (GetKeyState(VK_CONTROL) & 0x8000) &&
        !(GetKeyState(VK_MENU) & 0x8000)) {
        SendMessageW(w, EM_SETSEL, 0, -1);
        return 0;
    }
    if (m == WM_CHAR && wp == 1 && (GetKeyState(VK_CONTROL) & 0x8000))
        return 0;
    if (m == WM_NCDESTROY)
        RemoveWindowSubclass(w, editProc, id);
    return DefSubclassProc(w, m, wp, lp);
}
// Function-try-block: submit/cancel callbacks reach the engine and must not unwind through user32.
INT_PTR CALLBACK UrlPanel::dialogProc(HWND w, UINT m, WPARAM wp, LPARAM lp) try {
    auto *self = reinterpret_cast<UrlPanel *>(GetWindowLongPtrW(w, DWLP_USER));
    if (m == WM_INITDIALOG) {
        self = reinterpret_cast<UrlPanel *>(lp);
        SetWindowLongPtrW(w, DWLP_USER, reinterpret_cast<LONG_PTR>(self));
        SetWindowTextW(w, L"Open URL");
        self->address_ = GetDlgItem(w, IDC_URL_ADDRESS);
        SetDialogDpiChangeBehavior(w, DDC_DISABLE_ALL, DDC_DISABLE_ALL);
        theme::styleButton(GetDlgItem(w, IDOK), theme::ButtonRole::Primary);
        theme::styleButton(GetDlgItem(w, IDC_URL_CLEAR), theme::ButtonRole::Normal);
        theme::styleButton(GetDlgItem(w, IDCANCEL), theme::ButtonRole::Normal);
        theme::styleButton(GetDlgItem(w, IDC_URL_EARLY_PLAYBACK), theme::ButtonRole::Check);
        SendMessageW(self->address_, EM_SETLIMITTEXT, addressLimit + 1, 0);
        SetWindowSubclass(self->address_, editProc, 1, reinterpret_cast<DWORD_PTR>(self));
        return FALSE;
    }
    if (!self)
        return FALSE;
    switch (m) {
    case WM_PRINTCLIENT:
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC dc = m == WM_PAINT ? BeginPaint(w, &paint) : reinterpret_cast<HDC>(wp);
        const auto colors = theme::palette();
        theme::panelBackground(w, dc, colors);
        self->field_.paint(dc, self->dpi_, colors);
        if (m == WM_PAINT)
            EndPaint(w, &paint);
        return TRUE;
    }
    case WM_ERASEBKGND:
        return TRUE;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT: {
        const auto colors = theme::palette();
        const HWND child = reinterpret_cast<HWND>(lp);
        const int id = GetDlgCtrlID(child);
        const bool muted = id == IDC_URL_STATUS || id == IDC_URL_LABEL;
        const auto ink = id == IDC_URL_STATUS && self->errorStatus_ && !colors.contrast ? colors.accent
                         : muted                                                        ? colors.muted
                                                                                        : colors.text;
        if (child == self->address_)
            return fieldColor(wp, ink, colors.field);
        return reinterpret_cast<INT_PTR>(theme::panelLabel(child, reinterpret_cast<HDC>(wp), ink, colors));
    }
    case WM_LBUTTONDOWN:
        return self->field_.focusAt(lp);
    case WM_SYSCOLORCHANGE:
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
        RedrawWindow(w, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        break;
    }
    if (m == WM_COMMAND) {
        switch (LOWORD(wp)) {
        case IDC_URL_ADDRESS:
            if (HIWORD(wp) == EN_CHANGE) {
                const bool hasAddress = GetWindowTextLengthW(self->address_) > 0;
                wchar_t prefix[9]{};
                GetWindowTextW(self->address_, prefix, static_cast<int>(std::size(prefix)));
                const bool stream =
                    _wcsnicmp(prefix, L"rtmp://", 7) == 0 || _wcsnicmp(prefix, L"rtmps://", 8) == 0;
                EnableWindow(GetDlgItem(w, IDC_URL_EARLY_PLAYBACK), !stream);
                EnableWindow(GetDlgItem(w, IDOK), hasAddress);
                EnableWindow(GetDlgItem(w, IDC_URL_CLEAR), hasAddress);
            }
            if (HIWORD(wp) == EN_SETFOCUS || HIWORD(wp) == EN_KILLFOCUS)
                InvalidateRect(w, &self->field_.box, FALSE);
            return TRUE;
        case IDC_URL_CLEAR:
            self->clearAddress();
            SetFocus(self->address_);
            return TRUE;
        case IDOK:
            self->submit();
            return TRUE;
        case IDCANCEL:
            if (self->pending_)
                self->cancel_();
            self->hide();
            return TRUE;
        }
    }
    if (m == WM_NCDESTROY) {
        self->window_ = self->address_ = nullptr;
        self->panelBounds_ = {};
    }
    return FALSE;
} catch (...) {
    return FALSE;
}
} // namespace lp::ui
