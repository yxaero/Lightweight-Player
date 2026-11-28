#include "shortcut_editor.hpp"
#include "dialog_style.hpp"
#include "shortcut_dialog.h"
#include "vertical_scroll.hpp"
#include <algorithm>
#include <cwctype>

namespace lp::ui {
namespace {
using namespace commands;
std::wstring textOf(HWND dialog, int id) {
    const int count = GetWindowTextLengthW(GetDlgItem(dialog, id));
    std::wstring text(static_cast<size_t>(count) + 1, L'\0');
    GetDlgItemTextW(dialog, id, text.data(), count + 1);
    text.resize(static_cast<size_t>(count));
    return text;
}
std::wstring lower(std::wstring copy) {
    std::transform(copy.begin(), copy.end(), copy.begin(),
                   [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return copy;
}
struct Dialog {
    ShortcutProfile draft, defaults;
    HWND window{};
    const Entry *selected{};
    bool restore{}, filling{};
    UINT dpi{96};
    theme::PanelFonts fonts{};
    DialogField searchField{}, actions{}, keysField{};

    HWND control(int id) const { return GetDlgItem(window, id); }
    int px(int dips) const { return theme::px(dips, dpi); }

    void sizeWindow(RECT anchor) {
        MONITORINFO monitor{sizeof(MONITORINFO), {}, {}, 0};
        if (!GetMonitorInfoW(MonitorFromRect(&anchor, MONITOR_DEFAULTTONEAREST), &monitor))
            return;
        const RECT work = monitor.rcWork;
        const auto w = std::max(1L, std::min<LONG>(px(652), work.right - work.left - px(16)));
        const auto h = std::max(1L, std::min<LONG>(px(504), work.bottom - work.top - px(16)));
        const auto x =
            std::clamp(anchor.left + (anchor.right - anchor.left - w) / 2, work.left, work.right - w);
        const auto y =
            std::clamp(anchor.top + (anchor.bottom - anchor.top - h) / 2, work.top, work.bottom - h);
        SetWindowPos(window, nullptr, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        theme::roundPanel(window, dpi);
    }
    void layout() {
        RECT client{};
        GetClientRect(window, &client);
        const int w = client.right, h = client.bottom;
        const int inset = std::min({px(22), w / 16, h / 19});
        const int content = w - 2 * inset;
        const int gap = std::min(px(10), w / 35);
        const int caption = std::min(px(24), h / 17);
        const int button = std::min(px(44), h / 9);
        const int heading = std::min(px(32), h / 12);
        const int titleY = inset;
        const int searchY = titleY + heading + gap;
        const int columnsY = searchY + caption + button + gap;
        const int footer = h - inset - button;
        const int errorHeight = std::min(px(40), h / 12);
        const int bottom = footer - errorHeight - gap * 2;
        const int left = (content - gap * 2) * 46 / 100;
        const int right = content - left - gap * 2;
        const int split = inset + left + gap * 2;
        const bool narrow = right < px(212);
        const int editActionsY = bottom - button;
        const int listBottom = narrow ? editActionsY - gap : bottom;
        const auto move = [&](int id, int x, int y, int width, int height) {
            MoveWindow(control(id), x, y, std::max(1, width), std::max(1, height), TRUE);
        };

        fonts.apply(dpi, control(IDC_KEY_TITLE),
                    {control(IDC_KEY_SEARCH_LABEL), control(IDC_KEY_SEARCH), control(IDC_KEY_ACTION_LABEL),
                     control(IDC_KEY_LIST), control(IDC_KEY_DEFAULT_LABEL), control(IDC_KEY_DEFAULT),
                     control(IDC_KEY_EDIT_LABEL), control(IDC_KEY_EDIT), control(IDC_KEY_CLEAR),
                     control(IDC_KEY_RESTORE), control(IDC_KEY_ERROR), control(IDOK), control(IDCANCEL)});
        SendDlgItemMessageW(window, IDC_KEY_LIST, LB_SETITEMHEIGHT, 0, px(40));
        move(IDC_KEY_TITLE, inset, titleY, content, heading);
        move(IDC_KEY_SEARCH_LABEL, inset, searchY, content, caption);
        searchField.place(control(IDC_KEY_SEARCH), inset, searchY + caption, content, button, dpi, true);
        move(IDC_KEY_ACTION_LABEL, inset, columnsY, left, caption);
        const int listY = columnsY + caption;
        actions.place(control(IDC_KEY_LIST), inset, listY, left, std::max(1, listBottom - listY), dpi);
        move(IDC_KEY_DEFAULT_LABEL, split, columnsY, right, caption);
        const int baseline = std::min(px(40), h / 13);
        move(IDC_KEY_DEFAULT, split, listY, right, baseline);
        const int keysLabelY = listY + baseline;
        move(IDC_KEY_EDIT_LABEL, split, keysLabelY, right, caption);
        const int keysY = keysLabelY + caption;
        keysField.place(control(IDC_KEY_EDIT), split, keysY, right, std::max(1, editActionsY - gap - keysY),
                        dpi);
        const int buttonsX = narrow ? inset : split;
        const int buttonsWidth = narrow ? content : right;
        const int clearWidth = std::min(px(76), buttonsWidth / 3);
        move(IDC_KEY_CLEAR, buttonsX, editActionsY, clearWidth, button);
        move(IDC_KEY_RESTORE, buttonsX + clearWidth + gap, editActionsY, buttonsWidth - clearWidth - gap,
             button);
        move(IDC_KEY_ERROR, inset, bottom + gap, content, errorHeight);
        const int actionWidth = std::min(px(92), (content - gap) / 2);
        move(IDOK, w - inset - 2 * actionWidth - gap, footer, actionWidth, button);
        move(IDCANCEL, w - inset - actionWidth, footer, actionWidth, button);
        InvalidateRect(window, nullptr, TRUE);
    }
    void paint(HDC dc) const {
        const auto p = theme::palette();
        theme::panelBackground(window, dc, p);
        for (const auto &field : {searchField, actions, keysField})
            field.paint(dc, dpi, p);
    }
    void drawRow(const DRAWITEMSTRUCT &item) const {
        const auto colors = theme::palette();
        const bool marked = (item.itemState & ODS_SELECTED) != 0;
        HDC dc = item.hDC;
        FillRect(dc, &item.rcItem, theme::brush(dc, colors.field));
        if (marked)
            theme::selectionRow(dc, item.rcItem, dpi, colors);
        const auto *entry =
            item.itemID == static_cast<UINT>(-1) ? nullptr : find(static_cast<int>(item.itemData));
        if (entry) {
            auto label = item.rcItem;
            label.left += px(13);
            label.right -= px(3);
            SetBkMode(dc, TRANSPARENT);
            SetTextColor(dc, marked ? colors.selectedText : colors.text);
            DrawTextW(dc, entry->label, -1, &label,
                      DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        if ((item.itemState & ODS_FOCUS) && !(item.itemState & ODS_NOFOCUSRECT))
            theme::rowFocus(dc, item.rcItem, dpi, colors);
    }
    bool commit() {
        if (!selected)
            return true;
        auto value = textOf(window, IDC_KEY_EDIT);
        if (!restore && value == draft.keyLines(selected->id))
            return true;
        auto next = editKeys(draft, selected->id, restore ? std::nullopt : std::optional(std::move(value)));
        if (!next.error.empty()) {
            SetDlgItemTextW(window, IDC_KEY_ERROR, next.error.c_str());
            return false;
        }
        draft = std::move(next.profile);
        restore = false;
        return true;
    }
    void select() {
        auto index = SendDlgItemMessageW(window, IDC_KEY_LIST, LB_GETCURSEL, 0, 0);
        selected =
            index == LB_ERR
                ? nullptr
                : find(static_cast<int>(SendDlgItemMessageW(window, IDC_KEY_LIST, LB_GETITEMDATA, index, 0)));
        filling = true;
        restore = false;
        std::wstring keys, baseline;
        if (selected) {
            keys = draft.keyLines(selected->id);
            baseline = defaults.label(selected->id);
            if (baseline.empty())
                baseline = L"Unbound";
        }
        SetDlgItemTextW(window, IDC_KEY_DEFAULT, baseline.c_str());
        SetDlgItemTextW(window, IDC_KEY_EDIT, keys.c_str());
        SetDlgItemTextW(window, IDC_KEY_ERROR, L"");
        for (int id : {IDC_KEY_EDIT, IDC_KEY_CLEAR, IDC_KEY_RESTORE})
            EnableWindow(GetDlgItem(window, id), selected != nullptr);
        filling = false;
    }
    void search() {
        auto term = lower(textOf(window, IDC_KEY_SEARCH));
        auto list = GetDlgItem(window, IDC_KEY_LIST);
        SendMessageW(list, LB_RESETCONTENT, 0, 0);
        for (const auto &entry : entries) {
            std::wstring idName(entry.name.begin(), entry.name.end());
            const auto searchText =
                lower(std::wstring(entry.label) + L" " + idName + L" " + draft.label(entry.id));
            if (searchText.find(term) == searchText.npos)
                continue;
            auto row = SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(entry.label));
            if (row >= 0)
                SendMessageW(list, LB_SETITEMDATA, row, entry.id);
        }
        SendMessageW(list, LB_SETCURSEL, 0, 0);
        select();
    }
};
INT_PTR CALLBACK procedure(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    auto *d = reinterpret_cast<Dialog *>(GetWindowLongPtrW(window, DWLP_USER));
    if (msg == WM_INITDIALOG) {
        d = reinterpret_cast<Dialog *>(lp);
        SetWindowLongPtrW(window, DWLP_USER, reinterpret_cast<LONG_PTR>(d));
        d->window = window;
        d->dpi = GetDpiForWindow(window);
        SetDialogDpiChangeBehavior(window, DDC_DISABLE_ALL, DDC_DISABLE_ALL);
        SetWindowTextW(window, L"Edit keyboard shortcuts");
        for (int id : {IDC_KEY_CLEAR, IDC_KEY_RESTORE, IDCANCEL})
            theme::styleButton(d->control(id), theme::ButtonRole::Normal);
        theme::styleButton(d->control(IDOK), theme::ButtonRole::Primary);
        theme::styleVerticalScroll(d->control(IDC_KEY_LIST));
        theme::styleVerticalScroll(d->control(IDC_KEY_EDIT));
        SendDlgItemMessageW(window, IDC_KEY_SEARCH, EM_SETLIMITTEXT, 96, 0);
        SendDlgItemMessageW(window, IDC_KEY_EDIT, EM_SETLIMITTEXT, 384, 0);
        d->search();
        RECT owner{};
        GetWindowRect(GetWindow(window, GW_OWNER), &owner);
        d->sizeWindow(owner);
        d->layout();
        return TRUE;
    }
    if (!d)
        return FALSE;
    switch (msg) {
    case WM_PRINTCLIENT:
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC dc = msg == WM_PAINT ? BeginPaint(window, &paint) : reinterpret_cast<HDC>(wp);
        d->paint(dc);
        if (msg == WM_PAINT)
            EndPaint(window, &paint);
        return TRUE;
    }
    case WM_ERASEBKGND:
        return TRUE;
    case WM_SIZE:
        d->layout();
        return TRUE;
    case WM_DPICHANGED:
        d->dpi = HIWORD(wp);
        d->sizeWindow(*reinterpret_cast<const RECT *>(lp));
        d->layout();
        return TRUE;
    case WM_NCHITTEST: {
        POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        ScreenToClient(window, &point);
        if (point.y >= 0 && point.y < d->px(48)) {
            SetWindowLongPtrW(window, DWLP_MSGRESULT, HTCAPTION);
            return TRUE;
        }
        return FALSE;
    }
    case WM_LBUTTONDOWN:
        return d->searchField.focusAt(lp) || d->actions.focusAt(lp) || d->keysField.focusAt(lp);
    case WM_CTLCOLORLISTBOX:
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC: {
        const auto colors = theme::palette();
        const auto child = reinterpret_cast<HWND>(lp);
        const int id = GetDlgCtrlID(child);
        const bool field = id == IDC_KEY_SEARCH || id == IDC_KEY_LIST || id == IDC_KEY_EDIT;
        const bool muted = id == IDC_KEY_DEFAULT_LABEL || id == IDC_KEY_SEARCH_LABEL ||
                           id == IDC_KEY_EDIT_LABEL || id == IDC_KEY_ACTION_LABEL;
        const auto ink = !IsWindowEnabled(child) ? colors.disabled
                         : id == IDC_KEY_ERROR   ? colors.accent
                         : muted                 ? colors.muted
                                                 : colors.text;
        if (field)
            return fieldColor(wp, ink, colors.field);
        return reinterpret_cast<INT_PTR>(theme::panelLabel(child, reinterpret_cast<HDC>(wp), ink, colors));
    }
    case WM_DRAWITEM: {
        const auto *item = reinterpret_cast<const DRAWITEMSTRUCT *>(lp);
        if (!item || item->CtlID != IDC_KEY_LIST)
            return FALSE;
        d->drawRow(*item);
        return TRUE;
    }
    case WM_SYSCOLORCHANGE:
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        return FALSE;
    case WM_COMMAND:
        break;
    default:
        return FALSE;
    }
    if ((LOWORD(wp) == IDC_KEY_LIST && (HIWORD(wp) == LBN_SETFOCUS || HIWORD(wp) == LBN_KILLFOCUS)) ||
        ((LOWORD(wp) == IDC_KEY_SEARCH || LOWORD(wp) == IDC_KEY_EDIT) &&
         (HIWORD(wp) == EN_SETFOCUS || HIWORD(wp) == EN_KILLFOCUS)))
        InvalidateRect(window, nullptr, FALSE);
    switch (LOWORD(wp)) {
    case IDC_KEY_SEARCH:
        if (HIWORD(wp) == EN_CHANGE && d->commit())
            d->search();
        break;
    case IDC_KEY_LIST:
        if (HIWORD(wp) == LBN_SELCHANGE) {
            if (d->commit())
                d->select();
            else if (d->selected) {
                HWND list = GetDlgItem(window, IDC_KEY_LIST);
                for (int row = 0; row < SendMessageW(list, LB_GETCOUNT, 0, 0); ++row)
                    if (SendMessageW(list, LB_GETITEMDATA, row, 0) == d->selected->id) {
                        SendMessageW(list, LB_SETCURSEL, row, 0);
                        break;
                    }
            }
        }
        break;
    case IDC_KEY_EDIT:
        if (HIWORD(wp) == EN_CHANGE && !d->filling)
            d->restore = false;
        break;
    case IDC_KEY_CLEAR:
        SetDlgItemTextW(window, IDC_KEY_EDIT, L"");
        break;
    case IDC_KEY_RESTORE:
        if (d->selected) {
            SetDlgItemTextW(window, IDC_KEY_EDIT, d->defaults.keyLines(d->selected->id).c_str());
            d->restore = true;
        }
        break;
    case IDOK:
        if (d->commit())
            EndDialog(window, IDOK);
        break;
    case IDCANCEL:
        EndDialog(window, IDCANCEL);
        break;
    default:
        return FALSE;
    }
    return TRUE;
}
} // namespace
std::optional<ShortcutProfile> editShortcuts(HWND owner, const ShortcutProfile &current) {
    auto defaults = parseShortcuts(defaultShortcuts);
    Dialog d{current, changePreset(defaults.profile, current.editor).profile};
    if (DialogBoxParamW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDD_SHORTCUTS), owner, procedure,
                        reinterpret_cast<LPARAM>(&d)) != IDOK)
        return {};
    return std::move(d.draft);
}
} // namespace lp::ui
