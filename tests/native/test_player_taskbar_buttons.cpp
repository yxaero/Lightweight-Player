// Runs the player's real taskbar thumbnail code in a plain window. Passes when Explorer accepts the five
// buttons (ThumbBarAddButtons and a later update succeed) and every glyph renders a visible, centred shape.
// Optional argument: a .png path that receives the six glyphs side by side, dark and light ink.
#include "player/taskbar_buttons.hpp"

#include <objbase.h>
#include <objidl.h>

#include <gdiplus.h>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

namespace {
UINT taskbarCreated = 0;
lp::TaskbarButtons *buttons = nullptr;
bool added = false, updated = false;

lp::TaskbarModel model(bool playing) {
    lp::TaskbarInputs in;
    in.previous = 401;
    in.back = 104;
    in.playPause = 103;
    in.forward = 105;
    in.next = 402;
    in.previousTip = L"Previous file";
    in.backTip = L"Back 5 seconds";
    in.forwardTip = L"Forward 5 seconds";
    in.nextTip = L"Next file";
    in.backAvailable = in.playAvailable = in.forwardAvailable = true;
    in.playing = playing;
    return lp::taskbarModel(in);
}

LRESULT CALLBACK proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (taskbarCreated && m == taskbarCreated) {
        buttons->created(w, model(true));
        added = buttons->active();
        updated = added && buttons->update(model(false));
        PostMessageW(w, WM_CLOSE, 0, 0);
        return 0;
    }
    if (m == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}

int glyphChecks(const wchar_t *png) {
    constexpr int size = 32;
    int failures = 0;
    std::vector<BYTE> sheet(size * 6 * size * 2 * 4);
    for (int ink = 0; ink < 2; ++ink)
        for (int g = 0; g < 6; ++g) {
            std::vector<BYTE> pixels(size * size * 4);
            if (!lp::ui::paintTaskbarGlyph(pixels.data(), size, static_cast<lp::ui::TaskbarGlyph>(g),
                                           ink ? RGB(28, 28, 28) : RGB(255, 255, 255))) {
                std::fprintf(stderr, "FAIL glyph %d did not render\n", g);
                ++failures;
                continue;
            }
            int covered = 0;
            double sx = 0, sy = 0;
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x) {
                    const BYTE a = pixels[(y * size + x) * 4 + 3];
                    if (a > 128) {
                        ++covered;
                        sx += x;
                        sy += y;
                    }
                    for (int c = 0; c < 4; ++c)
                        sheet[((ink * size + y) * size * 6 + g * size + x) * 4 + c] =
                            pixels[(y * size + x) * 4 + c];
                }
            // Each glyph covers a noticeable area and sits near the middle of its square.
            if (covered < size * size / 20 || covered > size * size / 2 ||
                std::abs(sx / std::max(1, covered) - size / 2.0) > size * 0.15 ||
                std::abs(sy / std::max(1, covered) - size / 2.0) > size * 0.15) {
                std::fprintf(stderr, "FAIL glyph %d coverage %d\n", g, covered);
                ++failures;
            }
        }
    if (png) {
        Gdiplus::Bitmap image(size * 6, size * 2, size * 6 * 4, PixelFormat32bppARGB, sheet.data());
        CLSID encoder{};
        UINT count = 0, bytes = 0;
        Gdiplus::GetImageEncodersSize(&count, &bytes);
        std::vector<BYTE> list(bytes);
        auto *codecs = reinterpret_cast<Gdiplus::ImageCodecInfo *>(list.data());
        Gdiplus::GetImageEncoders(count, bytes, codecs);
        for (UINT i = 0; i < count; ++i)
            if (std::wstring(codecs[i].MimeType) == L"image/png")
                encoder = codecs[i].Clsid;
        image.Save(png, &encoder, nullptr);
    }
    return failures;
}
} // namespace

int wmain(int argc, wchar_t **argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token{};
    Gdiplus::GdiplusStartup(&token, &input, nullptr);
    int failures = glyphChecks(argc > 1 ? argv[1] : nullptr);
    {
        lp::TaskbarButtons owned;
        buttons = &owned;
        taskbarCreated = RegisterWindowMessageW(L"TaskbarButtonCreated");
        WNDCLASSW wc{};
        wc.lpfnWndProc = proc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = L"LightweightPlayerTaskbarCheck";
        RegisterClassW(&wc);
        HWND w =
            CreateWindowExW(0, wc.lpszClassName, L"Taskbar buttons check", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT,
                            CW_USEDEFAULT, 320, 200, nullptr, nullptr, wc.hInstance, nullptr);
        ShowWindow(w, SW_SHOWNOACTIVATE);
        SetTimer(w, 1, 8000, nullptr); // Explorer normally answers within a second.
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            if (msg.message == WM_TIMER) {
                DestroyWindow(w);
                continue;
            }
            DispatchMessageW(&msg);
        }
    }
    if (!added || !updated) {
        std::fprintf(stderr, "FAIL taskbar buttons added=%d updated=%d\n", added, updated);
        ++failures;
    }
    Gdiplus::GdiplusShutdown(token);
    CoUninitialize();
    if (!failures)
        std::printf("taskbar buttons accepted and glyphs rendered\n");
    return failures ? 1 : 0;
}
