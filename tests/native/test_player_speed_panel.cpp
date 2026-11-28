#include "player/commands.hpp"
#include "player/speed_panel.hpp"

#include <array>
#include <iostream>

namespace {
bool within(const RECT &outer, const RECT &inner) {
    return inner.left >= outer.left && inner.top >= outer.top && inner.right <= outer.right &&
           inner.bottom <= outer.bottom;
}
bool checkLayout(SIZE dips, UINT dpi) {
    auto d = [dpi](int n) { return MulDiv(n, dpi, 96); };
    const HWND owner = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, d(dips.cx), d(dips.cy), nullptr,
                                       nullptr, GetModuleHandleW(nullptr), nullptr);
    const HWND dock = CreateWindowExW(0, L"STATIC", L"", WS_CHILD, 0, d(dips.cy) - d(32), d(dips.cx), d(32),
                                      owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    const HWND anchor = CreateWindowExW(0, L"BUTTON", L"Playback speed", WS_CHILD, d(dips.cx) / 2, 0, d(48),
                                        d(32), dock, nullptr, GetModuleHandleW(nullptr), nullptr);
    lp::ui::SpeedPanel chooser;
    bool ok = owner && dock && anchor && chooser.show(owner, anchor, dpi, L"1.1\u00d7");
    const HWND panel = FindWindowExW(owner, nullptr, L"LightweightPlayerSpeed", nullptr);
    RECT viewport{}, sheet{};
    GetWindowRect(owner, &viewport);
    ok = ok && GetWindowRect(panel, &sheet) && within(viewport, sheet);
    constexpr int actions[]{lp::ui::commands::slower, lp::ui::commands::faster, lp::ui::commands::normalSpeed,
                            IDCANCEL};
    std::array<RECT, 4> boxes{};
    for (size_t i = 0; i < boxes.size(); ++i) {
        auto &box = boxes[i];
        ok = ok && GetWindowRect(GetDlgItem(panel, actions[i]), &box) && within(sheet, box) &&
             box.right - box.left >= d(44) && box.bottom - box.top >= d(44);
        for (size_t j = 0; j < i; ++j) {
            RECT overlap{};
            ok = ok && !IntersectRect(&overlap, &box, &boxes[j]);
        }
    }
    RECT heading{};
    ok = ok && GetWindowRect(GetDlgItem(panel, 1), &heading) && within(sheet, heading) &&
         heading.right > heading.left && heading.bottom > heading.top;
    for (const auto &box : boxes) {
        RECT overlap{};
        ok = ok && !IntersectRect(&overlap, &heading, &box);
    }
    if (!ok)
        std::cerr << "Speed chooser exceeds bounds or overlaps at " << dips.cx << " x " << dips.cy
                  << " DIP, DPI " << dpi << '\n';
    DestroyWindow(owner);
    return ok;
}
} // namespace

int main() {
    bool ok = SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2) != FALSE ||
              GetLastError() == ERROR_ACCESS_DENIED;
    for (const UINT dpi : {96u, 120u, 144u, 168u, 192u})
        for (const SIZE size :
             {SIZE{720, 480}, SIZE{360, 355}, SIZE{244, 840}, SIZE{167, 1000}, SIZE{1100, 85}, SIZE{960, 50}})
            ok = checkLayout(size, dpi) && ok;
    return ok ? 0 : 1;
}
