#pragma once

#include "engine.hpp"
#include "thumbnail_service.hpp"

#include <memory>

namespace Gdiplus {
class Bitmap;
class Font;
} // namespace Gdiplus

namespace lp::ui {
class TimelinePreview {
  public:
    TimelinePreview(HWND parent, HINSTANCE instance, UINT readyMessage);
    ~TimelinePreview();
    TimelinePreview(const TimelinePreview &) = delete;
    TimelinePreview &operator=(const TimelinePreview &) = delete;
    HWND window() const { return window_; }
    bool visible() const { return visible_; }
    double fraction() const { return fraction_; }
    void show(HWND rail, UINT dpi, const PlayerState &state, const std::wstring &path, double fraction,
              bool underPressure);
    void ready();
    void reposition(HWND rail, UINT dpi);
    void hide();
    void reset();
    void paint(HDC dc, UINT dpi) const;

  private:
    enum class Mode { Loading, Picture, TimeOnly };
    HWND parent_, window_{};
    HWND rail_{};
    UINT dpi_ = 96;
    ThumbnailService service_;
    std::shared_ptr<const ThumbnailPixels> pixels_;
    uint64_t requestId_{};
    int64_t bucket_ = -1;
    bool visible_{}, batterySaver_{}, retried_{};
    ULONGLONG nextPowerCheck_{}, retryAt_{};
    double fraction_{};
    Mode mode_ = Mode::TimeOnly;
    ThumbnailPreviewRoute route_ = ThumbnailPreviewRoute::Original;
    std::wstring clock_;
    // Paint caches: the thumbnail is scaled once per picture and size, the font once per DPI.
    mutable std::unique_ptr<Gdiplus::Bitmap> scaled_;
    mutable std::shared_ptr<const ThumbnailPixels> scaledFrom_;
    mutable int scaledWidth_{}, scaledHeight_{};
    mutable std::unique_ptr<Gdiplus::Font> font_;
    mutable UINT fontDpi_{};
};
} // namespace lp::ui
