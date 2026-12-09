#include "inspector.hpp"
#include "vertical_scroll.hpp"

#include <algorithm>
#include <commctrl.h>
#include <string_view>
#include <utility>

namespace lp::ui {
namespace {
constexpr wchar_t inspectorClass[] = L"LightweightPlayerInspector";
constexpr wchar_t systemCaptionsGuide[] =
    L"On Windows 11 version 22H2 or later, press Windows+Ctrl+L to open Live Captions. "
    L"You can also turn it on in Settings → Accessibility → Captions.\r\n\r\n"
    L"Windows shows captions in its own window. It can caption speech from this video and other audio "
    L"playing on your PC. To include your microphone, turn on Include microphone audio in the Live "
    L"Captions preferences.\r\n\r\n"
    L"On first use, Windows may ask you to download speech files for your language. You can skip setup "
    L"and keep watching. If the Live captions switch is missing, you can still use the player's "
    L"Subtitles menu.\r\n\r\n"
    L"Translation is available for supported languages on compatible Copilot+ PCs running Windows 11 "
    L"version 24H2 or later.";
std::wstring clean(std::wstring_view value) {
    if (value.empty())
        return L"Unknown";
    constexpr size_t limit = 256;
    std::wstring text(value.substr(0, limit));
    for (auto &c : text)
        if (c < L' ' || (c >= 0x7f && c <= 0x9f) || (c >= 0x2028 && c <= 0x202e) ||
            (c >= 0x2066 && c <= 0x2069))
            c = L' ';
    if (text.size() < value.size()) {
        if ((text.back() & 0xfc00) == 0xd800)
            text.pop_back();
        text += L"…";
    }
    return text;
}
std::wstring dimensions(int width, int height) {
    return width > 0 && height > 0 ? std::to_wstring(width) + L" × " + std::to_wstring(height) + L" px"
                                   : L"Unknown";
}
std::wstring track(const std::vector<MediaTrack> &tracks, bool known, int id) {
    if (!known)
        return L"Unknown";
    if (id <= 0)
        return L"None selected";
    const auto found = std::ranges::find(tracks, id, &MediaTrack::id);
    if (found != tracks.end() && !found->label.empty())
        return clean(found->label);
    return L"Track " + std::to_wstring(id);
}
std::wstring reported(std::wstring_view value) { return value.empty() ? L"Not reported" : clean(value); }
std::wstring audioOutput(const PlayerState &s) {
    if (s.audioOutputFormat.empty())
        return L"Not reported";
    auto text = clean(s.audioOutputFormat);
    if (!s.audioOutputDriver.empty())
        text += L" · " + clean(s.audioOutputDriver);
    if (s.passthroughActive)
        text += L" · passthrough";
    else if (s.audioDownmix)
        text += L" · downmixed";
    return text;
}
std::wstring describe(const PlayerState &s, const std::wstring &decoder, InspectorView mode) {
    if (s.loading)
        return L"Opening media…";
    if (!s.loaded)
        return L"No open source";
    const auto audio = track(s.audioTracks, s.audioSelectionKnown, s.audioTrack);
    if (mode == InspectorView::Compact) {
        std::wstring out;
        if (!s.hasVideo) {
            out = L"No video selected\r\nAudio   " + audio;
        } else {
            out = clean(decoder) + L"\r\nDisplay   " +
                  dimensions(s.videoGeometry.displayWidth, s.videoGeometry.displayHeight);
            if (!s.videoSignal.empty())
                out += L"\r\nSource signal   " + clean(s.videoSignal);
            if (!s.rendererTargetSignal.empty())
                out += L"\r\nRenderer target   " + clean(s.rendererTargetSignal);
        }
        if (!s.audioOutputFormat.empty())
            out += L"\r\nAudio out   " + audioOutput(s);
        return out;
    }
    std::wstring out = L"Source";
    auto field = [&](std::wstring_view label, std::wstring value) {
        out += L"\r\n";
        out += label;
        out += L"   ";
        out += value;
    };
    field(L"Type", s.liveStream     ? L"Live network stream"
                   : s.remote       ? L"Network video"
                   : s.networkShare ? L"Network share"
                   : s.camera       ? L"Live camera"
                                    : L"Local file");
    if (!s.title.empty())
        field(L"Title", clean(s.title));
    if (s.hasVideo) {
        field(L"Video track", s.videoTrack > 0 ? std::to_wstring(s.videoTrack) : L"Unknown");
        field(L"Stream codec ID", clean(s.codec));
        field(L"Profile", clean(s.profile));
        field(L"Source dimensions", dimensions(s.sourceWidth, s.sourceHeight));
        field(L"Display dimensions", dimensions(s.videoGeometry.displayWidth, s.videoGeometry.displayHeight));
        field(L"Source pixel format", clean(s.sourcePixelFormat));
        field(L"Source video signal", reported(s.videoSignal));
        out += L"\r\n\r\nDecode and output";
        field(L"Observed decoder mode", clean(decoder));
        field(L"Decoder", s.decoderChanging ? L"Detecting" : clean(s.decoder));
        field(L"Hardware API", s.decoderChanging  ? L"Detecting"
                               : s.hwdec == L"no" ? L"None"
                                                  : clean(s.hwdec));
        field(L"Decode preference", s.policy == DecodePolicy::Software            ? L"Use software"
                                    : s.policy == DecodePolicy::HardwarePreferred ? L"Prefer hardware"
                                                                                  : L"Automatic");
        field(L"Frame transfer",
              !s.decoderChanging && s.hwdec.ends_with(L"-copy") ? L"Copy-back reported" : L"Unknown");
        field(L"Renderer input pixel format", clean(s.rendererInputFormat));
        field(L"Renderer target", reported(s.rendererTargetSignal));
        field(L"Negotiated display output", L"Unknown");
        if (!s.decoderChanging && s.policy == DecodePolicy::HardwarePreferred && s.hwdec == L"no")
            field(L"Fallback reason", L"Unknown");
    } else
        field(L"Video", L"None selected");
    out += L"\r\n\r\nAudio and subtitles";
    field(L"Audio", audio);
    if (s.audioTrack > 0 && s.audioSelectionKnown && s.audioDelayMs)
        field(L"Audio delay", std::to_wstring(*s.audioDelayMs) + L" ms");
    field(L"Audio source format", reported(s.audioSourceFormat));
    field(L"Audio output format", audioOutput(s));
    field(L"Requested audio mode", std::wstring(s.audioOutput.exclusive ? L"Exclusive" : L"Shared") +
                                       (s.audioOutput.passthrough ? L" · passthrough allowed" : L"") +
                                       (s.audioOutputPending ? L" · reopen to apply" : L""));
    field(L"Negotiated device mode", L"Unknown");
    field(L"Subtitles", track(s.subtitles, s.subtitleSelectionKnown, s.subtitleTrack));
    if (s.subtitleTrack > 0 && s.subtitleSelectionKnown)
        field(L"Subtitle visibility", !s.subtitleVisibilityKnown ? L"Unknown"
                                      : s.subtitleVisible        ? L"Visible"
                                                                 : L"Hidden");
    return out;
}
std::wstring countText(std::optional<int64_t> value) { return value ? std::to_wstring(*value) : L"Unknown"; }
} // namespace

InspectorPanel::~InspectorPanel() {
    if (window_)
        DestroyWindow(window_);
}
bool InspectorPanel::create(HWND parent, std::function<void()> dismiss) {
    parent_ = parent;
    dismiss_ = std::move(dismiss);
    const auto instance = GetModuleHandleW(nullptr);
    WNDCLASSW wc{};
    wc.hInstance = instance;
    wc.lpfnWndProc = panelProc;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = inspectorClass;
    if (!RegisterClassW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return false;
    window_ = CreateWindowExW(WS_EX_CONTROLPARENT, inspectorClass, L"Media information",
                              WS_CHILD | WS_CLIPCHILDREN | WS_CLIPSIBLINGS, 0, 0, 1, 1, parent, nullptr,
                              instance, this);
    if (!window_)
        return false;
    const auto child = [&](const wchar_t *type, const wchar_t *label, DWORD style) {
        return CreateWindowExW(0, type, label, WS_CHILD | style, 0, 0, 1, 1, window_, nullptr, instance,
                               nullptr);
    };
    title_ = child(L"STATIC", L"Video information", WS_VISIBLE | SS_NOPREFIX | SS_CENTERIMAGE);
    compact_ = child(L"STATIC", L"", SS_LEFT | SS_NOPREFIX);
    detail_ = child(L"EDIT", L"",
                    WS_TABSTOP | WS_VSCROLL | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL | ES_NOHIDESEL);
    close_ = child(L"BUTTON", L"Close information", WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON);
    if (!title_ || !compact_ || !theme::styleVerticalScroll(detail_) ||
        !theme::styleButton(close_, theme::ButtonRole::Normal) ||
        !SetWindowSubclass(detail_, childProc, 1, reinterpret_cast<DWORD_PTR>(this)) ||
        !SetWindowSubclass(close_, childProc, 1, reinterpret_cast<DWORD_PTR>(this))) {
        DestroyWindow(window_);
        return false;
    }
    GetClientRect(parent, &area_);
    layout(area_, GetDpiForWindow(parent));
    return true;
}
void InspectorPanel::show(InspectorView view, const PlayerState &state, const std::wstring &decoderLabel) {
    if (!window_ || view == InspectorView::Hidden) {
        hide();
        return;
    }
    const bool compact = view == InspectorView::Compact;
    if (compact && owns(GetFocus()))
        SetFocus(parent_);
    view_ = view;
    const bool captions = view == InspectorView::SystemCaptions;
    const auto title = captions ? L"Windows Live Captions" : L"Media information";
    SetWindowTextW(window_, title);
    SetWindowTextW(title_, compact ? L"Video information" : title);
    SetWindowTextW(close_, captions ? L"Close guidance" : L"Close information");
    ShowWindow(compact_, compact ? SW_SHOWNA : SW_HIDE);
    ShowWindow(detail_, compact ? SW_HIDE : SW_SHOWNA);
    fields_.clear();
    rendered_.clear();
    if (captions)
        SetWindowTextW(detail_, systemCaptionsGuide);
    else
        update(state, decoderLabel);
    layout(area_, dpi_);
    ShowWindow(window_, SW_SHOWNOACTIVATE);
    if (!compact) {
        SendMessageW(detail_, EM_SETSEL, 0, 0);
        SetFocus(detail_);
    }
}
void InspectorPanel::hide() {
    if (!window_ || !visible())
        return;
    const bool restore = owns(GetFocus());
    view_ = InspectorView::Hidden;
    ShowWindow(window_, SW_HIDE);
    SetWindowTextW(compact_, L"");
    SetWindowTextW(detail_, L"");
    fields_.clear();
    rendered_.clear();
    if (restore)
        SetFocus(parent_);
}
bool InspectorPanel::owns(HWND focus) const {
    return window_ && (focus == window_ || IsChild(window_, focus));
}
void InspectorPanel::update(const PlayerState &state, const std::wstring &decoderLabel) {
    if (!visible() || view_ == InspectorView::SystemCaptions)
        return;
    if (populated_ != (state.loaded && !state.loading)) {
        populated_ = state.loaded && !state.loading;
        if (view_ == InspectorView::Detailed)
            layout(area_, dpi_);
    }
    auto fields = describe(state, decoderLabel, view_);
    auto text = fields;
    if (view_ == InspectorView::Detailed && state.loaded && !state.loading && state.hasVideo) {
        const auto output = state.outputDropsKnown ? std::optional(state.droppedOutputFrames) : std::nullopt;
        const auto decode =
            state.decoderDropsKnown ? std::optional(state.droppedDecoderFrames) : std::nullopt;
        const auto now = GetTickCount64();
        if (fields != fields_ || now - sampled_ >= 1000 || output.has_value() != outputDrops_.has_value() ||
            decode.has_value() != decodeDrops_.has_value() || output < outputDrops_ ||
            decode < decodeDrops_) {
            sampled_ = now;
            outputDrops_ = output;
            decodeDrops_ = decode;
        }
        text += L"\r\n\r\nDropped frames\r\nDecoder   " + countText(decodeDrops_) + L"\r\nOutput   " +
                countText(outputDrops_);
    }
    fields_ = std::move(fields);
    if (text == rendered_)
        return;
    rendered_ = std::move(text);
    if (view_ == InspectorView::Compact) {
        const int lines =
            std::max(2, 1 + static_cast<int>(std::count(rendered_.begin(), rendered_.end(), L'\n')));
        if (lines != compactLines_) {
            compactLines_ = lines;
            layout(area_, dpi_);
        }
        SetWindowTextW(compact_, rendered_.c_str());
    } else {
        DWORD begin{}, end{};
        SendMessageW(detail_, EM_GETSEL, reinterpret_cast<WPARAM>(&begin), reinterpret_cast<LPARAM>(&end));
        const auto top = SendMessageW(detail_, EM_GETFIRSTVISIBLELINE, 0, 0);
        SetWindowTextW(detail_, rendered_.c_str());
        SendMessageW(detail_, EM_SETSEL, begin, end);
        const auto after = SendMessageW(detail_, EM_GETFIRSTVISIBLELINE, 0, 0);
        SendMessageW(detail_, EM_LINESCROLL, 0, top - after);
    }
}
void InspectorPanel::layout(RECT area, UINT dpi) {
    area_ = area;
    if (!window_)
        return;
    dpi_ = dpi ? dpi : 96;
    fonts_.apply(dpi_, title_, {compact_, detail_, close_});
    const auto d = [&](int units) { return MulDiv(units, static_cast<int>(dpi_), 96); };
    const int w = std::max(1L, area.right - area.left), h = std::max(1L, area.bottom - area.top);
    const int gap = std::min(d(12), std::min(w, h) / 12);
    const int top = h > d(240) ? d(52) : gap, bottom = h > d(240) ? d(65) : gap;
    const bool detail = view_ == InspectorView::Detailed || view_ == InspectorView::SystemCaptions;
    const int panelW = std::min(d(detail ? 460 : 344), w - 2 * gap);
    const int preferredHeight = !detail ? 118 + 20 * (compactLines_ - 2)
                                : view_ == InspectorView::Detailed && !populated_ ? 144
                                                                                  : 480;
    const int panelH = std::min(d(preferredHeight), h - top - bottom);
    SetWindowPos(window_, visible() ? HWND_TOP : nullptr, area.left + gap, area.top + top, panelW, panelH,
                 SWP_NOACTIVATE | (visible() ? 0u : SWP_NOZORDER));
    const int inset = std::min(d(16), std::min(panelW, panelH) / 10);
    const int available = std::max(1, panelW - 2 * inset);
    const int header = std::min(d(44), (panelH - 2 * inset) / 2);
    const int button = std::min(d(128), available / 2);
    MoveWindow(title_, inset, inset, available - button, header, TRUE);
    MoveWindow(close_, panelW - inset - button, inset, button, header, TRUE);
    const int y = inset + header + d(6);
    const int bodyHeight = std::max(1, panelH - inset - y);
    if (detail)
        detailField_.place(detail_, inset, y, available, bodyHeight, dpi_);
    else
        MoveWindow(compact_, inset, y, available, bodyHeight, TRUE);
    InvalidateRect(window_, nullptr, FALSE);
}
// Function-try-blocks keep exceptions from unwinding through user32 into Windows.
LRESULT CALLBACK InspectorPanel::childProc(HWND w, UINT m, WPARAM wp, LPARAM lp, UINT_PTR id,
                                           DWORD_PTR ref) try {
    auto &self = *reinterpret_cast<InspectorPanel *>(ref);
    if (m == WM_KEYDOWN && !(GetKeyState(VK_MENU) & 0x8000) && !(GetKeyState(VK_CONTROL) & 0x8000)) {
        if (wp == VK_ESCAPE || (w == self.close_ && wp == VK_RETURN)) {
            if (!(lp & (1L << 30)))
                self.dismiss_();
            return 0;
        }
        if (wp == VK_TAB) {
            if (auto next = GetNextDlgTabItem(self.window_, w, (GetKeyState(VK_SHIFT) & 0x8000) != 0))
                SetFocus(next);
            return 0;
        }
    }
    if (m == WM_CHAR && (wp == VK_TAB || wp == VK_ESCAPE))
        return 0;
    if (m == WM_NCDESTROY)
        RemoveWindowSubclass(w, childProc, id);
    return DefSubclassProc(w, m, wp, lp);
} catch (...) {
    return DefSubclassProc(w, m, wp, lp);
}
LRESULT CALLBACK InspectorPanel::panelProc(HWND w, UINT m, WPARAM wp, LPARAM lp) try {
    auto self = reinterpret_cast<InspectorPanel *>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (m == WM_NCCREATE) {
        self = static_cast<InspectorPanel *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
        SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    }
    if (!self)
        return DefWindowProcW(w, m, wp, lp);
    switch (m) {
    case WM_COMMAND:
        if (reinterpret_cast<HWND>(lp) == self->close_ && HIWORD(wp) == BN_CLICKED)
            self->dismiss_();
        else if (reinterpret_cast<HWND>(lp) == self->detail_ &&
                 (HIWORD(wp) == EN_SETFOCUS || HIWORD(wp) == EN_KILLFOCUS))
            InvalidateRect(w, &self->detailField_.box, FALSE);
        return 0;
    case WM_LBUTTONDOWN:
        if (self->view_ != InspectorView::Compact && self->detailField_.focusAt(lp))
            return 0;
        break;
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLOREDIT: {
        const auto dc = reinterpret_cast<HDC>(wp);
        const auto p = theme::palette();
        const auto child = reinterpret_cast<HWND>(lp);
        if (child != self->detail_)
            return reinterpret_cast<LRESULT>(
                theme::panelLabel(child, dc, child == self->compact_ ? p.muted : p.text, p));
        SetTextColor(dc, p.text);
        SetBkColor(dc, p.field);
        return reinterpret_cast<LRESULT>(theme::brush(dc, p.field));
    }
    case WM_ERASEBKGND:
        return TRUE;
    case WM_PRINTCLIENT:
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        const auto dc = m == WM_PAINT ? BeginPaint(w, &paint) : reinterpret_cast<HDC>(wp);
        const auto p = theme::palette();
        theme::panelBackground(w, dc, p);
        if (self->view_ == InspectorView::Detailed || self->view_ == InspectorView::SystemCaptions)
            self->detailField_.paint(dc, self->dpi_, p);
        if (m == WM_PAINT)
            EndPaint(w, &paint);
        return 0;
    }
    case WM_SIZE:
        theme::roundPanel(w, self->dpi_);
        InvalidateRect(w, nullptr, FALSE);
        break;
    case WM_SYSCOLORCHANGE:
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
        RedrawWindow(w, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        break;
    case WM_NCHITTEST:
        if (self->view_ == InspectorView::Compact)
            return HTTRANSPARENT;
        break;
    case WM_NCDESTROY:
        self->view_ = InspectorView::Hidden;
        self->window_ = self->title_ = self->compact_ = self->detail_ = self->close_ = nullptr;
        SetWindowLongPtrW(w, GWLP_USERDATA, 0);
        break;
    }
    return DefWindowProcW(w, m, wp, lp);
} catch (...) {
    return DefWindowProcW(w, m, wp, lp);
}
} // namespace lp::ui
