#pragma once

namespace lp {

inline constexpr double maxViewZoom = 3; // Eight times the fitted image.

// Zoom is log2 relative to the chosen base. Pan is in scaled-image widths/heights.
struct ViewTransform {
    double zoom = 0, panX = 0, panY = 0;
    bool nativeSize = false;
    bool atActualSize() const { return nativeSize && zoom == 0; }
    bool operator==(const ViewTransform &) const = default;
};

} // namespace lp
