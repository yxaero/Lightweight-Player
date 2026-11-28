#pragma once

#include "dialog_style.hpp"
#include "engine.hpp"
#include <functional>

namespace lp::ui {
enum class InspectorView { Hidden, Compact, Detailed, SystemCaptions };

class InspectorPanel {
  public:
    InspectorPanel() = default;
    ~InspectorPanel();
    InspectorPanel(const InspectorPanel &) = delete;
    InspectorPanel &operator=(const InspectorPanel &) = delete;

    bool create(HWND parent, std::function<void()> dismiss);
    void show(InspectorView view, const PlayerState &state, const std::wstring &decoderLabel);
    void update(const PlayerState &state, const std::wstring &decoderLabel);
    void hide();
    void layout(RECT client, UINT dpi);
    InspectorView view() const { return view_; }
    bool visible() const { return view_ != InspectorView::Hidden; }
    bool owns(HWND focus) const;

  private:
    static LRESULT CALLBACK panelProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK childProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    HWND window_{}, parent_{}, title_{}, compact_{}, detail_{}, close_{};
    theme::PanelFonts fonts_;
    DialogField detailField_;
    UINT dpi_{};
    RECT area_{};
    InspectorView view_{InspectorView::Hidden};
    bool populated_{};
    int compactLines_ = 2; // The compact panel grows when signal or audio-output rows are reported.
    std::wstring fields_, rendered_;
    std::optional<int64_t> outputDrops_, decodeDrops_;
    ULONGLONG sampled_{};
    std::function<void()> dismiss_;
};
} // namespace lp::ui
