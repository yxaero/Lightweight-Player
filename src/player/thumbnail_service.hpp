#pragma once

#include "thumbnail_decoder.hpp"
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace lp {
struct ThumbnailSource {
    std::wstring path;
    int videoTrack{};
    unsigned width{}, height{};
    double gamma{};
    bool operator==(const ThumbnailSource &) const = default;
};
enum class ThumbnailPreviewRoute {
    Original,
    OriginalAfterProxyRejection,
    VerifiedProxy,
    UnsupportedSourceColor
};

struct ThumbnailResult {
    uint64_t id{};
    double seconds{};
    std::shared_ptr<const ThumbnailPixels> image;
    bool proxy{};
    ThumbnailPreviewRoute route = ThumbnailPreviewRoute::Original;
    bool retryable{};
};

// The documented preview granularity: a thumbnail represents a nearby quarter-second interval.
inline constexpr double defaultThumbnailBinSeconds = 0.25;

class ThumbnailService {
  public:
    // onReady must only notify the owner (PostMessage); take() is called by the owner.
    explicit ThumbnailService(std::function<void()> onReady);
    ~ThumbnailService();
    ThumbnailService(const ThumbnailService &) = delete;
    ThumbnailService &operator=(const ThumbnailService &) = delete;
    // binSeconds may coarsen the interval (for example duration / rail pixels) so that pointer
    // movement within one rail pixel reuses the same decode. Values below the default are raised.
    uint64_t request(const ThumbnailSource &source, double seconds, double duration,
                     double binSeconds = defaultThumbnailBinSeconds);
    void cancel();
    void reset();
    std::optional<ThumbnailResult> take();

  private:
    struct Impl;
    std::shared_ptr<Impl> impl_;
};
} // namespace lp
