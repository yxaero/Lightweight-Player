// Unit checks for touch swipe classification and level mapping (swipe_level.hpp), and for the taskbar
// thumbnail button model (taskbar_buttons.hpp).
#include "player/screen_brightness.hpp"
#include "player/swipe_level.hpp"
#include "player/taskbar_buttons.hpp"

#include <iostream>

namespace {
int failures = 0;
void check(bool condition, const char *name) {
    if (!condition) {
        std::cerr << "FAIL " << name << "\n";
        ++failures;
    }
}
} // namespace

int main() {
    using lp::ui::classifySwipe;
    using lp::ui::SwipeKind;
    using lp::ui::swipeLevel;
    const double width = 1000, drag = 10;
    // Inside the drag rectangle nothing is decided yet.
    check(classifySwipe({200, 500}, {205, 507}, width, drag, drag) == SwipeKind::Pending,
          "small move pending");
    // Vertical motion picks the side where the finger landed.
    check(classifySwipe({200, 500}, {204, 440}, width, drag, drag) == SwipeKind::Brightness,
          "left is brightness");
    check(classifySwipe({800, 500}, {796, 560}, width, drag, drag) == SwipeKind::Volume, "right is volume");
    check(classifySwipe({499, 500}, {499, 450}, width, drag, drag) == SwipeKind::Brightness,
          "left of middle");
    check(classifySwipe({500, 500}, {500, 450}, width, drag, drag) == SwipeKind::Volume,
          "middle counts as right");
    // The side is where the finger started, even if it crosses the middle.
    check(classifySwipe({480, 500}, {560, 300}, width, drag, drag) == SwipeKind::Brightness,
          "start side wins");
    // Horizontal and diagonal motion never changes a level.
    check(classifySwipe({200, 500}, {260, 505}, width, drag, drag) == SwipeKind::None, "horizontal ignored");
    check(classifySwipe({200, 500}, {250, 450}, width, drag, drag) == SwipeKind::None, "45 degrees ignored");
    check(classifySwipe({200, 500}, {230, 440}, width, drag, drag) == SwipeKind::Brightness,
          "steep accepted");

    // Up raises, down lowers, the travel spans the whole range, and results stay in 0..100.
    check(swipeLevel(50, 400, 400, 600) == 50, "no motion keeps level");
    check(swipeLevel(50, 400, 340, 600) == 60, "up 10 percent");
    check(swipeLevel(50, 400, 460, 600) == 40, "down 10 percent");
    check(swipeLevel(50, 400, -1000, 600) == 100, "clamped high");
    check(swipeLevel(50, 400, 2000, 600) == 0, "clamped low");
    check(swipeLevel(0, 400, 397, 600) == 1, "rounded");
    check(swipeLevel(70, 400, 300, 0) == 100, "zero travel is safe");

    using lp::ui::mouseDragAxis;
    using lp::ui::MouseDragAxis;
    using lp::ui::shuttleVelocity;
    check(mouseDragAxis(-7, 7, 8) == MouseDragAxis::Pending, "right click jitter");
    check(mouseDragAxis(25, 11, 8) == MouseDragAxis::Horizontal, "right drag chooses seek");
    check(mouseDragAxis(8, -25, 8) == MouseDragAxis::Vertical, "right drag chooses level");
    const double slow = shuttleVelocity(80, 1000, 8), fast = shuttleVelocity(300, 1000, 8);
    check(slow > 0 && fast > slow && shuttleVelocity(-300, 1000, 8) == -fast, "symmetric shuttle rates");
    check(shuttleVelocity(-7, 1000, 8) == 0 && shuttleVelocity(7, 1000, 8) == 0, "neutral at anchor");
    check(shuttleVelocity(10000, 1000, 8) == 64 && shuttleVelocity(-1000, 5, 8) == -64,
          "shuttle bounded outside the window");
    lp::ui::WheelDetents wheel;
    check(wheel.take(60) == 0 && wheel.take(-30) == 0 && wheel.take(90) == 1, "precise wheel deltas");
    check(wheel.take(-300) == -2 && wheel.take(-60) == -1, "wheel burst and retained remainder");
    lp::ui::WheelDetents reversal;
    check(reversal.take(100) == 0 && reversal.take(-120) == -1 && reversal.take(-60) == 0 &&
              reversal.take(120) == 1,
          "a full notch the other way is never swallowed");
    lp::ui::MouseDragLevel left(true, 40), right(false, 40);
    check(!left.at(400, 280, 600) && right.at(400, 280, 600) == 60, "right volume while left awaits panel");
    left.panelResult(15);
    check(left.usesPanel() && left.at(400, 280, 600) == 35, "left uses current panel baseline");
    left.panelResult(std::nullopt);
    check(!left.usesPanel() && left.at(400, 280, 600) == 60,
          "failed panel write falls back to original volume");
    lp::ui::MouseDragLevel quickLeft(true, 40);
    quickLeft.panelResult(std::nullopt);
    check(quickLeft.at(400, 460, 600) == 30, "unavailable panel uses the final downward displacement");

    // Taskbar model: order, glyphs, enabled states and play/pause wording.
    lp::TaskbarInputs in;
    in.previous = 1;
    in.back = 2;
    in.playPause = 3;
    in.forward = 4;
    in.next = 5;
    in.previousTip = L"Previous file";
    in.backTip = L"Back 5 seconds";
    in.forwardTip = L"Forward 5 seconds";
    in.nextTip = L"Next file";
    in.backAvailable = in.forwardAvailable = in.playAvailable = true;
    in.playing = true;
    const auto playing = lp::taskbarModel(in);
    using lp::ui::TaskbarGlyph;
    check(playing[0].command == 1 && playing[0].glyph == TaskbarGlyph::PreviousFile && !playing[0].enabled,
          "previous unavailable");
    check(playing[1].command == 2 && playing[1].glyph == TaskbarGlyph::Back && playing[1].enabled &&
              playing[1].tip == L"Back 5 seconds",
          "back button");
    check(playing[2].glyph == TaskbarGlyph::Pause && playing[2].tip == L"Pause" && playing[2].enabled,
          "pause while playing");
    check(playing[3].glyph == TaskbarGlyph::Forward && playing[3].enabled, "forward button");
    check(playing[4].command == 5 && playing[4].glyph == TaskbarGlyph::NextFile && !playing[4].enabled,
          "next unavailable");
    in.playing = false;
    const auto paused = lp::taskbarModel(in);
    check(paused[2].glyph == TaskbarGlyph::Play && paused[2].tip == L"Play", "play while paused");
    check(!(paused == playing), "change detected");
    in.nextAvailable = true;
    check(lp::taskbarModel(in)[4].enabled, "next available");

    // Brightness results pack the level with the swipe that asked for it.
    const LPARAM packed = static_cast<LPARAM>((static_cast<ULONG_PTR>(0x123456) << 8) | 87);
    check(lp::ScreenBrightness::level(packed) == 87 && lp::ScreenBrightness::tag(packed) == 0x123456u,
          "brightness result packing");

    if (!failures)
        std::cout << "swipe and taskbar model checks passed\n";
    return failures ? 1 : 0;
}
