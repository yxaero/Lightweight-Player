#include "player/local_file.hpp"
#include "player/resume_store.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
namespace fs = std::filesystem;
using lp::ResumeStore;
using lp::local::Handle;
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;
constexpr unsigned writers = 4, perWriter = 8;
constexpr auto ordinaryShare = FILE_SHARE_READ | FILE_SHARE_DELETE;
constexpr auto childWatchdog = std::chrono::seconds(20);

void require(bool ok, std::string_view reason) {
    if (!ok)
        throw std::runtime_error(std::string(reason));
}
struct Fixture {
    fs::path root =
        fs::temp_directory_path() / (L"lp-atomic-resume-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                     std::to_wstring(GetTickCount64()));
    Fixture() { require(fs::create_directory(root), "create distinct generated profile root"); }
    ~Fixture() {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }
};
std::string key(unsigned n) {
    auto tail = std::to_string(n);
    return std::string(64 - tail.size(), '0') + tail;
}
Handle openReader(const fs::path &path, DWORD share = ordinaryShare) {
    Handle h(CreateFileW(path.c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                         nullptr));
    require(bool(h), "open committed resume snapshot");
    return h;
}
std::string readHandle(const Handle &h) {
    LARGE_INTEGER size{};
    require(GetFileSizeEx(h.get(), &size) && size.QuadPart > 0 && size.QuadPart <= 32768,
            "snapshot size outside resume format bounds");
    require(SetFilePointerEx(h.get(), {}, nullptr, FILE_BEGIN), "rewind snapshot handle");
    std::string value(static_cast<size_t>(size.QuadPart), '\0');
    DWORD read{};
    require(ReadFile(h.get(), value.data(), static_cast<DWORD>(value.size()), &read, nullptr) &&
                read == value.size(),
            "read complete committed snapshot");
    return value;
}
std::uint64_t enableAndSeed(ResumeStore &store) {
    auto initial = store.setEnabled(true);
    require(initial && initial->enabled && initial->epoch, "enable fresh disposable store");
    require(store.save(key(0), 5, 100, initial->epoch), "seed committed position");
    return initial->epoch;
}

// The named file and a still-open reader must expose different, whole versions after replacement.
void readerAcrossSave(const fs::path &directory) {
    const auto path = directory / L"resume.json";
    ResumeStore store(directory);
    const auto epoch = enableAndSeed(store);
    auto old = openReader(path);
    const auto prior = readHandle(old);
    const auto seed = Json::parse(prior);
    require(seed.at("epoch") == epoch && seed.at("enabled") == true &&
                seed.at("positions") == Json::array({Json::array({key(0), 5})}),
            "initial snapshot differs from seeded state");
    require(store.save(key(1), 16, 100, epoch), "save failed while a reader permitted delete sharing");
    require(readHandle(old) == prior, "a held reader saw its committed bytes change");
    auto expected = seed;
    expected["positions"].push_back(Json::array({key(1), 16}));
    require(Json::parse(readHandle(openReader(path))) == expected, "fresh reader did not see the new commit");
    old.reset();

    auto denyDelete = openReader(path, FILE_SHARE_READ);
    const auto preserved = readHandle(denyDelete);
    auto start = Clock::now();
    require(!store.save(key(2), 28, 100, epoch), "save replaced a file that denied delete sharing");
    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
    require(elapsed < 3000, "uncontended failed save exceeded test watchdog");
    require(readHandle(denyDelete) == preserved && readHandle(openReader(path)) == preserved &&
                !fs::exists(directory / L"resume.pending"),
            "denied replacement changed the prior commit or left staging");
    denyDelete.reset();
    expected["positions"].push_back(Json::array({key(2), 28}));
    require(store.save(key(2), 28, 100, epoch) && Json::parse(readHandle(openReader(path))) == expected &&
                !fs::exists(directory / L"resume.pending"),
            "fresh save did not recover after the denying reader closed");
    std::cout << "held-reader old/new snapshots and deny-delete retention verified; denial_ms=" << elapsed
              << '\n';
}
void mark(const fs::path &path) {
    std::ofstream marker(path, std::ios::binary);
    marker.put('1');
    marker.close();
    require(marker.good(), "write generated synchronization marker");
}
void awaitMarker(const fs::path &path) {
    const auto until = Clock::now() + childWatchdog;
    while (!fs::exists(path)) {
        require(Clock::now() < until, "worker synchronization timeout");
        Sleep(2);
    }
}
void childWriter(unsigned slot) {
    const auto root = fs::current_path();
    ResumeStore store(root / L"writers");
    const auto settings = store.settings();
    require(settings.enabled && settings.epoch, "writer did not see seeded settings");
    const auto tag = std::to_string(slot);
    mark(root / ("ready-" + tag));
    awaitMarker(root / L"start");
    for (unsigned step = 0; step < perWriter; ++step) {
        unsigned index = slot * perWriter + step;
        require(store.save(key(1 + index), 10 + index, 100, settings.epoch), "concurrent public save failed");
        if (!step) {
            mark(root / ("first-" + tag));
            awaitMarker(root / L"finish");
        }
    }
}
struct Children {
    std::array<Handle, writers> handles;
    ~Children() {
        // A failed assertion must not leave a test-owned child waiting on a barrier.
        for (const auto &h : handles) {
            if (h && WaitForSingleObject(h.get(), 0) == WAIT_TIMEOUT) {
                TerminateProcess(h.get(), 2);
                WaitForSingleObject(h.get(), 1500);
            }
        }
    }
    bool finished() const {
        bool all = true;
        for (const auto &h : handles) {
            DWORD code{};
            require(GetExitCodeProcess(h.get(), &code), "cannot inspect test writer");
            require(code == STILL_ACTIVE || code == 0, "test writer exited unsuccessfully");
            all = all && code == 0;
        }
        return all;
    }
};
void launchWriters(Children &children, const fs::path &root) {
    std::wstring exe(32768, L'\0');
    const auto count = GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
    require(count && count < exe.size(), "locate resume test binary");
    exe.resize(count);
    for (unsigned i = 0; i < writers; ++i) {
        auto command = L"\"" + exe + L"\" --writer " + std::to_wstring(i);
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION pi{};
        require(CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                               nullptr, root.c_str(), &startup, &pi),
                "launch isolated resume writer");
        CloseHandle(pi.hThread);
        children.handles[i] = Handle(pi.hProcess);
    }
}
bool allMarkers(const fs::path &root, const char *prefix) {
    for (unsigned i = 0; i < writers; ++i)
        if (!fs::exists(root / (prefix + std::to_string(i))))
            return false;
    return true;
}
// For each writer only an ordered prefix is a valid in-progress snapshot. All entries are unique.
std::uint32_t validate(const std::string &raw, std::uint64_t epoch) {
    const auto state = Json::parse(raw);
    require(state.is_object() && state.size() == 4 && state.at("version") == 1 &&
                state.at("enabled") == true && state.at("epoch") == epoch,
            "partial or inconsistent resume header");
    const auto &entries = state.at("positions");
    require(entries.is_array() && !entries.empty() && entries.size() <= 1 + writers * perWriter &&
                entries.front() == Json::array({key(0), 5}),
            "lost seed or invalid snapshot entry count");
    std::uint32_t mask = 0;
    std::array<unsigned, writers> next{};
    for (size_t i = 1; i < entries.size(); ++i) {
        const auto &entry = entries.at(i);
        require(entry.is_array() && entry.size() == 2 && entry.at(1).is_number(), "invalid committed entry");
        const double position = entry.at(1).get<double>();
        require(position >= 10 && position < 10 + writers * perWriter, "unexpected committed position");
        const auto index = static_cast<unsigned>(position - 10);
        require(position == 10 + index && entry.at(0) == key(1 + index) &&
                    index % perWriter == next[index / perWriter]++,
                "lost, duplicate, reordered or mismatched committed entry");
        mask |= std::uint32_t{1} << index;
    }
    return mask;
}
void concurrentSnapshots(const fs::path &root) {
    const auto directory = root / L"writers";
    const auto path = directory / L"resume.json";
    ResumeStore store(directory);
    const auto epoch = enableAndSeed(store);
    auto seed = openReader(path);
    const auto old = readHandle(seed);
    Children children;
    launchWriters(children, root);
    const auto until = Clock::now() + childWatchdog;
    while (!allMarkers(root, "ready-")) {
        require(!children.finished() && Clock::now() < until, "writers did not reach the shared start");
        Sleep(2);
    }
    unsigned samples{};
    std::uint32_t seen{};
    auto sample = [&] {
        const auto mask = validate(readHandle(openReader(path)), epoch);
        require((mask & seen) == seen, "later snapshot lost an earlier commit");
        seen = mask;
        ++samples;
    };
    mark(root / L"start");
    while (!allMarkers(root, "first-")) {
        sample();
        require(!children.finished() && Clock::now() < until, "writers failed the first commit barrier");
        Sleep(1);
    }
    sample();
    require(seen == 0x01010101 && readHandle(seed) == old, "four first commits or held seed mismatch");
    mark(root / L"finish");
    while (!children.finished()) {
        sample();
        require(Clock::now() < until, "concurrent resume writer timeout");
        Sleep(1);
    }
    sample();
    require(seen == UINT32_MAX && readHandle(seed) == old && !fs::exists(directory / L"resume.pending"),
            "some writer updates were lost or staging survived");
    std::cout << "writers=4 committed_positions=32 validated_snapshots=" << samples
              << " final_profile_bytes=" << fs::file_size(path) << '\n';
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc == 3 && std::string_view(argv[1]) == "--writer" && std::string_view(argv[2]).size() == 1 &&
            argv[2][0] >= '0' && argv[2][0] <= '3') {
            childWriter(static_cast<unsigned>(argv[2][0] - '0'));
        } else {
            require(argc == 1, "invalid resume test arguments");
            Fixture fixture;
            readerAcrossSave(fixture.root / L"snapshot");
            concurrentSnapshots(fixture.root);
        }
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
