#pragma once

#include <windows.h>

namespace lp {

// A desktop without a ready touchscreen uses volume on both sides of the picture.
// Mobile and unclassified computers still get the normal check for an adjustable internal panel.
constexpr bool mouseUsesVolumeOnBothSides(POWER_PLATFORM_ROLE role, int digitizer) {
    const bool desktop = role == PlatformRoleDesktop || role == PlatformRoleWorkstation;
    const bool touchReady =
        (digitizer & NID_READY) && (digitizer & (NID_INTEGRATED_TOUCH | NID_EXTERNAL_TOUCH));
    return desktop && !touchReady;
}

} // namespace lp
