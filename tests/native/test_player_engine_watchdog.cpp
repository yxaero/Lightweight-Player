// Integration observer for the production Engine with the pinned runtime staged at runtime/mpv.exe.
// Usage: test_player_engine_watchdog <phase> <generated-media-directory> <disposable-settings-directory>
// Phases: signal, audio-stall, hang, frames, reopen, step-stall. Each prints JSON observations on success.
// Faults are injected only from outside the engine (thread/process suspension), never via a test mode.
#include "player/engine.hpp"
#include "player/inspector.hpp"
#include <nlohmann/json.hpp>
#include <tlhelp32.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace {
namespace fs = std::filesystem;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Json = nlohmann::json;

void require(bool condition, const std::string &reason) {
    if (!condition)
        throw std::runtime_error(reason);
}
std::string narrow(const std::wstring &text) {
    std::string out;
    for (wchar_t c : text)
        out += c < 128 ? static_cast<char>(c) : '?';
    return out;
}
void pump() {
    MSG message{};
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    std::this_thread::sleep_for(15ms);
}
void settle(std::chrono::milliseconds ms) {
    const auto limit = Clock::now() + ms;
    while (Clock::now() < limit)
        pump();
}

// The runtime is the engine's own child process.
DWORD runtimeProcess() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    require(snap != INVALID_HANDLE_VALUE, "process snapshot failed");
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    DWORD found = 0;
    for (bool ok = Process32FirstW(snap, &entry); ok; ok = Process32NextW(snap, &entry))
        if (entry.th32ParentProcessID == GetCurrentProcessId() && _wcsicmp(entry.szExeFile, L"mpv.exe") == 0)
            found = entry.th32ProcessID;
    CloseHandle(snap);
    return found;
}
std::vector<DWORD> runtimeThreads(DWORD pid, const std::wstring &prefix) {
    std::vector<DWORD> ids;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    require(snap != INVALID_HANDLE_VALUE, "thread snapshot failed");
    THREADENTRY32 entry{};
    entry.dwSize = sizeof(entry);
    for (bool ok = Thread32First(snap, &entry); ok; ok = Thread32Next(snap, &entry)) {
        if (entry.th32OwnerProcessID != pid)
            continue;
        if (prefix.empty()) {
            ids.push_back(entry.th32ThreadID);
            continue;
        }
        HANDLE thread = OpenThread(THREAD_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ThreadID);
        if (!thread)
            continue;
        PWSTR description = nullptr;
        if (SUCCEEDED(GetThreadDescription(thread, &description)) && description) {
            if (std::wstring_view(description).starts_with(prefix))
                ids.push_back(entry.th32ThreadID);
            LocalFree(description);
        }
        CloseHandle(thread);
    }
    CloseHandle(snap);
    return ids;
}
struct Suspended {
    std::vector<HANDLE> threads;
    explicit Suspended(const std::vector<DWORD> &ids) {
        for (auto id : ids)
            if (HANDLE t = OpenThread(THREAD_SUSPEND_RESUME, FALSE, id); t && SuspendThread(t) != DWORD(-1))
                threads.push_back(t);
            else if (t)
                CloseHandle(t);
    }
    void resume() {
        for (auto t : threads) {
            ResumeThread(t);
            CloseHandle(t);
        }
        threads.clear();
    }
    ~Suspended() { resume(); }
};

LRESULT CALLBACK canvasProc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    return message == WM_NCHITTEST ? HTCLIENT : DefWindowProcW(hwnd, message, w, l);
}

struct Observer {
    HWND window{};
    fs::path media;
    std::unique_ptr<lp::Engine> engine;
    Json observations = Json::array();

    Observer(fs::path mediaDirectory, const fs::path &settings) : media(std::move(mediaDirectory)) {
        WNDCLASSW cls{};
        cls.lpfnWndProc = canvasProc;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.lpszClassName = L"LightweightPlayerWatchdogReview";
        require(RegisterClassW(&cls) != 0, "could not register the test canvas");
        window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, cls.lpszClassName, L"Watchdog review",
                                 WS_POPUP | WS_VISIBLE, 40, 40, 320, 180, nullptr, nullptr, cls.hInstance,
                                 nullptr);
        require(window != nullptr, "could not create the test canvas");
        engine = std::make_unique<lp::Engine>(window, window, WM_APP + 21, settings);
        await([](const auto &s) { return s.ready; }, "runtime ready", 15s);
    }
    ~Observer() {
        engine.reset();
        if (window)
            DestroyWindow(window);
    }
    lp::PlayerState await(const std::function<bool(const lp::PlayerState &)> &test, const std::string &event,
                          std::chrono::milliseconds limit = 10s, bool allowError = false) {
        const auto end = Clock::now() + limit;
        lp::PlayerState state;
        do {
            pump();
            state = engine->state();
            if (!allowError && !state.error.empty())
                throw std::runtime_error(event + " (engine error: " + narrow(state.error) + ")");
            if (test(state))
                return state;
        } while (Clock::now() < end);
        throw std::runtime_error(
            event + " timed out; position=" + std::to_string(state.position) +
            " paused=" + std::to_string(state.paused) + " loaded=" + std::to_string(state.loaded) +
            " started=" + std::to_string(state.playbackStarted) + " buffering=" +
            std::to_string(state.buffering) + " audioTrack=" + std::to_string(state.audioTrack) +
            " stallNotices=" + std::to_string(state.audioStallNotice) +
            " stallMessage=" + narrow(state.audioStallMessage) + " error=" + narrow(state.error));
    }
    lp::PlayerState play(const wchar_t *file) {
        engine->open((media / file).native());
        return await(
            [](const auto &s) { return s.loaded && !s.loading && s.playbackStarted && s.position > 1; },
            "playback advanced", 15s);
    }
    void note(const char *name, Json value) {
        observations.push_back({{"check", name}, {"value", std::move(value)}});
    }

    void signal() {
        lp::ui::InspectorPanel inspector;
        require(inspector.create(window, [&] { inspector.hide(); }), "native inspector creation failed");
        auto panel = FindWindowExW(window, nullptr, L"LightweightPlayerInspector", nullptr);
        auto detail = FindWindowExW(panel, nullptr, L"EDIT", nullptr);
        require(panel && detail, "native inspector text unavailable");
        const auto verifyInspector = [&](const lp::PlayerState &state) {
            inspector.show(lp::ui::InspectorView::Detailed, state, {});
            std::wstring text(static_cast<size_t>(GetWindowTextLengthW(detail)) + 1, L'\0');
            text.resize(
                static_cast<size_t>(GetWindowTextW(detail, text.data(), static_cast<int>(text.size()))));
            const auto has = [&](std::wstring_view part) { return text.find(part) != text.npos; };
            require(!state.rendererTargetSignal.empty() &&
                        has(L"Renderer target   " + state.rendererTargetSignal) &&
                        has(L"Source video signal   " + state.videoSignal) &&
                        has(L"Negotiated display output   Unknown") &&
                        has(L"Negotiated device mode   Unknown") && !has(L"tone mapped"),
                    "inspector overstated source or output evidence");
        };
        auto s = play(L"av51.mp4");
        s = await(
            [](const auto &v) {
                return v.loaded && v.audioSelectionKnown && !v.audioSourceFormat.empty() &&
                       !v.audioOutputFormat.empty() && !v.videoSignal.empty() &&
                       !v.rendererTargetSignal.empty();
            },
            "signal path reported");
        note("av51", {{"audioSource", narrow(s.audioSourceFormat)},
                      {"audioOutput", narrow(s.audioOutputFormat)},
                      {"driver", narrow(s.audioOutputDriver)},
                      {"sourceChannels", s.audioSourceChannels},
                      {"outputChannels", s.audioOutputChannels},
                      {"downmix", s.audioDownmix},
                      {"video", narrow(s.videoSignal)},
                      {"rendererTarget", narrow(s.rendererTargetSignal)}});
        require(s.audioSourceChannels == 6, "5.1 source channels not reported");
        require(s.videoSignal.starts_with(L"bt.1886") || s.videoSignal.starts_with(L"bt.709"),
                "missing reported BT.709 fixture transfer");
        require(!s.passthroughActive, "PCM output reported as passthrough");
        verifyInspector(s);
        engine->open((media / L"hdr10.mp4").native());
        s = await(
            [](const auto &v) {
                return v.loaded && v.videoSignal.starts_with(L"PQ · bt.2020") &&
                       !v.rendererTargetSignal.empty();
            },
            "HDR10 signal reported", 15s);
        note("pq", {{"video", narrow(s.videoSignal)}, {"rendererTarget", narrow(s.rendererTargetSignal)}});
        require(s.audioSourceFormat.empty() && s.audioOutputFormat.empty(),
                "previous audio source leaked into video-only replacement");
        verifyInspector(s);
        engine->open((media / L"hlg.mp4").native());
        s = await(
            [](const auto &v) {
                return v.loaded && v.videoSignal.starts_with(L"HLG · bt.2020") &&
                       !v.rendererTargetSignal.empty();
            },
            "HLG signal reported", 15s);
        note("hlg", {{"video", narrow(s.videoSignal)}, {"rendererTarget", narrow(s.rendererTargetSignal)}});
        verifyInspector(s);
    }

    void audioStall() {
        play(L"av51.mp4");
        const auto pid = runtimeProcess();
        require(pid != 0, "runtime process not found");
        const auto audio = runtimeThreads(pid, L"ao/");
        require(!audio.empty(), "runtime audio thread not found");
        const auto before = engine->state().audioStallNotice;
        Suspended stuck(audio); // The audio clock stops; the control channel stays responsive.
        const auto t0 = Clock::now();
        auto s = await([&](const auto &v) { return v.audioStallNotice > before; }, "stall detected", 15s);
        const auto detectMs =
            std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
        note("stall-detected", {{"ms", detectMs}, {"message", narrow(s.audioStallMessage)}});
        require(s.audioStallMessage.find(L"Restarting") != std::wstring::npos,
                "first recovery step not reported");
        stuck.resume(); // A recovered endpoint.
        s = await([&](const auto &v) { return v.audioStallMessage == L"Audio output recovered."; },
                  "recovery reported", 15s);
        const double at = s.position;
        s = await([&](const auto &v) { return v.position > at + 1; }, "playback continues after recovery",
                  10s);
        note("recovered", {{"position", s.position}});
    }

    void hang() {
        play(L"av51.mp4");
        const auto pid = runtimeProcess();
        require(pid != 0, "runtime process not found");
        Suspended frozen(runtimeThreads(pid, L""));
        const auto t0 = Clock::now();
        auto s = await([](const auto &v) { return !v.error.empty(); }, "hang reported", 20s, true);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
        note("hang", {{"ms", ms}, {"error", narrow(s.error)}, {"loaded", s.loaded}});
        require(!s.loaded && s.error.find(L"stopped responding") != std::wstring::npos, "hang not reported");
        frozen.resume();
        // The engine remains usable.
        play(L"av51.mp4");
        note("reopen-after-hang", true);
    }

    void frames() {
        play(L"av51.mp4");
        engine->setPaused(true);
        await([](const auto &v) { return v.paused; }, "paused");
        settle(500ms);
        const double start = engine->state().position;
        for (int i = 0; i < 40; ++i) // Faster than any key auto-repeat.
            engine->frameStep(true);
        engine->setPaused(false); // Must not be dropped behind the step backlog.
        const auto t0 = Clock::now();
        auto s = await([&](const auto &v) { return !v.paused && v.position > start + 1; },
                       "resume after frame-step burst", 15s);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
        note("frames", {{"start", start}, {"position", s.position}, {"resumeMs", ms}});
    }

    // A native frame step plays until the next picture, so it waits on the audio clock. slow2fps.mp4 has
    // 0.5 s pictures and an audio track, so each step needs the audio clock to advance.
    void stepStall() {
        play(L"slow2fps.mp4");
        engine->setPaused(true);
        await([](const auto &v) { return v.paused; }, "paused");
        settle(600ms);
        // The ladder depends on earlier reloads, so a real endpoint stall during startup voids the phase.
        require(engine->state().audioStallNotice == 0,
                "precondition: the audio endpoint stalled before the phase (watchdog already acted); rerun "
                "with a healthy endpoint");
        for (int round = 0; round < 2; ++round) {
            // ao-reload replaces the audio thread, so look it up again for every round.
            std::vector<DWORD> audio;
            for (const auto end = Clock::now() + 5s; audio.empty() && Clock::now() < end; settle(200ms))
                if (const auto pid = runtimeProcess())
                    audio = runtimeThreads(pid, L"ao/");
            require(!audio.empty(), "runtime audio thread not found");
            const double at = engine->state().position;
            const auto before = engine->state().audioStallNotice;
            Suspended stuck(audio);
            engine->frameStep(true);
            const auto t0 = Clock::now();
            auto s = await([&](const auto &v) { return v.audioStallNotice > before; },
                           "stalled step detected", 10s);
            const auto detectMs =
                std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t0).count();
            const bool reload = s.audioStallMessage.find(L"Restarting") != std::wstring::npos;
            const bool withoutSound = s.audioStallMessage.find(L"without sound") != std::wstring::npos;
            require(round == 0 ? reload : withoutSound, "unexpected recovery step for round " +
                                                            std::to_string(round) + ": " +
                                                            narrow(s.audioStallMessage));
            stuck.resume();
            s = await([&](const auto &v) { return v.paused && v.position > at + 0.25; },
                      "stalled step completed", 15s);
            note(round == 0 ? "step-reload" : "step-without-audio",
                 {{"detectMs", detectMs},
                  {"from", at},
                  {"to", s.position},
                  {"audioTrack", s.audioTrack},
                  {"message", narrow(s.audioStallMessage)}});
            settle(400ms);
        }
        const double at = engine->state().position;
        engine->frameStep(true); // Without audio, stepping continues normally.
        auto s = await([&](const auto &v) { return v.paused && v.position > at + 0.25; },
                       "step after recovery", 5s);
        require(s.audioTrack <= 0, "audio track still selected after the second recovery step");
        note("step-after-recovery", {{"from", at}, {"to", s.position}});
    }

    void reopen() {
        play(L"av51.mp4");
        engine->setPaused(true);
        auto s = await([](const auto &v) { return v.paused && v.position > 1; }, "paused");
        settle(400ms);
        const double at = engine->state().position;
        engine->setAudioOutput({.exclusive = true, .passthrough = false});
        s = await([](const auto &v) { return v.audioOutputPending && v.audioOutput.exclusive; },
                  "pending reported");
        engine->reopenCurrent();
        s = await(
            [&](const auto &v) {
                return v.loaded && !v.loading && !v.audioOutputPending && v.paused &&
                       std::abs(v.position - at) < 0.5;
            },
            "reopened at the same position and pause state", 15s);
        settle(1500ms);
        s = engine->state();
        note("reopen", {{"from", at},
                        {"to", s.position},
                        {"paused", s.paused},
                        {"output", narrow(s.audioOutputFormat)},
                        {"driver", narrow(s.audioOutputDriver)}});
        engine->setAudioOutput({});
    }
};
} // namespace

int main(int argc, char **argv) {
    if (argc != 4)
        return 2;
    try {
        wchar_t executable[32768]{};
        const auto n = GetModuleFileNameW(nullptr, executable, static_cast<DWORD>(std::size(executable)));
        require(n > 0 && n < std::size(executable), "observer path unavailable");
        require(fs::exists(fs::path(executable).parent_path() / L"runtime" / L"mpv.exe"),
                "stage the pinned runtime at runtime/mpv.exe beside this observer");
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        Observer observer{fs::path(argv[2]), fs::path(argv[3])};
        const std::string phase = argv[1];
        try {
            if (phase == "signal")
                observer.signal();
            else if (phase == "audio-stall")
                observer.audioStall();
            else if (phase == "hang")
                observer.hang();
            else if (phase == "frames")
                observer.frames();
            else if (phase == "reopen")
                observer.reopen();
            else if (phase == "step-stall")
                observer.stepStall();
            else
                throw std::runtime_error("unknown phase");
        } catch (...) {
            std::cerr << observer.observations.dump() << '\n';
            throw;
        }
        std::cout << observer.observations.dump() << '\n';
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
    return 0;
}
