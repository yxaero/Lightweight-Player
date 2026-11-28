#include "player/local_file.hpp"
#include "player/resume_store.hpp"
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <thread>

namespace {
namespace fs = std::filesystem;
using lp::ResumeStore;
using lp::local::Handle;
using Json = nlohmann::json;

void check(bool ok, const char *why) {
    if (!ok)
        throw std::runtime_error(why);
}
struct Fixture {
    fs::path root = fs::temp_directory_path() / (L"lp-resume-" + std::to_wstring(GetCurrentProcessId()) +
                                                 L"-" + std::to_wstring(GetTickCount64()));
    Fixture() { check(fs::create_directory(root), "unique synthetic fixture"); }
    ~Fixture() {
        std::error_code ec;
        fs::remove_all(root, ec);
    }
};
void write(const fs::path &path, const std::string &bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << bytes;
    out.close();
    check(out.good(), "write generated fixture");
}
std::string bytes(const fs::path &path) {
    std::ifstream in(path, std::ios::binary);
    check(in.good(), "read generated fixture");
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
std::string testKey(unsigned n) {
    std::string key(64, '0');
    constexpr char hex[] = "0123456789abcdef";
    for (size_t i = key.size(); n; n >>= 4)
        key[--i] = hex[n & 15];
    return key;
}
void childWriter(unsigned index) {
    ResumeStore store(fs::current_path() / L"settings");
    const auto initial = store.settings();
    for (unsigned i = 0; i < 8; ++i) {
        if (!store.save(testKey(1000 + index * 8 + i), 10 + index * 8 + i, 100, initial.epoch)) {
            const auto error = GetLastError();
            const auto after = store.settings();
            throw std::runtime_error("save failed at step " + std::to_string(i) +
                                     ", initial enabled=" + std::to_string(initial.enabled) +
                                     ", epoch present=" + std::to_string(initial.epoch != 0) +
                                     ", epoch still current=" + std::to_string(after.epoch == initial.epoch) +
                                     ", last Win32 error=" + std::to_string(error));
        }
    }
}
Handle launch(const fs::path &root, std::wstring arguments) {
    std::wstring exe(32768, L'\0');
    const auto length = GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size()));
    check(length && length < exe.size(), "locate own test executable");
    exe.resize(length);
    auto command = L"\"" + exe + L"\" " + arguments;
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION pi{};
    check(CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                         root.c_str(), &startup, &pi),
          "launch independent writer process");
    CloseHandle(pi.hThread);
    return Handle(pi.hProcess);
}
void waitChild(const Handle &child, const fs::path &root, std::string label) {
    DWORD status{};
    const auto wait = WaitForSingleObject(child.get(), 20000);
    const bool queried = GetExitCodeProcess(child.get(), &status);
    if (wait != WAIT_OBJECT_0 || !queried || status != 0) {
        const auto detail = root / (label + ".failure");
        const auto reason = fs::is_regular_file(detail) ? bytes(detail) : "no child diagnostic";
        throw std::runtime_error(label + ": wait=" + std::to_string(wait) +
                                 ", exit=" + (queried ? std::to_string(status) : "unknown") + ", " + reason);
    }
}
void waitSignal(const fs::path &marker) {
    const auto deadline = GetTickCount64() + 10000;
    while (!fs::exists(marker) && GetTickCount64() < deadline)
        Sleep(10);
    check(fs::exists(marker), "interprocess privacy checkpoint timeout");
}
void delayedWriter() {
    const auto root = fs::current_path();
    ResumeStore store(root / L"settings");
    const auto settings = store.settings();
    check(settings.enabled, "delayed writer lacks a valid initial session");
    write(root / L"ready", "ready");
    waitSignal(root / L"continue");
    check(!store.save(testKey(1000), 65, 100, settings.epoch) &&
              !store.lookup(testKey(1000), 100, settings.epoch),
          "stale process restored a cleared or disabled position");
}
void exerciseConcurrent(const fs::path &root) {
    ResumeStore store(root / L"settings");
    const auto enabled = store.setEnabled(true);
    check(enabled.has_value(), "enable concurrent profile");
    std::array<Handle, 4> children;
    for (size_t i = 0; i < children.size(); ++i)
        children[i] = launch(root, L"--writer " + std::to_wstring(i));
    for (size_t i = 0; i < children.size(); ++i)
        waitChild(children[i], root, "writer-" + std::to_string(i));
    for (unsigned i = 0; i < 32; ++i)
        check(store.lookup(testKey(1000 + i), 100, enabled->epoch) == 10 + i,
              "concurrent writer lost a separate entry");
    for (bool disable : {false, true}) {
        auto delayed = launch(root, L"--delayed");
        waitSignal(root / L"ready");
        const auto changed = disable ? store.setEnabled(false) : store.clear();
        check(changed.has_value(), "privacy change while another process held the old epoch");
        write(root / L"continue", "continue");
        waitChild(delayed, root, "delayed");
        check(Json::parse(bytes(root / L"settings" / L"resume.json")).at("positions").empty(),
              "old process wrote progress");
        fs::remove(root / L"ready");
        fs::remove(root / L"continue");
    }
}
void exercise() {
    Fixture fixture;
    const auto profile = fixture.root / L"settings";
    const auto settingsFile = profile / L"resume.json";
    const auto pending = profile / L"resume.pending";
    ResumeStore first(profile), other(profile);
    const auto a = fixture.root / L"first", b = fixture.root / L"second";
    fs::create_directory(a);
    fs::create_directory(b);
    const auto file = a / L"identical name.mp4", second = b / file.filename(), renamed = b / L"moved.mp4";
    write(file, "generated origin");
    write(second, "generated origin");
    const auto key = ResumeStore::keyFor(file), secondKey = ResumeStore::keyFor(second);
    check(key && secondKey && key->size() == 64 && key != secondKey, "independent opaque physical file keys");
    check(!ResumeStore::keyFor(profile) && !ResumeStore::keyFor(L"https://example.invalid/movie"),
          "ineligible source identity");
    check(!first.settings().enabled && !first.lookup(*key, 100, 0) && !first.save(*key, 12, 100, 0) &&
              !fs::exists(profile),
          "default creates no profile or per-file state");
    const auto enabled = first.setEnabled(true);
    check(enabled && enabled->enabled && enabled->epoch && other.settings().epoch == enabled->epoch,
          "persistent explicit opt-in");
    const auto epoch = enabled->epoch;
    check(first.save(*key, 11.75, 100, epoch) && other.save(*secondKey, 67.125, 100, epoch),
          "save independent entries");
    check(other.lookup(*key, 100, epoch) == 11.75 && first.lookup(*secondKey, 100, epoch) == 67.125,
          "untouched other entries");
    check(!first.lookup(*key, 11.75, epoch) && !first.lookup(*key, 5, epoch),
          "out-of-duration saved position");
    for (double time : {-1.0, 0.0, 100.0, 201.0, std::numeric_limits<double>::infinity(),
                        std::numeric_limits<double>::quiet_NaN()})
        check(!first.save(*key, time, 100, epoch), "illegal save accepted");
    auto serialized = bytes(settingsFile);
    check(serialized.find("identical") == serialized.npos && serialized.find("mp4") == serialized.npos &&
              serialized.find("origin") == serialized.npos &&
              serialized.find(fixture.root.filename().string()) == serialized.npos,
          "stored source metadata");
    auto parsed = Json::parse(serialized);
    check(parsed.size() == 4 && parsed.at("positions").size() == 2 && parsed.at("positions")[0].size() == 2,
          "unexpected persistent metadata");
    fs::rename(file, renamed);
    check(ResumeStore::keyFor(renamed) == key &&
              first.lookup(*ResumeStore::keyFor(renamed), 100, epoch) == 11.75,
          "rename lost entry");
    write(file, "replacement bytes");
    auto replacement = ResumeStore::keyFor(file);
    check(replacement && replacement != key && !first.lookup(*replacement, 100, epoch),
          "replacement inherited entry");
    write(renamed, "longer changed source");
    auto changed = ResumeStore::keyFor(renamed);
    check(changed && changed != key && !first.lookup(*changed, 100, epoch),
          "changed in place inherited entry");
    fs::last_write_time(renamed, fs::last_write_time(renamed) - std::chrono::seconds(20));
    check(ResumeStore::keyFor(renamed) != changed, "file write time absent from digest");
    check(first.erase(*secondKey, epoch) && !other.lookup(*secondKey, 100, epoch),
          "finished source not erased");
    const auto cleared = other.clear();
    check(cleared && cleared->enabled && cleared->epoch != epoch && !first.save(*key, 10, 100, epoch) &&
              !first.lookup(*key, 100, epoch) && !first.lookup(*key, 100, cleared->epoch),
          "late work crossed clear");
    check(other.save(*key, 99, 100, cleared->epoch), "new post-clear work");
    const auto disabled = first.setEnabled(false);
    check(disabled && !disabled->enabled && !other.save(*key, 18, 100, cleared->epoch) &&
              !other.lookup(*key, 100, cleared->epoch) &&
              Json::parse(bytes(settingsFile)).at("positions").empty(),
          "delayed work or stored key survived disable");
    auto next = other.setEnabled(true);
    check(next && next->epoch != cleared->epoch && !first.erase(*key, cleared->epoch) &&
              !first.lookup(*key, 100, next->epoch),
          "re-enabling resurrected entries");
    for (unsigned n = 0; n < ResumeStore::capacity + 5; ++n)
        check(first.save(testKey(n), 12, 100, next->epoch), "bounded write");
    parsed = Json::parse(bytes(settingsFile));
    check(parsed.at("positions").size() == ResumeStore::capacity &&
              !first.lookup(testKey(4), 100, next->epoch) &&
              first.lookup(testKey(5), 100, next->epoch) == 12 && fs::file_size(settingsFile) <= 32768,
          "bounded eviction order");
    const auto prior = bytes(settingsFile);
    // A reader which deliberately denies delete sharing prevents replacement. The prior profile remains
    // valid.
    Handle denyReplace(
        CreateFileW(settingsFile.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
    check(denyReplace && !other.save(*key, 15, 100, next->epoch) && bytes(settingsFile) == prior,
          "failed replace changed state");
    denyReplace.reset();
    Handle denyRead(CreateFileW(settingsFile.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr));
    check(denyRead && !first.settings().enabled && !first.lookup(testKey(5), 100, next->epoch),
          "unreadable profile did not fail closed");
    denyRead.reset();
    write(pending, "incomplete");
    check(first.save(*key, 16, 100, next->epoch) && !fs::exists(pending) &&
              first.lookup(*key, 100, next->epoch) == 16,
          "interrupted staging not recovered");
    {
        // Another writer holds the lock. The save waits without polling, proceeds as soon as the
        // range is released, and gives up after the bounded wait when it is never released.
        Handle holder(CreateFileW((profile / L"resume.lock").c_str(), GENERIC_READ | GENERIC_WRITE,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr));
        OVERLAPPED range{};
        check(holder && LockFileEx(holder.get(), LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &range),
              "test writer acquires the profile lock");
        const auto started = std::chrono::steady_clock::now();
        std::thread release([&] {
            Sleep(250);
            OVERLAPPED unlock{};
            UnlockFileEx(holder.get(), 0, 1, 0, &unlock);
        });
        const bool saved = first.save(*key, 17, 100, next->epoch);
        release.join();
        const auto waited =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started)
                .count();
        check(saved && first.lookup(*key, 100, next->epoch) == 17 && waited >= 200 && waited < 1150,
              "contended save did not resume promptly after release");
        check(LockFileEx(holder.get(), LOCKFILE_EXCLUSIVE_LOCK, 0, 1, 0, &range), "test writer relocks");
        const auto blocked = std::chrono::steady_clock::now();
        const bool timedOut = !first.save(*key, 18, 100, next->epoch);
        const auto held =
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - blocked)
                .count();
        check(timedOut && first.lookup(*key, 100, next->epoch) == 17 && held >= 1100 && held < 3000,
              "held lock was not bounded");
        OVERLAPPED unlock{};
        UnlockFileEx(holder.get(), 0, 1, 0, &unlock);
    }
    for (const auto &bad :
         std::array<std::string, 5>{"{", std::string(40000, 'x'), std::string(4000, '['),
                                    R"({"version":2,"enabled":true,"epoch":1,"positions":[]})",
                                    R"({"version":1,"enabled":true,"epoch":1,"positions":[["bad",-2]]})"}) {
        write(settingsFile, bad);
        check(!first.settings().enabled && !first.save(*key, 11, 100, next->epoch) &&
                  bytes(settingsFile) == bad,
              "invalid state did not fail closed");
    }
    check(first.clear().has_value() && !other.settings().enabled, "clear could not repair malformed profile");
    write(settingsFile, "malformed again");
    check(first.setEnabled(false).has_value() && Json::parse(bytes(settingsFile)).at("positions").empty(),
          "explicit disable did not purge a malformed profile");
    exerciseConcurrent(fixture.root);
}
} // namespace

int main(int argc, char **argv) {
    try {
        if (argc == 3 && std::string(argv[1]) == "--writer") {
            const auto index = std::stoul(argv[2]);
            check(index < 4, "unexpected child index");
            childWriter(static_cast<unsigned>(index));
        } else if (argc == 2 && std::string(argv[1]) == "--delayed") {
            delayedWriter();
        } else {
            check(argc == 1, "unexpected arguments");
            exercise();
            std::cout << "Independent temporary profile verified including concurrent writer processes.\n";
        }
        return 0;
    } catch (const std::exception &error) {
        if (argc == 3 && std::string(argv[1]) == "--writer" && std::string(argv[2]).size() == 1 &&
            argv[2][0] >= '0' && argv[2][0] <= '3')
            std::ofstream("writer-" + std::string(argv[2]) + ".failure") << error.what();
        else if (argc == 2 && std::string(argv[1]) == "--delayed")
            std::ofstream("delayed.failure") << error.what();
        std::cerr << error.what() << '\n';
        return 1;
    }
}
