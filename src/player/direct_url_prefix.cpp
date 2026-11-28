#include "direct_url_prefix.hpp"

#include <algorithm>
#include <array>
#include <limits>

namespace lp::direct_prefix {
using namespace mp4;

Bounds locate(HANDLE source, uint64_t received, uint64_t total, const std::function<bool()> &stop) {
    bool movie = false;
    unsigned count = 0;
    for (uint64_t at = 0; at < total;) {
        require(++count <= 128 && !stop() && total - at >= 8);
        if (at + 8 > received)
            return {at + 8, 0};
        std::array<uint8_t, 8> raw{};
        readAt(source, at, raw);
        const auto type = integer(raw, 4);
        uint64_t size = integer(raw, 0), header = 8;
        if (size == 1) {
            header = 16;
            require(total - at >= header);
            if (at + header > received)
                return {at + header, 0};
            readAt(source, at + 8, raw);
            size = (uint64_t(integer(raw, 0)) << 32) | integer(raw, 4);
        } else if (!size) {
            size = total - at;
        }
        require(size >= header && size <= total - at);
        if (type == tag("mdat")) {
            require(movie && size > header && at + size == total);
            return {0, at + header};
        }
        if (!at)
            require(type == tag("ftyp") && size <= 4096);
        else if (type == tag("moov")) {
            require(!movie && size > header && size - header <= maxMoov);
            movie = true;
        } else
            require(type == tag("free") || type == tag("skip") || type == tag("wide"));
        at += size;
    }
    throw Unsupported{};
}

namespace {
struct Header {
    std::vector<uint8_t> data;
    void set(size_t at, uint32_t value) {
        for (unsigned i = 0; i < 4; ++i)
            data[at + i] = static_cast<uint8_t>(value >> (24 - 8 * i));
    }
    void word(uint32_t value) {
        const size_t at = data.size();
        data.resize(at + 4);
        set(at, value);
    }
    size_t begin(uint32_t type) {
        const size_t at = data.size();
        word(0);
        word(type);
        return at;
    }
    void end(size_t at) { set(at, static_cast<uint32_t>(data.size() - at)); }
    void copy(Box box) {
        const auto at = begin(box.type);
        data.insert(data.end(), box.body.begin(), box.body.end());
        end(at);
    }
    void duration(Box box, size_t field, uint32_t value) {
        const auto at = data.size();
        copy(box);
        set(at + 8 + field, value);
    }
    void fields(uint32_t type, std::initializer_list<uint32_t> fields) {
        const auto at = begin(type);
        for (const auto value : fields)
            word(value);
        end(at);
    }
};

struct Samples {
    Box description;
    Bytes sizes, sync;
    uint32_t fixed{}, count{}, step{}, keep{}, keys{};
    uint64_t copyBytes{};
};
Samples samples(Reader &reader, const Boxes &tables, uint32_t scale, uint64_t payload, uint64_t total) {
    for (auto box : tables)
        require(box.type == tag("stsd") || box.type == tag("stts") || box.type == tag("stsz") ||
                box.type == tag("stsc") || box.type == tag("stco") || box.type == tag("co64") ||
                box.type == tag("stss"));
    Samples s;
    s.description = one(tables, tag("stsd"));
    require(integer(s.description.body, 0) == 0 && integer(s.description.body, 4) == 1);
    const auto descriptions = reader.children(s.description.body, 8);
    require(descriptions.size() == 1 && descriptions.front().type == tag("avc1"));
    const auto extensions = reader.children(descriptions.front().body, 78);
    const auto config = one(extensions, tag("avcC")).body;
    require(config.size() >= 7 && config[0] == 1);
    for (auto box : extensions)
        require(box.type == tag("avcC") || box.type == tag("pasp") || box.type == tag("btrt") ||
                box.type == tag("colr") || box.type == tag("clap") || box.type == tag("fiel") ||
                box.type == tag("gama"));
    s.sizes = one(tables, tag("stsz")).body;
    s.fixed = integer(s.sizes, 4);
    s.count = integer(s.sizes, 8);
    require(integer(s.sizes, 0) == 0 && s.count <= 1000000 && s.count >= 3 &&
            s.sizes.size() == 12 + (s.fixed ? 0 : uint64_t(s.count) * 4));
    const auto times = one(tables, tag("stts")).body;
    require(times.size() == 16 && integer(times, 0) == 0 && integer(times, 4) == 1 &&
            integer(times, 8) == s.count);
    s.step = integer(times, 12);
    require(s.step && uint64_t(s.step) * s.count < UINT32_MAX);
    s.keep = static_cast<uint32_t>((3ull * scale + s.step - 1) / s.step);
    require(s.keep >= 2 && s.keep < s.count);
    auto offsets = one(tables, tag("stco"), false);
    const auto wide = one(tables, tag("co64"), false);
    require(bool(offsets.type) != bool(wide.type));
    if (wide.type)
        offsets = wide;
    const auto stride = wide.type ? 8u : 4u;
    const auto chunks = integer(offsets.body, 4);
    const auto map = one(tables, tag("stsc")).body;
    const auto runs = integer(map, 4);
    require(integer(offsets.body, 0) == 0 && integer(map, 0) == 0 && chunks && runs && runs <= chunks &&
            runs <= s.count && chunks <= s.count && offsets.body.size() == 8ull + stride * uint64_t(chunks) &&
            map.size() == 8ull + 12ull * runs && integer(map, 8) == 1);
    uint32_t sample = 0;
    uint64_t cursor = payload;
    for (uint32_t run = 0; run < runs; ++run) {
        const auto first = integer(map, 8 + size_t(run) * 12);
        const auto next = run + 1 == runs ? chunks + 1 : integer(map, 20 + size_t(run) * 12);
        const auto per = integer(map, 12 + size_t(run) * 12);
        require(first < next && next <= chunks + 1 && per && integer(map, 16 + size_t(run) * 12) == 1);
        for (uint32_t chunk = first; chunk < next; ++chunk) {
            const size_t at = 8 + size_t(chunk - 1) * stride;
            require((!wide.type || integer(offsets.body, at) == 0) &&
                    integer(offsets.body, at + stride - 4) == cursor && per <= s.count - sample);
            for (uint32_t i = 0; i < per; ++i, ++sample) {
                if (sample % 1024 == 0)
                    require(!reader.cancelled());
                const auto bytes = s.fixed ? s.fixed : integer(s.sizes, 12 + size_t(sample) * 4);
                require(bytes && bytes <= total - cursor);
                cursor += bytes;
                if (sample + 1 == s.keep)
                    s.copyBytes = cursor - payload;
            }
        }
    }
    require(sample == s.count && cursor == total && s.copyBytes && s.copyBytes <= 8 * 1024 * 1024);
    if (const auto sync = one(tables, tag("stss"), false); sync.type) {
        s.sync = sync.body;
        const auto count = integer(s.sync, 4);
        require(integer(s.sync, 0) == 0 && count && count <= s.count &&
                s.sync.size() == 8ull + 4ull * count && integer(s.sync, 8) == 1);
        uint32_t previous = 0;
        for (uint32_t i = 0; i < count; ++i) {
            if (i % 1024 == 0)
                require(!reader.cancelled());
            const auto frame = integer(s.sync, 8 + size_t(i) * 4);
            require(frame > previous && frame <= s.count);
            previous = frame;
            s.keys += frame <= s.keep;
        }
    }
    return s;
}
} // namespace

Plan prepare(Bytes movie, uint64_t payload, uint64_t total, const std::function<bool()> &stop) {
    Reader reader{stop};
    const auto moov = reader.children(movie), track = reader.children(one(moov, tag("trak")).body);
    const auto media = reader.children(one(track, tag("mdia")).body);
    const auto minf = reader.children(one(media, tag("minf")).body);
    const auto mvhd = one(moov, tag("mvhd")), tkhd = one(track, tag("tkhd"));
    const auto mdhd = one(media, tag("mdhd")), hdlr = one(media, tag("hdlr"));
    require(mvhd.body.size() == 100 && tkhd.body.size() == 84 && mdhd.body.size() == 24 &&
            integer(mvhd.body, 0) == 0 && integer(tkhd.body, 0, 1) == 0 && (integer(tkhd.body, 0) & 1) &&
            integer(mdhd.body, 0) == 0 && integer(hdlr.body, 8) == tag("vide"));
    const auto scale = integer(mdhd.body, 12), movieScale = integer(mvhd.body, 12);
    require(scale && scale <= 1000000 && movieScale && movieScale <= 1000000 && payload < total);
    const auto s = samples(reader, reader.children(one(minf, tag("stbl")).body), scale, payload, total);
    const auto fullTicks = s.step * s.count, ticks = s.step * s.keep;
    const uint64_t movieSpan = (uint64_t(fullTicks) * movieScale + scale / 2) / scale;
    const uint64_t prefixSpan = (uint64_t(ticks) * movieScale + scale / 2) / scale;
    require(prefixSpan && prefixSpan < UINT32_MAX && movieSpan && movieSpan < UINT32_MAX &&
            integer(mdhd.body, 16) == fullTicks);
    const auto nearSpan = [&](uint32_t value) {
        return value && value + 1ull >= movieSpan && value <= movieSpan + 1;
    };
    require(nearSpan(integer(mvhd.body, 16)) && nearSpan(integer(tkhd.body, 20)));
    if (auto edit = one(track, tag("edts"), false); edit.type) {
        const auto edits = reader.children(edit.body);
        const auto elst = one(edits, tag("elst")).body;
        require(edits.size() == 1 && elst.size() == 20 && integer(elst, 0) == 0 && integer(elst, 4) == 1 &&
                nearSpan(integer(elst, 8)) && integer(elst, 12) == 0 && integer(elst, 16) == 0x10000);
    }
    // A fresh header contains only the retained video track. No source offsets or stale counts survive.
    Header out;
    out.fields(tag("ftyp"), {tag("isom"), 0x200, tag("isom"), tag("iso2"), tag("avc1"), tag("mp41")});
    const auto movieAt = out.begin(tag("moov"));
    out.duration(mvhd, 16, static_cast<uint32_t>(prefixSpan));
    const auto trackAt = out.begin(tag("trak"));
    out.duration(tkhd, 20, static_cast<uint32_t>(prefixSpan));
    const auto mediaAt = out.begin(tag("mdia"));
    out.duration(mdhd, 16, ticks);
    out.copy(hdlr);
    const auto minfAt = out.begin(tag("minf"));
    out.copy(one(minf, tag("vmhd")));
    out.copy(one(minf, tag("dinf")));
    const auto tableAt = out.begin(tag("stbl"));
    out.copy(s.description);
    out.fields(tag("stts"), {0, 1, s.keep, s.step});
    if (!s.sync.empty()) {
        const auto at = out.begin(tag("stss"));
        out.word(0);
        out.word(s.keys);
        const auto keys = s.sync.subspan(8, size_t(s.keys) * 4);
        out.data.insert(out.data.end(), keys.begin(), keys.end());
        out.end(at);
    }
    out.fields(tag("stsc"), {0, 1, 1, s.keep, 1});
    const auto sizeAt = out.begin(tag("stsz"));
    out.word(0);
    out.word(s.fixed);
    out.word(s.keep);
    if (!s.fixed) {
        const auto sizes = s.sizes.subspan(12, size_t(s.keep) * 4);
        out.data.insert(out.data.end(), sizes.begin(), sizes.end());
    }
    out.end(sizeAt);
    out.fields(tag("stco"), {0, 1, 0});
    const auto offsetAt = out.data.size() - 4;
    for (const auto at : {tableAt, minfAt, mediaAt, trackAt, movieAt})
        out.end(at);
    out.word(static_cast<uint32_t>(8 + s.copyBytes));
    out.word(tag("mdat"));
    out.set(offsetAt, static_cast<uint32_t>(out.data.size()));
    return {std::move(out.data),
            payload,
            s.copyBytes,
            static_cast<double>(ticks) / scale,
            static_cast<double>(ticks - s.step) / scale,
            static_cast<double>(fullTicks) / scale};
}

void write(const Plan &plan, HANDLE source, HANDLE destination, const std::function<bool()> &stop) {
    const auto append = [&](Bytes data) {
        DWORD written{};
        require(WriteFile(destination, data.data(), static_cast<DWORD>(data.size()), &written, nullptr) &&
                written == data.size());
    };
    append(plan.header);
    std::array<uint8_t, 65536> buffer{};
    for (uint64_t at = 0; at < plan.bytes;) {
        require(!stop());
        auto part =
            std::span(buffer).first(static_cast<size_t>(std::min<uint64_t>(plan.bytes - at, buffer.size())));
        readAt(source, plan.offset + at, part);
        append(part);
        at += part.size();
    }
}
} // namespace lp::direct_prefix
