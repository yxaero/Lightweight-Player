#include "corner_metrics.hpp"
#include "panel_corner_coverage.hpp"
#include "player_theme.hpp"

#include <algorithm>
#include <array>
#include <commctrl.h>
#include <new>
#include <optional>

namespace lp::ui::theme {
namespace {
constexpr wchar_t cornerClass[] = L"LightweightPlayerPanelCorner";
constexpr wchar_t stateProperty[] = L"LightweightPlayer.PanelCornerState";

LRESULT CALLBACK cornerProc(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_NCHITTEST)
        return HTTRANSPARENT;
    if (message == WM_MOUSEACTIVATE)
        return MA_NOACTIVATE;
    return DefWindowProcW(window, message, wp, lp);
}

bool registerCorners() {
    WNDCLASSW type{};
    type.hInstance = GetModuleHandleW(nullptr);
    type.lpfnWndProc = cornerProc;
    type.lpszClassName = cornerClass;
    return RegisterClassW(&type) || GetLastError() == ERROR_CLASS_ALREADY_EXISTS;
}

// SetWindowRgn takes ownership on success and may synchronously deliver WM_WINDOWPOSCHANGED.
bool setShape(HWND window, HRGN shape) {
    if (!shape)
        return false;
    if (SetWindowRgn(window, shape, IsWindowVisible(window)))
        return true;
    DeleteObject(shape);
    return false;
}

void fallbackShape(HWND window, int width, int height, int radius) {
    if (radius && setShape(window, CreateRoundRectRgn(0, 0, width + 1, height + 1, 2 * radius, 2 * radius)))
        return;
    SetWindowRgn(window, nullptr, IsWindowVisible(window));
}

HRGN solidShape(int width, int height, int radius) {
    const auto shape = CreateRectRgn(0, radius, width, height - radius);
    const auto band = CreateRectRgn(0, 0, 0, 0);
    bool ok = shape && band;
    int inset = radius;
    for (int y = 0; ok && y < radius; ++y) {
        while (inset > 0 && detail::solidCornerPixel(radius, inset - 1, y))
            --inset;
        for (int row : {y, height - y - 1}) {
            ok = SetRectRgn(band, inset, row, width - inset, row + 1) &&
                 CombineRgn(shape, shape, band, RGN_OR) != ERROR;
            if (!ok)
                break;
        }
    }
    if (band)
        DeleteObject(band);
    if (!ok && shape)
        DeleteObject(shape);
    return ok ? shape : nullptr;
}

POINT tileOrigin(int index, int width, int height, int radius) {
    return {(index & 1) ? width - radius : 0, (index & 2) ? height - radius : 0};
}

// The four layered windows contain only the curve's fractional pixels. Their backing stores are
// four radius-sized squares, independent of the sheet's area, with no parent or video readback.
class PanelCorners {
  public:
    explicit PanelCorners(HWND shell)
        : shell_(shell), child_((GetWindowLongPtrW(shell, GWL_STYLE) & WS_CHILD) != 0) {}
    ~PanelCorners() { removeTiles(); }

    static LRESULT CALLBACK observe(HWND window, UINT message, WPARAM wp, LPARAM lp, UINT_PTR id,
                                    DWORD_PTR data) {
        auto &self = *reinterpret_cast<PanelCorners *>(data);
        if (message == WM_NCDESTROY) {
            RemoveWindowSubclass(window, observe, id);
            RemovePropW(window, stateProperty);
            delete &self;
            return DefSubclassProc(window, message, wp, lp);
        }
        const auto result = DefSubclassProc(window, message, wp, lp);
        if (message == WM_WINDOWPOSCHANGED) {
            self.sync(self.dpi_);
        } else if (message == WM_SHOWWINDOW) {
            self.sync(self.dpi_, false, wp != FALSE);
        } else if (message == WM_THEMECHANGED || message == WM_SYSCOLORCHANGE ||
                   message == WM_SETTINGCHANGE || message == WM_DISPLAYCHANGE ||
                   message == WM_DPICHANGED_AFTERPARENT) {
            self.sync(GetDpiForWindow(window), true);
        } else if (message == WM_PAINT && !self.busy_ && self.contrast_ != palette().contrast) {
            // A top-level settings notification need not be broadcast to every child dialog.
            self.sync(GetDpiForWindow(window), true);
        }
        return result;
    }

    void sync(UINT dpi, bool refresh = false, std::optional<bool> showing = {}) {
        if (busy_)
            return;
        busy_ = true;
        RECT rect{};
        if (GetWindowRect(shell_, &rect)) {
            const int width = rect.right - rect.left, height = rect.bottom - rect.top;
            const auto colors = palette();
            // Win32 supports scale factors through 500%. Also bound the raster for anomalous DPI input.
            const int radius =
                std::clamp(px(corner::panel, dpi), 0, std::max(0, std::min({width / 2, height / 2, 96})));
            const bool visible = showing.value_or((GetWindowLongPtrW(shell_, GWL_STYLE) & WS_VISIBLE) != 0) &&
                                 !IsIconic(shell_);
            const bool rebuild = refresh || width != width_ || height != height_ || dpi != dpi_ ||
                                 colors.contrast != contrast_ || (visible && !visible_);
            width_ = width;
            height_ = height;
            dpi_ = dpi;
            contrast_ = colors.contrast;
            visible_ = visible;
            if (!visible || !radius || colors.contrast) {
                if (tiles_[0])
                    removeTiles();
                if (rebuild)
                    fallbackShape(shell_, width, height, colors.contrast ? 0 : radius);
            } else {
                POINT origin{rect.left, rect.top};
                if (child_)
                    MapWindowPoints(HWND_DESKTOP, GetParent(shell_), &origin, 1);
                bool ok = true;
                if (rebuild)
                    ok = makeTiles() && paintTiles(width, height, radius, colors) &&
                         setShape(shell_, solidShape(width, height, radius));
                if (ok && tiles_[0])
                    ok = placeTiles(origin, width, height, radius, rebuild);
                if (!ok) {
                    removeTiles();
                    fallbackShape(shell_, width, height, radius);
                }
            }
        }
        busy_ = false;
    }

  private:
    void removeTiles() {
        for (HWND &tile : tiles_) {
            if (tile && IsWindow(tile))
                DestroyWindow(tile);
            tile = nullptr;
        }
    }

    bool makeTiles() {
        static const bool registered = registerCorners();
        if (!registered)
            return false;
        const HWND parent = child_ ? GetParent(shell_) : shell_;
        for (HWND &tile : tiles_) {
            if (tile)
                continue;
            const DWORD ex = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE |
                             (child_ ? WS_EX_NOPARENTNOTIFY : WS_EX_TOOLWINDOW);
            tile = CreateWindowExW(ex, cornerClass, L"", (child_ ? WS_CHILD : WS_POPUP) | WS_DISABLED, 0, 0,
                                   0, 0, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
            if (!tile)
                return false;
        }
        return true;
    }

    bool paintTiles(int width, int height, int radius, const Palette &colors) const {
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth = radius;
        info.bmiHeader.biHeight = -radius;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        const auto dc = CreateCompatibleDC(nullptr);
        if (!dc)
            return false;
        DWORD *pixels{};
        const auto dib =
            CreateDIBSection(dc, &info, DIB_RGB_COLORS, reinterpret_cast<void **>(&pixels), nullptr, 0);
        const auto previous = dib ? SelectObject(dc, dib) : nullptr;
        bool ok = previous && previous != HGDI_ERROR && pixels;
        BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        POINT source{};
        SIZE size{radius, radius};
        for (int i = 0; ok && i < 4; ++i) {
            const auto offset = tileOrigin(i, width, height, radius);
            SetViewportOrgEx(dc, -offset.x, -offset.y, nullptr);
            panelBackground(shell_, dc, colors);
            GdiFlush();
            SetViewportOrgEx(dc, 0, 0, nullptr);
            for (int y = 0; y < radius; ++y) {
                for (int x = 0; x < radius; ++x) {
                    const unsigned a = detail::fringeAlpha(radius, (i & 1) ? radius - 1 - x : x,
                                                           (i & 2) ? radius - 1 - y : y);
                    DWORD &pixel = pixels[y * radius + x];
                    const auto channel = [pixel, a](int shift) {
                        return ((((pixel >> shift) & 255) * a + 127) / 255) << shift;
                    };
                    pixel = (a << 24) | channel(16) | channel(8) | channel(0);
                }
            }
            ok = UpdateLayeredWindow(tiles_[i], nullptr, nullptr, &size, dc, &source, 0, &blend, ULW_ALPHA) !=
                 0;
        }
        if (previous && previous != HGDI_ERROR)
            SelectObject(dc, previous);
        if (dib)
            DeleteObject(dib);
        DeleteDC(dc);
        return ok;
    }

    bool placeTiles(POINT origin, int width, int height, int radius, bool rebuild) {
        // Child corners immediately follow their native shell in z-order. Owned popup corners stay
        // with the modal dialog when activation changes. They paint no pixels over its solid interior.
        HWND after = child_ ? shell_ : nullptr;
        const bool moved = rebuild || origin.x != origin_.x || origin.y != origin_.y;
        origin_ = origin;
        for (int i = 0; i < 4; ++i) {
            const auto offset = tileOrigin(i, width, height, radius);
            const bool reorder = child_ && GetWindow(tiles_[i], GW_HWNDPREV) != after;
            const UINT flags = SWP_NOACTIVATE | (rebuild ? SWP_SHOWWINDOW : 0u) |
                               (reorder ? 0u : SWP_NOZORDER) | (moved ? 0u : SWP_NOMOVE | SWP_NOSIZE);
            if ((moved || reorder) && !SetWindowPos(tiles_[i], after, origin.x + offset.x,
                                                    origin.y + offset.y, radius, radius, flags))
                return false;
            if (child_)
                after = tiles_[i];
        }
        return true;
    }

    const HWND shell_;
    const bool child_;
    std::array<HWND, 4> tiles_{};
    POINT origin_{};
    int width_{-1}, height_{-1};
    UINT dpi_{96};
    bool contrast_{}, visible_{}, busy_{};
};
} // namespace

void roundPanel(HWND window, UINT dpi) {
    auto *state = static_cast<PanelCorners *>(GetPropW(window, stateProperty));
    if (!state) {
        state = new (std::nothrow) PanelCorners(window);
        if (!state || !SetPropW(window, stateProperty, state) ||
            !SetWindowSubclass(window, PanelCorners::observe, 1, reinterpret_cast<DWORD_PTR>(state))) {
            RemovePropW(window, stateProperty);
            delete state;
            RECT r{};
            if (GetWindowRect(window, &r))
                fallbackShape(window, r.right - r.left, r.bottom - r.top,
                              palette().contrast ? 0 : px(corner::panel, dpi));
            return;
        }
    }
    state->sync(dpi);
}
} // namespace lp::ui::theme
