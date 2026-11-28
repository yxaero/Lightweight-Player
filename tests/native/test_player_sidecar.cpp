#include "fixture_junction.hpp"
#include "player/local_file.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
namespace fs = std::filesystem;
using lp::local::Handle;
using lp::local::openSubtitleSidecar;

void require(bool value, const char *reason) {
    if (!value)
        throw std::runtime_error(reason);
}

struct Fixture {
    fs::path root;
    Fixture() {
        root = fs::temp_directory_path() / (L"lp-srt-unit-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                            std::to_wstring(GetTickCount64()));
        require(fs::create_directory(root), "unique synthetic directory unavailable");
    }
    ~Fixture() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};

void write(const fs::path &path, const char *bytes) {
    std::ofstream out(path, std::ios::binary);
    out << bytes;
    out.close();
    require(out.good(), "could not write synthetic fixture");
}

void rejected(const std::wstring &video, const char *reason) {
    const auto found = openSubtitleSidecar(video);
    require(!found.file && found.path.empty(), reason);
}

void exact(const fs::path &video, const fs::path &expected, char expectedFirst) {
    const auto found = openSubtitleSidecar(video.native());
    require(found.file && found.path == expected.native(), "did not return the exact generated sibling");
    char first{};
    DWORD bytes{};
    require(ReadFile(found.file.get(), &first, 1, &bytes, nullptr) && bytes == 1 && first == expectedFirst,
            "returned handle was not readable or belonged to a different file");
    // An automatic track remains bound to the inspected file while mpv takes its read handle.
    Handle competing(CreateFileW(expected.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                 OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    require(!competing && GetLastError() == ERROR_SHARING_VIOLATION, "candidate changed during selection");
}

void manual(const fs::path &dir) {
    using lp::local::openManualSubtitle;
    const auto vtt = dir / L"\u03a9 selected captions.VTT", ass = dir / L"authored.ass",
               ssa = dir / L"older style.ssa", srt = dir / L"explicit.srt";
    write(vtt, "\xef\xbb\xbfWEBVTT\r\n\r\n1\r\n00:00:01.000 --> 00:00:03.000\r\n\xe7\x8c\xab\nline 2\n");
    write(ass, "[Script Info]\nScriptType: v4.00+\n[V4+ Styles]\n[Events]\n"
               "Dialogue: 0,0:00:01.00,0:00:03.00,Default,,0,0,0,,label\n");
    write(ssa, "; generated\n[Script Info]\nScriptType: v4.00\n[V4 Styles]\n[Events]\n"
               "Dialogue: Marked=0,0:00:01.00,0:00:03.00,Default,,0,0,0,,label\n");
    write(srt, "1\r\n00:00:01,000 --> 00:00:03,000\r\ncaption");
    for (const auto &path : {srt, vtt, ass, ssa}) {
        auto selected = openManualSubtitle(path.native());
        require(selected.file && selected.path == path.native(), "supported manual subtitle rejected");
        char first{};
        DWORD got{};
        require(ReadFile(selected.file.get(), &first, 1, &got, nullptr) && got == 1,
                "lease not readable from start");
        for (DWORD access : {static_cast<DWORD>(GENERIC_WRITE), static_cast<DWORD>(DELETE)}) {
            Handle contender(CreateFileW(path.c_str(), access,
                                         FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                         OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
            require(!contender && GetLastError() == ERROR_SHARING_VIOLATION,
                    "manual subtitle lease did not bind identity");
        }
    }
    {
        std::ofstream wide(srt, std::ios::binary | std::ios::trunc);
        const std::wstring text = L"\ufeff1\r\n00:00:01,000 --> 00:00:03,000\r\nwide";
        wide.write(reinterpret_cast<const char *>(text.data()),
                   static_cast<std::streamsize>(text.size() * sizeof(wchar_t)));
    }
    require(static_cast<bool>(openManualSubtitle(srt.native()).file), "UTF-16 SubRip regression");
    const auto reject = [&](const std::wstring &name) {
        auto selected = openManualSubtitle(name);
        require(!selected.file && selected.path.empty(), "unsafe or invalid manual subtitle admitted");
    };
    write(vtt, "placeholder");
    reject(vtt.native());
    write(vtt, "WEBVTT\n\nwrong cue\n");
    reject(vtt.native());
    write(vtt, "WEBVTT\n\n00:00:01.000 --> 00:00:02.000\n\xff");
    reject(vtt.native());
    write(ass, "[Script Info]\n[Events]\nDialogue: broken\n");
    reject(ass.native());
    write(ssa, "WEBVTT\n\n00:00:01.000 --> 00:00:03.000\ntext\n");
    reject(ssa.native());
    write(srt, "#EXTM3U\n00:00:01,000 --> 00:00:03,000\n");
    reject(srt.native());
    write(vtt, "");
    reject(vtt.native());
    reject((dir / L"missing.ass").native());
    reject((dir / L"unsupported.txt").native());
    const auto directory = dir / L"directory.ssa";
    require(fs::create_directory(directory), "directory-shaped manual subtitle fixture");
    reject(directory.native());
    reject(L"https://invalid.test/generated.vtt");
    reject(L"\\\\localhost\\generated\\source.ass");
    reject(L"\\\\?\\" + vtt.native());
    reject(vtt.native() + L":stream.ass");
    reject(vtt.native() + std::wstring(1, L'\0') + L".vtt");
    const std::string header = "WEBVTT\n\n00:00:01.000 --> 00:00:03.000\nsample\n\nNOTE\n";
    {
        std::ofstream bounded(vtt, std::ios::binary | std::ios::trunc);
        bounded << header << std::string(lp::local::subtitleByteLimit - header.size(), 'a');
    }
    require(static_cast<bool>(openManualSubtitle(vtt.native()).file), "manual subtitle at byte cap rejected");
    fs::resize_file(vtt, lp::local::subtitleByteLimit + 1);
    reject(vtt.native());
    write(vtt, header.c_str());
    Handle exclusive(
        CreateFileW(vtt.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    require(static_cast<bool>(exclusive), "exclusive manual fixture");
    reject(vtt.native());
}

void check() {
    Fixture fixture;
    const auto dir = fixture.root / L"first", other = fixture.root / L"other";
    require(fs::create_directory(dir) && fs::create_directory(other), "could not create private siblings");
    const auto video = dir / L"\u526a\u8f91 A.take.02.mp4";
    auto sidecar = video;
    sidecar.replace_extension(L".srt");
    const auto secondVideo = other / video.filename(), secondSrt = other / sidecar.filename();
    write(video, "v");
    write(secondVideo, "w");
    manual(dir);
    write(secondSrt, "B");
    write(dir / L"\u526a\u8f91 A.take.srt", "a");
    write(dir / L"\u526a\u8f91 A.take.02.en.srt", "b");
    write(dir / L"\u526a\u8f91 A.take.02.srt.bak", "c");
    rejected(video.native(), "a near match or another directory was used");
    exact(secondVideo, secondSrt, 'B');
    require(fs::create_directory(sidecar), "could not create directory-shaped candidate");
    rejected(video.native(), "a directory-shaped SRT was accepted");
    require(fs::remove(sidecar), "could not remove own empty test directory");
    write(sidecar, "");
    rejected(video.native(), "empty SRT was accepted");
    write(sidecar, "A");
    constexpr auto limit = 4u * 1024 * 1024;
    fs::resize_file(sidecar, limit + 1);
    rejected(video.native(), "oversize SRT was accepted");
    fs::resize_file(sidecar, limit);
    exact(video, sidecar, 'A');
    {
        Handle exclusive(CreateFileW(sidecar.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                                     FILE_ATTRIBUTE_NORMAL, nullptr));
        require(static_cast<bool>(exclusive), "unable to establish the exclusive-read fixture");
        rejected(video.native(), "locked file was accepted");
    }
    exact(video, sidecar, 'A');
    rejected(sidecar.native(), "the opened subtitle itself was submitted as a sibling");
    rejected(L"https://invalid.test/fixture.mp4", "URL accepted");
    rejected(L"\\\\localhost\\unused-local-share\\fixture.mp4", "UNC name accepted");
    rejected(L"\\\\?\\" + video.native(), "extended device path accepted");
    rejected(L"\\\\.\\pipe\\generated-fixture", "device name accepted");
    rejected(video.native() + L":generated", "alternate data stream accepted");
    rejected(video.native() + std::wstring(1, L'\0') + L".mp4", "embedded NUL accepted");
    require(fs::remove(sidecar), "the closed candidate handle was retained");
    constexpr DWORD unprivileged = SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE;
    if (CreateSymbolicLinkW(sidecar.c_str(), secondSrt.c_str(), unprivileged))
        rejected(video.native(), "leaf reparse point was followed");
    else {
        const auto error = GetLastError();
        require(error == ERROR_PRIVILEGE_NOT_HELD || error == ERROR_ACCESS_DENIED ||
                    error == ERROR_INVALID_PARAMETER || error == ERROR_NOT_SUPPORTED,
                "unexpected failure creating test link");
        std::cout << "SKIPPED file symbolic link on this runner (" << error << ")\n";
    }
    const auto alias = fixture.root / L"alias";
    if (CreateSymbolicLinkW(alias.c_str(), other.c_str(), SYMBOLIC_LINK_FLAG_DIRECTORY | unprivileged))
        rejected((alias / secondVideo.filename()).native(), "directory reparse point was followed");
    else {
        const auto error = GetLastError();
        require(error == ERROR_PRIVILEGE_NOT_HELD || error == ERROR_ACCESS_DENIED ||
                    error == ERROR_INVALID_PARAMETER || error == ERROR_NOT_SUPPORTED,
                "unexpected failure creating test directory link");
        std::cout << "SKIPPED directory symbolic link on this runner (" << error << ")\n";
    }
    DWORD flags{};
    require(GetVolumeInformationW(fixture.root.root_path().c_str(), nullptr, 0, nullptr, nullptr, &flags,
                                  nullptr, 0),
            "cannot inspect synthetic fixture volume");
    if (flags & FILE_SUPPORTS_REPARSE_POINTS) {
        const auto junction = fixture.root / L"junction";
        lp::test::createFixtureJunction(junction, other);
        require(fs::exists(junction / secondSrt.filename()), "unprivileged fixture junction did not resolve");
        rejected((junction / secondVideo.filename()).native(), "junction ancestor was followed");
        const auto validVtt = other / L"styled.vtt";
        write(validVtt, "WEBVTT\n\n00:01.000 --> 00:02.000\nlocal");
        require(static_cast<bool>(lp::local::openManualSubtitle(validVtt.native()).file),
                "cannot calibrate regular manual file before testing its junction");
        require(!lp::local::openManualSubtitle((junction / validVtt.filename()).native()).file,
                "manual subtitle followed a junction ancestor");
        require(RemoveDirectoryW(junction.c_str()), "could not remove the generated junction");
        std::cout << "NTFS junction ancestor rejected\n";
    } else {
        std::cout << "SKIPPED junction on a filesystem without reparse support\n";
    }
}
} // namespace

int main() {
    try {
        check();
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
