#pragma once

#include "player_theme.hpp"

#include <string>

namespace lp::ui {
class SpeedPanel {
  public:
    // Where keyboard focus goes when the panel hides while it holds focus. A hidden child keeps
    // focus unless it is moved, so every hide that is not a deactivation moves it out.
    enum class FocusAfterHide {
        Anchor, // The Speed control when it can take focus, otherwise the top-level window.
        Window, // The top-level player window.
        Keep    // Deactivation only. Windows restores focus to the top-level window on reactivation.
    };
    bool show(HWND parent, HWND anchor, UINT dpi, const std::wstring &rate);
    void layout(UINT dpi);
    void update(const std::wstring &rate);
    void hide(FocusAfterHide after = FocusAfterHide::Anchor);
    bool visible() const;
    bool owns(HWND target) const;
    bool handleMessage(const MSG &message);

  private:
    bool create(HWND parent);
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    HWND window_{}, anchor_{}, label_{}, down_{}, normal_{}, up_{}, done_{};
    theme::PanelFonts fonts_;
    std::wstring rate_;
    bool valueOnly_{};
    UINT dpi_{96};
};
} // namespace lp::ui
