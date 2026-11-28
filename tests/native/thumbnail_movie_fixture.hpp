#pragma once
#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace preview_fixture {
using Bytes = std::vector<uint8_t>;
inline void put(Bytes &out, size_t at, uint32_t number, size_t width = 4) {
    for (size_t i = 0; i < width; ++i)
        out.at(at + i) = static_cast<uint8_t>(number >> ((width - 1 - i) * 8));
}
inline Bytes join(std::initializer_list<Bytes> pieces) {
    Bytes out;
    for (auto &p : pieces)
        out.insert(out.end(), p.begin(), p.end());
    return out;
}
inline Bytes box(const char (&type)[5], Bytes bytes) {
    Bytes out(8);
    put(out, 0, static_cast<uint32_t>(bytes.size() + 8));
    std::copy_n(type, 4, out.begin() + 4);
    out.insert(out.end(), bytes.begin(), bytes.end());
    return out;
}
inline const std::string xml =
    "<NonRealTimeMeta xmlns='urn:schemas-professionalDisc:nonRealTimeMeta:ver.2.00'><TargetMaterial "
    "umidRef='060A2B340101010501010D4313000000E6307195617405CCFCDBB3FFFE513305'/></NonRealTimeMeta>";
inline Bytes movie(const std::string &message = xml, bool duplicateMaterial = false, uint32_t ticks = 1000) {
    Bytes h(24), v(24), mv(100), md(24), tk(84), table(16), av(78), col(11), sizes(12);
    std::copy_n("nrtm", 4, h.begin() + 8);
    std::copy_n("vide", 4, v.begin() + 8);
    put(mv, 12, 1000);
    put(md, 12, 24000);
    put(md, 16, 240000);
    put(tk, 0, 3);
    put(tk, 20, 10000);
    put(tk, 40, 65536);
    put(tk, 56, 65536);
    put(tk, 72, 0x40000000);
    put(tk, 76, 320u << 16);
    put(tk, 80, 180u << 16);
    put(table, 4, 1);
    put(table, 8, 240);
    put(table, 12, ticks);
    put(sizes, 4, 200);
    put(sizes, 8, 240);
    put(av, 6, 1, 2);
    put(av, 24, 320, 2);
    put(av, 26, 180, 2);
    std::copy_n("nclx", 4, col.begin());
    put(col, 4, 1, 2);
    put(col, 6, 1, 2);
    put(col, 8, 1, 2);
    Bytes prefix(8);
    put(prefix, 4, 1);
    auto sample = box("stsd", join({prefix, box("avc1", join({av, box("colr", col)}))}));
    auto stbl = box("stbl", join({sample, box("stts", table), box("stsz", sizes)}));
    auto dinf = box("dinf", box("dref", join({prefix, box("url ", {0, 0, 0, 1})})));
    auto mdia = box("mdia", join({box("mdhd", md), box("hdlr", v), box("minf", join({dinf, stbl}))}));
    auto meta = box("meta", join({Bytes(4), box("hdlr", h),
                                  box("xml ", join({Bytes(4), Bytes(message.begin(), message.end())}))}));
    return join({box("mvhd", mv), box("trak", join({box("tkhd", tk), mdia})),
                 box("meco", duplicateMaterial ? join({meta, meta}) : meta)});
}
} // namespace preview_fixture
