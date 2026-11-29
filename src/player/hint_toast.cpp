#include "hint_toast.hpp"
#include "corner_metrics.hpp"
#include "player_theme.hpp"
#include "rounded_path.hpp"

#include <algorithm>
#include <cmath>

namespace lp::ui {
namespace {
constexpr wchar_t hintClass[] = L"LightweightPlayerHint";
constexpr UINT_PTR fadeTimer = 1;
constexpr ULONGLONG fadeInMs = 140, fadeOutMs = 420;
constexpr BYTE fullAlpha = 255;
float px(float dipValue, UINT dpi) { return dipValue * static_cast<float>(dpi) / 96.0f; }

} // namespace

HintToast::~HintToast() {
    releaseSurface();
    if (window_)
        DestroyWindow(window_);
}

bool HintToast::create(HWND owner, HINSTANCE instance) {
    owner_ = owner;
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc;
    wc.hInstance = instance;
    wc.lpszClassName = hintClass;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    window_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                              hintClass, L"Hint", WS_POPUP, 0, 0, 1, 1, owner, nullptr, instance, this);
    return window_ != nullptr;
}

LRESULT CALLBACK HintToast::proc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    if (m == WM_NCCREATE)
        SetWindowLongPtrW(w, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams));
    auto *self = reinterpret_cast<HintToast *>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (m == WM_TIMER && wp == fadeTimer && self) {
        self->tick();
        return 0;
    }
    if (m == WM_MOUSEACTIVATE)
        return MA_NOACTIVATE;
    if (m == WM_NCHITTEST)
        return HTTRANSPARENT;
    return DefWindowProcW(w, m, wp, lp);
}

void HintToast::releaseSurface() {
    if (memory_) {
        if (previousBitmap_)
            SelectObject(memory_, previousBitmap_);
        DeleteDC(memory_);
    }
    if (bitmap_)
        DeleteObject(bitmap_);
    memory_ = nullptr;
    bitmap_ = previousBitmap_ = nullptr;
    bits_ = nullptr;
    size_ = {};
}

bool HintToast::render(UINT dpi, bool allowGlass, int maxWidth) {
    using namespace Gdiplus;
    const float pad = px(14, dpi), gap = px(8, dpi), height = px(34, dpi), chipPad = px(7, dpi);
    FontFamily family(L"Segoe UI");
    Font font(&family, px(14, dpi), FontStyleRegular, UnitPixel);
    Font keyFont(&family, px(13, dpi), FontStyleBold, UnitPixel);
    // Measure with a throwaway graphics context.
    HDC screen = GetDC(nullptr);
    float textW = 0, keysW = 0, trailW = 0;
    {
        Graphics measure(screen);
        measure.SetPageUnit(UnitPixel);
        measure.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        const auto width = [&](const std::wstring &s, const Font &f) {
            if (s.empty())
                return 0.0f;
            RectF box;
            measure.MeasureString(s.c_str(), static_cast<INT>(s.size()), &f, PointF(0, 0),
                                  StringFormat::GenericTypographic(), &box);
            return box.Width;
        };
        textW = width(text_, font);
        keysW = width(keys_, keyFont);
        trailW = width(trail_, font);
    }
    ReleaseDC(nullptr, screen);
    const float budget = maxWidth - 2 - 2 * pad;
    if (budget < px(12, dpi))
        return false;
    textW = std::min(textW, budget);
    const float keyGap = textW > 0 ? gap * 1.5f : 0;
    const float keySpace = budget - textW - keyGap - 2 * chipPad;
    const bool drawKeys = !keys_.empty() && keySpace >= std::min(keysW, px(20, dpi));
    const bool drawTrail =
        drawKeys && !trail_.empty() && gap + trailW + std::min(keysW, px(48, dpi)) <= keySpace;
    if (drawKeys)
        keysW = std::min(keysW, keySpace - (drawTrail ? gap + trailW : 0));
    const float total =
        2 * pad + textW + (drawKeys ? keyGap + keysW + 2 * chipPad : 0) + (drawTrail ? gap + trailW : 0);
    const SIZE size{std::min<LONG>(maxWidth, static_cast<LONG>(std::ceil(total)) + 2),
                    static_cast<LONG>(std::ceil(height)) + 2};
    if (size.cx != size_.cx || size.cy != size_.cy || !memory_) {
        releaseSurface();
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof(info.bmiHeader);
        info.bmiHeader.biWidth = size.cx;
        info.bmiHeader.biHeight = -size.cy;
        info.bmiHeader.biPlanes = 1;
        info.bmiHeader.biBitCount = 32;
        info.bmiHeader.biCompression = BI_RGB;
        HDC reference = GetDC(nullptr);
        memory_ = CreateCompatibleDC(reference);
        bitmap_ = CreateDIBSection(reference, &info, DIB_RGB_COLORS, &bits_, nullptr, 0);
        ReleaseDC(nullptr, reference);
        if (!memory_ || !bitmap_ || !bits_) {
            releaseSurface();
            return false;
        }
        previousBitmap_ = static_cast<HBITMAP>(SelectObject(memory_, bitmap_));
        size_ = size;
    }
    std::fill_n(static_cast<UINT32 *>(bits_), static_cast<size_t>(size_.cx) * size_.cy, 0u);
    Bitmap surface(size_.cx, size_.cy, size_.cx * 4, PixelFormat32bppPARGB, static_cast<BYTE *>(bits_));
    Graphics g(&surface);
    g.SetPageUnit(UnitPixel);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    // Keep the complete stroke and its coverage inside the premultiplied bitmap at every DPI.
    const float edgeWidth = px(1, dpi);
    const float outerHeight = static_cast<float>(size_.cy - 2);
    const RectF body(1 + edgeWidth / 2, 1 + edgeWidth / 2, static_cast<float>(size_.cx - 2) - edgeWidth,
                     outerHeight - edgeWidth);
    GraphicsPath shape;
    roundedPath(shape, body, body.Height / 2);
    const auto colors = theme::palette();
    // The backing bitmap is premultiplied. Tint the glass itself; text and keycaps retain full opacity.
    const bool glass = allowGlass && !colors.contrast;
    LinearGradientBrush fill(body, Color(theme::argb(colors.sheen, glass ? 231 : 255)),
                             Color(theme::argb(colors.surface, glass ? 226 : 255)),
                             LinearGradientModeVertical);
    g.FillPath(&fill, &shape);
    Pen edge(Color(theme::argb(colors.rim)), edgeWidth);
    g.DrawPath(&edge, &shape);
    StringFormat centered(StringFormat::GenericTypographic());
    centered.SetFormatFlags((centered.GetFormatFlags() & ~StringFormatFlagsNoClip) | StringFormatFlagsNoWrap);
    centered.SetTrimming(StringTrimmingEllipsisCharacter);
    centered.SetLineAlignment(StringAlignmentCenter);
    SolidBrush textBrush(Color(theme::argb(colors.text))), soft(Color(theme::argb(colors.muted)));
    float x = 1 + pad;
    if (!text_.empty()) {
        g.DrawString(text_.c_str(), static_cast<INT>(text_.size()), &font,
                     RectF(x, 1, textW + 2, outerHeight), &centered, &textBrush);
        x += textW;
    }
    if (drawKeys) {
        x += keyGap;
        const float chipH = height - px(12, dpi);
        GraphicsPath chip;
        roundedPath(chip, RectF(x, 1 + (outerHeight - chipH) / 2, keysW + chipPad * 2, chipH),
                    px(corner::chip, dpi));
        SolidBrush chipFill(Color(theme::argb(colors.selection)));
        SolidBrush chipText(Color(theme::argb(colors.selectedText)));
        g.FillPath(&chipFill, &chip);
        g.DrawString(keys_.c_str(), static_cast<INT>(keys_.size()), &keyFont,
                     RectF(x + chipPad, 1, keysW + 2, outerHeight), &centered, &chipText);
        x += keysW + chipPad * 2;
    }
    if (drawTrail)
        g.DrawString(trail_.c_str(), static_cast<INT>(trail_.size()), &font,
                     RectF(x + gap, 1, trailW + 2, outerHeight), &centered, &soft);
    return true;
}

void HintToast::present(BYTE alpha) {
    if (!window_ || !memory_)
        return;
    alpha_ = alpha;
    POINT source{0, 0};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA};
    // Fade steps change only opacity and position. Reuse the uploaded surface instead of copying it again.
    if (uploaded_ &&
        UpdateLayeredWindow(window_, nullptr, &position_, nullptr, nullptr, nullptr, 0, &blend, ULW_ALPHA))
        return;
    uploaded_ = UpdateLayeredWindow(window_, nullptr, &position_, &size_, memory_, &source, 0, &blend,
                                    ULW_ALPHA) != FALSE;
}

void HintToast::show(const std::wstring &text, const std::wstring &keys, const std::wstring &trail,
                     POINT center, UINT dpi, bool allowGlass, DWORD holdMs) {
    if (!window_ || (text.empty() && keys.empty()))
        return;
    RECT bounds{};
    const int margin = theme::px(4, dpi);
    if (!GetClientRect(owner_, &bounds))
        return;
    MapWindowPoints(owner_, nullptr, reinterpret_cast<POINT *>(&bounds), 2);
    InflateRect(&bounds, -margin, -margin);
    const int maxWidth = bounds.right - bounds.left;
    // Repeated identical hints (a held key, a gesture) skip the font, measure and draw work.
    const bool same = memory_ && phase_ != Phase::Hidden && text == text_ && keys == keys_ &&
                      trail == trail_ && dpi == renderedDpi_ && allowGlass == renderedGlass_ &&
                      maxWidth == renderedWidth_;
    if (!same) {
        text_ = text;
        keys_ = keys;
        trail_ = trail;
        uploaded_ = false;
        renderedDpi_ = 0;
    }
    if ((!same && !render(dpi, allowGlass, maxWidth)) || size_.cx > bounds.right - bounds.left ||
        size_.cy > bounds.bottom - bounds.top) {
        hide();
        return;
    }
    if (!same) {
        renderedDpi_ = dpi;
        renderedGlass_ = allowGlass;
        renderedWidth_ = maxWidth;
    }
    position_ = {std::clamp(center.x - size_.cx / 2, bounds.left, bounds.right - size_.cx),
                 std::clamp(center.y - size_.cy / 2, bounds.top, bounds.bottom - size_.cy)};
    const auto now = GetTickCount64();
    holdUntil_ = now + holdMs;
    BOOL enabled = FALSE;
    animate_ = SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &enabled, 0) && enabled;
    if (!animate_) {
        phase_ = Phase::Hold;
        alpha_ = fullAlpha;
    } else if (phase_ == Phase::Hidden || phase_ == Phase::Out) {
        // Continue from the current opacity when a fading hint is replaced.
        phase_ = Phase::In;
        phaseStart_ = now - static_cast<ULONGLONG>(fadeInMs * alpha_ / fullAlpha);
    }
    present(alpha_);
    SetWindowPos(window_, HWND_TOP, position_.x, position_.y, size_.cx, size_.cy,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOSIZE);
    if (phase_ == Phase::Hold)
        scheduleHold(now);
    else if (!SetTimer(window_, fadeTimer, 15, nullptr))
        hide();
}

void HintToast::scheduleHold(ULONGLONG now) {
    const auto remaining = holdUntil_ > now ? static_cast<UINT>(holdUntil_ - now) : 1u;
    if (!SetTimer(window_, fadeTimer, remaining, nullptr))
        hide();
}

void HintToast::hide() {
    if (!window_ || phase_ == Phase::Hidden)
        return;
    KillTimer(window_, fadeTimer);
    phase_ = Phase::Hidden;
    alpha_ = 0;
    ShowWindow(window_, SW_HIDE);
}

void HintToast::tick() {
    const auto now = GetTickCount64();
    switch (phase_) {
    case Phase::In: {
        const auto t = std::min<ULONGLONG>(now - phaseStart_, fadeInMs);
        present(static_cast<BYTE>(fullAlpha * t / fadeInMs));
        if (t >= fadeInMs) {
            phase_ = Phase::Hold;
            scheduleHold(now);
        }
        break;
    }
    case Phase::Hold:
        if (now < holdUntil_) {
            scheduleHold(now);
        } else if (animate_) {
            phase_ = Phase::Out;
            phaseStart_ = now;
            if (!SetTimer(window_, fadeTimer, 15, nullptr))
                hide();
        } else {
            hide();
        }
        break;
    case Phase::Out: {
        const auto t = std::min<ULONGLONG>(now - phaseStart_, fadeOutMs);
        present(static_cast<BYTE>(fullAlpha - fullAlpha * t / fadeOutMs));
        if (t >= fadeOutMs)
            hide();
        break;
    }
    case Phase::Hidden:
        KillTimer(window_, fadeTimer);
        break;
    }
}

} // namespace lp::ui
