#include "player/corner_metrics.hpp"
#include "player/panel_corner_coverage.hpp"
#include "player/player_theme.hpp"
#include "player/rounded_path.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <stdexcept>

namespace {
void require(bool value, const char *reason) {
    if (!value)
        throw std::runtime_error(reason);
}

void verifyCoverage(int r) {
    using namespace lp::ui::theme::detail;
    unsigned blended = 0;
    for (int y = 0; y < r; ++y) {
        unsigned previous = 0;
        for (int x = 0; x < r; ++x) {
            const unsigned fringe = fringeAlpha(r, x, y);
            const bool solid = solidCornerPixel(r, x, y);
            require(!solid || !fringe, "The compositing layer overlaps the retained client.");
            require(fringe == fringeAlpha(r, y, x), "The corner mask is asymmetric.");
            const unsigned coverage = solid ? 255 : fringe;
            require(coverage >= previous, "A corner has a bright or transparent seam.");
            previous = coverage;
            blended += fringe > 0 && fringe < 255;
        }
    }
    require(blended >= static_cast<unsigned>(r), "The edge has too few fractional samples.");
    require(!fringeAlpha(r, 0, 0) && solidCornerPixel(r, r - 1, r - 1), "Incorrect corner endpoints.");
}

struct Host {
    HWND handle = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 450, 350, nullptr, nullptr,
                                  GetModuleHandleW(nullptr), nullptr);
    ~Host() {
        if (handle)
            DestroyWindow(handle);
    }
};

int corners(HWND host, std::array<HWND, 4> &found) {
    int total = 0;
    for (HWND w = GetWindow(host, GW_CHILD); w; w = GetWindow(w, GW_HWNDNEXT)) {
        wchar_t cls[64]{};
        GetClassNameW(w, cls, 64);
        if (lstrcmpW(cls, L"LightweightPlayerPanelCorner") == 0) {
            if (total < 4)
                found[total] = w;
            ++total;
        }
    }
    return total;
}

void verifyTiles(HWND host, HWND shell, UINT dpi) {
    std::array<HWND, 4> tiles{};
    require(corners(host, tiles) == 4, "The four compositor corners were not created.");
    RECT bounds{};
    GetWindowRect(shell, &bounds);
    const int width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
    const int r = lp::ui::theme::px(lp::ui::corner::panel, dpi);
    unsigned positions = 0;
    HWND previous = shell;
    for (const auto tile : tiles) {
        RECT t{};
        GetWindowRect(tile, &t);
        const int x = t.left - bounds.left, y = t.top - bounds.top;
        require(t.right - t.left == r && t.bottom - t.top == r && (x == 0 || x == width - r) &&
                    (y == 0 || y == height - r),
                "A corner is detached or uses a stale physical size.");
        positions |= 1u << ((x != 0) + 2 * (y != 0));
        require(GetWindow(tile, GW_HWNDPREV) == previous, "A corner escaped the shell's stacking group.");
        previous = tile;
        require(SendMessageW(tile, WM_NCHITTEST, 0, 0) == HTTRANSPARENT &&
                    !(GetWindowLongPtrW(tile, GWL_STYLE) & WS_TABSTOP) &&
                    (GetWindowLongPtrW(tile, GWL_EXSTYLE) & WS_EX_NOACTIVATE),
                "A decorative pixel could take focus or eat a pointer event.");
    }
    require(positions == 15, "Two tiles occupy the same corner.");
    const auto region = CreateRectRgn(0, 0, 0, 0);
    require(region && GetWindowRgn(shell, region) == COMPLEXREGION, "Missing native client region.");
    bool matches = true;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            const int cx = std::min(x, width - 1 - x), cy = std::min(y, height - 1 - y);
            const bool solid = cx >= r || cy >= r || lp::ui::theme::detail::solidCornerPixel(r, cx, cy);
            matches &= (PtInRegion(region, x, y) != 0) == solid;
        }
    DeleteObject(region);
    require(matches, "Visible solid client pixels disagree with Win32 hit geometry.");
}

void verifyNative() {
    // Retain a hidden ancestor so this test never occupies the desktop or changes input focus.
    Host host;
    require(host.handle != nullptr, "Could not create the hidden test host.");
    HWND shell = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE, 46, 27, 172, 91, host.handle,
                                 nullptr, GetModuleHandleW(nullptr), nullptr);
    HWND edit = CreateWindowExW(0, L"EDIT", L"retained", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 15, 15, 65, 24,
                                shell, nullptr, GetModuleHandleW(nullptr), nullptr);
    require(shell && edit, "Could not create the retained controls.");
    lp::ui::theme::roundPanel(shell, 96);
    std::array<HWND, 4> tiles{};
    if (lp::ui::theme::palette().contrast) {
        require(corners(host.handle, tiles) == 0, "High contrast used glass corners.");
        return;
    }
    for (const UINT dpi : {96u, 120u, 144u, 168u, 192u}) {
        lp::ui::theme::roundPanel(shell, dpi);
        verifyTiles(host.handle, shell, dpi);
    }
    MoveWindow(shell, 57, 46, 195, 108, FALSE);
    verifyTiles(host.handle, shell, 192);
    HWND peer = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE, 5, 5, 100, 100, host.handle,
                                nullptr, GetModuleHandleW(nullptr), nullptr);
    require(peer != nullptr, "Could not create the overlapping sibling.");
    SetWindowPos(peer, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    require(GetWindow(shell, GW_HWNDPREV) == peer, "The upper sibling was covered by the corner group.");
    SetWindowPos(shell, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    verifyTiles(host.handle, shell, 192);

    // Win32 specifies that a previous SetLayeredWindowAttributes causes UpdateLayeredWindow to
    // fail until WS_EX_LAYERED is toggled. Exercise the actual failure without a test-only hook.
    require(corners(host.handle, tiles) == 4 && SetLayeredWindowAttributes(tiles[0], 0, 255, LWA_ALPHA),
            "Could not trigger the documented layered-window conflict.");
    SendMessageW(shell, WM_DISPLAYCHANGE, 32, 0);
    require(corners(host.handle, tiles) == 0, "A failed compositor left detached corner windows.");
    const auto fallback = CreateRectRgn(0, 0, 0, 0);
    require(fallback && GetWindowRgn(shell, fallback) == COMPLEXREGION, "The opaque fallback was lost.");
    DeleteObject(fallback);
    ShowWindow(shell, SW_HIDE);
    ShowWindow(shell, SW_SHOWNA);
    verifyTiles(host.handle, shell, GetDpiForWindow(shell));
    require(GetParent(edit) == shell && GetWindowTextLengthW(edit) == 8,
            "The native edit lost its contents.");
    ShowWindow(shell, SW_HIDE);
    require(corners(host.handle, tiles) == 0, "A hidden shell left edge windows behind.");
    ShowWindow(shell, SW_SHOWNA);
    DestroyWindow(shell);
    require(corners(host.handle, tiles) == 0, "A destroyed shell left edge windows behind.");
}
} // namespace

int main() {
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token{};
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok)
        return 1;
    int result = 0;
    try {
        for (int radius : {12, 15, 18, 21, 24, 60, 96})
            verifyCoverage(radius);
        verifyNative();
        std::puts("Verified panel corner coverage, native geometry, lifetime, stacking and fallback.");
    } catch (const std::exception &e) {
        std::fprintf(stderr, "%s\n", e.what());
        result = 1;
    }
    Gdiplus::GdiplusShutdown(token);
    return result;
}
