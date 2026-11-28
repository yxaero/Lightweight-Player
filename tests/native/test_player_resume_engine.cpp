#include "player/engine.hpp"
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <thread>

namespace {
namespace fs = std::filesystem;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Json = nlohmann::json;

void require(bool condition, const char *reason) {
    if (!condition)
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
void settle(std::chrono::milliseconds ms) {
    const auto limit = Clock::now() + ms;
    while (Clock::now() < limit)
        pump();
}

LRESULT CALLBACK canvasProc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_NCHITTEST)
        return HTCLIENT;
    return DefWindowProcW(hwnd, message, w, l);
}

struct Review {
    HWND window{};
    fs::path root, profile, first, second, renamed;
    Json palette, observations = Json::array();
    std::unique_ptr<lp::Engine> engine;

    explicit Review(const fs::path &run)
        : root(run), profile(run / L"profile"), first(run / L"media-a" / L"generated resume canary.mp4"),
          second(run / L"media-b" / first.filename()), renamed(run / L"media-a" / L"renamed canary.mp4") {
        require(fs::is_directory(profile) && fs::file_size(run / L"reference.json") < 8192,
                "disposable settings root or independent reference unavailable");
        std::ifstream(run / L"reference.json") >> palette;
        RECT work{};
        require(SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0), "monitor work area missing");
        WNDCLASSW cls{};
        cls.lpfnWndProc = canvasProc;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.lpszClassName = L"LightweightPlayerResumeReview";
        require(RegisterClassW(&cls), "could not register the test canvas");
        window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_TOPMOST | WS_EX_NOACTIVATE, cls.lpszClassName,
                                 L"Generated resume reference", WS_POPUP | WS_VISIBLE,
                                 (work.left + work.right) / 2 - 160, (work.top + work.bottom) / 2 - 90, 320,
                                 180, nullptr, nullptr, cls.hInstance, nullptr);
        require(window != nullptr, "could not create generated playback canvas");
        // This overload belongs to the production engine. Never call its per-user default here.
        engine = std::make_unique<lp::Engine>(window, window, WM_APP + 17, profile);
        await([](const auto &s) { return s.ready && s.resumeSettingsReady; }, "runtime and settings ready");
    }
    ~Review() {
        engine.reset();
        if (window)
            DestroyWindow(window);
    }
    template <class Pred> lp::PlayerState await(Pred test, const char *event) {
        const auto limit = Clock::now() + 8s;
        lp::PlayerState state;
        do {
            pump();
            state = engine->state();
            if (!state.error.empty())
                throw std::runtime_error(std::string(event) + " (engine error)");
            if (test(state))
                return state;
        } while (Clock::now() < limit);
        std::cerr << event << " position=" << state.position << " ready=" << state.ready
                  << " loaded=" << state.loaded << " paused=" << state.paused
                  << " remembered=" << state.rememberPositions
                  << " settingsReady=" << state.resumeSettingsReady << '\n';
        throw std::runtime_error(event);
    }
    COLORREF pixel() const {
        POINT at{160, 90};
        require(ClientToScreen(window, &at) && GetAncestor(WindowFromPoint(at), GA_ROOT) == window,
                "another surface covers the generated calibration point");
        const auto dc = GetDC(nullptr);
        require(dc != nullptr, "desktop sample unavailable");
        const auto value = GetPixel(dc, at.x, at.y);
        ReleaseDC(nullptr, dc);
        require(value != CLR_INVALID, "unreadable display pixel");
        return value;
    }
    void picture(const char *file, int seconds, const char *label) {
        const auto rgb = palette.at(file).at(std::to_string(seconds)).get<std::array<int, 3>>();
        COLORREF actual{};
        const auto limit = Clock::now() + 1500ms;
        bool matches{};
        do {
            pump();
            actual = pixel();
            matches = std::abs(rgb[0] - GetRValue(actual)) <= 32 &&
                      std::abs(rgb[1] - GetGValue(actual)) <= 32 &&
                      std::abs(rgb[2] - GetBValue(actual)) <= 32;
        } while (!matches && Clock::now() < limit);
        const auto s = engine->state();
        observations.push_back({{"case", label},
                                {"fixture", file},
                                {"referenceSeconds", seconds},
                                {"observedSeconds", s.position},
                                {"paused", s.paused},
                                {"eof", s.eof},
                                {"canUndo", s.canUndoSeek},
                                {"canRedo", s.canRedoSeek},
                                {"expectedRgb", rgb},
                                {"sampleRgb", {GetRValue(actual), GetGValue(actual), GetBValue(actual)}}});
        require(matches && s.paused && !s.eof && std::abs(s.position - seconds) < 1.75,
                "paused position or displayed generated picture disagrees with the reference");
    }
    void opened(const fs::path &path, const char *file, int seconds, const char *label, bool send = true) {
        if (send)
            engine->open(path.native());
        await(
            [&](const auto &s) {
                return s.loaded && s.hasVideo && s.duration > 55 && std::abs(s.position - seconds) < 1.25;
            },
            label);
        engine->setPaused(true);
        await([](const auto &s) { return s.paused; }, "pause generated movie");
        // Allow a late automatic lookup or old-generation change to become visible.
        settle(550ms);
        picture(file, seconds, label);
        const auto s = engine->state();
        require(!s.canUndoSeek && !s.canRedoSeek, "open or automatic resume populated manual seek history");
    }
    void seek(const char *file, int seconds, const char *label) {
        engine->seek(seconds);
        await([=](const auto &s) { return s.canUndoSeek && s.paused && std::abs(s.position - seconds) < .4; },
              label);
        settle(130ms);
        picture(file, seconds, label);
    }
    void enabled(bool value) {
        engine->setRememberPositions(value);
        await([=](const auto &s) { return s.resumeSettingsReady && s.rememberPositions == value; },
              "remember-positions setting was not applied");
    }
    void close() {
        engine->stop();
        await([](const auto &s) { return !s.loaded && !s.loading; }, "close generated movie");
        settle(180ms);
    }
    void run(const std::string &phase) {
        if (phase == "default") {
            require(!engine->state().rememberPositions, "fresh profile unexpectedly remembered positions");
            opened(first, "A", 0, "default off");
            seek("A", 10, "progress while disabled");
            close();
        } else if (phase == "saves") {
            require(!engine->state().rememberPositions, "fresh launch changed the default");
            opened(first, "A", 0, "disabled restart");
            enabled(true);
            seek("A", 10, "before close");
            close();
            opened(first, "A", 10, "resumed after close");
            seek("A", 20, "before replacing A");
            opened(second, "B", 0, "different file with the same name");
            seek("B", 30, "before replacing B");
            opened(first, "A", 20, "resumed after replacement");
            seek("A", 40, "before process exit");
        } else if (phase == "restart") {
            require(engine->state().rememberPositions, "enabled preference did not survive restart");
            opened(first, "A", 40, "resumed after process exit");
            seek("A", 20, "explicit seek from resumed position");
            engine->seekHistory(false);
            await([](const auto &s) { return s.canRedoSeek && std::abs(s.position - 40) < 1.5; },
                  "manual undo after automatic resume");
            picture("A", 40, "undo returned to resumed position");
            opened(second, "B", 30, "independent position on second file");
            close();
        } else if (phase == "identity") {
            opened(renamed, "A", 40, "same-volume renamed file");
            opened(second, "B", 0, "in-place edited file");
            opened(first, "B", 0, "replacement at old pathname");
            engine->open(renamed.native());
            engine->open(second.native());
            opened(second, "B", 0, "rapid source replacement", false);
            seek("B", 30, "seed second file before clearing");
            opened(renamed, "A", 40, "renamed file retains progress");
            engine->clearSavedPositions();
            engine->stop();
        } else if (phase == "clear") {
            opened(second, "B", 0, "cleared second saved file");
            opened(renamed, "A", 0, "cleared active file after close and restart");
            seek("A", 10, "seed EOF test");
            close();
            opened(renamed, "A", 10, "prior position before EOF");
            const auto end = engine->state().duration;
            engine->seek(end - .6);
            await([=](const auto &s) { return s.position > end - 1 && s.canUndoSeek; }, "seek near EOF");
            engine->setPaused(false);
            await([](const auto &s) { return s.eof; }, "actual end-of-file");
            observations.push_back({{"case", "observed EOF"}, {"observedSeconds", engine->state().position}});
            close();
            opened(renamed, "A", 0, "starts at beginning after finishing");
            seek("A", 20, "position when disabling");
            engine->setRememberPositions(false);
            engine->stop();
        } else if (phase == "disabled") {
            require(!engine->state().rememberPositions, "disable was lost on immediate close and exit");
            opened(renamed, "A", 0, "disabled restart ignores saved position");
            seek("A", 30, "progress while remembering disabled");
            close();
        } else if (phase == "confirm") {
            require(!engine->state().rememberPositions, "unexpected reenable");
            enabled(true);
            opened(renamed, "A", 0, "disabled playback did not create progress");
            close();
        } else if (phase == "toggles") {
            require(engine->state().rememberPositions, "remembering was not on before two toggles");
            opened(renamed, "A", 0, "seed rapid toggles");
            seek("A", 30, "set progress before rapid toggles");
            close();
            opened(renamed, "A", 30, "confirmed saved entry before rapid toggles");
            engine->toggleRememberPositions();
            engine->toggleRememberPositions();
        } else if (phase == "after-toggles") {
            require(engine->state().rememberPositions, "two rapid toggles lost the enabled preference");
            opened(renamed, "A", 0, "intermediate disable cleared saved progress across process exit");
            close();
        } else
            throw std::runtime_error("unknown test phase");
    }
};
} // namespace

int main(int argc, char **argv) {
    if (argc != 2)
        return 2;
    try {
        wchar_t executable[32768]{};
        const auto n = GetModuleFileNameW(nullptr, executable, static_cast<DWORD>(std::size(executable)));
        require(n > 0 && n < std::size(executable), "observer path unavailable");
        const auto stage = fs::path(executable).parent_path(), run = stage.parent_path();
        require(stage.filename() == L"stage" && run.filename().native().starts_with(L"resume-integration-"),
                "run only in the generated disposable stage");
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        Review review(run);
        try {
            review.run(argv[1]);
        } catch (...) {
            std::cerr << review.observations.dump() << '\n';
            throw;
        }
        std::cout << review.observations.dump() << '\n';
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}
