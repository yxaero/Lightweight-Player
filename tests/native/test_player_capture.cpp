#include "player/capture.hpp"
#include <ole2.h>
#include <wrl/client.h>

#include <array>
#include <chrono>
#include <condition_variable>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <vector>

namespace fs = std::filesystem;
// A generated 2x2 RGB PNG, top row red/green, bottom row blue/yellow.
constexpr BYTE png[]{137, 80,  78, 71,  13,  10,  26,  10, 0,  0,   0,   13, 73,  72,  68,  82,
                     0,   0,   0,  2,   0,   0,   0,   2,  8,  2,   0,   0,  0,   253, 212, 154,
                     115, 0,   0,  0,   20,  73,  68,  65, 84, 24,  87,  99, 248, 207, 192, 192,
                     0,   194, 12, 255, 255, 255, 103, 0,  0,  30,  239, 4,  252, 241, 34,  235,
                     190, 0,   0,  0,   0,   73,  69,  78, 68, 174, 66,  96, 130};

struct Runner {
    std::vector<std::wstring> notices;
    std::mutex mutex;
    std::condition_variable wake;
    lp::FrameCaptures captures{[this](uint64_t, std::wstring message) {
        std::lock_guard lock(mutex);
        notices.push_back(std::move(message));
        wake.notify_one();
    }};
    bool wait(size_t count, std::wstring_view message) {
        std::unique_lock lock(mutex);
        if (!wake.wait_for(lock, std::chrono::seconds(20), [&] { return notices.size() >= count; }))
            return false;
        if (!notices[count - 1].starts_with(message)) {
            std::wcerr << L"Unexpected notice: " << notices[count - 1] << L'\n';
            return false;
        }
        return true;
    }
    bool write(const lp::FrameRequest &request, bool success = true) {
        if (!request)
            return false;
        auto name = captures.prepare(request, GetCurrentProcessId(), 2, 2);
        HANDLE pipe = CreateFileW(name.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (pipe == INVALID_HANDLE_VALUE)
            return false;
        DWORD written{};
        bool ok = WriteFile(pipe, png, sizeof(png), &written, nullptr) && written == sizeof(png);
        CloseHandle(pipe);
        captures.reply(captures.id(request), success);
        return ok;
    }
};

bool confirmIsolatedStation(const std::wstring &name) {
    if (!name.starts_with(L"LP-FrameCapture-Test-"))
        return false;
    HWINSTA station = GetProcessWindowStation();
    USEROBJECTFLAGS flags{};
    wchar_t actual[160]{};
    return GetUserObjectInformationW(station, UOI_FLAGS, &flags, sizeof(flags), nullptr) &&
           !(flags.dwFlags & WSF_VISIBLE) &&
           GetUserObjectInformationW(station, UOI_NAME, actual, sizeof(actual), nullptr) && name == actual;
}

bool checkPixels(HANDLE memory) {
    auto *dib = memory ? static_cast<BITMAPV5HEADER *>(GlobalLock(memory)) : nullptr;
    bool ok = dib && GlobalSize(memory) >= sizeof(*dib) + 16 && dib->bV5Size == sizeof(*dib) &&
              dib->bV5Width == 2 && dib->bV5Height == -2 && dib->bV5CSType == LCS_sRGB;
    if (ok) {
        const auto *bgra = reinterpret_cast<const DWORD *>(dib + 1);
        constexpr DWORD expected[]{0xff0000, 0x00ff00, 0x0000ff, 0xffff00};
        for (size_t i = 0; i < 4; ++i)
            ok &= (bgra[i] & 0xffffffu) == expected[i];
    }
    if (dib)
        GlobalUnlock(memory);
    return ok;
}
bool readClipboard(const std::wstring &station) {
    if (!confirmIsolatedStation(station) || !OpenClipboard(nullptr))
        return false;
    bool ok = checkPixels(GetClipboardData(CF_DIBV5));
    CloseClipboard();
    return ok;
}
bool checkDataObject(std::span<const BYTE> data) {
    Microsoft::WRL::ComPtr<IDataObject> bitmap;
    if (FAILED(lp::frameDataObject(data, 2, 2, &bitmap)))
        return false;
    FORMATETC format{CF_DIBV5, nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL};
    STGMEDIUM medium{};
    if (FAILED(bitmap->GetData(&format, &medium)))
        return false;
    bool good = medium.tymed == TYMED_HGLOBAL && checkPixels(medium.hGlobal);
    ReleaseStgMedium(&medium);
    return good;
}
fs::path firstCandidate(const fs::path &directory) {
    SYSTEMTIME time{};
    GetLocalTime(&time);
    wchar_t name[80]{};
    swprintf_s(name, L"generated_%04u%02u%02u-%02u%02u%02u_1.png", time.wYear, time.wMonth, time.wDay,
               time.wHour, time.wMinute, time.wSecond);
    return directory / name;
}

int clipboardTest() {
    const auto name = L"LP-FrameCapture-Test-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                      std::to_wstring(GetTickCount64());
    HWINSTA station = CreateWindowStationW(name.c_str(), 0, WINSTA_ALL_ACCESS, nullptr);
    if (!station) {
        std::cerr << "CreateWindowStation unavailable (" << GetLastError() << ")\n";
        return 77;
    }
    if (!SetProcessWindowStation(station) || !confirmIsolatedStation(name)) {
        std::cerr << "Could not attach to isolated station (" << GetLastError() << ")\n";
        return 77;
    }
    HDESK desk = CreateDesktopW(L"test", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desk || !SetThreadDesktop(desk)) {
        std::cerr << "Isolated desktop unavailable (" << GetLastError() << ")\n";
        return 77;
    }
    HWND window = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    if (!window || !OpenClipboard(window)) {
        std::cerr << "Isolated clipboard unavailable (" << GetLastError() << ")\n";
        return 77;
    }
    HGLOBAL sentinel = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(L"generated"));
    auto *ptr = sentinel ? GlobalLock(sentinel) : nullptr;
    if (!ptr) {
        CloseClipboard();
        return 1;
    }
    memcpy(ptr, L"generated", sizeof(L"generated"));
    GlobalUnlock(sentinel);
    bool seeded = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, sentinel);
    CloseClipboard();
    if (!seeded)
        return 1;
    const auto seedSequence = GetClipboardSequenceNumber();
    Runner runner;
    if (!runner.write(runner.captures.reserve({}, {}, true), false) ||
        !runner.wait(1, L"Could not capture") || GetClipboardSequenceNumber() != seedSequence)
        return 1;
    // A real file save also leaves the seeded clipboard intact.
    const auto temp = fs::temp_directory_path() / name;
    if (!fs::create_directory(temp))
        return 1;
    if (!runner.write(runner.captures.reserve(L"generated", temp, false)) ||
        !runner.wait(2, L"Frame saved") || GetClipboardSequenceNumber() != seedSequence)
        return 1;
    for (auto &entry : fs::directory_iterator(temp))
        fs::remove(entry.path());
    // Pass the directory explicitly and verify copy never materializes an image there.
    if (!runner.write(runner.captures.reserve({}, temp, true)) || !runner.wait(3, L"Frame copied") ||
        !fs::is_empty(temp))
        return 1;
    fs::remove(temp);
    wchar_t exe[32768]{};
    if (!GetModuleFileNameW(nullptr, exe, 32768))
        return 1;
    std::wstring args = L"\"" + std::wstring(exe) + L"\" --reader " + name;
    std::wstring desktop = name + L"\\test";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.lpDesktop = desktop.data();
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(exe, args.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                        &startup, &child))
        return 1;
    CloseHandle(child.hThread);
    DWORD status = 1;
    if (WaitForSingleObject(child.hProcess, 10000) == WAIT_OBJECT_0)
        GetExitCodeProcess(child.hProcess, &status);
    else
        TerminateProcess(child.hProcess, 1);
    CloseHandle(child.hProcess);
    return status == 0 ? 0 : 1;
}

int wmain(int argc, wchar_t **argv) {
    if (argc == 3 && std::wstring_view(argv[1]) == L"--reader")
        return readClipboard(argv[2]) ? 0 : 1;
    if (argc == 2 && std::wstring_view(argv[1]) == L"--clipboard")
        return clipboardTest();
    if (argc != 1)
        return 1;
    if (FAILED(OleInitialize(nullptr)))
        return 1;
    const auto dest =
        fs::temp_directory_path() / (L"lp-frame-test-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                     std::to_wstring(GetTickCount64()));
    if (!fs::create_directory(dest))
        return 1;
    Runner runner;
    auto reserve = [&] { return runner.captures.reserve(L"generated", dest, false); };
    auto one = reserve(), two = reserve(), three = reserve();
    if (!one || !two || !three || reserve())
        return 1;
    runner.captures.cancel();
    if (!runner.wait(3, L"Frame capture canceled") || !fs::is_empty(dest))
        return 1;
    if (!runner.write(reserve(), false) || !runner.wait(4, L"Could not capture") || !fs::is_empty(dest))
        return 1;
    if (!runner.write(runner.captures.reserve(L"generated", dest / L"missing", false)) ||
        !runner.wait(5, L"Choose a writable") || !fs::is_empty(dest))
        return 1;
    auto first = firstCandidate(dest);
    one = reserve();
    auto last = firstCandidate(dest);
    std::ofstream(first, std::ios::binary) << "existing file";
    if (last != first)
        std::ofstream(last, std::ios::binary) << "existing file";
    two = reserve();
    three = reserve();
    if (!runner.write(one) || !runner.write(two) || !runner.write(three) || !runner.wait(8, L"Frame saved"))
        return 1;
    size_t files = 0;
    for (auto &entry : fs::directory_iterator(dest)) {
        const auto &path = entry.path();
        if (path.extension() != L".png" || !path.stem().native().starts_with(L"generated_"))
            return 1;
        std::ifstream file(path, std::ios::binary);
        std::vector<BYTE> data{std::istreambuf_iterator<char>(file), {}};
        if (path == first || path == last) {
            if (std::string(data.begin(), data.end()) != "existing file")
                return 1;
            file.close();
            fs::remove(path);
            continue;
        }
        if (data.size() != sizeof(png) + 13 || memcmp(data.data(), png, 33) ||
            memcmp(data.data() + 37, "sRGB", 4) || memcmp(data.data() + 46, png + 33, sizeof(png) - 33) ||
            !checkDataObject(data))
            return 1;
        ++files;
        file.close();
        fs::remove(path);
    }
    fs::remove(dest);
    OleUninitialize();
    return files == 3 ? 0 : 1;
}
