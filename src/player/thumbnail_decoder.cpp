#include "thumbnail_decoder.hpp"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <filesystem>
#include <initializer_list>
#include <string_view>
#include <utility>

namespace lp {
// Shared with the playback engine. Holds the same verified file across helper launches.
std::shared_ptr<void> lockThumbnailRuntime(std::wstring &path);

namespace {
using namespace std::string_view_literals;
namespace fs = std::filesystem;
constexpr unsigned boxWidth = 256, boxHeight = 144;
constexpr size_t logLimit = 32 * 1024;
constexpr auto timeoutMs = 2500;

struct Close {
    void operator()(HANDLE h) const { CloseHandle(h); }
};
using Handle = std::unique_ptr<void, Close>;
Handle handle(HANDLE h) { return Handle(h == INVALID_HANDLE_VALUE ? nullptr : h); }

// Pin each local ancestor and the read-only source while mpv opens it by name. In particular a
// junction, cloud placeholder or moving directory cannot redirect a hover to a different location.
//
// Windows only applies share-mode checks to opens that request read, write, execute or delete
// access. A FILE_READ_ATTRIBUTES-only handle therefore does not prevent a rename of the pinned
// item itself (verified on NTFS: the rename succeeds). Directories are held with FILE_TRAVERSE and
// files with FILE_READ_DATA so that omitting FILE_SHARE_DELETE actually blocks rename and delete.
// Readers that share read and write access are unaffected. If the stronger access is denied by an
// unusual ACL, the previous attribute-only pin is used so behaviour does not regress.
HANDLE openPin(const wchar_t *path, bool directory) {
    const DWORD share = FILE_SHARE_READ | FILE_SHARE_WRITE;
    const DWORD flags = FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_NO_RECALL;
    const DWORD strong = FILE_READ_ATTRIBUTES | SYNCHRONIZE | (directory ? FILE_TRAVERSE : FILE_READ_DATA);
    HANDLE h = CreateFileW(path, strong, share, nullptr, OPEN_EXISTING, flags, nullptr);
    // Fall back to the previous attribute-only pin when access is denied or an existing handle conflicts.
    if (h == INVALID_HANDLE_VALUE &&
        (GetLastError() == ERROR_ACCESS_DENIED || GetLastError() == ERROR_SHARING_VIOLATION))
        h = CreateFileW(path, FILE_READ_ATTRIBUTES, directory ? share : FILE_SHARE_READ, nullptr,
                        OPEN_EXISTING, flags, nullptr);
    return h;
}
bool pinLocal(std::wstring &name, std::vector<Handle> &locks, const std::function<bool()> &cancelled) {
    if (name.starts_with(L"\\\\?\\"))
        name.erase(0, 4);
    std::replace(name.begin(), name.end(), L'/', L'\\');
    if (name.size() < 4 || name.size() > 32767 ||
        !((name[0] >= L'A' && name[0] <= L'Z') || (name[0] >= L'a' && name[0] <= L'z')) || name[1] != L':' ||
        name[2] != L'\\' || name.find(L':', 2) != name.npos || name.find(L'\0') != name.npos ||
        name.find(L'"') != name.npos)
        return false;
    const auto path = fs::path(name).lexically_normal();
    auto current = path.root_path();
    const auto drive = GetDriveTypeW(current.c_str());
    if (drive != DRIVE_FIXED && drive != DRIVE_REMOVABLE && drive != DRIVE_CDROM && drive != DRIVE_RAMDISK)
        return false;
    const auto hold = [&](bool directory) {
        auto file = handle(openPin(current.c_str(), directory));
        BY_HANDLE_FILE_INFORMATION info{};
        constexpr DWORD reject = FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DEVICE |
                                 FILE_ATTRIBUTE_OFFLINE | FILE_ATTRIBUTE_RECALL_ON_OPEN |
                                 FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS;
        if (!file || GetFileType(file.get()) != FILE_TYPE_DISK ||
            !GetFileInformationByHandle(file.get(), &info) || (info.dwFileAttributes & reject) ||
            bool(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != directory)
            return false;
        locks.emplace_back(std::move(file));
        return true;
    };
    if (current == path || !hold(true))
        return false;
    for (const auto &part : path.relative_path()) {
        current /= part;
        if (locks.size() >= 256 || cancelled() || !hold(current != path))
            return false;
    }
    name = path.native();
    return true;
}

// The helper writes to an ordinary synchronous, inheritable pipe client. The player reads the
// server end with overlapped I/O, so the worker can sleep on {process, data, cancel} instead of
// polling every few milliseconds. The buffer stays small (32 KiB): a frame exceeds it, so an
// unread pipe still stalls the helper exactly as before and the timeout path remains exercised.
struct Pipe {
    Handle read, write, event;
    OVERLAPPED op{};
    std::array<uint8_t, 8192> block{};
    bool pending = false, closed = false;
    Pipe() = default;
    Pipe(const Pipe &) = delete;
    Pipe &operator=(const Pipe &) = delete;
    ~Pipe() { stop(); }
    void stop() {
        if (pending) {
            DWORD got{};
            CancelIoEx(read.get(), &op);
            GetOverlappedResult(read.get(), &op, &got, TRUE);
            pending = false;
        }
    }
    bool open(SECURITY_ATTRIBUTES &inherit) {
        static std::atomic<unsigned> serial{};
        const auto name = L"\\\\.\\pipe\\LightweightPlayer-Thumb-" + std::to_wstring(GetCurrentProcessId()) +
                          L"-" + std::to_wstring(GetTickCount64()) + L"-" + std::to_wstring(++serial);
        read = handle(CreateNamedPipeW(
            name.c_str(), PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS, 1, 0, 32768, 0,
            nullptr));
        event = handle(CreateEventW(nullptr, TRUE, FALSE, nullptr));
        if (!read || !event)
            return false;
        // Only one instance exists. Connecting the client here closes the window for any other opener.
        write = handle(CreateFileW(name.c_str(), GENERIC_WRITE, 0, &inherit, OPEN_EXISTING, 0, nullptr));
        if (!write)
            return false;
        op = {};
        op.hEvent = event.get();
        if (ConnectNamedPipe(read.get(), &op))
            return true;
        const auto error = GetLastError();
        if (error == ERROR_PIPE_CONNECTED)
            return true;
        if (error != ERROR_IO_PENDING)
            return false;
        DWORD ignored{};
        return GetOverlappedResult(read.get(), &op, &ignored, TRUE) != FALSE;
    }
    // Appends completed data and keeps one read outstanding. Returns false on overflow or I/O failure.
    bool pump(std::vector<uint8_t> &bytes, size_t limit, bool &ioFailure) {
        DWORD got{};
        const auto append = [&] {
            if (got > limit - bytes.size())
                return false;
            bytes.insert(bytes.end(), block.begin(), block.begin() + got);
            return true;
        };
        if (pending) {
            if (!GetOverlappedResult(read.get(), &op, &got, FALSE)) {
                const auto error = GetLastError();
                if (error == ERROR_IO_INCOMPLETE)
                    return true;
                pending = false;
                if (error == ERROR_BROKEN_PIPE) {
                    closed = true;
                    return true;
                }
                ioFailure = true;
                return false;
            }
            pending = false;
            if (!append())
                return false;
        }
        while (!closed) {
            op = {};
            op.hEvent = event.get();
            if (ReadFile(read.get(), block.data(), static_cast<DWORD>(block.size()), &got, &op)) {
                if (!append())
                    return false;
                continue;
            }
            const auto error = GetLastError();
            if (error == ERROR_IO_PENDING) {
                pending = true;
                return true;
            }
            if (error == ERROR_BROKEN_PIPE) {
                closed = true;
                return true;
            }
            ioFailure = true;
            return false;
        }
        return true;
    }
};

// Waits for any handle or the deadline. Without a cancel event, wakes at least every 25 ms so a
// polled cancellation callback stays responsive. Returns the signaled handle or nullptr on timeout.
HANDLE waitAny(std::initializer_list<HANDLE> candidates, ULONGLONG deadline, bool polled, bool &failed) {
    std::array<HANDLE, 4> handles{};
    DWORD count = 0;
    for (auto h : candidates)
        if (h && count < handles.size())
            handles[count++] = h;
    const auto now = GetTickCount64();
    DWORD timeout =
        now >= deadline ? 0 : static_cast<DWORD>(std::min<ULONGLONG>(deadline - now, INFINITE - 1));
    if (polled)
        timeout = std::min<DWORD>(timeout, 25);
    if (!count) {
        Sleep(timeout);
        return nullptr;
    }
    const auto result = WaitForMultipleObjects(count, handles.data(), FALSE, timeout);
    if (result == WAIT_FAILED)
        failed = true;
    return result < WAIT_OBJECT_0 + count ? handles[result - WAIT_OBJECT_0] : nullptr;
}

struct Child {
    Handle job;
    std::shared_ptr<void> process;
    Pipe frame, description;
    bool launch(const std::wstring &exe, std::wstring &args) {
        job = handle(CreateJobObjectW(nullptr, nullptr));
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE |
                                                  JOB_OBJECT_LIMIT_ACTIVE_PROCESS |
                                                  JOB_OBJECT_LIMIT_PROCESS_MEMORY;
        limits.BasicLimitInformation.ActiveProcessLimit = 1;
        limits.ProcessMemoryLimit = 768u * 1024u * 1024u;
        if (!job ||
            !SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits)))
            return false;
        SECURITY_ATTRIBUTES inherit{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
        auto input = handle(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &inherit,
                                        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
        if (!input || !frame.open(inherit) || !description.open(inherit))
            return false;
        SIZE_T length{};
        InitializeProcThreadAttributeList(nullptr, 2, 0, &length);
        std::vector<uint8_t> storage(length);
        STARTUPINFOEXW si{};
        si.StartupInfo.cb = sizeof(si);
        si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
        si.StartupInfo.hStdInput = input.get();
        si.StartupInfo.hStdOutput = frame.write.get();
        si.StartupInfo.hStdError = description.write.get();
        si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
        if (!length || !InitializeProcThreadAttributeList(si.lpAttributeList, 2, 0, &length))
            return false;
        HANDLE inherited[]{input.get(), frame.write.get(), description.write.get()};
        HANDLE jobList[]{job.get()};
        PROCESS_INFORMATION pi{};
        // Windows places the helper in the kill-on-close job before it can run, including
        // when the player exits while this worker is still inside CreateProcessW.
        const bool ok =
            UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, inherited,
                                      sizeof(inherited), nullptr, nullptr) &&
            UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, jobList,
                                      sizeof(jobList), nullptr, nullptr) &&
            CreateProcessW(exe.c_str(), args.data(), nullptr, nullptr, TRUE,
                           BELOW_NORMAL_PRIORITY_CLASS | CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT,
                           nullptr, fs::path(exe).parent_path().c_str(), &si.StartupInfo, &pi);
        DeleteProcThreadAttributeList(si.lpAttributeList);
        if (!ok)
            return false;
        process = std::shared_ptr<void>(pi.hProcess, Close{});
        CloseHandle(pi.hThread);
        frame.write.reset();
        description.write.reset();
        return true;
    }
};

std::string_view gammaName(double gamma) {
    constexpr std::array values{0.0, 1.8, 2.0, 2.2, 2.4, 2.6, 2.8};
    constexpr std::array names{"srgb"sv,     "gamma1.8"sv, "gamma2.0"sv, "gamma2.2"sv,
                               "gamma2.4"sv, "gamma2.6"sv, "gamma2.8"sv};
    for (size_t i = 0; i < values.size(); ++i)
        if (gamma == values[i])
            return names[i];
    return {};
}

// The pinned decoder reports its decoded format before user filtering, then the effective input
// to the filter chain. Require both observations, including every format change during pre-roll.
bool compatibleSource(const std::vector<uint8_t> &log, int track, unsigned width, unsigned height,
                      double gamma) {
    const auto dimensions = std::to_string(width) + "x" + std::to_string(height);
    const auto transfer = std::string("/bt.709/") + std::string(gammaName(gamma)) + "/";
    const auto crop = "crop=" + dimensions + "+0+0";
    const auto requestedTrack = "--vid=" + std::to_string(track) + " ";
    bool selected = false, decoded = false, filtered = false;
    std::string_view lines(reinterpret_cast<const char *>(log.data()), log.size());
    while (!lines.empty()) {
        const auto end = lines.find('\n');
        auto line = lines.substr(0, end);
        lines = end == lines.npos ? std::string_view{} : lines.substr(end + 1);
        // mpv falls back to the default video for a missing --vid. Only the filled circle
        // denotes the runtime's actual selection. Reject contradictory or ambiguous reports.
        constexpr auto activeVideo = "\xe2\x97\x8f Video "sv;
        if (line.starts_with(activeVideo)) {
            line.remove_prefix(activeVideo.size());
            const auto first = line.find_first_not_of(' ');
            if (selected || first == line.npos || !line.substr(first).starts_with(requestedTrack))
                return false;
            selected = true;
            continue;
        }
        constexpr auto vd = "[vd] Decoder format: "sv, vf = "[vf] [in] "sv;
        if (line.starts_with(vd)) {
            decoded = true;
            line.remove_prefix(vd.size());
        } else if (line.starts_with(vf)) {
            filtered = true;
            line.remove_prefix(vf.size());
        } else
            continue;
        std::string_view signal = transfer;
        auto color = line.find(signal);
        if (color == line.npos && gamma == 2.4) {
            signal = "/bt.709/bt.1886/";
            color = line.find(signal);
        }
        if (color == line.npos)
            return false;
        const auto matrix = line.substr(0, color);
        const auto range = line.substr(color + signal.size());
        if ((!matrix.ends_with(" bt.709") && !matrix.ends_with(" bt.601") && !matrix.ends_with(" rgb")) ||
            (!range.starts_with("limited/") && !range.starts_with("full/")) ||
            !line.starts_with(dimensions + " ") || line.find("rot") != line.npos ||
            (line.find("crop=") != line.npos && line.find(crop + " ") == line.npos &&
             !line.ends_with(crop + "\r") && !line.ends_with(crop)))
            return false;
        line.remove_prefix(dimensions.size() + 1);
        if (line.starts_with('[') && !line.starts_with("[0:1] ") && !line.starts_with("[1:1] "))
            return false;
    }
    return selected && decoded && filtered;
}

void convertToSrgb(std::vector<uint8_t> &bytes, double gamma) {
    if (gamma == 0)
        return;
    std::array<uint8_t, 256> table{};
    for (size_t i = 0; i < table.size(); ++i) {
        const double linear = std::pow(i / 255.0, gamma);
        const double encoded =
            linear <= 0.0031308 ? 12.92 * linear : 1.055 * std::pow(linear, 1.0 / 2.4) - 0.055;
        table[i] = static_cast<uint8_t>(std::lround(255 * encoded));
    }
    for (size_t i = 0; i < bytes.size(); i += 4)
        for (size_t c = i; c < i + 3; ++c)
            bytes[c] = table[bytes[c]];
}
} // namespace

std::optional<ThumbnailPixels> ThumbnailDecoder::decode(const std::wstring &path, double seconds,
                                                        int videoTrack, unsigned sourceWidth,
                                                        unsigned sourceHeight, double sourceGamma,
                                                        const std::function<bool()> &cancelled,
                                                        void *cancelEvent) {
    retryable_ = false;
    const auto cancelHandle = static_cast<HANDLE>(cancelEvent);
    const bool polled = cancelHandle == nullptr;
    if (!std::isfinite(seconds) || seconds < 0 || seconds > 2147483647 || videoTrack <= 0 || !sourceWidth ||
        !sourceHeight || sourceWidth > 8192 || sourceHeight > 8192 ||
        uint64_t{sourceWidth} * sourceHeight > 9437184 || gammaName(sourceGamma).empty() || cancelled())
        return {};
    if (!runtimeLock_)
        runtimeLock_ = lockThumbnailRuntime(runtimePath_);
    if (!runtimeLock_) {
        retryable_ = !cancelled();
        return {};
    }
    std::wstring local = path;
    std::vector<Handle> locks;
    if (!pinLocal(local, locks, cancelled) || cancelled())
        return {};
    const double scale = std::min({1.0, double(boxWidth) / sourceWidth, double(boxHeight) / sourceHeight});
    ThumbnailPixels result{std::max(1u, static_cast<unsigned>(std::lround(sourceWidth * scale))),
                           std::max(1u, static_cast<unsigned>(std::lround(sourceHeight * scale))),
                           {}};
    const auto ms = static_cast<uint64_t>(std::llround(seconds * 1000.0));
    const auto timestamp = std::to_wstring(ms / 1000) + L"." + std::to_wstring(1000 + ms % 1000).substr(1);
    std::wstring args =
        L"\"" + runtimePath_ +
        L"\" --no-config --load-scripts=no --load-auto-profiles=no --ytdl=no --load-console=no"
        L" --load-stats-overlay=no --load-select=no --load-positioning=no --osc=no --osd-level=0"
        L" --autoload-files=no --sub-auto=no --audio-file-auto=no --cover-art-auto=no --access-references=no"
        L" --ordered-chapters=no --load-unsafe-playlists=no --demuxer=lavf "
        L"--demuxer-lavf-o=protocol_whitelist=none"
        L" --resume-playback=no --save-position-on-quit=no --input-terminal=no --input-default-bindings=no"
        L" --input-media-keys=no --hwdec=no --vd-lavc-threads=1 --no-audio --no-sub --audio-display=no"
        L" --cache=no --demuxer-max-bytes=4MiB --demuxer-max-back-bytes=0 --demuxer-readahead-secs=0"
        L" --terminal=yes --term-osd=no --msg-color=no --msg-module=no --display-tags= "
        L"--msg-level=all=no,cplayer=info,vd=v,vf=v"
        L" --o=- --of=rawvideo --ovc=rawvideo --hr-seek=yes --hr-seek-framedrop=yes --frames=1 --start=" +
        timestamp + L" --vid=" + std::to_wstring(videoTrack) + L" --vf=lavfi=[scale=" +
        std::to_wstring(result.width) + L":" + std::to_wstring(result.height) +
        L":flags=bilinear,setsar=1,format=bgra] -- \"" + local + L"\"";
    // Job termination may finish after a canceled request returns. Share the next request's
    // budget between retiring that one process and decoding; keep the UI and main decoder free.
    const auto retireStart = GetTickCount64();
    while (previousProcess_) {
        if (cancelled())
            return {};
        if (WaitForSingleObject(previousProcess_.get(), 0) == WAIT_OBJECT_0) {
            previousProcess_.reset();
            break;
        }
        bool failed = false;
        waitAny({previousProcess_.get(), cancelHandle}, retireStart + timeoutMs, polled, failed);
        if (failed || (GetTickCount64() - retireStart >= timeoutMs &&
                       WaitForSingleObject(previousProcess_.get(), 0) != WAIT_OBJECT_0)) {
            retryable_ = true;
            return {};
        }
    }
    const auto retireMs = std::min<ULONGLONG>(GetTickCount64() - retireStart, timeoutMs);
    Child child;
    if (!child.launch(runtimePath_, args)) {
        previousProcess_ = std::move(child.process);
        retryable_ = !cancelled();
        return {};
    }
    previousProcess_ = child.process;
    // Creation of a fresh verified image can itself take seconds on Windows. Keep the actual
    // frame-I/O window available after CreateProcess returns, including on the first hover.
    const auto deadline = GetTickCount64() + timeoutMs - retireMs;
    const size_t expected = result.width * result.height * 4;
    result.bgra.reserve(expected);
    std::vector<uint8_t> log;
    const auto drain = [&] {
        return child.frame.pump(result.bgra, expected, retryable_) &&
               child.description.pump(log, logLimit, retryable_);
    };
    bool exited = false;
    for (;;) {
        if (cancelled())
            break;
        if (GetTickCount64() >= deadline) {
            retryable_ = true;
            break;
        }
        if (!drain())
            break;
        if (!exited)
            exited = WaitForSingleObject(child.process.get(), 0) == WAIT_OBJECT_0;
        // After exit, finish reading until both pipes report end of data. The writer handles close
        // with the process, so the remaining reads complete promptly.
        if (exited && child.frame.closed && child.description.closed) {
            DWORD code{};
            if (!GetExitCodeProcess(child.process.get(), &code)) {
                retryable_ = true;
                break;
            }
            if (code == 0 && result.bgra.size() == expected && !log.empty() &&
                compatibleSource(log, videoTrack, sourceWidth, sourceHeight, sourceGamma) && !cancelled()) {
                convertToSrgb(result.bgra, sourceGamma);
                return result;
            }
            break;
        }
        bool failed = false;
        waitAny({exited ? nullptr : child.process.get(),
                 child.frame.pending ? child.frame.event.get() : nullptr,
                 child.description.pending ? child.description.event.get() : nullptr, cancelHandle},
                deadline, polled, failed);
        if (failed) {
            retryable_ = true;
            break;
        }
    }
    child.job.reset();
    WaitForSingleObject(child.process.get(), 300);
    if (cancelled())
        retryable_ = false;
    return {};
}
} // namespace lp
