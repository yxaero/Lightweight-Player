// An unnamed, freshly created private station is usable by some standard user tokens. Never attach
// to a pre-existing station or touch the interactive clipboard.
#include "player/clipboard_address.hpp"
#include "rtmp_station_input.hpp"

#include <array>
#include <cstdio>
#include <cstring>
#include <string_view>

namespace {
bool nameOf(HWINSTA station, std::array<wchar_t, 256> &name) {
    DWORD bytes{};
    return GetUserObjectInformationW(station, UOI_NAME, name.data(), sizeof(name), &bytes) && name[0];
}

bool privateStation(HWINSTA station, const std::array<wchar_t, 256> &original) {
    USEROBJECTFLAGS flags{};
    DWORD bytes{};
    std::array<wchar_t, 256> name{};
    return GetUserObjectInformationW(station, UOI_FLAGS, &flags, sizeof(flags), &bytes) &&
           !(flags.dwFlags & WSF_VISIBLE) && nameOf(station, name) && _wcsicmp(name.data(), original.data());
}

bool seed(HWND owner, std::wstring_view text) {
    if (!OpenClipboard(owner))
        return false;
    const size_t size = sizeof(wchar_t) * (text.size() + 1);
    HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, size);
    auto target = data ? static_cast<wchar_t *>(GlobalLock(data)) : nullptr;
    bool ok = false;
    if (target) {
        std::memcpy(target, text.data(), text.size() * sizeof(wchar_t));
        GlobalUnlock(data);
        ok = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, data) != nullptr;
    }
    if (!ok && data)
        GlobalFree(data);
    CloseClipboard();
    return ok;
}
} // namespace

int main(int argc, char **argv) {
    const bool live = argc == 2 && std::string_view(argv[1]) == "--live";
    if (argc != 1 && !live)
        return 2;
    std::array<wchar_t, 256> original{};
    if (!nameOf(GetProcessWindowStation(), original))
        return 77;
    HWINSTA station = CreateWindowStationW(nullptr, CWF_CREATE_ONLY, WINSTA_ALL_ACCESS, nullptr);
    if (!station) {
        std::printf("Private station unavailable (Windows %lu)\n", GetLastError());
        return 77;
    }
    if (!privateStation(station, original) || !SetProcessWindowStation(station) ||
        !privateStation(GetProcessWindowStation(), original))
        return 77;
    const HDESK desktop = CreateDesktopW(L"RtmpClipboardTest", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    if (!desktop || !SetThreadDesktop(desktop))
        return 77;
    HWND owner = CreateWindowExW(0, L"STATIC", L"", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, nullptr, nullptr);
    if (!owner || !privateStation(GetProcessWindowStation(), original))
        return 77;
    constexpr std::wstring_view source = L"rtmp://127.0.0.1:1935/live/generated";
    if (!seed(owner, L" \t" + std::wstring(source) + L"\r\n"))
        return 77;
    const DWORD first = GetClipboardSequenceNumber();
    if (lp::ui::readClipboardAddress(first) != source)
        return 1;
    if (!seed(owner, L"rtmp://127.0.0.1/live/second"))
        return 1;
    if (lp::ui::readClipboardAddress(first) != L"")
        return 1;
    if (!seed(owner, L"rtmp://127.0.0.1/live/a\nrtmp://127.0.0.1/live/b") ||
        !lp::ui::readClipboardAddress(GetClipboardSequenceNumber()).empty())
        return 1;
    if (!seed(owner, std::wstring(65536, L'x')) ||
        !lp::ui::readClipboardAddress(GetClipboardSequenceNumber()).empty())
        return 1;
    if (live) {
        std::array<wchar_t, 32768> executable{};
        wchar_t port[8]{};
        const DWORD portSize = GetEnvironmentVariableW(L"LP_RTMP_TEST_PORT", port, std::size(port));
        const DWORD exeSize =
            GetEnvironmentVariableW(L"LP_RTMP_TEST_PLAYER", executable.data(), executable.size());
        if (!portSize || portSize > 5 || !exeSize || exeSize >= executable.size() ||
            std::wstring_view(port).find_first_not_of(L"0123456789") != std::wstring_view::npos)
            return 2;
        std::array<wchar_t, 256> stationName{};
        const auto address = std::wstring(L"rtmp://127.0.0.1:") + port + L"/live/generatedPrivate";
        if (!nameOf(station, stationName) || !seed(owner, address) ||
            !private_input::run(desktop, stationName.data(), executable.data(), address,
                                private_input::Surface::Editor) ||
            !private_input::run(desktop, stationName.data(), executable.data(), address,
                                private_input::Surface::Picture))
            return 1;
    }
    DestroyWindow(owner);
    std::puts(
        "PASS isolated Windows Unicode clipboard, whitespace, stale selection, multiline and size limit");
    return 0;
}
