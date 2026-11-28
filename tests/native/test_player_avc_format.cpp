// Unit checks for lp::avcFormat, which lets the engine skip DXVA attempts that cannot succeed.
#include "player/mp4_frame_times.hpp"
#include "thumbnail_movie_fixture.hpp"
#include <filesystem>
#include <iostream>
#include <windows.h>

namespace {
using preview_fixture::box;
using preview_fixture::Bytes;
using preview_fixture::join;
using preview_fixture::put;

// avcC with one SPS and one PPS. extension: chroma format, luma bits, chroma bits, or none.
Bytes avcc(uint8_t profile, int chroma, int luma, int chromaBits, bool extension = true) {
    Bytes c{1, profile, 0, 0x33, 0xFF, 0xE1, 0, 4, 0x27, profile, 0, 0x33, 1, 0, 2, 0x28, 0xEE};
    if (extension) {
        c.push_back(static_cast<uint8_t>(0xFC | chroma));
        c.push_back(static_cast<uint8_t>(0xF8 | (luma - 8)));
        c.push_back(static_cast<uint8_t>(0xF8 | (chromaBits - 8)));
        c.push_back(0);
    }
    return c;
}
Bytes track(const char (&handler)[5], const char (&entry)[5], const Bytes &config) {
    Bytes hdlr(24), visual(78);
    std::copy_n(handler, 4, hdlr.begin() + 8);
    put(visual, 6, 1, 2);
    Bytes prefix(8);
    put(prefix, 4, 1);
    const auto sample = box(entry, join({visual, box("pasp", Bytes(8)), box("avcC", config)}));
    const auto stbl = box("stbl", box("stsd", join({prefix, sample})));
    return box("trak", box("mdia", join({box("hdlr", hdlr), box("minf", stbl)})));
}
Bytes movie(std::initializer_list<Bytes> tracks) {
    Bytes out = box("mvhd", Bytes(100));
    for (const auto &t : tracks)
        out.insert(out.end(), t.begin(), t.end());
    return out;
}
int failures = 0;
void check(bool condition, const char *name) {
    if (!condition) {
        std::cerr << "FAIL " << name << "\n";
        ++failures;
    }
}
} // namespace

int main() {
    using lp::avcFormat;
    // High 4:2:2 10-bit: the camera case. DXVA cannot decode it.
    const auto camera = avcFormat(movie({track("vide", "avc1", avcc(122, 2, 10, 10))}));
    check(camera && camera->profile == 122 && camera->chromaFormat == 2 && camera->lumaBits == 10 &&
              camera->dxvaIncapable(),
          "4:2:2 10-bit detected");
    // High 10 at 4:2:0, and High 4:4:4 at 8 bits.
    const auto high10 = avcFormat(movie({track("vide", "avc3", avcc(110, 1, 10, 10))}));
    check(high10 && high10->dxvaIncapable(), "4:2:0 10-bit detected");
    const auto full = avcFormat(movie({track("vide", "avc1", avcc(244, 3, 8, 8))}));
    check(full && full->dxvaIncapable(), "4:4:4 8-bit detected");
    // Ordinary High and a High 10 stream that is actually 8-bit stay on the existing order.
    const auto high = avcFormat(movie({track("vide", "avc1", avcc(100, 1, 8, 8))}));
    check(high && !high->dxvaIncapable(), "High 8-bit 4:2:0 unchanged");
    const auto high10Eight = avcFormat(movie({track("vide", "avc1", avcc(110, 1, 8, 8))}));
    check(high10Eight && !high10Eight->dxvaIncapable(), "High 10 profile with 8-bit stream unchanged");
    // Main has no extension and is 8-bit 4:2:0 by definition.
    const auto main = avcFormat(movie({track("vide", "avc1", avcc(77, 0, 8, 8, false))}));
    check(main && !main->dxvaIncapable(), "Main unchanged");
    // Missing extension on a High-family profile: unknown, so no change.
    check(!avcFormat(movie({track("vide", "avc1", avcc(122, 2, 10, 10, false))})),
          "missing extension unknown");
    // Reserved bits not set: treated as absent.
    auto reserved = avcc(122, 2, 10, 10);
    reserved[reserved.size() - 4] = 0x02;
    check(!avcFormat(movie({track("vide", "avc1", reserved)})), "invalid extension unknown");
    // Other codecs, no video, two video tracks: unknown.
    check(!avcFormat(movie({track("vide", "hvc1", avcc(122, 2, 10, 10))})), "HEVC not classified");
    check(!avcFormat(movie({track("soun", "mp4a", avcc(122, 2, 10, 10))})), "no video track");
    const auto video = track("vide", "avc1", avcc(122, 2, 10, 10));
    check(!avcFormat(movie({video, video})), "two video tracks rejected");
    // A sound track before the video track is skipped.
    const auto mixed = avcFormat(movie({track("soun", "mp4a", Bytes(4)), video}));
    check(mixed && mixed->dxvaIncapable(), "sound track skipped");
    // Truncations never crash or classify.
    const auto whole = movie({video});
    for (size_t length = 0; length < whole.size(); ++length)
        if (avcFormat(std::span(whole).first(length)))
            check(false, "truncated movie classified");
    // Oversized SPS length inside avcC.
    auto overrun = avcc(122, 2, 10, 10);
    overrun[7] = 200;
    check(!avcFormat(movie({track("vide", "avc1", overrun)})), "SPS overrun rejected");

    // File path through the same pinned source the engine uses.
    const auto path = std::filesystem::temp_directory_path() /
                      (L"lp-avc-format-" + std::to_wstring(GetCurrentProcessId()) + L".mp4");
    const auto bytes = join({box("ftyp", Bytes(8)), box("mdat", Bytes(32)), box("moov", whole)});
    const auto file =
        CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        std::cerr << "FAIL temporary file\n";
        return 2;
    }
    DWORD written{};
    const bool stored = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) &&
                        written == bytes.size();
    CloseHandle(file);
    bool fromFile = false;
    if (auto source = lp::Mp4FrameSource::bind(path.wstring())) {
        const auto format = avcFormat(*source);
        fromFile = format && format->dxvaIncapable();
    }
    const bool removed = DeleteFileW(path.c_str()) != FALSE;
    check(stored && fromFile, "pinned file classified");
    check(removed, "temporary file removed");
    if (!failures)
        std::cout << "avc format checks passed\n";
    return failures ? 1 : 0;
}
