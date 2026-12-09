#pragma once

#include "media_range.hpp"
#include "playback_rate.hpp"
#include "view_transform.hpp"
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace lp {
std::wstring resolveLocalFile(std::wstring path);

enum class DecodePolicy { Auto, HardwarePreferred, Software };
enum class RuntimeStatus { Checking, Verified, Missing, Failed };

enum class SubtitleAction {
    Toggle,
    Next,
    Select,
    Load,
    Earlier,
    Later,
    ResetDelay,
    Smaller,
    Larger,
    Font,
    ResetStyle,
    Raise,
    Lower,
    ResetPosition
};
enum class AudioAction { Next, Select, Earlier, Later, ResetDelay };
struct MediaTrack {
    int id{};
    std::wstring label;
    bool textSubtitle = false;
    std::wstring language{}; // Validated language tag from the source, or empty.
    bool operator==(const MediaTrack &) const = default;
};

struct VideoGeometry {
    int displayWidth{}, displayHeight{}, rasterHeight{};

    double aspect() const {
        return displayHeight > 0 ? static_cast<double>(displayWidth) / displayHeight : 0;
    }
    bool operator==(const VideoGeometry &) const = default;
};

// Audio output preferences. They are applied when the playback runtime starts, which happens for
// every opened source. Both default to off: shared mode and decoded PCM are the reliable baseline.
struct AudioOutputSettings {
    bool exclusive = false; // WASAPI exclusive mode (--audio-exclusive)
    bool passthrough =
        false; // Compressed AC-3/E-AC-3/TrueHD/DTS(-HD) bitstream to a receiver (--audio-spdif)
    bool operator==(const AudioOutputSettings &) const = default;
};

struct PlayerState {
    RuntimeStatus runtimeStatus = RuntimeStatus::Checking;
    // Observed audio and video signal path. Empty strings mean "not reported by the runtime".
    AudioOutputSettings audioOutput; // Requested preferences.
    bool audioOutputPending = false; // Preferences differ from the running session; reopen to apply.
    bool passthroughActive = false;  // The runtime reports a compressed bitstream output format.
    bool audioDownmix = false;       // Output has fewer channels than the decoded source.
    int audioSourceChannels = 0, audioOutputChannels = 0; // 0 = not reported.
    std::wstring audioSourceFormat;                       // Decoder output, e.g. "5.1 · 48 kHz · float"
    std::wstring audioOutputFormat;    // Format written to the device, e.g. "7.1 · 48 kHz · s32"
    std::wstring audioOutputDriver;    // e.g. "wasapi"
    std::wstring videoSignal;          // Source transfer and primaries reported in video-params.
    std::wstring rendererTargetSignal; // Renderer intent reported in video-target-params.
    uint64_t audioStallNotice = 0;     // Increments when the audio clock stalled and recovery ran.
    std::wstring audioStallMessage;
    std::wstring runtimeError;
    bool ready = false, loading = false, loaded = false, paused = false, muted = false;
    bool hasVideo = false, seekable = false, eof = false, camera = false;
    bool playbackStarted = false;
    bool repeatingFile = false;
    bool canUndoSeek = false, canRedoSeek = false;
    bool rangeTimesUnavailable = false;
    bool resumeSettingsReady = false, rememberPositions = false;
    uint64_t resumeNotice = 0;
    std::wstring resumeMessage;
    bool buffering = false, reconnecting = false;
    bool remote = false, fetching = false, partialUrl = false, waitingForDownload = false;
    bool liveStream = false;
    bool networkShare = false;
    double availableUntil = 0;
    int videoTrack = 0;
    int64_t droppedOutputFrames = 0, droppedDecoderFrames = 0;
    bool outputDropsKnown = false, decoderDropsKnown = false;
    bool decoderChanging = false, stillImageTrack = false;
    bool captureSdr = false, captureGeometry = false, capture709Primaries = false;
    double captureGamma = 0;
    unsigned captureWidth = 0, captureHeight = 0;
    uint64_t captureNotice = 0;
    std::wstring captureMessage;
    double position = 0, duration = 0, volume = 100;
    MediaRange range;
    uint64_t rangeNotice = 0;
    std::wstring rangeMessage;
    double speed = 1;
    bool speedKnown = false, reverseNotice = false;
    VideoGeometry videoGeometry;
    ViewTransform view;
    std::wstring title, codec, profile, sourcePixelFormat, hwdec, decoder, error;
    int sourceWidth = 0, sourceHeight = 0; // Size reported by the selected demuxed video track.
    std::wstring rendererInputFormat;      // Pixel format after video filters, before renderer scaling.
    std::vector<MediaTrack> subtitles, audioTracks;
    int audioTrack = 0;
    bool audioSelectionKnown = false;
    std::optional<int> audioDelayMs;
    unsigned audioNotice = 0;
    int subtitleTrack = 0;
    bool subtitleVisible = true;
    bool subtitleSelectionKnown = false, subtitleVisibilityKnown = false;
    double subtitleDelay = 0, subtitleScale = 1;
    std::optional<int> subtitlePosition;
    std::wstring subtitleFont, subtitleMessage;
    unsigned subtitleNotice = 0;
    DecodePolicy policy = DecodePolicy::Auto;
    bool operator==(const PlayerState &) const = default;
};

inline int selectedTextSubtitle(const PlayerState &state) {
    if (!state.subtitleSelectionKnown || state.subtitleTrack <= 0)
        return 0;
    for (const auto &track : state.subtitles)
        if (track.id == state.subtitleTrack && track.textSubtitle)
            return track.id;
    return 0;
}

inline bool canPositionSubtitle(const PlayerState &state) {
    return state.loaded && !state.loading && state.hasVideo && !state.camera && state.subtitlePosition &&
           selectedTextSubtitle(state) != 0;
}

inline int nextSubtitlePosition(int current, SubtitleAction action) {
    if (action == SubtitleAction::ResetPosition)
        return 100;
    return std::clamp(current + (action == SubtitleAction::Raise ? -5 : 5), 0, 100);
}

class Engine {
  public:
    Engine(HWND videoHost, HWND notifyWindow, UINT changedMessage);
    Engine(HWND videoHost, HWND notifyWindow, UINT changedMessage, std::filesystem::path settingsDirectory);
    ~Engine();
    // Keep the video host alive until this notification arrives. Returns false if teardown is complete.
    bool requestShutdown(UINT completionMessage);
    Engine(const Engine &) = delete;
    Engine &operator=(const Engine &) = delete;
    PlayerState state() const;
    double position() const;
    void recheckRuntime();
    void setRememberPositions(bool enabled);
    void toggleRememberPositions();
    void clearSavedPositions();
    // selectedShare is set only for a supported file returned by the explicit Windows selection worker.
    void open(std::wstring path, bool selectedShare = false);
    void openDirectUrl(std::wstring url, bool earlyPlayback = false);
    void camera(std::wstring deviceSelector, std::wstring friendlyName = {});
    void stop();
    void togglePause();
    void toggleFileRepeat();
    void setPaused(bool paused);
    void seek(double seconds, uint64_t gesture = 0);
    void seekBy(double seconds);
    void seekHistory(bool redo);
    void frameStep(bool forward);
    void range(RangeCommand command);
    void changeRate(RateCommand command);
    void setVolume(double value);
    void changeVolume(double points);
    void toggleMute();
    void setPolicy(DecodePolicy policy);
    // Stores the preference. It takes effect for the next opened source; reopenCurrent() applies it now.
    void setAudioOutput(AudioOutputSettings settings);
    // Reopens the current local file at the current position and pause state (no-op for other sources).
    void reopenCurrent();
    // Preferred subtitle language tag (empty: the file's own default). Applies from the next opened
    // source: embedded track choice and "<video>.<code>.srt" sidecars. Invalid tags are ignored.
    void setSubtitleLanguage(std::wstring language);
    void setViewTransform(ViewTransform view);
    // Whether the window shows the playback position (dock, preview or inspector). While false, position-only
    // changes reach the window about once a second instead of every 120 ms; the snapshot stays current.
    void setPositionInterest(bool interested);
    bool capture(bool toClipboard, bool includeSubtitles, std::wstring directory = {});
    void subtitle(SubtitleAction action, std::wstring text = {}, int track = 0);
    void audio(AudioAction action, int track = 0);

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace lp
