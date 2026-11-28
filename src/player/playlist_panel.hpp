#pragma once

#include "dialog_style.hpp"
#include <windows.h>

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace lp::ui {
class PlaylistPanel {
  public:
    PlaylistPanel() = default;
    ~PlaylistPanel();
    PlaylistPanel(const PlaylistPanel &) = delete;
    PlaylistPanel &operator=(const PlaylistPanel &) = delete;

    bool create(HWND parent, std::function<void(size_t)> activate, std::function<void()> dismiss);
    void setRows(const std::vector<std::wstring> &labels, std::optional<size_t> playing);
    void setPlaying(std::optional<size_t> playing);
    void layout(RECT parentClient, UINT dpi);
    void show();
    void hide();
    bool visible() const;
    bool owns(HWND focus) const;

  private:
    static LRESULT CALLBACK panelProc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK keyProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
    void activateSelected();
    bool insert(size_t row);
    void listUnavailable();
    HWND parent_{}, panel_{}, title_{}, list_{}, play_{}, close_{};
    theme::PanelFonts fonts_;
    DialogField listField_;
    UINT dpi_{96};
    RECT area_{};
    std::vector<std::wstring> labels_;
    std::optional<size_t> playing_;
    std::function<void(size_t)> activate_;
    std::function<void()> dismiss_;
};
} // namespace lp::ui
