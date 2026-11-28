#include "player/thumbnail_decoder.hpp"
#include <windows.h>

#include <tlhelp32.h>

#include <chrono>
#include <iostream>
#include <stdexcept>

namespace {
void check(bool condition, const char *message) {
    if (!condition)
        throw std::runtime_error(message);
}
using namespace std::chrono;
HANDLE runningHelper() {
    HANDLE processes = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (processes == INVALID_HANDLE_VALUE)
        return nullptr;
    PROCESSENTRY32W p{};
    p.dwSize = sizeof(p);
    HANDLE found{};
    for (BOOL more = Process32FirstW(processes, &p); more && !found; more = Process32NextW(processes, &p))
        if (p.th32ParentProcessID == GetCurrentProcessId() && _wcsicmp(p.szExeFile, L"mpv.exe") == 0)
            found = OpenProcess(SYNCHRONIZE, FALSE, p.th32ProcessID);
    CloseHandle(processes);
    return found;
}
void run(const std::wstring &sdr, const std::wstring &hdr, const std::wstring &untagged) {
    lp::ThumbnailDecoder decoder;
    const auto never = [] { return false; };
    const auto get = [&](const std::wstring &path, double seconds, int track = 1, unsigned width = 320) {
        const auto start = steady_clock::now();
        auto result = decoder.decode(path, seconds, track, width, 180, 2.4, never);
        std::cout << "request " << seconds << " track " << track << " width " << width << " result "
                  << (result ? "picture" : "unavailable") << " worker ms "
                  << duration_cast<milliseconds>(steady_clock::now() - start).count() << '\n';
        return result;
    };
    const auto color = [&](double seconds, int track, size_t channel) {
        const auto picture = get(sdr, seconds, track);
        check(picture && picture->width == 256 && picture->height == 144 &&
                  picture->bgra.size() == 256 * 144 * 4,
              "expected a bounded decoded picture");
        const auto i = (72 * 256 + 128) * 4;
        for (size_t c = 0; c < 3; ++c)
            check(c == channel ? picture->bgra[i + c] > 170 : picture->bgra[i + c] < 70,
                  "center pixel differs from the generated track and timeline region");
    };
    color(0.5, 1, 2); // red
    color(2.5, 1, 0); // blue
    color(2.5, 2, 1); // separate green video track
    check(!get(hdr, 0.5) && !decoder.retryable(), "PQ source must remain unavailable");
    check(!get(untagged, 0.5) && !decoder.retryable(),
          "uncertain source color must not use the display's inferred SDR transfer");
    check(!get(sdr, 0.5, 1, 318) && !decoder.retryable(), "observed dimensions must match selected source");
    check(!get(sdr, 0.5, 15) && !decoder.retryable(), "absent selected video track must fail");
    check(!get(L"\\\\remote.invalid\\test\\test.mkv", 0.5) && !decoder.retryable(),
          "remote source must fail");
    check(!decoder.decode(sdr, 1, 1, 320, 180, 2.4, [] { return true; }), "canceled request returned pixels");
    auto start = steady_clock::now();
    HANDLE interrupted{};
    check(!decoder.decode(sdr, 1, 1, 320, 180, 2.4,
                          [&] {
                              if (!interrupted)
                                  interrupted = runningHelper();
                              return interrupted != nullptr;
                          }) &&
              interrupted,
          "in-flight cancellation failed");
    check(WaitForSingleObject(interrupted, 500) == WAIT_OBJECT_0, "canceled helper remained alive");
    CloseHandle(interrupted);
    check(steady_clock::now() - start < seconds(2), "cancellation exceeded the teardown bound");
    check(!decoder.retryable(), "cancellation must not schedule a retry");
    // Withhold the output reader on the test worker for one real deadline. The frame
    // exceeds the pipe capacity, so the actual child is still waiting when the worker resumes.
    HANDLE stalled{};
    bool aliveAtTimeout = false;
    start = steady_clock::now();
    const auto timedOut = decoder.decode(sdr, 0.5, 1, 320, 180, 2.4, [&] {
        if (!stalled && (stalled = runningHelper())) {
            Sleep(2600);
            aliveAtTimeout = WaitForSingleObject(stalled, 0) == WAIT_TIMEOUT;
        }
        return false;
    });
    check(!timedOut && decoder.retryable() && aliveAtTimeout, "blocked pipe must report a retryable timeout");
    check(WaitForSingleObject(stalled, 500) == WAIT_OBJECT_0, "stalled helper survived its deadline");
    CloseHandle(stalled);
    check(steady_clock::now() - start < seconds(4), "worker did not return within the bounded timeout");
    std::cout << "Blocked real pipe timed out, child exited, and next request is eligible to retry.\n";
    color(0.5, 1, 2);
    check(!decoder.retryable(), "successful replacement kept the previous failure");
}
} // namespace

int wmain(int argc, wchar_t **argv) {
    if (argc != 4) {
        std::cerr << "Usage: test_player_thumbnail_decoder generated-sdr.mkv generated-pq.mkv untagged.mkv\n";
        return 2;
    }
    try {
        run(argv[1], argv[2], argv[3]);
        std::cout << "All thumbnail decoder checks passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
