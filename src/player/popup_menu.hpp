#pragma once

#include <windows.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lp::ui {
class Popup {
  public:
    Popup(HWND owner, UINT dpi, bool touch);
    ~Popup();
    Popup(const Popup &) = delete;
    Popup &operator=(const Popup &) = delete;

    void add(int command, const std::wstring &label, UINT flags = 0);
    void sep();
    Popup &group(const wchar_t *label);
    int track(HWND owner, UINT alignment, POINT at) const;
    std::optional<LRESULT> message(UINT msg, WPARAM wp, LPARAM lp) const;

  private:
    struct Style;
    struct Row;
    explicit Popup(std::shared_ptr<Style> style);
    bool insert(int command, const std::wstring &label, UINT flags, HMENU submenu = nullptr);
    LRESULT menuChar(HMENU menu, wchar_t key) const;
    void observeArrows(HWND window) const;
    void paintArrows(HWND window, HDC dc, bool windowOrigin) const;
    static LRESULT CALLBACK arrowProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

    std::shared_ptr<Style> style_;
    HMENU menu_{};
    bool attached_{};
    int labelWidth_{}, shortcutWidth_{};
    mutable HWND arrowWindow_{};
    mutable bool arrowsPending_{};
    std::vector<std::unique_ptr<Popup>> children_;
};
} // namespace lp::ui
