#include "popup_menu.hpp"
#include "player_theme.hpp"

#include <commctrl.h>
#include <dwmapi.h>
#include <oleacc.h>

#include <algorithm>
#include <deque>
#include <string_view>

namespace lp::ui {
namespace {
constexpr UINT finishArrows = WM_APP + 0x6a;
std::wstring_view title(const std::wstring &text) {
    return std::wstring_view(text).substr(0, text.find(L'\t'));
}
std::wstring_view shortcut(const std::wstring &text) {
    const auto tab = text.find(L'\t');
    return tab == text.npos ? std::wstring_view{} : std::wstring_view(text).substr(tab + 1);
}

void textIn(HDC dc, std::wstring_view text, RECT rect, UINT flags, COLORREF color) {
    if (text.empty() || rect.right <= rect.left)
        return;
    SetTextColor(dc, color);
    DrawTextW(dc, text.data(), static_cast<int>(text.size()), &rect,
              DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | flags);
}

wchar_t accessKey(std::wstring_view text) {
    for (size_t i = 0; i + 1 < text.size(); ++i) {
        if (text[i] == L'&') {
            if (text[i + 1] != L'&')
                return text[i + 1];
            ++i;
        }
    }
    return text.empty() ? 0 : text.front();
}
} // namespace

struct Popup::Row {
    // Windows accessibility uses this documented prefix to read an owner-drawn row's full name.
    MSAAMENUINFO accessible{};
    const Popup *parent{};
    std::wstring text;
    bool separator{}, information{}, heading{};
};

struct Popup::Style {
    const UINT dpi;
    const bool touch;
    const theme::Palette colors = theme::palette();
    HFONT font{}, heading{};
    HBRUSH background{};
    HDC measure{};
    HWND lastPopup{};
    int maxWidth{};
    // Menu itemData and the MSAA strings must remain valid while any nested popup is open.
    std::deque<Row> rows;

    Style(HWND owner, UINT dots, bool touchInput) : dpi(dots), touch(touchInput) {
        font = theme::createFont(dpi, 13);
        heading = theme::createFont(dpi, 13, FW_SEMIBOLD);
        background = CreateSolidBrush(colors.surface);
        measure = CreateCompatibleDC(nullptr);
        MONITORINFO monitor{sizeof(MONITORINFO), {}, {}, 0};
        maxWidth = px(520);
        if (GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &monitor))
            maxWidth =
                std::min(maxWidth, static_cast<int>(monitor.rcWork.right - monitor.rcWork.left) - px(24));
    }
    ~Style() {
        if (measure)
            DeleteDC(measure);
        if (background)
            DeleteObject(background);
        if (font)
            DeleteObject(font);
        if (heading)
            DeleteObject(heading);
    }
    // USER still owns the menu, hit testing and shadow. Ask DWM for the small
    // native menu radius as soon as its actual popup HWND becomes available.
    void roundPopup(HWND window) {
        if (!window || window == lastPopup || colors.contrast ||
            GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId())
            return;
        wchar_t name[16]{};
        if (!GetClassNameW(window, name, 16) || lstrcmpW(name, L"#32768") != 0)
            return;
        lastPopup = window;
        const DWM_WINDOW_CORNER_PREFERENCE preference = DWMWCP_ROUNDSMALL;
        DwmSetWindowAttribute(window, DWMWA_WINDOW_CORNER_PREFERENCE, &preference, sizeof(preference));
    }
    int px(int dips) const { return theme::px(dips, dpi); }
    HGDIOBJ typeface(bool isHeading) const {
        const auto face = isHeading && heading ? heading : font;
        return face ? static_cast<HGDIOBJ>(face) : GetStockObject(DEFAULT_GUI_FONT);
    }
    int width(std::wstring_view value, bool isHeading = false, UINT flags = 0) const {
        if (!measure || value.empty())
            return 0;
        SelectObject(measure, typeface(isHeading));
        RECT box{};
        DrawTextW(measure, value.data(), static_cast<int>(value.size()), &box,
                  DT_SINGLELINE | DT_CALCRECT | flags);
        return box.right;
    }
    const Row *find(ULONG_PTR data) const {
        const auto it = std::find_if(rows.begin(), rows.end(), [data](const Row &r) {
            return reinterpret_cast<ULONG_PTR>(&r) == data;
        });
        return it == rows.end() ? nullptr : &*it;
    }
    void draw(const Row &row, const DRAWITEMSTRUCT &item) const {
        const HDC dc = item.hDC;
        const RECT area = item.rcItem;
        const int saved = SaveDC(dc);
        if (!saved)
            return;
        IntersectClipRect(dc, area.left, area.top, area.right, area.bottom);
        SetBkMode(dc, TRANSPARENT);
        // All rows sample one reflection anchored to the top of the menu, including nested menus.
        const RECT body{area.left, 0, area.right, std::max<LONG>(area.bottom, px(116))};
        theme::surfaceBackdrop(dc, body, dpi, colors);
        const LONG middle = (area.top + area.bottom) / 2;
        if (row.separator) {
            const RECT line{area.left + px(12), middle, area.right - px(12), middle + std::max(1, px(1))};
            FillRect(dc, &line, theme::brush(dc, colors.border));
        } else {
            const bool disabled = (item.itemState & (ODS_GRAYED | ODS_DISABLED)) != 0;
            const bool highlighted = (item.itemState & (ODS_SELECTED | ODS_HOTLIGHT)) != 0;
            const bool selected = !disabled && highlighted;
            if (selected)
                theme::selectionRow(dc, area, dpi, colors);
            else if (highlighted)
                // Arrow keys stop on unavailable rows too. Outline the row so the keyboard position stays
                // visible while its text keeps the unavailable colour.
                theme::rowFocus(dc, area, dpi, colors);
            const auto ink = selected          ? colors.selectedText
                             : row.heading     ? colors.text
                             : row.information ? colors.muted
                             : disabled        ? colors.disabled
                                               : colors.text;
            const auto marker = selected && colors.contrast ? colors.selectedText : colors.accent;
            SelectObject(dc, typeface(row.heading));
            RECT label = area;
            label.left += px(30);
            label.right -= px(24);
            const auto keys = shortcut(row.text);
            if (!keys.empty()) {
                auto hint = label;
                const int gap = px(16);
                const LONG available = std::max(0L, label.right - label.left - gap);
                // Retain both the action name and its hint if the monitor cannot fit the measured menu.
                const LONG limit = std::max(available / 2, available - row.parent->labelWidth_);
                hint.left = label.right - std::min<LONG>(row.parent->shortcutWidth_, limit);
                label.right = hint.left - gap;
                textIn(dc, keys, hint, DT_RIGHT | DT_NOPREFIX,
                       disabled ? colors.disabled
                                : (selected && colors.contrast ? colors.selectedText : colors.muted));
            }
            textIn(dc, title(row.text), label, item.itemState & ODS_NOACCEL ? DT_HIDEPREFIX : 0, ink);
            if (item.itemState & ODS_CHECKED) {
                const LONG x = area.left + px(16);
                theme::indicator(
                    dc, {{{x - px(5), middle}, {x - px(1), middle + px(4)}, {x + px(6), middle - px(4)}}},
                    disabled ? colors.disabled : marker, std::max(1.f, 1.6f * dpi / 96.f));
            }
        }
        RestoreDC(dc, saved);
    }
};

Popup::Popup(HWND owner, UINT dpi, bool touch) : Popup(std::make_shared<Style>(owner, dpi, touch)) {}

Popup::Popup(std::shared_ptr<Style> style) : style_(std::move(style)), menu_(CreatePopupMenu()) {
    MENUINFO info{};
    info.cbSize = sizeof(info);
    info.fMask = MIM_BACKGROUND | MIM_STYLE;
    info.hbrBack = style_->background;
    info.dwStyle = MNS_NOCHECK;
    SetMenuInfo(menu_, &info);
}
Popup::~Popup() {
    if (arrowWindow_)
        RemoveWindowSubclass(arrowWindow_, arrowProc, reinterpret_cast<UINT_PTR>(this));
    if (menu_ && !attached_)
        DestroyMenu(menu_);
}

bool Popup::insert(int command, const std::wstring &label, UINT flags, HMENU submenu) {
    const int position = GetMenuItemCount(menu_);
    if (position < 0)
        return false;
    auto &row = style_->rows.emplace_back();
    row.parent = this;
    row.text = label;
    row.separator = (flags & MF_SEPARATOR) != 0;
    row.information = !command && !submenu && (flags & (MF_DISABLED | MF_GRAYED));
    row.heading = !position && row.information;
    row.accessible = {MSAA_MENU_SIG, static_cast<DWORD>(row.text.size()), row.text.data()};
    MENUITEMINFOW item{};
    item.cbSize = sizeof(item);
    item.fMask = MIIM_FTYPE | MIIM_DATA | MIIM_STATE;
    item.fType = MFT_OWNERDRAW | (row.separator ? MFT_SEPARATOR : 0);
    item.fState = flags & (MF_GRAYED | MF_DISABLED | MF_CHECKED);
    item.dwItemData = reinterpret_cast<ULONG_PTR>(&row);
    if (!row.separator) {
        item.fMask |= MIIM_STRING | (submenu ? MIIM_SUBMENU : MIIM_ID);
        item.dwTypeData = row.text.data();
        item.hSubMenu = submenu;
        item.wID = static_cast<UINT>(command);
    }
    if (!InsertMenuItemW(menu_, static_cast<UINT>(position), TRUE, &item)) {
        style_->rows.pop_back();
        return false;
    }
    labelWidth_ = std::max(labelWidth_, style_->width(title(label), row.heading));
    shortcutWidth_ = std::max(shortcutWidth_, style_->width(shortcut(label), false, DT_NOPREFIX));
    return true;
}
void Popup::add(int command, const std::wstring &label, UINT flags) { insert(command, label, flags); }
void Popup::sep() { insert(0, {}, MF_SEPARATOR); }
Popup &Popup::group(const wchar_t *label) {
    auto &child = children_.emplace_back(std::unique_ptr<Popup>(new Popup(style_)));
    child->attached_ = child->menu_ && insert(0, label, 0, child->menu_);
    return *child;
}
int Popup::track(HWND owner, UINT alignment, POINT at) const {
    return TrackPopupMenuEx(menu_, TPM_RETURNCMD | TPM_NONOTIFY | alignment, at.x, at.y, owner, nullptr);
}

// USER draws its solid submenu triangle after WM_DRAWITEM, including for owner-drawn rows.
// Replace only that gutter after native painting. The menu, items and keyboard tracking stay native.
void Popup::observeArrows(HWND window) const {
    if (!window || children_.empty() || style_->colors.contrast)
        return;
    if (window != arrowWindow_) {
        wchar_t name[16]{};
        if (GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId() ||
            !GetClassNameW(window, name, 16) || lstrcmpW(name, L"#32768") != 0)
            return;
        const auto id = reinterpret_cast<UINT_PTR>(this);
        if (!SetWindowSubclass(window, arrowProc, id, id))
            return;
        if (arrowWindow_)
            RemoveWindowSubclass(arrowWindow_, arrowProc, id);
        arrowWindow_ = window;
        arrowsPending_ = false;
    }
    // Individual row updates during native menu tracking can also happen outside WM_PAINT.
    if (!arrowsPending_)
        arrowsPending_ = PostMessageW(window, finishArrows, 0, 0) != FALSE;
}

void Popup::paintArrows(HWND window, HDC dc, bool windowOrigin) const {
    // USER may reuse a menu HWND. A deferred repaint must belong to the currently visible HMENU.
    MENUBARINFO bar{sizeof(MENUBARINFO), {}, nullptr, nullptr, 0, 0};
    if (!GetMenuBarInfo(window, OBJID_CLIENT, 0, &bar) || bar.hMenu != menu_)
        return;
    POINT origin{};
    if (windowOrigin) {
        RECT frame{};
        if (!GetWindowRect(window, &frame))
            return;
        origin = {frame.left, frame.top};
    } else if (!ClientToScreen(window, &origin)) {
        return;
    }
    const auto &style = *style_;
    const auto &p = style.colors;
    const int lane = std::max(style.px(20), GetSystemMetricsForDpi(SM_CXMENUCHECK, style.dpi));
    const int count = GetMenuItemCount(menu_);
    for (int i = 0; i < count; ++i) {
        if (!GetSubMenu(menu_, i))
            continue;
        RECT area{};
        if (!GetMenuItemRect(nullptr, menu_, static_cast<UINT>(i), &area))
            continue;
        OffsetRect(&area, -origin.x, -origin.y);
        const auto saved = SaveDC(dc);
        if (!saved)
            return;
        IntersectClipRect(dc, area.right - lane, area.top, area.right, area.bottom);
        const RECT body{area.left, 0, area.right, std::max<LONG>(area.bottom, style.px(116))};
        theme::surfaceBackdrop(dc, body, style.dpi, p);
        const auto state = GetMenuState(menu_, static_cast<UINT>(i), MF_BYPOSITION);
        const bool selected = (state & MF_HILITE) != 0;
        if (selected)
            theme::selectionRow(dc, area, style.dpi, p);
        const LONG x = area.right - lane / 2;
        const LONG y = (area.top + area.bottom) / 2;
        const LONG left = x - style.px(2), right = x + style.px(2);
        const LONG height = style.px(4);
        const COLORREF ink = (state & (MF_GRAYED | MF_DISABLED)) ? p.disabled
                             : selected                          ? p.selectedText
                                                                 : p.muted;
        theme::indicator(dc, {{{left, y - height}, {right, y}, {left, y + height}}}, ink,
                         std::max(1.f, 1.15f * style.dpi / 96.f));
        RestoreDC(dc, saved);
    }
}

LRESULT CALLBACK Popup::arrowProc(HWND window, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR data) {
    const auto *popup = reinterpret_cast<const Popup *>(data);
    if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(window, arrowProc, id);
        popup->arrowWindow_ = nullptr;
        popup->arrowsPending_ = false;
    }
    if (msg == finishArrows || msg == WM_PAINT) {
        const auto result = msg == WM_PAINT ? DefSubclassProc(window, msg, wp, lp) : 0;
        if (popup->arrowWindow_ != window)
            return result;
        if (msg == finishArrows)
            popup->arrowsPending_ = false;
        if (HDC dc = GetDC(window)) {
            popup->paintArrows(window, dc, false);
            ReleaseDC(window, dc);
        }
        return result;
    }
    const auto result = DefSubclassProc(window, msg, wp, lp);
    if (msg == WM_PRINTCLIENT || (msg == WM_PRINT && (lp & PRF_CLIENT)))
        popup->paintArrows(window, reinterpret_cast<HDC>(wp), msg == WM_PRINT);
    return result;
}

LRESULT Popup::menuChar(HMENU menu, wchar_t key) const {
    // Owner drawing transfers mnemonic handling to the owner. Keep native first-letter navigation,
    // including cycling duplicate initials and entering a uniquely matched submenu.
    const int count = GetMenuItemCount(menu);
    int highlighted = -1, first = -1, following = -1, matches = 0;
    for (int i = 0; i < count; ++i) {
        MENUITEMINFOW info{};
        info.cbSize = sizeof(info);
        info.fMask = MIIM_STATE | MIIM_DATA;
        if (!GetMenuItemInfoW(menu, static_cast<UINT>(i), TRUE, &info))
            continue;
        if (info.fState & MFS_HILITE)
            highlighted = i;
        const auto *row = style_->find(info.dwItemData);
        if (!row || row->separator || (info.fState & MFS_DISABLED))
            continue;
        const auto match = accessKey(title(row->text));
        if (CompareStringOrdinal(&match, 1, &key, 1, TRUE) != CSTR_EQUAL)
            continue;
        if (first < 0)
            first = i;
        if (highlighted >= 0 && i > highlighted && following < 0)
            following = i;
        ++matches;
    }
    if (!matches)
        return MAKELRESULT(0, MNC_IGNORE);
    return MAKELRESULT(following < 0 ? first : following, matches == 1 ? MNC_EXECUTE : MNC_SELECT);
}

std::optional<LRESULT> Popup::message(UINT msg, WPARAM wp, LPARAM lp) const {
    if (msg == WM_ENTERIDLE && wp == MSGF_MENU) {
        const HWND window = reinterpret_cast<HWND>(lp);
        style_->roundPopup(window);
        // Buffered owner-draw DCs do not always identify their popup window.
        MENUBARINFO bar{sizeof(MENUBARINFO), {}, nullptr, nullptr, 0, 0};
        MENUITEMINFOW first{};
        first.cbSize = sizeof(first);
        first.fMask = MIIM_DATA;
        if (GetMenuBarInfo(window, OBJID_CLIENT, 0, &bar) && GetMenuItemInfoW(bar.hMenu, 0, TRUE, &first)) {
            if (const auto *row = style_->find(first.dwItemData); row && row->parent->arrowWindow_ != window)
                row->parent->observeArrows(window);
        }
    }
    if (msg == WM_MENUCHAR)
        return menuChar(reinterpret_cast<HMENU>(lp), LOWORD(wp));
    if (msg == WM_MEASUREITEM) {
        auto *item = reinterpret_cast<MEASUREITEMSTRUCT *>(lp);
        if (item && item->CtlType == ODT_MENU) {
            if (const auto *row = style_->find(item->itemData)) {
                const auto &parent = *row->parent;
                const auto keys = parent.shortcutWidth_;
                const int needed = style_->px(54) + parent.labelWidth_ + (keys ? keys + style_->px(16) : 0);
                item->itemWidth = std::max(1, std::min(style_->maxWidth, std::max(style_->px(180), needed)));
                item->itemHeight = style_->px(row->separator ? 9 : style_->touch ? 44 : 29);
                return TRUE;
            }
        }
    }
    if (msg == WM_DRAWITEM) {
        const auto *item = reinterpret_cast<const DRAWITEMSTRUCT *>(lp);
        if (item && item->CtlType == ODT_MENU) {
            if (const auto *row = style_->find(item->itemData)) {
                const HWND window = WindowFromDC(item->hDC);
                style_->roundPopup(window);
                row->parent->observeArrows(window);
                style_->draw(*row, *item);
                return TRUE;
            }
        }
    }
    return {};
}
} // namespace lp::ui
