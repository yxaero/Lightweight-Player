#include "fixture_junction.hpp"
#include "player/navigation.hpp"

#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
namespace fs = std::filesystem;

void require(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}
struct Fixture {
    fs::path root;
    Fixture() {
        const auto parent = fs::temp_directory_path();
        root = parent / (L"lp-nav-unit-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                         std::to_wstring(GetTickCount64()));
        require(fs::create_directory(root), "unique synthetic fixture creation failed");
    }
    ~Fixture() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};
void createFile(const fs::path &path) {
    const auto file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
    require(file != INVALID_HANDLE_VALUE, "synthetic entry creation failed");
    CloseHandle(file);
}

struct Event {
    HANDLE value = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    ~Event() { CloseHandle(value); }
};

lp::FolderListing waitFor(lp::FolderScanner &scanner, HANDLE ready, uint64_t id) {
    const auto deadline = GetTickCount64() + 10000;
    for (;;) {
        if (auto result = scanner.take()) {
            require(result->requestId == id, "obsolete folder result published");
            return std::move(*result);
        }
        const auto now = GetTickCount64();
        require(now < deadline &&
                    WaitForSingleObject(ready, static_cast<DWORD>(deadline - now)) == WAIT_OBJECT_0,
                "folder scan timed out");
    }
}
void exercise() {
    Fixture fixture;
    const auto source = fixture.root / L"\u53d6\u666f";
    const auto empty = fixture.root / L"empty";
    const auto large = fixture.root / L"large";
    fs::create_directories(source / L"nested.mp4");
    fs::create_directory(empty);
    fs::create_directory(large);
    for (auto name : {L"\u955c\u593410.MoV", L"C10.MP4", L"C0002S03.MP4", L"C0002M01.XML", L"C2.mP4",
                      L"note.txt", L"nested.mp4/hidden.mp4"})
        createFile(source / name);
    const auto link = source / L"linked-video.mp4";
    const bool linked = CreateSymbolicLinkW(link.c_str(), (source / L"C10.MP4").c_str(),
                                            SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE) != FALSE;
    Event ready;
    require(ready.value != nullptr, "event creation failed");
    lp::FolderScanner scanner([&] { SetEvent(ready.value); });
    const auto selections = [&](std::vector<std::wstring> choices) {
        return waitFor(scanner, ready.value, scanner.requestFiles(std::move(choices)));
    };
    const auto activate = [&](const fs::path &p) {
        return waitFor(scanner, ready.value, scanner.requestFile(p.native()));
    };
    const auto list = [&](const fs::path &path, bool isFolder) {
        return waitFor(scanner, ready.value, scanner.request(path.native(), isFolder));
    };
    const std::vector<std::wstring> expected{L"C2.mP4", L"C10.MP4", L"\u955c\u593410.MoV"};
    auto first = list(source, true);
    const auto other = fixture.root / L"other & selected";
    fs::create_directory(other);
    const auto firstSame = source / L"C10.MP4", secondSame = other / L"C10.MP4",
               proxy = source / L"C0002S03.MP4";
    const auto punctuation = other / L"\u5f71 & 10.mov", manifest = other / L"selected.m3u";
    createFile(secondSame);
    createFile(punctuation);
    {
        std::ofstream file(manifest);
        file << "#EXTM3U\nhttps://example.invalid/unknown.mp4\n";
    }
    const std::vector<std::wstring> input{secondSame.native(),
                                          manifest.native(),
                                          punctuation.native(),
                                          (source / L"nested.mp4").native(),
                                          firstSame.native(),
                                          proxy.native(),
                                          L"https://example.invalid/anything.mp4",
                                          L"\\\\server.invalid\\folder\\bad.mp4"};
    auto chosen = selections(input);
    require(chosen.error.empty() && chosen.omitted == 4 && chosen.current == 0 &&
                chosen.names ==
                    std::vector<std::wstring>{L"C10.MP4", L"\u5f71 & 10.mov", L"C10.MP4", L"C0002S03.MP4"} &&
                chosen.paths == std::vector<std::wstring>{secondSame.native(), punctuation.native(),
                                                          firstSame.native(), proxy.native()},
            "explicit order, equal basenames, proxy or rejected-input accounting");
    require(chosen.pathAt(0) == secondSame.native() && chosen.pathAt(2) == firstSame.native() &&
                chosen.pathAt(4).empty(),
            "canonical paths did not stay attached to the selected ordinal");
    require(!chosen.neighbor(-1) && chosen.neighbor(1) == 1 && chosen.neighbor(1, 1) == 2 &&
                chosen.neighbor(-1, 2) == 1 && !chosen.neighbor(1, 3) && !chosen.neighbor(-1, 100),
            "pending relative movement or list bounds");
    require(activate(secondSame).paths == std::vector<std::wstring>{secondSame.native()},
            "revalidation introduced an unselected sibling");
    require(selections({}).paths.empty() && !selections({manifest.native()}).error.empty(),
            "no eligible media should not produce a new playlist");
    std::vector<std::wstring> boundary(lp::maxPlaylistEntries, L"x");
    boundary[0] = firstSame.native();
    auto exactRows = selections(boundary);
    require(exactRows.names.size() == 1 && exactRows.omitted == lp::maxPlaylistEntries - 1,
            "inclusive row boundary");
    boundary.emplace_back(L"x");
    auto tooMany = selections(std::move(boundary));
    require(!tooMany.error.empty() && tooMany.paths.empty() && !tooMany.current,
            "row budget returned a partial list");
    std::wstring padding(lp::maxPlaylistPathUnits - firstSame.native().size(), L'x');
    require(selections({firstSame.native(), padding}).paths.size() == 1, "inclusive path-unit boundary");
    padding.push_back(L'x');
    auto tooLong = selections({firstSame.native(), padding});
    require(!tooLong.error.empty() && tooLong.paths.empty() && !tooLong.current,
            "path budget returned a partial list");
    if (linked)
        require(!activate(link).error.empty(), "explicit symlink activation");
    require(first.error.empty() && first.names == expected && first.current == 0,
            "first eligible item, filter, Unicode, natural order or nonrecursive scan failed");
    require(first.pathAt(1) == (source / L"C10.MP4").native() && first.pathAt(3).empty(),
            "selection path or out of range result");
    require(list(source / L"c10.mp4", false).current == 1, "case-insensitive local-file anchor");
    require(!list(source / L"missing.mp4", false).current, "unavailable file gained an index");
    require(!list(source / L"C0002S03.MP4", false).current, "proxy gained an index");
    require(!list(empty, true).error.empty() && !list(fixture.root / L"absent", true).error.empty(),
            "empty and absent folders must report a condition");
    require(!list(L"\\\\unreachable.invalid\\share", true).error.empty() &&
                !list(L"C:relative", true).error.empty(),
            "network and drive-relative inputs must be rejected");
    if (linked)
        require(!first.indexOf(L"linked-video.mp4"), "symbolic file link included");
    else
        std::cout << "symbolic file link fixture unavailable\n";
    const auto aliasDirectory = fixture.root / L"alias";
    if (CreateSymbolicLinkW(aliasDirectory.c_str(), source.c_str(),
                            SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE | SYMBOLIC_LINK_FLAG_DIRECTORY)) {
        require(!list(aliasDirectory, true).error.empty() &&
                    !list(aliasDirectory / L"nested.mp4", true).error.empty(),
                "reparse directory or ancestor was followed");
        require(RemoveDirectoryW(aliasDirectory.c_str()), "remove fixture directory link");
    } else {
        std::cout << "symbolic directory link fixture unavailable\n";
    }
    DWORD flags{};
    require(GetVolumeInformationW(fixture.root.root_path().c_str(), nullptr, 0, nullptr, nullptr, &flags,
                                  nullptr, 0),
            "cannot inspect fixture volume capabilities");
    if (flags & FILE_SUPPORTS_REPARSE_POINTS) {
        const auto junction = fixture.root / L"junction";
        lp::test::createFixtureJunction(junction, source);
        require(fs::exists(junction / L"nested.mp4" / L"hidden.mp4"),
                "junction failed to resolve to fixture");
        require(!list(junction, true).error.empty() && !list(junction / L"nested.mp4", true).error.empty(),
                "junction root or ancestor was followed");
        require(!activate(junction / L"C10.MP4").error.empty(), "explicit playlist followed a junction");
        require(RemoveDirectoryW(junction.c_str()), "remove synthetic junction");
        std::cout << "local junction root and ancestor rejected\n";
    } else {
        std::cout << "fixture volume has no reparse point support\n";
    }
    require(fs::remove(source / L"C10.MP4"), "remove synthetic current file");
    require(!activate(chosen.pathAt(2)).error.empty() && activate(chosen.pathAt(0)).paths.size() == 1,
            "removed entry did not reject activation, or blocked an independent list entry");
    auto refreshed = list(source / L"C10.MP4", false);
    require(refreshed.error.empty() && !refreshed.current && refreshed.names.size() == 2,
            "vanished neighbor must be absent on revalidation");
    createFile(empty / L"only.wav");
    auto single = list(empty, true);
    require(single.names.size() == 1 && single.current == 0, "single-item folder");
    for (int i = 0; i < 4097; ++i)
        createFile(large / (std::to_wstring(i) + L".wav"));
    auto overBudget = list(large, true);
    require(!overBudget.error.empty() && overBudget.names.empty() && !overBudget.current,
            "an over-budget scan must never offer a partial list");
    for (unsigned i = 0; i < 30; ++i) {
        scanner.request(large.native(), true);
        scanner.cancel();
        auto current = list(empty, true);
        require(current.names == single.names, "superseded source leaked into a replacement");
    }
    const std::vector<std::wstring> moving(256, secondSame.native());
    for (unsigned i = 0; i < 10; ++i) {
        scanner.requestFiles(moving);
        scanner.requestFile(secondSame.native());
        const auto last = activate(punctuation);
        require(last.paths == std::vector<std::wstring>{punctuation.native()},
                "late selection or activation superseded the last requested ordinal");
        scanner.requestFiles(moving);
        require(list(empty, true).names == single.names, "late explicit selection replaced a new folder");
        scanner.request(large.native(), true);
        require(selections({secondSame.native()}).paths.size() == 1,
                "late folder result replaced an explicit list");
    }
    scanner.request(large.native(), true);
}
} // namespace

int main() {
    try {
        exercise();
        return 0;
    } catch (const std::exception &exception) {
        std::cerr << exception.what() << '\n';
        return 1;
    }
}
