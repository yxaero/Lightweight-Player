// A message-only window exercises the real display worker without changing system brightness.
#include "player/mouse_brightness_policy.hpp"
#include "player/screen_brightness.hpp"

#include <cstdio>
#include <powerbase.h>
#include <string_view>

namespace {
constexpr UINT ready = WM_APP + 19;

static_assert(lp::mouseUsesVolumeOnBothSides(PlatformRoleDesktop, 0));
static_assert(lp::mouseUsesVolumeOnBothSides(PlatformRoleWorkstation, NID_READY | NID_INTEGRATED_PEN));
static_assert(lp::mouseUsesVolumeOnBothSides(PlatformRoleDesktop, NID_INTEGRATED_TOUCH));
static_assert(!lp::mouseUsesVolumeOnBothSides(PlatformRoleDesktop, NID_READY | NID_EXTERNAL_TOUCH));
static_assert(!lp::mouseUsesVolumeOnBothSides(PlatformRoleWorkstation, NID_READY | NID_INTEGRATED_TOUCH));
static_assert(!lp::mouseUsesVolumeOnBothSides(PlatformRoleMobile, 0));
static_assert(!lp::mouseUsesVolumeOnBothSides(PlatformRoleSlate, 0));
static_assert(!lp::mouseUsesVolumeOnBothSides(PlatformRoleUnspecified, 0));

bool received(HWND window, unsigned tag, lp::ScreenBrightness::Result expected) {
    const auto start = GetTickCount64();
    MSG message{};
    while (GetTickCount64() - start < 15000) {
        if (PeekMessageW(&message, window, ready, ready, PM_REMOVE)) {
            const auto actual = lp::ScreenBrightness::tag(message.lParam);
            std::printf("tag=%u result=%u\n", actual, static_cast<unsigned>(message.wParam));
            return actual == tag && message.wParam == expected &&
                   lp::ScreenBrightness::level(message.lParam) <= 100;
        }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 100, QS_POSTMESSAGE);
    }
    return false;
}
} // namespace

int main(int argc, char **argv) {
    const bool checkPanel = argc == 2 && std::string_view(argv[1]) == "--read-primary";
    if (argc != 1 && !checkPanel)
        return 2;
    HWND window = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    if (!window)
        return 1;
    bool passed = true;
    {
        lp::ScreenBrightness brightness(window, ready);
        if (checkPanel) {
            const auto primary = MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY);
            brightness.refresh(primary, 1);
            passed = received(window, 1, lp::ScreenBrightness::Level);
            const auto role = PowerDeterminePlatformRoleEx(POWER_PLATFORM_ROLE_V2);
            const int digitizer = GetSystemMetrics(SM_DIGITIZER);
            std::printf("role=%d digitizer=%d\n", static_cast<int>(role), digitizer);
            brightness.refreshForMouse(primary, 3);
            const auto expected = lp::mouseUsesVolumeOnBothSides(role, digitizer)
                                      ? lp::ScreenBrightness::Unavailable
                                      : lp::ScreenBrightness::Level;
            passed = received(window, 3, expected) && passed;
        }
        brightness.cancel();
        brightness.refresh(nullptr, 2);
        passed = received(window, 2, lp::ScreenBrightness::Unavailable) && passed;
    }
    DestroyWindow(window);
    return passed ? 0 : 1;
}
