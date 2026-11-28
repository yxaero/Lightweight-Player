#include "mp4_frame_times.hpp"
#include "mp4_boxes.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <filesystem>

namespace lp {
using mp4::File;
struct Mp4FrameSource::Pins {
    std::vector<File> files;
    void open(const std::filesystem::path &path, bool directory) {
        auto h = CreateFileW(
            path.c_str(), directory ? FILE_READ_ATTRIBUTES : GENERIC_READ,
            directory ? FILE_SHARE_READ | FILE_SHARE_WRITE : FILE_SHARE_READ, nullptr, OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT | (directory ? FILE_FLAG_BACKUP_SEMANTICS : 0), nullptr);
        files.emplace_back(h);
        BY_HANDLE_FILE_INFORMATION info{};
        mp4::require(h != INVALID_HANDLE_VALUE && GetFileType(h) == FILE_TYPE_DISK &&
                     GetFileInformationByHandle(h, &info) && !(info.dwFileAttributes & mp4::unsuitable) &&
                     bool(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == directory);
    }
};

std::optional<Mp4FrameSource> Mp4FrameSource::bind(const std::wstring &raw) {
    namespace fs = std::filesystem;
    try {
        const fs::path path(raw);
        mp4::require(raw.size() >= 4 && raw.size() < 32768 && raw[1] == L':' && raw[2] == L'\\' &&
                     ((raw[0] >= L'A' && raw[0] <= L'Z') || (raw[0] >= L'a' && raw[0] <= L'z')) &&
                     raw.find(L':', 2) == raw.npos && raw.find(L'\0') == raw.npos &&
                     path == path.lexically_normal() &&
                     CompareStringOrdinal(path.extension().c_str(), -1, L".mp4", -1, TRUE) == CSTR_EQUAL);
        auto parent = path.root_path();
        const auto drive = GetDriveTypeW(parent.c_str());
        mp4::require(drive == DRIVE_FIXED || drive == DRIVE_REMOVABLE || drive == DRIVE_RAMDISK ||
                     drive == DRIVE_CDROM);
        auto pins = std::make_shared<Pins>();
        pins->files.reserve(65);
        pins->open(parent, true);
        for (const auto &part : path.parent_path().relative_path()) {
            mp4::require(pins->files.size() < 64 && !part.empty() && part != L"." && part != L"..");
            parent /= part;
            pins->open(parent, true);
        }
        pins->open(path, false);
        Mp4FrameSource source;
        source.pins_ = std::move(pins);
        return source;
    } catch (const mp4::Unsupported &) {
        return {};
    } catch (const std::exception &) {
        return {};
    }
}

namespace {
using namespace mp4;
constexpr uint32_t maxSamples = 500000, maxScale = 1000000;
struct Timeline {
    uint32_t track{}, scale{};
    std::vector<int64_t> ticks;
};

void checkReference(Reader &reader, const Boxes &minf) {
    const auto dref = one(reader.children(one(minf, tag("dinf")).body), tag("dref")).body;
    require(integer(dref, 0) == 0 && integer(dref, 4) == 1);
    const auto references = reader.children(dref, 8);
    require(references.size() == 1 && references[0].type == tag("url ") && references[0].body.size() == 4 &&
            integer(references[0].body, 0) == 1);
}

uint32_t tableCount(Bytes table, unsigned stride) {
    const auto n = integer(table, 4);
    require(n > 0 && n <= maxSamples && table.size() == 8ULL + uint64_t(n) * stride);
    return n;
}

uint32_t videoSamples(Reader &reader, const Boxes &stbl) {
    const auto stsd = one(stbl, tag("stsd")).body;
    require(integer(stsd, 0) == 0 && integer(stsd, 4) == 1);
    const auto entries = reader.children(stsd, 8);
    require(entries.size() == 1 &&
            (entries[0].type == tag("avc1") || entries[0].type == tag("hvc1") ||
             entries[0].type == tag("hev1")) &&
            entries[0].body.size() >= 78 && integer(entries[0].body, 6, 2) == 1);
    const auto sizes = one(stbl, tag("stsz")).body;
    const auto count = integer(sizes, 8);
    require(integer(sizes, 0) == 0 && count > 0 && count <= maxSamples &&
            sizes.size() == 12ULL + (integer(sizes, 4) ? 0ULL : 4ULL * count) &&
            !one(stbl, tag("stz2"), false).type && !one(stbl, tag("cslg"), false).type);

    const auto small = one(stbl, tag("stco"), false), large = one(stbl, tag("co64"), false);
    require(bool(small.type) != bool(large.type));
    const auto offsets = small.type ? small.body : large.body;
    require(integer(offsets, 0) == 0);
    const auto chunks = tableCount(offsets, small.type ? 4 : 8);
    const auto stsc = one(stbl, tag("stsc")).body;
    const auto runs = tableCount(stsc, 12);
    require(integer(stsc, 0) == 0 && integer(stsc, 8) == 1);
    uint64_t samples = 0;
    for (uint32_t i = 0; i < runs; ++i) {
        if (!(i % 1024))
            require(!reader.cancelled());
        const size_t p = 8 + 12 * i;
        const auto first = integer(stsc, p), next = i + 1 == runs ? chunks + 1 : integer(stsc, p + 12);
        const auto perChunk = integer(stsc, p + 4);
        require(first < next && next <= chunks + 1 && perChunk > 0 && integer(stsc, p + 8) == 1);
        samples += uint64_t(next - first) * perChunk;
        require(samples <= count);
    }
    require(samples == count);
    return count;
}

std::vector<int64_t> presentationTicks(Reader &reader, const Boxes &stbl, int64_t origin) {
    const auto count = videoSamples(reader, stbl);
    std::vector<int64_t> ticks;
    ticks.reserve(count);
    const auto stts = one(stbl, tag("stts")).body;
    const auto dtsRuns = tableCount(stts, 8);
    require(integer(stts, 0) == 0);
    int64_t dts = -origin;
    for (uint32_t i = 0; i < dtsRuns; ++i) {
        const auto n = integer(stts, 8 + i * 8), delta = integer(stts, 12 + i * 8);
        require(n > 0 && n <= count - ticks.size() && delta > 0);
        for (uint32_t j = 0; j < n; ++j) {
            if (!(ticks.size() % 1024))
                require(!reader.cancelled());
            ticks.push_back(dts);
            dts += delta;
        }
    }
    require(ticks.size() == count);
    if (auto box = one(stbl, tag("ctts"), false); box.type) {
        const auto ctts = box.body;
        const auto flags = integer(ctts, 0);
        const auto runs = tableCount(ctts, 8);
        require(flags == 0 || flags == 0x01000000);
        size_t sample = 0;
        for (uint32_t i = 0; i < runs; ++i) {
            const auto n = integer(ctts, 8 + i * 8), offset = integer(ctts, 12 + i * 8);
            require(n > 0 && n <= count - sample);
            const int64_t shift =
                flags ? static_cast<int64_t>(std::bit_cast<int32_t>(offset)) : int64_t(offset);
            for (const auto end = sample + n; sample < end; ++sample) {
                if (!(sample % 1024))
                    require(!reader.cancelled());
                ticks[sample] += shift;
            }
        }
        require(sample == count);
        std::sort(ticks.begin(), ticks.end());
    }
    require(ticks.front() == 0 && std::adjacent_find(ticks.begin(), ticks.end()) == ticks.end() &&
            !reader.cancelled());
    return ticks;
}

Timeline parseMovie(Bytes movie, const std::function<bool()> &cancelled) {
    Reader reader{cancelled};
    const auto boxes = reader.children(movie);
    require(!one(boxes, tag("mvex"), false).type);
    const auto mvhd = one(boxes, tag("mvhd")).body;
    const auto movieScale = integer(mvhd, 12);
    require(integer(mvhd, 0) == 0 && movieScale > 0 && movieScale <= maxScale);
    Timeline out;
    for (const auto &box : boxes) {
        if (box.type != tag("trak"))
            continue;
        const auto track = reader.children(box.body), media = reader.children(one(track, tag("mdia")).body);
        const auto minf = reader.children(one(media, tag("minf")).body);
        checkReference(reader, minf);
        const auto type = integer(one(media, tag("hdlr")).body, 8);
        if (type != tag("vide")) {
            require(type == tag("soun"));
            continue;
        }
        const auto tkhd = one(track, tag("tkhd")).body, mdhd = one(media, tag("mdhd")).body;
        require(out.ticks.empty() && integer(tkhd, 0, 1) == 0 && (integer(tkhd, 0) & 1) &&
                integer(mdhd, 0) == 0);
        out.track = integer(tkhd, 12);
        out.scale = integer(mdhd, 12);
        uint32_t span = integer(tkhd, 20);
        require(out.track > 0 && out.scale > 0 && out.scale <= maxScale && span > 0 && span != UINT32_MAX);
        int64_t origin = 0;
        if (auto edits = one(track, tag("edts"), false); edits.type) {
            const auto edit = one(reader.children(edits.body), tag("elst")).body;
            require(edit.size() == 20 && integer(edit, 0) == 0 && integer(edit, 4) == 1 &&
                    integer(edit, 16) == 0x10000);
            const auto duration = integer(edit, 8);
            // FFmpeg can round track and edit durations in opposite directions in movie timebase.
            require(duration > 0 && std::abs(int64_t(duration) - span) <= 1);
            span = duration;
            origin = std::bit_cast<int32_t>(integer(edit, 12));
            require(origin >= 0);
        }
        out.ticks = presentationTicks(reader, reader.children(one(minf, tag("stbl")).body), origin);
        // Reject trims, empty lead-ins and repeated/overlapping timestamps. Keeping ticks in a
        // bounded media span also makes double-precision lookup much finer than one IPC tick.
        require(out.ticks.back() <= int64_t(out.scale) * 10000000 &&
                static_cast<uint64_t>(out.ticks.back()) * movieScale < uint64_t(span) * out.scale);
    }
    require(!out.ticks.empty());
    return out;
}
} // namespace

namespace {
// Profiles 66, 77 and 88 never carry the extension; their streams are 8-bit 4:2:0 by definition.
std::optional<AvcFormat> avcConfiguration(mp4::Bytes c) {
    using mp4::integer;
    using mp4::require;
    require(c.size() >= 7 && c[0] == 1);
    const uint8_t profile = c[1];
    size_t at = 5;
    const unsigned sequences = c[at++] & 0x1F;
    for (unsigned i = 0; i < sequences; ++i) {
        const size_t length = integer(c, at, 2);
        at += 2;
        require(length <= c.size() - at);
        at += length;
    }
    require(at < c.size());
    const unsigned pictures = c[at++];
    for (unsigned i = 0; i < pictures; ++i) {
        const size_t length = integer(c, at, 2);
        at += 2;
        require(length <= c.size() - at);
        at += length;
    }
    if (profile == 66 || profile == 77 || profile == 88)
        return AvcFormat{profile, 1, 8, 8};
    // Older writers omit the extension. Its reserved bits are all ones when present.
    if (c.size() - at < 4 || (c[at] & 0xFC) != 0xFC || (c[at + 1] & 0xF8) != 0xF8 ||
        (c[at + 2] & 0xF8) != 0xF8)
        return {};
    return AvcFormat{profile, static_cast<uint8_t>(c[at] & 3), static_cast<uint8_t>(8 + (c[at + 1] & 7)),
                     static_cast<uint8_t>(8 + (c[at + 2] & 7))};
}

std::optional<AvcFormat> parseAvc(mp4::Bytes movie, const std::function<bool()> &cancelled) {
    using namespace mp4;
    Reader reader{cancelled};
    std::optional<AvcFormat> found;
    bool video = false;
    for (const auto &box : reader.children(movie)) {
        if (box.type != tag("trak"))
            continue;
        const auto track = reader.children(box.body), media = reader.children(one(track, tag("mdia")).body);
        if (integer(one(media, tag("hdlr")).body, 8) != tag("vide"))
            continue;
        require(!video);
        video = true;
        const auto minf = reader.children(one(media, tag("minf")).body);
        const auto stsd = one(reader.children(one(minf, tag("stbl")).body), tag("stsd")).body;
        require(integer(stsd, 0) == 0 && integer(stsd, 4) == 1);
        const auto entries = reader.children(stsd, 8);
        require(entries.size() == 1);
        if (entries[0].type != tag("avc1") && entries[0].type != tag("avc3"))
            return {};
        // A VisualSampleEntry has 78 bytes of fixed fields before its child boxes.
        found = avcConfiguration(one(reader.children(entries[0].body, 78), tag("avcC")).body);
    }
    return found;
}
} // namespace

std::optional<AvcFormat> avcFormat(std::span<const uint8_t> movie) {
    const std::function<bool()> never = [] { return false; };
    try {
        if (movie.size() > mp4::maxMoov)
            return {};
        return parseAvc(movie, never);
    } catch (const mp4::Unsupported &) {
        return {};
    } catch (const std::exception &) {
        return {};
    }
}

std::optional<AvcFormat> avcFormat(const Mp4FrameSource &source) {
    const std::function<bool()> never = [] { return false; };
    try {
        if (!source.pins_)
            return {};
        File file(ReOpenFile(source.pins_->files.back().h, GENERIC_READ, FILE_SHARE_READ, 0));
        mp4::require(file.h != INVALID_HANDLE_VALUE);
        return parseAvc(mp4::readMovie(file.h, never), never);
    } catch (const mp4::Unsupported &) {
        return {};
    } catch (const std::exception &) {
        return {};
    }
}

std::optional<Mp4FrameTimes> Mp4FrameTimes::load(const Mp4FrameSource &source,
                                                 const std::function<bool()> &cancelled) {
    try {
        if (!source.pins_ || !cancelled || cancelled())
            return {};
        // Independent file position even if another query owns the same source lease.
        File file(ReOpenFile(source.pins_->files.back().h, GENERIC_READ, FILE_SHARE_READ, 0));
        mp4::require(file.h != INVALID_HANDLE_VALUE);
        return parse(mp4::readMovie(file.h, cancelled), cancelled);
    } catch (const mp4::Unsupported &) {
        return {};
    } catch (const std::exception &) {
        return {};
    }
}

std::optional<Mp4FrameTimes> Mp4FrameTimes::parse(std::span<const uint8_t> movie,
                                                  const std::function<bool()> &cancelled) {
    try {
        if (movie.size() > mp4::maxMoov || !cancelled || cancelled())
            return {};
        auto timeline = parseMovie(movie, cancelled);
        return Mp4FrameTimes(timeline.track, timeline.scale, std::move(timeline.ticks));
    } catch (const mp4::Unsupported &) {
        return {};
    } catch (const std::exception &) {
        return {};
    }
}

std::optional<size_t> Mp4FrameTimes::index(double seconds) const {
    constexpr double tolerance = 0.00000051;
    if (!std::isfinite(seconds) || seconds < 0 || seconds > last() + tolerance)
        return {};
    const double low = (seconds - tolerance) * scale_, high = (seconds + tolerance) * scale_;
    const auto first = std::lower_bound(ticks_->begin(), ticks_->end(), low);
    if (first == ticks_->end() || *first > high || (first + 1 != ticks_->end() && first[1] <= high))
        return {};
    return static_cast<size_t>(first - ticks_->begin());
}

std::optional<double> Mp4FrameTimes::at(size_t i) const {
    if (i >= size())
        return {};
    return static_cast<double>((*ticks_)[i]) / scale_;
}
std::optional<double> Mp4FrameTimes::exact(double seconds) const {
    const auto i = index(seconds);
    return i ? at(*i) : std::nullopt;
}
std::optional<double> Mp4FrameTimes::adjacent(double seconds, int direction) const {
    const auto i = index(seconds);
    if (!i || (direction != 1 && direction != -1) || (direction < 0 && *i == 0))
        return {};
    return at(direction < 0 ? *i - 1 : *i + 1);
}
} // namespace lp
