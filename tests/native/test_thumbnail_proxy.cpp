#include "player/thumbnail_metadata.hpp"
#include "player/thumbnail_proxy.hpp"
#include "thumbnail_movie_fixture.hpp"
#include <algorithm>
#include <filesystem>
#include <iostream>

int main(int argc, char **argv) {
    using namespace preview_fixture;
    static_assert(lp::thumbnailDirectoryIsUnambiguous(false, true));
    static_assert(!lp::thumbnailDirectoryIsUnambiguous(true, false));
    static_assert(lp::thumbnailDirectoryIsUnambiguous({}, false));
    static_assert(!lp::thumbnailDirectoryIsUnambiguous({}, true));
    static_assert(!lp::thumbnailDirectoryIsUnambiguous({}, {}));
    const auto never = [] { return false; };
    const auto seed = movie();
    const auto info = lp::thumbnailTimeline(seed, never);
    if (!info || info->width != 320 || info->height != 180 || info->frames != 240 || info->gamma != 2.4) {
        std::cerr << "Valid generated metadata did not reconstruct the expected timeline.\n";
        return 1;
    }
    const auto mutateField = [&](const char (&atom)[5], size_t offset, uint32_t value) {
        auto changed = seed;
        const auto pos = std::search(changed.begin(), changed.end(), atom, atom + 4);
        if (pos == changed.end())
            return false;
        put(changed, static_cast<size_t>(pos - changed.begin()) + 4 + offset, value);
        return !lp::thumbnailTimeline(changed, never);
    };
    if (!mutateField("url ", 0, 0) || !mutateField("stsz", 4, 0) || !mutateField("tkhd", 40, 0) ||
        !mutateField("stts", 4, 2) || !mutateField("mdhd", 16, 240001))
        return 8;
    for (const auto &bad :
         {movie("", false), movie("<!DOCTYPE foo [<!ENTITY e 'x'>]>" + xml), movie(xml, true),
          movie(xml, false, 0), movie("<NonRealTimeMeta/>"), Bytes(4 * 1024 * 1024 + 1)}) {
        if (lp::thumbnailTimeline(bad, never))
            return 2;
    }
    for (size_t n = 0; n < seed.size(); ++n)
        if (lp::thumbnailTimeline(std::span(seed).first(n), never))
            return 3;
    if (lp::thumbnailTimeline(seed, [] { return true; }))
        return 4;
    std::string log = xml;
    log.insert(log.find("</NonRealTimeMeta>"),
               "<Group><Item name='CaptureGammaEquation' value='s-log3'/></Group>");
    if (lp::thumbnailTimeline(movie(log), never))
        return 6;
    if (argc == 3 || argc == 4) {
        for (int i = 1; i < 3; ++i) {
            lp::ThumbnailSource source{std::filesystem::path(argv[i]).wstring(), 1, 384, 216, 2.4};
            auto proxy = lp::findThumbnailProxy(source, never);
            if (proxy.match.has_value() != (i == 1)) {
                std::cerr << "Unexpected proxy decision for generated case " << i << "\n";
                return 5;
            }
        }
        if (argc == 4 &&
            lp::findThumbnailProxy({std::filesystem::path(argv[3]).wstring(), 1, 384, 216, 2.4}, never)
                    .route != lp::ThumbnailPreviewRoute::UnsupportedSourceColor)
            return 7;
    }
    return 0;
}
