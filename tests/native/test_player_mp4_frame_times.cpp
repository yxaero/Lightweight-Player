#include "player/mp4_frame_times.hpp"
#include "thumbnail_movie_fixture.hpp"
#include <array>
#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <limits>
#include <random>
#include <string_view>
#include <windows.h>

namespace {
using preview_fixture::box;
using preview_fixture::Bytes;
using preview_fixture::join;
using preview_fixture::put;
const auto never = [] { return false; };
Bytes words(std::initializer_list<uint32_t> values) {
    Bytes out(values.size() * 4);
    size_t pos = 0;
    for (auto value : values) {
        put(out, pos, value);
        pos += 4;
    }
    return out;
}
Bytes movie(bool signedOffsets, bool duplicate = false) {
    Bytes mvhd(100), mdhd(24), tkhd(84), hdlr(24), avc(78);
    put(mvhd, 12, 1000);
    put(mvhd, 16, 1800);
    put(mdhd, 12, 1000);
    put(mdhd, 16, 2180);
    put(tkhd, 0, 3);
    put(tkhd, 12, 14);
    put(tkhd, 20, 1800);
    std::copy_n("vide", 4, hdlr.begin() + 8);
    put(avc, 6, 1, 2);
    const auto prefix = words({0, 1});
    const auto description = box("stsd", join({prefix, box("avc1", avc)}));
    const auto reference = box("dinf", box("dref", join({prefix, box("url ", words({1}))})));
    const auto dt = box("stts", words({0, 4, 1, 360, 1, 480, 1, 440, 1, 400}));
    const auto origin = signedOffsets ? 0u : 500u;
    const auto offsets = box("ctts", words({signedOffsets ? 0x01000000u : 0u, 4, 1, origin, 1, origin + 480,
                                            1, origin - 480, 1, origin}));
    const auto samples =
        box("stbl", join({description, dt, offsets, box("stsz", words({0, 4, 4})),
                          box("stco", words({0, 1, 8})), box("stsc", words({0, 1, 1, 4, 1}))}));
    const auto media =
        box("mdia", join({box("mdhd", mdhd), box("hdlr", hdlr), box("minf", join({reference, samples}))}));
    const auto edit = box("edts", box("elst", words({0, 1, 1800, origin, 0x10000})));
    const auto track = box("trak", join({box("tkhd", tkhd), edit, media}));
    return join({box("mvhd", mvhd), track, duplicate ? track : Bytes{}});
}
bool rejectsChange(Bytes seed, const char (&name)[5], size_t field, uint32_t value) {
    const auto pos = std::search(seed.begin(), seed.end(), name, name + 4);
    if (pos == seed.end())
        return false;
    put(seed, static_cast<size_t>(pos - seed.begin()) + 4 + field, value);
    return !lp::Mp4FrameTimes::parse(seed, never);
}
int stress() {
    const auto controls = std::array{movie(false), movie(true)};
    std::mt19937 gen(20261126);
    const auto end = std::chrono::steady_clock::now() + std::chrono::minutes(5);
    size_t runs = 0;
    do {
        auto input = controls[gen() % controls.size()];
        const unsigned changes = gen() % 8 + 1;
        for (unsigned i = 0; i < changes; ++i)
            input[gen() % input.size()] ^= static_cast<uint8_t>(1u << (gen() % 8));
        if ((gen() & 3) == 0)
            input.resize(gen() % input.size());
        if (auto map = lp::Mp4FrameTimes::parse(input, never);
            map && (!map->exact(0) || !map->exact(map->last()) || !map->size()))
            return 1;
        ++runs;
    } while (std::chrono::steady_clock::now() < end);
    std::cout << "Validated " << runs << " generated MP4 timing mutations in 300 seconds. Seed 20261126.\n";
    return 0;
}
} // namespace

int main(int argc, char **argv) {
    using lp::Mp4FrameSource;
    using lp::Mp4FrameTimes;
    if (argc == 2 && std::string_view(argv[1]) == "--stress")
        return stress();
    if (argc == 3 && std::string_view(argv[1]) == "--dump") {
        auto source = Mp4FrameSource::bind(std::filesystem::path(argv[2]).wstring());
        auto map = source ? Mp4FrameTimes::load(*source, never) : std::nullopt;
        if (!map)
            return 1;
        std::cout << std::setprecision(17);
        for (size_t i = 0; i < map->size(); ++i)
            std::cout << *map->at(i) << '\n';
        return 0;
    }
    for (const auto &seed : {movie(false), movie(true)}) {
        const auto map = Mp4FrameTimes::parse(seed, never);
        if (!map || map->size() != 4 || map->trackId() != 14 || map->last() != 1.28 || map->exact(.822) ||
            map->adjacent(.822, 1) || map->adjacent(0, -1) || map->adjacent(1.28, 1) || map->at(4) ||
            map->exact(std::numeric_limits<double>::quiet_NaN()) || map->exact(.8400004) != .84 ||
            map->adjacent(.84, -1) != .36 || map->adjacent(.36, 1) != .84 || map->adjacent(.84, 0) ||
            map->at(0) != 0 || map->at(1) != .36 || map->at(2) != .84)
            return 2;
        if (!rejectsChange(seed, "mdhd", 12, 0) || !rejectsChange(seed, "stsz", 8, 500001) ||
            !rejectsChange(seed, "stsc", 12, 1) || !rejectsChange(seed, "ctts", 8, 0) ||
            !rejectsChange(seed, "ctts", 0, 0x02000000) || !rejectsChange(seed, "elst", 16, 0) ||
            !rejectsChange(seed, "elst", 12, 777) || !rejectsChange(seed, "elst", 8, 65536) ||
            !rejectsChange(seed, "url ", 0, 0) || !rejectsChange(seed, "stts", 12, 0) ||
            Mp4FrameTimes::parse(seed, [] { return true; }))
            return 3;
        for (size_t len = 0; len < seed.size(); ++len)
            if (Mp4FrameTimes::parse(std::span(seed).first(len), never))
                return 4;
    }
    if (Mp4FrameTimes::parse(movie(true, true), never) ||
        Mp4FrameTimes::parse(join({movie(false), box("mvex", {})}), never) ||
        Mp4FrameSource::bind(L"relative.mp4") || Mp4FrameSource::bind(L"\\\\server\\remote.mp4"))
        return 5;

    const auto path = std::filesystem::temp_directory_path() /
                      (L"lp-range-control-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                       std::to_wstring(GetTickCount64()) + L".mp4");
    const auto file =
        CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return 6;
    const auto bytes = join({box("mdat", Bytes(16)), box("moov", movie(false))});
    DWORD written{};
    const bool stored = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) &&
                        written == bytes.size();
    CloseHandle(file);
    bool read = false, protectedFile = false;
    if (auto source = Mp4FrameSource::bind(path.wstring())) {
        const auto map = Mp4FrameTimes::load(*source, never);
        read = map && map->at(2) == .84;
        const auto writer = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        protectedFile = writer == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION;
        if (writer != INVALID_HANDLE_VALUE)
            CloseHandle(writer);
    }
    const bool released = DeleteFileW(path.c_str()) != FALSE;
    if (!stored || !read || !protectedFile || !released)
        std::cerr << "File binding, read, write exclusion or release failed.\n";
    return stored && read && protectedFile && released ? 0 : 7;
}
