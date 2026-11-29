#pragma once

#include <windows.h>

#include <string>

namespace lp::ui {

// A short, non-interactive hint that fades in above the player, holds, and fades out. It is an owned,
// click-through layered popup so it composites above the video and never takes focus or input.
class HintToast {
  public:
    HintToast() = default;
    HintToast(const HintToast &) = delete;
    HintToast &operator=(const HintToast &) = delete;
    ~HintToast();

    bool create(HWND owner, HINSTANCE instance);
    // Shows "text  [keys] trail", centered at `center` (screen pixels). Repeated calls update the text
    // and extend the hold without restarting the fade.
    void show(const std::wstring &text, const std::wstring &keys, const std::wstring &trail, POINT center,
              UINT dpi, bool allowGlass, DWORD holdMs = 1400);
    void hide();
    bool visible() const { return phase_ != Phase::Hidden; }

  private:
    enum class Phase { Hidden, In, Hold, Out };
    static LRESULT CALLBACK proc(HWND, UINT, WPARAM, LPARAM);
    void tick();
    void scheduleHold(ULONGLONG now);
    bool render(UINT dpi, bool allowGlass, int maxWidth);
    void present(BYTE alpha);
    void releaseSurface();

    HWND window_{}, owner_{};
    HDC memory_{};
    HBITMAP bitmap_{}, previousBitmap_{};
    void *bits_{};
    SIZE size_{};
    POINT position_{};
    std::wstring text_, keys_, trail_;
    Phase phase_ = Phase::Hidden;
    bool animate_{};
    ULONGLONG phaseStart_ = 0, holdUntil_ = 0;
    BYTE alpha_ = 0;
    // What the surface was last rendered from, so an unchanged hint only extends its hold.
    UINT renderedDpi_ = 0;
    bool renderedGlass_{}, uploaded_{};
    int renderedWidth_ = 0;
};

} // namespace lp::ui
