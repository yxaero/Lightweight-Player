# Fullscreen edges, timeline and touch speed controls

The [single-file Windows player](../../../../Portable/Lightweight%20Player.exe) is 37,916,160 bytes. Its SHA-256 is `645CF8FF182563D323001B00F301E0E53D49F1A238D3AD11BBEBC35CEDDF1D68`. Two independent packages matched. [Package verification](package.json) · [Independent review](REVIEW.md) · [Machine-readable summary](report.json)

F11, Alt+Enter and the fullscreen button expand the player to all four edges of the current monitor. Escape restores the prior window placement and its windowed corner treatment. Fitted video keeps its display aspect ratio.

The seek track runs along the top of the centered dock. Elapsed time sits under the left end, and duration sits under the right. The clocks keep their own space when the controls reflow in narrow windows.

Select the current speed to open the in-player chooser. Use **−10%** or **+10%** repeatedly, or select **Normal speed** to return to 1×. The panel shows the applied speed. **Done** or Escape dismisses it. The speed indicator that stays on screen when the dock hides opens the same chooser. [Control specification](../../../docs/PRODUCT_SPEC.md) · [Keyboard controls](../../../docs/KEYBOARD_SHORTCUTS.md)

## Independent verification

The frozen cases cover monitor-edge pixels and corner policy, the timeline’s visible and interactive width, both clocks, and direct speed adjustment with touch and keyboard. Tests use generated video and isolated local settings. [Acceptance criteria](../../../tests/acceptance/UI-LOCAL-FULLSCREEN-TIMELINE.md)

The previous fullscreen client already covered the 2560 × 1600 monitor. Its Windows corner preference stayed rounded, and a controlled background showed through the top corners. The player now requests square corners on entry, reapplies that preference on appearance changes, and restores the windowed preference on exit. Fullscreen geometry uses the monitor bounds on display or DPI changes. [Original observations](baseline.json)

The dock, native slider and progress indicators share their layout. The independent test measures both ends of the visible track, the Windows slider rectangle and changes in the two clock regions after seeking. The speed chooser uses native buttons with the current Windows theme, dispatches the existing rate commands and updates its readout when the engine reports an applied rate. On tall, thin video the controls reflow across rows. A previous test build let a scrubbing hint cover the chooser and placed the portrait speed control outside the dock. [Intermediate findings](interim.json) · [Rendered timeline](timeline.png) · [Touch chooser](touch-speed.png) · [Portrait dock](portrait.png)

All ten interactive cases passed. In both the empty and playing states, the 2560 × 1600 monitor and client rectangles matched. No controlled backdrop showed at any corner, and exiting restored the previous bounds and DWM preference. The slider's hit region reached within 12 DIP of each side of the dock. Seeking from 2.5% to 96.5% changed the painted elapsed time while leaving the duration unchanged. In the 293 × 1512 portrait client, the four speed actions each measured 223 × 84 physical pixels at 175% display scaling. [Windows measurements](controls.json)

The final executable also passed the eight retained dock cases, fine scrubbing by mouse and injected touch, and all ten preview checks. The latter cover hover, drag and release, thumbnail colors, cleanup and source integrity. Both single-file package builds matched the delivered executable, and the project shortcut points to the verified native player. [Retained regressions](regressions.json) · [Package and shortcut](package.json)

## Engineering review

G0 passed formatting and static analysis. Release and Debug with AddressSanitizer each passed 37 CTest cases. One isolated-clipboard case was skipped in each configuration. Native geometry checks cover the two clocks, scrub and marker bounds, finger targets and the volume thumb at both ends. Offline tests verify the speed chooser's child rectangles at five DPI settings. The desktop tests used mouse, keyboard and Windows-injected touch. A physical finger, screen reader and live cross-monitor DPI transition were not tested on this build. [Native verification](native.json) · [Static verification](native-static.json)

Playback remains asynchronous. The layout uses a fixed set of controls. Opening a source, closing the window or losing a usable rate closes the chooser. The engine reports applied speed, and the original shortcuts and source read-only behavior are preserved. The changed width, call-to-action labels and persistent chooser required corresponding observer updates. The reviewer retained the real input, position, focus and minimum-target checks. G1 still requires isolated clipboard and external renderer debug/shutdown evidence for the project. G2 was not run as a milestone gate, and G3 requires outstanding evidence and owner approval. [Independent findings](REVIEW.md) · [Traceability](../../../docs/TRACEABILITY.md)

## Reproduction

Build the `fixes` CMake project with the pinned Windows toolchain. Run CTest in Release and in Debug with AddressSanitizer. The `player_speed_panel_layout` test checks native child windows at multiple display scales. Stage the Release observer with `tests/native/New-LocalSettingsObserver.ps1`, using the matching player build, pinned renderer and a private fixture directory. Run the following in an interactive PowerShell from `fixes`.

```powershell
./tests/native/Test-LocalDockControls.ps1 -Executable $observer -BinDirectory $ffmpegBin -PrivateDirectory $private -FullscreenTimeline
./tests/native/Test-LocalDockControls.ps1 -Executable $observer -BinDirectory $ffmpegBin -PrivateDirectory $private
./tests/native/Test-LocalFineScrub.ps1 -Executable $observer -BinDirectory $ffmpegBin -PrivateDirectory $private
./tests/native/Test-LocalSeekPreview.ps1 -Executable $observer -BinDirectory $ffmpegBin -PrivateDirectory $private
```

Use `scripts/New-SingleFilePlayer.ps1` to build the portable executable. Pass the package and this issue's `report.json` to `tests/native/Test-LocalSingleFile.ps1` for cold startup, playback and cache-repair checks.
