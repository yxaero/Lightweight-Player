#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <memory>

namespace lp {

// Reads and sets the Windows brightness of a built-in display on a worker thread through the WMI
// WmiMonitorBrightness classes, which back the Windows brightness slider. The change is system-wide
// and persists, like the slider. The worker starts on the first request.
//
// Each result is posted to `window` as `message`. wParam is a Result. lParam packs the level (0-100)
// in its low 8 bits and the caller's tag above them; see level() and tag().
class ScreenBrightness {
  public:
    enum Result : WPARAM {
        Level = 1,       // The display reported or accepted this level.
        Unavailable = 2, // The display has no brightness control (external monitor, no WMI panel).
        Failed = 3       // Windows refused or failed the request.
    };
    static int level(LPARAM packed) { return static_cast<int>(packed & 0xff); }
    static unsigned tag(LPARAM packed) { return static_cast<unsigned>(static_cast<ULONG_PTR>(packed) >> 8); }

    ScreenBrightness(HWND window, UINT message);
    ~ScreenBrightness();
    ScreenBrightness(const ScreenBrightness &) = delete;
    ScreenBrightness &operator=(const ScreenBrightness &) = delete;

    void refresh(HMONITOR monitor, unsigned tag);
    // Mouse input uses volume on a desktop without a touchscreen, even if its panel can be adjusted.
    void refreshForMouse(HMONITOR monitor, unsigned tag);
    // Discard queued work and suppress replies from the cancelled gesture.
    void cancel();
    // Only the latest pending level is applied. Earlier ones are dropped while a call is in progress.
    void set(HMONITOR monitor, int level, unsigned tag);

  private:
    struct Shared;
    void request(HMONITOR monitor, int level, unsigned tag, bool mouseRefresh = false);
    std::shared_ptr<Shared> shared_;
};

} // namespace lp
