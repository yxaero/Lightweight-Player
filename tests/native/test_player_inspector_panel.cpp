#include "inspector.hpp"
#include "video_signal.hpp"

#include <cstdio>
#include <stdexcept>

namespace {
void require(bool ok, const char *message) {
    if (!ok)
        throw std::runtime_error(message);
}
std::wstring text(HWND control) {
    std::wstring value(static_cast<size_t>(GetWindowTextLengthW(control)) + 1, L'\0');
    value.resize(static_cast<size_t>(GetWindowTextW(control, value.data(), static_cast<int>(value.size()))));
    return value;
}
bool has(const std::wstring &text, std::wstring_view needle) { return text.find(needle) != text.npos; }
void run() {
    const auto host =
        CreateWindowExW(WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"STATIC", L"Generated inspector", WS_POPUP, 0,
                        0, 960, 540, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    require(host != nullptr, "generated host unavailable");
    lp::ui::InspectorPanel inspector;
    require(inspector.create(host, [&] { inspector.hide(); }), "inspector creation failed");
    const auto panel = FindWindowExW(host, nullptr, L"LightweightPlayerInspector", nullptr);
    const auto title = FindWindowExW(panel, nullptr, L"STATIC", nullptr);
    const auto compact = FindWindowExW(panel, title, L"STATIC", nullptr);
    const auto detail = FindWindowExW(panel, nullptr, L"EDIT", nullptr);
    require(panel && title && compact && detail, "native inspector controls missing");
    lp::PlayerState s;
    s.loaded = s.hasVideo = true;
    s.title = L"Generated\r\nInjected row\u202e";
    s.codec = L"hevc";
    s.hwdec = L"no";
    s.decoder = L"hevc";
    s.sourceWidth = 1920;
    s.sourceHeight = 1080;
    s.videoGeometry = {1440, 1080, 1080};
    s.rendererInputFormat = L"yuv420p10";
    s.audioTrack = 2;
    s.audioSelectionKnown = true;
    s.audioDelayMs = -100;
    s.audioTracks = {{2, L"Track 2 · test"}};
    s.subtitleTrack = 4;
    s.subtitleSelectionKnown = s.subtitleVisibilityKnown = true;
    s.subtitleVisible = false;
    constexpr wchar_t codecLabel[] = L"S/W · HEVC Main 10";
    const auto focus = GetFocus();
    inspector.show(lp::ui::InspectorView::Compact, s, codecLabel);
    require(GetFocus() == focus && has(text(compact), codecLabel) && has(text(compact), L"1440 × 1080 px"),
            "compact changed focus or lost active codec and display geometry");
    inspector.show(lp::ui::InspectorView::Detailed, s, codecLabel);
    const auto first = text(detail);
    s.networkShare = true;
    inspector.show(lp::ui::InspectorView::Detailed, s, codecLabel);
    require(has(text(detail), L"Type   Network share"), "a Windows share was mislabeled as a local file");
    s.networkShare = false;
    require(has(first, L"Stream codec ID   hevc") && has(first, L"Source dimensions   1920 × 1080 px") &&
                has(first, L"Display dimensions   1440 × 1080 px") &&
                has(first, L"Source pixel format   Unknown") &&
                has(first, L"Renderer input pixel format   yuv420p10") &&
                has(first, L"Negotiated display output   Unknown") && has(first, L"Audio delay   -100 ms") &&
                has(first, L"Subtitles   Track 4") && has(first, L"Subtitle visibility   Hidden") &&
                !has(first, L"\r\nInjected row") && !has(first, L"\u202e"),
            "source, output, tracks or metadata sanitation disagreed");
    require(has(first, L"Dropped frames\r\nDecoder   Unknown\r\nOutput   Unknown"),
            "default zeros appeared as observations");
    s.outputDropsKnown = s.decoderDropsKnown = true;
    s.droppedDecoderFrames = 3;
    inspector.update(s, codecLabel);
    require(has(text(detail), L"Dropped frames\r\nDecoder   3\r\nOutput   0"),
            "measured zero and positive counts missing");
    require(has(text(detail), L"Source video signal   Not reported") &&
                has(text(detail), L"Renderer target   Not reported") &&
                has(text(detail), L"Audio source format   Not reported") &&
                has(text(detail), L"Audio output format   Not reported") &&
                has(text(detail), L"Requested audio mode   Shared") &&
                has(text(detail), L"Negotiated device mode   Unknown"),
            "unreported signal path was presented as an observation");
    s.videoSignal = lp::videoSignalLabel({{"gamma", "pq"}, {"primaries", "bt.2020"}, {"max-luma", 1000}});
    s.rendererTargetSignal = lp::videoSignalLabel({{"gamma", "gamma2.2"}, {"primaries", "bt.709"}});
    s.audioSourceFormat = L"5.1 · 48 kHz · float";
    s.audioOutputFormat = L"stereo · 48 kHz · float";
    s.audioOutputDriver = L"wasapi";
    s.audioDownmix = true;
    s.audioOutput.passthrough = true;
    s.audioOutput.exclusive = true;
    s.audioOutputPending = true;
    inspector.update(s, codecLabel);
    require(
        has(text(detail), L"Source video signal   PQ · bt.2020 · reported peak 1000 nits") &&
            has(text(detail), L"Renderer target   gamma2.2 · bt.709") &&
            has(text(detail), L"Negotiated display output   Unknown") &&
            has(text(detail), L"Audio source format   5.1 · 48 kHz · float") &&
            has(text(detail), L"Audio output format   stereo · 48 kHz · float · wasapi · downmixed") &&
            has(text(detail), L"Requested audio mode   Exclusive · passthrough allowed · reopen to apply") &&
            has(text(detail), L"Negotiated device mode   Unknown") && !has(text(detail), L"tone mapped") &&
            !has(text(detail), L"HDR10") && !has(text(detail), L"· wasapi · passthrough"),
        "observed signal path missing from detailed information");
    s.passthroughActive = true;
    inspector.update(s, codecLabel);
    require(has(text(detail), L"· wasapi · passthrough") && !has(text(detail), L"downmixed"),
            "passthrough output was not labeled");
    inspector.show(lp::ui::InspectorView::Compact, s, codecLabel);
    require(has(text(compact), L"Source signal   PQ · bt.2020") &&
                has(text(compact), L"Renderer target   gamma2.2 · bt.709") &&
                has(text(compact), L"Audio out   stereo · 48 kHz · float · wasapi · passthrough"),
            "compact information omitted the reported signal path");
    inspector.show(lp::ui::InspectorView::Detailed, s, codecLabel);
    s.videoSignal = lp::videoSignalLabel({{"gamma", "s-log2"}});
    s.rendererTargetSignal = lp::videoSignalLabel({{"gamma", "linear"}});
    inspector.update(s, codecLabel);
    require(has(text(detail), L"Source video signal   s-log2") &&
                has(text(detail), L"Renderer target   linear") &&
                has(text(detail), L"Negotiated display output   Unknown") && !has(text(detail), L"scRGB") &&
                !has(text(detail), L"SDR") && !has(text(detail), L"HDR"),
            "Log or linear transfer was converted to a display claim");
    require(lp::videoSignalLabel({{"gamma", "future-transfer"}}) == L"future-transfer" &&
                lp::videoSignalLabel({{"primaries", "bt.709"}}) == L"Primaries bt.709" &&
                lp::videoSignalLabel({{"gamma", 0}}).empty(),
            "unrecognized or absent signal metadata mishandled");
    s.videoSignal = lp::videoSignalLabel(nullptr);
    s.rendererTargetSignal = lp::videoSignalLabel(nlohmann::json::object());
    s.audioSourceFormat = s.audioOutputFormat = s.audioOutputDriver = {};
    s.audioDownmix = s.passthroughActive = s.audioOutputPending = false;
    s.audioOutput = {};
    inspector.update(s, codecLabel);
    require(has(text(detail), L"Source video signal   Not reported") &&
                has(text(detail), L"Renderer target   Not reported") &&
                has(text(detail), L"Audio output format   Not reported") &&
                has(text(detail), L"Negotiated device mode   Unknown") && !has(text(detail), L"s-log2") &&
                !has(text(detail), L"linear"),
            "replacement retained stale signal fields");
    for (UINT dpi : {96u, 192u}) {
        for (const RECT bounds : {RECT{0, 0, 240, 135}, RECT{0, 0, 960, 540}}) {
            inspector.layout(bounds, dpi);
            RECT frame{};
            GetWindowRect(panel, &frame);
            MapWindowPoints(nullptr, host, reinterpret_cast<POINT *>(&frame), 2);
            require(frame.left >= 0 && frame.top >= 0 && frame.right <= bounds.right &&
                        frame.bottom <= bounds.bottom && frame.left < frame.right && frame.top < frame.bottom,
                    "panel escaped requested canvas");
        }
    }
    SendMessageW(detail, EM_SETSEL, 3, 7);
    SendMessageW(detail, EM_LINESCROLL, 0, 4);
    const auto top = SendMessageW(detail, EM_GETFIRSTVISIBLELINE, 0, 0);
    require(top > 0, "detail did not scroll");
    s.droppedOutputFrames = 6;
    Sleep(1050);
    inspector.update(s, codecLabel);
    DWORD start{}, end{};
    SendMessageW(detail, EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
    require(start == 3 && end == 7 && top == SendMessageW(detail, EM_GETFIRSTVISIBLELINE, 0, 0) &&
                has(text(detail), L"Dropped frames\r\nDecoder   3\r\nOutput   6"),
            "counter refresh disturbed reading");
    s = {};
    s.loaded = true;
    s.audioSelectionKnown = true;
    inspector.update(s, L"");
    require(!has(text(detail), L"hevc") && !has(text(detail), L"Dropped frames") &&
                has(text(detail), L"Video   None selected") && has(text(detail), L"Audio   None selected"),
            "audio-only replacement retained stale video or counters");
    inspector.show(lp::ui::InspectorView::SystemCaptions, s, L"");
    const auto guide = text(detail);
    const auto close = FindWindowExW(panel, nullptr, L"BUTTON", L"Close guidance");
    require(close && text(panel) == L"Windows Live Captions" && text(title) == text(panel) &&
                has(guide, L"Windows+Ctrl+L") && has(guide, L"Settings → Accessibility → Captions"),
            "caption guide missing its instructions or accessible names");
    SendMessageW(detail, EM_SETSEL, 3, 11);
    inspector.update({}, L"");
    SendMessageW(detail, EM_GETSEL, reinterpret_cast<WPARAM>(&start), reinterpret_cast<LPARAM>(&end));
    require(text(detail) == guide && start == 3 && end == 11, "media updates disrupted the caption guide");
    inspector.show(lp::ui::InspectorView::Detailed, s, L"");
    require(text(close) == L"Close information" && text(panel) == L"Media information" &&
                !has(text(detail), L"Windows+Ctrl+L"),
            "inspector retained caption guidance after switching views");
    inspector.hide();
    s.loaded = s.hasVideo = true;
    inspector.update(s, L"New source");
    require(!inspector.visible() && text(compact).empty() && text(detail).empty(),
            "hidden control continued to publish data");
    DestroyWindow(host);
}
} // namespace

int main() {
    auto prior = GetThreadDesktop(GetCurrentThreadId());
    const auto name = L"LightweightInspectorCheck" + std::to_wstring(GetCurrentProcessId());
    auto desktop = CreateDesktopW(
        name.c_str(), nullptr, nullptr, 0,
        DESKTOP_CREATEWINDOW | DESKTOP_READOBJECTS | DESKTOP_WRITEOBJECTS | DESKTOP_ENUMERATE, nullptr);
    if (!desktop || !SetThreadDesktop(desktop)) {
        if (desktop)
            CloseDesktop(desktop);
        std::fprintf(stderr, "An isolated desktop was unavailable.\n");
        return 77;
    }
    int result = 0;
    try {
        run();
        std::puts(
            "PASS: passive compact, bounded detailed view, observed and unavailable fields, sanitized text, "
            "scroll/selection preserved, replacement and hidden state.");
    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what());
        result = 1;
    }
    SetThreadDesktop(prior);
    CloseDesktop(desktop);
    return result;
}
