# Picture drag, touch brightness and volume, and taskbar thumbnail buttons

Change: mouse drag on the playing picture moves the window; one-finger vertical swipes control brightness (left) and volume (right) with hints; five taskbar thumbnail buttons | Requirements: KB-01, UI-01, PLAY-02, touch input (KEYBOARD_SHORTCUTS 4.1, 4.3, 4.5, 4.7) | Acceptance: [UI-LOCAL-GESTURES-TASKBAR](../../../tests/acceptance/UI-LOCAL-GESTURES-TASKBAR.md)
Release `EEB2FFA1794D83CEA2364493E2C7CAA2E629CDE8C1BB296C19C5E8D00C133085` (after the second review round below; the first round was `CF3063C5…`), runtime `3EA89FE7…7C85`, pinned LLVM-MinGW 20250826 and CMake 3.31.8 on the XPS (Core Ultra 7 355, touchscreen, Windows 10.0.26300). [Machine-readable report](report.json)

These are owner requests from 29 November. The owner chose the system display brightness, kept after closing, for the left swipe. The implementer wrote the acceptance criteria after the request. **They have not had an independent review, and this change has not been reviewed.**

## What changed

| Area | Change | Files |
|---|---|---|
| Mouse drag | Past the Windows drag distance, a press on the loaded picture enters Windows' own move loop, the same one the title bar uses (snapping, drag-to-restore, Esc). The window is first offset by the threshold movement, so the press point stays under the pointer. A click without movement still pauses, and double-click still goes fullscreen. Fullscreen and a zoomed-in picture keep their behaviour. | `main.cpp` |
| Touch swipes | A single finger on the playing picture becomes a swipe once it leaves the drag rectangle and the motion is mostly vertical (at least 1.5 × horizontal). The side where it landed picks brightness or volume. The full range spans ¾ of the window height. A second finger ends the swipe. Tap, double-tap, long-press and pinch logic is untouched. | `swipe_level.hpp`, `main.cpp` |
| Volume | Uses the volume slider's continuous path (`engine->setVolume`). The hint shows the level sent, as the dock slider does. Passthrough shows the existing receiver notice. | `main.cpp` |
| Brightness | A worker thread uses WMI `WmiMonitorBrightness(Methods)`, which backs the Windows slider. It starts on the first brightness swipe, applies only the latest pending level, and checks with `QueryDisplayConfig` that the window's display is a built-in panel. Otherwise it shows "Brightness can't be changed on this display". The hint shows the level Windows confirmed. | `screen_brightness.*`, `main.cpp` |
| Taskbar | `ITaskbarList3` thumbnail toolbar with Previous file, Back 5 s, Play/Pause, Forward 5 s and Next file. Each button's identifier is its registry command, so clicks run `App::command` with its availability checks. Six flags decide whether the buttons need an update, so steady playback costs no allocation. Glyphs come from the dock's drawing code and follow the taskbar's light or dark theme. | `taskbar_buttons.*`, `chrome.*`, `main.cpp` |
| Spec | KEYBOARD_SHORTCUTS 4.1, 4.3 and 4.5 updated, and 4.7 added. The 4.3 rule "a plain drag does nothing" at fit size is replaced by the owner's request. | `docs/KEYBOARD_SHORTCUTS.md` |

## Gates

| Gate | Status | Evidence / reason |
|---|---|---|
| G0 | PASS | clang-format clean on all 10 changed C++ files. Release and Debug with AddressSanitizer each passed 39 CTest cases including the new `player_swipe_level`. `player_frame_clipboard_isolated` was SKIPPED as before. |
| G1 | PASS with exceptions | All 8 gesture and taskbar cases passed on the Release observer, which is the same binary as the release. Under AddressSanitizer the touch, brightness and taskbar paths ran with 0 reports. The mouse cases there could not complete; see the exceptions below. |
| G2 | NOT_TESTED | No owner hardware sign-off. A physical finger, an external monitor and the visible thumbnail popup still need the owner. |
| G3 | NOT_TESTED | No release. |

## Tests

| Test ID | Status | Expected vs observed | Evidence |
|---|---|---|---|
| MOUSE-DRAG-PICTURE | PASS | Window moved by exactly 80,48 for an 80,48 drag. Size kept and playback unchanged. | [result](gestures-release.json) |
| MOUSE-CLICK-KEPT | PASS | A click paused, a second click resumed, and a double-click entered fullscreen while keeping playback. | same |
| MOUSE-DRAG-FULLSCREEN | PASS | A fullscreen drag moved nothing and did not toggle playback. | same |
| TOUCH-VOLUME | PASS | Swipe down took 100 to 61, swipe up took 61 to 80, hint visible both times, no menu, no toggle. | same |
| TOUCH-BRIGHTNESS | PASS | WMI brightness went from 71 to 42 on the final build (60 to 31 in the first round), hint visible, the interface answered every 150 ms ping, and the starting level was restored afterwards. | same |
| TOUCH-GESTURES-KEPT | PASS | Horizontal swipes on both halves changed neither level and showed no hint. Dock 8/8, fullscreen timeline 10/10 (touch seek and touch speed), fine scrub and the 28 Nov review fixes all passed. | [dock](dock-controls.json) · [fullscreen](fullscreen-timeline.json) · [scrub](fine-scrub.json) · [fixes](review-fixes.json) |
| TASKBAR-ROUTING | PASS | A posted `THBN_CLICKED` for Play/Pause paused and resumed. An unavailable Next file changed nothing. | [result](gestures-release.json) |
| TASKBAR-BUTTONS | PASS with exceptions | `test_player_taskbar_buttons` runs the real code: Explorer accepted the five buttons and an update, and all six glyphs render visibly and centred in both inks. The popup itself was not observed: automated hovering does not open thumbnail previews for any app on this machine. Explorer restart NOT_TESTED. | [glyphs](taskbar-glyphs.png) |

**Delivery:**
- **Installed:** the shortcut now opens `versions\eeb2ffa1794d83ce-3ea89fe7a4284b25` (final build). `cf3063…` is kept for rollback.
- **Portable:** `Portable\Lightweight Player.exe` (SHA-256 `9BC5991EFEAEDC19421C6621B0AC498F2CFF9CA8DA7CCFD6B6682EB731C7E2BC`, 37,935,616 bytes, final build) passed concurrent cold start, playback, and repair of missing and altered cache files. [result](single-file.json)

## Efficiency (same machine, previous commit rebuilt as baseline, 5 interleaved runs each)

| Measure | Before | After |
|---|---|---|
| Launch to first picture, median | 437 ms (416–491) | 449 ms (439–478); the ranges overlap |
| Player CPU during steady playback, median | 0.47 % | 0.16 % (both at the noise floor) |
| Private memory | 4.7 MB | 4.9 MB (six icons, taskbar object) |
| Threads | 15 | 15. The brightness worker starts only on the first brightness swipe. |

The brightness worker took 25 ms to start and connect, then about 4 ms per change. With no concurrent WMI polling, brightness had reached its final value 40 ms after the finger stopped. Volume tracked each 25 ms finger step, and the interface answered within 0–2 ms throughout. [Runs](efficiency.json)

## Second review and efficiency round (30 November)

The owner asked for another bug and performance pass before publishing. Two independent read-only reviewers, one on correctness and one on performance, examined the change. A UI-thread profile measured where time actually went. The profile came from a throwaway instrumented copy outside `fixes/`.

| Finding | Fix |
|---|---|
| A long press could become a volume or brightness swipe after the menu opened | The hold ends the swipe, and swipes stop while a menu is open. |
| One refused taskbar update could leave Play/Pause or enabled states stale | `update()` reports success, and the cached flags are stored only after Windows accepts. Adding falls back to updating, then reconnects to the taskbar once. |
| A WMI call has no timeout, and closing waited for it | Closing waits at most 300 ms; a stuck worker keeps shared state and is left behind. A failed call resets the cached WMI objects so a restarted service recovers. Errors now say "Windows didn't change the brightness" instead of "unavailable". |
| A late brightness result could show over the next swipe | Requests and results carry a per-swipe tag. |
| Dragging a snapped window didn't restore its size, and Actual size didn't keep drags for panning | Snapped windows go straight to the move loop. The pan test uses the registry's pan availability, which covers zoomed and Actual size. |
| Passthrough starting mid-swipe left a misleading volume hint | Checked on every step; the swipe ends with the receiver notice. |
| The taskbar check couldn't detect a failed update, and the icon mask was undefined | The check asserts the real update result. The mask is zero-filled. |
| Minimized playback still rendered and uploaded the dock | Planes are marked stale while minimized and repainted once on restore. |
| Each dock repaint also repainted every invisible child control of the layered planes | Layered planes skip `RedrawWindow`. Per 10 s with the dock shown: button paints 425 → 5, buffer copies 626 → 28, slider paints 120 → 0, UI-thread total about 420 → 270 ms. |
| The full-window canvas repainted on every notification while opening | It repaints only when its message changes: 17 → 3 paints, 72 → 33 ms at start-up. |
| Timeline and volume drags repainted the dock on every move | `invalidateTransport()` repaints only when the playhead pixel, clock or volume changes. |
| Identical hints re-rendered fonts and text, and each fade step re-uploaded the bitmap | Unchanged hints extend their hold. Fade steps reuse the uploaded surface. |
| The seek preview renamed itself on every pixel of movement | It renames only when its time changes. |
| Position updates ran at 8 Hz with nothing showing them | `Engine::setPositionInterest`: about 1 Hz while the dock, preview and inspector are hidden or the window is minimized, with an immediate update when they reappear. |
| Taskbar setup took about 9 ms of UI time right after the window appeared | Deferred by 700 ms. |
| Refresh copied the player state twice | One copy is a move now. |

Player CPU, start of this round vs final, two runs each: minimized 2.78 / 2.63 % → 0.19 / 0.56 %; controls hidden 0.18 / 0.36 → 0 / 0.18 %; pointer moving 6.23 / 5.27 → 4.66 / 4.09 %; paused 0 → 0 %. With the dock shown, whole-process figures are within noise (3.18 / 4.47 → 3.89 / 2.61 %); the UI-thread profile shows about 35 % less work. One earlier "after" run measured 10.8 % while paused. It did not recur in three repeats and could not be attributed. [Runs](efficiency-scenarios.json)

On the final build: 40 CTest cases passed with the usual clipboard skip, and `test_player_taskbar_buttons` passed with the real update result checked. Gestures 8/8, dock 8/8, fullscreen timeline 10/10, the 28 Nov fixes 4/4 and fine scrub all passed; the dock and menu suites include pixel checks. The brightness case restored the display to its starting 71 %. Evidence files in this folder are from the final build.

## Self-review
1. **Implemented:** all owner items. The taskbar seek buttons use the dock and registry step of 5 s.
2. **Not run:** a physical finger, an external monitor, high contrast, multiple monitors, the visible thumbnail popup, Explorer restart, and the mouse cases under AddressSanitizer. Early sanitizer launches were mis-staged without `libc++.dll`, and each left a Windows error box that the owner had to dismiss. Later the owner's own activity took foreground focus. Staging now copies those DLLs, and the gesture harness sets `SetErrorMode` so failures no longer leave boxes.
3. **Fallback:** no silent fallback. An unsupported display shows a message. An elevated player gets no taskbar buttons, which is documented.
4. **Blocking:** WMI runs only on the worker. Taskbar setup happens once when Explorer reports the button exists, after the window is shown.
5. **Bounds:** one pending brightness level (latest wins). Five buttons and six icons. No per-frame work.
6. **Release:** the worker joins on exit and posts results to the window by message. The icons and taskbar object live as long as the window. Swipe state clears on cancel, a second finger, capture loss and source reset.
7. **Protected tests:** none edited. New tests: `test_player_swipe_level.cpp`, `test_player_taskbar_buttons.cpp`, `Test-LocalGestures.ps1` with `GestureWindows.cs`. `New-LocalSettingsObserver.ps1` now also copies sanitizer and libc++ DLLs when present.
8. **Likely reviewer concerns:**
   - Changing system brightness is global and persists, as the owner chose.
   - The picture drag reverses a previously approved spec rule.
   - The brightness hint follows Windows' confirmation, while the volume hint shows the level sent.

## Review handoff
Build with `scripts/Build-Phase0.ps1 -ToolRoot %LOCALAPPDATA%\LightweightPlayer\BuildTools\build-tools-6a26a322a8884a46bb8205f0d82916c6`. The toolchain was re-provisioned there because the `%TEMP%` copies had been partly deleted. Stage the observer with `tests/native/New-LocalSettingsObserver.ps1`. Then run `tests/native/Test-LocalGestures.ps1 -Executable <observer> -BinDirectory <pinned ffmpeg> -PrivateDirectory <short temp> -TaskbarCheck <build>\test_player_taskbar_buttons.exe` on an idle desktop. Brightness is restored automatically. No private media is in this folder. TRACEABILITY is not updated. Reviewer verdict and owner approval are pending.
