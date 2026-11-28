#include "player/components.hpp"
#include "player/engine.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

namespace {
using namespace std::chrono_literals;
namespace fs = std::filesystem;

template <class Probe> void until(Probe probe, const char *expected) {
    const auto limit = std::chrono::steady_clock::now() + 15s;
    while (std::chrono::steady_clock::now() < limit) {
        if (probe())
            return;
        std::this_thread::sleep_for(10ms);
    }
    throw std::runtime_error(expected);
}

void expect(lp::Engine &engine, lp::RuntimeStatus status) {
    until(
        [&] {
            const auto state = engine.state();
            return state.runtimeStatus == status &&
                   state.runtimeError.empty() == (status == lp::RuntimeStatus::Verified);
        },
        "runtime status or error did not match");
}
} // namespace

// Compile with the same pins as the player. Start observer and repair in a fresh
// disposable directory containing this executable, without runtime/mpv.exe.
int wmain(int argc, wchar_t **argv) {
    if (argc != 3)
        return 2;
    wchar_t path[32768]{};
    if (!GetModuleFileNameW(nullptr, path, std::size(path)))
        return 2;
    const fs::path dir = fs::path(path).parent_path();
    const fs::path observer = dir / L"observer-ready", repaired = dir / L"repair-complete";
    const fs::path beginRepair = dir / L"begin-repair", checking = dir / L"checking";
    const fs::path source(argv[2]);
    try {
        lp::Engine engine(nullptr, nullptr, WM_APP + 18);
        const std::wstring mode(argv[1]);
        if (mode == L"verified") {
            expect(engine, lp::RuntimeStatus::Verified);
            std::cout << "new process recognized the verified component\n";
            return 0;
        }
        expect(engine, lp::RuntimeStatus::Missing);
        if (mode == L"observer") {
            std::ofstream(observer).put('\n');
            until([&] { return fs::exists(beginRepair); }, "other process did not stage test");
            engine.recheckRuntime();
            expect(engine, lp::RuntimeStatus::Failed);
            std::ofstream(checking).put('\n');
            unsigned checks = 0;
            until(
                [&] {
                    if (engine.state().runtimeStatus != lp::RuntimeStatus::Checking) {
                        engine.recheckRuntime();
                        ++checks;
                    }
                    return fs::exists(repaired);
                },
                "other process did not complete repair");
            engine.recheckRuntime();
            expect(engine, lp::RuntimeStatus::Verified);
            std::cout << "observer independently verified committed repair after " << checks
                      << " overlapping rechecks\n";
        } else if (mode == L"repair") {
            until([&] { return fs::exists(observer); }, "other process did not report missing");
            const auto invalid = dir / L"wrong-bytes.bin";
            std::ofstream(invalid, std::ios::binary) << "invalid";
            const auto rejectMissing = lp::installRuntime(invalid);
            if (rejectMissing.find(L"does not match") == rejectMissing.npos)
                throw std::runtime_error("invalid selection accepted while missing");
            engine.recheckRuntime();
            expect(engine, lp::RuntimeStatus::Missing);
            const auto installed = dir / L"runtime" / L"mpv.exe";
            if (fs::exists(installed))
                throw std::runtime_error("refusing to modify an existing runtime");
            fs::copy_file(invalid, installed);
            engine.recheckRuntime();
            expect(engine, lp::RuntimeStatus::Failed);
            std::ofstream(beginRepair).put('\n');
            until([&] { return fs::exists(checking); }, "observer did not begin rechecking");
            const auto before = std::chrono::steady_clock::now();
            const auto success = lp::installRuntime(source);
            if (success.find(L"installed and ready") == success.npos)
                throw std::runtime_error("approved source not installed");
            engine.recheckRuntime();
            expect(engine, lp::RuntimeStatus::Verified);
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - before);
            const auto rejectGood = lp::installRuntime(invalid);
            if (rejectGood.find(L"does not match") == rejectGood.npos)
                throw std::runtime_error("invalid selection accepted while installed");
            engine.recheckRuntime();
            expect(engine, lp::RuntimeStatus::Verified);
            std::ofstream(repaired).put('\n');
            std::cout << "missing, rejected bytes, damaged, repaired and verified after rejection; "
                      << "repair plus independent rehash: " << elapsed.count() << " ms\n";
        } else {
            return 2;
        }
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}
