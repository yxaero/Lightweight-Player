#include "player/engine.hpp"

#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

namespace {
using namespace std::chrono_literals;
namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

void require(bool ok, const char *reason) {
    if (!ok)
        throw std::runtime_error(reason);
}
void pump() {
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    std::this_thread::sleep_for(12ms);
}
template <class Predicate>
void waitUntil(Predicate ready, const char *reason, std::chrono::milliseconds limit = 8s) {
    const auto end = Clock::now() + limit;
    do {
        pump();
        if (ready())
            return;
    } while (Clock::now() < end);
    throw std::runtime_error(reason);
}

struct Host {
    HWND window{};
    std::unique_ptr<lp::Engine> engine;
    fs::path root;
    std::wstring base;
    Host(const fs::path &run, unsigned port)
        : root(run), base(L"http://127.0.0.1:" + std::to_wstring(port) + L"/") {
        require(fs::is_regular_file(root / L"direct-engine.fixture") &&
                    fs::is_regular_file(root / L"local.mp4") && fs::is_directory(root / L"profile"),
                "disposable root unavailable");
        window =
            CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC", L"Generated network engine test",
                            WS_POPUP, 0, 0, 320, 180, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        require(window != nullptr, "could not create hidden host");
        engine = std::make_unique<lp::Engine>(window, window, WM_APP + 35, root / L"profile");
        wait([&](const auto &s) { return s.ready && s.resumeSettingsReady; },
             "isolated engine did not initialize");
    }
    ~Host() {
        engine.reset();
        if (window)
            DestroyWindow(window);
    }
    template <class Pred> void wait(Pred test, const char *reason) {
        waitUntil(
            [&] {
                const auto s = engine->state();
                require(s.error.empty(), "engine error in generated media transaction");
                return test(s);
            },
            reason);
    }
    void local() {
        engine->open((root / L"local.mp4").native());
        wait(
            [](const auto &s) {
                return !s.remote && !s.fetching && s.loaded && s.hasVideo && s.position > .15;
            },
            "generated local movie did not advance");
    }
    void url(const std::wstring &name) {
        engine->openDirectUrl(base + name + L".mp4?token=synthetic-" +
                              std::to_wstring(GetCurrentProcessId()));
    }
    void held(const std::wstring &name) {
        url(name);
        wait(
            [&](const auto &s) {
                return s.remote && s.fetching && s.loading && !s.loaded && !s.playbackStarted &&
                       s.title == L"Network video" && fs::exists(root / L"server-ready.signal");
            },
            "pending transfer or server prefix unobserved");
    }
    void stop() {
        engine->stop();
        wait([](const auto &s) { return !s.remote && !s.fetching && !s.loading && !s.loaded; },
             "stop did not clear remote source");
    }
    void shutdown() {
        const auto start = Clock::now();
        waitUntil([&] { return !engine->requestShutdown(WM_APP + 36); },
                  "worker shutdown exceeded seven seconds", 7s);
        std::cout << "shutdownMs="
                  << std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count()
                  << '\n';
    }
    void offlineMovie() {
        url(L"first");
        wait(
            [](const auto &s) {
                return s.remote && !s.fetching && s.loaded && s.hasVideo && s.playbackStarted &&
                       s.position > .15 && s.title == L"Network video";
            },
            "staged remote video never advanced");
        require(static_cast<bool>(std::ofstream(root / L"playback-ready.signal")), "playback signal failed");
        waitUntil([&] { return fs::exists(root / L"server-stopped.signal"); }, "test server did not stop");
    }
    void confirmReleased() {
        require(static_cast<bool>(std::ofstream(root / L"source-replaced.signal")),
                "source release signal failed");
        waitUntil([&] { return fs::exists(root / L"cleanup-seen.signal"); }, "staged source stayed live", 4s);
    }
    void stalledLive(const std::string &phase) {
        const auto start = Clock::now();
        engine->openDirectUrl(L"rtmp" + base.substr(4) + L"live/test?marker=generated-only");
        wait(
            [&](const auto &s) {
                return s.liveStream && s.remote && s.loading && !s.fetching && !s.seekable && !s.loaded &&
                       s.title == L"RTMP live stream" && fs::exists(root / L"server-ready.signal");
            },
            "silent RTMP handshake not observed");
        const auto releaseStart = Clock::now();
        if (phase == "live-timeout") {
            waitUntil(
                [&] {
                    const auto s = engine->state();
                    return !s.loaded && !s.loading && !s.seekable && !s.error.empty() &&
                           s.error.find(L"live stream") != s.error.npos &&
                           s.error.find(L"marker") == s.error.npos && s.error.find(L"127.") == s.error.npos;
                },
                "silent RTMP source did not report a generic bounded error", 23s);
        } else if (phase == "live-stop") {
            stop();
        } else {
            local();
            const auto until = Clock::now() + 500ms;
            while (Clock::now() < until) {
                pump();
                const auto s = engine->state();
                require(s.loaded && !s.liveStream && !s.remote && s.error.empty(),
                        "stale RTMP result affected replacement");
            }
        }
        const auto origin = phase == "live-timeout" ? start : releaseStart;
        std::cout << "observedMs="
                  << std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - origin).count()
                  << '\n';
    }
    void run(const std::string &phase) {
        require(!engine->state().rememberPositions, "fresh profile had history enabled");
        if (phase == "live-timeout" || phase == "live-stop" || phase == "live-replace") {
            stalledLive(phase);
        } else if (phase == "local") {
            local();
        } else if (phase == "play") {
            engine->setRememberPositions(true);
            wait([](const auto &s) { return s.rememberPositions; }, "could not enable disposable history");
            offlineMovie();
            engine->setPaused(true);
            wait([](const auto &s) { return s.paused; }, "staged movie failed to pause");
            engine->seek(3);
            wait([](const auto &s) { return s.paused && std::abs(s.position - 3.) < .23; },
                 "offline seek did not settle");
            const auto s = engine->state();
            require(!s.canUndoSeek && !s.canRedoSeek && !engine->capture(false, false, root.native()),
                    "local-only history/capture exposed");
            std::cout << "offlineSeekSeconds=" << s.position << '\n';
            stop();
            confirmReleased();
        } else if (phase == "replace-complete") {
            offlineMovie();
            local();
            confirmReleased();
        } else if (phase == "exit-complete") {
            offlineMovie();
        } else if (phase == "replace") {
            held(L"replace");
            local();
            const auto end = Clock::now() + 350ms;
            while (Clock::now() < end) {
                pump();
                require(!engine->state().remote, "superseded fetch replaced the new local source");
            }
        } else if (phase == "stop") {
            held(L"close");
            stop();
            local();
        } else if (phase == "exit") {
            held(L"exit");
        } else {
            throw std::runtime_error("unknown test phase");
        }
        shutdown();
    }
};
} // namespace

int main(int argc, char **argv) {
    try {
        require(argc == 3, "expected phase and loopback port");
        const auto port = std::stoul(argv[2]);
        require(port > 0 && port <= 65535, "invalid local port");
        Host host(fs::current_path(), static_cast<unsigned>(port));
        host.run(argv[1]);
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
