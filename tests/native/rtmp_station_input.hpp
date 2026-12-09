#pragma once
// Exercise the production binary with the real clipboard on the non-visible desktop created by
// test_player_rtmp_clipboard.cpp. Observe its controls; pixel verification uses the desktop harness.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
#include <windows.h>

namespace private_input {
struct PlayerWindows {
    DWORD process{};
    HWND main{}, badge{}, edit{};

    static BOOL CALLBACK top(HWND window, LPARAM pointer) {
        auto &windows = *reinterpret_cast<PlayerWindows *>(pointer);
        DWORD pid{};
        GetWindowThreadProcessId(window, &pid);
        wchar_t cls[64]{};
        if (pid == windows.process && GetClassNameW(window, cls, 64) &&
            std::wstring_view(cls) == L"LightweightPlayerWindow")
            windows.main = window;
        return TRUE;
    }
    static BOOL CALLBACK child(HWND window, LPARAM pointer) {
        auto &windows = *reinterpret_cast<PlayerWindows *>(pointer);
        const int id = GetDlgCtrlID(window);
        if (id == 109)
            windows.badge = window;
        if (id == 2401) {
            if (GetWindowLongPtrW(GetParent(window), GWL_STYLE) & WS_VISIBLE)
                windows.edit = window;
        }
        return TRUE;
    }
    void refresh(HDESK desktop) {
        edit = nullptr;
        EnumDesktopWindows(desktop, top, reinterpret_cast<LPARAM>(this));
        if (main)
            EnumChildWindows(main, child, reinterpret_cast<LPARAM>(this));
    }
};

template <class Predicate> bool until(Predicate ready, unsigned timeout = 8000) {
    const auto start = GetTickCount64();
    do {
        if (ready())
            return true;
        Sleep(60);
    } while (GetTickCount64() - start < timeout);
    return false;
}

inline std::wstring caption(HWND window) {
    wchar_t buffer[512]{};
    DWORD_PTR result{};
    return window && SendMessageTimeoutW(window, WM_GETTEXT, std::size(buffer),
                                         reinterpret_cast<LPARAM>(buffer), SMTO_ABORTIFHUNG, 350, &result)
               ? buffer
               : L"";
}

template <class Predicate>
bool ctrlKey(HWND target, WPARAM key, Predicate observed, unsigned timeout = 8000) {
    const DWORD tid = GetWindowThreadProcessId(target, nullptr);
    if (!tid || !AttachThreadInput(GetCurrentThreadId(), tid, TRUE))
        return false;
    SetFocus(target);
    BYTE prior[256]{}, held[256]{};
    bool ok = GetKeyboardState(prior);
    if (ok) {
        std::copy(std::begin(prior), std::end(prior), held);
        held[VK_CONTROL] = held[VK_LCONTROL] = 0x80;
        ok = SetKeyboardState(held) && PostMessageW(target, WM_KEYDOWN, key, 1) && until(observed, timeout);
        PostMessageW(target, WM_KEYUP, key, 0xc0000001);
        SetKeyboardState(prior);
    }
    AttachThreadInput(GetCurrentThreadId(), tid, FALSE);
    return ok;
}

enum class Surface { Editor, Picture };

inline bool run(HDESK desktop, const wchar_t *station, const std::filesystem::path &exe,
                const std::wstring &address, Surface surface) {
    if (exe.filename() != L"Lightweight Player.exe" || !exe.is_absolute())
        return false;
    const auto directory = exe.parent_path();
    std::wstring desktopName = std::wstring(station) + L"\\RtmpClipboardTest";
    std::wstring command = L"\"" + exe.native() + L"\"";
    STARTUPINFOW info{};
    info.cb = sizeof(info);
    info.lpDesktop = desktopName.data();
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, directory.c_str(),
                        &info, &process))
        return false;
    PlayerWindows windows{process.dwProcessId};
    const bool ready = until([&] {
        windows.refresh(desktop);
        return windows.main && windows.badge;
    });
    bool passed = false;
    if (ready && surface == Surface::Editor && ctrlKey(windows.main, 'U', [&] {
            windows.refresh(desktop);
            return windows.edit != nullptr;
        })) {
        passed = ctrlKey(windows.edit, 'V', [&] { return caption(windows.edit) == address; }) &&
                 (GetWindowLongPtrW(GetParent(windows.edit), GWL_STYLE) & WS_VISIBLE) &&
                 caption(windows.badge).find(L"264") == std::wstring::npos;
        std::printf("Native editor received just the generated URL: %d\n", passed);
    }
    if (ready && surface == Surface::Picture) {
        passed = ctrlKey(
            windows.main, 'V', [&] { return caption(windows.badge).find(L"264") != std::wstring::npos; },
            15000);
        std::printf("Real clipboard Ctrl+V reached H.264 playback: %d\n", passed);
    }
    if (windows.main)
        PostMessageW(windows.main, WM_CLOSE, 0, 0);
    const bool exited = WaitForSingleObject(process.hProcess, 7000) == WAIT_OBJECT_0;
    if (!exited)
        TerminateProcess(process.hProcess, 2);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return passed && exited;
}
} // namespace private_input
