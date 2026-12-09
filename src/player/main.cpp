#include "accessibility.hpp"
#include "chrome.hpp"
#include "clipboard_address.hpp"
#include "commands.hpp"
#include "components.hpp"
#include "corner_metrics.hpp"
#include "direct_url.hpp"
#include "engine.hpp"
#include "fine_scrub.hpp"
#include "hint_toast.hpp"
#include "inspector.hpp"
#include "navigation.hpp"
#include "notice_dialog.h"
#include "player_theme.hpp"
#include "playlist_panel.hpp"
#include "popup_menu.hpp"
#include "screen_brightness.hpp"
#include "share_path.hpp"
#include "shortcut_editor.hpp"
#include "shortcut_files.hpp"
#include "speed_panel.hpp"
#include "subtitle_language.hpp"
#include "swipe_level.hpp"
#include "taskbar_buttons.hpp"
#include "time_label.hpp"
#include "timeline_preview.hpp"
#include "touch.hpp"
#include "url_panel.hpp"
#include "window_aspect.hpp"
#include <cderr.h>
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <objidl.h>
#include <windowsx.h>

// The lean Windows headers require the COM property types before GDI+.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cwchar>
#include <filesystem>
#include <gdiplus.h>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <shellapi.h>
#include <shobjidl.h>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace {
using lp::ui::Action;
using lp::ui::Layer;
using lp::ui::View;
using namespace lp::ui::commands;
constexpr UINT stateChanged = WM_APP + 1;
constexpr UINT runCommand = WM_APP + 2;
constexpr UINT folderReady = WM_APP + 3;
constexpr UINT previewReady = WM_APP + 4;
constexpr UINT fitWindow = WM_APP + 5;
constexpr UINT playerShutdownReady = WM_APP + 6;
constexpr UINT taskReady = WM_APP + 7;
constexpr UINT presentChrome = WM_APP + 8;
constexpr UINT brightnessReady = WM_APP + 9; // ScreenBrightness result; see screen_brightness.hpp.
constexpr UINT_PTR chromeTimer = 1, taskTimer = 2, feedbackTimer = 3, shutdownTimer = 4, taskbarTimer = 5;
constexpr UINT_PTR mouseSeekTimer = 6;
// Taskbar buttons are built this long after Explorer reports the button, off the start-up path.
constexpr UINT taskbarDelayMs = 700;
// Hover polling: fast while the pointer can interact, slower while it rests outside the window or idles
// over a picture with hidden bars. Minimized, hidden and cloaked windows do not poll.
constexpr UINT hoverActiveMs = 140, hoverIdleMs = 280, hoverAwayMs = 500;
constexpr ULONGLONG hoverIdleAfterMs = 3000;
constexpr ULONGLONG shutdownDeadlineMs = 5000; // Destroy the window even if the engine never reports.
constexpr DWORD exitWatchdogMs = 10000;        // Terminate a process whose cleanup is stuck after close.
constexpr int controlBase = 100;
constexpr int transportStepSeconds = 5; // Back and Forward, including side double-tap seeking.
constexpr double defaultWindowAreaDip = 960.0 * 540.0;
constexpr int selectSubtitle = 1000;
constexpr int subtitleLanguageItem = 1140, subtitleLanguageLimit = 40; // "File default", then languages.
constexpr int firstAudioTrack = 1201;
constexpr int playerPreset = 380, editorPreset = 381, importKeys = 382, editBindings = 383;
constexpr int recheckCodecs = 390;
constexpr int audioExclusiveItem = 391, audioPassthroughItem = 392, audioApplyItem = 393;
constexpr wchar_t passthroughVolumeNotice[] = L"Volume is controlled by your receiver during passthrough.";
constexpr wchar_t prefsKey[] = L"Software\\LightweightPlayer\\Preview";
constexpr auto playerClass = L"LightweightPlayerWindow";
constexpr auto planeClass = L"LightweightPlayerChrome";
constexpr auto videoClass = L"LightweightPlayerVideo";
constexpr DWORD windowStyle =
    WS_POPUP | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_CLIPCHILDREN;

constexpr int id(Action a) { return controlBase + static_cast<int>(a); }
static_assert(id(Action::Open) == openMedia && id(Action::PlayPause) == playPause &&
              id(Action::Back) == seekBack && id(Action::Forward) == seekNext &&
              id(Action::Fullscreen) == fullScreen && id(Action::Mute) == mute &&
              id(Action::Speed) == speedMenu);
int width(RECT r) { return r.right - r.left; }
int height(RECT r) { return r.bottom - r.top; }
int dip(int n, UINT dpi) { return MulDiv(n, static_cast<int>(dpi), 96); }
RECT monitorWork(HMONITOR monitor) {
    MONITORINFO info{sizeof(MONITORINFO), {}, {}, 0};
    if (GetMonitorInfoW(monitor, &info))
        return info.rcWork;
    return {0, 0, std::max(1, GetSystemMetrics(SM_CXSCREEN)), std::max(1, GetSystemMetrics(SM_CYSCREEN))};
}
std::optional<RECT> fullscreenBounds(HMONITOR monitor) {
    MONITORINFO info{sizeof(MONITORINFO), {}, {}, 0};
    if (!GetMonitorInfoW(monitor, &info))
        return std::nullopt;
    return info.rcMonitor;
}
bool arranged(HWND window) {
    // Windows 11 exports this function even with SDKs that omit its declaration/import library.
    using Query = BOOL(WINAPI *)(HWND);
    static const auto query =
        reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "IsWindowArranged"));
    return query && query(window);
}
RECT client(HWND w) {
    RECT r{};
    GetClientRect(w, &r);
    return r;
}
std::wstring wide(const char *ascii) {
    std::string s(ascii);
    return {s.begin(), s.end()};
}
std::wstring menuText(const std::wstring &input) {
    std::wstring output;
    for (wchar_t c : input) {
        if (c == L'&')
            output += L'&';
        output += c < L' ' || c == 0x7f ? L' ' : c;
    }
    return output;
}
using lp::ui::Popup;

// One background job whose result is posted to the window. Unlike std::async, abandoning a running job
// never blocks the UI thread or process exit: the worker owns its shared slot and only posts a message.
template <class T> class Background {
  public:
    bool busy() const { return shared_ != nullptr; }
    bool ready() const {
        if (!shared_)
            return false;
        std::lock_guard lock(shared_->mutex);
        return shared_->result.has_value();
    }
    template <class Work> bool start(HWND notify, Work work, T failure) {
        if (shared_)
            return false;
        auto shared = std::make_shared<Shared>();
        try {
            std::thread([shared, notify, work = std::move(work),
                         failure = std::move(failure)]() mutable noexcept {
                try {
                    std::optional<T> result;
                    try {
                        result.emplace(work());
                    } catch (...) {
                        result.emplace(std::move(failure));
                    }
                    std::lock_guard lock(shared->mutex);
                    shared->result = std::move(result);
                } catch (...) {
                    return; // The slot stays busy; the UI keeps the command unavailable rather than crashing.
                }
                PostMessageW(notify, taskReady, 0, 0);
            }).detach();
        } catch (...) {
            return false;
        }
        shared_ = std::move(shared);
        return true;
    }
    std::optional<T> take() {
        if (!shared_)
            return std::nullopt;
        std::optional<T> out;
        {
            std::lock_guard lock(shared_->mutex);
            if (!shared_->result)
                return std::nullopt;
            out = std::move(shared_->result);
        }
        shared_.reset();
        return out;
    }

  private:
    struct Shared {
        mutable std::mutex mutex;
        std::optional<T> result;
    };
    std::shared_ptr<Shared> shared_;
};

// A plane's offscreen surface, kept between paints and recreated only when the plane changes size.
struct Backbuffer {
    HDC dc{};
    HBITMAP bitmap{};
    HGDIOBJ original{};
    BYTE *pixels{};
    int width{}, height{};
    bool valid{}, pending{};
    HDC prepare(HDC target, int w, int h, bool alpha) {
        if (dc && w == width && h == height && alpha == (pixels != nullptr))
            return dc;
        release();
        dc = CreateCompatibleDC(target);
        if (dc && alpha) {
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = w;
            info.bmiHeader.biHeight = -h;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            void *bits{};
            bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
            pixels = static_cast<BYTE *>(bits);
        } else if (dc) {
            bitmap = CreateCompatibleBitmap(target, w, h);
        }
        if (!bitmap) {
            release();
            return nullptr;
        }
        original = SelectObject(dc, bitmap);
        if (!original || original == HGDI_ERROR) {
            original = nullptr;
            release();
            return nullptr;
        }
        width = w;
        height = h;
        return dc;
    }
    void release() {
        if (dc && original)
            SelectObject(dc, original);
        if (bitmap)
            DeleteObject(bitmap);
        if (dc)
            DeleteDC(dc);
        *this = {};
    }
};
// Paint a WM_DRAWITEM item through a temporary memory bitmap so clearing and drawing never flicker.
template <class Paint> void bufferedItem(const DRAWITEMSTRUCT &item, Paint paint) {
    const int w = item.rcItem.right - item.rcItem.left, h = item.rcItem.bottom - item.rcItem.top;
    if (w <= 0 || h <= 0)
        return;
    HDC memory = CreateCompatibleDC(item.hDC);
    HBITMAP bitmap = memory ? CreateCompatibleBitmap(item.hDC, w, h) : nullptr;
    if (!bitmap) {
        if (memory)
            DeleteDC(memory);
        paint(item.hDC);
        return;
    }
    const auto old = SelectObject(memory, bitmap);
    SetViewportOrgEx(memory, -item.rcItem.left, -item.rcItem.top, nullptr);
    paint(memory);
    SetViewportOrgEx(memory, 0, 0, nullptr);
    BitBlt(item.hDC, item.rcItem.left, item.rcItem.top, w, h, memory, 0, 0, SRCCOPY);
    SelectObject(memory, old);
    DeleteObject(bitmap);
    DeleteDC(memory);
}

// Everything the transport dock paints. Engine updates that leave this unchanged do not repaint the dock.
struct TransportKey {
    bool hasMedia{}, paused{}, muted{}, seekable{}, hasVideo{}, partialUrl{}, waiting{}, touch{}, locked{};
    bool fullscreen{}, liveStream{};
    long long clock{}, duration{}, railPixel{}, availablePixel{};
    int volume{};
    lp::MediaRange range;
    std::wstring rate, decoder;
    lp::ui::Action hot{}, focus{};
    bool operator==(const TransportKey &) const = default;
};
// Inputs of the accessible names and enabled states that refresh() maintains.
struct ControlTextKey {
    std::wstring title, decoder;
    bool eof{}, paused{}, loaded{}, muted{}, maximized{}, fullscreen{}, seekable{}, volumeLocked{},
        rateAvailable{};
    bool operator==(const ControlTextKey &) const = default;
};
struct RegionKey {
    int width{}, height{};
    UINT dpi{};
    bool islands{};
    std::array<RECT, 2> parts{};
    bool operator==(const RegionKey &o) const {
        return width == o.width && height == o.height && dpi == o.dpi && islands == o.islands &&
               std::equal(parts.begin(), parts.end(), o.parts.begin(),
                          [](const RECT &a, const RECT &b) { return EqualRect(&a, &b) != FALSE; });
    }
};

struct App;
struct Control {
    Action action;
    Layer layer;
    const wchar_t *name;
    HWND hwnd{};
    App *app{};
};
struct TouchTarget {
    Action action = Action::None;
    Layer layer = Layer::Canvas;
    RECT screenBounds{};
    bool picture = false;
};
constexpr bool slider(Action a) { return a == Action::Seek || a == Action::Volume; }
struct App {
    HWND window{}, video{}, canvas{}, top{}, bottom{}, rateBadge{};
    HINSTANCE instance{};
    UINT dpi = 96;
    lp::VideoGeometry windowGeometry{};
    double preferredAreaDip = defaultWindowAreaDip;
    bool placementPending{}, placementPosted{}, interactiveMove{}, draggedSize{};
    bool trimPending{}; // A restored resize the player did not make; see applyPlacement().
    bool fullscreen{}, titleVisible = true, transportVisible = true, popup{}, keyboardFocus{}, scrubbing{};
    bool videoPressed{}, restoreClick{}, originalPause{}, initialProfile = true;
    ULONGLONG interaction{};
    POINT pointer{LONG_MIN, LONG_MIN};
    POINT clickPoint{};
    lp::ui::TouchContacts contacts;
    TouchTarget touchTarget;
    UINT32 firstContact{};
    bool firstCouldToggle{}, touchRestore{}, touchOriginalPause{};
    // Side double-tap seeking: the side of the last seek (-1 back, +1 forward), its contact time and the
    // running total shown while further taps on that side continue the streak.
    int seekStreak{}, seekStreakSeconds{};
    DWORD seekStreakAt{};
    // Timeline drags slow down as the pointer moves away from the rail (fine_scrub.hpp).
    lp::ui::FineScrub fineScrub;
    double scrubRateShown = 1;
    lp::ui::HintToast hint;
    // One-finger vertical swipes over the picture: brightness on the left, volume on the right.
    lp::ui::SwipeKind swipe = lp::ui::SwipeKind::None;
    lp::ui::TouchPoint swipeStart{};
    double swipeAnchorY{}, swipeY{}, swipeBase{};
    bool swipeBased{}; // The level the swipe starts from is known.
    int swipeLast = -1;
    bool touchBrightnessReleased{};
    std::unique_ptr<lp::ScreenBrightness> brightness;
    void swipeMove(lp::ui::TouchPoint point);
    void endSwipe(bool released = false);
    void brightnessResult(WPARAM result, LPARAM packed);
    unsigned brightnessSwipeId{}; // Tags brightness requests; see ScreenBrightness::tag().
    HMONITOR touchBrightnessMonitor{};
    enum class RightDrag { None, Pending, Level, Seek, Unavailable };
    struct {
        RightDrag drag = RightDrag::None;
        bool held{}, suppressUp{};
        POINT start{}, at{};
        HMONITOR monitor{};
        lp::ui::MouseDragLevel level;
        double seekPosition{}, velocity{};
        bool resume{}; // The scan started during playback; see keepScanPlaying().
        int lastLevel = -1;
        ULONGLONG seekTick{};
    } right;
    lp::ui::WheelDetents wheel;
    uint64_t seekGesture{};
    bool startRightDrag(POINT at);
    void moveRightDrag(POINT at);
    bool releaseRightDrag(POINT at);
    void cancelRightDrag();
    void updateRightLevel();
    void updateRightSeek();
    void keepScanPlaying();
    void volumeGesture(int level);
    std::wstring canvasMessage; // Message last painted on the canvas while no source is loaded.
    // Mouse drag on a loaded picture moves the window.
    bool dragPicture(POINT at);
    // Taskbar thumbnail buttons (taskbar_buttons.hpp).
    lp::TaskbarButtons taskbar;
    UINT taskbarCreated{};
    lp::TaskbarModel taskbarModel() const;
    unsigned taskbarBits = ~0u; // Availability and play state last sent; see updateTaskbar().
    void updateTaskbar();
    void showHint(const std::wstring &text, int keysOf = 0, const std::wstring &trail = {},
                  bool nearDock = false);
    void beginScrub(double fraction, double x);
    double scrubFraction(double x, double absolute, double distancePixels, double railPixels);
    void zoomHint(double previousZoom);
    void skipHint(int item);
    lp::ViewTransform desiredView{}, pinchStart{};
    POINT touchOrigin{}, mouseAtTouch{};
    std::optional<POINT> contextPoint;
    WINDOWPLACEMENT previous{sizeof(WINDOWPLACEMENT), 0, 0, {}, {}, {}};
    lp::PlayerState state;
    View view;
    std::unique_ptr<lp::Engine> engine;
    std::unique_ptr<lp::FolderScanner> folderScanner;
    lp::ui::PlaylistPanel playlist;
    lp::ui::SpeedPanel speedPanel;
    lp::ui::InspectorPanel inspector;
    lp::ui::UrlPanel urlPanel;
    std::unique_ptr<lp::ui::TimelinePreview> preview;
    ULONGLONG deferPreviewUntil{};
    lp::FolderListing folder;
    enum class FolderRequest { CurrentFile, OpenFolder, Neighbor, SingleFile, ExplicitList, ExplicitItem };
    FolderRequest folderRequest{};
    uint64_t pendingFolderId{};
    std::optional<size_t> pendingNeighbor;
    std::wstring currentPath;
    Background<lp::CameraList> cameras;
    unsigned cameraRevision{};
    Background<std::wstring> pastedAddress;
    std::optional<DWORD> requestedPaste;
    DWORD readingPaste{};
    Background<std::wstring> repair;
    lp::ui::ShortcutProfile shortcuts = lp::ui::parseShortcuts(lp::ui::defaultShortcuts).profile;
    Background<lp::ui::ShortcutResult> keyJob;
    std::wstring subtitleLanguage;           // Saved preferred subtitle language, or empty.
    std::vector<std::wstring> menuLanguages; // Language choices in the last built menu.
    std::vector<std::wstring> subtitleLanguageChoices() const;
    void chooseSubtitleLanguage(std::wstring language);
    bool closeAfterModal{}, closing{};
    lp::AudioOutputSettings audioSettings;
    int scrubTipsShown = 0;
    ULONGLONG shutdownStarted{};
    UINT hoverInterval{};
    bool allowGlass{}, canComposite{};
    std::optional<bool> glassActive;
    ULONGLONG pointerMovedAt{};
    std::array<Backbuffer, static_cast<size_t>(Layer::RateBadge) + 1> buffers{};
    std::optional<TransportKey> paintedTransport;
    // Minimized windows paint nothing. Their planes are marked stale and repainted once on restore.
    bool minimized{};
    bool positionInterest = true; // Last value sent to Engine::setPositionInterest.
    void updatePositionInterest();
    std::optional<ControlTextKey> appliedText;
    std::optional<RegionKey> titleRegion;
    SIZE dockRegion{}, badgeRegion{};
    UINT regionDpi{};
    std::wstring localMessage;
    std::wstring captureFolder;
    ULONGLONG feedbackUntil{}, lastRepeat{};
    unsigned sourceRevision{};
    unsigned heldStopKey{};
    Control floatingSpeed{Action::Speed, Layer::RateBadge, L"Playback speed"};
    std::array<Control, 14> controls{{{Action::Open, Layer::Canvas, L"Open file"},
                                      {Action::OpenMenu, Layer::Title, L"Player menu"},
                                      {Action::Minimize, Layer::Title, L"Minimize"},
                                      {Action::Maximize, Layer::Title, L"Maximize"},
                                      {Action::Close, Layer::Title, L"Close player"},
                                      {Action::Seek, Layer::Transport, L"Seek"},
                                      {Action::Speed, Layer::Transport, L"Playback speed"},
                                      {Action::Back, Layer::Transport, L"Back 5 seconds"},
                                      {Action::PlayPause, Layer::Transport, L"Play"},
                                      {Action::Forward, Layer::Transport, L"Forward 5 seconds"},
                                      {Action::Mute, Layer::Transport, L"Mute"},
                                      {Action::Volume, Layer::Transport, L"Volume"},
                                      {Action::Decoder, Layer::Transport, L"Decoder details"},
                                      {Action::Fullscreen, Layer::Transport, L"Fullscreen"}}};
    HWND plane(Layer l) const {
        return l == Layer::Canvas      ? canvas
               : l == Layer::Title     ? top
               : l == Layer::RateBadge ? rateBadge
                                       : bottom;
    }
    const Popup *activeMenu{};
    int trackMenu(const Popup &menu, UINT align, POINT at);
    void modalEnded();
    Control *control(Action a) {
        for (auto &b : controls)
            if (a == b.action)
                return &b;
        return nullptr;
    }
    bool init();
    void schedulePlacement();
    void applyPlacement();
    void setWindowSize(Id preset);
    lp::ui::WindowAspect sizing(RECT work) const {
        const auto minimum = lp::ui::minimumWindowDip;
        return {windowGeometry.aspect(),
                {dip(minimum.cx, dpi), dip(minimum.cy, dpi)},
                {width(work), height(work)},
                {windowGeometry.displayWidth, windowGeometry.displayHeight},
                windowGeometry.rasterHeight};
    }
    double preferredArea() const {
        const double scale = dpi / 96.0;
        return preferredAreaDip * scale * scale;
    }
    void layout();
    void layoutTitle(bool raise = true);
    void invalidatePlane(HWND plane);
    void draw(HWND, Layer, HDC, const RECT *part = nullptr);
    void compose(HWND, Layer);
    void drawControl(const Control &, HDC);
    void setPressed(Action);
    void updateAppearance();
    void updateWindowCorners() const;
    void updateGlass();
    void refresh();
    bool videoOnScreen() const { return state.loaded && state.hasVideo; }
    bool volumeLocked() const { return state.loaded && state.passthroughActive; }
    void reveal(Layer layer = Layer::Transport);
    void showBars(bool title, bool transport);
    void updateRateBadge();
    void tick();
    void scheduleHover();
    void tasks();
    void invalidateTransport();
    void setAudioOutput(lp::AudioOutputSettings);
    void command(int, int steps = 1);
    const wchar_t *unavailable(const Entry &) const;
    void feedback(std::wstring);
    void framing(int, std::optional<POINT> = {}, double steps = 1);
    void reviewMenu(Popup &);
    void addSpeedItems(Popup &) const;
    void open(const std::wstring &);
    void openFiles(std::vector<std::wstring>);
    void startPasteRead();
    void playUrl(std::wstring, bool earlyPlayback, bool keepPanel);
    void selectFile(size_t);
    void refreshPlaylist(bool opening = false);
    void playFile(const std::wstring &);
    void clearFolder();
    void scanFolder(const std::wstring &, FolderRequest);
    void acceptFolder();
    std::optional<size_t> neighbor(Id) const;
    void cameraMenu(const lp::CameraList &);
    void showMenu(Action);
    void updateSlider(Control &, int, bool);
    void setSlider(Action, double, bool, uint64_t gesture = 0);
    void previewAt(double);
    TouchTarget targetAt(POINT);
    bool emptyCanvasCaption(POINT);
    bool pointerMessage(UINT, WPARAM);
    bool compatibilityMouse(UINT, WPARAM = 0);
    void touchHold(DWORD);
    void clearContacts();
    void resetSourceView(bool keepUrlPanel = false);
    void adjust(Control &, int);
    void toggleFullscreen();
    void tab(bool);
    bool key(UINT, bool, bool, bool, bool);
};

// Marks a modal UI loop (menu, dialog, message box). Restores the previous state even when the modal
// code throws, and runs deferred work (close requests, finished background tasks) once the outermost
// modal loop has returned.
class ModalScope {
  public:
    explicit ModalScope(App &app) : app_(app), previous_(std::exchange(app.popup, true)) {
        app_.requestedPaste.reset();
    }
    ~ModalScope() {
        app_.popup = previous_;
        if (!previous_) {
            try {
                app_.modalEnded();
            } catch (...) {
            }
        }
    }
    ModalScope(const ModalScope &) = delete;
    ModalScope &operator=(const ModalScope &) = delete;

  private:
    App &app_;
    bool previous_;
};
int App::trackMenu(const Popup &menu, UINT align, POINT at) {
    const auto previous = std::exchange(activeMenu, &menu);
    int selected = 0;
    try {
        ModalScope modal(*this);
        selected = menu.track(window, align, at);
    } catch (...) {
        activeMenu = previous;
        throw;
    }
    activeMenu = previous;
    return selected;
}
void App::modalEnded() {
    if (!window || !IsWindow(window))
        return;
    setPressed(Action::None);
    if (closeAfterModal) {
        closeAfterModal = false;
        PostMessageW(window, WM_CLOSE, 0, 0);
        return;
    }
    if (keyJob.ready() || repair.ready() || cameras.ready() || pastedAddress.ready())
        PostMessageW(window, taskReady, 0, 0);
}

int resizeEdge(App &a, POINT p) {
    if (a.fullscreen || IsZoomed(a.window))
        return HTCLIENT;
    RECT r{};
    GetWindowRect(a.window, &r);
    int margin = dip(6, a.dpi);
    bool l = p.x < r.left + margin, t = p.y < r.top + margin, b = p.y >= r.bottom - margin,
         right = p.x >= r.right - margin;
    if (t)
        return l ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
    if (b)
        return l ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
    return l ? HTLEFT : right ? HTRIGHT : HTCLIENT;
}

TouchTarget App::targetAt(POINT screen) {
    // Resolve the contact before switching layouts. A first touch can land on a mouse-sized control.
    RECT badge{};
    if (IsWindowVisible(rateBadge) && GetWindowRect(rateBadge, &badge) && PtInRect(&badge, screen))
        return {Action::Speed, Layer::RateBadge, badge, false};
    for (auto &b : controls) {
        RECT rect{};
        if (IsWindowVisible(b.hwnd) && GetWindowRect(b.hwnd, &rect) && PtInRect(&rect, screen))
            return {IsWindowEnabled(b.hwnd) ? b.action : Action::None, b.layer, rect, false};
    }
    POINT local = screen;
    ScreenToClient(window, &local);
    auto size = client(window);
    auto titleArea = lp::ui::band(Layer::Title, width(size), height(size), dpi, view);
    if (PtInRect(&titleArea, local)) {
        const auto islands = lp::ui::titleIslands(width(titleArea), height(titleArea), dpi, view);
        const bool onTitle = std::any_of(islands.begin(), islands.end(),
                                         [local](const RECT &r) { return PtInRect(&r, local) != FALSE; });
        if (!videoOnScreen() || onTitle || local.y < dip(12, dpi))
            return {Action::None, Layer::Title, {}, false};
    }
    RECT dock{};
    if (transportVisible && GetWindowRect(bottom, &dock) && PtInRect(&dock, screen))
        return {Action::None, Layer::Transport, {}, false};
    return {Action::None, Layer::Canvas, {}, videoOnScreen() && PtInRect(&size, local)};
}

bool App::emptyCanvasCaption(POINT screen) {
    if (fullscreen || state.loaded || state.loading || !canvas)
        return false;
    const auto target = targetAt(screen);
    return target.layer == Layer::Canvas && target.action == Action::None;
}

void App::clearContacts() {
    cancelRightDrag();
    wheel = {};
    if (preview)
        preview->hide();
    contacts.reset();
    endSwipe();
    firstContact = 0;
    setPressed(Action::None);
    touchRestore = false;
    seekStreak = 0;
    if (scrubbing && view.touch) {
        scrubbing = false;
        refresh();
    }
}
void App::resetSourceView(bool keepUrlPanel) {
    speedPanel.hide(lp::ui::SpeedPanel::FocusAfterHide::Window);
    if (!keepUrlPanel)
        urlPanel.hide();
    clearContacts();
    preview->reset();
    deferPreviewUntil = 0;
    if (scrubbing) {
        scrubbing = false;
        if (GetCapture() == control(Action::Seek)->hwnd || GetCapture() == control(Action::Volume)->hwnd)
            ReleaseCapture();
    }
    ++sourceRevision;
    feedbackUntil = 0;
    heldStopKey = 0;
    view.notice.clear();
    localMessage.clear();
    desiredView = {};
    pinchStart = {};
}
bool App::startRightDrag(POINT at) {
    if (popup || closing || contacts.active() || videoPressed || GetCapture())
        return false;
    POINT screen = at;
    ClientToScreen(window, &screen);
    cancelRightDrag();
    right.suppressUp = false;
    if (!targetAt(screen).picture)
        return false;
    SetFocus(window);
    SetCapture(window);
    if (GetCapture() != window)
        return false;
    right = {};
    right.held = true;
    right.suppressUp = true;
    right.drag = RightDrag::Pending;
    right.start = right.at = at;
    right.monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    right.level = {brightness && at.x < width(client(window)) / 2.0, view.volume};
    endSwipe(); // A released touch may still be waiting for its brightness read.
    return true;
}

void App::cancelRightDrag() {
    if (right.drag == RightDrag::Level && right.level.usesPanel()) {
        ++brightnessSwipeId;
        if (brightness)
            brightness->cancel();
    }
    const bool captured = right.held && GetCapture() == window;
    const bool suppressUp = right.suppressUp;
    if (right.drag == RightDrag::Seek)
        KillTimer(window, mouseSeekTimer);
    right = {};
    right.suppressUp = suppressUp;
    if (captured)
        ReleaseCapture();
}

void App::volumeGesture(int level) {
    setSlider(Action::Volume, level / 100.0, true);
    showHint(L"Volume " + std::to_wstring(level) + L"%" + (state.muted ? L" (muted)" : L""));
}

void App::updateRightLevel() {
    if (!right.level.usesPanel() && volumeLocked()) {
        feedback(passthroughVolumeNotice);
        right.drag = RightDrag::Unavailable;
        return;
    }
    const double travel = std::max<double>(dip(200, dpi), height(client(window)) * 0.75);
    const auto level = right.level.at(right.start.y, right.at.y, travel);
    if (!level || right.lastLevel == *level)
        return;
    right.lastLevel = *level;
    if (right.level.usesPanel())
        brightness->set(right.monitor, *level, brightnessSwipeId);
    else
        volumeGesture(*level);
}

void App::moveRightDrag(POINT at) {
    if (!right.held)
        return;
    if (popup || !videoOnScreen() || GetCapture() != window ||
        MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST) != right.monitor) {
        cancelRightDrag();
        return;
    }
    const auto box = client(window);
    const double dx = double(at.x) - right.start.x;
    const double threshold = dip(8, dpi);
    right.at = at;
    if (right.drag == RightDrag::Pending) {
        const auto axis = lp::ui::mouseDragAxis(dx, double(at.y) - right.start.y, threshold);
        if (axis == lp::ui::MouseDragAxis::Pending)
            return;
        if (axis == lp::ui::MouseDragAxis::Horizontal) {
            if (!view.seekable || state.camera || !SetTimer(window, mouseSeekTimer, 90, nullptr)) {
                right.drag = RightDrag::Unavailable;
                return;
            }
            right.drag = RightDrag::Seek;
            right.resume = !state.paused && !state.eof;
            ++seekGesture;
        } else {
            right.drag = RightDrag::Level;
            if (right.level.usesPanel())
                brightness->refreshForMouse(right.monitor, ++brightnessSwipeId);
        }
    }
    if (right.drag == RightDrag::Seek) {
        const double velocity = lp::ui::shuttleVelocity(dx, width(box), threshold);
        // Playback continues in the neutral zone. Resume scrubbing from the current clock.
        if (right.velocity == 0 && velocity != 0) {
            right.seekPosition = engine->position();
            right.seekTick = GetTickCount64();
        }
        right.velocity = velocity;
    } else if (right.drag == RightDrag::Level)
        updateRightLevel();
}

void App::updateRightSeek() {
    if (right.drag != RightDrag::Seek || !right.held)
        return;
    if (!view.seekable || state.camera || popup || GetFocus() != window || GetCapture() != window) {
        cancelRightDrag();
        return;
    }
    if (right.velocity == 0)
        return;
    const auto now = GetTickCount64();
    const double seconds = std::min<ULONGLONG>(now - right.seekTick, 250) / 1000.0;
    right.seekTick = now;
    const double end = state.partialUrl ? std::min(state.duration, state.availableUntil) : state.duration;
    const double target = std::clamp(right.seekPosition + seconds * right.velocity, 0.0, end);
    if (target != right.seekPosition) {
        right.seekPosition = target;
        setSlider(Action::Seek, target / state.duration, true, seekGesture);
        keepScanPlaying();
    }
}

// Reaching the end of a local file pauses it (keep-open). A scan that started during playback and then moves
// back from the end, or is released short of it, continues playing instead of staying paused there.
void App::keepScanPlaying() {
    const double end = state.partialUrl ? std::min(state.duration, state.availableUntil) : state.duration;
    if (right.resume && right.seekTick && (state.paused || state.eof) && right.seekPosition < end - 0.25)
        engine->setPaused(false);
}

bool App::releaseRightDrag(POINT at) {
    if (!right.suppressUp)
        return false;
    right.suppressUp = false;
    if (!right.held)
        return true;
    moveRightDrag(at);
    if (!right.held)
        return true;
    if (right.drag == RightDrag::Seek) {
        updateRightSeek();
        KillTimer(window, mouseSeekTimer);
        keepScanPlaying();
    }
    const bool menu = right.drag == RightDrag::Pending;
    right.held = false;
    // A quick vertical drag can finish before the baseline or first write arrives. Keep its tag
    // until that reply, but invalidate it on any subsequent gesture, source change or focus loss.
    if (right.drag != RightDrag::Level || !right.level.usesPanel())
        right.drag = RightDrag::None;
    if (GetCapture() == window)
        ReleaseCapture();
    if (menu) {
        ClientToScreen(window, &at);
        contextPoint = at;
        command(id(Action::OpenMenu));
    }
    return true;
}

void App::endSwipe(bool released) {
    if (released && swipe == lp::ui::SwipeKind::Brightness) {
        touchBrightnessReleased = true;
    } else if (swipe == lp::ui::SwipeKind::Brightness || touchBrightnessReleased) {
        ++brightnessSwipeId;
        touchBrightnessReleased = false;
        if (brightness)
            brightness->cancel();
    }
    swipe = lp::ui::SwipeKind::None;
}
// Bilibili-style levels: the side where the finger landed picks brightness or volume once the motion is
// clearly vertical. Up raises the level. A full range takes three quarters of the window height.
void App::swipeMove(lp::ui::TouchPoint point) {
    using lp::ui::SwipeKind;
    if (popup) {
        // A long press opened the menu. The finger now belongs to the menu, not to a level.
        endSwipe();
        return;
    }
    const auto box = client(window);
    swipeY = point.y;
    if (swipe == SwipeKind::Pending) {
        const double dragX = std::max(dip(8, dpi), GetSystemMetricsForDpi(SM_CXDRAG, dpi));
        const double dragY = std::max(dip(8, dpi), GetSystemMetricsForDpi(SM_CYDRAG, dpi));
        swipe = lp::ui::classifySwipe(swipeStart, point, width(box), dragX, dragY);
        if (swipe == SwipeKind::Pending || swipe == SwipeKind::None)
            return;
        touchRestore = false;
        swipeLast = -1;
        swipeAnchorY = point.y;
        swipeBased = false;
        if (swipe == SwipeKind::Volume) {
            if (volumeLocked()) {
                feedback(passthroughVolumeNotice);
                swipe = SwipeKind::None;
                return;
            }
            swipeBase = view.volume;
            swipeBased = true;
        } else if (brightness) {
            // Windows may have changed the brightness since the last swipe. Start from its current level.
            // Results carry this swipe's number, so a late answer to an earlier swipe is ignored.
            touchBrightnessMonitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
            swipeAnchorY = swipeStart.y;
            brightness->refresh(touchBrightnessMonitor, ++brightnessSwipeId);
        }
    }
    if (!swipeBased)
        return;
    const double travel = std::max<double>(dip(200, dpi), height(box) * 0.75);
    const int level = lp::ui::swipeLevel(swipeBase, swipeAnchorY, point.y, travel);
    if (level == swipeLast)
        return;
    swipeLast = level;
    if (swipe == SwipeKind::Volume) {
        if (volumeLocked()) {
            // Passthrough started during the swipe. The receiver owns volume from here on.
            feedback(passthroughVolumeNotice);
            endSwipe();
            return;
        }
        // Continuous values take the volume slider's path, as a slider drag does.
        volumeGesture(level);
    } else if (brightness) {
        // The hint follows the level Windows confirms; see brightnessResult().
        if (MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST) == touchBrightnessMonitor)
            brightness->set(touchBrightnessMonitor, level, brightnessSwipeId);
        else
            endSwipe();
    }
}
void App::brightnessResult(WPARAM result, LPARAM packed) {
    // Only the current or just-finished brightness swipe may show a result.
    if (lp::ScreenBrightness::tag(packed) != brightnessSwipeId)
        return;
    const int level = lp::ScreenBrightness::level(packed);
    if (right.drag == RightDrag::Level && right.level.usesPanel()) {
        if (MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST) != right.monitor || !videoOnScreen() ||
            popup || GetFocus() != window) {
            cancelRightDrag();
            return;
        }
        if (result != lp::ScreenBrightness::Level) {
            if (brightness)
                brightness->cancel();
            ++brightnessSwipeId;
            if (right.level.awaitingPanel()) {
                // No usable panel for this display: the whole drag controls volume instead.
                right.level.panelResult(std::nullopt);
                right.lastLevel = -1;
                updateRightLevel();
                if (!right.held)
                    right.drag = RightDrag::None;
            } else {
                // The drag already adjusts brightness. Keep its target for the whole gesture: stop here
                // rather than turning the rest of the movement into a volume jump.
                showHint(L"Windows didn't change the brightness");
                right.drag = right.held ? RightDrag::Unavailable : RightDrag::None;
            }
        } else if (right.level.awaitingPanel()) {
            right.level.panelResult(level);
            right.lastLevel = level;
            updateRightLevel();
            if (!right.held && right.lastLevel == level)
                right.drag = RightDrag::None;
        } else {
            showHint(L"Brightness " + std::to_wstring(level) + L"%");
            if (!right.held && right.lastLevel == level)
                right.drag = RightDrag::None;
        }
        return;
    }
    const bool brightnessSwipe = swipe == lp::ui::SwipeKind::Brightness;
    if ((!brightnessSwipe && !touchBrightnessReleased) ||
        MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST) != touchBrightnessMonitor)
        return;
    if (result == lp::ScreenBrightness::Level) {
        if (!swipeBased) {
            // Include motion while the WMI baseline read was in flight, even for a short released swipe.
            swipeBase = level;
            swipeBased = true;
            const double travel = std::max<double>(dip(200, dpi), height(client(window)) * 0.75);
            swipeLast = lp::ui::swipeLevel(level, swipeAnchorY, swipeY, travel);
            if (swipeLast != level) {
                brightness->set(touchBrightnessMonitor, swipeLast, brightnessSwipeId);
                return;
            }
        }
        if (!brightnessSwipe && swipeLast == level)
            touchBrightnessReleased = false;
        showHint(L"Brightness " + std::to_wstring(level) + L"%");
        return;
    }
    showHint(result == lp::ScreenBrightness::Unavailable ? L"Brightness can't be changed on this display"
                                                         : L"Windows didn't change the brightness");
    endSwipe();
}
bool App::dragPicture(POINT at) {
    if (fullscreen || (std::abs(at.x - clickPoint.x) < GetSystemMetricsForDpi(SM_CXDRAG, dpi) &&
                       std::abs(at.y - clickPoint.y) < GetSystemMetricsForDpi(SM_CYDRAG, dpi)))
        return false;
    // A picture larger than the window (zoomed, or Actual size) keeps plain drags for panning
    // (KEYBOARD_SHORTCUTS 4.3). Pan availability is exactly "beyond fit" in either direction.
    for (const int pan : {panLeft, panUp})
        if (const auto *entry = find(pan); entry && !unavailable(*entry))
            return false;
    videoPressed = false;
    restoreClick = false;
    ReleaseCapture();
    RECT frame{};
    // The drag threshold has already been crossed. Keep the press point under the pointer. Maximized and
    // snapped windows are left to the move loop, which restores their earlier size as a title drag does.
    if (!IsZoomed(window) && !arranged(window) && GetWindowRect(window, &frame))
        SetWindowPos(window, nullptr, frame.left + at.x - clickPoint.x, frame.top + at.y - clickPoint.y, 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    POINT cursor{};
    GetCursorPos(&cursor);
    // Windows' own move loop, as for the title bar: snapping, drag to restore, and Esc to cancel.
    SendMessageW(window, WM_SYSCOMMAND, SC_MOVE | HTCAPTION, MAKELPARAM(cursor.x, cursor.y));
    return true;
}
lp::TaskbarModel App::taskbarModel() const {
    const auto available = [this](int item) {
        const auto *entry = find(item);
        return entry && !unavailable(*entry);
    };
    const auto label = [](int item) {
        const auto *entry = find(item);
        return entry ? std::wstring(entry->label) : std::wstring{};
    };
    lp::TaskbarInputs in;
    in.previous = previousFile;
    in.back = seekBack;
    in.playPause = playPause;
    in.forward = seekNext;
    in.next = nextFile;
    in.previousTip = label(previousFile);
    in.backTip = label(seekBack);
    in.forwardTip = label(seekNext);
    in.nextTip = label(nextFile);
    in.previousAvailable = available(previousFile);
    in.backAvailable = available(seekBack);
    in.playAvailable = available(playPause);
    in.forwardAvailable = available(seekNext);
    in.nextAvailable = available(nextFile);
    in.playing = state.loaded && !state.paused && !state.eof;
    return lp::taskbarModel(in);
}
// Runs on every state change. Six flags decide whether the taskbar needs new buttons, so steady playback
// costs a few comparisons and no allocation.
void App::updateTaskbar() {
    if (!taskbar.active())
        return;
    const auto available = [this](int item) {
        const auto *entry = find(item);
        return entry && !unavailable(*entry);
    };
    const bool playing = state.loaded && !state.paused && !state.eof;
    const unsigned bits = (available(previousFile) ? 1u : 0u) | (available(seekBack) ? 2u : 0u) |
                          (available(playPause) ? 4u : 0u) | (available(seekNext) ? 8u : 0u) |
                          (available(nextFile) ? 16u : 0u) | (playing ? 32u : 0u);
    if (bits == taskbarBits)
        return;
    // Remember the flags only once Windows took the update, so a refused one is retried.
    if (taskbar.update(taskbarModel()))
        taskbarBits = bits;
}
void App::touchHold(DWORD time) {
    if (popup || !contacts.hold(time))
        return;
    endSwipe(); // The held finger opens the menu; it must not become a level change afterwards.
    touchRestore = false;
    contextPoint = touchOrigin;
    PostMessageW(window, runCommand, id(Action::OpenMenu), 0);
}
bool App::pointerMessage(UINT message, WPARAM wp) {
    if (message != WM_POINTERDOWN && message != WM_POINTERUPDATE && message != WM_POINTERUP &&
        message != WM_POINTERCAPTURECHANGED)
        return false;
    const auto contact = static_cast<UINT16>(GET_POINTERID_WPARAM(wp));
    if (message == WM_POINTERCAPTURECHANGED) {
        contacts.cancel(contact);
        if (contact == firstContact) {
            firstContact = 0;
            endSwipe();
            setPressed(Action::None);
            if (scrubbing && view.touch) {
                scrubbing = false;
                preview->hide();
                refresh();
            }
        }
        return false;
    }
    POINTER_INFO info{};
    if (!GetPointerInfo(contact, &info) || info.pointerType != PT_TOUCH)
        return false;
    if ((info.pointerFlags & POINTER_FLAG_CANCELED) != 0) {
        contacts.cancel(contact);
        if (contact == firstContact) {
            firstContact = 0;
            endSwipe();
            setPressed(Action::None);
            if (scrubbing) {
                scrubbing = false;
                preview->hide();
                refresh();
            }
        }
        touchRestore = false;
        return true;
    }

    const POINT screen = info.ptPixelLocation;
    POINT local = screen;
    ScreenToClient(window, &local);
    const lp::ui::TouchPoint point{static_cast<double>(local.x), static_cast<double>(local.y)};
    if (message == WM_POINTERDOWN) {
        cancelRightDrag();
        if (!contacts.active())
            endSwipe();
        const auto target = targetAt(screen);
        const bool first = !contacts.active();
        if (first) {
            firstContact = contact;
            touchTarget = target;
            touchOrigin = screen;
            firstCouldToggle = transportVisible;
            keyboardFocus = false;
            view.focus = view.hot = Action::None;
            restoreClick = false;
            SetFocus(window);
            setPressed(target.action);
            // A finger on the playing picture may become a brightness or volume swipe.
            swipe = target.picture && target.action == Action::None && videoOnScreen()
                        ? lp::ui::SwipeKind::Pending
                        : lp::ui::SwipeKind::None;
            swipeStart = point;
        }
        const lp::ui::TouchLimits limits{
            static_cast<double>(std::max(dip(8, dpi), GetSystemMetricsForDpi(SM_CXDRAG, dpi))),
            static_cast<double>(std::max(dip(8, dpi), GetSystemMetricsForDpi(SM_CYDRAG, dpi))),
            static_cast<double>(std::max(dip(12, dpi), GetSystemMetricsForDpi(SM_CXDOUBLECLK, dpi) / 2)),
            static_cast<double>(std::max(dip(12, dpi), GetSystemMetricsForDpi(SM_CYDOUBLECLK, dpi) / 2)),
            GetDoubleClickTime(),
            650};
        // Reserve separate identities for the picture and inactive panel space.
        auto identity = target.picture ? 1u
                                       : 2u + static_cast<unsigned>(target.layer) * 32u +
                                             static_cast<unsigned>(target.action);
        contacts.down(contact, point, info.dwTime, identity, target.picture, limits);
        scheduleHover(); // Long-press detection is polled by tick(); use the interactive rate at once.
        GetCursorPos(&mouseAtTouch);
        if (!view.touch) {
            view.touch = true;
            layout();
        }
        if (first) {
            // Keep a floating button under the contact until its click is committed.
            if (target.layer != Layer::RateBadge)
                reveal(target.layer == Layer::Title ? Layer::Title : Layer::Transport);
            // Keep the original rail for the entire drag, even if the touch layout moved it.
            if (slider(target.action)) {
                scrubbing = true;
                const double at = static_cast<double>(screen.x - target.screenBounds.left) /
                                  std::max(1, width(target.screenBounds) - 1);
                if (target.action == Action::Seek)
                    beginScrub(at, screen.x);
                setSlider(target.action, at, false);
            }
        } else {
            endSwipe(); // A second finger starts a pinch, never a level change.
            setPressed(Action::None);
            if (contacts.transform())
                pinchStart = desiredView;
            touchRestore = false;
            if (scrubbing) {
                scrubbing = false;
                preview->hide();
                refresh();
            }
        }
        return true;
    }
    if (!contacts.active())
        return true;
    contacts.move(contact, point);
    const bool single = contacts.single(contact) && contact == firstContact;
    const bool dragging = single && scrubbing && slider(touchTarget.action);
    if (single && !dragging && swipe != lp::ui::SwipeKind::None)
        swipeMove(point);
    const int railPixels = std::max(1, width(touchTarget.screenBounds) - 1);
    double fraction =
        dragging ? static_cast<double>(screen.x - touchTarget.screenBounds.left) / railPixels : 0;
    if (dragging && touchTarget.action == Action::Seek)
        // Sliding the finger up (or down) away from the rail slows the scrub.
        fraction = scrubFraction(
            screen.x, fraction,
            screen.y - (touchTarget.screenBounds.top + touchTarget.screenBounds.bottom) / 2.0, railPixels);
    if (auto motion = contacts.transform()) {
        const auto box = client(window);
        const double before = desiredView.zoom;
        desiredView = lp::ui::touchViewTransform(
            pinchStart, *motion, {static_cast<double>(width(box)), static_cast<double>(height(box))},
            state.videoGeometry.aspect(), state.videoGeometry.displayHeight);
        engine->setViewTransform(desiredView);
        zoomHint(before);
    } else if (dragging) {
        setSlider(touchTarget.action, fraction, message == WM_POINTERUP);
    }
    if (message == WM_POINTERUPDATE)
        return true;
    if (single)
        touchHold(info.dwTime);
    const auto clientBoundsForTouch = client(window);
    const bool inside = touchTarget.picture                  ? targetAt(screen).picture
                        : touchTarget.action == Action::None ? PtInRect(&clientBoundsForTouch, local)
                                                             : PtInRect(&touchTarget.screenBounds, screen);
    const auto tap = contacts.up(contact, point, info.dwTime, inside);
    if (contact == firstContact) {
        firstContact = 0;
        endSwipe(true);
        setPressed(Action::None);
    }
    if (dragging)
        scrubbing = false;
    GetCursorPos(&mouseAtTouch);
    interaction = GetTickCount64();
    if (tap == lp::ui::TouchTap::None || !single || dragging)
        return true;
    if (touchTarget.action != Action::None) {
        // Dispatch after the up message returns and Windows releases this contact's implicit capture.
        PostMessageW(window, runCommand, id(touchTarget.action), 0);
    } else if (touchTarget.picture && videoOnScreen()) {
        // Outer thirds seek on double-tap; the middle toggles fullscreen.
        const int third = std::max(1, width(clientBoundsForTouch) / 3);
        const int side = local.x < third ? -1 : local.x >= width(clientBoundsForTouch) - third ? 1 : 0;
        const bool streak =
            side != 0 && side == seekStreak && info.dwTime - seekStreakAt <= GetDoubleClickTime();
        if (side != 0 && (tap == lp::ui::TouchTap::Double || streak)) {
            if (tap == lp::ui::TouchTap::Double && touchRestore)
                engine->setPaused(touchOriginalPause);
            if (!streak)
                seekStreakSeconds = 0;
            const auto action = side < 0 ? Action::Back : Action::Forward;
            const auto *entry = find(id(action));
            const bool allowed = entry && !unavailable(*entry);
            command(id(action));
            seekStreak = allowed ? side : 0;
            seekStreakAt = info.dwTime;
            if (allowed) {
                seekStreakSeconds += transportStepSeconds;
                showHint((side < 0 ? L"Back " : L"Forward ") + std::to_wstring(seekStreakSeconds) + L" s",
                         side < 0 ? seekBack : seekNext, L"on keyboard");
            }
            return true;
        }
        seekStreak = 0;
        if (tap == lp::ui::TouchTap::Double) {
            if (touchRestore)
                engine->setPaused(touchOriginalPause);
            command(id(Action::Fullscreen));
        } else if (firstCouldToggle && !state.eof) {
            touchOriginalPause = state.paused;
            command(id(Action::PlayPause));
            touchRestore = true;
        } else {
            touchRestore = false;
        }
    }
    return true;
}

bool App::compatibilityMouse(UINT message, WPARAM wp) {
    const bool mouse = (message >= WM_MOUSEFIRST && message <= WM_MOUSELAST) || message == WM_NCMOUSEMOVE ||
                       message == WM_NCLBUTTONDOWN;
    if (!mouse || !view.touch)
        return false;
    // A finger on the title's drag area reaches Windows' own move loop, as in other title bars.
    if (message == WM_NCLBUTTONDOWN && wp == HTCAPTION)
        return false;
    INPUT_MESSAGE_SOURCE input{};
    if (GetCurrentInputMessageSource(&input) && input.deviceType == IMDT_TOUCH)
        return true;
    // Windows marks mouse compatibility messages synthesized from a touch contact.
    const auto extra = static_cast<ULONG_PTR>(GetMessageExtraInfo());
    if ((extra & 0xffffff80u) == 0xff515780u)
        return true;
    if (popup)
        return false;
    if (contacts.active())
        return true;
    POINT pos{};
    GetCursorPos(&pos);
    if (message == WM_MOUSEMOVE || message == WM_NCMOUSEMOVE) {
        if (std::abs(pos.x - mouseAtTouch.x) < dip(2, dpi) && std::abs(pos.y - mouseAtTouch.y) < dip(2, dpi))
            return false;
        if (input.deviceType != IMDT_MOUSE && input.deviceType != IMDT_TOUCHPAD &&
            input.deviceType != IMDT_PEN)
            return false;
    }
    view.touch = false;
    touchRestore = false;
    contacts.reset();
    layout();
    return false;
}

LRESULT controlProcImpl(HWND w, UINT m, WPARAM wp, LPARAM lp, DWORD_PTR ref) {
    auto &b = *reinterpret_cast<Control *>(ref);
    auto &a = *b.app;
    if (a.pointerMessage(m, wp) || a.compatibilityMouse(m))
        return 0;
    if (m == WM_MOUSEWHEEL) {
        const POINT screen{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        // A focused native timeline must not consume wheel messages intended for the picture.
        if (b.action != Action::Seek || WindowFromPoint(screen) != w)
            return SendMessageW(a.window, m, wp, lp);
    }
    LRESULT object{};
    if (m == WM_GETOBJECT &&
        lp::accessibility::getObject(w, wp, lp, slider(b.action), b.action == Action::Seek, object))
        return object;
    if (m == WM_NCDESTROY)
        lp::accessibility::detach(w);
    if (m == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(w, &ps);
        a.drawControl(b, dc);
        EndPaint(w, &ps);
        return 0;
    }
    if (m == WM_PRINTCLIENT || (m == WM_PRINT && (lp & PRF_CLIENT))) {
        a.drawControl(b, reinterpret_cast<HDC>(wp));
        return 0;
    }
    if (m == WM_ERASEBKGND)
        return 1;
    if (m == WM_ENABLE) {
        const auto mask = 1u << static_cast<unsigned>(b.action);
        if (wp)
            a.view.disabledControls &= ~mask;
        else {
            a.view.disabledControls |= mask;
            if (a.view.pressed == b.action)
                a.setPressed(Action::None);
        }
        a.invalidatePlane(a.plane(b.layer));
    }
    if (m == WM_SETCURSOR) {
        SetCursor(LoadCursorW(nullptr, IDC_HAND));
        return TRUE;
    }
    if (m == WM_MOUSEMOVE && !a.scrubbing) {
        a.tick();
        if (b.action == Action::Seek && !a.view.touch && !a.popup && GetForegroundWindow() == a.window) {
            TRACKMOUSEEVENT leave{sizeof(leave), TME_LEAVE, w, 0};
            TrackMouseEvent(&leave);
            a.previewAt(static_cast<double>(GET_X_LPARAM(lp)) / std::max(1, width(client(w)) - 1));
        }
    }
    if (m == WM_MOUSELEAVE && b.action == Action::Seek && !a.scrubbing)
        a.preview->hide();
    if (m == WM_SETFOCUS || m == WM_KILLFOCUS) {
        if (m == WM_SETFOCUS)
            a.view.focus = a.keyboardFocus ? b.action : Action::None;
        else if (a.view.focus == b.action)
            a.view.focus = Action::None;
        if (m == WM_KILLFOCUS && a.view.pressed == b.action)
            a.setPressed(Action::None);
        a.invalidatePlane(a.plane(b.layer));
    }
    if (m == BM_SETSTATE && !slider(b.action)) {
        if (wp && IsWindowEnabled(w))
            a.setPressed(b.action);
        else if (a.view.pressed == b.action)
            a.setPressed(Action::None);
    }
    if (m == WM_LBUTTONDOWN) {
        a.keyboardFocus = false;
        a.view.focus = Action::None;
        if (b.layer != Layer::RateBadge)
            a.reveal(b.layer);
        if (slider(b.action)) {
            a.setPressed(b.action);
            SetFocus(b.action == Action::Seek ? a.window : w);
            SetCapture(w);
            a.scrubbing = true;
            if (b.action == Action::Seek)
                a.beginScrub(static_cast<double>(GET_X_LPARAM(lp)) / std::max(1, width(client(w)) - 1),
                             GET_X_LPARAM(lp));
            a.updateSlider(b, GET_X_LPARAM(lp), false);
            return 0;
        }
    }
    // While dragging the timeline, moving the mouse up (or down) away from the rail slows the scrub.
    const auto scrubTo = [&](bool commit) {
        if (b.action != Action::Seek) {
            a.updateSlider(b, GET_X_LPARAM(lp), commit);
            return;
        }
        const auto rail = client(w);
        const int railPixels = std::max(1, width(rail) - 1);
        const double x = GET_X_LPARAM(lp);
        a.setSlider(Action::Seek,
                    a.scrubFraction(x, x / railPixels, GET_Y_LPARAM(lp) - height(rail) / 2.0, railPixels),
                    commit);
    };
    if (m == WM_MOUSEMOVE && slider(b.action) && a.scrubbing && GetCapture() == w) {
        scrubTo(false);
        return 0;
    }
    if (m == WM_LBUTTONUP && slider(b.action) && GetCapture() == w) {
        scrubTo(true);
        a.setPressed(Action::None);
        ReleaseCapture();
        a.scrubbing = false;
        a.reveal();
        return 0;
    }
    if (m == WM_CAPTURECHANGED && a.scrubbing) {
        a.setPressed(Action::None);
        a.scrubbing = false;
        a.preview->hide();
        a.refresh();
    }
    if (m == WM_KEYDOWN && slider(b.action) &&
        (wp == VK_LEFT || wp == VK_RIGHT || wp == VK_UP || wp == VK_DOWN)) {
        if (!(GetKeyState(VK_CONTROL) & 0x8000) && !(GetKeyState(VK_MENU) & 0x8000) &&
            !(GetKeyState(VK_SHIFT) & 0x8000))
            a.adjust(b, wp == VK_RIGHT || wp == VK_UP ? 1 : -1);
        return 0;
    }
    return DefSubclassProc(w, m, wp, lp);
}
// Exceptions must not unwind through user32 callbacks. Each boundary logs and falls back to default
// processing; RAII scopes inside the handlers restore modal and capture state.
void messageFailed(const wchar_t *where) {
    OutputDebugStringW(L"Lightweight Player: a window message handler failed in ");
    OutputDebugStringW(where);
    OutputDebugStringW(L"\n");
}
LRESULT CALLBACK controlProc(HWND w, UINT m, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR ref) {
    try {
        return controlProcImpl(w, m, wp, lp, ref);
    } catch (...) {
        messageFailed(L"a playback control");
        return DefSubclassProc(w, m, wp, lp);
    }
}

LRESULT planeProcImpl(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    auto *a = reinterpret_cast<App *>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (m == WM_NCCREATE) {
        a = static_cast<App *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
        SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(a));
    }
    if (!a)
        return DefWindowProcW(w, m, wp, lp);
    if (a->pointerMessage(m, wp) || a->compatibilityMouse(m))
        return 0;
    Layer layer = w == a->canvas ? Layer::Canvas : w == a->top ? Layer::Title : Layer::Transport;
    if (m == presentChrome) {
        a->compose(w, layer);
        return 0;
    }
    if (m == WM_DRAWITEM) {
        auto *item = reinterpret_cast<const DRAWITEMSTRUCT *>(lp);
        if (item && item->CtlType == ODT_BUTTON) {
            for (const auto &b : a->controls) {
                if (b.hwnd != item->hwndItem)
                    continue;
                if (item->itemState & ODS_SELECTED)
                    a->setPressed(b.action);
                else if (a->view.pressed == b.action && !a->contacts.active())
                    a->setPressed(Action::None);
                a->drawControl(b, item->hDC);
                return TRUE;
            }
        }
    }
    if (m == WM_NOTIFY) {
        auto *item = reinterpret_cast<const NMCUSTOMDRAW *>(lp);
        if (item && item->hdr.code == NM_CUSTOMDRAW && item->dwDrawStage == CDDS_PREPAINT) {
            for (const auto &b : a->controls)
                if (slider(b.action) && b.hwnd == item->hdr.hwndFrom) {
                    a->drawControl(b, item->hdc);
                    return CDRF_SKIPDEFAULT;
                }
        }
    }
    if (m == WM_PAINT) {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(w, &ps);
        a->draw(w, layer, dc);
        EndPaint(w, &ps);
        return 0;
    }
    if (m == WM_PRINTCLIENT) {
        a->draw(w, layer, reinterpret_cast<HDC>(wp));
        return 0;
    }
    if (m == WM_ERASEBKGND)
        return 1;
    if (m == WM_COMMAND || m == WM_HSCROLL || m == WM_MOUSEWHEEL || m == WM_MOUSEMOVE)
        return SendMessageW(a->window, m, wp, lp);
    if (layer == Layer::Canvas &&
        (m == WM_LBUTTONDOWN || m == WM_LBUTTONUP || m == WM_LBUTTONDBLCLK || m == WM_RBUTTONDOWN ||
         m == WM_RBUTTONDBLCLK || m == WM_RBUTTONUP || m == WM_CONTEXTMENU || m == WM_XBUTTONUP))
        return SendMessageW(a->window, m, wp, lp);
    if (layer == Layer::Transport && m == WM_LBUTTONDOWN && a->volumeLocked()) {
        // Disabled Mute/Volume controls pass their clicks to the dock. Explain why they do not respond.
        const POINT at{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        const auto size = client(w);
        for (auto action : {Action::Mute, Action::Volume}) {
            const auto box = lp::ui::bounds(action, layer, width(size), height(size), a->dpi, a->view);
            if (PtInRect(&box, at)) {
                a->feedback(passthroughVolumeNotice);
                return 0;
            }
        }
    }
    if (m == WM_NCHITTEST) {
        const POINT screen{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        // Let the frame supply its native move and resize behavior underneath the empty canvas.
        if (layer == Layer::Title || (layer == Layer::Canvas && !a->state.loaded && !a->fullscreen) ||
            resizeEdge(*a, screen) != HTCLIENT)
            return HTTRANSPARENT;
    }
    return DefWindowProcW(w, m, wp, lp);
}
LRESULT CALLBACK planeProc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    try {
        return planeProcImpl(w, m, wp, lp);
    } catch (...) {
        messageFailed(L"an overlay plane");
        return m == WM_NCCREATE ? FALSE : DefWindowProcW(w, m, wp, lp);
    }
}

bool savedFlag(const wchar_t *name) {
    DWORD value{}, bytes = sizeof(value);
    return RegGetValueW(HKEY_CURRENT_USER, prefsKey, name, RRF_RT_REG_DWORD, nullptr, &value, &bytes) ==
               ERROR_SUCCESS &&
           value != 0;
}
bool saveFlag(const wchar_t *name, bool enabled) {
    const DWORD value = enabled ? 1 : 0;
    return RegSetKeyValueW(HKEY_CURRENT_USER, prefsKey, name, REG_DWORD, &value, sizeof(value)) ==
           ERROR_SUCCESS;
}
bool App::init() {
    if (!keyJob.start(window, lp::ui::loadSavedShortcuts,
                      lp::ui::ShortcutResult{{}, L"Saved keyboard shortcuts could not be read."}))
        initialProfile = false;
    std::vector<wchar_t> saved(32768);
    DWORD bytes = static_cast<DWORD>(saved.size() * sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER, prefsKey, L"CaptureFolder", RRF_RT_REG_SZ, nullptr, saved.data(),
                     &bytes) == ERROR_SUCCESS)
        captureFolder = saved.data();
    audioSettings.exclusive = savedFlag(L"AudioExclusive");
    audioSettings.passthrough = savedFlag(L"AudioPassthrough");
    dpi = GetDpiForWindow(window);
    video = CreateWindowExW(0, videoClass, L"", WS_CHILD | WS_DISABLED | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0,
                            0, 1, 1, window, nullptr, instance, nullptr);
    rateBadge = CreateWindowExW(0, L"BUTTON", floatingSpeed.name, WS_CHILD | BS_OWNERDRAW, 0, 0, 1, 1, window,
                                nullptr, instance, nullptr);
    floatingSpeed.hwnd = rateBadge;
    floatingSpeed.app = this;
    canvas = CreateWindowExW(0, planeClass, L"Media canvas", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 1,
                             1, window, nullptr, instance, this);
    top = CreateWindowExW(0, planeClass, L"Title bar", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 1, 1,
                          window, nullptr, instance, this);
    bottom = CreateWindowExW(0, planeClass, L"Playback controls", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0,
                             0, 1, 1, window, nullptr, instance, this);
    if (!video || !canvas || !top || !bottom || !rateBadge ||
        !SetWindowSubclass(rateBadge, controlProc, 1, reinterpret_cast<DWORD_PTR>(&floatingSpeed)))
        return false;
    updateAppearance();
    for (auto &b : controls) {
        b.app = this;
        const bool track = slider(b.action);
        b.hwnd = CreateWindowExW(
            0, track ? TRACKBAR_CLASSW : L"BUTTON", b.name,
            WS_CHILD | WS_TABSTOP |
                (track ? static_cast<DWORD>(TBS_HORZ | TBS_NOTICKS) : static_cast<DWORD>(BS_OWNERDRAW)),
            0, 0, 1, 1, plane(b.layer), reinterpret_cast<HMENU>(static_cast<INT_PTR>(id(b.action))), instance,
            nullptr);
        if (!b.hwnd || !SetWindowSubclass(b.hwnd, controlProc, 1, reinterpret_cast<DWORD_PTR>(&b)))
            return false;
        if (track)
            SendMessageW(b.hwnd, TBM_SETRANGE, 0, MAKELPARAM(0, b.action == Action::Volume ? 100 : 1000));
    }
    preview = std::make_unique<lp::ui::TimelinePreview>(window, instance, previewReady);
    hint.create(window, instance);
    brightness = std::make_unique<lp::ScreenBrightness>(window, brightnessReady);
    // Explorer broadcasts this when the taskbar button exists, including after Explorer restarts. An
    // elevated player does not receive it from the unelevated shell and keeps no thumbnail buttons.
    taskbarCreated = RegisterWindowMessageW(L"TaskbarButtonCreated");
    folderScanner =
        std::make_unique<lp::FolderScanner>([target = window] { PostMessageW(target, folderReady, 0, 0); });
    playlist.create(window, [this](size_t index) { selectFile(index); }, [this] { playlist.hide(); });
    inspector.create(window, [this] { inspector.hide(); });
    engine = std::make_unique<lp::Engine>(video, window, stateChanged);
    // Apply saved audio output preferences before any source can open.
    engine->setAudioOutput(audioSettings);
    std::vector<wchar_t> language(64);
    bytes = static_cast<DWORD>(language.size() * sizeof(wchar_t));
    if (RegGetValueW(HKEY_CURRENT_USER, prefsKey, L"SubtitleLanguage", RRF_RT_REG_SZ, nullptr,
                     language.data(), &bytes) == ERROR_SUCCESS)
        subtitleLanguage = lp::subtitles::normalizeLanguage(language.data());
    engine->setSubtitleLanguage(subtitleLanguage);
    DragAcceptFiles(window, TRUE);
    refresh();
    return true;
}
void App::draw(HWND w, Layer l, HDC dc, const RECT *part) {
    auto full = client(w);
    const int x = width(full), y = height(full);
    if (!dc || x <= 0 || y <= 0)
        return;
    const auto &source = part ? *part : full;
    auto &buffer = buffers[static_cast<size_t>(l)];
    const bool alpha = (GetWindowLongPtrW(w, GWL_EXSTYLE) & WS_EX_LAYERED) != 0;
    HDC memory = buffer.prepare(dc, x, y, alpha);
    if (!memory) {
        const int saved = SaveDC(dc);
        if (saved) {
            OffsetViewportOrgEx(dc, -source.left, -source.top, nullptr);
            lp::ui::paint(dc, l, x, y, dpi, view);
            RestoreDC(dc, saved);
        }
        return;
    }
    if (!buffer.valid) {
        buffer.valid = alpha && lp::ui::paintAlpha(buffer.pixels, l, x, y, dpi, view);
        if (!buffer.valid) {
            lp::ui::paint(memory, l, x, y, dpi, view);
            buffer.valid = !alpha;
        }
    }
    BitBlt(dc, 0, 0, width(source), height(source), memory, source.left, source.top, SRCCOPY);
}
void App::compose(HWND w, Layer layer) {
    auto &buffer = buffers[static_cast<size_t>(layer)];
    buffer.pending = false;
    if (minimized)
        return;
    const auto style = GetWindowLongPtrW(w, GWL_EXSTYLE);
    if (!(style & WS_EX_LAYERED) || !IsWindowVisible(w))
        return;
    const auto r = client(w);
    SIZE size{width(r), height(r)};
    if (size.cx <= 0 || size.cy <= 0)
        return;
    if (buffer.prepare(nullptr, size.cx, size.cy, true)) {
        if (!buffer.valid)
            buffer.valid = lp::ui::paintAlpha(buffer.pixels, layer, size.cx, size.cy, dpi, view);
        POINT origin{};
        BLENDFUNCTION blend{AC_SRC_OVER, 0, static_cast<BYTE>(allowGlass && videoOnScreen() ? 225 : 255),
                            AC_SRC_ALPHA};
        if (buffer.valid &&
            UpdateLayeredWindow(w, nullptr, nullptr, &size, buffer.dc, &origin, 0, &blend, ULW_ALPHA))
            return;
    }
    // Keep the same opaque controls and input routes if the compositor cannot accept this surface.
    SetWindowLongPtrW(w, GWL_EXSTYLE, style & ~static_cast<LONG_PTR>(WS_EX_LAYERED));
    titleRegion.reset();
    dockRegion = {};
    badgeRegion = {};
    layout();
}
void App::drawControl(const Control &b, HDC dc) {
    // A BUTTON may draw synchronously on focus, press or text changes, outside WM_PAINT.
    // Blit its exact part of the shared plane so every paint route shows identical artwork.
    const HWND parent = plane(b.layer);
    auto part = client(b.hwnd);
    MapWindowPoints(b.hwnd, parent, reinterpret_cast<POINT *>(&part), 2);
    draw(parent, b.layer, dc, &part);
}
void App::setPressed(Action action) {
    if (view.pressed == action)
        return;
    const auto previous = std::exchange(view.pressed, action);
    if (auto *b = control(previous))
        invalidatePlane(plane(b->layer));
    if (auto *b = control(action))
        invalidatePlane(plane(b->layer));
    if (IsWindowVisible(rateBadge) && (action == Action::Speed || previous == Action::Speed))
        invalidatePlane(rateBadge);
}
void App::updateWindowCorners() const {
    const DWM_WINDOW_CORNER_PREFERENCE corners = fullscreen ? DWMWCP_DONOTROUND : DWMWCP_ROUND;
    DwmSetWindowAttribute(window, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
}
void App::updateAppearance() {
    updateWindowCorners();
    const auto colors = lp::ui::theme::palette();
    const BOOL dark = !colors.contrast;
    DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    const COLORREF frame = DWMWA_COLOR_NONE;
    if (FAILED(DwmSetWindowAttribute(window, DWMWA_BORDER_COLOR, &frame, sizeof(frame)))) {
        const DWMNCRENDERINGPOLICY policy = DWMNCRP_DISABLED;
        DwmSetWindowAttribute(window, DWMWA_NCRENDERING_POLICY, &policy, sizeof(policy));
    }
    BOOL composition{};
    DWORD transparency = 1, size = sizeof(transparency);
    const auto setting =
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"EnableTransparency", RRF_RT_REG_DWORD, nullptr, &transparency, &size);
    canComposite = !colors.contrast && SUCCEEDED(DwmIsCompositionEnabled(&composition)) && composition;
    allowGlass = canComposite && (setting != ERROR_SUCCESS || transparency != 0);
    glassActive.reset();
    updateGlass();
    for (auto pane : {canvas, top, bottom, rateBadge})
        invalidatePlane(pane);
}
void App::updateGlass() {
    const bool glass = canComposite && videoOnScreen();
    if (!top || !bottom || glassActive == glass)
        return;
    glassActive = glass;
    // Each rounded edge carries its own coverage. Windows blends it with the moving picture.
    for (auto pane : {top, bottom, rateBadge}) {
        auto style = GetWindowLongPtrW(pane, GWL_EXSTYLE);
        if (glass || (canComposite && pane == bottom)) {
            SetWindowLongPtrW(pane, GWL_EXSTYLE, style | WS_EX_LAYERED);
        } else
            SetWindowLongPtrW(pane, GWL_EXSTYLE, style & ~static_cast<LONG_PTR>(WS_EX_LAYERED));
    }
    titleRegion.reset();
    dockRegion = {};
    badgeRegion = {};
}
void App::layoutTitle(bool raise) {
    if (!top || IsIconic(window))
        return;
    auto r = client(window);
    auto box = lp::ui::band(Layer::Title, width(r), height(r), dpi, view);
    // Notices only resize the title. Keep its z-order: the playlist, inspector and URL panels were raised
    // above it by the last full layout().
    SetWindowPos(top, HWND_TOP, box.left, box.top, width(box), height(box),
                 SWP_NOACTIVATE | (raise ? 0 : SWP_NOZORDER));
    RegionKey key{width(box), height(box), dpi, videoOnScreen(), {}};
    if (key.islands)
        key.parts = lp::ui::titleIslands(width(box), height(box), dpi, view);
    // SetWindowRgn with redraw exposes the area around the islands. Only replace a region that changed.
    if (titleRegion != key) {
        if (key.islands && !(GetWindowLongPtrW(top, GWL_EXSTYLE) & WS_EX_LAYERED)) {
            auto region = CreateRectRgn(0, 0, 0, 0);
            for (const RECT island : key.parts) {
                auto part = CreateRoundRectRgn(island.left, island.top, island.right + 1, island.bottom + 1,
                                               dip(2 * lp::ui::corner::control, dpi),
                                               dip(2 * lp::ui::corner::control, dpi));
                if (part) {
                    if (region)
                        CombineRgn(region, region, part, RGN_OR);
                    DeleteObject(part);
                }
            }
            if (region && !SetWindowRgn(top, region, TRUE))
                DeleteObject(region);
            titleRegion = region ? std::optional(key) : std::nullopt;
        } else {
            SetWindowRgn(top, nullptr, TRUE);
            titleRegion = key;
        }
    }
    for (auto &b : controls) {
        if (b.layer != Layer::Title)
            continue;
        const auto size = client(top);
        auto bounds = lp::ui::bounds(b.action, b.layer, width(size), height(size), dpi, view);
        bool visible = width(bounds) > 0 && height(bounds) > 0;
        SetWindowPos(b.hwnd, HWND_TOP, bounds.left, bounds.top, std::max(0, width(bounds)),
                     std::max(0, height(bounds)),
                     SWP_NOACTIVATE | (visible ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    }
    invalidatePlane(top);
}
void App::layout() {
    if (!bottom || IsIconic(window))
        return;
    auto r = client(window);
    const auto badge = lp::ui::band(Layer::RateBadge, width(r), height(r), dpi, view);
    const auto badgeWidth = width(badge), badgeHeight = height(badge);
    SetWindowPos(rateBadge, HWND_TOP, badge.left, badge.top, badgeWidth, badgeHeight, SWP_NOACTIVATE);
    if (badgeRegion.cx != badgeWidth || badgeRegion.cy != badgeHeight || regionDpi != dpi) {
        const bool composed = (GetWindowLongPtrW(rateBadge, GWL_EXSTYLE) & WS_EX_LAYERED) != 0;
        auto region = composed ? nullptr
                               : CreateRoundRectRgn(0, 0, badgeWidth + 1, badgeHeight + 1,
                                                    dip(2 * lp::ui::corner::compact, dpi),
                                                    dip(2 * lp::ui::corner::compact, dpi));
        if (composed)
            SetWindowRgn(rateBadge, nullptr, TRUE);
        if (region && !SetWindowRgn(rateBadge, region, TRUE))
            DeleteObject(region);
        badgeRegion = composed || region ? SIZE{badgeWidth, badgeHeight} : SIZE{};
        invalidatePlane(rateBadge);
    }
    SetWindowPos(video, HWND_BOTTOM, 0, 0, width(r), height(r), SWP_NOACTIVATE);
    SetWindowPos(canvas, HWND_TOP, 0, 0, width(r), height(r), SWP_NOACTIVATE);
    layoutTitle();
    auto dock = lp::ui::band(Layer::Transport, width(r), height(r), dpi, view);
    SetWindowPos(bottom, HWND_TOP, dock.left, dock.top, width(dock), height(dock), SWP_NOACTIVATE);
    if (dockRegion.cx != width(dock) || dockRegion.cy != height(dock) || regionDpi != dpi) {
        const bool composed = (GetWindowLongPtrW(bottom, GWL_EXSTYLE) & WS_EX_LAYERED) != 0;
        auto region = composed ? nullptr
                               : CreateRoundRectRgn(0, 0, width(dock) + 1, height(dock) + 1,
                                                    dip(2 * lp::ui::corner::dock, dpi),
                                                    dip(2 * lp::ui::corner::dock, dpi));
        if (composed)
            SetWindowRgn(bottom, nullptr, TRUE);
        if (region && !SetWindowRgn(bottom, region, TRUE))
            DeleteObject(region);
        dockRegion = composed || region ? SIZE{width(dock), height(dock)} : SIZE{};
    }
    regionDpi = dpi;
    for (auto &b : controls) {
        if (b.layer == Layer::Title)
            continue;
        const auto size = client(plane(b.layer));
        auto box = lp::ui::bounds(b.action, b.layer, width(size), height(size), dpi, view);
        bool visible = width(box) > 0 && height(box) > 0 && (b.action != Action::Open || !view.hasMedia);
        SetWindowPos(b.hwnd, HWND_TOP, box.left, box.top, std::max(0, width(box)), std::max(0, height(box)),
                     SWP_NOACTIVATE | (visible ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    }
    invalidatePlane(canvas);
    invalidatePlane(bottom);
    if (preview && preview->visible())
        preview->reposition(control(Action::Seek)->hwnd, dpi);
    playlist.layout(r, dpi);
    inspector.layout(r, dpi);
    urlPanel.layout(r, dpi);
    speedPanel.layout(dpi);
}
void App::schedulePlacement() {
    if ((placementPending || trimPending) && !placementPosted)
        placementPosted = PostMessageW(window, fitWindow, 0, 0) != FALSE;
}
void App::applyPlacement() {
    placementPosted = false;
    const bool trim = trimPending;
    trimPending = false;
    if ((!placementPending && !trim) || interactiveMove || fullscreen || IsIconic(window) ||
        IsZoomed(window) || arranged(window))
        return;
    RECT current{};
    if (!GetWindowRect(window, &current))
        return;
    const RECT work = monitorWork(MonitorFromRect(&current, MONITOR_DEFAULTTONEAREST));
    RECT target = current;
    if (placementPending) {
        target = sizing(work).centered(preferredArea(), current, work);
        placementPending = false;
    } else if (!desiredView.nativeSize && desiredView.zoom == 0) {
        // A normal window fits its picture (PRODUCT_SPEC §3.4). Snap, maximize and fullscreen are excluded
        // above; a large mismatch is left as placed.
        target = sizing(work).trim(current, 0.05);
    }
    if (!EqualRect(&current, &target))
        SetWindowPos(window, nullptr, target.left, target.top, width(target), height(target),
                     SWP_NOACTIVATE | SWP_NOZORDER);
}
void App::setWindowSize(Id preset) {
    RECT current{};
    if (!GetWindowRect(window, &current))
        return;
    const RECT work = monitorWork(MonitorFromRect(&current, MONITOR_DEFAULTTONEAREST));
    const double dpiScale = dpi / 96.0;
    // Source display dimensions include pixel aspect and rotation. Empty and audio-only windows use
    // the same device-independent 16:9 reference as startup.
    const double nativeArea = windowGeometry.aspect() > 0 ? static_cast<double>(windowGeometry.displayWidth) *
                                                                windowGeometry.displayHeight
                                                          : defaultWindowAreaDip * dpiScale * dpiScale;
    const double factor = preset == halfWindow     ? 0.5
                          : preset == largeWindow  ? 1.5
                          : preset == doubleWindow ? 2.0
                                                   : 1.0;
    const double area = preset == fitWindowToScreen ? static_cast<double>(width(work)) * height(work)
                                                    : nativeArea * factor * factor;
    const auto target = sizing(work).centered(area, current, work);
    if (fullscreen)
        toggleFullscreen();
    if (IsZoomed(window) || IsIconic(window) || arranged(window))
        ShowWindow(window, SW_RESTORE);
    // A pending source-fit message must not replace this explicit user placement.
    placementPending = false;
    if (SetWindowPos(window, nullptr, target.left, target.top, width(target), height(target),
                     SWP_NOACTIVATE | SWP_NOZORDER)) {
        const double appliedScale = dpi / 96.0;
        preferredAreaDip =
            static_cast<double>(width(target)) * height(target) / (appliedScale * appliedScale);
    }
}
void App::showBars(bool title, bool transport) {
    if (speedPanel.visible())
        transport = true;
    if (!videoOnScreen())
        title = transport = true;
    auto show = [this](HWND plane, bool requested, bool &visible) {
        if (visible == requested)
            return;
        visible = requested;
        if (!requested && IsChild(plane, GetFocus()))
            SetFocus(window);
        ShowWindow(plane, requested ? SW_SHOWNA : SW_HIDE);
        if (requested)
            invalidatePlane(plane);
    };
    show(top, title, titleVisible);
    show(bottom, transport, transportVisible);
    if (!transportVisible && preview)
        preview->hide();
    updateRateBadge();
    updatePositionInterest();
    scheduleHover(); // Visible bars need the interactive rate for auto-hide without waiting a slow tick.
}
// The engine sends position-only updates at full rate only while something on screen shows the position.
void App::updatePositionInterest() {
    const bool interested =
        engine && !minimized &&
        (transportVisible || scrubbing || (preview && preview->visible()) || inspector.visible());
    if (!engine || interested == positionInterest)
        return;
    positionInterest = interested;
    engine->setPositionInterest(interested);
}
void App::updateRateBadge() {
    const bool show = videoOnScreen() && !view.rate.empty() && state.speed != 1 && !transportVisible;
    if (rateBadge && ((GetWindowLongPtrW(rateBadge, GWL_STYLE) & WS_VISIBLE) != 0) != show) {
        ShowWindow(rateBadge, show ? SW_SHOWNA : SW_HIDE);
        if (show)
            invalidatePlane(rateBadge);
    }
}
void App::reveal(Layer layer) {
    interaction = GetTickCount64();
    if (view.touch) {
        // Touch has no hover, so the title (window drag and window buttons) always comes with the dock.
        showBars(true, true);
        return;
    }
    auto focused = keyboardFocus ? control(view.focus) : nullptr;
    showBars(layer == Layer::Title || (focused && focused->layer == Layer::Title),
             layer != Layer::Title || (focused && focused->layer == Layer::Transport));
}
// Choose the hover polling rate. The renderer owns the video window, so the bars still poll for edge hover
// and auto-hide, but not while nothing can be seen and less often while nothing is likely to change.
void App::scheduleHover() {
    UINT interval = 0;
    // Minimized windows restart polling from WM_SIZE. A cloaked window (another virtual desktop) gets no
    // reliable message when it returns, so it keeps the slow rate instead of stopping.
    const bool shown = window && IsWindowVisible(window) && !IsIconic(window);
    if (videoOnScreen() && shown && !closing) {
        BOOL cloaked = FALSE;
        const bool away =
            SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked;
        const bool interacting = titleVisible || transportVisible || popup || scrubbing || keyboardFocus ||
                                 videoPressed || feedbackUntil || contacts.active() ||
                                 (preview && preview->visible());
        RECT bounds{};
        POINT p{};
        const bool inside = GetWindowRect(window, &bounds) && GetCursorPos(&p) && PtInRect(&bounds, p);
        if (away)
            interval = hoverAwayMs;
        else if (interacting)
            interval = hoverActiveMs;
        else if (!inside)
            interval = hoverAwayMs;
        else
            interval = GetTickCount64() - pointerMovedAt >= hoverIdleAfterMs ? hoverIdleMs : hoverActiveMs;
    }
    if (interval == hoverInterval)
        return;
    hoverInterval = interval;
    if (interval)
        SetTimer(window, chromeTimer, interval, nullptr);
    else
        KillTimer(window, chromeTimer);
}
void App::tick() {
    struct Reschedule {
        App &app;
        ~Reschedule() {
            try {
                app.scheduleHover();
            } catch (...) {
            }
        }
    } reschedule{*this};
    if (IsIconic(window))
        return;
    if (preview && preview->visible()) {
        if (popup || GetForegroundWindow() != window)
            preview->hide();
        else
            previewAt(preview->fraction());
    }
    if (view.touch) {
        if (contacts.active()) {
            touchHold(GetTickCount());
            return;
        }
        if (videoOnScreen() && !feedbackUntil && !popup && !keyboardFocus && !scrubbing &&
            GetTickCount64() - interaction > 3000)
            showBars(false, false);
        return;
    }
    POINT p{};
    if (!GetCursorPos(&p))
        return;
    POINT local = p;
    ScreenToClient(window, &local);
    RECT win = client(window);
    HWND under = PtInRect(&win, local) ? WindowFromPoint(p) : nullptr;
    const bool in = under && GetAncestor(under, GA_ROOT) == window;
    const bool moved = p.x != pointer.x || p.y != pointer.y;
    pointer = p;
    if (moved)
        pointerMovedAt = GetTickCount64();
    if (videoOnScreen() && under != rateBadge && GetCapture() != rateBadge && !popup && !keyboardFocus &&
        !scrubbing && !videoPressed) {
        const auto now = GetTickCount64();
        if (in && moved)
            interaction = now;
        const auto titleArea = lp::ui::band(Layer::Title, width(win), height(win), dpi, view);
        const auto dock = lp::ui::band(Layer::Transport, width(win), height(win), dpi, view);
        const bool overTop = in && PtInRect(&titleArea, local);
        const bool overDock = in && PtInRect(&dock, local);
        showBars(overTop || feedbackUntil != 0, !overTop && (overDock || now - interaction < 1650));
    }
    Action hot = under == rateBadge ? Action::Speed : Action::None;
    if (in) {
        for (auto &b : controls)
            if (b.hwnd == under && IsWindowEnabled(under)) {
                hot = b.action;
                break;
            }
    }
    if (view.hot != hot) {
        auto old = view.hot;
        view.hot = hot;
        for (Action a : {old, hot})
            if (auto b = control(a))
                invalidatePlane(plane(b->layer));
        if (IsWindowVisible(rateBadge) && (old == Action::Speed || hot == Action::Speed))
            invalidatePlane(rateBadge);
    }
}
void textIfChanged(HWND hwnd, const std::wstring &text) {
    auto len = GetWindowTextLengthW(hwnd);
    std::wstring old(len + 1, L'\0');
    GetWindowTextW(hwnd, old.data(), len + 1);
    old.resize(len);
    if (old != text)
        SetWindowTextW(hwnd, text.c_str());
}
std::wstring rateLabel(double value) {
    wchar_t buffer[24]{};
    std::swprintf(buffer, std::size(buffer), L"%.2f", value);
    std::wstring label(buffer);
    while (label.ends_with(L'0'))
        label.pop_back();
    if (label.ends_with(L'.'))
        label.pop_back();
    return label + L"\u00d7";
}
void App::feedback(std::wstring message) {
    view.notice = message;
    localMessage = message;
    view.message = message;
    feedbackUntil = GetTickCount64() + 2600;
    SetTimer(window, feedbackTimer, 2600, nullptr);
    if (videoOnScreen())
        reveal(Layer::Title);
    // The notice only changes the title islands and the canvas message. A full layout would move every
    // control and reapply all regions on each repeated key press.
    layoutTitle(false);
    invalidatePlane(canvas);
    scheduleHover();
}
// Any repaint of the dock outside invalidateTransport() (drag preview, hover, focus) shows pixels that the
// cached key does not describe, so the next keyed check must repaint unconditionally.
void App::invalidatePlane(HWND plane) {
    if (!plane)
        return;
    if (plane == bottom)
        paintedTransport.reset();
    const Layer layer = plane == bottom      ? Layer::Transport
                        : plane == top       ? Layer::Title
                        : plane == rateBadge ? Layer::RateBadge
                                             : Layer::Canvas;
    auto &buffer = buffers[static_cast<size_t>(layer)];
    buffer.valid = false;
    if (minimized)
        return; // Restoring repaints every plane; see WM_SIZE.
    if (GetWindowLongPtrW(plane, GWL_EXSTYLE) & WS_EX_LAYERED) {
        // UpdateLayeredWindow supplies every visible pixel of this plane. Its child controls exist for
        // input and accessibility; repainting them would never reach the screen.
        if (!buffer.pending)
            buffer.pending = PostMessageW(plane == rateBadge ? window : plane, presentChrome, 0, 0) != FALSE;
        return;
    }
    RedrawWindow(plane, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}
void App::invalidateTransport() {
    if (!transportVisible || !bottom || minimized) {
        paintedTransport.reset(); // Re-showing the dock must paint the current state.
        return;
    }
    const auto seek = control(Action::Seek)->hwnd;
    const auto railWidth = std::max(1, width(client(seek)));
    const auto pixel = [&](double value) -> long long {
        if (!(view.duration > 0) || !std::isfinite(value))
            return -1;
        return std::llround(std::clamp(value / view.duration, 0.0, 1.0) * railWidth);
    };
    const auto seconds = [](double value) -> long long {
        return std::isfinite(value) && value >= 0 && value < 36000000 ? static_cast<long long>(value) : -1;
    };
    TransportKey key{view.hasMedia,
                     view.paused,
                     view.muted,
                     view.seekable,
                     view.hasVideo,
                     view.partialUrl,
                     view.waitingForDownload,
                     view.touch,
                     view.volumeLocked,
                     view.fullscreen,
                     view.liveStream,
                     seconds(view.position),
                     view.partialUrl ? std::llround(view.availableUntil * 1000) : seconds(view.duration),
                     pixel(view.position),
                     view.partialUrl ? pixel(view.availableUntil) : -1,
                     static_cast<int>(std::lround(view.volume)),
                     view.range,
                     view.rate,
                     view.decoderLabel,
                     view.hot,
                     view.focus};
    if (paintedTransport == key)
        return;
    invalidatePlane(bottom);
    paintedTransport = std::move(key);
}
std::wstring markerLabel(std::optional<double> seconds) {
    return seconds ? lp::ui::timeLabel(*seconds) : L"Unset";
}
void App::refresh() {
    if (!engine)
        return;
    auto before = std::move(state);
    state = engine->state();
    if (right.drag != RightDrag::None && !videoOnScreen())
        cancelRightDrag();
    urlPanel.update(state);
    if (!state.loading && (!state.decoderChanging || state.videoGeometry.aspect() > 0)) {
        const auto geometry = state.loaded && state.hasVideo && !state.stillImageTrack ? state.videoGeometry
                                                                                       : lp::VideoGeometry{};
        if (windowGeometry != geometry) {
            windowGeometry = geometry;
            placementPending = true;
            schedulePlacement();
        }
    }
    if (state.droppedOutputFrames > before.droppedOutputFrames ||
        state.droppedDecoderFrames > before.droppedDecoderFrames)
        deferPreviewUntil = GetTickCount64() + 2000;
    if (preview) {
        const auto wasVisible = preview->visible();
        const auto fraction = preview->fraction();
        if (state.videoTrack != before.videoTrack || state.captureWidth != before.captureWidth ||
            state.captureHeight != before.captureHeight || state.captureGamma != before.captureGamma ||
            state.captureGeometry != before.captureGeometry || state.captureSdr != before.captureSdr ||
            state.capture709Primaries != before.capture709Primaries)
            preview->reset();
        if (wasVisible)
            previewAt(fraction);
    }
    const bool canvasChanged = before.loaded != state.loaded || before.title != state.title ||
                               before.hasVideo != state.hasVideo || before.loading != state.loading ||
                               before.fetching != state.fetching ||
                               before.reconnecting != state.reconnecting || before.error != state.error;
    view.hasMedia = state.loaded;
    view.liveStream = state.loaded && state.liveStream;
    view.paused = state.paused || state.eof;
    view.muted = state.muted;
    view.hasVideo = state.hasVideo;
    view.seekable = state.seekable && state.duration > 0;
    if (!scrubbing) {
        view.position = state.position;
        if (swipe != lp::ui::SwipeKind::Volume &&
            !(right.drag == RightDrag::Level && !right.level.usesPanel()))
            view.volume = state.volume;
    }
    view.duration = state.duration;
    if (view.range != state.range || view.partialUrl != state.partialUrl ||
        view.availableUntil != state.availableUntil || view.waitingForDownload != state.waitingForDownload) {
        view.range = state.range;
        view.partialUrl = state.partialUrl;
        view.availableUntil = state.availableUntil;
        view.waitingForDownload = state.waitingForDownload;
        const auto &r = view.range;
        std::wstring name = r.start || r.end
                                ? L"Seek, In " + markerLabel(r.start) + L", Out " + markerLabel(r.end) +
                                      (r.endOfMedia ? L" (end of file)" : L"") +
                                      (r.looping ? L", Loop on" : L", Loop off")
                                : L"Seek";
        if (state.partialUrl) {
            name += L", available through " + lp::ui::timeLabel(state.availableUntil);
            if (state.waitingForDownload)
                name += L", waiting for download";
        }
        textIfChanged(control(Action::Seek)->hwnd, name);
    }
    const bool rateAvailable = !unavailable(*find(speedMenu));
    const auto rate = rateAvailable ? rateLabel(state.speed) : std::wstring{};
    if (view.rate != rate) {
        view.rate = rate;
        const auto caption = rateAvailable ? L"Playback speed " + view.rate : std::wstring(L"Playback speed");
        textIfChanged(rateBadge, caption);
        textIfChanged(control(Action::Speed)->hwnd, caption);
        if (!rateAvailable)
            speedPanel.hide(lp::ui::SpeedPanel::FocusAfterHide::Window);
        else if (speedPanel.visible())
            speedPanel.update(view.rate);
        invalidatePlane(rateBadge);
        updateRateBadge();
    }
    view.fullscreen = fullscreen;
    view.maximized = IsZoomed(window) != FALSE;
    view.title = state.camera && !state.title.empty() ? L"Live \u00b7 " + state.title : state.title;
    const auto *transfer = lp::ui::downloadStatus(state);
    view.message = !state.error.empty()    ? state.error
                   : !localMessage.empty() ? localMessage
                   : transfer              ? transfer
                   : state.loading         ? L"Opening media\u2026"
                                           : L"";
    const std::wstring mode = state.decoderChanging  ? L"Detecting"
                              : state.hwdec.empty()  ? L"Unknown"
                              : state.hwdec == L"no" ? L"S/W"
                                                     : L"H/W";
    std::wstring codec = state.codec.empty() ? L"Unknown codec" : state.codec;
    if (codec == L"h264")
        codec = L"H.264";
    else if (codec == L"hevc")
        codec = L"HEVC";
    else if (codec == L"av1")
        codec = L"AV1";
    else if (codec == L"vp9")
        codec = L"VP9";
    if (!state.profile.empty())
        codec += L" " + state.profile;
    view.decoderLabel = videoOnScreen() ? mode + L" \u00b7 " + codec
                        : state.loaded  ? L"No video"
                        : state.loading ? L"Detecting"
                                        : L"Decoder";
    view.volumeLocked = volumeLocked();
    // Accessible names and enabled states only change with these inputs. Position-only updates skip the
    // window-text round trips and the per-control enable checks.
    ControlTextKey textKey{view.title,    view.decoderLabel, state.eof,      view.paused,
                           state.loaded,  state.muted,       view.maximized, fullscreen,
                           view.seekable, view.volumeLocked, rateAvailable};
    if (appliedText != textKey) {
        textIfChanged(window, view.title.empty() ? L"Lightweight Player"
                                                 : view.title + L" \u2014 Lightweight Player");
        textIfChanged(control(Action::Decoder)->hwnd, L"Decoder details, " + view.decoderLabel);
        textIfChanged(control(Action::PlayPause)->hwnd, state.eof                      ? L"Replay"
                                                        : view.paused || !state.loaded ? L"Play"
                                                                                       : L"Pause");
        textIfChanged(control(Action::Mute)->hwnd, state.muted ? L"Unmute" : L"Mute");
        textIfChanged(control(Action::Maximize)->hwnd, view.maximized ? L"Restore window" : L"Maximize");
        textIfChanged(control(Action::Fullscreen)->hwnd, fullscreen ? L"Exit fullscreen" : L"Fullscreen");
        for (auto &b : controls) {
            bool enabled = true;
            if (b.action == Action::Seek || b.action == Action::Back || b.action == Action::Forward)
                enabled = view.seekable;
            if (b.action == Action::PlayPause)
                enabled = state.loaded;
            if (b.action == Action::Speed)
                enabled = rateAvailable;
            if (b.action == Action::Mute || b.action == Action::Volume)
                enabled = state.loaded && !view.volumeLocked;
            if ((IsWindowEnabled(b.hwnd) != FALSE) != enabled)
                EnableWindow(b.hwnd, enabled);
        }
        appliedText = std::move(textKey);
    }
    if (!scrubbing) {
        // Trackbar positions feed accessibility. Send only when the value would change.
        int seek = view.duration > 0
                       ? static_cast<int>(std::clamp(view.position / view.duration, 0.0, 1.0) * 1000)
                       : 0;
        const auto seekBar = control(Action::Seek)->hwnd, volumeBar = control(Action::Volume)->hwnd;
        if (SendMessageW(seekBar, TBM_GETPOS, 0, 0) != seek)
            SendMessageW(seekBar, TBM_SETPOS, FALSE, seek);
        const int volume = static_cast<int>(view.volume);
        if (SendMessageW(volumeBar, TBM_GETPOS, 0, 0) != volume)
            SendMessageW(volumeBar, TBM_SETPOS, FALSE, volume);
    }
    if (canvasChanged || before.paused != state.paused || before.eof != state.eof ||
        before.waitingForDownload != state.waitingForDownload)
        reveal();
    if (canvasChanged) {
        updateGlass();
        ShowWindow(video, videoOnScreen() ? SW_SHOWNA : SW_HIDE);
        ShowWindow(canvas, state.loaded && state.hasVideo ? SW_HIDE : SW_SHOWNA);
        layout();
    }
    invalidateTransport();
    // While nothing is loaded the canvas shows only its message (opening, download progress, errors).
    // Repainting the full-window artwork on every engine notification would be wasted.
    if (canvasChanged || (!state.loaded && view.message != canvasMessage)) {
        canvasMessage = view.message;
        invalidatePlane(canvas);
    }
    // The embedded video window belongs to the renderer. Check for edge hover even on a still frame.
    scheduleHover();
    if (inspector.visible())
        inspector.update(state, view.decoderLabel);
    updateTaskbar();
    updatePositionInterest();
    if (state.audioStallNotice != before.audioStallNotice && !state.audioStallMessage.empty())
        feedback(state.audioStallMessage);
    else if (state.resumeNotice != before.resumeNotice && !state.resumeMessage.empty())
        feedback(state.resumeMessage);
    else if (state.rangeNotice != before.rangeNotice && !state.rangeMessage.empty())
        feedback(state.rangeMessage);
    else if (state.captureNotice != before.captureNotice && !state.captureMessage.empty())
        feedback(state.captureMessage);
    else if (state.subtitleNotice != before.subtitleNotice && !state.subtitleMessage.empty())
        feedback(state.subtitleMessage);
    else if (state.audioNotice != before.audioNotice)
        feedback(L"Could not apply the audio change.");
    else if (state.reverseNotice && !before.reverseNotice)
        feedback(L"Reverse playback unavailable for this source");
    else if (state.loaded && !state.loading && before.loaded) {
        if (!speedPanel.visible() && !view.rate.empty() && before.speedKnown && state.speed != before.speed)
            feedback(L"Playback speed " + view.rate);
        else if (state.audioTrack > 0 && before.audioTrack > 0 && state.audioTrack != before.audioTrack)
            feedback(L"Audio track " + std::to_wstring(state.audioTrack));
        else if (state.audioDelayMs && before.audioDelayMs && state.audioDelayMs != before.audioDelayMs)
            feedback(L"Audio delay " + std::to_wstring(*state.audioDelayMs) + L" ms");
        else if (state.subtitleDelay != before.subtitleDelay)
            feedback(L"Subtitle delay " + std::to_wstring(std::lround(state.subtitleDelay * 1000)) + L" ms");
        else if (state.subtitleScale != before.subtitleScale)
            feedback(L"Subtitle size " + std::to_wstring(std::lround(state.subtitleScale * 100)) + L"%");
        else if (lp::canPositionSubtitle(state) && before.subtitlePosition &&
                 before.subtitleTrack == state.subtitleTrack &&
                 state.subtitlePosition != before.subtitlePosition)
            feedback(L"Subtitle position " + std::to_wstring(*state.subtitlePosition) + L"%");
        else if (state.subtitleVisible != before.subtitleVisible)
            feedback(state.subtitleVisible ? L"Subtitles shown" : L"Subtitles hidden");
    }
}

enum class Pick { Media, Runtime, Subtitle, Shortcuts };
std::vector<std::wstring> pickFiles(HWND parent, Pick type, std::wstring &error) {
    std::vector<wchar_t> buffer(type == Pick::Media ? lp::maxPlaylistPathUnits + 2 : 32768);
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = parent;
    dialog.lpstrFile = buffer.data();
    dialog.nMaxFile = static_cast<DWORD>(buffer.size());
    dialog.lpstrTitle = type == Pick::Shortcuts  ? L"Import shortcut profile"
                        : type == Pick::Runtime  ? L"Install approved playback component"
                        : type == Pick::Subtitle ? L"Open local subtitles"
                                                 : L"Open media";
    dialog.lpstrFilter = type == Pick::Shortcuts ? L"Shortcut profile (*.json)\0*.json\0\0"
                         : type == Pick::Subtitle
                             ? L"Text subtitles (*.srt; *.vtt; *.ass; *.ssa)\0*.srt;*.vtt;*.ass;*.ssa\0\0"
                         : type == Pick::Runtime ? L"Playback executable\0*.exe\0All files\0*.*\0\0"
                                                 : lp::mediaDialogFilter;
    dialog.Flags =
        OFN_EXPLORER | OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_DONTADDTORECENT;
    if (type == Pick::Media)
        dialog.Flags |= OFN_ALLOWMULTISELECT;
    if (!GetOpenFileNameW(&dialog)) {
        if (CommDlgExtendedError() == FNERR_BUFFERTOOSMALL)
            error = L"The selection is too large. Select fewer files.";
        return {};
    }
    const std::wstring first(buffer.data());
    if (type != Pick::Media || first.size() + 1 >= buffer.size() || !buffer[first.size() + 1])
        return {first};
    std::vector<std::wstring> paths;
    size_t totalUnits{};
    for (auto offset = first.size() + 1; offset < buffer.size() && buffer[offset];) {
        const std::wstring name(buffer.data() + offset);
        const auto units = first.size() + 1 + name.size();
        if (paths.size() >= lp::maxPlaylistEntries || units > lp::maxPlaylistPathUnits - totalUnits) {
            error = L"The selection is too large. Select fewer files.";
            return {};
        }
        paths.push_back((std::filesystem::path(first) / name).wstring());
        totalUnits += units;
        offset += name.size() + 1;
    }
    return paths;
}
std::wstring pickFile(HWND parent, Pick type) {
    std::wstring error;
    auto paths = pickFiles(parent, type, error);
    return paths.empty() ? std::wstring{} : std::move(paths.front());
}
std::wstring pickFolder(HWND parent, const wchar_t *title) {
    IFileOpenDialog *dialog{};
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
        return {};
    FILEOPENDIALOGOPTIONS flags{};
    std::wstring result;
    IShellItem *item{};
    PWSTR path{};
    dialog->SetTitle(title);
    if (SUCCEEDED(dialog->GetOptions(&flags)) &&
        SUCCEEDED(dialog->SetOptions(flags | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_DONTADDTORECENT |
                                     FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR)) &&
        SUCCEEDED(dialog->Show(parent)) && SUCCEEDED(dialog->GetResult(&item)) &&
        SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)))
        result = path;
    CoTaskMemFree(path);
    if (item)
        item->Release();
    dialog->Release();
    return result;
}
void App::setAudioOutput(lp::AudioOutputSettings next) {
    const bool saved =
        saveFlag(L"AudioExclusive", next.exclusive) && saveFlag(L"AudioPassthrough", next.passthrough);
    audioSettings = next;
    engine->setAudioOutput(next);
    std::wstring message = state.loaded && !state.camera
                               ? L"Applies to the next file. Choose Apply now to reopen this one."
                               : L"Audio output updated for the next file.";
    if (!saved)
        message += L" The setting could not be saved for later sessions.";
    feedback(std::move(message));
}
// The Windows display language, the languages tagged in the open source and the saved choice, in that
// order, by display code and without duplicates.
std::vector<std::wstring> App::subtitleLanguageChoices() const {
    std::vector<std::wstring> out;
    const auto add = [&out](std::wstring_view tag) {
        auto code = lp::subtitles::shortLanguage(tag);
        if (!code.empty() && out.size() < subtitleLanguageLimit &&
            std::find(out.begin(), out.end(), code) == out.end())
            out.push_back(std::move(code));
    };
    wchar_t locale[LOCALE_NAME_MAX_LENGTH]{};
    if (GetUserDefaultLocaleName(locale, LOCALE_NAME_MAX_LENGTH) > 1)
        add(locale);
    for (const auto &track : state.subtitles)
        add(track.language);
    add(subtitleLanguage);
    return out;
}
void App::chooseSubtitleLanguage(std::wstring language) {
    subtitleLanguage = lp::subtitles::normalizeLanguage(language);
    const bool saved =
        subtitleLanguage.empty()
            ? RegDeleteKeyValueW(HKEY_CURRENT_USER, prefsKey, L"SubtitleLanguage") != ERROR_ACCESS_DENIED
            : RegSetKeyValueW(
                  HKEY_CURRENT_USER, prefsKey, L"SubtitleLanguage", REG_SZ, subtitleLanguage.c_str(),
                  static_cast<DWORD>((subtitleLanguage.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS;
    engine->setSubtitleLanguage(subtitleLanguage);
    if (subtitleLanguage.empty()) {
        feedback(saved ? L"Subtitles follow each file's default."
                       : L"The subtitle preference could not be saved.");
        return;
    }
    // Apply now when the open source has a matching track; otherwise from the next file.
    const auto match =
        std::find_if(state.subtitles.begin(), state.subtitles.end(), [this](const auto &track) {
            return lp::subtitles::languageMatches(track.language, subtitleLanguage);
        });
    if (state.loaded && !state.loading && match != state.subtitles.end())
        engine->subtitle(lp::SubtitleAction::Select, {}, match->id);
    feedback(!saved                           ? L"The subtitle preference could not be saved."
             : match != state.subtitles.end() ? L"Preferred subtitles selected."
                                              : L"Preferred subtitle language saved for the next file.");
}
const wchar_t *App::unavailable(const Entry &entry) const {
    if (volumeLocked() && (entry.id == volumeUp || entry.id == volumeDown || entry.id == mute))
        return passthroughVolumeNotice;
    const bool loaded = state.loaded && !state.loading;
    const bool seek = loaded && state.seekable && !state.camera;
    if (entry.id >= regularWindow && entry.id <= fitWindowToScreen &&
        (state.loading ||
         (loaded && state.hasVideo && !state.stillImageTrack && windowGeometry.aspect() <= 0)))
        return L"Waiting for the video's display dimensions.";
    if (state.partialUrl && entry.id == repeatFile)
        return L"Repeat is available when the download finishes.";
    if (state.remote && ((entry.id >= saveFrame && entry.id <= copyFrameSub) ||
                         entry.context == Availability::Range || entry.context == Availability::FileVideo ||
                         entry.id == subLoad || entry.id == undoSeek || entry.id == redoSeek))
        return L"This review control needs a local source file.";
    if (entry.id == actualSize && loaded && state.hasVideo && !state.videoGeometry.displayHeight)
        return L"Waiting for the video's display dimensions.";
    if ((entry.id == speedMenu || (entry.id >= slower && entry.id <= shuttleNext)) && seek &&
        !state.speedKnown)
        return L"Waiting for playback speed.";
    switch (entry.context) {
    case Availability::Always:
        return nullptr;
    case Availability::ResumeSettings:
        return state.resumeSettingsReady ? nullptr : L"Saved position settings are unavailable.";
    case Availability::Source:
        return loaded || state.loading || state.remote || pendingFolderId || requestedPaste ||
                       !currentPath.empty()
                   ? nullptr
                   : L"No source is open.";
    case Availability::PreviousFile:
    case Availability::NextFile:
        if (neighbor(entry.id))
            return nullptr;
        if (pendingFolderId && !folder.current)
            return L"Reading folder…";
        if (!folder.current)
            return L"No folder sequence is open.";
        if (!folder.paths.empty())
            return entry.id == previousFile ? L"First file in this playlist."
                                            : L"Last file in this playlist.";
        return entry.id == previousFile ? L"First file in this folder." : L"Last file in this folder.";
    case Availability::Media:
        return loaded ? nullptr : L"Open a source first.";
    case Availability::Movie:
        return loaded && state.hasVideo && !state.camera ? nullptr : L"Open a video file first.";
    case Availability::Seek:
        if (seek && entry.id == undoSeek && !state.canUndoSeek)
            return L"No earlier seek in this file.";
        if (seek && entry.id == redoSeek && !state.canRedoSeek)
            return L"No seek to redo.";
        return seek ? nullptr : L"This command needs a seekable file.";
    case Availability::FileVideo:
        return seek && state.hasVideo ? nullptr : L"Frame stepping needs a seekable video.";
    case Availability::Range:
        if (!seek || !state.hasVideo || state.stillImageTrack)
            return L"Review ranges need a seekable video file.";
        if (entry.id == rangeSetA || entry.id == rangeSetB || entry.id == rangeSetIn ||
            entry.id == rangeSetOut) {
            if (state.rangeTimesUnavailable)
                return L"Frame marking needs a supported local MP4 video timing table.";
            if (!state.paused)
                return L"Pause to set a frame marker.";
        }
        if (entry.id == rangeGotoIn && !state.range.start)
            return L"Set an In point first.";
        if (entry.id == rangeGotoOut && !state.range.end)
            return L"Set an Out point first.";
        return nullptr;
    case Availability::Video:
        return loaded && state.hasVideo ? nullptr : L"Open a video first.";
    case Availability::Zoomed:
        if (loaded && state.hasVideo && desiredView.nativeSize) {
            const auto box = client(video);
            const double scale = std::exp2(desiredView.zoom);
            const bool horizontal = entry.id == panLeft || entry.id == panRight;
            return (horizontal ? state.videoGeometry.displayWidth * scale > width(box)
                               : state.videoGeometry.displayHeight * scale > height(box))
                       ? nullptr
                       : L"The whole picture fits along this direction.";
        }
        return loaded && state.hasVideo && desiredView.zoom > 0 ? nullptr : L"Zoom in to pan the picture.";
    case Availability::Tracks:
        return loaded && !state.camera && !state.subtitles.empty() ? nullptr
                                                                   : L"No subtitle tracks available.";
    case Availability::SubtitlePosition:
        if (!lp::canPositionSubtitle(state))
            return L"Position unavailable for the current subtitle track.";
        if (entry.id == subRaise && *state.subtitlePosition <= 0)
            return L"Subtitles are at the highest setting.";
        if (entry.id == subLower && *state.subtitlePosition >= 100)
            return L"Subtitles are at the original position.";
        return nullptr;
    case Availability::AudioTracks:
        if (!loaded || state.camera || state.audioTracks.empty())
            return L"No audio tracks available.";
        if (entry.id == audioNext)
            return state.audioTracks.size() >= 2 ? nullptr : L"Only one audio track is available.";
        if (!state.audioDelayMs ||
            std::none_of(state.audioTracks.begin(), state.audioTracks.end(),
                         [&](const auto &track) { return track.id == state.audioTrack; }))
            return L"Audio delay is unavailable.";
        return nullptr;
    }
    return nullptr;
}
void App::addSpeedItems(Popup &menu) const {
    if (!view.rate.empty())
        menu.add(0, L"Playback speed   " + view.rate, MF_GRAYED);
    for (auto item : {slower, faster, normalSpeed}) {
        const auto &entry = *find(item);
        std::wstring label = entry.label;
        const auto keys = shortcuts.label(item);
        if (!keys.empty())
            label += L"\t" + keys;
        menu.add(item, label, unavailable(entry) ? MF_GRAYED : 0);
    }
}
void App::reviewMenu(Popup &menu) {
    auto add = [&](Popup &p, Id item, bool checked = false) {
        const auto &entry = *find(item);
        std::wstring label(entry.label);
        const auto keys = shortcuts.label(item);
        if (!keys.empty())
            label += L"\t" + keys;
        p.add(item, label, (unavailable(entry) ? MF_GRAYED : 0) | (checked ? MF_CHECKED : 0));
    };
    auto &play = menu.group(L"Playback");
    add(play, repeatFile, state.repeatingFile);
    add(play, undoSeek);
    add(play, redoSeek);
    addSpeedItems(play);
    for (auto item : {shuttleBack, shuttleStop, shuttleNext})
        add(play, item);
    play.sep();
    for (auto item : {previousFrame, nextFrame, seekStart, seekFineBack, seekFineNext, seekBack, seekNext,
                      seekLongBack, seekLongNext})
        add(play, item);
    auto &range = menu.group(L"Review range");
    const auto &r = state.range;
    range.add(0, L"In   " + markerLabel(r.start), MF_GRAYED);
    range.add(0, L"Out   " + markerLabel(r.end) + (r.endOfMedia ? L" (end of file)" : L""), MF_GRAYED);
    const auto duration = r.duration();
    range.add(0, L"Duration   " + (duration ? lp::ui::timeLabel(*duration) : std::wstring(L"—")), MF_GRAYED);
    if (const auto *reason = unavailable(*find(rangeSetIn)))
        range.add(0, reason, MF_GRAYED);
    range.sep();
    for (auto item : {rangeSetA, rangeSetB, rangeToggle, rangeClear})
        add(range, item, item == rangeToggle && r.looping);
    range.sep();
    for (auto item : {rangeSetIn, rangeSetOut, rangeEndOfMedia, rangeGotoIn, rangeGotoOut})
        add(range, item);
    auto &cap = menu.group(L"Frame capture");
    for (auto item : {saveFrame, copyFrame, saveFrameSub, copyFrameSub})
        add(cap, item);
    cap.sep();
    add(cap, captureDirectory);
    add(cap, defaultDirectory, captureFolder.empty());
    auto &audio = menu.group(L"Audio");
    add(audio, audioNext);
    for (size_t i = 0; i < state.audioTracks.size(); ++i)
        audio.add(firstAudioTrack + static_cast<int>(i), menuText(state.audioTracks[i].label),
                  state.audioTrack == state.audioTracks[i].id ? MF_CHECKED : 0);
    audio.sep();
    if (!unavailable(*find(audioReset)))
        audio.add(0, L"Audio delay   " + std::to_wstring(*state.audioDelayMs) + L" ms", MF_GRAYED);
    for (auto item : {audioEarlier, audioLater, audioReset})
        add(audio, item);
    auto &sub = menu.group(L"Subtitles");
    add(sub, subLoad);
    add(sub, subVisible, state.subtitleVisible && state.subtitleTrack > 0);
    add(sub, subNext);
    if (!state.subtitles.empty()) {
        auto &tracks = sub.group(L"Track");
        tracks.add(selectSubtitle, L"None", state.subtitleTrack == 0 ? MF_CHECKED : 0);
        for (size_t i = 0; i < state.subtitles.size(); ++i)
            tracks.add(selectSubtitle + 1 + static_cast<int>(i), menuText(state.subtitles[i].label),
                       state.subtitleTrack == state.subtitles[i].id ? MF_CHECKED : 0);
    }
    auto &language = sub.group(L"Preferred language");
    menuLanguages = subtitleLanguageChoices();
    language.add(subtitleLanguageItem, L"File default", subtitleLanguage.empty() ? MF_CHECKED : 0);
    for (size_t i = 0; i < menuLanguages.size(); ++i) {
        const auto &code = menuLanguages[i];
        wchar_t name[LOCALE_NAME_MAX_LENGTH + 64]{};
        const bool named =
            GetLocaleInfoEx(lp::subtitles::shortLanguage(code).c_str(), LOCALE_SLOCALIZEDLANGUAGENAME, name,
                            static_cast<int>(std::size(name))) > 1;
        language.add(subtitleLanguageItem + 1 + static_cast<int>(i),
                     menuText(named ? std::wstring(name) + L" (" + code + L")" : code),
                     lp::subtitles::shortLanguage(subtitleLanguage) == lp::subtitles::shortLanguage(code)
                         ? MF_CHECKED
                         : 0);
    }
    sub.sep();
    auto &timing = sub.group(L"Timing");
    timing.add(0, L"Delay   " + std::to_wstring(std::lround(state.subtitleDelay * 1000)) + L" ms", MF_GRAYED);
    for (auto item : {subEarlier, subLater, subReset})
        add(timing, item);
    auto &style = sub.group(L"Text style");
    style.add(0,
              menuText(state.subtitleFont) + L"   " +
                  std::to_wstring(std::lround(state.subtitleScale * 100)) + L"%",
              MF_GRAYED);
    for (auto item : {subSmaller, subLarger, subFont, subStyleReset})
        add(style, item);
    auto &position = sub.group(L"Position");
    const bool canPosition = lp::canPositionSubtitle(state);
    if (canPosition)
        position.add(0, L"Position   " + std::to_wstring(*state.subtitlePosition) + L"%", MF_GRAYED);
    for (auto item : {subRaise, subLower, subPositionReset})
        add(position, item);
    if (canPosition)
        position.add(0, L"Authored signs may keep their position", MF_GRAYED);
    sub.sep();
    add(sub, systemCaptions, inspector.view() == lp::ui::InspectorView::SystemCaptions);
    auto &frame = menu.group(L"Framing");
    add(frame, actualSize, state.view.atActualSize());
    for (auto item : {fitView, zoomIn, zoomOut, panLeft, panRight, panUp, panDown})
        add(frame, item);
    auto &windowSize = menu.group(L"Window size");
    for (auto item : {regularWindow, halfWindow, largeWindow, doubleWindow, fitWindowToScreen})
        add(windowSize, item);
    auto &keys = menu.group(L"Keyboard shortcuts");
    const UINT busy = keyJob.busy() ? MF_GRAYED : 0;
    keys.add(playerPreset, L"Player preset", busy | (!shortcuts.editor ? MF_CHECKED : 0));
    keys.add(editorPreset, L"Editor preset", busy | (shortcuts.editor ? MF_CHECKED : 0));
    keys.sep();
    keys.add(editBindings, L"Edit shortcuts\u2026", busy);
    keys.add(importKeys, L"Import shortcut profile\u2026", busy);
}
// A fading hint centered over the picture: in the upper part, or just above the dock for timeline drags.
void App::showHint(const std::wstring &text, int keysOf, const std::wstring &trail, bool nearDock) {
    if (speedPanel.visible())
        return;
    if (popup || IsIconic(window) || !IsWindowVisible(window))
        return;
    const auto keys = keysOf ? shortcuts.label(static_cast<Id>(keysOf)) : std::wstring{};
    RECT box = client(window);
    MapWindowPoints(window, nullptr, reinterpret_cast<POINT *>(&box), 2);
    POINT center{(box.left + box.right) / 2, box.top + std::max<LONG>(dip(96, dpi), height(box) / 5)};
    RECT dock{};
    if (nearDock && transportVisible && GetWindowRect(bottom, &dock))
        center.y = dock.top - dip(preview && preview->visible() ? 150 : 34, dpi);
    hint.show(text, keys, keys.empty() ? std::wstring{} : trail, center, dpi, allowGlass);
}
void App::beginScrub(double fraction, double x) {
    fineScrub.begin(fraction, x);
    scrubRateShown = 1;
    // Teach the gesture a few times per run.
    if (scrubTipsShown < 3 && state.duration > 0) {
        ++scrubTipsShown;
        showHint(L"Drag up for finer scrubbing", 0, {}, true);
    }
}
double App::scrubFraction(double x, double absolute, double distancePixels, double railPixels) {
    const double value = fineScrub.move(x, absolute, distancePixels * 96.0 / dpi, railPixels);
    if (fineScrub.rate() != scrubRateShown) {
        scrubRateShown = fineScrub.rate();
        showHint(lp::ui::scrubRateLabel(scrubRateShown), 0, {}, true);
    }
    return value;
}
void App::zoomHint(double previousZoom) {
    if (desiredView.zoom <= 1e-6 || desiredView.zoom == previousZoom)
        return;
    wchar_t text[48]{};
    swprintf(text, std::size(text), L"Zoom %.1f×", std::exp2(desiredView.zoom));
    showHint(text, fitView, L"fit to window");
}
// Dock Back/Forward clicks and taps show their keyboard shortcut. Keyboard input does not.
void App::skipHint(int item) {
    if (item != id(Action::Back) && item != id(Action::Forward))
        return;
    const auto *entry = find(item == id(Action::Back) ? seekBack : seekNext);
    if (!entry || unavailable(*entry))
        return;
    showHint((item == id(Action::Back) ? L"Back " : L"Forward ") + std::to_wstring(transportStepSeconds) +
                 L" s",
             entry->id, L"on keyboard");
}
void App::framing(int item, std::optional<POINT> at, double steps) {
    const RECT box = client(video);
    const lp::ui::TouchPoint size{static_cast<double>(width(box)), static_cast<double>(height(box))};
    const lp::ui::TouchPoint from =
        at ? lp::ui::TouchPoint{static_cast<double>(at->x), static_cast<double>(at->y)}
           : lp::ui::TouchPoint{size.x / 2, size.y / 2};
    auto to = from;
    if (item == panLeft || item == panRight)
        to.x += size.x * (item == panRight ? 0.08 : -0.08);
    if (item == panUp || item == panDown)
        to.y += size.y * (item == panDown ? 0.08 : -0.08);
    const double scale =
        item == zoomIn || item == zoomOut ? std::exp2((item == zoomIn ? .25 : -.25) * steps) : 1;
    const auto next =
        lp::ui::touchViewTransform(desiredView, {from, to, scale}, size, state.videoGeometry.aspect(),
                                   state.videoGeometry.displayHeight);
    if (next != desiredView) {
        const double before = desiredView.zoom;
        desiredView = next;
        engine->setViewTransform(desiredView);
        zoomHint(before);
    }
}
void App::open(const std::wstring &path) {
    if (path.empty())
        return;
    clearFolder();
    playFile(path);
    scanFolder(path, FolderRequest::CurrentFile);
}
void App::openFiles(std::vector<std::wstring> paths) {
    if (!paths.empty()) {
        requestedPaste.reset();
        pendingNeighbor.reset();
        folderRequest = paths.size() == 1 ? FolderRequest::SingleFile : FolderRequest::ExplicitList;
        pendingFolderId = folderScanner->requestFiles(std::move(paths));
    }
}
void App::refreshPlaylist(bool opening) {
    if (!opening && !playlist.visible()) {
        playlist.setRows({}, std::nullopt);
        return;
    }
    if (folder.paths.empty()) {
        playlist.setRows(folder.names, folder.current);
        return;
    }
    const auto less = [](const std::wstring &a, const std::wstring &b) {
        return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    };
    std::map<std::wstring, size_t, decltype(less)> counts(less);
    for (const auto &name : folder.names)
        ++counts[name];
    auto labels = folder.names;
    for (size_t i = 0; i < labels.size(); ++i) {
        if (counts[folder.names[i]] > 1)
            labels[i] += L"  ·  " + std::filesystem::path(folder.paths[i]).parent_path().wstring();
    }
    playlist.setRows(labels, folder.current);
}
void App::selectFile(size_t index) {
    if (index >= folder.names.size())
        return;
    requestedPaste.reset();
    pendingNeighbor = index;
    if (!folder.paths.empty()) {
        folderRequest = FolderRequest::ExplicitItem;
        pendingFolderId = folderScanner->requestFile(folder.pathAt(index));
    } else {
        scanFolder(folder.pathAt(index), FolderRequest::Neighbor);
    }
}
void App::clearFolder() {
    folderScanner->cancel();
    pendingFolderId = 0;
    pendingNeighbor.reset();
    folder = {};
    currentPath.clear();
    refreshPlaylist();
}
void App::scanFolder(const std::wstring &path, FolderRequest request) {
    folderRequest = request;
    if (request != FolderRequest::Neighbor)
        pendingNeighbor.reset();
    pendingFolderId = folderScanner->request(path, request == FolderRequest::OpenFolder);
}
std::optional<size_t> App::neighbor(Id item) const {
    return folder.neighbor(item == previousFile ? -1 : 1, pendingNeighbor);
}
void App::acceptFolder() {
    auto result = folderScanner->take();
    if (!result || result->requestId != pendingFolderId)
        return;
    pendingFolderId = 0;
    auto selected = std::exchange(pendingNeighbor, std::nullopt);
    // An individual network file is an explicit one-item playlist. Do not enumerate its NAS folder.
    if (folderRequest == FolderRequest::SingleFile && result->current && result->error.empty() &&
        !lp::shareMediaPath(result->pathAt(*result->current))) {
        open(result->pathAt(*result->current));
        return;
    }
    if (folderRequest == FolderRequest::ExplicitItem) {
        if (result->error.empty() && result->current && selected && *selected < folder.names.size()) {
            folder.current = selected;
            playlist.setPlaying(selected);
            playFile(result->pathAt(*result->current));
        } else
            feedback(L"That playlist file is no longer available.");
        return;
    }
    if (folderRequest == FolderRequest::CurrentFile) {
        folder = std::move(*result);
        refreshPlaylist();
        if (!folder.error.empty())
            feedback(folder.error);
        return;
    }
    if (result->error.empty() && result->current) {
        folder = std::move(*result);
        refreshPlaylist();
        playFile(folder.pathAt(*folder.current));
        if (folder.omitted)
            feedback(L"Some selected files could not be added to the playlist.");
        return;
    }
    const bool missingNeighbor = folderRequest == FolderRequest::Neighbor;
    feedback(!result->error.empty() ? result->error
             : missingNeighbor      ? L"That file is no longer available."
                                    : L"No supported media files in this folder.");
    // The current source keeps playing. Rebuild its neighbors if the directory changed,
    // or if opening a folder superseded the initial scan of the current file.
    if (!currentPath.empty() && folder.paths.empty() && (missingNeighbor || !folder.current))
        scanFolder(currentPath, FolderRequest::CurrentFile);
}
void App::playFile(const std::wstring &path) {
    currentPath = path;
    restoreClick = false;
    resetSourceView();
    localMessage.clear();
    engine->open(path, lp::shareMediaPath(path));
    refresh();
    reveal();
}
void App::cameraMenu(const lp::CameraList &list) {
    reveal(Layer::Title);
    Popup p(window, dpi, view.touch);
    p.add(0, L"Choose a camera", MF_GRAYED);
    p.sep();
    if (list.devices.empty())
        p.add(0, list.error.empty() ? L"No video inputs available" : list.error, MF_GRAYED);
    std::vector<std::wstring> seen;
    for (size_t i = 0; i < list.devices.size(); ++i) {
        auto label = list.devices[i].label;
        auto ordinal = std::count(seen.begin(), seen.end(), label) + 1;
        seen.push_back(label);
        if (ordinal > 1)
            label += L" (" + std::to_wstring(ordinal) + L")";
        p.add(500 + static_cast<int>(i), menuText(label));
    }
    p.sep();
    p.add(1, L"Cancel");
    RECT anchor{};
    GetWindowRect(control(Action::OpenMenu)->hwnd, &anchor);
    const auto revision = sourceRevision;
    auto selected = trackMenu(p, TPM_RIGHTALIGN, {anchor.right, anchor.bottom});
    if (!IsWindow(window) || closing)
        return;
    reveal();
    if (revision == sourceRevision && selected >= 500 &&
        static_cast<size_t>(selected - 500) < list.devices.size()) {
        restoreClick = false;
        localMessage.clear();
        const auto &device = list.devices[selected - 500];
        clearFolder();
        resetSourceView();
        engine->camera(device.selector, device.label);
    }
}
void App::startPasteRead() {
    readingPaste = *requestedPaste;
    if (!pastedAddress.start(
            window, [sequence = readingPaste] { return lp::ui::readClipboardAddress(sequence); },
            std::wstring{})) {
        requestedPaste.reset();
        feedback(L"Could not read the clipboard. Try Paste and play URL again.");
    }
}
void App::playUrl(std::wstring url, bool earlyPlayback, bool keepPanel) {
    requestedPaste.reset();
    clearFolder();
    resetSourceView(keepPanel);
    engine->openDirectUrl(std::move(url), earlyPlayback);
}
// Handles finished background jobs. Workers post taskReady; this runs from that posted message, never
// from inside a timer callback, and defers while a menu or dialog is open (ModalScope reposts on exit).
void App::tasks() {
    if (closing)
        return;
    if (popup)
        return;
    if (!IsWindowEnabled(window)) {
        // A dialog this window does not track disabled it. Retry shortly instead of opening UI under it.
        SetTimer(window, taskTimer, 250, nullptr);
        return;
    }
    KillTimer(window, taskTimer);
    if (auto result = pastedAddress.take(); result && requestedPaste) {
        if (*requestedPaste != readingPaste) {
            startPasteRead();
        } else {
            requestedPaste.reset();
            if (lp::validDirectUrl(*result) || lp::validRtmpUrl(*result))
                playUrl(std::move(*result), false, false);
            else
                feedback(L"Copy one RTMP, RTMPS or direct HTTP(S) MP4 link, then paste again.");
        }
    }
    if (auto result = keyJob.take()) {
        if (result->error.empty()) {
            shortcuts = std::move(result->profile);
            heldStopKey = 0;
            if (!result->notice.empty())
                feedback(std::move(result->notice));
            else if (!initialProfile)
                feedback(shortcuts.editor ? L"Editor shortcuts active." : L"Player shortcuts active.");
        } else {
            ModalScope modal(*this);
            lp::ui::showNotice(window, L"Keyboard shortcuts", result->error.c_str());
        }
        initialProfile = false;
        if (!IsWindow(window) || closing)
            return;
    }
    if (auto result = repair.take()) {
        engine->recheckRuntime();
        {
            ModalScope modal(*this);
            lp::ui::showNotice(window, L"Update codecs", result->c_str());
        }
        if (!IsWindow(window) || closing)
            return;
        reveal();
    }
    if (auto list = cameras.take()) {
        // Opening another source while the devices were listed makes the late menu irrelevant.
        if (cameraRevision == sourceRevision)
            cameraMenu(*list);
    }
}
void App::showMenu(Action anchorAction) {
    heldStopKey = 0;
    const auto anchorLayer = control(anchorAction)->layer;
    reveal(anchorLayer);
    Popup menu(window, dpi, view.touch);
    const bool decoder = anchorAction == Action::Decoder;
    if (decoder) {
        menu.add(0, menuText(videoOnScreen() ? view.decoderLabel : L"No video stream"), MF_GRAYED);
        if (videoOnScreen()) {
            auto field = [&menu](const wchar_t *name, const std::wstring &value) {
                menu.add(0, menuText(std::wstring(name) + L"   " + (value.empty() ? L"Unknown" : value)),
                         MF_GRAYED);
            };
            field(L"Stream codec ID", state.codec);
            field(L"Profile", state.profile);
            field(L"Source pixel format", state.sourcePixelFormat);
            field(L"Decoder", state.decoder);
            if (!state.decoderChanging && !state.hwdec.empty() && state.hwdec != L"no") {
                field(L"Hardware API", state.hwdec);
                field(L"Frame transfer", state.hwdec.ends_with(L"-copy") ? L"Copy-back" : L"Unknown");
            }
        }
        if (videoOnScreen() && !state.decoderChanging &&
            state.policy == lp::DecodePolicy::HardwarePreferred && state.hwdec == L"no")
            menu.add(0, L"Hardware requested. Software is active.", MF_GRAYED);
        menu.sep();
        menu.add(0, L"Decode preference", MF_GRAYED);
        for (auto [item, label, policy] :
             {std::tuple{autoDecode, L"Automatic", lp::DecodePolicy::Auto},
              {hardwareDecode, L"Prefer hardware", lp::DecodePolicy::HardwarePreferred},
              {softwareDecode, L"Use software", lp::DecodePolicy::Software}})
            menu.add(item, label, state.policy == policy ? MF_CHECKED : 0);
    } else {
        auto keyLabel = [&](Id item, std::wstring label) {
            auto keys = shortcuts.label(item);
            return keys.empty() ? label : label + L"\t" + keys;
        };
        menu.add(id(Action::Open), keyLabel(openMedia, L"Open file\u2026"));
        menu.add(openUrl, keyLabel(openUrl, find(openUrl)->label));
        menu.add(pasteUrl, keyLabel(pasteUrl, find(pasteUrl)->label));
        menu.add(openFolder, keyLabel(openFolder, find(openFolder)->label));
        menu.add(chooseCamera, keyLabel(chooseCamera, L"Open camera\u2026"));
        menu.add(closeFile, keyLabel(closeFile, L"Close current source"),
                 unavailable(*find(closeFile)) ? MF_GRAYED : 0);
        menu.add(togglePlaylist, keyLabel(togglePlaylist, find(togglePlaylist)->label),
                 playlist.visible() ? MF_CHECKED : 0);
        auto &files = menu.group(folder.paths.empty() ? L"Files in this folder" : L"Files in this playlist");
        for (auto item : {previousFile, nextFile}) {
            std::wstring label(find(item)->label);
            const auto index = neighbor(item);
            if (index)
                label += L"  ·  " + menuText(folder.names[*index]);
            files.add(item, keyLabel(item, label), index ? 0 : MF_GRAYED);
        }
        menu.sep();
        menu.add(id(Action::Decoder), L"Decoder details\u2026");
        for (auto item : {compactInspector, detailedInspector}) {
            auto mode =
                item == compactInspector ? lp::ui::InspectorView::Compact : lp::ui::InspectorView::Detailed;
            menu.add(item, keyLabel(item, find(item)->label), inspector.view() == mode ? MF_CHECKED : 0);
        }
        reviewMenu(menu);
        if (videoOnScreen())
            menu.add(fitView, keyLabel(fitView, L"Fit video to window"),
                     desiredView != lp::ViewTransform{} ? 0 : MF_GRAYED);
        auto &settings = menu.group(L"Settings");
        settings.add(components, L"Update codecs\u2026");
        settings.sep();
        for (auto item : {rememberPositions, clearPositions}) {
            const auto &entry = *find(item);
            settings.add(item, keyLabel(item, entry.label),
                         (unavailable(entry) ? MF_GRAYED : 0) |
                             (item == rememberPositions && state.rememberPositions ? MF_CHECKED : 0));
        }
        settings.sep();
        auto &output = settings.group(L"Audio output");
        output.add(audioExclusiveItem, L"Exclusive mode (WASAPI)", audioSettings.exclusive ? MF_CHECKED : 0);
        output.add(audioPassthroughItem, L"Bitstream passthrough (Dolby / DTS receiver)",
                   audioSettings.passthrough ? MF_CHECKED : 0);
        output.sep();
        output.add(audioApplyItem, L"Apply now (reopen current file)",
                   state.audioOutputPending && state.loaded && !state.remote && !state.camera ? 0
                                                                                              : MF_GRAYED);
        if (!state.audioOutputFormat.empty())
            output.add(0,
                       menuText(L"Output   " + state.audioOutputFormat +
                                (state.passthroughActive ? L" · passthrough" : L"")),
                       MF_GRAYED);
        menu.sep();
        menu.add(id(Action::Fullscreen),
                 keyLabel(fullScreen, fullscreen ? L"Leave fullscreen" : L"Fullscreen"));
    }
    RECT anchor{};
    GetWindowRect(control(anchorAction)->hwnd, &anchor);
    const bool atContact = anchorAction == Action::OpenMenu && contextPoint.has_value();
    const POINT placement =
        atContact ? *contextPoint : POINT{anchor.right, decoder ? anchor.top : anchor.bottom};
    contextPoint.reset();
    const auto revision = sourceRevision;
    const auto listingAtOpen = folder.requestId;
    const auto requestAtOpen = pendingFolderId;
    auto tracksAtOpen = state.subtitles;
    const auto audioAtOpen = state.audioTracks;
    const int selected = trackMenu(
        menu, (atContact ? TPM_LEFTALIGN : TPM_RIGHTALIGN) | (decoder ? TPM_BOTTOMALIGN : TPM_TOPALIGN),
        placement);
    if (!IsWindow(window) || closing)
        return;
    if (atContact)
        clearContacts();
    reveal(anchorLayer);
    if (selected >= firstAudioTrack && selected < firstAudioTrack + static_cast<int>(audioAtOpen.size())) {
        if (revision == sourceRevision && state.loaded && state.audioTracks == audioAtOpen)
            engine->audio(lp::AudioAction::Select,
                          audioAtOpen[static_cast<size_t>(selected - firstAudioTrack)].id);
    } else if (selected >= selectSubtitle &&
               selected <= selectSubtitle + static_cast<int>(tracksAtOpen.size())) {
        if (revision == sourceRevision && state.loaded)
            engine->subtitle(lp::SubtitleAction::Select, {},
                             selected == selectSubtitle
                                 ? 0
                                 : tracksAtOpen[static_cast<size_t>(selected - selectSubtitle - 1)].id);
    } else if (selected >= subtitleLanguageItem &&
               selected <= subtitleLanguageItem + static_cast<int>(menuLanguages.size())) {
        chooseSubtitleLanguage(selected == subtitleLanguageItem
                                   ? std::wstring{}
                                   : menuLanguages[static_cast<size_t>(selected - subtitleLanguageItem - 1)]);
    } else if ((selected == previousFile || selected == nextFile) &&
               (listingAtOpen != folder.requestId || requestAtOpen != pendingFolderId)) {
        feedback(L"The folder changed. Open the menu again.");
    } else if (selected && revision == sourceRevision)
        command(selected);
}
void App::command(int item, int steps) {
    // The window is hidden and waiting for engine shutdown. A late queued command must not open dialogs
    // owned by it, which the shutdown deadline would destroy underneath their modal loops.
    if (closing)
        return;
    cancelRightDrag();
    if (item == aiCaptions || item == aiTranslation || item == aiBilingual) {
        feedback(std::wstring(find(item)->label) + L": Not available");
        return;
    }
    restoreClick = false;
    touchRestore = false;
    if (speedPanel.visible() && item != slower && item != faster && item != normalSpeed && item != speedMenu)
        speedPanel.hide(lp::ui::SpeedPanel::FocusAfterHide::Window);
    const auto source = std::find_if(controls.begin(), controls.end(),
                                     [item](const Control &b) { return id(b.action) == item; });
    if (source != controls.end())
        reveal(source->layer);
    if (const auto *entry = find(item)) {
        if (const auto *reason = unavailable(*entry)) {
            feedback(reason);
            return;
        }
    }
    if (item == pasteUrl) {
        requestedPaste = GetClipboardSequenceNumber();
        if (!pastedAddress.busy())
            startPasteRead();
        return;
    }
    if (item == openUrl) {
        requestedPaste.reset();
        inspector.hide();
        playlist.hide();
        const bool shown = urlPanel.show(
            window, state,
            [this](std::wstring url, bool earlyPlayback) { playUrl(std::move(url), earlyPlayback, true); },
            [this] {
                requestedPaste.reset(); // Cancel is a source choice too; a pending paste must not start.
                clearFolder();
                resetSourceView();
                engine->stop();
            });
        if (!shown)
            feedback(L"The URL entry could not open.");
        return;
    }
    if (item == togglePlaylist) {
        urlPanel.hide();
        if (playlist.visible())
            playlist.hide();
        else {
            inspector.hide();
            refreshPlaylist(true);
            playlist.show();
            playlist.layout(client(window), dpi);
            if (!playlist.visible())
                feedback(L"The playlist could not open.");
        }
        return;
    }
    if (item == compactInspector || item == detailedInspector || item == systemCaptions) {
        urlPanel.hide();
        using lp::ui::InspectorView;
        const auto mode = item == systemCaptions     ? InspectorView::SystemCaptions
                          : item == compactInspector ? InspectorView::Compact
                                                     : InspectorView::Detailed;
        if (inspector.view() == mode)
            inspector.hide();
        else {
            playlist.hide();
            inspector.show(mode, state, view.decoderLabel);
            inspector.layout(client(window), dpi);
            if (!inspector.visible())
                feedback(item == systemCaptions ? L"Caption guidance could not open."
                                                : L"Video information could not open.");
        }
        return;
    }
    if (item == openFolder) {
        std::wstring path;
        {
            ModalScope modal(*this);
            path = pickFolder(window, L"Open media folder");
        }
        if (!path.empty() && !closing)
            scanFolder(path, FolderRequest::OpenFolder);
        return;
    }
    if (item == audioExclusiveItem || item == audioPassthroughItem) {
        auto next = audioSettings;
        if (item == audioExclusiveItem)
            next.exclusive = !next.exclusive;
        else
            next.passthrough = !next.passthrough;
        setAudioOutput(next);
        return;
    }
    if (item == audioApplyItem) {
        if (state.audioOutputPending)
            engine->reopenCurrent();
        else
            feedback(L"The current file already uses these audio output settings.");
        return;
    }
    if (item == previousFile || item == nextFile) {
        if (const auto index = neighbor(static_cast<Id>(item)))
            selectFile(*index);
        return;
    }
    if (item >= playerPreset && item <= editBindings) {
        if (keyJob.busy())
            return;
        const lp::ui::ShortcutResult failed{{}, L"The shortcut profile could not be saved."};
        bool started = false;
        if (item == editBindings) {
            std::optional<lp::ui::ShortcutProfile> edited;
            {
                ModalScope modal(*this);
                edited = lp::ui::editShortcuts(window, shortcuts);
            }
            if (!edited || closing)
                return;
            started = keyJob.start(
                window,
                [result = lp::ui::ShortcutResult{std::move(*edited), {}}]() mutable {
                    return lp::ui::saveShortcuts(std::move(result));
                },
                failed);
        } else if (item == importKeys) {
            std::wstring file;
            {
                ModalScope modal(*this);
                file = pickFile(window, Pick::Shortcuts);
            }
            if (file.empty() || closing)
                return;
            started = keyJob.start(
                window,
                [path = std::move(file)] { return lp::ui::saveShortcuts(lp::ui::importShortcuts(path)); },
                failed);
        } else {
            started = keyJob.start(
                window,
                [current = shortcuts, editor = item == editorPreset] {
                    return lp::ui::saveShortcuts(lp::ui::changePreset(current, editor));
                },
                failed);
        }
        if (!started)
            feedback(L"Keyboard shortcuts are busy. Try again.");
        return;
    }
    if (item >= seekFineBack && item <= seekLongNext) {
        const double offset = item <= seekFineNext ? 1.0 : 30.0;
        engine->seekBy(item == seekFineBack || item == seekLongBack ? -offset : offset);
        return;
    }
    if (item == rememberPositions || item == clearPositions) {
        if (item == rememberPositions)
            engine->toggleRememberPositions();
        else
            engine->clearSavedPositions();
        return;
    }
    if (item == repeatFile) {
        engine->toggleFileRepeat();
        return;
    }
    if (item == undoSeek || item == redoSeek) {
        engine->seekHistory(item == redoSeek);
        return;
    }
    if (item == seekStart) {
        engine->seek(0);
        return;
    }
    if (item == previousFrame || item == nextFrame) {
        engine->frameStep(item == nextFrame);
        return;
    }
    if (item >= rangeSetA && item <= rangeEndOfMedia) {
        using R = lp::RangeCommand;
        constexpr std::array actions{R::SetA,   R::SetB,   R::Toggle,  R::Clear,        R::SetIn,
                                     R::SetOut, R::GotoIn, R::GotoOut, R::SetEndOfMedia};
        static_assert(actions.size() == rangeEndOfMedia - rangeSetA + 1);
        engine->range(actions[static_cast<size_t>(item - rangeSetA)]);
        return;
    }
    if (item == volumeDown || item == volumeUp) {
        engine->changeVolume((item == volumeUp ? 5.0 : -5.0) * steps);
        return;
    }
    if (item >= audioNext && item <= audioReset) {
        using A = lp::AudioAction;
        constexpr std::array actions{A::Next, A::Earlier, A::Later, A::ResetDelay};
        engine->audio(actions.at(static_cast<size_t>(item - audioNext)));
        return;
    }
    if (item >= slower && item <= shuttleNext) {
        using R = lp::RateCommand;
        constexpr std::array rates{R::Slower,         R::Faster,      R::Reset,
                                   R::ShuttleReverse, R::ShuttleStop, R::ShuttleForward};
        engine->changeRate(rates.at(static_cast<size_t>(item - slower)));
        return;
    }
    if (item >= saveFrame && item <= copyFrameSub) {
        engine->capture(item == copyFrame || item == copyFrameSub,
                        item == saveFrameSub || item == copyFrameSub, captureFolder);
        return;
    }
    if (item == captureDirectory || item == defaultDirectory) {
        std::wstring chosen;
        if (item == captureDirectory) {
            {
                ModalScope modal(*this);
                chosen = pickFolder(window, L"Choose capture folder");
            }
            if (chosen.empty() || closing)
                return;
        }
        const auto result =
            RegSetKeyValueW(HKEY_CURRENT_USER, prefsKey, L"CaptureFolder", REG_SZ, chosen.c_str(),
                            static_cast<DWORD>((chosen.size() + 1) * sizeof(wchar_t)));
        captureFolder = std::move(chosen);
        feedback(result == ERROR_SUCCESS ? L"Capture folder updated."
                                         : L"Capture folder set for this session.");
        return;
    }
    if (item >= zoomIn && item <= panDown) {
        framing(item);
        return;
    }
    if (item >= subVisible && item <= subStyleReset) {
        using S = lp::SubtitleAction;
        constexpr std::array actions{S::Toggle,     S::Next,    S::Load,   S::Earlier, S::Later,
                                     S::ResetDelay, S::Smaller, S::Larger, S::Font,    S::ResetStyle};
        std::wstring value;
        const auto revision = sourceRevision;
        if (item == subLoad || item == subFont) {
            ModalScope modal(*this);
            if (item == subLoad) {
                value = pickFile(window, Pick::Subtitle);
            } else {
                LOGFONTW font{};
                font.lfWeight = FW_NORMAL;
                font.lfHeight = -MulDiv(11, static_cast<int>(dpi), 72);
                font.lfCharSet = DEFAULT_CHARSET;
                const auto family = state.subtitleFont.substr(0, LF_FACESIZE - 1);
                std::copy(family.begin(), family.end(), font.lfFaceName);
                CHOOSEFONTW dialog{};
                dialog.lStructSize = sizeof(dialog);
                dialog.hwndOwner = window;
                dialog.lpLogFont = &font;
                dialog.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_NOSIZESEL;
                if (ChooseFontW(&dialog))
                    value = font.lfFaceName;
            }
        }
        if ((item == subLoad || item == subFont) && (value.empty() || revision != sourceRevision || closing))
            return;
        engine->subtitle(actions.at(static_cast<size_t>(item - subVisible)), std::move(value));
        return;
    }
    if (item >= subRaise && item <= subPositionReset) {
        constexpr std::array actions{lp::SubtitleAction::Raise, lp::SubtitleAction::Lower,
                                     lp::SubtitleAction::ResetPosition};
        engine->subtitle(actions.at(static_cast<size_t>(item - subRaise)), {}, state.subtitleTrack);
        return;
    }
    if (item >= regularWindow && item <= fitWindowToScreen) {
        setWindowSize(static_cast<Id>(item));
        return;
    }
    if (item == fitView || item == actualSize) {
        const bool toActual = item == actualSize && !desiredView.atActualSize();
        desiredView = {};
        desiredView.nativeSize = toActual;
        engine->setViewTransform(desiredView);
        return;
    }
    if (item == chooseCamera) {
        requestedPaste.reset();
        if (!cameras.busy()) {
            cameraRevision = sourceRevision;
            if (!cameras.start(window, lp::enumerateCameras,
                               lp::CameraList{{}, L"Video inputs could not be listed."}))
                feedback(L"Video inputs could not be listed.");
        }
        return;
    }
    if (item == closeFile) {
        requestedPaste.reset();
        clearFolder();
        localMessage.clear();
        resetSourceView();
        engine->stop();
        return;
    }
    if (item == components) {
        reveal(Layer::Title);
        Popup p(window, dpi, view.touch);
        p.add(0, L"Update codecs", MF_GRAYED);
        p.add(0, L"Supported by this player   " + wide(LP_MPV_VERSION), MF_GRAYED);
        switch (state.runtimeStatus) {
        case lp::RuntimeStatus::Verified:
            p.add(0, L"Installed and verified   " + wide(LP_MPV_VERSION), MF_GRAYED);
            break;
        case lp::RuntimeStatus::Checking:
            p.add(0, L"Checking installed component\u2026", MF_GRAYED);
            break;
        case lp::RuntimeStatus::Missing:
            p.add(0, L"Installed component missing", MF_GRAYED);
            break;
        case lp::RuntimeStatus::Failed:
            p.add(0, L"Installed component failed verification", MF_GRAYED);
            break;
        }
        if (!state.runtimeError.empty())
            p.add(0, menuText(state.runtimeError), MF_GRAYED);
        p.sep();
        p.add(installComponent, L"Install or repair from local file\u2026", repair.busy() ? MF_GRAYED : 0);
        p.add(recheckCodecs, L"Recheck installed component",
              state.runtimeStatus == lp::RuntimeStatus::Checking ? MF_GRAYED : 0);
        p.add(0, L"New codec versions ship with a compatible player build.", MF_GRAYED);
        RECT anchor{};
        GetWindowRect(control(Action::OpenMenu)->hwnd, &anchor);
        auto selected = trackMenu(p, TPM_RIGHTALIGN, {anchor.right, anchor.bottom});
        if (!IsWindow(window) || closing)
            return;
        reveal();
        if (selected)
            PostMessageW(window, runCommand, selected, 0);
        return;
    }
    if (item == recheckCodecs) {
        engine->recheckRuntime();
        feedback(L"Checking installed codecs\u2026");
        return;
    }
    if (item == installComponent) {
        if (repair.busy())
            return;
        std::wstring path;
        {
            ModalScope modal(*this);
            path = pickFile(window, Pick::Runtime);
        }
        if (closing)
            return;
        if (!path.empty()) {
            if (!repair.start(
                    window, [source = std::filesystem::path(path)] { return lp::installRuntime(source); },
                    std::wstring(L"The playback component could not be installed.")))
                feedback(L"The playback component could not be installed.");
        } else
            feedback(L"Codec installation canceled.");
        return;
    }
    if (item >= autoDecode && item <= softwareDecode) {
        auto policy = item == autoDecode       ? lp::DecodePolicy::Auto
                      : item == hardwareDecode ? lp::DecodePolicy::HardwarePreferred
                                               : lp::DecodePolicy::Software;
        engine->setPolicy(policy);
        return;
    }
    if (item < id(Action::Open) || item > id(Action::Speed))
        return;
    switch (static_cast<Action>(item - controlBase)) {
    case Action::Open: {
        std::wstring error;
        std::vector<std::wstring> paths;
        {
            ModalScope modal(*this);
            paths = pickFiles(window, Pick::Media, error);
        }
        if (closing)
            break;
        if (!error.empty())
            feedback(std::move(error));
        else
            openFiles(std::move(paths));
        break;
    }
    case Action::OpenMenu:
        showMenu(Action::OpenMenu);
        break;
    case Action::Decoder:
        showMenu(Action::Decoder);
        break;
    case Action::Speed:
        if (speedPanel.visible()) {
            speedPanel.hide();
            break;
        }
        inspector.hide();
        playlist.hide();
        urlPanel.hide();
        preview->hide();
        hint.hide();
        if (!speedPanel.show(window, control(Action::Speed)->hwnd, dpi, view.rate))
            feedback(L"Speed controls could not open.");
        break;
    case Action::PlayPause:
        engine->togglePause();
        break;
    case Action::Back:
        engine->seekBy(-transportStepSeconds);
        break;
    case Action::Forward:
        engine->seekBy(transportStepSeconds);
        break;
    case Action::Mute:
        engine->toggleMute();
        break;
    case Action::Fullscreen:
        toggleFullscreen();
        break;
    case Action::Maximize:
        if (fullscreen)
            toggleFullscreen();
        ShowWindow(window, IsZoomed(window) ? SW_RESTORE : SW_MAXIMIZE);
        break;
    case Action::Minimize:
        ShowWindow(window, SW_MINIMIZE);
        break;
    case Action::Close:
        PostMessageW(window, WM_CLOSE, 0, 0);
        break;
    default:
        break;
    }
}
void App::updateSlider(Control &b, int x, bool commit) {
    setSlider(b.action, static_cast<double>(x) / std::max(1, width(client(b.hwnd)) - 1), commit);
}
void App::previewAt(double fraction) {
    if (state.remote || speedPanel.visible())
        return;
    if (preview)
        preview->show(control(Action::Seek)->hwnd, dpi, state, currentPath, fraction,
                      GetTickCount64() < deferPreviewUntil);
}
void App::setSlider(Action action, double fraction, bool commit, uint64_t gesture) {
    restoreClick = false;
    touchRestore = false;
    double ratio = std::clamp(fraction, 0.0, 1.0);
    if (action == Action::Seek) {
        view.position = state.duration * ratio;
        if (state.partialUrl)
            view.position = std::min(view.position, state.availableUntil);
        if (commit) {
            preview->hide();
            engine->seek(view.position, gesture);
            if (state.partialUrl && state.duration > 0)
                SendMessageW(control(Action::Seek)->hwnd, TBM_SETPOS, FALSE,
                             static_cast<LPARAM>(view.position * 1000 / state.duration));
        } else {
            previewAt(ratio);
        }
    } else {
        view.volume = std::round(ratio * 100);
        if (commit)
            engine->setVolume(view.volume);
    }
    invalidateTransport(); // Repaints only when the playhead pixel, clock or volume changes.
}
void App::adjust(Control &b, int step) {
    if (b.action == Action::Seek)
        command(id(step > 0 ? Action::Forward : Action::Back));
    else if (b.action == Action::Volume)
        command(step > 0 ? volumeUp : volumeDown);
}
void App::toggleFullscreen() {
    if (!fullscreen) {
        const auto bounds = fullscreenBounds(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST));
        if (!bounds || !GetWindowPlacement(window, &previous))
            return;
        fullscreen = true;
        updateWindowCorners();
        SetWindowLongPtrW(window, GWL_STYLE, WS_POPUP | WS_CLIPCHILDREN | WS_VISIBLE);
        SetWindowPos(window, HWND_TOP, bounds->left, bounds->top, width(*bounds), height(*bounds),
                     SWP_FRAMECHANGED);
    } else {
        fullscreen = false;
        updateWindowCorners();
        SetWindowLongPtrW(window, GWL_STYLE, windowStyle | WS_VISIBLE);
        SetWindowPlacement(window, &previous);
        SetWindowPos(window, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    }
    reveal();
    refresh();
    layout();
}
void App::tab(bool backward) {
    keyboardFocus = true;
    auto it =
        std::find_if(controls.begin(), controls.end(), [](const Control &b) { return b.hwnd == GetFocus(); });
    int count = static_cast<int>(controls.size());
    int pos = it == controls.end() ? (backward ? 0 : -1) : static_cast<int>(it - controls.begin());
    for (int i = 0; i < count; ++i) {
        pos = (pos + (backward ? count - 1 : 1)) % count;
        auto &b = controls[static_cast<size_t>(pos)];
        // A band can be hidden from the pointer while its controls are still tabbable.
        if ((GetWindowLongPtrW(b.hwnd, GWL_STYLE) & WS_VISIBLE) && IsWindowEnabled(b.hwnd)) {
            view.focus = b.action;
            reveal(b.layer);
            SetFocus(b.hwnd);
            invalidatePlane(plane(b.layer));
            return;
        }
    }
}
bool App::key(UINT vk, bool ctrl, bool shift, bool alt, bool repeat) {
    if (right.held && vk == VK_ESCAPE) {
        cancelRightDrag();
        return true;
    }
    if (popup || (GetKeyState(VK_LWIN) & 0x8000) || (GetKeyState(VK_RWIN) & 0x8000))
        return false;
    auto focus = GetFocus();
    const unsigned modifiers = (ctrl ? Ctrl : 0) | (shift ? Shift : 0) | (alt ? Alt : 0);
    if (urlPanel.owns(focus)) {
        const auto *entry = shortcuts.resolve(vk, modifiers);
        if (ctrl && !alt && (vk == 'O' || vk == 'U' || (vk == 'W' && shift)) && entry &&
            (entry->id == openMedia || entry->id == openFolder || entry->id == closeFile ||
             entry->id == openUrl)) {
            if (!repeat)
                command(entry->id);
            return true;
        }
        return false;
    }
    if (inspector.visible() && vk == VK_ESCAPE && !modifiers) {
        if (!repeat)
            inspector.hide();
        return true;
    }
    if (inspector.owns(focus)) {
        const auto *entry = shortcuts.resolve(vk, modifiers);
        if (vk == 'I' && ctrl && !alt && entry &&
            (entry->id == compactInspector || entry->id == detailedInspector)) {
            if (!repeat)
                command(entry->id);
            return true;
        }
        return false;
    }
    if (playlist.visible() && vk == VK_ESCAPE && !modifiers) {
        if (!repeat)
            playlist.hide();
        return true;
    }
    if (playlist.owns(focus)) {
        const auto *entry = shortcuts.resolve(vk, modifiers);
        if (entry && (entry->id == togglePlaylist || entry->id == openMedia || entry->id == openFolder ||
                      entry->id == closeFile || entry->id == fullScreen)) {
            if (!repeat)
                command(entry->id);
            return true;
        }
        return false;
    }
    const bool inSpeedPanel = speedPanel.visible() && speedPanel.owns(focus);
    if (inSpeedPanel) {
        const auto *entry = shortcuts.resolve(vk, modifiers);
        if (!entry || (entry->id != slower && entry->id != faster && entry->id != normalSpeed &&
                       entry->id != openMedia && entry->id != openFolder && entry->id != closeFile &&
                       entry->id != fullScreen))
            return false;
    }
    if (!inSpeedPanel && focus && focus != window && focus != video && focus != canvas && focus != top &&
        focus != bottom &&
        std::none_of(controls.begin(), controls.end(), [focus](const Control &c) { return c.hwnd == focus; }))
        return false;
    if (vk == VK_TAB && (modifiers == 0 || modifiers == Shift)) {
        tab(shift);
        return true;
    }
    if (vk == VK_ESCAPE && modifiers == 0) {
        if (fullscreen)
            toggleFullscreen();
        else {
            keyboardFocus = false;
            view.focus = Action::None;
            SetFocus(window);
            reveal();
        }
        return true;
    }
    if (modifiers == 0 && (vk == VK_SPACE || vk == VK_RETURN) && keyboardFocus &&
        view.focus != Action::None && !slider(view.focus)) {
        if (!repeat) {
            setPressed(view.focus);
            command(id(view.focus));
        }
        return true;
    }
    const Entry *entry = shortcuts.resolve(vk, modifiers);
    if (entry && entry->id == compactInspector && vk == VK_CAPITAL && focus != window && focus != video &&
        focus != canvas)
        return false;
    if (modifiers == 0 && keyboardFocus && view.focus == Action::Volume && (vk == VK_LEFT || vk == VK_RIGHT))
        entry = find(vk == VK_LEFT ? volumeDown : volumeUp);
    if (heldStopKey && entry && (entry->id == shuttleNext || entry->id == shuttleBack))
        entry = find(entry->id == shuttleNext ? nextFrame : previousFrame);
    if (!entry)
        return false;
    if (entry->id == shuttleStop && !repeat)
        heldStopKey = vk;
    const auto now = GetTickCount64();
    if (repeat &&
        (entry->repeat == Repeat::Once || (entry->repeat == Repeat::Controlled && now - lastRepeat < 85)))
        return true;
    lastRepeat = now;
    command(entry->id);
    return true;
}

LRESULT mainProcImpl(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    auto *a = reinterpret_cast<App *>(GetWindowLongPtrW(w, GWLP_USERDATA));
    if (m == WM_NCCREATE) {
        a = static_cast<App *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
        a->window = w;
        SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(a));
    }
    if (!a)
        return DefWindowProcW(w, m, wp, lp);
    if (a->activeMenu) {
        if (const auto result = a->activeMenu->message(m, wp, lp))
            return *result;
    }
    if (a->pointerMessage(m, wp) || a->compatibilityMouse(m, wp))
        return 0;
    if (a->taskbarCreated && m == a->taskbarCreated) {
        // Explorer sends this right after the window first appears. Building the buttons takes several
        // milliseconds of COM and icon work, so do it once playback has had its start.
        SetTimer(w, taskbarTimer, taskbarDelayMs, nullptr);
        return 0;
    }
    switch (m) {
    case WM_NCCALCSIZE:
        return 0;
    case WM_NCPAINT:
        return 0; // The resize frame is a hit target only; all visible pixels belong to the client.
    case WM_NCACTIVATE:
        return DefWindowProcW(w, m, wp, -1);
    case WM_THEMECHANGED:
    case WM_SYSCOLORCHANGE:
    case WM_DWMCOMPOSITIONCHANGED:
    case WM_SETTINGCHANGE:
        a->taskbar.themeChanged();
        if (a->top && a->bottom) {
            a->updateAppearance();
            a->layout();
            RedrawWindow(w, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_FRAME);
        }
        return DefWindowProcW(w, m, wp, lp);
    case presentChrome:
        a->compose(a->rateBadge, Layer::RateBadge);
        return 0;
    case WM_DRAWITEM: {
        const auto *draw = reinterpret_cast<const DRAWITEMSTRUCT *>(lp);
        if (draw && a->preview && draw->hwndItem == a->preview->window()) {
            bufferedItem(*draw, [&](HDC dc) { a->preview->paint(dc, a->dpi); });
            return TRUE;
        }
        if (draw && draw->hwndItem == a->rateBadge) {
            a->draw(a->rateBadge, Layer::RateBadge, draw->hDC);
            return TRUE;
        }
        return DefWindowProcW(w, m, wp, lp);
    }
    case WM_SYSCOMMAND:
        if ((wp & 0xfff0) == SC_KEYMENU && lp == 0)
            return 0;
        return DefWindowProcW(w, m, wp, lp);
    case WM_CREATE:
        return a->init() ? 0 : -1;
    case fitWindow:
        a->applyPlacement();
        return 0;
    case WM_ENTERSIZEMOVE:
        a->interactiveMove = true;
        a->draggedSize = false;
        return 0;
    case WM_SIZING: {
        if (a->fullscreen || IsZoomed(w) || arranged(w))
            return DefWindowProcW(w, m, wp, lp);
        auto &r = *reinterpret_cast<RECT *>(lp);
        const auto work = monitorWork(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST));
        r = a->sizing(work).drag(r, wp);
        a->draggedSize = true;
        return TRUE;
    }
    case WM_EXITSIZEMOVE: {
        a->interactiveMove = false;
        if (a->draggedSize && !IsZoomed(w) && !IsIconic(w) && !arranged(w)) {
            const auto r = client(w);
            const double scale = 96.0 / a->dpi;
            a->preferredAreaDip = width(r) * scale * height(r) * scale;
        }
        a->schedulePlacement();
        return 0;
    }
    case WM_GETMINMAXINFO: {
        auto info = reinterpret_cast<MINMAXINFO *>(lp);
        MONITORINFO mon{};
        mon.cbSize = sizeof(mon);
        if (!a->fullscreen && GetMonitorInfoW(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST), &mon)) {
            const auto minimum = a->sizing(mon.rcWork).minimumSize();
            info->ptMinTrackSize = {minimum.cx, minimum.cy};
            info->ptMaxPosition = {mon.rcWork.left - mon.rcMonitor.left, mon.rcWork.top - mon.rcMonitor.top};
            info->ptMaxSize = {width(mon.rcWork), height(mon.rcWork)};
        }
        return 0;
    }
    case WM_NCHITTEST: {
        POINT p{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        int edge = resizeEdge(*a, p);
        if (edge != HTCLIENT)
            return edge;
        if (a->titleVisible && !a->fullscreen && a->top) {
            RECT r{};
            GetWindowRect(a->top, &r);
            if (PtInRect(&r, p)) {
                if (!a->videoOnScreen())
                    return HTCAPTION;
                POINT local = p;
                ScreenToClient(a->top, &local);
                for (const RECT island : lp::ui::titleIslands(width(r), height(r), a->dpi, a->view))
                    if (PtInRect(&island, local))
                        return HTCAPTION;
            }
        }
        return a->emptyCanvasCaption(p) ? HTCAPTION : HTCLIENT;
    }
    case WM_NCLBUTTONDOWN:
        if (wp == HTCAPTION && a->emptyCanvasCaption({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)})) {
            a->keyboardFocus = false;
            a->view.focus = Action::None;
            SetFocus(w);
        }
        return DefWindowProcW(w, m, wp, lp);
    case WM_NCLBUTTONDBLCLK:
    case WM_NCRBUTTONDOWN:
    case WM_NCRBUTTONUP:
        if (wp == HTCAPTION && a->emptyCanvasCaption({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)})) {
            // Only dragging changes on the empty background. Keep its fullscreen and player-menu gestures.
            if (m == WM_NCLBUTTONDBLCLK)
                a->command(id(Action::Fullscreen));
            else if (m == WM_NCRBUTTONUP)
                a->command(id(Action::OpenMenu));
            return 0;
        }
        return DefWindowProcW(w, m, wp, lp);
    case WM_DISPLAYCHANGE:
        a->cancelRightDrag();
        if (a->fullscreen && !IsIconic(w)) {
            if (const auto r = fullscreenBounds(MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST)))
                SetWindowPos(w, nullptr, r->left, r->top, width(*r), height(*r),
                             SWP_NOACTIVATE | SWP_NOZORDER);
        }
        return DefWindowProcW(w, m, wp, lp);
    case WM_DPICHANGED: {
        a->clearContacts();
        a->dpi = HIWORD(wp);
        auto r = *reinterpret_cast<RECT *>(lp);
        const auto monitor = MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST);
        if (a->fullscreen) {
            r = fullscreenBounds(monitor).value_or(r);
        } else if (!IsZoomed(w) && !IsIconic(w) && !arranged(w)) {
            const auto work = monitorWork(monitor);
            r = a->sizing(work).centered(a->preferredArea(), r, work);
        }
        // A size change lays out through WM_SIZE inside SetWindowPos. Only an unchanged client size needs
        // an explicit layout for the new DPI.
        const auto before = client(w);
        SetWindowPos(w, nullptr, r.left, r.top, width(r), height(r), SWP_NOACTIVATE | SWP_NOZORDER);
        const auto after = client(w);
        if (width(before) == width(after) && height(before) == height(after))
            a->layout();
        return 0;
    }
    case WM_MOVE:
        if (a->right.drag != App::RightDrag::None &&
            a->right.monitor != MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST))
            a->cancelRightDrag();
        a->hint.hide(); // A hint is positioned over the picture; do not leave it behind.
        return 0;
    case WM_SIZE:
        a->hint.hide();
        {
            const bool restored = a->minimized && wp != SIZE_MINIMIZED;
            a->minimized = wp == SIZE_MINIMIZED;
            if (restored)
                for (HWND plane : {a->top, a->bottom, a->rateBadge, a->canvas})
                    a->invalidatePlane(plane);
            a->updatePositionInterest();
        }
        // The player's own edge drags fit while sizing. Any other restored resize may leave thin bars.
        if (wp == SIZE_RESTORED && !a->interactiveMove)
            a->trimPending = true;
        a->schedulePlacement();
        if (wp == SIZE_MINIMIZED && a->preview)
            a->preview->hide();
        a->view.maximized = IsZoomed(w) != FALSE;
        if (a->control(Action::Maximize)->hwnd)
            textIfChanged(a->control(Action::Maximize)->hwnd,
                          a->view.maximized ? L"Restore window" : L"Maximize");
        a->layout();
        if (wp != SIZE_MINIMIZED && a->desiredView.nativeSize && (a->desiredView.panX || a->desiredView.panY))
            a->framing(0);
        a->scheduleHover(); // Stops hover polling while minimized and resumes it on restore.
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(w, &ps);
        FillRect(dc, &ps.rcPaint, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
        EndPaint(w, &ps);
        return 0;
    }
    case WM_PRINTCLIENT:
        a->draw(w, Layer::Canvas, reinterpret_cast<HDC>(wp));
        return 0;
    case WM_ERASEBKGND:
        return TRUE;
    case WM_TIMER:
        if (wp == mouseSeekTimer) {
            a->updateRightSeek();
            return 0;
        }
        if (wp == taskbarTimer) {
            KillTimer(w, taskbarTimer);
            a->taskbar.created(w, a->taskbarModel());
            a->taskbarBits = ~0u;
            a->updateTaskbar();
            return 0;
        }
        if (wp == shutdownTimer) {
            // Fallback for a lost completion message, with a hard deadline so close always finishes.
            if (!a->engine || !a->engine->requestShutdown(playerShutdownReady) ||
                GetTickCount64() - a->shutdownStarted >= shutdownDeadlineMs)
                DestroyWindow(w);
        } else if (wp == chromeTimer)
            a->tick();
        else if (wp == taskTimer)
            a->tasks();
        else if (wp == feedbackTimer && GetTickCount64() >= a->feedbackUntil) {
            KillTimer(w, feedbackTimer);
            a->feedbackUntil = 0;
            a->view.notice.clear();
            a->localMessage.clear();
            a->refresh();
            a->layoutTitle(false);
            a->invalidatePlane(a->canvas);
            a->scheduleHover();
        }
        return 0;
    case taskReady:
        a->tasks();
        return 0;
    case WM_MOUSEMOVE:
        if (a->right.held) {
            if (wp & MK_RBUTTON)
                a->moveRightDrag({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)});
            else
                a->cancelRightDrag();
            return 0;
        }
        if (a->videoPressed && (wp & MK_LBUTTON) && a->dragPicture({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}))
            return 0;
        a->tick();
        return 0;
    case WM_LBUTTONDOWN: {
        a->cancelRightDrag();
        a->keyboardFocus = false;
        a->view.focus = Action::None;
        SetFocus(w);
        a->reveal();
        a->videoPressed = a->state.loaded;
        a->restoreClick = false;
        if (a->videoPressed) {
            a->clickPoint = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            SetCapture(w);
        }
        return 0;
    }
    case WM_LBUTTONUP: {
        const bool pressed = a->videoPressed;
        a->videoPressed = false;
        if (GetCapture() == w)
            ReleaseCapture();
        if (pressed && a->state.loaded &&
            std::abs(GET_X_LPARAM(lp) - a->clickPoint.x) < GetSystemMetricsForDpi(SM_CXDRAG, a->dpi) &&
            std::abs(GET_Y_LPARAM(lp) - a->clickPoint.y) < GetSystemMetricsForDpi(SM_CYDRAG, a->dpi)) {
            a->originalPause = a->state.paused;
            a->command(id(Action::PlayPause));
            a->restoreClick = !a->state.eof;
        }
        return 0;
    }
    case WM_RBUTTONDOWN:
    case WM_RBUTTONDBLCLK:
        if (a->startRightDrag({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}))
            return 0;
        return DefWindowProcW(w, m, wp, lp);
    case WM_RBUTTONUP:
        if (a->releaseRightDrag({GET_X_LPARAM(lp), GET_Y_LPARAM(lp)}))
            return 0;
        return DefWindowProcW(w, m, wp, lp);
    case WM_KILLFOCUS:
        a->cancelRightDrag();
        return DefWindowProcW(w, m, wp, lp);
    case WM_CAPTURECHANGED:
        if (a->right.held)
            a->cancelRightDrag();
        a->videoPressed = false;
        return 0;
    case WM_CANCELMODE:
        a->clearContacts();
        return DefWindowProcW(w, m, wp, lp);
    case WM_ACTIVATE:
        if (LOWORD(wp) == WA_INACTIVE) {
            // SetFocus here would reactivate the player during Alt+Tab.
            a->speedPanel.hide(lp::ui::SpeedPanel::FocusAfterHide::Keep);
            a->heldStopKey = 0;
            a->clearContacts();
        }
        return DefWindowProcW(w, m, wp, lp);
    case WM_LBUTTONDBLCLK:
        if (a->restoreClick && a->state.loaded)
            a->engine->setPaused(a->originalPause);
        a->command(id(Action::Fullscreen));
        return 0;
    case WM_CONTEXTMENU:
        a->command(id(Action::OpenMenu));
        return 0;
    case WM_XBUTTONUP:
        a->command(id(GET_XBUTTON_WPARAM(wp) == XBUTTON1 ? Action::Back : Action::Forward));
        return TRUE;
    case WM_MOUSEWHEEL: {
        POINT point{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        HWND hover = WindowFromPoint(point);
        if (a->popup || GetAncestor(hover, GA_ROOT) != w || a->playlist.owns(hover) ||
            a->inspector.owns(hover) || a->urlPanel.owns(hover) || a->speedPanel.owns(hover))
            return DefWindowProcW(w, m, wp, lp);
        if ((GET_KEYSTATE_WPARAM(wp) & (MK_CONTROL | MK_SHIFT)) == MK_CONTROL && a->videoOnScreen() &&
            GET_WHEEL_DELTA_WPARAM(wp)) {
            ScreenToClient(a->video, &point);
            const double steps = static_cast<double>(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA;
            a->framing(steps > 0 ? zoomIn : zoomOut, point, std::abs(steps));
            return 0;
        }
        const auto target = a->targetAt(point);
        if (a->state.loaded && !GET_KEYSTATE_WPARAM(wp) && !(GetKeyState(VK_MENU) & 0x8000) &&
            (target.layer == Layer::Canvas || target.action == Action::Volume ||
             target.action == Action::Mute)) {
            const int steps = a->wheel.take(GET_WHEEL_DELTA_WPARAM(wp));
            if (steps)
                a->command(steps > 0 ? volumeUp : volumeDown, std::abs(steps));
        }
        return 0;
    }
    case WM_DROPFILES: {
        auto drop = reinterpret_cast<HDROP>(wp);
        const auto count = DragQueryFileW(drop, 0xffffffff, nullptr, 0);
        bool usable = count <= lp::maxPlaylistEntries;
        size_t total{};
        std::vector<std::wstring> paths;
        for (UINT i = 0; usable && i < count; ++i) {
            const auto len = DragQueryFileW(drop, i, nullptr, 0);
            usable = len && len < 32768 && len <= lp::maxPlaylistPathUnits - total;
            if (usable) {
                std::wstring path(len + 1, L'\0');
                usable = DragQueryFileW(drop, i, path.data(), len + 1) == len;
                path.resize(len);
                paths.push_back(std::move(path));
                total += len;
            }
        }
        DragFinish(drop);
        if (usable)
            a->openFiles(std::move(paths));
        else
            a->feedback(L"Could not open this selection. Try fewer local files.");
        return 0;
    }
    case WM_COMMAND:
        if (HIWORD(wp) == THBN_CLICKED) {
            // A taskbar thumbnail button. Its identifier is the registry command it represents.
            a->command(LOWORD(wp));
            return 0;
        }
        if (HIWORD(wp) == BN_CLICKED) {
            const int item = reinterpret_cast<HWND>(lp) == a->rateBadge ? speedMenu : LOWORD(wp);
            a->command(item);
            a->skipHint(item);
        }
        return 0;
    case WM_HSCROLL: {
        auto source = reinterpret_cast<HWND>(lp);
        if (source && a->engine && !a->scrubbing) {
            auto value = SendMessageW(source, TBM_GETPOS, 0, 0);
            if (source == a->control(Action::Seek)->hwnd)
                a->setSlider(Action::Seek, static_cast<double>(value) / 1000.0, true);
            if (source == a->control(Action::Volume)->hwnd)
                a->engine->setVolume(static_cast<double>(value));
        }
        return 0;
    }
    case runCommand:
        a->command(static_cast<int>(wp));
        a->skipHint(static_cast<int>(wp));
        return 0;
    case stateChanged:
        if (!a->closing)
            a->refresh();
        return 0;
    case folderReady:
        a->acceptFolder();
        a->updateTaskbar();
        return 0;
    case brightnessReady:
        a->brightnessResult(wp, lp);
        return 0;
    case previewReady:
        if (a->preview)
            a->preview->ready();
        return 0;
    case WM_CLOSE:
        a->requestedPaste.reset();
        a->cancelRightDrag();
        if (a->popup) {
            // Never destroy the window under a running menu or dialog. Close the menu and finish the
            // request when the modal loop has returned.
            a->closeAfterModal = true;
            EndMenu();
            return 0;
        }
        if (a->closing)
            return 0;
        if (a->engine && a->engine->requestShutdown(playerShutdownReady)) {
            // The engine still needs the video host, but the user sees the player close immediately.
            a->closing = true;
            a->shutdownStarted = GetTickCount64();
            if (a->preview)
                a->preview->hide();
            KillTimer(w, chromeTimer);
            a->hoverInterval = 0;
            ShowWindow(w, SW_HIDE);
            SetTimer(w, shutdownTimer, 250, nullptr);
            return 0;
        }
        DestroyWindow(w);
        return 0;
    case playerShutdownReady:
        if (a->popup) {
            a->closeAfterModal = true;
            EndMenu();
            return 0;
        }
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        a->closing = true;
        if (a->preview)
            a->preview->reset();
        if (a->folderScanner)
            a->clearFolder();
        KillTimer(w, chromeTimer);
        KillTimer(w, taskTimer);
        KillTimer(w, feedbackTimer);
        KillTimer(w, shutdownTimer);
        for (auto &buffer : a->buffers)
            buffer.release();
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(w, m, wp, lp);
    }
}
LRESULT CALLBACK mainProc(HWND w, UINT m, WPARAM wp, LPARAM lp) {
    try {
        return mainProcImpl(w, m, wp, lp);
    } catch (...) {
        messageFailed(L"the player window");
        if (m == WM_NCCREATE)
            return FALSE;
        if (m == WM_CREATE)
            return -1;
        return DefWindowProcW(w, m, wp, lp);
    }
}
bool registerClass(HINSTANCE instance, const wchar_t *name, WNDPROC proc, HBRUSH brush, HICON icon) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = proc;
    wc.hInstance = instance;
    wc.hIcon = icon;
    wc.hIconSm = icon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = brush;
    wc.lpszClassName = name;
    return RegisterClassExW(&wc) != 0;
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int show) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    int argc{};
    LPWSTR *args = CommandLineToArgvW(GetCommandLineW(), &argc);
    const bool excessive = argc > static_cast<int>(lp::maxPlaylistEntries) + 1;
    std::vector<std::wstring> paths;
    if (args && !excessive)
        for (int i = 1; i < argc; ++i)
            paths.emplace_back(args[i]);
    if (args)
        LocalFree(args);
    if (!paths.empty() && (paths.front() == L"--version" || paths.front() == L"--help"))
        return 0;
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    Gdiplus::GdiplusStartupInput graphics;
    ULONG_PTR token{};
    if (Gdiplus::GdiplusStartup(&token, &graphics, nullptr) != Gdiplus::Ok) {
        if (SUCCEEDED(com))
            CoUninitialize();
        return 1;
    }
    // BUTTON and STATIC are predefined USER classes. Only the trackbars need registration.
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_BAR_CLASSES};
    if (!InitCommonControlsEx(&controls))
        return 1;
    HICON icon = LoadIconW(instance, MAKEINTRESOURCEW(101));
    if (!registerClass(instance, playerClass, mainProc, nullptr, icon) ||
        !registerClass(instance, planeClass, planeProc, nullptr, nullptr) ||
        !registerClass(instance, videoClass, DefWindowProcW, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)),
                       nullptr))
        return 1;
    int result = 1;
    {
        App app;
        app.instance = instance;
        app.dpi = GetDpiForSystem();
        const auto work = monitorWork(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY));
        const auto initial = app.sizing(work).centered(app.preferredArea(), work, work);
        HWND hwnd =
            CreateWindowExW(WS_EX_APPWINDOW, playerClass, L"Lightweight Player", windowStyle, initial.left,
                            initial.top, width(initial), height(initial), nullptr, nullptr, instance, &app);
        if (hwnd) {
            app.layout();
            ShowWindow(hwnd, show);
            UpdateWindow(hwnd);
            if (excessive)
                app.feedback(L"The selection is too large. Select fewer files.");
            else
                app.openFiles(std::move(paths));
            MSG msg{};
            BOOL status;
            while ((status = GetMessageW(&msg, nullptr, 0, 0)) > 0) {
                if (app.speedPanel.handleMessage(msg))
                    continue;
                if (msg.message == WM_KEYUP && (msg.wParam == VK_SPACE || msg.wParam == VK_RETURN))
                    app.setPressed(Action::None);
                if ((msg.message == WM_KEYUP || msg.message == WM_SYSKEYUP) && msg.wParam == app.heldStopKey)
                    app.heldStopKey = 0;
                if ((msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) &&
                    (msg.hwnd == hwnd || IsChild(hwnd, msg.hwnd)) &&
                    app.key(static_cast<UINT>(msg.wParam), (GetKeyState(VK_CONTROL) & 0x8000) != 0,
                            (GetKeyState(VK_SHIFT) & 0x8000) != 0, (GetKeyState(VK_MENU) & 0x8000) != 0,
                            (msg.lParam & (1L << 30)) != 0))
                    continue;
                if (app.urlPanel.handleMessage(msg))
                    continue;
                TranslateMessage(&msg);
                DispatchMessageW(&msg);
            }
            // The window is gone. If engine teardown or an abandoned background job stalls from here,
            // end the process instead of leaving an invisible player holding files and devices. The
            // playback runtime runs in a kill-on-close job and exits with this process. Exit code 3 marks
            // a forced exit so close tests can tell it from a normal one.
            try {
                std::thread([] {
                    Sleep(exitWatchdogMs);
                    OutputDebugStringW(L"Lightweight Player: cleanup did not finish; ending the process.\n");
                    TerminateProcess(GetCurrentProcess(), 3);
                }).detach();
            } catch (...) {
            }
            app.preview.reset();
            app.folderScanner.reset();
            app.engine.reset();
            result = status == 0 ? static_cast<int>(msg.wParam) : 1;
        }
    }
    lp::ui::releasePaintCache();
    Gdiplus::GdiplusShutdown(token);
    if (SUCCEEDED(com))
        CoUninitialize();
    return result;
}
