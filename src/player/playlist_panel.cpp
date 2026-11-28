#include "playlist_panel.hpp"
#include "vertical_scroll.hpp"

#include <algorithm>
#include <commctrl.h>
#include <utility>

namespace lp::ui {
namespace {
constexpr wchar_t panelClass[] = L"LightweightPlayerPlaylist";
int scaled(int value, UINT dpi) { return MulDiv(value, static_cast<int>(dpi), 96); }
} // namespace

PlaylistPanel::~PlaylistPanel() {
    if (panel_)
        DestroyWindow(panel_);
}
bool PlaylistPanel::create(HWND parent, std::function<void(size_t)> activate, std::function<void()> dismiss) {
    parent_ = parent;
    activate_ = std::move(activate);
    dismiss_ = std::move(dismiss);
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.lpfnWndProc = panelProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = panelClass;
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    panel_ = CreateWindowExW(WS_EX_CONTROLPARENT, panelClass, L"Playlist",
                             WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 1, 1, parent, nullptr,
                             instance, this);
    if (!panel_)
        return false;
    auto child = [&](const wchar_t *type, const wchar_t *name, DWORD style) {
        return CreateWindowExW(0, type, name, WS_CHILD | WS_VISIBLE | style, 0, 0, 1, 1, panel_, nullptr,
                               instance, nullptr);
    };
    title_ = child(L"STATIC", L"Playlist is empty", SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX);
    list_ = child(L"LISTBOX", L"Playlist",
                  WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_HASSTRINGS | LBS_OWNERDRAWFIXED |
                      LBS_NOINTEGRALHEIGHT);
    play_ = child(L"BUTTON", L"Play selected", WS_TABSTOP | BS_PUSHBUTTON);
    close_ = child(L"BUTTON", L"Close playlist", WS_TABSTOP | BS_PUSHBUTTON);
    if (!title_ || !theme::styleVerticalScroll(list_) ||
        !theme::styleButton(play_, theme::ButtonRole::Primary) ||
        !theme::styleButton(close_, theme::ButtonRole::Normal) ||
        !SetWindowSubclass(list_, keyProc, 1, reinterpret_cast<DWORD_PTR>(this)) ||
        !SetWindowSubclass(play_, keyProc, 1, reinterpret_cast<DWORD_PTR>(this)) ||
        !SetWindowSubclass(close_, keyProc, 1, reinterpret_cast<DWORD_PTR>(this))) {
        DestroyWindow(panel_);
        return false;
    }
    EnableWindow(play_, FALSE);
    return true;
}
bool PlaylistPanel::insert(size_t row) {
    // Native list item names also identify the playing item to assistive technology.
    const auto name = playing_ == row ? L"Playing  ·  " + labels_[row] : labels_[row];
    return SendMessageW(list_, LB_INSERTSTRING, row, reinterpret_cast<LPARAM>(name.c_str())) ==
           static_cast<LRESULT>(row);
}
void PlaylistPanel::listUnavailable() {
    labels_.clear();
    playing_.reset();
    SendMessageW(list_, LB_RESETCONTENT, 0, 0);
    SetWindowTextW(title_, L"Playlist unavailable");
    EnableWindow(play_, FALSE);
}
void PlaylistPanel::setRows(const std::vector<std::wstring> &labels, std::optional<size_t> playing) {
    if (!list_)
        return;
    if (labels_ == labels) {
        setPlaying(playing);
        return;
    }
    labels_ = labels;
    playing_ = playing && *playing < labels_.size() ? playing : std::nullopt;
    SendMessageW(list_, WM_SETREDRAW, FALSE, 0);
    SendMessageW(list_, LB_RESETCONTENT, 0, 0);
    SetWindowTextW(title_, labels_.empty() ? L"Playlist is empty" : L"Playlist");
    for (size_t i = 0; i < labels_.size(); ++i)
        if (!insert(i)) {
            listUnavailable();
            break;
        }
    if (!labels_.empty())
        SendMessageW(list_, LB_SETCURSEL, playing_.value_or(0), 0);
    EnableWindow(play_, !labels_.empty());
    SendMessageW(list_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(list_, nullptr, TRUE);
    if (visible())
        layout(area_, dpi_);
}
void PlaylistPanel::setPlaying(std::optional<size_t> playing) {
    if (!list_)
        return;
    if (playing && *playing >= labels_.size())
        playing.reset();
    if (playing == playing_)
        return;
    const auto old = std::exchange(playing_, playing);
    const auto selection = SendMessageW(list_, LB_GETCURSEL, 0, 0);
    const auto top = SendMessageW(list_, LB_GETTOPINDEX, 0, 0);
    SendMessageW(list_, WM_SETREDRAW, FALSE, 0);
    for (const auto row : {old, playing})
        if (row) {
            SendMessageW(list_, LB_DELETESTRING, *row, 0);
            if (!insert(*row)) {
                listUnavailable();
                break;
            }
        }
    if (!labels_.empty()) {
        SendMessageW(list_, LB_SETCURSEL, selection, 0);
        SendMessageW(list_, LB_SETTOPINDEX, top, 0);
    }
    SendMessageW(list_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(list_, nullptr, TRUE);
}
void PlaylistPanel::layout(RECT area, UINT dpi) {
    if (!panel_)
        return;
    area_ = area;
    dpi_ = dpi ? dpi : 96;
    fonts_.apply(dpi_, title_, {list_, play_, close_});
    if (SendMessageW(list_, LB_GETITEMHEIGHT, 0, 0) != scaled(44, dpi_))
        SendMessageW(list_, LB_SETITEMHEIGHT, 0, scaled(44, dpi_));
    auto d = [&](int value) { return scaled(value, dpi_); };
    const int w = std::max(1L, area.right - area.left), h = std::max(1L, area.bottom - area.top);
    const int gap = std::min(d(12), std::min(w, h) / 12);
    const int top = h >= d(300) ? d(54) : gap, bottom = h >= d(300) ? d(66) : gap;
    const auto rows = static_cast<int>(std::clamp<size_t>(labels_.size(), 1, 7));
    const int panelW = std::min(d(372), w - 2 * gap);
    // Leave the native list a full 44-DIP row per entry inside the padded well.
    const int panelH = std::min(4 * d(16) + (2 + rows) * d(44) + 2 * d(5), h - top - bottom);
    SetWindowPos(panel_, HWND_TOP, area.right - gap - panelW,
                 area.top + top + (h - top - bottom - panelH) / 2, panelW, panelH, SWP_NOACTIVATE);
    const int inset = std::min(d(16), std::min(panelW, panelH) / 10);
    const int bodyW = std::max(1, panelW - 2 * inset);
    const int actionH = std::min(d(44), (panelH - 2 * inset) / 3);
    const int closeW = std::min(d(108), bodyW / 2);
    MoveWindow(title_, inset, inset, bodyW - closeW, actionH, TRUE);
    MoveWindow(close_, panelW - inset - closeW, inset, closeW, actionH, TRUE);
    const int listY = actionH + 2 * inset, playY = panelH - inset - actionH;
    listField_.place(list_, inset, listY, bodyW, std::max(1, playY - inset - listY), dpi_);
    MoveWindow(play_, inset, playY, bodyW, actionH, TRUE);
    InvalidateRect(panel_, nullptr, FALSE);
}
void PlaylistPanel::show() {
    if (!panel_)
        return;
    SetWindowPos(panel_, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_NOACTIVATE);
    if (!labels_.empty())
        SendMessageW(list_, LB_SETCURSEL, playing_.value_or(0), 0);
    SetFocus(labels_.empty() ? close_ : list_);
}
void PlaylistPanel::hide() {
    if (!panel_)
        return;
    const bool restoreFocus = owns(GetFocus());
    ShowWindow(panel_, SW_HIDE);
    if (restoreFocus)
        SetFocus(parent_);
}
bool PlaylistPanel::visible() const { return panel_ && IsWindowVisible(panel_); }
bool PlaylistPanel::owns(HWND focus) const { return panel_ && (panel_ == focus || IsChild(panel_, focus)); }
void PlaylistPanel::activateSelected() {
    const auto selected = SendMessageW(list_, LB_GETCURSEL, 0, 0);
    if (selected >= 0 && static_cast<size_t>(selected) < labels_.size())
        activate_(static_cast<size_t>(selected));
}
// Function-try-blocks keep exceptions from activation callbacks from unwinding through user32.
LRESULT CALLBACK PlaylistPanel::keyProc(HWND w, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id,
                                        DWORD_PTR ref) try {
    auto &self = *reinterpret_cast<PlaylistPanel *>(ref);
    if (m == WM_KEYDOWN && !(GetKeyState(VK_CONTROL) & 0x8000) && !(GetKeyState(VK_MENU) & 0x8000)) {
        if (wp == VK_ESCAPE || wp == VK_RETURN) {
            if (!(lp & (1L << 30))) {
                if (wp == VK_ESCAPE || w == self.close_)
                    self.dismiss_();
                else
                    self.activateSelected();
            }
            return 0;
        }
        if (wp == VK_TAB) {
            const bool back = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
            auto next = GetNextDlgTabItem(self.panel_, w, back);
            if (next)
                SetFocus(next);
            return 0;
        }
    }
    if (m == WM_CHAR && (wp == VK_ESCAPE || wp == VK_RETURN || wp == VK_TAB))
        return 0;
    if (m == WM_NCDESTROY)
        RemoveWindowSubclass(w, keyProc, id);
    return DefSubclassProc(w, m, wp, lp);
} catch (...) {
    return DefSubclassProc(w, m, wp, lp);
}
LRESULT CALLBACK PlaylistPanel::panelProc(HWND w, UINT m, WPARAM wp, LPARAM lp) try {
    auto *self = reinterpret_cast<PlaylistPanel *>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (m == WM_NCCREATE) {
        self = static_cast<PlaylistPanel *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
        SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (!self)
        return DefWindowProcW(w, m, wp, lp);
    switch (m) {
    case WM_COMMAND: {
        const auto control = reinterpret_cast<HWND>(lp);
        if (control == self->close_ && HIWORD(wp) == BN_CLICKED)
            self->dismiss_();
        else if ((control == self->list_ && HIWORD(wp) == LBN_DBLCLK) ||
                 (control == self->play_ && HIWORD(wp) == BN_CLICKED))
            self->activateSelected();
        else if (control == self->list_ && (HIWORD(wp) == LBN_SETFOCUS || HIWORD(wp) == LBN_KILLFOCUS))
            InvalidateRect(w, &self->listField_.box, FALSE);
        return 0;
    }
    case WM_LBUTTONDOWN:
        if (self->listField_.focusAt(lp))
            return 0;
        break;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORLISTBOX: {
        const auto dc = reinterpret_cast<HDC>(wp);
        const auto p = theme::palette();
        if (m == WM_CTLCOLORSTATIC)
            return reinterpret_cast<LRESULT>(theme::panelLabel(reinterpret_cast<HWND>(lp), dc, p.text, p));
        SetBkColor(dc, p.field);
        SetTextColor(dc, p.text);
        return reinterpret_cast<LRESULT>(theme::brush(dc, p.field));
    }
    case WM_ERASEBKGND:
        return TRUE;
    case WM_PRINTCLIENT:
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        const auto dc = m == WM_PAINT ? BeginPaint(w, &paint) : reinterpret_cast<HDC>(wp);
        const auto p = theme::palette();
        theme::panelBackground(w, dc, p);
        self->listField_.paint(dc, self->dpi_, p);
        if (m == WM_PAINT)
            EndPaint(w, &paint);
        return 0;
    }
    case WM_SIZE:
        theme::roundPanel(w, self->dpi_);
        InvalidateRect(w, nullptr, FALSE);
        break;
    case WM_SYSCOLORCHANGE:
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
        RedrawWindow(w, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        break;
    case WM_MEASUREITEM:
        reinterpret_cast<MEASUREITEMSTRUCT *>(lp)->itemHeight = scaled(44, self->dpi_);
        return TRUE;
    case WM_DRAWITEM: {
        auto &item = *reinterpret_cast<DRAWITEMSTRUCT *>(lp);
        if (item.CtlType != ODT_LISTBOX)
            break;
        const bool selected = (item.itemState & ODS_SELECTED) != 0;
        const auto p = theme::palette();
        FillRect(item.hDC, &item.rcItem, theme::brush(item.hDC, p.field));
        if (selected)
            theme::selectionRow(item.hDC, item.rcItem, self->dpi_, p);
        if (item.itemID < self->labels_.size()) {
            RECT text = item.rcItem;
            InflateRect(&text, -scaled(13, self->dpi_), 0);
            const auto &label = self->labels_[item.itemID];
            const auto name = self->playing_ == item.itemID ? L"Playing  ·  " + label : label;
            SetTextColor(item.hDC, selected ? p.selectedText : p.text);
            SetBkMode(item.hDC, TRANSPARENT);
            DrawTextW(item.hDC, name.c_str(), -1, &text,
                      DT_NOPREFIX | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        }
        if (item.itemID < self->labels_.size() && (item.itemState & ODS_FOCUS) &&
            !(item.itemState & ODS_NOFOCUSRECT))
            theme::rowFocus(item.hDC, item.rcItem, self->dpi_, p);
        return TRUE;
    }
    case WM_NCDESTROY:
        self->panel_ = self->title_ = self->list_ = self->play_ = self->close_ = nullptr;
        SetWindowLongPtrW(w, GWLP_USERDATA, 0);
        break;
    }
    return DefWindowProcW(w, m, wp, lp);
} catch (...) {
    return DefWindowProcW(w, m, wp, lp);
}
} // namespace lp::ui
