#pragma once

#include <objidl.h>

// The lean Windows SDK requires COM property types before the GDI+ headers.
#include <gdiplus.h>

#include <algorithm>

namespace lp::ui {
inline void roundedPath(Gdiplus::GraphicsPath &path, Gdiplus::RectF box, float radius) {
    if (box.Width <= 0 || box.Height <= 0)
        return;
    const float diameter = std::min({radius * 2, box.Width, box.Height});
    if (diameter <= 0) {
        path.AddRectangle(box);
        return;
    }
    path.AddArc(box.X, box.Y, diameter, diameter, 180, 90);
    path.AddArc(box.GetRight() - diameter, box.Y, diameter, diameter, 270, 90);
    path.AddArc(box.GetRight() - diameter, box.GetBottom() - diameter, diameter, diameter, 0, 90);
    path.AddArc(box.X, box.GetBottom() - diameter, diameter, diameter, 90, 90);
    path.CloseFigure();
}

// Paint the cached, already-scaled bitmap at its native pixel size. A path fill blends its silhouette;
// applying a GDI+ clip to DrawImage would leave the curved edge with binary coverage.
inline void drawRoundedImage(Gdiplus::Graphics &graphics, Gdiplus::Bitmap &image, int x, int y,
                             float radius) {
    using namespace Gdiplus;
    const RectF bounds(static_cast<REAL>(x), static_cast<REAL>(y), static_cast<REAL>(image.GetWidth()),
                       static_cast<REAL>(image.GetHeight()));
    graphics.SetSmoothingMode(SmoothingModeAntiAlias);
    graphics.SetPixelOffsetMode(PixelOffsetModeHalf);
    TextureBrush picture(&image, WrapModeClamp);
    picture.TranslateTransform(bounds.X, bounds.Y);
    GraphicsPath shape;
    roundedPath(shape, bounds, radius);
    graphics.FillPath(&picture, &shape);
}
} // namespace lp::ui
