#pragma once

#include "dialog_style.hpp"
#include "url_dialog.h"

#include <functional>
#include <string>
#include <windows.h>

namespace lp {
struct PlayerState;
}

namespace lp::ui {
const wchar_t *downloadStatus(const PlayerState &state);
class UrlPanel {
  public:
    bool show(HWND parent, const PlayerState &state, std::function<void(std::wstring, bool)> submit,
              std::function<void()> cancel);
    void hide();
    void layout(RECT bounds, UINT dpi);
    bool handleMessage(MSG &message);
    bool owns(HWND child) const;
    void update(const PlayerState &state);

  private:
    static INT_PTR CALLBACK dialogProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK editProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    void clearAddress();
    void submit();
    HWND window_{}, parent_{}, address_{};
    RECT panelBounds_{};
    UINT dpi_ = 96;
    theme::PanelFonts fonts_;
    DialogField field_;
    bool pending_{}, reopenedDuringPartial_{}, composing_{}, errorStatus_{};
    std::function<void(std::wstring, bool)> submit_;
    std::function<void()> cancel_;
};
} // namespace lp::ui
