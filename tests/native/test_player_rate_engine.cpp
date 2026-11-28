#include "player/engine.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using lp::RateCommand;

void pump() {
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    std::this_thread::sleep_for(8ms);
}

template <class Pred> lp::PlayerState await(lp::Engine &engine, Pred pred, const char *condition) {
    const auto until = Clock::now() + 8s;
    while (Clock::now() < until) {
        pump();
        auto s = engine.state();
        if (!s.error.empty())
            throw std::runtime_error(std::string(condition) + " (engine error)");
        if (pred(s))
            return s;
    }
    const auto last = engine.state();
    std::cerr << condition << " last media position=" << last.position << " paused=" << last.paused
              << " rate=" << last.speed << " eof=" << last.eof << '\n';
    throw std::runtime_error(condition);
}

// Each of 720 source pictures carries its own changing luma value. This locally
// generated, audio-free fixture has 24 distinct frame timestamps per second.
void writeFixture(const std::filesystem::path &path) {
    std::ofstream out(path, std::ios::binary);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out << "YUV4MPEG2 W128 H72 F24:1 Ip A1:1 C420jpeg\n";
    std::vector<char> pixels(128 * 72 * 3 / 2, static_cast<char>(128));
    for (int i = 0; i < 720; ++i) {
        std::fill_n(pixels.begin(), 128 * 72, static_cast<char>(16 + i % 200));
        out << "FRAME\n";
        out.write(pixels.data(), static_cast<std::streamsize>(pixels.size()));
    }
}

void verifyRate(lp::Engine &engine, RateCommand cmd, double wanted) {
    engine.changeRate(cmd);
    await(
        engine, [=](const auto &s) { return s.speedKnown && s.speed == wanted && s.paused; },
        "paused rate readback");
}

void measure(lp::Engine &engine, double wanted) {
    await(
        engine, [=](const auto &s) { return !s.paused && s.speedKnown && s.speed == wanted; },
        "playing rate readback");
    const auto initial = engine.state().position;
    const auto startState = await(engine, [=](const auto &s) { return s.position > initial; }, "clock start");
    const auto start = Clock::now();
    while (Clock::now() - start < 2s)
        pump();
    const auto sample = engine.state();
    const auto seconds = std::chrono::duration<double>(Clock::now() - start).count();
    const double rate = (sample.position - startState.position) / seconds;
    std::cout << "configured=" << wanted << " measured=" << rate << " media-seconds/wall-second\n";
    if (std::abs(rate - wanted) > wanted * .18)
        throw std::runtime_error("media clock rate");
}

void run(HWND host, const std::filesystem::path &a, const std::filesystem::path &b) {
    lp::Engine engine(host, host, WM_APP + 17, a.parent_path() / L"settings");
    engine.open(a.native());
    await(
        engine, [](const auto &s) { return s.loaded && s.hasVideo && s.seekable && s.speedKnown; }, "open A");
    engine.setPaused(true);
    await(engine, [](const auto &s) { return s.paused; }, "pause A");
    engine.seek(4);
    await(engine, [](const auto &s) { return std::abs(s.position - 4) < .05; }, "seek A");
    engine.setViewTransform({0.5, 0.0, 0.0});
    await(engine, [](const auto &s) { return s.view.zoom == .5; }, "zoom A");
    for (int tenth = 9; tenth >= 1; --tenth)
        verifyRate(engine, RateCommand::Slower, tenth / 10.);
    verifyRate(engine, RateCommand::Slower, .05);
    verifyRate(engine, RateCommand::Slower, .05);
    for (int tenth = 1; tenth <= 80; ++tenth)
        verifyRate(engine, RateCommand::Faster, tenth / 10.);
    verifyRate(engine, RateCommand::Faster, 8.);
    verifyRate(engine, RateCommand::Slower, 7.9);
    verifyRate(engine, RateCommand::Reset, 1.);
    const auto reset = engine.state();
    if (reset.view.zoom != .5 || std::abs(reset.position - 4) >= .05)
        throw std::runtime_error("reset changed position or zoom");
    std::cout << "81 rates, both clamps, reset retained pause, position and zoom\n";
    for (int i = 0; i < 15; ++i) {
        engine.seek(2 + i);
        engine.setVolume(50 + i);
    }
    engine.seek(10);
    engine.seekBy(1);
    engine.seekBy(1);
    engine.seekBy(-.5);
    await(
        engine, [](const auto &s) { return s.paused && std::abs(s.position - 11.5) < .023; },
        "ordered absolute burst and relative nudges");
    engine.seek(4);
    engine.frameStep(true);
    engine.seekBy(1);
    await(
        engine, [](const auto &s) { return s.paused && std::abs(s.position - (5 + 1. / 24)) < .02; },
        "relative seek after frame-step fence");
    engine.seek(6);
    engine.frameStep(false);
    engine.seekBy(-1);
    await(
        engine, [](const auto &s) { return s.paused && std::abs(s.position - (5 - 1. / 24)) < .02; },
        "relative seek after backward frame-step fence");
    engine.seek(0);
    engine.seekBy(-1);
    engine.seekBy(1);
    await(
        engine, [](const auto &s) { return s.paused && std::abs(s.position - 1) < .023; },
        "seek direction reversal at start");
    engine.seek(4);
    await(
        engine, [](const auto &s) { return s.paused && std::abs(s.position - 4) < .023; },
        "return to original seek oracle");
    std::cout << "interleaved seek burst, relative nudges, frame fence and endpoint reversal passed\n";
    engine.changeRate(RateCommand::ShuttleReverse);
    await(
        engine, [](const auto &s) { return s.reverseNotice && s.paused && std::abs(s.position - 3) < .05; },
        "fine reverse fallback");
    verifyRate(engine, RateCommand::Faster, 1.1);
    engine.setPaused(false);
    measure(engine, 1.1);
    engine.setPaused(true);
    await(engine, [](const auto &s) { return s.paused; }, "pause after 1.1x timing");
    verifyRate(engine, RateCommand::Reset, 1.);
    verifyRate(engine, RateCommand::Slower, .9);
    engine.changeRate(RateCommand::ShuttleForward);
    measure(engine, 1);
    engine.changeRate(RateCommand::ShuttleForward);
    measure(engine, 2);
    engine.changeRate(RateCommand::ShuttleForward);
    await(engine, [](const auto &s) { return s.speed == 4 && !s.paused; }, "third L");
    engine.changeRate(RateCommand::ShuttleReverse);
    await(engine, [](const auto &s) { return s.speed == 2 && !s.paused; }, "J from forward shuttle");
    engine.changeRate(RateCommand::ShuttleStop);
    await(engine, [](const auto &s) { return s.speed == .9 && s.paused; }, "restore pre-shuttle speed");
    engine.changeRate(RateCommand::ShuttleForward);
    engine.changeRate(RateCommand::ShuttleForward);
    engine.changeRate(RateCommand::ShuttleForward);
    await(engine, [](const auto &s) { return s.speed == 4 && !s.paused; }, "queued rapid L");
    for (int i = 0; i < 32; ++i)
        engine.changeRate(RateCommand::Slower);
    for (int i = 0; i < 100; ++i)
        engine.seek(i % 29);
    engine.open(b.native());
    const auto replacement = await(
        engine,
        [&](const auto &s) {
            return s.title == b.filename().native() && s.loaded && s.seekable && s.speedKnown &&
                   s.position > .25;
        },
        "open B with pending changes");
    if (replacement.speed != 1 || replacement.paused || replacement.reverseNotice)
        throw std::runtime_error("source B inherited source A state");
    engine.changeRate(RateCommand::Faster);
    engine.seek(25);
    engine.frameStep(false);
    engine.seekBy(-2);
    engine.stop();
    const auto stopped = engine.state();
    if (stopped.loaded || stopped.speedKnown || stopped.reverseNotice)
        throw std::runtime_error("close retained prior source state");
    engine.open((b.parent_path() / L"absent-generated.y4m").native());
    const auto deadline = Clock::now() + 5s;
    while (Clock::now() < deadline && engine.state().error.empty())
        pump();
    const auto failed = engine.state();
    if (failed.error.empty() || failed.loaded || failed.seekable || failed.speedKnown)
        throw std::runtime_error("invalid replacement inherited prior source state");
    std::cout << "J fine seek, L/L/L, J down, K restore, queued L/L/L and source isolation passed\n";
}
} // namespace

// Run manually on Windows with a private, empty output directory. The pinned
// runtime/mpv.exe must be adjacent to this executable, as for the real player.
int wmain(int argc, wchar_t **argv) {
    if (argc != 2)
        return 2;
    const std::filesystem::path dir(argv[1]);
    if (!std::filesystem::is_directory(dir) || !std::filesystem::is_empty(dir))
        return 2;
    const auto a = dir / L"generated-A.y4m", b = dir / L"generated-B.y4m";
    writeFixture(a);
    std::filesystem::copy_file(a, b);
    HWND host =
        CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"Playback transport test", WS_POPUP,
                        0, 0, 160, 90, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!host)
        return 3;
    int result = 0;
    try {
        run(host, a, b);
    } catch (const std::exception &e) {
        std::cerr << "FAIL: " << e.what() << '\n';
        result = 1;
    }
    DestroyWindow(host);
    return result;
}
