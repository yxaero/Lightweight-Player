#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>

namespace lp {
struct ThumbnailTimeline {
    std::wstring umid;
    uint32_t scale{}, step{}, frames{}, width{}, height{};
    double gamma{};
};
// Input is the bounded payload of the MP4 moov box. An unsupported mapping cannot select a proxy.
std::optional<ThumbnailTimeline> thumbnailTimeline(std::span<const uint8_t> movie,
                                                   const std::function<bool()> &cancelled);
} // namespace lp
