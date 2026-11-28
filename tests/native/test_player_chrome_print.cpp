#include "player/chrome.hpp"
#include "player/settings_directory.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

// The test links the real player entry point, window procedures, resources and paint code.
int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int);

namespace lp {
std::filesystem::path defaultSettingsDirectory() {
    // A fresh, valid first-run location. Returning an empty path would exercise the settings error dialog.
    static const auto directory = std::filesystem::temp_directory_path() /
                                  (L"lp-glass-print-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                                   std::to_wstring(GetTickCount64()));
    return directory;
}
} // namespace lp

namespace {
using lp::ui::Action;
using Image = std::vector<DWORD>;
constexpr DWORD sentinel = 0x00ff00ff;
constexpr int controlId(Action action) { return 100 + static_cast<int>(action); }

void require(bool value, const char *reason) {
    if (!value)
        throw std::runtime_error(reason);
}
template <class Check> bool waitFor(Check check, DWORD timeout = 5000) {
    const auto start = GetTickCount64();
    do {
        if (check())
            return true;
        Sleep(20);
    } while (GetTickCount64() - start < timeout);
    return false;
}
HWND playerWindow(DWORD mainThread) {
    HWND found{};
    EnumThreadWindows(
        mainThread,
        [](HWND w, LPARAM result) -> BOOL {
            wchar_t name[64]{};
            GetClassNameW(w, name, static_cast<int>(std::size(name)));
            if (std::wstring_view(name) != L"LightweightPlayerWindow")
                return TRUE;
            *reinterpret_cast<HWND *>(result) = w;
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&found));
    return found;
}
LRESULT send(HWND w, UINT message, WPARAM wp = 0, LPARAM lp = 0) {
    DWORD_PTR result{};
    require(SendMessageTimeoutW(w, message, wp, lp, SMTO_ABORTIFHUNG | SMTO_BLOCK, 2000, &result) != 0,
            "The window did not answer the paint observer.");
    return static_cast<LRESULT>(result);
}
struct BitmapDC {
    HDC dc{};
    HBITMAP bitmap{};
    HGDIOBJ old{};
    DWORD *pixels{};
    ~BitmapDC() {
        if (dc && old && old != HGDI_ERROR)
            SelectObject(dc, old);
        if (bitmap)
            DeleteObject(bitmap);
        if (dc)
            DeleteDC(dc);
    }
};
Image print(HWND w, UINT message) {
    RECT box{};
    require(GetClientRect(w, &box) && box.right > 0 && box.bottom > 0 && box.right <= 8192 &&
                box.bottom <= 8192,
            "A paint target has invalid dimensions.");
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = box.right;
    info.bmiHeader.biHeight = -box.bottom;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    BitmapDC memory;
    memory.dc = CreateCompatibleDC(nullptr);
    memory.bitmap = CreateDIBSection(memory.dc, &info, DIB_RGB_COLORS,
                                     reinterpret_cast<void **>(&memory.pixels), nullptr, 0);
    require(memory.dc && memory.bitmap && memory.pixels, "No in-process DIB available.");
    memory.old = SelectObject(memory.dc, memory.bitmap);
    require(memory.old && memory.old != HGDI_ERROR, "The DIB could not be selected.");
    const auto count = static_cast<size_t>(box.right) * box.bottom;
    std::fill_n(memory.pixels, count, sentinel);
    send(w, message, reinterpret_cast<WPARAM>(memory.dc), PRF_CLIENT);
    GdiFlush();
    Image result(memory.pixels, memory.pixels + count);
    for (auto &pixel : result)
        pixel &= 0x00ffffffu;
    return result;
}
Image check(HWND child, const char *state) {
    const auto plane = GetParent(child);
    const auto image = print(child, WM_PRINTCLIENT);
    require(image == print(child, WM_PRINT), "WM_PRINT and WM_PRINTCLIENT disagree.");
    const auto backdrop = print(plane, WM_PRINTCLIENT);
    RECT local{}, whole{};
    GetClientRect(child, &local);
    GetClientRect(plane, &whole);
    MapWindowPoints(child, plane, reinterpret_cast<POINT *>(&local), 2);
    require(local.left >= 0 && local.top >= 0 && local.right <= whole.right && local.bottom <= whole.bottom,
            "The control lies outside its plane.");
    const auto width = local.right - local.left;
    for (LONG y = local.top; y < local.bottom; ++y) {
        const auto row = image.begin() + (y - local.top) * width;
        require(std::equal(row, row + width, backdrop.begin() + y * whole.right + local.left),
                "Child print differs from its own styled plane.");
    }
    const std::set<DWORD> colors(image.begin(), image.end());
    require(colors.size() > 1 && !colors.contains(sentinel), "The child left unpainted pixels.");
    uint64_t hash = 14695981039346656037ULL;
    for (const auto pixel : image)
        hash = (hash ^ pixel) * 1099511628211ULL;
    std::printf("%s pixels=%zu colors=%zu fnv64=%016llx\n", state, image.size(), colors.size(),
                static_cast<unsigned long long>(hash));
    return image;
}
void button(HWND w, const char *name) {
    require(w && (GetWindowLongPtrW(w, GWL_STYLE) & BS_TYPEMASK) == BS_OWNERDRAW,
            "The child is not owner-drawn.");
    const auto normal = check(w, name);
    send(w, BM_SETSTATE, TRUE);
    const auto down = check(w, "pressed");
    send(w, BM_SETSTATE, FALSE);
    require(down != normal && check(w, "released") == normal,
            "The press and release states did not repaint.");
}
void exercise(HWND window, bool hasFixture) {
    const auto pane = [&](const wchar_t *name) {
        return FindWindowExW(window, nullptr, L"LightweightPlayerChrome", name);
    };
    const auto child = [&](const wchar_t *plane, Action action) {
        return GetDlgItem(pane(plane), controlId(action));
    };
    auto menu = child(L"Title bar", Action::OpenMenu);
    auto decoder = child(L"Playback controls", Action::Decoder);
    require(menu && decoder, "Missing real player controls.");
    if (hasFixture) {
        require(waitFor(
                    [&] {
                        wchar_t name[256]{};
                        send(decoder, WM_GETTEXT, std::size(name), reinterpret_cast<LPARAM>(name));
                        std::wstring_view label(name);
                        return label.find(L"H.264") != label.npos &&
                               (label.find(L"H/W") != label.npos || label.find(L"S/W") != label.npos);
                    },
                    12000),
                "The generated AVC fixture did not reach a classified decoder.");
        // Pause through the production command. The changing rail should not affect a decoder comparison.
        PostMessageW(window, WM_COMMAND, controlId(Action::PlayPause), 0);
        button(decoder, "active-decoder");
        return;
    }
    button(child(L"Media canvas", Action::Open), "open");
    button(menu, "menu");
    button(decoder, "idle-decoder");
    const auto seek = child(L"Playback controls", Action::Seek);
    require(seek && !IsWindowEnabled(seek), "Idle seek must be disabled.");
    check(seek, "disabled-seek");
    // The foreground observer checks keyboard focus. This process remains hidden for printing.
}
} // namespace

int wmain(int argc, wchar_t **) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc > 2 || std::filesystem::exists(lp::defaultSettingsDirectory()))
        return 2;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const DWORD mainThread = GetCurrentThreadId();
    bool passed = false;
    std::thread observer([&] {
        HWND window{};
        try {
            require(waitFor([&] {
                        window = playerWindow(mainThread);
                        // Wait until initialization and layout have completed and the message queue responds.
                        return window && FindWindowExW(window, nullptr, L"LightweightPlayerChrome",
                                                       L"Playback controls");
                    }),
                    "The hidden player did not initialize.");
            send(window, WM_NULL);
            exercise(window, argc == 2);
            passed = true;
        } catch (const std::exception &e) {
            std::fprintf(stderr, "%s\n", e.what());
        }
        if (window)
            PostMessageW(window, WM_CLOSE, 0, 0);
    });
    auto result = wWinMain(GetModuleHandleW(nullptr), nullptr, nullptr, SW_HIDE);
    observer.join();
    return passed && result == 0 ? 0 : 1;
}
