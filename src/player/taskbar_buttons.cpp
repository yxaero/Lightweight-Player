#include "taskbar_buttons.hpp"

#include <objbase.h>
#include <shobjidl.h>

#include <cwchar>
#include <utility>
#include <vector>

namespace lp {
namespace {

// Windows draws the taskbar in the system (not app) theme.
bool lightTaskbar() {
    DWORD value = 0, size = sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER,
                        L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                        L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size) == ERROR_SUCCESS &&
           value != 0;
}

HICON glyphIcon(ui::TaskbarGlyph glyph, int size, COLORREF ink) {
    BITMAPV5HEADER header{};
    header.bV5Size = sizeof(header);
    header.bV5Width = size;
    header.bV5Height = -size; // Top-down, matching the painter.
    header.bV5Planes = 1;
    header.bV5BitCount = 32;
    header.bV5Compression = BI_BITFIELDS;
    header.bV5RedMask = 0x00ff0000;
    header.bV5GreenMask = 0x0000ff00;
    header.bV5BlueMask = 0x000000ff;
    header.bV5AlphaMask = 0xff000000;
    void *bits = nullptr;
    HDC screen = GetDC(nullptr);
    HBITMAP color = screen ? CreateDIBSection(screen, reinterpret_cast<BITMAPINFO *>(&header), DIB_RGB_COLORS,
                                              &bits, nullptr, 0)
                           : nullptr;
    if (screen)
        ReleaseDC(nullptr, screen);
    if (!color)
        return nullptr;
    HICON icon = nullptr;
    // A defined, empty AND mask: the 32-bit colour bitmap's alpha carries the shape.
    const std::vector<BYTE> clear(static_cast<size_t>((size + 15) / 16 * 2) * size, 0);
    HBITMAP mask = CreateBitmap(size, size, 1, 1, clear.data());
    if (mask && ui::paintTaskbarGlyph(static_cast<BYTE *>(bits), size, glyph, ink)) {
        GdiFlush();
        ICONINFO info{TRUE, 0, 0, mask, color};
        icon = CreateIconIndirect(&info);
    }
    if (mask)
        DeleteObject(mask);
    DeleteObject(color);
    return icon;
}

} // namespace

TaskbarButtons::~TaskbarButtons() {
    if (list_)
        list_->Release();
    releaseIcons(icons_);
}

void TaskbarButtons::releaseIcons(std::array<HICON, 6> &icons) {
    for (auto &icon : icons) {
        if (icon)
            DestroyIcon(icon);
        icon = nullptr;
    }
}

bool TaskbarButtons::buildIcons() {
    // The thumbnail toolbar uses small icons at the system DPI.
    const int size = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem());
    const bool light = lightTaskbar();
    std::array<HICON, 6> next{};
    for (size_t i = 0; i < next.size(); ++i) {
        next[i] =
            glyphIcon(static_cast<ui::TaskbarGlyph>(i), size, light ? RGB(28, 28, 28) : RGB(255, 255, 255));
        if (!next[i]) {
            releaseIcons(next);
            return false;
        }
    }
    // Keep the previous icons alive until the taskbar has the new ones.
    std::swap(icons_, next);
    if (added_ && !send(shown_, false)) {
        std::swap(icons_, next);
        releaseIcons(next);
        return false;
    }
    size_ = size;
    light_ = light;
    releaseIcons(next);
    return true;
}

bool TaskbarButtons::send(const TaskbarModel &model, bool add) {
    std::array<THUMBBUTTON, 5> buttons{};
    for (size_t i = 0; i < buttons.size(); ++i) {
        auto &b = buttons[i];
        b.dwMask = THB_ICON | THB_TOOLTIP | THB_FLAGS;
        b.iId = static_cast<UINT>(model[i].command);
        b.hIcon = icons_[static_cast<size_t>(model[i].glyph)];
        wcsncpy_s(b.szTip, model[i].tip.c_str(), _TRUNCATE);
        b.dwFlags = model[i].enabled ? THBF_ENABLED : THBF_DISABLED;
    }
    const auto count = static_cast<UINT>(buttons.size());
    return SUCCEEDED(add ? list_->ThumbBarAddButtons(window_, count, buttons.data())
                         : list_->ThumbBarUpdateButtons(window_, count, buttons.data()));
}

bool TaskbarButtons::connect() {
    if (list_)
        return true;
    if (FAILED(CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_ITaskbarList3,
                                reinterpret_cast<void **>(&list_))))
        return false;
    if (FAILED(list_->HrInit())) {
        list_->Release();
        list_ = nullptr;
        return false;
    }
    return true;
}

void TaskbarButtons::created(HWND window, const TaskbarModel &model) {
    window_ = window;
    added_ = false;
    if (!connect())
        return;
    if ((!icons_[0] || size_ != GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem()) ||
         light_ != lightTaskbar()) &&
        !buildIcons())
        return;
    // Buttons can be added once per taskbar button; Explorer's restart creates a new one. If Windows
    // repeats the message for a button that still has them, updating succeeds instead. If neither works,
    // the taskbar connection may predate an Explorer restart: reconnect once.
    for (int attempt = 0; attempt < 2 && !added_; ++attempt) {
        added_ = send(model, true) || send(model, false);
        if (!added_ && attempt == 0) {
            list_->Release();
            list_ = nullptr;
            if (!connect())
                return;
        }
    }
    if (added_)
        shown_ = model;
}

bool TaskbarButtons::update(const TaskbarModel &model) {
    if (!added_)
        return false;
    if (model == shown_)
        return true;
    if (!send(model, false))
        return false;
    shown_ = model;
    return true;
}

void TaskbarButtons::themeChanged() {
    if (added_ && lightTaskbar() != light_)
        buildIcons();
}

} // namespace lp
