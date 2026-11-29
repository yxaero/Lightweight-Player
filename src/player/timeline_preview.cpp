#include "timeline_preview.hpp"
#include "corner_metrics.hpp"
#include "player_theme.hpp"
#include "rounded_path.hpp"
#include "time_label.hpp"

#include <algorithm>
#include <cmath>
#include <memory>

namespace lp::ui {
namespace {
constexpr int controlId = 3990;
int dip(int value, UINT dpi) { return MulDiv(value, static_cast<int>(dpi), 96); }

} // namespace

TimelinePreview::TimelinePreview(HWND parent, HINSTANCE instance, UINT readyMessage)
    : parent_(parent), service_([parent, readyMessage] { PostMessageW(parent, readyMessage, 0, 0); }) {
    window_ = CreateWindowExW(WS_EX_NOACTIVATE, L"STATIC", L"Timeline preview",
                              WS_CHILD | WS_DISABLED | SS_OWNERDRAW, 0, 0, 0, 0, parent,
                              reinterpret_cast<HMENU>(static_cast<INT_PTR>(controlId)), instance, nullptr);
    theme::styleOwnerDrawStatic(window_);
}
TimelinePreview::~TimelinePreview() = default;
void TimelinePreview::hide() {
    if (!visible_)
        return;
    visible_ = false;
    service_.cancel();
    requestId_ = 0;
    bucket_ = -1;
    retryAt_ = 0;
    retried_ = false;
    pixels_.reset();
    scaled_.reset();
    scaledFrom_.reset();
    ShowWindow(window_, SW_HIDE);
}
void TimelinePreview::reset() {
    hide();
    service_.reset();
}
void TimelinePreview::show(HWND rail, UINT dpi, const PlayerState &state, const std::wstring &path,
                           double fraction, bool underPressure) {
    if (!window_ || path.empty() || !state.loaded || state.loading || !state.hasVideo ||
        state.stillImageTrack || state.camera || !state.seekable || !std::isfinite(state.duration) ||
        state.duration <= 0 || state.duration > 35999999 || !std::isfinite(fraction)) {
        hide();
        return;
    }
    const auto now = GetTickCount64();
    if (now >= nextPowerCheck_) {
        SYSTEM_POWER_STATUS power{};
        batterySaver_ = GetSystemPowerStatus(&power) && power.SystemStatusFlag == 1;
        nextPowerCheck_ = now + 1000;
    }
    const auto target = state.duration * std::clamp(fraction, 0.0, 1.0);
    // The accepted preview represents a nearby quarter-second interval (README, LOCAL-SEEK-PREVIEW).
    // ThumbnailService accepts coarser bins (e.g. one per rail pixel) to cut decodes on long files, but that
    // moves the picture further from the shown time and needs owner approval before it is enabled here.
    (void)rail;
    const double binSeconds = defaultThumbnailBinSeconds;
    // Identify the interval by its start in milliseconds so a changed rail width cannot alias an old bucket.
    const auto bucket =
        static_cast<int64_t>(std::llround(std::floor(target / binSeconds) * binSeconds * 1000));
    const bool decode = !state.networkShare && state.captureSdr && state.capture709Primaries &&
                        state.captureGeometry && state.captureWidth && state.captureHeight &&
                        state.videoTrack > 0 &&
                        uint64_t(state.captureWidth) * state.captureHeight <= 4096ULL * 2304 &&
                        !state.buffering && !underPressure && !batterySaver_;
    const auto clock = timeLabel(target);
    const bool renamed = !visible_ || clock_ != clock;
    const bool changed = renamed || fraction_ != fraction;
    clock_ = clock;
    fraction_ = fraction;
    bool repaint = changed;
    if (!decode && (requestId_ || pixels_ || mode_ != Mode::TimeOnly)) {
        service_.cancel();
        bucket_ = -1;
        requestId_ = 0;
        retryAt_ = 0;
        retried_ = false;
        pixels_.reset();
        mode_ = Mode::TimeOnly;
        repaint = true;
    } else if (decode && (bucket != bucket_ || (retryAt_ && now >= retryAt_))) {
        retried_ = bucket == bucket_;
        retryAt_ = 0;
        bucket_ = bucket;
        pixels_.reset();
        mode_ = Mode::Loading;
        requestId_ = service_.request(
            {path, state.videoTrack, state.captureWidth, state.captureHeight, state.captureGamma}, target,
            state.duration, binSeconds);
        repaint = true;
    }
    // The accessible name follows the shown time, not every pixel of pointer movement.
    if (renamed)
        SetWindowTextW(window_, (L"Preview at " + clock_).c_str());
    visible_ = true;
    if (repaint) {
        reposition(rail, dpi);
        InvalidateRect(window_, nullptr, FALSE);
    }
}
void TimelinePreview::ready() {
    auto result = service_.take();
    if (!result || !visible_ || result->id != requestId_)
        return;
    pixels_ = std::move(result->image);
    route_ = result->route;
    retryAt_ = !pixels_ && result->retryable && !retried_ ? GetTickCount64() + 350 : 0;
    mode_ = pixels_ ? Mode::Picture : retryAt_ ? Mode::Loading : Mode::TimeOnly;
    reposition(rail_, dpi_);
    InvalidateRect(window_, nullptr, FALSE);
}
void TimelinePreview::reposition(HWND rail, UINT dpi) {
    rail_ = rail;
    dpi_ = dpi;
    RECT bounds{}, track{};
    GetClientRect(parent_, &bounds);
    GetWindowRect(rail, &track);
    MapWindowPoints(nullptr, parent_, reinterpret_cast<POINT *>(&track), 2);
    const int pad = dip(6, dpi);
    const int w = std::min<int>(dip(216, dpi), bounds.right - 2 * pad);
    const int desiredHeight = mode_ == Mode::TimeOnly ? dip(50, dpi) : w * 9 / 16 + dip(26, dpi);
    const int h = std::min<int>(desiredHeight, track.top - 2 * pad);
    if (w < dip(64, dpi) || h < dip(30, dpi)) {
        hide();
        return;
    }
    const auto anchor = track.left + std::lround(fraction_ * (track.right - track.left - 1));
    const auto left = std::clamp<LONG>(anchor - w / 2, pad, bounds.right - w - pad);
    RECT previous{};
    GetWindowRect(window_, &previous);
    SetWindowPos(window_, HWND_TOP, left, track.top - h - pad, w, h, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    if (previous.right - previous.left != w || previous.bottom - previous.top != h)
        theme::roundPanel(window_, dpi);
}
void TimelinePreview::paint(HDC dc, UINT dpi) const {
    using namespace Gdiplus;
    RECT box{};
    GetClientRect(window_, &box);
    if (box.right <= 0 || box.bottom <= 0)
        return;
    // In a short player retain a legible time even if the space above the rail cannot fit a picture.
    const bool timeOnly = box.bottom < dip(48, dpi);
    const int footer = timeOnly ? box.bottom : dip(26, dpi);
    const int picHeight = std::max(0L, box.bottom - footer);
    const auto colors = theme::palette();
    theme::panelBackground(window_, dc, colors);
    Graphics graphics(dc);
    graphics.SetPageUnit(UnitPixel);
    const int pad = dip(4, dpi);
    const int imageWidth = box.right - 2 * pad, imageHeight = picHeight - pad;
    if (mode_ == Mode::Picture && imageWidth > 0 && imageHeight > 0 && pixels_ && pixels_->width &&
        pixels_->height) {
        const auto &p = *pixels_;
        const auto factor =
            std::min(static_cast<float>(imageWidth) / p.width, static_cast<float>(imageHeight) / p.height);
        const INT w = static_cast<INT>(std::max(1L, std::lround(p.width * factor)));
        const INT h = static_cast<INT>(std::max(1L, std::lround(p.height * factor)));
        // Scale with high-quality filtering once per picture and size, not on every repaint while scrubbing.
        if (!scaled_ || scaledFrom_ != pixels_ || scaledWidth_ != w || scaledHeight_ != h) {
            scaled_.reset();
            scaledFrom_.reset();
            Bitmap source(p.width, p.height, static_cast<int>(p.width * 4), PixelFormat32bppRGB,
                          const_cast<BYTE *>(p.bgra.data()));
            auto target = std::make_unique<Bitmap>(w, h, PixelFormat32bppRGB);
            if (source.GetLastStatus() == Ok && target->GetLastStatus() == Ok) {
                Graphics scaler(target.get());
                scaler.SetInterpolationMode(InterpolationModeHighQualityBicubic);
                scaler.SetPixelOffsetMode(PixelOffsetModeHalf);
                ImageAttributes edges;
                edges.SetWrapMode(WrapModeTileFlipXY);
                if (scaler.DrawImage(&source, Rect(0, 0, w, h), 0, 0, p.width, p.height, UnitPixel, &edges) ==
                    Ok) {
                    scaled_ = std::move(target);
                    scaledFrom_ = pixels_;
                    scaledWidth_ = w;
                    scaledHeight_ = h;
                }
            }
        }
        if (scaled_) {
            const int x = (box.right - w) / 2, y = pad + (imageHeight - h) / 2;
            drawRoundedImage(graphics, *scaled_, x, y,
                             colors.contrast ? 0.f
                                             : corner::inset(static_cast<float>(dip(corner::panel, dpi)),
                                                             static_cast<float>(pad)));
        }
    }
    StringFormat center;
    center.SetAlignment(StringAlignmentCenter);
    center.SetLineAlignment(StringAlignmentCenter);
    if (!font_ || fontDpi_ != dpi) {
        font_ = std::make_unique<Font>(L"Segoe UI", 12.f * dpi / 96.f, FontStyleRegular, UnitPixel);
        fontDpi_ = dpi;
    }
    const Font &font = *font_;
    graphics.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    SolidBrush ink(Color(theme::argb(colors.text))), secondary(Color(theme::argb(colors.muted)));
    if (!timeOnly && mode_ != Mode::Picture) {
        const auto *text = mode_ == Mode::Loading ? L"Loading preview…" : L"Preview unavailable";
        graphics.DrawString(text, -1, &font,
                            RectF(0, 0, static_cast<float>(box.right), static_cast<float>(picHeight)),
                            &center, &secondary);
    }
    graphics.DrawString(
        clock_.c_str(), -1, &font,
        RectF(0, static_cast<float>(picHeight), static_cast<float>(box.right), static_cast<float>(footer)),
        &center, &ink);
    if (box.right >= dip(188, dpi) && mode_ == Mode::Picture &&
        (route_ == ThumbnailPreviewRoute::VerifiedProxy ||
         route_ == ThumbnailPreviewRoute::OriginalAfterProxyRejection)) {
        StringFormat trailing;
        trailing.SetAlignment(StringAlignmentFar);
        trailing.SetLineAlignment(StringAlignmentCenter);
        const auto *source = route_ == ThumbnailPreviewRoute::VerifiedProxy ? L"Proxy" : L"Original";
        graphics.DrawString(source, -1, &font,
                            RectF(0, static_cast<float>(picHeight),
                                  static_cast<float>(box.right - dip(8, dpi)), static_cast<float>(footer)),
                            &trailing, &secondary);
    }
}
} // namespace lp::ui
