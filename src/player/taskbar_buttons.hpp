#pragma once

#include "chrome.hpp"

#include <array>
#include <string>

struct ITaskbarList3;

namespace lp {

// One taskbar thumbnail button. `command` is the command-registry identifier it runs.
struct TaskbarButton {
    int command{};
    ui::TaskbarGlyph glyph{};
    std::wstring tip;
    bool enabled{};
    bool operator==(const TaskbarButton &) const = default;
};
using TaskbarModel = std::array<TaskbarButton, 5>;

struct TaskbarInputs {
    int previous{}, back{}, playPause{}, forward{}, next{}; // Command identifiers.
    std::wstring previousTip, backTip, forwardTip, nextTip; // Registry labels.
    bool previousAvailable{}, backAvailable{}, playAvailable{}, forwardAvailable{}, nextAvailable{};
    bool playing{}; // Loaded, not paused and not at the end.
};

// Previous file, Back, Play/Pause, Forward, Next file. Each button is enabled exactly when its command
// is available. Play/Pause offers Pause only while playing.
inline TaskbarModel taskbarModel(const TaskbarInputs &in) {
    using ui::TaskbarGlyph;
    return {{{in.previous, TaskbarGlyph::PreviousFile, in.previousTip, in.previousAvailable},
             {in.back, TaskbarGlyph::Back, in.backTip, in.backAvailable},
             {in.playPause, in.playing ? TaskbarGlyph::Pause : TaskbarGlyph::Play,
              in.playing ? L"Pause" : L"Play", in.playAvailable},
             {in.forward, TaskbarGlyph::Forward, in.forwardTip, in.forwardAvailable},
             {in.next, TaskbarGlyph::NextFile, in.nextTip, in.nextAvailable}}};
}

// Owns the taskbar thumbnail toolbar of one window. Clicks arrive at that window as WM_COMMAND with
// HIWORD(wParam) == THBN_CLICKED and LOWORD(wParam) == the button's command.
class TaskbarButtons {
  public:
    TaskbarButtons() = default;
    TaskbarButtons(const TaskbarButtons &) = delete;
    TaskbarButtons &operator=(const TaskbarButtons &) = delete;
    ~TaskbarButtons();

    // Call for every TaskbarButtonCreated message, including after Explorer restarts.
    void created(HWND window, const TaskbarModel &model);
    // Sends only changes. False until the taskbar button exists, or when Windows refused the update.
    bool update(const TaskbarModel &model);
    // The taskbar switched between light and dark.
    void themeChanged();
    bool active() const { return added_; }

  private:
    bool connect();
    bool buildIcons();
    void releaseIcons(std::array<HICON, 6> &icons);
    bool send(const TaskbarModel &model, bool add);

    HWND window_{};
    ITaskbarList3 *list_{};
    bool added_{}, light_{};
    int size_{};
    TaskbarModel shown_{};
    std::array<HICON, 6> icons_{};
};

} // namespace lp
