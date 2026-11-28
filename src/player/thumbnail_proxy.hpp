#pragma once

#include "thumbnail_service.hpp"
#include <memory>

namespace lp {
constexpr bool thumbnailDirectoryIsUnambiguous(std::optional<bool> directoryCaseSensitive,
                                               std::optional<bool> volumeSupportsCaseSensitiveSearch) {
    if (directoryCaseSensitive)
        return !*directoryCaseSensitive;
    return volumeSupportsCaseSensitiveSearch && !*volumeSupportsCaseSensitiveSearch;
}
struct ThumbnailProxy {
    ThumbnailSource source;
    // Holds verified files and their local ancestors while the helper reads them.
    std::shared_ptr<void> hold;
};
struct ThumbnailProxyChoice {
    ThumbnailPreviewRoute route = ThumbnailPreviewRoute::Original;
    std::optional<ThumbnailProxy> match;
};
ThumbnailProxyChoice findThumbnailProxy(const ThumbnailSource &original,
                                        const std::function<bool()> &cancelled);
} // namespace lp
