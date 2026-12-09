#include "engine.hpp"
#include "audio_controls.hpp"
#include "capture.hpp"
#include "direct_url.hpp"
#include "frame_timing_worker.hpp"
#include "local_file.hpp"
#include "mp4_frame_times.hpp"
#include "resume_store.hpp"
#include "seek_history.hpp"
#include "seek_target.hpp"
#include "settings_directory.hpp"
#include "share_path.hpp"
#include "video_signal.hpp"

#include <bcrypt.h>
#include <nlohmann/json.hpp>
#include <objbase.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <limits>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace lp {
namespace {
using Json = nlohmann::json;
namespace fs = std::filesystem;
constexpr int ControlRequest = 12;
// Deliberate presses each produce one step; only a backlog beyond this (key auto-repeat) is skipped.
constexpr std::ptrdiff_t maxQueuedFrameSteps = 4;
// Playback watchdog thresholds.
constexpr ULONGLONG stallAfterMs = 4000, pingTimeoutMs = 5000;
constexpr ULONGLONG stepStallMs = 2500; // Frozen audio clock during a native frame step.
// After an audio output reload: a new stall this soon escalates, and recovery is reported only after
// this much uninterrupted motion. Observed endpoint stalls returned within about 4 s of each reload.
constexpr ULONGLONG audioEscalateMs = 15000, audioRecoveredMs = 5000;
// A replaced share runtime can stay in redirector I/O after its job closes. The next share open waits
// for it without blocking the worker, up to the same budget as an open.
constexpr ULONGLONG shareRetireWaitMs = 20000;
constexpr ULONGLONG liveStallMs = 20000;

using local::Handle;
using local::localFile;

std::wstring widen(const Json &value) {
    if (!value.is_string())
        return {};
    const auto &bytes = value.get_ref<const std::string &>();
    if (bytes.empty() || bytes.size() > 32768)
        return {};
    const int length = static_cast<int>(bytes.size());
    const int count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), length, nullptr, 0);
    std::wstring out(count, L' ');
    if (count)
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), length, out.data(), count);
    return out;
}

std::string utf8(const std::wstring &value) {
    if (value.empty() || value.size() > 32768)
        return {};
    const int length = static_cast<int>(value.size());
    const int count = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), length, nullptr, 0,
                                          nullptr, nullptr);
    std::string out(count, ' ');
    if (count)
        WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), length, out.data(), count, nullptr,
                            nullptr);
    return out;
}

std::wstring exePath() {
    std::wstring path(32768, L' ');
    const DWORD count = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (!count || count == path.size())
        return {};
    path.resize(count);
    return (fs::path(path).parent_path() / L"runtime" / L"mpv.exe").native();
}

// A preview can borrow an already verified, still locked executable. Explicit component
// rechecks continue hashing the installed file even when a preview holds an earlier lock.
std::mutex verifiedRuntimeMutex;
std::weak_ptr<Handle> activeRuntimeFile;

// Keep the verified file locked against replacement and modification for the entire session.
Handle verifyRuntime(const std::wstring &path, RuntimeStatus &status, std::wstring &error) {
    status = RuntimeStatus::Failed;
    Handle file(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                            FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (!file) {
        const auto why = GetLastError();
        if (why == ERROR_FILE_NOT_FOUND || why == ERROR_PATH_NOT_FOUND) {
            status = RuntimeStatus::Missing;
            error = L"Playback component missing. Install the approved local component.";
        } else {
            error = L"Windows could not read the installed playback component.";
        }
        return {};
    }
    LARGE_INTEGER size{};
    if (GetFileType(file.get()) != FILE_TYPE_DISK || !GetFileSizeEx(file.get(), &size) ||
        size.QuadPart <= 0 || size.QuadPart > 512LL * 1024 * 1024) {
        error = L"The installed playback component failed its file size check.";
        return {};
    }
    BCRYPT_HASH_HANDLE hash{};
    bool ok = BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE, &hash, nullptr, 0, nullptr, 0, 0) >= 0;
    std::vector<BYTE> block(256 * 1024);
    while (ok) {
        DWORD read = 0;
        ok = ReadFile(file.get(), block.data(), static_cast<DWORD>(block.size()), &read, nullptr) != FALSE;
        if (!ok || !read)
            break;
        ok = BCryptHashData(hash, block.data(), read, 0) >= 0;
    }
    std::array<BYTE, 32> digest{};
    if (ok)
        ok = BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) >= 0;
    if (hash)
        BCryptDestroyHash(hash);
    constexpr char hex[] = "0123456789ABCDEF";
    std::string actual;
    for (BYTE byte : digest) {
        actual.push_back(hex[byte >> 4]);
        actual.push_back(hex[byte & 15]);
    }
    if (!ok || _stricmp(actual.c_str(), LP_MPV_SHA256) != 0) {
        error = L"Playback engine verification failed. Restore the pinned codec package.";
        return {};
    }
    status = RuntimeStatus::Verified;
    return file;
}

// Called on the playback worker only after localFile resolved this main source.
// Keep mislabeled files on the existing libavformat path.
bool indexedMatroska(const std::wstring &localPath) {
    const fs::path path(localPath);
    const auto extension = path.extension().native();
    if (_wcsicmp(extension.c_str(), L".mkv") && _wcsicmp(extension.c_str(), L".webm"))
        return false;
    const UINT type = GetDriveTypeW(path.root_path().c_str());
    if (type != DRIVE_FIXED && type != DRIVE_REMOVABLE)
        return false;
    Handle file(CreateFileW(localPath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                            OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    constexpr std::array<BYTE, 4> ebml{0x1a, 0x45, 0xdf, 0xa3};
    std::array<BYTE, 4> header{};
    DWORD read{};
    BY_HANDLE_FILE_INFORMATION info{};
    return file && GetFileType(file.get()) == FILE_TYPE_DISK &&
           GetFileInformationByHandle(file.get(), &info) &&
           !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
           ReadFile(file.get(), header.data(), static_cast<DWORD>(header.size()), &read, nullptr) &&
           read == header.size() && header == ebml;
}

// dxvaIncapable: the local MP4 declares H.264 with 4:2:2/4:4:4 chroma or more than 8 bits. FFmpeg's
// H.264 decoder offers DXVA2/D3D11VA only for 8-bit 4:2:0, so those attempts always fail for such a
// file. Their device setup cost about 0.12 s per open on the reference machine. The remaining order
// is unchanged: Auto still tries NVDEC copy-back before Quick Sync and then the runtime's full list.
const char *hwOption(DecodePolicy policy, bool dxvaIncapable = false) {
    switch (policy) {
    case DecodePolicy::Software:
        return "no";
    case DecodePolicy::HardwarePreferred:
        return dxvaIncapable ? "qsv-copy,d3d11va" : "d3d11va,qsv-copy";
    case DecodePolicy::Auto:
        // Let the runtime select first, then offer Quick Sync copy-back as a fallback.
        return dxvaIncapable ? "nvdec-copy,qsv-copy,auto" : "auto,qsv-copy";
    }
    return "auto,qsv-copy";
}

bool mp4Container(const std::wstring &path) {
    const auto extension = fs::path(path).extension().native();
    return !_wcsicmp(extension.c_str(), L".mp4") || !_wcsicmp(extension.c_str(), L".mov") ||
           !_wcsicmp(extension.c_str(), L".m4v");
}

// Each runtime build gets its own directory, so a codec update never reads another build's shaders.
// Returns an empty path when the directory is not a plain local folder; the runtime then compiles
// shaders on every open as before.
std::wstring prepareShaderCache(const std::optional<fs::path> &settings) {
    const auto base = settings ? *settings : defaultSettingsDirectory();
    if (base.empty() || !local::localDrivePath(base.native()))
        return {};
    const std::string_view runtime(LP_MPV_SHA256);
    const auto directory = base / L"ShaderCache" / std::wstring(runtime.begin(), runtime.begin() + 16);
    auto current = directory.root_path();
    for (const auto &part : directory.relative_path()) {
        current /= part;
        if (!CreateDirectoryW(current.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS)
            return {};
        const DWORD attr = GetFileAttributesW(current.c_str());
        if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY) ||
            (attr & FILE_ATTRIBUTE_REPARSE_POINT))
            return {};
    }
    const auto text = directory.native();
    return text.find(L'"') == text.npos && text.back() != L'\\' ? text : std::wstring{};
}

enum class RangePhase {
    WaitTiming,
    Sample,
    Clock,
    Confirm,
    SeekStep,
    VerifyStep,
    Disarm,
    SetStart,
    SetEnd,
    CheckLoop,
    Recover
};
struct RangeOperation {
    RangeCommand command = RangeCommand::Clear;
    RangePhase phase = RangePhase::Sample;
    int request = -1;
    uint64_t revision = 0;
    Json sample;
    double at = 0;
    MediaRange next;
    std::wstring message;
    std::optional<double> jump;
    std::optional<double> inputFrame;
    bool enableNative{}, resume{}, indexedStep{};
    std::optional<bool> stepAfter;
};

// Read transport guards and retained VO state together. The source table supplies the picture
// timestamp after the observations on either side of the numeric clock read agree.
constexpr char rangeFrameSample[] =
    R"(["${=pause}","${=seeking}","${=core-idle}","${=eof-reached}","${=current-vo}","${=video-frame-info/interlaced:x}","${=current-tracks/video/image:x}","${=current-tracks/video/albumart:x}",${=current-tracks/video/id:null},${=time-pos:null},"${=aid:x}",${=current-tracks/video/demux-duration:null},${=demuxer-start-time:null},"${=rebase-start-time}"])";

std::optional<double> qualifiedRangeSample(const Json &sample, const PlayerState &s, bool witnessed) {
    if (!sample.is_array() || sample.size() != 14 || sample[0] != "yes" || sample[1] != "no" ||
        sample[2] != "yes" || (sample[3] != "no" && !(witnessed && sample[3] == "yes")) ||
        sample[4] != "gpu-next" || sample[5] != "no" || sample[6] != "no" || sample[7] != "no" ||
        sample[8] != s.videoTrack || !sample[9].is_number() || sample[12] != 0 || sample[13] != "yes")
        return {};
    const double at = sample[9].get<double>();
    // With a selected audio track mpv switches to its audio clock when video ends early.
    // Require a declared video span and reject its end and any trailing audio.
    if (!witnessed && sample[10] != "no" &&
        (sample[10] == "x" || !sample[11].is_number() || at >= sample[11].get<double>()))
        return {};
    return std::isfinite(at) && at >= 0 && (witnessed || at < s.duration) ? std::optional(at) : std::nullopt;
}

struct Session {
    // The child may read the staged bytes until its process has exited in ~Session.
    std::shared_ptr<const DirectUrlFile> downloaded;
    Handle *retiringShare{}; // Worker-owned slot, only armed after successful job assignment.
    std::shared_ptr<const DirectUrlFile> completedDownload;
    double prefixDuration{};
    ULONGLONG promotionDeadline{};
    int promotionClock = -1;
    bool promoting{}, fullFileStarted{};
    std::wstring resumePath;
    std::optional<std::string> resumeKey;
    uint64_t resumeEpoch{};
    std::optional<double> resumePosition;
    double resumeDuration{};
    bool resumeLookup{}, resumeAtEnd{}, resumeSuppressed{}, resumeRearm{}, explicitSeekSettled{};
    PlaybackRate playbackRate;
    bool dxvaIncapable{}; // See hwOption. Kept for decoder-policy changes on this source.
    int repeatRequest = -1;
    bool requestedNativeSize = false;
    ULONGLONG repeatDeadline = 0;
    // Keep rapid input ordered while mpv's acknowledgments are still in flight.
    // These targets never become display values without an engine report.
    std::optional<double> pendingSpeed;
    std::optional<SeekTarget> activeSeek;
    SeekHistory seekHistory;
    std::optional<SeekHistoryAction> historyAction;
    uint64_t historyGesture{};
    int settledSeekRequest = -1;
    bool seekAccepted{}, seekRestarted{};
    ULONGLONG seekDeadline = 0;
    std::optional<double> frameStart;
    uint64_t pictureRevision = 0;
    std::optional<RangeOperation> rangeOp;
    std::optional<Mp4FrameSource> rangeSource;
    std::wstring subtitleSource;
    local::OpenLocalFile sidecar;
    local::OpenLocalFile manualSubtitle;
    int manualSubtitleRequest = -1, selectAfterReload = 0;
    std::wstring queuedManualSubtitle;
    std::wstring automaticSubtitlePath;
    std::wstring subtitleLanguage; // Preferred tag captured when this source opened.
    int automaticSubtitleId = 0;
    bool subtitleChoiceMade = false;
    SubtitlePositionTrack positionTrack;
    bool reportSelectionError = false;
    std::optional<int> pendingPosition;
    ULONGLONG positionDeadline = 0;
    std::shared_ptr<const Mp4FrameTimes> frameTimes;
    uint64_t timingTicket{}, witnessRevision{};
    std::optional<double> stepTarget, witnessedFrame;
    bool witnessFromIndexedSeek{};
    FrameCaptures *captureWorker{};
    ULONGLONG nextStepProbe{};
    int64_t stepVoDrops{}, stepDecodeDrops{};
    bool timelineBusy() const {
        return activeSeek || frameClockRequest >= 0 || frameAckRequest >= 0 || frameStart || rangeOp;
    }
    std::optional<double> pendingSubtitleScale;
    Handle job, process, pipe;
    Handle readEvent{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    Handle writeEvent{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    OVERLAPPED readOp{};
    std::string incoming;
    int seekClockRequest = -1, seekAckRequest = -1;
    int frameClockRequest = -1, frameAckRequest = -1, stepProbe = -1;
    int rateReadback = -1, pauseReadback = -1, scaleReadback = -1, nextReadback = 65536;
    std::optional<bool> pendingPause;
    bool seekStarted = false, frameForward = true, restarted = false;
    bool nativeLoop{}, resumeAfterSeek{};
    bool readPending = false;
    // A write cancelled after its timeout can leave a partial JSON line in the pipe. Every later
    // command would be appended to it, so the session is unusable from then on.
    bool broken = false;
    std::array<char, 16384> block{};
    AudioOutputSettings audioOutput;
    // Playback watchdog. While the transport should advance, an unchanged clock first gets a
    // liveness ping. A live runtime with a stalled clock and an audio track gets one audio output
    // reload, then continues without audio (video) or pauses (audio only). No ping reply ends the session.
    double watchPosition = -1;
    ULONGLONG watchSince = 0, pingDeadline = 0;
    int pingRequest = -1, stallStage = 0;
    // An audio output reload can release the clock for a moment before the endpoint stalls again. A stall
    // within audioEscalateMs of the last reload therefore escalates instead of reloading again.
    ULONGLONG lastAudioReload = 0;
    // Frame-step watchdog. A native step plays until the next picture, so it waits on the audio clock.
    // While the audio clock stays frozen during a step, the same ladder applies.
    std::optional<double> stepAudioClock;
    ULONGLONG stepClockSince = 0;
    bool recentAudioReload(ULONGLONG now) const {
        return lastAudioReload && now - lastAudioReload < audioEscalateMs;
    }

    ~Session() {
        job.reset(); // KILL_ON_JOB_CLOSE terminates the runtime.
        if (readPending) {
            CancelIoEx(pipe.get(), &readOp);
            DWORD bytes{};
            GetOverlappedResult(pipe.get(), &readOp, &bytes, TRUE);
        }
        // A dying SMB reader can remain in kernel I/O after its kill-on-close job is closed.
        // Keep its process handle for reaping without holding up a local replacement or app exit.
        if (retiringShare && process) {
            *retiringShare = std::move(process);
            return;
        }
        // Bounded: a process that was never assigned to the job must not hang the engine thread.
        if (process && WaitForSingleObject(process.get(), 5000) == WAIT_TIMEOUT) {
            TerminateProcess(process.get(), 1);
            WaitForSingleObject(process.get(), 2000);
        }
    }

    bool launch(const std::wstring &exe, HWND host, bool matroska, const std::wstring &shaderCache,
                bool liveStream) {
        if (!host || !readEvent || !writeEvent)
            return false;
        GUID guid{};
        if (FAILED(CoCreateGuid(&guid)))
            return false;
        wchar_t id[40]{};
        if (!StringFromGUID2(guid, id, 40))
            return false;
        const std::wstring name = std::wstring(L"\\\\.\\pipe\\LightweightPlayer-") + id;
        SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
        // mpv requires the connected SERVER handle. One pipe instance, no listening endpoint.
        Handle server(CreateNamedPipeW(
            name.c_str(), PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 65536, 65536, 0,
            &inherit));
        if (!server)
            return false;
        pipe = Handle(CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                  FILE_FLAG_OVERLAPPED, nullptr));
        if (!pipe)
            return false;
        OVERLAPPED connected{};
        connected.hEvent = readEvent.get();
        if (!ConnectNamedPipe(server.get(), &connected) && GetLastError() != ERROR_PIPE_CONNECTED)
            return false;

        job = Handle(CreateJobObjectW(nullptr, nullptr));
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!job ||
            !SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
            return false;

        SIZE_T attrBytes = 0;
        InitializeProcThreadAttributeList(nullptr, 1, 0, &attrBytes);
        if (!attrBytes)
            return false;
        std::vector<BYTE> storage(attrBytes);
        STARTUPINFOEXW si{};
        si.StartupInfo.cb = sizeof(si);
        si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if (!InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &attrBytes))
            return false;
        HANDLE inherited = server.get();
        const bool attrOk =
            UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &inherited,
                                      sizeof(inherited), nullptr, nullptr) != FALSE;
        std::wstring args =
            L"\"" + exe +
            L"\" --no-config --load-scripts=no --load-auto-profiles=no --ytdl=no"
            L" --load-console=no --load-stats-overlay=no --load-select=no --load-positioning=no"
            L" --idle=yes --keep-open=yes --loop-file=no --resume-playback=no --save-position-on-quit=no "
            L"--terminal=no"
            L" --osc=no --osd-level=0 --input-terminal=no --input-default-bindings=no "
            L"--input-builtin-bindings=no"
            L" --input-media-keys=no --input-vo-keyboard=no --input-cursor=no --input-cursor-passthrough=yes"
            L" --input-builtin-drag-and-drop=no --input-builtin-dragging=no --autoload-files=no --sub-auto=no"
            L" --audio-file-auto=no --cover-art-auto=no --access-references=no --ordered-chapters=no"
            L" --load-unsafe-playlists=no"
            L" --demuxer-max-bytes=48MiB --demuxer-max-back-bytes=16MiB"
            L" --vo=gpu-next --gpu-context=d3d11 --gpu-api=d3d11 --d3d11-flip=yes --audio-display=no"
            L" --screenshot-format=png --screenshot-high-bit-depth=no --screenshot-tag-colorspace=yes"
            L" --screenshot-sw=yes"
            L" --screenshot-png-compression=2"
            L" --wid=" +
            std::to_wstring(reinterpret_cast<UINT_PTR>(host)) + L" --input-ipc-client=handle://" +
            std::to_wstring(reinterpret_cast<UINT_PTR>(inherited));
        // Reusing compiled shaders saved about 0.1-0.2 s before the first picture on the reference
        // machine. The directory is per runtime build and inside this user's settings folder.
        args += shaderCache.empty()
                    ? std::wstring(L" --gpu-shader-cache=no")
                    : L" --gpu-shader-cache=yes \"--gpu-shader-cache-dir=" + shaderCache + L"\"";
        args += matroska ? L" --demuxer=mkv --sub-demuxer=lavf --demuxer-mkv-subtitle-preroll=index"
                           L" --demuxer-mkv-subtitle-preroll-secs-index=120"
                         : L" --demuxer=lavf";
        if (liveStream) {
            // FFmpeg RTMP interprets "timeout" as a listen-mode option. Use its client I/O timeout
            // and the engine's open deadline. Only the stream layer needs network access.
            args +=
                L" --network-timeout=0 --tls-verify=yes --cache-on-disk=no --cache-secs=2"
                L" --stream-lavf-o=rw_timeout=12000000,rtmp_live=live,protocol_whitelist=[rtmp,rtmps,tls,tcp]"
                L" --demuxer-lavf-format=flv --demuxer-lavf-o=protocol_whitelist=none"
                L" --keep-open=no --force-media-title=Live --log-file=";
        } else {
            args += downloaded
                        ? L" --demuxer-lavf-format=mov"
                          L" --demuxer-lavf-o=protocol_whitelist=none,enable_drefs=0,use_absolute_path=0"
                        : L" --demuxer-lavf-o=protocol_whitelist=none";
        }
        // Default (both off): shared WASAPI with mpv's auto-safe channel policy, which follows the
        // Windows speaker configuration (5.1/7.1 PCM when Windows is set up that way).
        if (audioOutput.exclusive)
            // Exclusive access bypasses the system mixer, which provides auto-safe's preferred layout.
            // Prefer the source layout and let the device negotiation decide; the observed output
            // format is reported, never assumed.
            args += L" --audio-exclusive=yes --audio-channels=auto";
        if (audioOutput.passthrough)
            // dts-hd also covers the DTS core. The receiver must decode; incompatible streams decode to PCM.
            args += L" --audio-spdif=ac3,eac3,dts-hd,truehd";
        PROCESS_INFORMATION pi{};
        const auto cwd = fs::path(exe).parent_path().native();
        const bool created =
            attrOk && CreateProcessW(exe.c_str(), args.data(), nullptr, nullptr, TRUE,
                                     EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW | CREATE_SUSPENDED,
                                     nullptr, cwd.c_str(), &si.StartupInfo, &pi);
        DeleteProcThreadAttributeList(si.lpAttributeList);
        if (!created)
            return false;
        process = Handle(pi.hProcess);
        Handle mainThread(pi.hThread);
        if (!AssignProcessToJobObject(job.get(), process.get()) ||
            ResumeThread(mainThread.get()) == DWORD(-1)) {
            TerminateProcess(process.get(), 1);
            return false;
        }
        return armRead();
    }

    bool armRead() {
        ResetEvent(readEvent.get());
        readOp = {};
        readOp.hEvent = readEvent.get();
        DWORD bytes{};
        if (ReadFile(pipe.get(), block.data(), static_cast<DWORD>(block.size()), &bytes, &readOp))
            return true;
        // A synchronous broken-pipe error has no completion to wait for during teardown.
        readPending = GetLastError() == ERROR_IO_PENDING;
        return readPending;
    }

    bool send(Json command, int requestId = 1) {
        if (broken)
            return false;
        const auto bytes = Json{{"command", std::move(command)}, {"request_id", requestId}}.dump() + "\n";
        OVERLAPPED op{};
        op.hEvent = writeEvent.get();
        ResetEvent(op.hEvent);
        DWORD written{};
        if (!WriteFile(pipe.get(), bytes.data(), static_cast<DWORD>(bytes.size()), &written, &op)) {
            if (GetLastError() != ERROR_IO_PENDING) {
                broken = true;
                return false;
            }
            if (WaitForSingleObject(op.hEvent, 500) != WAIT_OBJECT_0)
                CancelIoEx(pipe.get(), &op);
            if (!GetOverlappedResult(pipe.get(), &op, &written, TRUE)) {
                broken = true;
                return false;
            }
        }
        if (written != bytes.size())
            broken = true;
        return !broken;
    }

    int requestId() {
        const auto request = nextReadback;
        nextReadback = nextReadback == std::numeric_limits<int>::max() ? 65536 : nextReadback + 1;
        return request;
    }
    bool readBack(const char *property, int &request) {
        request = requestId();
        return send({"get_property", property}, request);
    }

    bool readSubtitlePosition() {
        positionDeadline = GetTickCount64() + 4000;
        return readBack("sub-pos", positionTrack.read);
    }

    void cancelSubtitlePosition() {
        positionTrack.write = positionTrack.read = -1;
        positionDeadline = 0;
        pendingPosition.reset();
    }

    bool syncSubtitlePosition(PlayerState &s) {
        if (!positionTrack.updateTrack(s))
            return true;
        cancelSubtitlePosition();
        return !positionTrack.id || readSubtitlePosition();
    }

    bool sendSubtitleSelection(PlayerState &s, Json command, int request, bool reportError = false) {
        cancelSubtitlePosition();
        positionTrack.beginSelection(s, request);
        reportSelectionError = reportError;
        positionDeadline = GetTickCount64() + 4000;
        return send(std::move(command), request);
    }
    bool setPaused(bool value) {
        if (!value)
            witnessedFrame.reset();
        pendingPause = value;
        return send({"set_property", "pause", value}, ControlRequest) && readBack("pause", pauseReadback);
    }
    bool beginSeek(SeekTarget target, std::optional<SeekHistoryAction> history = {}, uint64_t gesture = 0) {
        witnessedFrame.reset();
        activeSeek = target;
        historyAction = history;
        historyGesture = gesture;
        resumeRearm = resumeSuppressed && history.has_value();
        seekStarted = seekAccepted = seekRestarted = false;
        seekDeadline = GetTickCount64() + 20000;
        return readBack("time-pos", seekClockRequest);
    }
    bool jumpToPosition(double target, bool resume) {
        if (captureWorker)
            captureWorker->cancel();
        witnessedFrame.reset();
        activeSeek.emplace();
        historyAction.reset();
        seekStarted = seekAccepted = seekRestarted = false;
        resumeAfterSeek = resume;
        seekDeadline = GetTickCount64() + 20000;
        seekAckRequest = requestId();
        return send({"seek", target, "absolute+exact"}, seekAckRequest);
    }
    bool rangeRequest(RangePhase phase, Json command) {
        rangeOp->phase = phase;
        rangeOp->request = requestId();
        seekDeadline = GetTickCount64() + 3000;
        return send(std::move(command), rangeOp->request);
    }
    bool beginFrame(bool forward) {
        frameForward = forward;
        seekDeadline = GetTickCount64() + 20000;
        return readBack("time-pos", frameClockRequest);
    }
    bool nativeStep(const PlayerState &s, double at) {
        frameStart = at;
        stepTarget.reset();
        witnessFromIndexedSeek = false;
        if (s.paused && !s.eof && s.videoTrack == 1 && frameTimes && frameForward) {
            const auto from = witnessedFrame && witnessRevision == pictureRevision ? *witnessedFrame : at;
            stepTarget = frameTimes->adjacent(from, 1);
        }
        witnessedFrame.reset();
        stepVoDrops = s.droppedOutputFrames;
        stepDecodeDrops = s.droppedDecoderFrames;
        stepAudioClock.reset();
        pendingPause = true;
        seekDeadline = GetTickCount64() + 20000;
        frameAckRequest = requestId();
        return send({frameForward ? "frame-step" : "frame-back-step"}, frameAckRequest);
    }
};

enum class Action {
    Open,
    OpenUrl,
    OpenLive,
    Camera,
    Stop,
    RepeatFile,
    Pause,
    SetPause,
    Seek,
    History,
    Frame,
    Volume,
    Mute,
    Policy,
    View,
    Rate,
    Subtitle,
    Audio,
    Capture,
    Range
};
bool replacesSource(Action action) {
    return action == Action::Open || action == Action::OpenUrl || action == Action::OpenLive ||
           action == Action::Camera || action == Action::Stop;
}
struct Work {
    Action action;
    std::wstring text{};
    double number = 0;
    DecodePolicy policy = DecodePolicy::Auto;
    std::wstring cameraLabel{};
    ViewTransform view{};
    RateCommand rate = RateCommand::Reset;
    SeekTarget seek{};
    bool relativeSeek = false, earlyPlayback = false, networkShare = false;
    bool relativeVolume = false;
    uint64_t seekGesture{};
    SubtitleAction subtitle = SubtitleAction::Toggle;
    AudioAction audio = AudioAction::Next;
    FrameRequest capture{};
    RangeCommand range = RangeCommand::Clear;
    uint64_t pictureIntent{};
    std::optional<double> inputFrame{};
    // reopenCurrent(): start the replacement session at this position and pause state.
    std::optional<double> startAt{};
    bool startPaused = false;
};
bool isSubtitlePosition(SubtitleAction action) {
    return action == SubtitleAction::Raise || action == SubtitleAction::Lower ||
           action == SubtitleAction::ResetPosition;
}
bool supersedesResume(const Work &w) {
    return w.action == Action::Seek || w.action == Action::History || w.action == Action::Frame ||
           (w.action == Action::Range &&
            (w.range == RangeCommand::GotoIn || w.range == RangeCommand::GotoOut));
}
bool marksPicture(RangeCommand command) {
    return command == RangeCommand::SetA || command == RangeCommand::SetB || command == RangeCommand::SetIn ||
           command == RangeCommand::SetOut;
}
bool canMovePicture(const Work &w, const MediaRange &range) {
    switch (w.action) {
    case Action::Open:
    case Action::OpenUrl:
    case Action::OpenLive:
    case Action::Camera:
    case Action::Stop:
    case Action::Seek:
    case Action::History:
    case Action::Frame:
    case Action::Policy:
    case Action::Pause:
    case Action::SetPause:
    case Action::Rate:
        return true;
    case Action::Range:
        return w.range == RangeCommand::GotoIn || w.range == RangeCommand::GotoOut ||
               w.range == RangeCommand::Toggle || (w.range == RangeCommand::SetB && range.start) ||
               (range.looping && w.range != RangeCommand::Clear);
    default:
        return false;
    }
}
constexpr int LoadRequest = 11, ObserveRequest = 13, TrackRequest = 14, ModeRequest = 15, PolicyRequest = 16,
              SubtitleRequest = 33, ViewBaseRequest = 34, SidecarTracksRequest = 35, SidecarAddRequest = 36,
              AudioRequest = 37;

int externalSubtitleId(const Json &tracks, const std::wstring &path) {
    if (tracks.is_array() && tracks.size() <= 512)
        for (const auto &track : tracks) {
            if (!track.is_object() || track.value("type", Json{}) != "sub")
                continue;
            auto filename = fs::path(widen(track.value("external-filename", Json{})));
            if (_wcsicmp(filename.make_preferred().c_str(), path.c_str()) == 0)
                return runtimeTrackId(track.value("id", Json{}));
        }
    return 0;
}

bool addSidecar(Session &session, PlayerState &s, const Json &tracks) {
    auto source = std::exchange(session.subtitleSource, {});
    if (source.empty() || !tracks.is_array() || tracks.size() > 512)
        return true;
    bool movie = false, selectedSub = false, selectedPreferred = false;
    for (const auto &track : tracks) {
        if (!track.is_object() || track.value("selected", Json{}) != true)
            continue;
        const auto type = track.value("type", Json{});
        movie |= type == "video" && track.value("albumart", Json(false)) == false &&
                 track.value("image", Json(false)) == false;
        if (type == "sub") {
            selectedSub = true;
            const auto lang = track.value("lang", Json{});
            selectedPreferred |=
                lang.is_string() && subtitles::languageMatches(widen(lang), session.subtitleLanguage);
        }
    }
    if (!movie)
        return true;
    bool preferredSidecar = false;
    session.sidecar = local::openSubtitleSidecar(source, session.subtitleLanguage, &preferredSidecar);
    if (!session.sidecar.file)
        return true;
    session.automaticSubtitlePath = session.sidecar.path;
    // A sidecar named for the preferred language replaces an embedded track in another language.
    const bool select =
        !session.subtitleChoiceMade && (!selectedSub || (preferredSidecar && !selectedPreferred));
    // The renderer reopens the verified path. Keep the read lease until its reply or teardown.
    return session.sendSubtitleSelection(s,
                                         {"sub-add", utf8(session.sidecar.path), select ? "select" : "auto",
                                          utf8(fs::path(session.sidecar.path).filename().native())},
                                         SidecarAddRequest);
}

bool loadManualSubtitle(Session &session, PlayerState &s, const std::wstring &name) {
    if (session.manualSubtitleRequest >= 0 && name.size() < 32768) {
        // Preserve the renderer's current read lease. Only the latest additional picker request is needed.
        session.queuedManualSubtitle = name;
        return true;
    }
    auto selected = local::openManualSubtitle(name);
    if (!selected.file) {
        s.subtitleMessage = L"Choose a valid local SRT, VTT, ASS or SSA file up to 4 MiB.";
        ++s.subtitleNotice;
        return true;
    }
    const auto &path = selected.path;
    session.subtitleChoiceMade = true;
    Json command;
    if (!session.automaticSubtitlePath.empty() &&
        _wcsicmp(path.c_str(), session.automaticSubtitlePath.c_str()) == 0) {
        // Refresh the existing automatic SRT without creating a second entry. A later manual
        // track selection cancels the follow-up selection when the reload acknowledgment arrives.
        session.selectAfterReload = session.automaticSubtitleId;
        command = session.selectAfterReload > 0 ? Json{"sub-reload", session.selectAfterReload}
                                                : Json{"sub-add", utf8(path), "cached"};
    } else {
        if (!session.subtitleSource.empty() &&
            _wcsicmp(fs::path(session.subtitleSource).replace_extension(L".srt").c_str(), path.c_str()) == 0)
            session.subtitleSource.clear();
        command = {"sub-add", utf8(path), "select"};
    }
    session.manualSubtitle = std::move(selected);
    session.manualSubtitleRequest = session.requestId();
    return session.sendSubtitleSelection(s, std::move(command), session.manualSubtitleRequest);
}

void rangeNotice(PlayerState &s, std::wstring message) {
    s.rangeMessage = std::move(message);
    ++s.rangeNotice;
}

const wchar_t *rangeFeedback(RangeCommand command, RangeIssue issue, bool looping) {
    switch (issue) {
    case RangeIssue::NoTimestamp:
        return L"No verified picture time is available here. Pause on a local video frame.";
    case RangeIssue::MissingStart:
        return L"Set the In point first.";
    case RangeIssue::MissingEnd:
        return L"Set the Out point first.";
    case RangeIssue::EndNotAfterStart:
        return L"Out must be later than In. Loop off.";
    case RangeIssue::None:
        break;
    }
    switch (command) {
    case RangeCommand::Clear:
        return L"Range cleared.";
    case RangeCommand::SetA:
    case RangeCommand::SetIn:
        return L"In point set.";
    case RangeCommand::SetB:
        return L"Out point set. Loop on.";
    case RangeCommand::SetOut:
        return L"Out point set.";
    case RangeCommand::SetEndOfMedia:
        return L"Out point set to end of file.";
    case RangeCommand::Toggle:
        return looping ? L"Loop on." : L"Loop off.";
    case RangeCommand::GotoIn:
        return L"Seeking to In.";
    case RangeCommand::GotoOut:
        return L"Seeking to Out.";
    }
    return L"";
}

// The pinned IPC formats PTS to six decimal places. Use the low edge of its rounding
// interval for the exclusive cut; rounding B upward would admit the very frame marked Out.
// The pinned decoder's exact-seek comparison accepts frames up to 5 ms before its target.
constexpr double ipcHalfTick = .0000005, nativeSeekTolerance = .005;
double earliestMarkedPts(double stamp) { return std::max(0.0, std::nextafter(stamp - ipcHalfTick, 0.0)); }
double rangeSeekTarget(const Session &session, double stamp) {
    const auto previous = session.frameTimes ? session.frameTimes->adjacent(stamp, -1) : std::nullopt;
    if (!previous)
        return stamp;
    // Stay just beyond the prior picture's seek tolerance only when the pictures are
    // closer than 5 ms. Most material can use its unmodified source timestamp.
    const auto margin = std::min(ipcHalfTick, (stamp - *previous) / 2);
    return std::max(stamp, *previous + nativeSeekTolerance + margin);
}
double rangeEndTarget(const MediaRange &range) {
    return range.endOfMedia ? *range.end : earliestMarkedPts(*range.end);
}

bool finishRange(Session &session, PlayerState &s) {
    const auto op = std::move(*session.rangeOp);
    session.rangeOp.reset();
    s.range = op.next;
    if (op.stepAfter)
        return session.beginFrame(*op.stepAfter);
    if (!op.jump) {
        if (!op.message.empty())
            rangeNotice(s, op.message);
        return !op.resume || session.setPaused(false);
    }
    const bool eof = op.command == RangeCommand::GotoOut && op.next.endOfMedia;
    const auto at = eof ? *op.jump : rangeSeekTarget(session, *op.jump);
    if (!eof && at >= s.duration) {
        rangeNotice(s, L"This marker is too close to end of file for a verified frame seek.");
        return true;
    }
    if (!op.message.empty())
        rangeNotice(s, op.message);
    if (op.command == RangeCommand::GotoIn || op.command == RangeCommand::GotoOut) {
        if (session.captureWorker)
            session.captureWorker->cancel();
        SeekTarget target;
        target.append(at, false, s.duration);
        return session.beginSeek(target, SeekHistoryAction::Record);
    }
    return session.jumpToPosition(at, op.resume);
}

bool applyRange(Session &session, PlayerState &s, std::optional<double> stamp) {
    auto &op = *session.rangeOp;
    op.next = s.range;
    auto result = op.next.apply(op.command, stamp);
    op.message = rangeFeedback(op.command, result.issue, op.next.looping);
    op.jump = result.seek;
    if (op.next.looping && rangeSeekTarget(session, *op.next.start) >= rangeEndTarget(op.next)) {
        op.next.looping = false;
        op.message = L"This interval is too short for the engine's frame seek. Loop off.";
    }
    const bool rearm =
        op.next.looping && (!s.range.looping || op.next.start != s.range.start ||
                            op.next.end != s.range.end || op.next.endOfMedia != s.range.endOfMedia);
    if (rearm && (stamp.value_or(s.position) < *op.next.start || stamp.value_or(s.position) >= *op.next.end))
        op.jump = op.next.start;
    op.enableNative = op.next.looping && !s.paused;
    if (session.nativeLoop == op.enableNative && !(op.enableNative && rearm))
        return finishRange(session, s);
    // Removing B first disables clipping while A is replaced. mpv swaps inverted native
    // bounds by default, so it only ever receives a pair after the local model validates it.
    return session.rangeRequest(RangePhase::Disarm, {"set_property", "ab-loop-b", "no"});
}

bool finishPictureSample(Session &session, PlayerState &s, std::optional<double> stamp) {
    auto &op = *session.rangeOp;
    if (!op.indexedStep)
        return applyRange(session, s, stamp);
    if (!stamp) {
        const double at = op.at;
        session.rangeOp.reset();
        return session.nativeStep(s, at);
    }
    const auto next = session.frameTimes->adjacent(*stamp, session.frameForward ? 1 : -1);
    if (!next) { // Already on the first or last picture in this direction.
        session.rangeOp.reset();
        return true;
    }
    const double target = rangeSeekTarget(session, *next);
    if (target >= s.duration) {
        session.rangeOp.reset();
        s.error = L"The adjacent frame is too close to the file end for a verified seek.";
        return true;
    }
    op.jump = *next;
    op.phase = RangePhase::SeekStep;
    op.request = -1;
    return session.jumpToPosition(target, false);
}

bool requestPictureSample(Session &session, PlayerState &s, FrameTimingWorker &timing) {
    auto &op = *session.rangeOp;
    if (!s.paused || session.pendingPause || !session.restarted || s.decoderChanging || s.buffering ||
        session.nativeLoop || op.revision != session.pictureRevision)
        return finishPictureSample(session, s, {});
    if (!session.timingTicket)
        session.timingTicket = timing.inspect(session.rangeSource);
    if (!timing.done(session.timingTicket)) {
        op.phase = RangePhase::WaitTiming;
        session.seekDeadline = GetTickCount64() + 4000;
        return true;
    }
    session.frameTimes = timing.get(session.timingTicket);
    if (!session.frameTimes || s.videoTrack != 1) {
        if (op.indexedStep)
            return finishPictureSample(session, s, {});
        session.rangeOp.reset();
        s.rangeTimesUnavailable = true;
        rangeNotice(s, L"Frame marking needs a supported local MP4 video timing table.");
        return true;
    }
    return session.rangeRequest(RangePhase::Sample, {"expand-text", rangeFrameSample});
}

bool startRange(Session *session, PlayerState &s, RangeCommand command, FrameTimingWorker &timing,
                std::optional<double> inputFrame) {
    if (!session || !s.loaded || !s.seekable || !s.hasVideo || s.stillImageTrack || s.camera) {
        rangeNotice(s, L"Open a seekable local video to use range markers.");
        return true;
    }
    session->rangeOp.emplace();
    auto &op = *session->rangeOp;
    op.command = command;
    op.inputFrame = inputFrame;
    op.revision = session->pictureRevision;
    switch (command) {
    case RangeCommand::SetA:
    case RangeCommand::SetB:
    case RangeCommand::SetIn:
    case RangeCommand::SetOut:
        return requestPictureSample(*session, s, timing);
    case RangeCommand::SetEndOfMedia:
        return applyRange(*session, s, s.duration);
    default:
        return applyRange(*session, s, {});
    }
}

bool receiveRange(Session &session, PlayerState &s, const Json &line) {
    auto &op = *session.rangeOp;
    const auto phase = op.phase;
    const bool ok = line.value("error", "") == "success";
    const auto data = line.value("data", Json{});
    if (phase == RangePhase::Sample || phase == RangePhase::Confirm || phase == RangePhase::VerifyStep) {
        auto sample = ok && data.is_string() && data.get_ref<const std::string &>().size() <= 512
                          ? Json::parse(data.get_ref<const std::string &>(), nullptr, false)
                          : Json{};
        const auto witness =
            session.pictureRevision == session.witnessRevision ? session.witnessedFrame : std::nullopt;
        const bool atFinal = sample.is_array() && sample.size() == 14 && sample[3] == "yes" &&
                             sample[9].is_number() &&
                             session.frameTimes->exact(sample[9].get<double>()) == session.frameTimes->last();
        const auto pts = qualifiedRangeSample(sample, s, witness.has_value() || atFinal);
        if (phase == RangePhase::VerifyStep) {
            if (pts && session.restarted && op.revision == session.pictureRevision &&
                session.frameTimes->exact(*pts) == op.jump) {
                session.witnessedFrame = op.jump;
                session.witnessRevision = session.pictureRevision;
                session.witnessFromIndexedSeek = true;
                s.position = *op.jump;
            } else {
                s.error = L"The playback engine could not confirm the adjacent video frame.";
            }
            session.rangeOp.reset();
            return true;
        }
        if (!pts || !session.restarted || session.pictureRevision != op.revision)
            return finishPictureSample(session, s, {});
        if (phase == RangePhase::Confirm) {
            if (op.sample != sample || std::abs(*pts - op.at) > .00000051)
                return finishPictureSample(session, s, {});
            const auto stamp = witness ? witness : session.frameTimes->exact(op.at);
            const auto requested = op.inputFrame ? session.frameTimes->exact(*op.inputFrame) : std::nullopt;
            if (!op.indexedStep && stamp && (!requested || *requested != *stamp)) {
                session.rangeOp.reset();
                rangeNotice(s, L"The picture changed before the marker was verified. Set it again.");
                return true;
            }
            return finishPictureSample(session, s, stamp);
        }
        op.sample = std::move(sample);
        return session.rangeRequest(RangePhase::Clock, {"get_property", "time-pos"});
    }
    if (phase == RangePhase::Clock) {
        if (!ok || !data.is_number())
            return finishPictureSample(session, s, {});
        op.at = data.get<double>();
        return session.rangeRequest(RangePhase::Confirm, {"expand-text", rangeFrameSample});
    }
    if (phase == RangePhase::Recover) {
        if (!ok) {
            s.error = L"The engine could not disable the failed loop. Reopen this source.";
            return false;
        }
        session.nativeLoop = false;
        return finishRange(session, s);
    }
    if (ok) {
        switch (phase) {
        case RangePhase::Disarm:
            return session.rangeRequest(
                RangePhase::SetStart,
                {"set_property", "ab-loop-a",
                 op.enableNative ? Json(rangeSeekTarget(session, *op.next.start)) : Json("no")});
        case RangePhase::SetStart:
            if (op.enableNative)
                return session.rangeRequest(RangePhase::SetEnd,
                                            {"set_property", "ab-loop-b", rangeEndTarget(op.next)});
            session.nativeLoop = false;
            return finishRange(session, s);
        case RangePhase::SetEnd:
            return session.rangeRequest(
                RangePhase::CheckLoop,
                {"expand-text", R"([${=remaining-ab-loops:null},${=ab-loop-a:null},${=ab-loop-b:null}])"});
        case RangePhase::CheckLoop: {
            const auto observed = data.is_string() && data.get_ref<const std::string &>().size() <= 128
                                      ? Json::parse(data.get_ref<const std::string &>(), nullptr, false)
                                      : Json{};
            if (observed.is_array() && observed.size() == 3 && observed[0] == -1 && observed[1].is_number() &&
                observed[2].is_number() &&
                std::abs(observed[1].get<double>() - rangeSeekTarget(session, *op.next.start)) < .00000051 &&
                std::abs(observed[2].get<double>() - rangeEndTarget(op.next)) < .00000051) {
                session.nativeLoop = true;
                return finishRange(session, s);
            }
            break;
        }
        default:
            break;
        }
    }
    op.next.looping = false;
    op.resume = false;
    op.jump.reset();
    op.message = L"The playback engine could not activate this range. Loop off.";
    return session.rangeRequest(RangePhase::Recover, {"set_property", "ab-loop-b", "no"});
}

bool setTransportPause(Session &session, PlayerState &s, bool pause) {
    if (!s.range.looping || session.nativeLoop == !pause)
        return session.setPaused(pause);
    // Native B clips the last picture before Out early. Leave the full original available
    // for paused inspection, then flush any predecoded pictures when arming playback.
    if (pause && !session.setPaused(true))
        return false;
    session.rangeOp.emplace();
    auto &op = *session.rangeOp;
    op.command = RangeCommand::Toggle;
    op.next = s.range;
    op.enableNative = !pause;
    op.resume = !pause;
    if (!pause) {
        auto position =
            session.witnessRevision == session.pictureRevision ? session.witnessedFrame : std::nullopt;
        if (!position && session.frameTimes)
            position = session.frameTimes->exact(s.position);
        op.jump =
            position && *position >= *s.range.start && *position < *s.range.end ? position : s.range.start;
    }
    return session.rangeRequest(RangePhase::Disarm, {"set_property", "ab-loop-b", "no"});
}

void trackState(PlayerState &s, const Json &t) {
    // This is mpv's primary video selection, independent of stream order or secondary tracks.
    s.hasVideo = t.is_object() && t.value("type", "") == "video";
    s.videoTrack = s.hasVideo ? t.value("id", 0) : 0;
    s.stillImageTrack = s.hasVideo && (t.value("albumart", false) || t.value("image", false));
    s.codec = s.hasVideo ? widen(t.value("codec", Json{})) : L"";
    s.profile = s.hasVideo ? widen(t.value("codec-profile", Json{})) : L"";
    s.decoder = s.hasVideo ? widen(t.value("decoder", Json{})) : L"";
    // format-name comes from the demuxed track. A decoder/output surface can have a different format.
    s.sourcePixelFormat = s.hasVideo ? widen(t.value("format-name", Json{})) : L"";
    const auto dimension = [&](const char *key) {
        const auto field = t.find(key);
        if (!s.hasVideo || field == t.end() || !field->is_number_integer() || *field <= 0 ||
            *field > std::numeric_limits<int>::max())
            return 0;
        return field->get<int>();
    };
    s.sourceWidth = dimension("demux-w");
    s.sourceHeight = dimension("demux-h");
}

// The ordinary transport keeps the last count for step and preview pressure comparisons.
// Only a nonnegative observed integer can be shown as a measurement in the Inspector.
bool updateDropCount(const Json &value, int64_t &count) {
    if (!value.is_number_integer() ||
        (value.is_number_unsigned() && value.get<uint64_t>() > std::numeric_limits<int64_t>::max()))
        return false;
    const auto result = value.get<int64_t>();
    if (result < 0)
        return false;
    count = result;
    return true;
}

// "5.1(side) · 48 kHz · floatp" from mpv's audio-params / audio-out-params sub-properties.
std::wstring audioFormatLabel(const Json &v, int &channels) {
    channels = 0;
    if (!v.is_object())
        return {};
    std::wstring out = widen(v.value("hr-channels", Json{}));
    const auto count = v.find("channel-count");
    if (count != v.end() && count->is_number_integer() && *count > 0 && *count <= 64)
        channels = count->get<int>();
    if (out.empty() && channels)
        out = std::to_wstring(channels) + L" ch";
    const auto rate = v.find("samplerate");
    if (rate != v.end() && rate->is_number() && rate->get<double>() > 0 && rate->get<double>() < 10e6) {
        const auto tenths = static_cast<long long>(std::llround(rate->get<double>() / 100));
        auto khz = std::to_wstring(tenths / 10);
        if (tenths % 10)
            khz += L"." + std::to_wstring(tenths % 10);
        out += (out.empty() ? L"" : L" · ") + khz + L" kHz";
    }
    const auto format = widen(v.value("format", Json{}));
    if (!format.empty())
        out += (out.empty() ? L"" : L" · ") + format;
    return out;
}

// mpv names compressed passthrough sample formats "spdif-<codec>".
std::wstring passthroughLabel(const std::string &format) {
    static constexpr std::array<std::pair<std::string_view, const wchar_t *>, 6> names{{
        {"spdif-ac3", L"Dolby Digital (AC-3) bitstream"},
        {"spdif-eac3", L"Dolby Digital Plus (E-AC-3) bitstream"},
        {"spdif-truehd", L"Dolby TrueHD bitstream"},
        {"spdif-dts", L"DTS bitstream"},
        {"spdif-dtshd", L"DTS-HD bitstream"},
        {"spdif-aac", L"AAC bitstream"},
    }};
    for (const auto &[key, label] : names)
        if (format == key)
            return label;
    return L"Compressed bitstream";
}

void audioOutputState(PlayerState &s, const Json &v) {
    s.audioOutputFormat = audioFormatLabel(v, s.audioOutputChannels);
    const auto format = v.is_object() ? v.value("format", Json{}) : Json{};
    s.passthroughActive = format.is_string() && format.get_ref<const std::string &>().starts_with("spdif-");
    if (s.passthroughActive)
        s.audioOutputFormat = passthroughLabel(format.get<std::string>()) +
                              (s.audioOutputFormat.empty() ? L"" : L" · " + s.audioOutputFormat);
    s.audioDownmix = !s.passthroughActive && s.audioSourceChannels > 0 && s.audioOutputChannels > 0 &&
                     s.audioOutputChannels < s.audioSourceChannels;
}

void property(PlayerState &s, const std::string &name, const Json &v) {
    if (name == "audio-params") {
        s.audioSourceFormat = audioFormatLabel(v, s.audioSourceChannels);
        s.audioDownmix = !s.passthroughActive && s.audioSourceChannels > 0 && s.audioOutputChannels > 0 &&
                         s.audioOutputChannels < s.audioSourceChannels;
    } else if (name == "audio-out-params")
        audioOutputState(s, v);
    else if (name == "current-ao")
        s.audioOutputDriver = widen(v);
    else if (name == "video-target-params")
        s.rendererTargetSignal = videoSignalLabel(v);
    else if (name == "track-list") {
        // Downloaded media may place the submitted URL in arbitrary title or language tags.
        readMediaTracks(s, v, s.remote ? +[](const Json &) -> std::wstring { return {}; } : widen);
    } else if (name == "aid") {
        s.audioTrack = runtimeTrackId(v);
        s.audioSelectionKnown = s.audioTrack > 0 || v == false || v == "no";
    } else if (name == "audio-delay") {
        s.audioDelayMs = audioDelayMillis(v);
    } else if (name == "video-params") {
        s.captureWidth = v.is_object() ? v.value("w", 0u) : 0;
        s.captureHeight = v.is_object() ? v.value("h", 0u) : 0;
        auto transfer = v.is_object() ? v.value("gamma", "") : "";
        s.capture709Primaries = v.is_object() && v.value("primaries", "") == "bt.709";
        s.captureGamma = transfer == "bt.1886" ? 2.4 : 0;
        constexpr std::array gammas{1.8, 2.0, 2.2, 2.4, 2.6, 2.8};
        constexpr std::array labels{"gamma1.8", "gamma2.0", "gamma2.2", "gamma2.4", "gamma2.6", "gamma2.8"};
        for (size_t i = 0; i < gammas.size(); ++i)
            if (transfer == labels[i])
                s.captureGamma = gammas[i];
        s.captureSdr = transfer == "srgb" || s.captureGamma > 0;
        s.captureGeometry =
            v.is_object() && v.value("rotate", 0) == 0 && std::abs(v.value("par", 1.0) - 1.0) < 0.000001;
        s.videoSignal = videoSignalLabel(v);
    } else if (name == "paused-for-cache")
        s.buffering = v.is_boolean() && v.get<bool>();
    else if (name == "frame-drop-count")
        s.outputDropsKnown = updateDropCount(v, s.droppedOutputFrames);
    else if (name == "decoder-frame-drop-count")
        s.decoderDropsKnown = updateDropCount(v, s.droppedDecoderFrames);
    else if (name == "sid") {
        readSubtitleSelection(s, v);
    } else if (name == "sub-visibility") {
        s.subtitleVisibilityKnown = v.is_boolean();
        if (s.subtitleVisibilityKnown)
            s.subtitleVisible = v.get<bool>();
    } else if (name == "sub-delay" && v.is_number())
        s.subtitleDelay = v.get<double>();
    else if (name == "sub-scale" && v.is_number())
        s.subtitleScale = v.get<double>();
    else if (name == "sub-font" && v.is_string())
        s.subtitleFont = widen(v);
    else if (name == "time-pos")
        s.position = v.is_number() ? v.get<double>() : 0;
    else if (name == "duration") {
        if (!s.partialUrl && !s.liveStream)
            s.duration = v.is_number() ? v.get<double>() : 0;
    } else if (name == "volume" && v.is_number())
        s.volume = v.get<double>();
    else if (name == "mute" && v.is_boolean())
        s.muted = v.get<bool>();
    else if (name == "pause" && v.is_boolean())
        s.paused = v.get<bool>();
    else if (name == "speed") {
        s.speedKnown = v.is_number() && std::isfinite(v.get<double>()) && v.get<double>() > 0;
        if (s.speedKnown)
            s.speed = v.get<double>();
    } else if (name == "seekable")
        s.seekable = !s.liveStream && v.is_boolean() && v.get<bool>();
    else if (name == "eof-reached") {
        const bool end = v.is_boolean() && v.get<bool>();
        s.waitingForDownload = s.partialUrl && end;
        s.eof = !s.partialUrl && end;
    } else if (name == "video-unscaled")
        s.view.nativeSize = v == true || v == "yes";
    else if (name == "video-zoom" && v.is_number())
        s.view.zoom = v.get<double>();
    else if (name == "video-pan-x" && v.is_number())
        s.view.panX = v.get<double>();
    else if (name == "video-pan-y" && v.is_number())
        s.view.panY = v.get<double>();
    else if (name == "video-out-params") {
        s.rendererInputFormat = v.is_object() ? widen(v.value("pixelformat", Json{})) : L"";
        s.videoGeometry = {};
        if (v.is_object()) {
            // gpu-next applies the remaining quarter turn after sample-aspect correction.
            // Its fit calculation also uses the oriented raster height when downscaling.
            const bool quarterTurn = std::abs(v.value("rotate", 0) % 180) == 90;
            const int width = v.value(quarterTurn ? "dh" : "dw", 0);
            const int height = v.value(quarterTurn ? "dw" : "dh", 0);
            const int rasterHeight = v.value(quarterTurn ? "w" : "h", 0);
            if (width > 0 && height > 0 && rasterHeight > 0)
                s.videoGeometry = {width, height, rasterHeight};
        }
    } else if (name == "media-title" && !s.camera && !s.remote && v.is_string())
        s.title = widen(v);
    else if (name == "hwdec-current") {
        s.hwdec = v.is_boolean() && !v.get<bool>() ? L"no" : widen(v);
        if (!s.hwdec.empty())
            s.decoderChanging = false;
    } else if (name == "current-tracks/video")
        trackState(s, v);
}

enum class ResumeInput { Enable, Disable, Toggle, Clear };

// Only two starting preferences are possible. Fold rapid settings requests in order
// and retain any intermediate privacy reset even when the final preference is unchanged.
struct ResumeRequests {
    struct Effect {
        bool enabled, wipe{};
    };
    std::array<Effect, 2> outcomes{{{false}, {true}}};
    bool pending{};

    void add(ResumeInput input) {
        pending = true;
        for (auto &outcome : outcomes) {
            const bool enabled = input == ResumeInput::Toggle  ? !outcome.enabled
                                 : input == ResumeInput::Clear ? outcome.enabled
                                                               : input == ResumeInput::Enable;
            outcome.wipe |= input == ResumeInput::Clear || (outcome.enabled && !enabled);
            outcome.enabled = enabled;
        }
    }
};
} // namespace

struct Engine::Impl {
    HWND host, window;
    UINT message;
    Handle wake{CreateEventW(nullptr, FALSE, FALSE, nullptr)};
    mutable std::mutex mutex;
    PlayerState snapshot;
    bool notified = false, closing = false;
    bool workerFinished = false;
    UINT shutdownMessage = 0;
    ULONGLONG lastNotice = 0;
    bool positionInterest = true; // Guarded by mutex; see Engine::setPositionInterest.
    uint64_t generation = 0;
    uint64_t runtimeRevision = 1;
    RuntimeStatus runtimeStatus = RuntimeStatus::Checking;
    std::wstring runtimeError;
    std::optional<fs::path> resumeDirectory;
    ResumeRequests resumeRequests;
    bool resumeReady{}, remember{};
    uint64_t resumeNotice{};
    std::wstring resumeMessage;
    uint64_t issuedPicture{}, settledPicture{}, uiPicture{}, rangeSerial{};
    std::optional<double> settledTime, uiTime;
    std::wstring latestRangeMessage;
    std::deque<Work> commands;
    DecodePolicy desiredPolicy = DecodePolicy::Auto;
    double desiredVolume = 100;
    bool desiredMute = false;
    AudioOutputSettings desiredAudio, sessionAudio; // Requested vs. applied to the running runtime.
    std::wstring subtitleLanguage;                  // Validated preferred tag, or empty.
    std::wstring openedPath;                        // Local path of the current Open, for reopenCurrent().
    std::thread worker;
    uint64_t captureSerial = 0;
    std::wstring captureMessage, captureSource;
    FrameCaptures captures{[this](uint64_t epoch, std::wstring message) {
        std::lock_guard lock(mutex);
        if (!closing && epoch == generation)
            captureNoticeLocked(std::move(message));
    }};
    FrameTimingWorker timing;
    Handle retiringShare;     // Accessed only by the playback worker. At most one retiring SMB process.
    std::wstring shaderCache; // Set by the playback worker before its first session; empty disables.

    Impl(HWND h, HWND w, UINT m, std::optional<fs::path> settings = {})
        : host(h), window(w), message(m), resumeDirectory(std::move(settings)) {
        if (!wake) {
            snapshot.error = L"Could not create the playback control channel.";
            runtimeStatus = RuntimeStatus::Failed;
            runtimeError = snapshot.error;
        } else
            worker = std::thread([this] {
                run(); // Includes final persistence and destruction of the playback session.
                std::lock_guard lock(mutex);
                workerFinished = true;
                if (shutdownMessage)
                    PostMessageW(window, shutdownMessage, 0, 0);
            });
    }

    bool requestShutdown(UINT completionMessage) {
        std::lock_guard lock(mutex);
        if (!worker.joinable() || workerFinished)
            return false;
        if (!closing) {
            shutdownMessage = completionMessage;
            closing = true;
            SetEvent(wake.get());
        }
        return true;
    }

    ~Impl() {
        {
            std::lock_guard lock(mutex);
            closing = true;
        }
        SetEvent(wake.get());
        captures.cancel();
        if (worker.joinable())
            worker.join();
    }

    void notifyLocked() {
        if (!closing && !notified)
            notified = PostMessageW(window, message, 0, 0) != FALSE;
    }
    void resumeInput(ResumeInput input) {
        std::lock_guard lock(mutex);
        if (!closing && wake) {
            resumeRequests.add(input);
            SetEvent(wake.get());
        }
    }
    void publishResume(bool enabled, std::wstring text = {}) {
        std::lock_guard lock(mutex);
        resumeReady = true;
        remember = enabled;
        if (!text.empty()) {
            resumeMessage = std::move(text);
            ++resumeNotice;
        }
        notifyLocked();
    }
    void captureNoticeLocked(std::wstring text) {
        ++captureSerial;
        captureMessage = std::move(text);
        notifyLocked();
    }
    void publish(uint64_t epoch, const PlayerState &s, uint64_t dispatched, std::optional<double> at) {
        std::lock_guard lock(mutex);
        if (generation != epoch || closing)
            return;
        if (dispatched != issuedPicture)
            at.reset();
        if (settledPicture != dispatched || settledTime != at) {
            settledPicture = dispatched;
            settledTime = at;
            if (at)
                notifyLocked();
        }
        if (snapshot.rangeNotice != s.rangeNotice) {
            ++rangeSerial;
            latestRangeMessage = s.rangeMessage;
        }
        if (snapshot == s)
            return;
        const double previousPosition = snapshot.position;
        snapshot.position = s.position;
        // Drop counters are Inspector statistics. Under load they change once per dropped frame;
        // notifying on each one would add UI work exactly when the system is struggling.
        snapshot.droppedOutputFrames = s.droppedOutputFrames;
        snapshot.droppedDecoderFrames = s.droppedDecoderFrames;
        snapshot.outputDropsKnown = s.outputDropsKnown;
        snapshot.decoderDropsKnown = s.decoderDropsKnown;
        const bool positionOnly = snapshot == s;
        if (!positionOnly)
            snapshot = s;
        // Always retain the freshest time for input. The transport does not need one
        // window message and repaint per decoded frame just to advance its slider.
        const auto now = GetTickCount64();
        if (!positionOnly || s.paused || std::abs(previousPosition - s.position) > 1 ||
            now - lastNotice >= (positionInterest ? 120u : 1000u)) {
            lastNotice = now;
            notifyLocked();
        }
    }

    void queue(Work w) {
        std::lock_guard lock(mutex);
        if (closing || !wake)
            return;
        if ((w.action == Action::Volume || w.action == Action::Mute) && snapshot.passthroughActive)
            return;
        if (w.action == Action::Range && marksPicture(w.range) && snapshot.loaded && snapshot.hasVideo) {
            // Bind a marker to the settled picture already delivered to the UI. A queued
            // step can complete after the keypress even on the same source generation.
            if (!snapshot.paused || issuedPicture != uiPicture || uiPicture != settledPicture || !uiTime ||
                !settledTime || *uiTime != *settledTime) {
                ++rangeSerial;
                latestRangeMessage = !snapshot.paused
                                         ? L"Pause to set a frame marker."
                                         : L"The picture is changing. Set the marker when it settles.";
                notifyLocked();
                return;
            }
            w.inputFrame = uiTime;
        }
        if (w.action == Action::Seek || w.action == Action::History || w.action == Action::Frame ||
            w.action == Action::Policy || replacesSource(w.action))
            captures.cancel();
        if (replacesSource(w.action)) {
            timing.inspect({});
            ++generation;
            captureSource = w.action == Action::Open     ? fs::path(w.text).stem().native()
                            : w.action == Action::Camera ? L"Camera"
                                                         : L"";
            openedPath = w.action == Action::Open ? w.text : L"";
            commands.clear();
            const bool ready = snapshot.ready;
            snapshot = {};
            latestRangeMessage.clear();
            snapshot.ready = ready;
            snapshot.policy = desiredPolicy;
            snapshot.volume = desiredVolume;
            snapshot.muted = desiredMute;
            snapshot.camera = w.action == Action::Camera;
            snapshot.liveStream = w.action == Action::OpenLive;
            snapshot.remote = w.action == Action::OpenUrl || snapshot.liveStream;
            snapshot.networkShare = w.action == Action::Open && w.networkShare && shareMediaPath(w.text);
            snapshot.fetching = w.action == Action::OpenUrl;
            snapshot.loading = w.action != Action::Stop;
            snapshot.decoderChanging = snapshot.loading;
            if (snapshot.liveStream)
                snapshot.title = L"RTMP live stream";
            else if (snapshot.remote)
                snapshot.title = L"Network video";
            else if (snapshot.camera)
                snapshot.title = w.cameraLabel.empty() ? L"Camera" : w.cameraLabel;
            else if (w.action == Action::Open)
                snapshot.title = fs::path(w.text).filename().native();
            notifyLocked();
        } else {
            if (w.action == Action::Subtitle && isSubtitlePosition(w.subtitle) && w.number == 0)
                w.number = snapshot.subtitleTrack;
            if (w.action == Action::History &&
                (!snapshot.loaded || !snapshot.seekable || snapshot.camera || snapshot.remote))
                return;
            if (w.action == Action::Seek) {
                if (!snapshot.loaded || !snapshot.seekable || snapshot.camera)
                    return;
                auto previous = supersededSeek(
                    commands, [](const Work &v) { return v.action == Action::Seek; },
                    [](const Work &v) {
                        return v.action == Action::Volume || v.action == Action::Mute ||
                               v.action == Action::View;
                    });
                if (previous != commands.end()) {
                    w.seek = previous->seek;
                    commands.erase(previous);
                }
                w.seek.append(w.number, w.relativeSeek,
                              snapshot.partialUrl ? snapshot.availableUntil : snapshot.duration);
            } else if (!commands.empty() && commands.back().action == w.action &&
                       (w.action == Action::Volume || w.action == Action::Policy || w.action == Action::View))
                commands.pop_back();
            else if (w.action == Action::Frame && std::ranges::count_if(commands, [](const Work &v) {
                                                      return v.action == Action::Frame;
                                                  }) >= maxQueuedFrameSteps)
                // Key auto-repeat outruns verified stepping. Without a cap, stepping continues for
                // seconds after release and fills the queue so that Pause or other controls are dropped.
                return;
            if (commands.size() >= 64)
                return;
            if (w.action == Action::Volume) {
                if (w.relativeVolume)
                    w.number = std::clamp(desiredVolume + w.number, 0.0, 100.0);
                desiredVolume = w.number;
            }
            if (w.action == Action::Policy)
                desiredPolicy = w.policy;
            if (w.action == Action::Mute) {
                desiredMute = !desiredMute;
                w.number = desiredMute ? 1 : 0;
            }
        }
        if (canMovePicture(w, snapshot.range)) {
            w.pictureIntent = ++issuedPicture;
            settledTime.reset();
        }
        commands.push_back(std::move(w));
        SetEvent(wake.get());
    }

    bool start(Session &session, const std::wstring &exe, const Work &w, PlayerState &s) {
        const bool camera = w.action == Action::Camera;
        std::wstring source;
        if (camera) {
            // DirectShow uses ':' to delimit capture specifications (including audio=).
            if (!w.text.empty() && w.text.find_first_of(L":\r\n") == w.text.npos &&
                w.text.find(L'\0') == w.text.npos)
                source = L"av://dshow:video=" + w.text;
        } else if (w.action == Action::OpenLive)
            source = w.text;
        else if (session.downloaded)
            source = session.downloaded->path().native();
        else if (s.networkShare) {
            // The scanner has verified the explicit selection. The disposable runtime owns blocking reads.
            source = w.text;
        } else
            source = localFile(w.text);
        const auto path = utf8(source);
        if (path.empty()) {
            s.error = camera ? L"The selected camera name cannot be opened."
                             : L"Choose an accessible file on a local drive.";
            return false;
        }
        if (!camera && !s.remote && !s.networkShare) {
            session.resumePath = source;
            session.rangeSource = Mp4FrameSource::bind(source);
            session.subtitleSource = source;
        }
        session.captureWorker = s.remote ? nullptr : &captures;
        {
            std::lock_guard lock(mutex);
            session.audioOutput = desiredAudio;
            sessionAudio = desiredAudio;
            session.subtitleLanguage = subtitleLanguage;
        }
        if (s.networkShare && retiringShare) {
            if (WaitForSingleObject(retiringShare.get(), 750) != WAIT_OBJECT_0) {
                s.error =
                    L"Windows is still closing the previous network file. Try opening this share again.";
                return false;
            }
            retiringShare.reset();
        }
        if (!session.launch(exe, host, !camera && !s.remote && !s.networkShare && indexedMatroska(source),
                            shaderCache, s.liveStream)) {
            s.error = L"Could not start the verified playback engine.";
            return false;
        }
        // Read while the runtime starts. Only the movie box of an already pinned local file is read.
        if (session.rangeSource && mp4Container(source))
            if (const auto format = avcFormat(*session.rangeSource))
                session.dxvaIncapable = format->dxvaIncapable();
        if (s.networkShare)
            session.retiringShare = &retiringShare;
        int id = 0;
        for (const char *p : {"pause",
                              "speed",
                              "mute",
                              "volume",
                              "time-pos",
                              "duration",
                              "seekable",
                              "eof-reached",
                              "current-tracks/video",
                              "paused-for-cache",
                              "frame-drop-count",
                              "decoder-frame-drop-count",
                              "media-title",
                              "hwdec-current",
                              "video-out-params",
                              "video-unscaled",
                              "video-zoom",
                              "video-pan-x",
                              "video-pan-y",
                              "track-list",
                              "aid",
                              "audio-delay",
                              "sid",
                              "sub-visibility",
                              "sub-delay",
                              "sub-scale",
                              "sub-font",
                              "video-params",
                              "video-target-params",
                              "audio-params",
                              "audio-out-params",
                              "current-ao"}) {
            if (s.remote && std::string_view(p) == "media-title")
                continue;
            if (!session.send({"observe_property", ++id, p}, ObserveRequest))
                return false;
        }
        Json load = {"loadfile", path, "replace"};
        if (s.partialUrl) {
            load.push_back(-1);
            load.push_back({{"keep-open-pause", "no"}});
        } else if (w.startAt && std::isfinite(*w.startAt) && *w.startAt > 0) {
            // Same per-file option form as the download promotion path.
            load.push_back(-1);
            load.push_back({{"start", std::to_string(*w.startAt)}, {"pause", w.startPaused ? "yes" : "no"}});
        } else if (w.startAt && w.startPaused) {
            load.push_back(-1);
            load.push_back({{"pause", "yes"}});
        }
        // The runtime's own track choice: matching language first, then the file's default flag.
        if (const auto slang = subtitles::slangValue(session.subtitleLanguage);
            !slang.empty() && !session.send({"set_property", "slang", utf8(slang)}))
            return false;
        return session.send({"set_property", "hwdec", hwOption(s.policy, session.dxvaIncapable)}) &&
               session.send({"set_property", "volume", s.volume}) &&
               session.send({"set_property", "mute", s.muted}) && session.send(std::move(load), LoadRequest);
    }

    bool execute(const Work &w, Session *session, PlayerState &s) {
        if (s.remote && (w.action == Action::Range || w.action == Action::Frame ||
                         w.action == Action::History || w.action == Action::Capture ||
                         (w.action == Action::Subtitle && w.subtitle == SubtitleAction::Load)))
            return true;
        if (w.action == Action::Range)
            return startRange(session, s, w.range, timing, w.inputFrame);
        if (w.action == Action::Capture) {
            auto id = captures.id(w.capture);
            if (!session || !s.loaded || !s.hasVideo || !s.captureSdr || !s.capture709Primaries ||
                !s.captureGeometry) {
                captures.reply(id, false);
                return true;
            }
            auto pipe = captures.prepare(w.capture, GetProcessId(session->process.get()), s.captureWidth,
                                         s.captureHeight, s.captureGamma);
            if (pipe.empty() ||
                !session->send({"screenshot-to-file", utf8(pipe), w.number ? "subtitles" : "video"}, id))
                captures.reply(id, false);
            // A write failure leaves the control channel unusable; end the session instead of
            // corrupting the next command.
            return !session->broken;
        }
        // Compressed passthrough must reach the receiver unmodified; the receiver controls volume.
        if ((w.action == Action::Volume || w.action == Action::Mute) && session && s.passthroughActive)
            return true;
        switch (w.action) {
        case Action::Volume:
            if (!session) {
                s.volume = w.number;
                return true;
            }
            return session->send({"set_property", "volume", w.number}, ControlRequest);
        case Action::Mute:
            if (!session) {
                s.muted = w.number != 0;
                return true;
            }
            return session->send({"set_property", "mute", w.number != 0}, ControlRequest);
        case Action::Policy:
            if (s.policy == w.policy)
                return true;
            s.policy = w.policy;
            if (!session)
                return true;
            // The runtime can reconfigure the current decoder in place, retaining transport and position.
            s.decoderChanging = s.hasVideo;
            s.hwdec.clear();
            return session->send({"set_property", "hwdec", hwOption(s.policy, session->dxvaIncapable)},
                                 PolicyRequest);
        default:
            break;
        }
        if (!session || !s.loaded)
            return true;
        if (w.action == Action::RepeatFile) {
            if (!s.seekable || s.camera || s.partialUrl)
                return true;
            session->repeatRequest = session->requestId();
            session->repeatDeadline = GetTickCount64() + 4000;
            return session->send({"set_property", "loop-file", s.repeatingFile ? "no" : "inf"},
                                 session->repeatRequest);
        }
        if (w.action == Action::Audio) {
            auto command = audioCommand(s, w.audio, static_cast<int>(w.number));
            return command.is_null() || session->send(std::move(command), AudioRequest);
        }
        if (w.action == Action::Subtitle && s.hasVideo && !s.camera) {
            if (w.subtitle == SubtitleAction::Select || w.subtitle == SubtitleAction::Next) {
                session->subtitleChoiceMade = true;
                session->selectAfterReload = 0;
                session->queuedManualSubtitle.clear();
            }
            auto send = [&](Json args) { return session->send(std::move(args), SubtitleRequest); };
            auto setScale = [&](double value) {
                session->pendingSubtitleScale = value;
                return send({"set_property", "sub-scale", value}) &&
                       session->readBack("sub-scale", session->scaleReadback);
            };
            switch (w.subtitle) {
            case SubtitleAction::Load:
                return loadManualSubtitle(*session, s, w.text);
            case SubtitleAction::Toggle:
                return send({"cycle", "sub-visibility"});
            case SubtitleAction::Next:
                return session->sendSubtitleSelection(s, {"cycle", "sid"}, session->requestId(), true);
            case SubtitleAction::Select:
                return session->sendSubtitleSelection(
                    s, {"set_property", "sid", w.number > 0 ? Json(static_cast<int>(w.number)) : Json("no")},
                    session->requestId(), true);
            case SubtitleAction::Raise:
            case SubtitleAction::Lower:
            case SubtitleAction::ResetPosition: {
                if (!session->positionTrack.accepts(s, static_cast<int>(w.number))) {
                    s.subtitleMessage = L"Position is unavailable for this subtitle track.";
                    ++s.subtitleNotice;
                    return true;
                }
                const int target =
                    nextSubtitlePosition(session->pendingPosition.value_or(*s.subtitlePosition), w.subtitle);
                session->pendingPosition = target;
                session->positionTrack.read = -1;
                session->positionTrack.write = session->requestId();
                session->positionDeadline = GetTickCount64() + 4000;
                return session->send({"set_property", "sub-pos", target}, session->positionTrack.write);
            }
            case SubtitleAction::Earlier:
                return send({"add", "sub-delay", -0.1});
            case SubtitleAction::Later:
                return send({"add", "sub-delay", 0.1});
            case SubtitleAction::ResetDelay:
                return send({"set_property", "sub-delay", 0});
            case SubtitleAction::Smaller:
            case SubtitleAction::Larger:
                return setScale(std::clamp(session->pendingSubtitleScale.value_or(s.subtitleScale) +
                                               (w.subtitle == SubtitleAction::Larger ? 0.1 : -0.1),
                                           0.5, 3.0));
            case SubtitleAction::Font:
                return send({"set_property", "sub-font", utf8(w.text)}) &&
                       send({"set_property", "sub-ass-override", "force"});
            case SubtitleAction::ResetStyle:
                return send({"set_property", "sub-ass-override", "scale"}) &&
                       send({"set_property", "sub-font", "sans-serif"}) && setScale(1);
            }
        }
        if (w.action == Action::View && s.hasVideo) {
            if (w.view.nativeSize != session->requestedNativeSize) {
                if (!session->send({"set_property", "video-unscaled", w.view.nativeSize ? "yes" : "no"},
                                   ViewBaseRequest))
                    return false;
                session->requestedNativeSize = w.view.nativeSize;
            }
            return session->send({"set_property", "video-zoom", w.view.zoom}, ControlRequest) &&
                   session->send({"set_property", "video-pan-x", w.view.panX}, ControlRequest) &&
                   session->send({"set_property", "video-pan-y", w.view.panY}, ControlRequest);
        }
        const bool paused = session->pendingPause.value_or(s.paused);
        const auto setPaused = [&](bool value) { return setTransportPause(*session, s, value); };
        if (w.action == Action::Rate && s.seekable && !s.camera && s.speedKnown) {
            const auto change =
                session->playbackRate.apply(w.rate, session->pendingSpeed.value_or(s.speed), paused);
            if (change.seekBack) {
                s.reverseNotice |= change.notifyReverse;
                SeekTarget target;
                target.append(-1, true, s.duration);
                return session->beginSeek(target);
            }
            if (change.speed) {
                session->pendingSpeed = *change.speed;
                if (!session->send({"set_property", "speed", *change.speed}, ControlRequest) ||
                    !session->readBack("speed", session->rateReadback))
                    return false;
            }
            if (change.paused && !*change.paused && s.eof &&
                !session->send({"seek", 0, "absolute+exact"}, ControlRequest))
                return false;
            return !change.paused || setPaused(*change.paused);
        }
        if (w.action == Action::SetPause)
            return setPaused(w.number != 0);
        if (w.action == Action::Pause) {
            if (s.eof && s.seekable)
                return session->send({"seek", 0, "absolute+exact"}, ControlRequest) && setPaused(false);
            return setPaused(!paused);
        }
        if (w.action == Action::Seek && s.seekable)
            return s.remote ? session->beginSeek(w.seek)
                            : session->beginSeek(w.seek, SeekHistoryAction::Record, w.seekGesture);
        if (w.action == Action::History && s.seekable && !s.camera) {
            const bool redo = w.number != 0;
            const auto dest = session->seekHistory.target(redo);
            if (!dest)
                return true;
            SeekTarget target;
            target.append(s.paused ? rangeSeekTarget(*session, *dest) : *dest, false, s.duration);
            return session->beginSeek(target, redo ? SeekHistoryAction::Redo : SeekHistoryAction::Undo);
        }
        if (w.action == Action::Frame && s.hasVideo && !s.camera) {
            if (!session->nativeLoop)
                return session->beginFrame(w.number != 0);
            session->rangeOp.emplace();
            session->rangeOp->command = RangeCommand::Toggle;
            session->rangeOp->next = s.range;
            session->rangeOp->stepAfter = w.number != 0;
            return session->rangeRequest(RangePhase::Disarm, {"set_property", "ab-loop-b", "no"});
        }
        return true;
    }

    bool receive(Session &session, PlayerState &s) {
        DWORD bytes{};
        if (!GetOverlappedResult(session.pipe.get(), &session.readOp, &bytes, FALSE))
            return false;
        session.readPending = false;
        if (!bytes)
            return false;
        session.incoming.append(session.block.data(), bytes);
        if (session.incoming.size() > 1024 * 1024) {
            s.error = L"Playback metadata exceeded the control channel limit.";
            return false;
        }
        size_t begin = 0;
        for (;;) {
            const auto end = session.incoming.find('\n', begin);
            if (end == std::string::npos)
                break;
            const auto line =
                Json::parse(session.incoming.begin() + static_cast<std::ptrdiff_t>(begin),
                            session.incoming.begin() + static_cast<std::ptrdiff_t>(end), nullptr, false);
            begin = end + 1;
            if (!line.is_object())
                continue;
            const auto event = line.value("event", "");
            const auto req = line.value("request_id", 0);
            const auto err = line.value("error", "");
            if (session.promoting && session.promotionClock >= 0 && req == session.promotionClock) {
                session.promotionClock = -1;
                const auto data = line.value("data", Json{});
                const auto sample = data.is_string() && data.get_ref<const std::string &>().size() <= 128
                                        ? Json::parse(data.get_ref<const std::string &>(), nullptr, false)
                                        : Json{};
                if (err != "success" || !sample.is_array() || sample.size() != 3 || !sample[0].is_number() ||
                    !std::isfinite(sample[0].get<double>()) || (sample[1] != "yes" && sample[1] != "no") ||
                    (sample[2] != "yes" && sample[2] != "no")) {
                    s.error = L"Could not confirm the playback position to continue the download.";
                    return false;
                }
                const bool paused = sample[1] == "yes";
                const double at = !paused && sample[2] == "yes"
                                      ? session.prefixDuration
                                      : std::clamp(sample[0].get<double>(), 0.0, s.availableUntil);
                const auto path = utf8(session.completedDownload->path().native());
                if (!session.send({"loadfile",
                                   path,
                                   "replace",
                                   -1,
                                   {{"start", std::to_string(at)}, {"pause", paused ? "yes" : "no"}}},
                                  LoadRequest))
                    return false;
            }
            if (session.promoting && session.promotionClock < 0 && event == "start-file")
                session.fullFileStarted = true;
            if (session.fullFileStarted && event == "playback-restart") {
                session.downloaded = std::move(session.completedDownload);
                session.promotionDeadline = 0;
                session.fullFileStarted = session.promoting = false;
                s.partialUrl = s.waitingForDownload = false;
                s.availableUntil = 0;
                SetEvent(wake.get());
            }
            if (session.positionTrack.finishSelection(req)) {
                session.positionDeadline = 0;
                property(s, "sid", err == "success" ? line.value("data", Json{}) : Json{});
                if (!session.syncSubtitlePosition(s))
                    return false;
            }
            if (req > 0 && req == session.positionTrack.write) {
                session.positionTrack.write = -1;
                if (err != "success") {
                    session.pendingPosition.reset();
                    s.subtitlePosition.reset();
                    s.subtitleMessage = L"Could not apply the subtitle position.";
                    ++s.subtitleNotice;
                }
                if (!session.readSubtitlePosition())
                    return false;
            }
            if (req > 0 && req == session.positionTrack.read) {
                const auto position =
                    err == "success" ? observedSubtitlePosition(line.value("data", Json{})) : std::nullopt;
                if (session.pendingPosition && position != session.pendingPosition) {
                    s.subtitleMessage = L"Could not confirm the subtitle position.";
                    ++s.subtitleNotice;
                }
                s.subtitlePosition = position;
                session.cancelSubtitlePosition();
            }
            if (req == session.repeatRequest) {
                session.repeatRequest = -1;
                if (err != "success") {
                    s.error = L"Could not confirm file repeat. Reopen this source.";
                    return false;
                }
                s.repeatingFile = !s.repeatingFile;
                SetEvent(wake.get());
            }
            if (event == "seek" || event == "start-file")
                session.restarted = false;
            if (event == "playback-restart") {
                session.restarted = true;
                s.playbackStarted = true;
            }
            if (event == "seek" || event == "start-file" || event == "video-reconfig" ||
                event == "playback-restart")
                ++session.pictureRevision;
            if (session.rangeOp && req == session.rangeOp->request) {
                if (!receiveRange(session, s, line))
                    return false;
                SetEvent(wake.get());
            }
            if (req == session.frameClockRequest) {
                session.frameClockRequest = -1;
                const auto time = line.value("data", Json{});
                if (time.is_number() && err == "success") {
                    s.position = time.get<double>();
                    // After an exact paused seek the native step can still wait on the old
                    // presentation interval across a rate reset. Continue from its verified
                    // source picture until transport or decoder activity invalidates the witness.
                    const bool indexedOrigin = session.witnessFromIndexedSeek && session.witnessedFrame &&
                                               session.witnessRevision == session.pictureRevision;
                    const bool indexed = s.paused && !session.pendingPause && s.speedKnown &&
                                         (session.pendingSpeed.value_or(s.speed) < 1.0 || indexedOrigin) &&
                                         s.seekable && s.videoTrack == 1 && !s.stillImageTrack && !s.camera &&
                                         session.rangeSource && session.restarted && !session.nativeLoop &&
                                         !s.buffering && !s.decoderChanging;
                    if (indexed) {
                        auto &op = session.rangeOp.emplace();
                        op.indexedStep = true;
                        op.at = s.position;
                        op.revision = session.pictureRevision;
                        if (!requestPictureSample(session, s, timing))
                            return false;
                    } else if (!session.nativeStep(s, s.position))
                        return false;
                } else {
                    s.error = L"The playback clock is unavailable for frame stepping.";
                    SetEvent(wake.get());
                }
            }
            if (req == session.frameAckRequest) {
                session.frameAckRequest = -1;
                if (err != "success") {
                    session.frameStart.reset();
                    s.error = L"The playback engine could not step this frame.";
                    if (!session.readBack("pause", session.pauseReadback))
                        return false;
                } else
                    session.nextStepProbe = GetTickCount64();
                SetEvent(wake.get());
            }
            if (req == session.seekClockRequest && session.activeSeek) {
                session.seekClockRequest = -1;
                const auto value = line.value("data", Json{});
                if (!value.is_number() || err != "success" || !std::isfinite(value.get<double>()) ||
                    value.get<double>() < 0) {
                    session.activeSeek.reset();
                    s.error = L"The playback clock is unavailable for seeking.";
                    SetEvent(wake.get());
                } else {
                    const double at = value.get<double>();
                    const double target = session.activeSeek->resolve(at);
                    if (std::abs(target - at) < 0.000001) {
                        session.activeSeek.reset();
                        SetEvent(wake.get());
                    } else {
                        session.seekAckRequest = session.requestId();
                        if (session.historyAction) {
                            session.settledSeekRequest = session.requestId();
                            session.seekHistory.begin(session.settledSeekRequest, *session.historyAction, at,
                                                      session.historyGesture);
                        }
                        if (!session.send({"seek", target, "absolute+exact"}, session.seekAckRequest))
                            return false;
                    }
                }
            }
            if (req == session.seekAckRequest && err != "success") {
                if (!session.historyAction && session.settledSeekRequest >= 0)
                    session.resumeKey.reset();
                session.seekHistory.cancel();
                session.settledSeekRequest = -1;
                session.activeSeek.reset();
                session.seekAckRequest = -1;
                session.resumeAfterSeek = false;
                if (session.rangeOp && session.rangeOp->phase == RangePhase::SeekStep)
                    session.rangeOp.reset();
                s.error = L"The playback engine could not seek to that position.";
                SetEvent(wake.get());
            }
            if (session.activeSeek && session.seekAckRequest >= 0) {
                if (req == session.seekAckRequest && err == "success")
                    session.seekAccepted = true;
                if (event == "seek")
                    session.seekStarted = true;
                if (event == "playback-restart" && session.seekStarted)
                    session.seekRestarted = true;
                if (session.seekRestarted && (session.seekAccepted || session.settledSeekRequest < 0)) {
                    session.seekAckRequest = -1;
                    if (session.settledSeekRequest >= 0) {
                        if (!session.send({"get_property", "time-pos"}, session.settledSeekRequest))
                            return false;
                    } else {
                        session.activeSeek.reset();
                    }
                    if (std::exchange(session.resumeAfterSeek, false) && !session.setPaused(false))
                        return false;
                    if (session.rangeOp && session.rangeOp->phase == RangePhase::SeekStep) {
                        session.rangeOp->revision = session.pictureRevision;
                        if (!session.rangeRequest(RangePhase::VerifyStep, {"expand-text", rangeFrameSample}))
                            return false;
                    }
                    SetEvent(wake.get());
                }
            }
            if (session.settledSeekRequest >= 0 && req == session.settledSeekRequest) {
                const auto landed = line.value("data", Json{});
                const bool automatic = !session.historyAction;
                if (err == "success" && landed.is_number() && std::isfinite(landed.get<double>())) {
                    const double position = landed.get<double>();
                    if (automatic || s.paused)
                        s.position = position;
                    if (!automatic) {
                        session.seekHistory.complete(req, position);
                        session.explicitSeekSettled = std::exchange(session.resumeRearm, false);
                    }
                } else if (automatic) {
                    session.resumeKey.reset();
                    s.error = L"Could not confirm the restored playback position.";
                } else {
                    session.seekHistory.cancel();
                    s.error = L"The seek finished, but its position could not be confirmed for undo.";
                }
                session.settledSeekRequest = -1;
                session.activeSeek.reset();
                SetEvent(wake.get());
            }
            if (req >= 1000 && req < 65536)
                captures.reply(req, err == "success");
            if ((req == 1 || req == ObserveRequest) && err != "success") {
                s.error = L"The engine could not initialize its playback controls.";
                return false;
            }
            if (req == LoadRequest && err != "success") {
                if (s.liveStream)
                    s.error = L"Could not open the live stream. Check the playback address and connection.";
                else
                    s.error = s.remote
                                  ? L"Could not open the downloaded MP4. Try another direct video address."
                                  : L"The playback engine could not open this source.";
                return false;
            }
            if (req == TrackRequest)
                trackState(s, line.value("data", Json{}));
            if (req == SidecarTracksRequest && !addSidecar(session, s, line.value("data", Json{})))
                return false;
            if (req == session.manualSubtitleRequest) {
                session.manualSubtitleRequest = -1;
                session.manualSubtitle = {};
                const int reload = std::exchange(session.selectAfterReload, 0);
                const auto queued = std::exchange(session.queuedManualSubtitle, {});
                if (err != "success") {
                    s.subtitleMessage = L"The playback engine could not load this subtitle.";
                    ++s.subtitleNotice;
                } else if (reload > 0 && queued.empty() &&
                           !session.sendSubtitleSelection(s, {"set_property", "sid", reload},
                                                          session.requestId(), true))
                    return false;
                if (!queued.empty() && !loadManualSubtitle(session, s, queued))
                    return false;
            }
            if (req == SidecarAddRequest) {
                session.sidecar = {};
                if (err != "success") {
                    session.automaticSubtitlePath.clear();
                    session.automaticSubtitleId = 0;
                    s.subtitleMessage = L"Could not read the matching subtitle file.";
                    ++s.subtitleNotice;
                }
            }
            // A queued sub-add or the selection after a reload may just have replaced this request.
            // Read sid only after the last actually dispatched selection acknowledges.
            if (session.positionTrack.confirmSelection(req)) {
                if (err != "success" && session.reportSelectionError) {
                    s.subtitleMessage = L"Could not apply the subtitle change.";
                    ++s.subtitleNotice;
                }
                session.positionDeadline = GetTickCount64() + 4000;
                if (!session.readBack("sid", session.positionTrack.sidRead))
                    return false;
            }
            if (req == session.pingRequest) {
                // The runtime answered, so it is alive. Decide whether the clock really stalled.
                session.pingRequest = -1;
                session.pingDeadline = 0;
                const auto data = line.value("data", Json{});
                if (data.is_number())
                    property(s, "time-pos", data);
                const bool stalled =
                    s.position == session.watchPosition && !s.paused && !s.buffering && !s.eof;
                const bool audioClock = s.audioSelectionKnown && s.audioTrack > 0 && s.speed >= 0.25;
                if (!stalled || !audioClock) {
                    // Motion resumed, or nothing to recover (for example a long still picture).
                    if (stalled)
                        session.stallStage = 4;
                } else if (session.stallStage == 1) {
                    // Re-create the audio output. Rewriting audio-device with its unchanged value ("auto")
                    // does not reload it on the pinned runtime, while ao-reload (listed by mpv as an internal
                    // command) re-initializes the output; both were observed against the pinned binary.
                    if (!session.send({"ao-reload"}, ControlRequest))
                        return false;
                    session.stallStage = 2;
                    session.watchSince = session.lastAudioReload = GetTickCount64();
                    s.audioStallMessage = L"Audio output stalled. Restarting the audio device…";
                    ++s.audioStallNotice;
                } else if (session.stallStage == 3) {
                    session.stallStage = 4;
                    session.watchSince = GetTickCount64();
                    if (s.hasVideo && !s.stillImageTrack) {
                        // Without an audio clock the video continues on the system clock.
                        if (!session.send({"set_property", "aid", "no"}, AudioRequest))
                            return false;
                        s.audioStallMessage = L"The Windows audio output stopped responding. Playing without "
                                              L"sound. Choose an audio track to try again.";
                    } else {
                        if (!session.setPaused(true))
                            return false;
                        s.audioStallMessage =
                            L"The Windows audio output stopped responding. Playback paused. "
                            L"Check the output device in Windows Sound settings.";
                    }
                    ++s.audioStallNotice;
                }
            }
            if (req == session.rateReadback) {
                session.rateReadback = -1;
                session.pendingSpeed.reset();
                property(s, "speed", line.value("data", Json{}));
            }
            if (req == session.scaleReadback) {
                session.scaleReadback = -1;
                session.pendingSubtitleScale.reset();
                property(s, "sub-scale", line.value("data", Json{}));
            }
            if (req == session.pauseReadback) {
                session.pauseReadback = -1;
                session.pendingPause.reset();
                property(s, "pause", line.value("data", Json{}));
            }
            if (req == ModeRequest) {
                property(s, "hwdec-current", line.value("data", Json{}));
                s.decoderChanging = false;
            }
            if (req == PolicyRequest && err != "success") {
                s.error = L"The engine could not change the decode preference.";
                if (!session.send({"get_property", "hwdec-current"}, ModeRequest))
                    return false;
            }
            if (req == ViewBaseRequest && err != "success") {
                s.error = L"The renderer could not apply the requested picture size. Reopen this source.";
                return false;
            }
            if (req == ControlRequest && err != "success")
                s.error = L"The engine could not apply that playback control.";
            if (req == AudioRequest && err != "success")
                ++s.audioNotice;
            if (req == SubtitleRequest && err != "success") {
                s.subtitleMessage = L"Could not apply the subtitle change.";
                ++s.subtitleNotice;
            }
            if (event == "property-change") {
                const auto name = line.value("name", "");
                const auto data = line.value("data", Json{});
                if (name == "track-list" && !session.automaticSubtitlePath.empty())
                    session.automaticSubtitleId = externalSubtitleId(data, session.automaticSubtitlePath);
                property(s, name, data);
                if ((name == "sid" || name == "track-list") && !session.syncSubtitlePosition(s))
                    return false;
            } else if (event == "file-loaded" || event == "playback-restart") {
                if (event == "file-loaded" && !session.subtitleSource.empty() &&
                    !session.send({"get_property", "track-list"}, SidecarTracksRequest))
                    return false;
                if (!session.promoting && (!(s.camera || s.liveStream) || event == "playback-restart")) {
                    s.loading = false;
                    s.loaded = true;
                }
                // codec-profile and decoder may first become available after decoding has started.
                if (!session.send({"get_property", "current-tracks/video"}, TrackRequest))
                    return false;
                if (event == "playback-restart" &&
                    !session.send({"get_property", "hwdec-current"}, ModeRequest))
                    return false;
            } else if (event == "end-file") {
                const auto why = line.value("reason", "");
                if (s.liveStream) {
                    s.error =
                        s.playbackStarted && why == "eof"
                            ? L"The live stream ended. Paste its address again to reconnect."
                            : L"Could not play the live stream. Check the playback address and connection.";
                    return false;
                }
                if (why == "error" || why == "unknown" || why == "redirect") {
                    if (s.remote)
                        s.error = L"Could not play the downloaded MP4. Try another direct video address.";
                    else if (s.networkShare)
                        s.error = L"Could not play the network file. Check the share connection, access and "
                                  L"file format.";
                    else
                        s.error =
                            s.camera ? L"Camera unavailable. Check camera permissions and close other "
                                       L"capture apps."
                                     : L"Could not play this file. Check its format and that it is readable.";
                    return false;
                }
                if (s.camera) {
                    s.error = L"Camera input ended. Reconnect it and open the camera again.";
                    return false;
                }
            } else if (event == "shutdown")
                return false;
            if (req == session.stepProbe && session.frameStart) {
                session.stepProbe = -1;
                session.nextStepProbe = GetTickCount64() + 40;
                const auto data = line.value("data", Json{});
                const auto sample = data.is_string() && data.get_ref<const std::string &>().size() < 128
                                        ? Json::parse(data.get_ref<const std::string &>(), nullptr, false)
                                        : Json{};
                if (sample.is_array() && sample.size() == 5 && sample[1] == "no" && sample[4].is_number() &&
                    s.hasVideo && s.audioSelectionKnown && s.audioTrack > 0) {
                    // The step is still playing towards the next picture. A healthy audio clock advances.
                    const double clock = sample[4].get<double>();
                    const auto now = GetTickCount64();
                    if (!session.stepAudioClock || *session.stepAudioClock != clock) {
                        session.stepAudioClock = clock;
                        session.stepClockSince = now;
                    } else if (now - session.stepClockSince >= stepStallMs) {
                        session.stepClockSince = now;
                        if (!session.recentAudioReload(now)) {
                            // ao-reload re-creates the output; observed to release a stuck step on the pinned
                            // runtime. The endpoint can stall again on the next step.
                            if (!session.send({"ao-reload"}, ControlRequest))
                                return false;
                            session.lastAudioReload = now;
                            s.audioStallMessage = L"Audio output stalled. Restarting the audio device…";
                        } else {
                            if (!session.send({"set_property", "aid", "no"}, AudioRequest))
                                return false;
                            s.audioStallMessage =
                                L"The Windows audio output stopped responding. Playing without "
                                L"sound. Choose an audio track to try again.";
                        }
                        ++s.audioStallNotice;
                    }
                }
                if (sample.is_array() && sample.size() == 5 && sample[0].is_number() && sample[1] == "yes" &&
                    sample[2] == "no") {
                    const auto at = sample[0].get<double>();
                    const auto moved = at - *session.frameStart;
                    const bool end = session.frameForward ? sample[3] == "yes" : *session.frameStart <= 0;
                    if (end || (session.frameForward ? moved > .000001 : moved < -.000001)) {
                        // Native forward step pauses itself after submitting one VO picture. An
                        // earlier forced pause can cancel its outstanding step and freeze the queue.
                        if (session.stepTarget && session.stepVoDrops == s.droppedOutputFrames &&
                            session.stepDecodeDrops == s.droppedDecoderFrames && session.restarted) {
                            const auto actual = session.frameTimes->exact(at);
                            if (!actual || *actual == *session.stepTarget) {
                                session.witnessedFrame = session.stepTarget;
                                session.witnessRevision = session.pictureRevision;
                            }
                        }
                        s.position = at;
                        s.paused = true;
                        session.pendingPause.reset();
                        session.frameStart.reset();
                        session.stepTarget.reset();
                        SetEvent(wake.get());
                    }
                }
            }
        }
        session.incoming.erase(0, begin);
        return session.armRead();
    }

    void run() {
        const auto exe = exePath();
        shaderCache = prepareShaderCache(resumeDirectory);
        PlayerState s;
        // A share open that waits for the previous share runtime to leave kernel I/O.
        std::optional<Work> deferredShare;
        ULONGLONG deferredShareDeadline = 0;
        uint64_t epoch = 0;
        uint64_t checkedRevision = 0;
        std::shared_ptr<Handle> verified;
        std::wstring previousRuntimeError;
        const auto checkRuntime = [&](uint64_t revision) {
            RuntimeStatus status;
            std::wstring error;
            auto file = verifyRuntime(exe, status, error);
            verified = file ? std::make_shared<Handle>(std::move(file)) : nullptr;
            {
                std::lock_guard lock(verifiedRuntimeMutex);
                activeRuntimeFile = verified;
            }
            s.ready = static_cast<bool>(verified);
            if (s.error.empty() || s.error == previousRuntimeError)
                s.error = error;
            previousRuntimeError = error;
            checkedRevision = revision;
            std::lock_guard lock(mutex);
            if (runtimeRevision == revision && !closing) {
                runtimeStatus = status;
                runtimeError = std::move(error);
                notifyLocked();
            }
        };
        std::unique_ptr<Session> session;
        std::unique_ptr<DirectUrlFetch> fetch;
        const auto cancelFetch = [&] {
            if (fetch) {
                fetch->cancel();
                fetch.reset();
            }
        };
        uint64_t dispatchedPicture{};
        ResumeStore resumeStore = resumeDirectory ? ResumeStore(*resumeDirectory) : ResumeStore();
        auto preference = resumeStore.settings();
        bool keepCheckpointOnClose = false;
        publishResume(preference.enabled);
        const auto armResume = [&](bool lookup) {
            if (!session || !preference.enabled || session->resumePath.empty())
                return;
            session->resumeKey = ResumeStore::keyFor(session->resumePath);
            session->resumeEpoch = preference.epoch;
            session->resumeLookup = lookup && session->resumeKey.has_value();
            session->resumeSuppressed = false;
        };
        const auto saveResume = [&] {
            if (session && preference.enabled && session->resumeKey && session->resumePosition &&
                !session->resumeAtEnd && !session->resumeSuppressed &&
                session->resumeEpoch == preference.epoch)
                resumeStore.save(*session->resumeKey, *session->resumePosition, session->resumeDuration,
                                 session->resumeEpoch);
        };
        const auto applyResumeRequests = [&](const ResumeRequests &requests) {
            const auto previous = preference;
            preference = resumeStore.settings();
            const auto effect = requests.outcomes[preference.enabled ? 1 : 0];
            if (session && (effect.wipe || (previous.enabled && !effect.enabled))) {
                session->resumeKey.reset();
                session->resumePosition.reset();
                session->resumeLookup = session->resumeRearm = session->explicitSeekSettled = false;
                session->resumeSuppressed = true;
            }
            std::optional<ResumeSettings> changed = preference;
            // Disabling also erases the store in the same transaction.
            if (effect.wipe && (!preference.enabled || effect.enabled))
                changed = resumeStore.clear();
            if (changed && effect.enabled != changed->enabled)
                changed = resumeStore.setEnabled(effect.enabled);
            preference = changed ? *changed : resumeStore.settings();
            if (session && changed && preference.enabled && !previous.enabled && !session->resumeSuppressed)
                armResume(false);
            publishResume(preference.enabled, !changed ? L"Could not update saved position settings."
                                              : !preference.enabled ? L"Remember positions is off."
                                              : effect.wipe         ? L"Saved positions cleared."
                                                                    : L"Remember positions is on.");
        };
        const auto updateResume = [&](std::optional<double> pausedAt) {
            if (!session)
                return;
            if (std::exchange(session->explicitSeekSettled, false) && preference.enabled &&
                session->resumeSuppressed)
                armResume(false);
            if (!session->resumeKey || !preference.enabled || session->resumeEpoch != preference.epoch ||
                !s.loaded || s.loading || !s.seekable || s.camera || s.stillImageTrack ||
                !std::isfinite(s.duration) || s.duration <= 0)
                return;
            if (s.eof) {
                if (!session->resumeAtEnd)
                    resumeStore.erase(*session->resumeKey, session->resumeEpoch);
                session->resumeAtEnd = true;
                session->resumeLookup = false;
                session->resumePosition.reset();
                return;
            }
            if (!session->restarted || session->timelineBusy() || session->pendingPause ||
                s.decoderChanging || s.buffering)
                return;
            session->resumeAtEnd = false;
            if (std::exchange(session->resumeLookup, false)) {
                const auto stored = resumeStore.lookup(*session->resumeKey, s.duration, session->resumeEpoch);
                if (stored) {
                    {
                        std::lock_guard lock(mutex);
                        if (closing || epoch != generation || resumeRequests.pending ||
                            std::ranges::any_of(commands, supersedesResume))
                            return;
                    }
                    if (session->jumpToPosition(*stored, false)) {
                        // A quick replacement must never save the pre-jump clock over this record.
                        session->settledSeekRequest = session->requestId();
                    } else {
                        session->resumeKey.reset();
                        session->activeSeek.reset();
                        session->seekAckRequest = -1;
                        s.error = L"Could not restore the saved playback position.";
                    }
                    return;
                }
            }
            const double at = pausedAt.value_or(s.position);
            if (std::isfinite(at) && at > 0 && at < s.duration) {
                session->resumePosition = at;
                session->resumeDuration = s.duration;
            } else {
                session->resumePosition.reset();
            }
        };
        const auto publishState = [&] {
            // The runtime briefly reports empty tracks and a zero clock between two local files.
            // Keep the last presented snapshot interactive until the full file restarts playback.
            if (keepCheckpointOnClose || (session && session->promoting))
                return;
            const bool historyReady = session && s.loaded && s.seekable && !s.camera && !s.remote;
            s.canUndoSeek = historyReady && session->seekHistory.target(false).has_value();
            s.canRedoSeek = historyReady && session->seekHistory.target(true).has_value();
            std::optional<double> pausedAt;
            if (session && s.loaded && s.hasVideo && s.paused && !s.loading && !s.decoderChanging &&
                !s.buffering && session->restarted && !session->timelineBusy() && !session->pendingPause) {
                pausedAt = session->pictureRevision == session->witnessRevision && session->witnessedFrame
                               ? *session->witnessedFrame
                               : s.position;
            }
            updateResume(pausedAt);
            publish(epoch, s, dispatchedPicture,
                    session && session->timelineBusy() ? std::nullopt : pausedAt);
        };
        ULONGLONG openedAt = 0;
        auto failed = [&] {
            {
                std::lock_guard lock(mutex);
                if (closing && shutdownMessage) {
                    // A concurrent runtime exit cannot erase the last confirmed checkpoint.
                    // Leave the session for the normal close path, which drains privacy requests first.
                    keepCheckpointOnClose = true;
                    return;
                }
            }
            captures.cancel();
            timing.inspect({});
            cancelFetch();
            deferredShare.reset();
            session.reset();
            s.loaded = false;
            s.loading = false;
            s.fetching = false;
            s.partialUrl = s.waitingForDownload = false;
            s.availableUntil = 0;
            s.reconnecting = false;
            s.hasVideo = false;
            s.playbackStarted = false;
            s.seekable = false;
            s.paused = false;
            s.eof = false;
            s.repeatingFile = false;
            s.range = {};
            s.speed = 1;
            s.speedKnown = false;
            s.reverseNotice = false;
            s.position = 0;
            s.duration = 0;
            s.view = {};
            s.videoGeometry = {};
            s.sourceWidth = s.sourceHeight = 0;
            s.rendererInputFormat.clear();
            s.outputDropsKnown = s.decoderDropsKnown = false;
            s.codec.clear();
            s.profile.clear();
            s.sourcePixelFormat.clear();
            s.subtitles.clear();
            s.audioTracks.clear();
            s.audioTrack = 0;
            s.audioSelectionKnown = false;
            s.audioDelayMs.reset();
            s.subtitleTrack = 0;
            s.subtitlePosition.reset();
            s.subtitleSelectionKnown = s.subtitleVisibilityKnown = false;
            s.decoderChanging = false;
            s.decoder.clear();
            s.hwdec.clear();
            s.passthroughActive = s.audioDownmix = false;
            s.audioSourceChannels = s.audioOutputChannels = 0;
            s.audioSourceFormat.clear();
            s.audioOutputFormat.clear();
            s.audioOutputDriver.clear();
            s.videoSignal.clear();
            s.rendererTargetSignal.clear();
            if (s.error.empty())
                s.error = L"The playback engine stopped responding. Open the source to retry.";
        };
        const auto startPlayback = [&](const Work &w, std::shared_ptr<const DirectUrlFile> downloaded = {}) {
            session = std::make_unique<Session>();
            session->downloaded = std::move(downloaded);
            if (!start(*session, exe, w, s))
                failed();
            else
                armResume(!w.startAt); // A reopen starts at its explicit position, not a saved one.
            openedAt = GetTickCount64();
        };
        const auto currentSource = [&] {
            std::lock_guard lock(mutex);
            return !closing && generation == epoch;
        };
        for (;;) {
            ResumeRequests requests;
            bool finish;
            {
                std::lock_guard lock(mutex);
                requests = std::exchange(resumeRequests, {});
                finish = closing;
            }
            if (requests.pending) {
                applyResumeRequests(requests);
                publishState();
            }
            if (finish) {
                cancelFetch();
                if (session && s.eof && session->resumeKey && preference.enabled &&
                    session->resumeEpoch == preference.epoch && !session->resumeSuppressed) {
                    if (!session->resumeAtEnd)
                        resumeStore.erase(*session->resumeKey, session->resumeEpoch);
                } else {
                    saveResume();
                }
                captures.cancel();
                timing.inspect({});
                return;
            }
            std::optional<Work> next;
            uint64_t revision;
            {
                std::lock_guard lock(mutex);
                if (closing || resumeRequests.pending)
                    continue;
                revision = runtimeRevision;
                if (epoch != generation) {
                    epoch = generation;
                    dispatchedPicture = 0;
                    s = snapshot;
                    s.ready = static_cast<bool>(verified);
                }
                if (!commands.empty()) {
                    const auto action = commands.front().action;
                    const bool replace = replacesSource(action);
                    const bool independent =
                        action == Action::Volume || action == Action::Mute || action == Action::View;
                    const bool repeatReady =
                        action != Action::RepeatFile || !session || session->repeatRequest < 0;
                    if (repeatReady && (replace || !session ||
                                        (!session->promoting && (independent || !session->timelineBusy())))) {
                        next = std::move(commands.front());
                        commands.pop_front();
                        if (!commands.empty())
                            SetEvent(wake.get());
                    }
                }
            }
            const bool verifyRequested = revision != checkedRevision;
            if (verifyRequested)
                checkRuntime(revision);
            if (next) {
                auto &w = *next;
                if (!currentSource())
                    continue;
                if (w.pictureIntent)
                    dispatchedPicture = w.pictureIntent;
                if (replacesSource(w.action)) {
                    cancelFetch();
                    saveResume();
                    deferredShare.reset();
                    session.reset();
                    if (w.action != Action::Stop && !verified && !verifyRequested)
                        checkRuntime(revision);
                    s.ready = static_cast<bool>(verified);
                    if (!currentSource())
                        continue;
                    if (w.action != Action::Stop) {
                        if (!verified)
                            failed();
                        else if (w.action == Action::OpenUrl) {
                            fetch = std::make_unique<DirectUrlFetch>(std::move(w.text), DirectUrlLimits{},
                                                                     w.earlyPlayback);
                            s.fetching = true;
                            if (!fetch->event()) {
                                s.error = L"Could not start the network download. Try again.";
                                failed();
                            }
                        } else if (s.networkShare && retiringShare &&
                                   WaitForSingleObject(retiringShare.get(), 0) != WAIT_OBJECT_0) {
                            // The previous share runtime is still leaving redirector I/O, for example
                            // after Next on a slow share. Keep this open loading and start it when that
                            // process exits, instead of failing it after a short wait.
                            deferredShare = std::move(w);
                            deferredShareDeadline = GetTickCount64() + shareRetireWaitMs;
                        } else
                            startPlayback(w);
                    }
                } else {
                    if (session && supersedesResume(w))
                        session->resumeLookup = false;
                    if (!execute(w, session.get(), s))
                        failed();
                }
            }
            if (next || verifyRequested)
                publishState();
            if (session && session->promotionDeadline && GetTickCount64() >= session->promotionDeadline) {
                s.error = L"The player timed out while continuing into the complete download.";
                failed();
                publishState();
                continue;
            }
            if (session && session->completedDownload && !session->promoting && session->restarted &&
                !session->timelineBusy() && !session->pendingPause && currentSource()) {
                session->promotionClock = session->requestId();
                session->promoting = true;
                session->promotionDeadline = GetTickCount64() + 20000;
                if (!session->send({"expand-text", R"([${=time-pos:null},"${=pause}","${=eof-reached}"])"},
                                   session->promotionClock))
                    failed();
                publishState();
            }
            const ULONGLONG elapsed = GetTickCount64() - openedAt;
            DWORD timeout =
                session && s.loading ? static_cast<DWORD>(elapsed >= 20000 ? 0 : 20000 - elapsed) : INFINITE;
            if (session && session->timelineBusy()) {
                const auto now = GetTickCount64();
                timeout = static_cast<DWORD>(now < session->seekDeadline ? session->seekDeadline - now : 0);
                if (session->frameStart && session->frameAckRequest < 0 && session->stepProbe < 0) {
                    const auto waitForProbe = session->nextStepProbe > now ? session->nextStepProbe - now : 0;
                    timeout = std::min(timeout, static_cast<DWORD>(waitForProbe));
                }
            }
            if (session && session->repeatRequest >= 0) {
                const auto now = GetTickCount64();
                if (now >= session->repeatDeadline) {
                    s.error = L"File repeat timed out. Reopen this source.";
                    failed();
                    publishState();
                    continue;
                }
                timeout = std::min(timeout, static_cast<DWORD>(session->repeatDeadline - now));
            }
            if (session && session->positionDeadline) {
                const auto now = GetTickCount64();
                if (now >= session->positionDeadline) {
                    if (session->pendingPosition) {
                        s.subtitleMessage = L"Subtitle position timed out.";
                        ++s.subtitleNotice;
                    }
                    // Keep an outstanding selection fenced until it acknowledges or the user reselects.
                    session->cancelSubtitlePosition();
                    s.subtitlePosition.reset();
                    publishState();
                    continue;
                }
                timeout = std::min(timeout, static_cast<DWORD>(session->positionDeadline - now));
            }
            if (session && s.liveStream && s.loaded) {
                const auto now = GetTickCount64();
                if (s.paused || !session->watchSince || s.position != session->watchPosition) {
                    session->watchSince = now;
                    session->watchPosition = s.position;
                }
                if (!s.paused) {
                    const auto elapsed = now - session->watchSince;
                    if (elapsed >= liveStallMs) {
                        s.error =
                            L"The live stream stopped sending media. Paste its address again to reconnect.";
                        failed();
                        publishState();
                        continue;
                    }
                    timeout = std::min(timeout, static_cast<DWORD>(liveStallMs - elapsed));
                } else {
                    // A long pause is intentional. Start a new progress interval on resume.
                    session->watchSince = 0;
                }
            } else if (session) {
                const auto now = GetTickCount64();
                if (session->pingDeadline && now >= session->pingDeadline) {
                    // The runtime process is alive but no longer answers its control channel.
                    s.error = L"The playback engine stopped responding. Open the source to retry.";
                    failed();
                    publishState();
                    continue;
                }
                const bool expectMotion = s.loaded && !s.loading && s.playbackStarted && !s.paused &&
                                          !s.buffering && !s.eof && !s.waitingForDownload && !s.camera &&
                                          !s.decoderChanging && !session->promoting &&
                                          !session->timelineBusy() && !session->pendingPause;
                if (!expectMotion || s.position != session->watchPosition) {
                    if (expectMotion && session->stallStage == 2) {
                        // A reload can release the clock briefly. Report recovery after sustained motion.
                        if (now - session->lastAudioReload >= audioRecoveredMs) {
                            s.audioStallMessage = L"Audio output recovered.";
                            ++s.audioStallNotice;
                            publishState();
                            session->stallStage = 0;
                        }
                    } else {
                        session->stallStage = 0;
                    }
                    session->watchPosition = s.position;
                    session->watchSince = now;
                } else if (session->pingRequest < 0 && session->stallStage != 4 &&
                           now - session->watchSince >= stallAfterMs) {
                    session->stallStage = session->stallStage == 2 || session->recentAudioReload(now) ? 3 : 1;
                    session->pingDeadline = now + pingTimeoutMs;
                    if (!session->readBack("time-pos", session->pingRequest)) {
                        failed();
                        publishState();
                        continue;
                    }
                }
                if (session->pingDeadline)
                    timeout = std::min(timeout, static_cast<DWORD>(session->pingDeadline - now));
                else if (expectMotion && session->stallStage != 4)
                    timeout =
                        std::min(timeout, static_cast<DWORD>(session->watchSince + stallAfterMs > now
                                                                 ? session->watchSince + stallAfterMs - now
                                                                 : 0));
            }
            std::array<HANDLE, 8> events{};
            if (deferredShare) {
                const auto now = GetTickCount64();
                timeout = std::min(
                    timeout,
                    static_cast<DWORD>(now < deferredShareDeadline ? deferredShareDeadline - now : 0));
            }
            if (session && session->promotionDeadline) {
                const auto now = GetTickCount64();
                timeout = std::min(timeout, static_cast<DWORD>(now < session->promotionDeadline
                                                                   ? session->promotionDeadline - now
                                                                   : 0));
            }
            DWORD count = 0;
            const auto add = [&](HANDLE event) {
                if (event)
                    events[count++] = event;
            };
            if (fetch) {
                add(fetch->event());
                add(fetch->recoveryEvent());
                if (!session)
                    add(fetch->previewEvent());
            }
            if (session) {
                add(session->readEvent.get());
                add(session->process.get());
                add(timing.event());
            }
            if (deferredShare && retiringShare)
                add(retiringShare.get());
            // One command already ran this turn. Ready I/O must also progress during sustained input.
            add(wake.get());
            const DWORD r = WaitForMultipleObjects(count, events.data(), FALSE, timeout);
            const HANDLE signaled = r < count ? events[r] : nullptr;
            if (signaled == wake.get())
                continue;
            if (deferredShare) {
                const bool retired =
                    !retiringShare || WaitForSingleObject(retiringShare.get(), 0) == WAIT_OBJECT_0;
                if (!retired && GetTickCount64() < deferredShareDeadline)
                    continue;
                auto w = std::move(*deferredShare);
                deferredShare.reset();
                if (!currentSource())
                    continue;
                if (retired) {
                    retiringShare.reset();
                    startPlayback(w);
                } else {
                    s.error =
                        L"Windows is still closing the previous network file. Try opening this share again.";
                    failed();
                }
                publishState();
                continue;
            }
            if (fetch && signaled && signaled == fetch->event()) {
                auto result = fetch->take();
                fetch.reset();
                if (!currentSource())
                    continue;
                s.fetching = s.reconnecting = false;
                if (!result.file) {
                    s.error = std::move(result.error);
                    failed();
                } else if (session) {
                    session->completedDownload = std::move(result.file);
                    session->promotionDeadline = GetTickCount64() + 20000;
                } else {
                    startPlayback(Work{Action::OpenUrl}, std::move(result.file));
                }
                publishState();
                continue;
            }
            if (fetch && signaled && signaled == fetch->recoveryEvent()) {
                s.reconnecting = true;
                publishState();
                continue;
            }
            if (fetch && signaled && signaled == fetch->previewEvent()) {
                auto preview = fetch->takePreview();
                if (preview.file && currentSource()) {
                    s.partialUrl = true;
                    s.availableUntil = preview.lastFrame;
                    s.duration = preview.totalDuration;
                    startPlayback(Work{Action::OpenUrl}, std::move(preview.file));
                    if (session)
                        session->prefixDuration = preview.duration;
                    publishState();
                }
                continue;
            }
            if (!session) {
                s.error = L"Could not wait for the download. Try again.";
                failed();
                publishState();
                continue;
            }
            if (r == WAIT_TIMEOUT) {
                // A wait can end slightly before GetTickCount64 reaches the deadline it was computed
                // for (tick granularity). Only an expired open or a due timeline deadline is handled
                // below; every other timeout (promotion, subtitle position, repeat, watchdog, or an
                // early wake) returns to the deadline checks at the top of the loop.
                const auto now = GetTickCount64();
                const bool openExpired = s.loading && now - openedAt >= 20000;
                const bool timelineDue =
                    session->timelineBusy() && (now >= session->seekDeadline ||
                                                (session->frameStart && session->frameAckRequest < 0 &&
                                                 session->stepProbe < 0 && now >= session->nextStepProbe));
                if (!openExpired && !timelineDue)
                    continue;
            }
            if (signaled == session->readEvent.get()) {
                try {
                    if (!receive(*session, s))
                        failed();
                } catch (const Json::exception &) {
                    s.error = L"The playback engine sent invalid metadata.";
                    failed();
                }
            } else if (signaled && signaled == timing.event()) {
                if (session->rangeOp && session->rangeOp->phase == RangePhase::WaitTiming &&
                    timing.done(session->timingTicket)) {
                    if (!requestPictureSample(*session, s, timing))
                        failed();
                    SetEvent(wake.get());
                }
            } else if (r == WAIT_TIMEOUT && session->timelineBusy()) {
                if (session->frameStart && session->frameAckRequest < 0 && session->stepProbe < 0 &&
                    GetTickCount64() < session->seekDeadline) {
                    session->stepProbe = session->requestId();
                    if (!session->send({"expand-text", R"([${=time-pos:null},"${=pause}","${=seeking}",)"
                                                       R"("${=eof-reached}",${=audio-pts:null}])"},
                                       session->stepProbe))
                        failed();
                    publishState();
                    continue;
                }
                if (session->rangeOp) {
                    const auto phase = session->rangeOp->phase;
                    if (session->rangeOp->indexedStep) {
                        const double at = session->rangeOp->at;
                        session->rangeOp.reset();
                        if (phase == RangePhase::WaitTiming) {
                            if (!session->nativeStep(s, at))
                                failed();
                        } else {
                            session->activeSeek.reset();
                            session->seekAckRequest = -1;
                            s.error = L"The adjacent video frame could not be verified in time.";
                        }
                    } else if (phase == RangePhase::WaitTiming || phase == RangePhase::Sample ||
                               phase == RangePhase::Clock || phase == RangePhase::Confirm) {
                        session->rangeOp.reset();
                        rangeNotice(s, L"Frame verification timed out. The markers were kept.");
                    } else if (phase == RangePhase::Recover) {
                        s.error = L"The engine did not confirm the loop was disabled. Reopen this source.";
                        failed();
                    } else {
                        session->rangeOp->next.looping = false;
                        session->rangeOp->resume = false;
                        session->rangeOp->jump.reset();
                        session->rangeOp->message = L"Loop update timed out. Loop off.";
                        if (!session->rangeRequest(RangePhase::Recover, {"set_property", "ab-loop-b", "no"}))
                            failed();
                    }
                    publishState();
                    SetEvent(wake.get());
                    continue;
                }
                if (!session->historyAction && session->settledSeekRequest >= 0)
                    session->resumeKey.reset();
                session->activeSeek.reset();
                session->seekHistory.cancel();
                session->settledSeekRequest = -1;
                session->seekClockRequest = session->seekAckRequest = -1;
                session->resumeAfterSeek = false;
                session->frameStart.reset();
                session->frameClockRequest = session->frameAckRequest = -1;
                session->stepProbe = -1;
                session->stepTarget.reset();
                session->pendingPause.reset();
                s.error = L"The timeline took too long to update. Try a different position.";
                SetEvent(wake.get());
            } else {
                if (r == WAIT_TIMEOUT) {
                    if (s.liveStream)
                        s.error = L"The live stream took too long to open. Check the address and try again.";
                    else
                        s.error = s.networkShare
                                      ? L"The network file took too long to open. Check the share "
                                        L"connection and try again."
                                      : L"The source took too long to open. Close other capture apps "
                                        L"or try another file.";
                }
                failed();
            }
            publishState();
        }
    }
};

Engine::Engine(HWND host, HWND window, UINT message) : impl_(std::make_unique<Impl>(host, window, message)) {}
Engine::Engine(HWND host, HWND window, UINT message, fs::path settingsDirectory)
    : impl_(std::make_unique<Impl>(host, window, message, std::move(settingsDirectory))) {}
Engine::~Engine() = default;
bool Engine::requestShutdown(UINT completionMessage) { return impl_->requestShutdown(completionMessage); }
std::wstring resolveLocalFile(std::wstring path) { return localFile(std::move(path)); }
std::shared_ptr<void> lockThumbnailRuntime(std::wstring &path) {
    path = exePath();
    std::shared_ptr<Handle> live;
    {
        std::lock_guard lock(verifiedRuntimeMutex);
        live = activeRuntimeFile.lock();
    }
    if (live) {
        Handle named(CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                 FILE_ATTRIBUTE_NORMAL, nullptr));
        BY_HANDLE_FILE_INFORMATION expected{}, found{};
        if (named && GetFileInformationByHandle(live->get(), &expected) &&
            GetFileInformationByHandle(named.get(), &found) &&
            found.dwVolumeSerialNumber == expected.dwVolumeSerialNumber &&
            found.nFileIndexHigh == expected.nFileIndexHigh &&
            found.nFileIndexLow == expected.nFileIndexLow && (found.nFileIndexLow || found.nFileIndexHigh))
            return std::make_shared<Handle>(std::move(named));
    }
    RuntimeStatus status;
    std::wstring error;
    auto file = verifyRuntime(path, status, error);
    return file ? std::make_shared<Handle>(std::move(file)) : nullptr;
}
double Engine::position() const {
    std::lock_guard lock(impl_->mutex);
    return impl_->snapshot.position;
}
PlayerState Engine::state() const {
    std::lock_guard lock(impl_->mutex);
    impl_->notified = false;
    impl_->uiPicture = impl_->settledPicture;
    impl_->uiTime = impl_->settledTime;
    auto result = impl_->snapshot;
    if (!result.loaded || !result.hasVideo || !result.playbackStarted) {
        // mpv can report an RGBA placeholder while opening a video or playing an audio-only file.
        result.videoGeometry = {};
        result.rendererInputFormat.clear();
        result.outputDropsKnown = result.decoderDropsKnown = false;
    }
    result.resumeSettingsReady = impl_->resumeReady;
    result.rememberPositions = impl_->remember;
    result.resumeNotice = impl_->resumeNotice;
    result.resumeMessage = impl_->resumeMessage;
    result.runtimeStatus = impl_->runtimeStatus;
    result.runtimeError = impl_->runtimeError;
    result.captureNotice = impl_->captureSerial;
    result.captureMessage = impl_->captureMessage;
    result.rangeNotice = impl_->rangeSerial;
    result.rangeMessage = impl_->latestRangeMessage;
    result.audioOutput = impl_->desiredAudio;
    result.audioOutputPending =
        (result.loaded || result.loading) && impl_->desiredAudio != impl_->sessionAudio;
    return result;
}
void Engine::setRememberPositions(bool enabled) {
    impl_->resumeInput(enabled ? ResumeInput::Enable : ResumeInput::Disable);
}
void Engine::toggleRememberPositions() { impl_->resumeInput(ResumeInput::Toggle); }
void Engine::clearSavedPositions() { impl_->resumeInput(ResumeInput::Clear); }
void Engine::recheckRuntime() {
    std::lock_guard lock(impl_->mutex);
    if (impl_->closing || !impl_->wake)
        return;
    ++impl_->runtimeRevision;
    impl_->runtimeStatus = RuntimeStatus::Checking;
    impl_->runtimeError.clear();
    impl_->notifyLocked();
    SetEvent(impl_->wake.get());
}
bool Engine::capture(bool toClipboard, bool includeSubtitles, std::wstring directory) {
    std::lock_guard lock(impl_->mutex);
    const auto &s = impl_->snapshot;
    std::wstring error;
    if (impl_->closing || !s.loaded || !s.hasVideo)
        error = L"Open a video to capture a frame.";
    else if (s.remote)
        error = L"Frame capture is available for local video.";
    else if (!s.captureWidth || !s.captureHeight)
        error = L"Wait for the first video frame.";
    else if (!s.captureSdr)
        error = L"Capture supports SDR video. HDR, log and unknown transfers are unavailable.";
    else if (!s.capture709Primaries)
        error = L"Capture currently supports SDR video with BT.709 or sRGB primaries.";
    else if (!s.captureGeometry || uint64_t(s.captureWidth) * s.captureHeight > 4096ull * 2304)
        error = L"Capture supports square-pixel, unrotated video up to 9.4 megapixels.";
    else if (impl_->commands.size() < 64) {
        Work work{Action::Capture};
        work.number = includeSubtitles ? 1 : 0;
        work.capture = impl_->captures.reserve(impl_->captureSource, std::move(directory), toClipboard,
                                               impl_->generation);
        if (work.capture) {
            impl_->commands.push_back(std::move(work));
            SetEvent(impl_->wake.get());
            return true;
        }
    }
    impl_->captureNoticeLocked(error.empty() ? L"Capture busy. Try again in a moment." : std::move(error));
    return false;
}
void Engine::open(std::wstring path, bool selectedShare) {
    Work work{Action::Open, std::move(path)};
    work.networkShare = selectedShare;
    impl_->queue(std::move(work));
}
void Engine::openDirectUrl(std::wstring url, bool earlyPlayback) {
    const bool live = validRtmpUrl(url);
    if (!live && !validDirectUrl(url))
        return;
    if (live) {
        // URI schemes are case-insensitive but the runtime's protocol lookup expects lowercase.
        const auto colon = url.find(L':');
        url.replace(0, colon, colon == 4 ? L"rtmp" : L"rtmps");
    }
    Work open{live ? Action::OpenLive : Action::OpenUrl, std::move(url)};
    open.earlyPlayback = earlyPlayback;
    impl_->queue(std::move(open));
}
void Engine::camera(std::wstring selector, std::wstring label) {
    impl_->queue({Action::Camera, std::move(selector), 0, DecodePolicy::Auto, std::move(label)});
}
void Engine::stop() { impl_->queue({Action::Stop}); }
void Engine::togglePause() { impl_->queue({Action::Pause}); }
void Engine::toggleFileRepeat() { impl_->queue({Action::RepeatFile}); }
void Engine::setPaused(bool p) { impl_->queue({Action::SetPause, {}, p ? 1.0 : 0.0}); }
void Engine::seekHistory(bool redo) { impl_->queue({Action::History, {}, redo ? 1.0 : 0.0}); }
void Engine::seek(double s, uint64_t gesture) {
    if (std::isfinite(s)) {
        Work w{Action::Seek, {}, s};
        w.seekGesture = gesture;
        impl_->queue(std::move(w));
    }
}
void Engine::seekBy(double seconds) {
    if (std::isfinite(seconds)) {
        Work work{Action::Seek, {}, seconds};
        work.relativeSeek = true;
        impl_->queue(std::move(work));
    }
}
void Engine::frameStep(bool f) { impl_->queue({Action::Frame, {}, f ? 1.0 : 0.0}); }
void Engine::range(RangeCommand command) {
    Work w{Action::Range};
    w.range = command;
    impl_->queue(std::move(w));
}
void Engine::changeRate(RateCommand command) {
    Work w{Action::Rate};
    w.rate = command;
    impl_->queue(std::move(w));
}
void Engine::setPositionInterest(bool interested) {
    std::lock_guard lock(impl_->mutex);
    if (impl_->positionInterest == interested)
        return;
    impl_->positionInterest = interested;
    if (interested)
        impl_->notifyLocked(); // Deliver the freshest position as soon as it becomes visible.
}
void Engine::setVolume(double v) {
    if (std::isfinite(v))
        impl_->queue({Action::Volume, {}, std::clamp(v, 0.0, 100.0)});
}
void Engine::changeVolume(double points) {
    if (std::isfinite(points)) {
        Work w{Action::Volume, {}, points};
        w.relativeVolume = true;
        impl_->queue(std::move(w));
    }
}
void Engine::toggleMute() { impl_->queue({Action::Mute}); }
void Engine::subtitle(SubtitleAction action, std::wstring text, int track) {
    Work w{Action::Subtitle, std::move(text), static_cast<double>(track)};
    w.subtitle = action;
    impl_->queue(std::move(w));
}
void Engine::audio(AudioAction action, int track) {
    Work w{Action::Audio, {}, static_cast<double>(track)};
    w.audio = action;
    impl_->queue(std::move(w));
}
void Engine::setPolicy(DecodePolicy p) { impl_->queue({Action::Policy, {}, 0, p}); }
void Engine::setAudioOutput(AudioOutputSettings settings) {
    std::lock_guard lock(impl_->mutex);
    if (impl_->closing || impl_->desiredAudio == settings)
        return;
    impl_->desiredAudio = settings;
    impl_->notifyLocked();
}
void Engine::setSubtitleLanguage(std::wstring language) {
    std::lock_guard lock(impl_->mutex);
    impl_->subtitleLanguage = subtitles::normalizeLanguage(language);
}
void Engine::reopenCurrent() {
    Work w{Action::Open};
    {
        std::lock_guard lock(impl_->mutex);
        const auto &s = impl_->snapshot;
        if (impl_->closing || impl_->openedPath.empty() || !s.loaded || s.loading || s.camera || s.remote)
            return;
        w.text = impl_->openedPath;
        w.networkShare = s.networkShare;
        w.startAt = s.seekable && std::isfinite(s.position) && s.position > 0 ? s.position : 0.0;
        w.startPaused = s.paused;
    }
    impl_->queue(std::move(w));
}
void Engine::setViewTransform(ViewTransform view) {
    if (!std::isfinite(view.zoom) || !std::isfinite(view.panX) || !std::isfinite(view.panY))
        return;
    Work w{Action::View};
    w.view = !view.nativeSize && view.zoom <= 0
                 ? ViewTransform{}
                 : ViewTransform{std::min(view.zoom, maxViewZoom), std::clamp(view.panX, -0.5, 0.5),
                                 std::clamp(view.panY, -0.5, 0.5), view.nativeSize};
    impl_->queue(std::move(w));
}

} // namespace lp
