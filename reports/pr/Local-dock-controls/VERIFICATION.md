# Opening-screen drag and playback controls

The single-file player tested for this report was 37,913,088 bytes with SHA-256 `CC33365A73AF61235220524E83A12EB31E41F4FE82E8C2313B9815861B073CC9`. The project shortcut and portable EXE have since been updated with square fullscreen corners, a full-width timeline and a touch speed chooser. [Current player](../Local-fullscreen-timeline/VERIFICATION.md) · [Earlier package verification](package.json) · [Independent review](REVIEW.md) · [Machine-readable results](report.json)

Drag unused space on the opening screen to move the player. The bottom bar has a nominal width of 560 DIP, up from 432 DIP. When the window is narrower, the bar fits between the side margins. The geometry is shared by the opening screen and playback.

During playback, select the displayed speed, including **1×**, to open its controls. The bracket keys and the speed menu use the same slower and faster commands. Two increases from normal speed give **1.1×** and **1.2×**. **Backslash** resets to normal. The legacy minimum is **0.05×** and the maximum is **8×**. J, K and L retain their shuttle behavior.

The compact speed indicator that remains over the picture at a different rate opens the same menu. Its position matches the dock speed button, so a pointer moving toward it still reaches the right control when the bar appears. Tab to the button and use Enter or Space to open it. Escape closes the menu and returns focus. [Speed menu on generated video](speed-control.png)

## Desktop observations

| Case | Result on the XPS at 175% display scaling |
| --- | --- |
| DRAG-EMPTY | Dragging 66 × 42 physical pixels moved the empty window by exactly 66 × 42 without resizing it. A Windows-injected touch drag moved it by 64 × 32. Edge resize, double-click fullscreen and right-click menu remained usable. Clicking unused space after tabbing to Open file cleared button focus. |
| DOCK-WIDTH | At a window width of 1440 pixels the opening and playing dock measured 980 pixels, up from 756. Both side margins measured 230 pixels. At a window width of 840 the dock measured 798, with 21 pixels on both sides. |
| RATE-STEP | The bracket keys showed 1.1×, 1.2×, 1.1×, 1× and 0.9× on the player. The engine reported the selected rates. The separate engine test checked all 81 supported steps, the lower and upper limits, reset, shuttle restoration and source replacement. |
| RATE-DIRECT | Mouse, keyboard and Windows-injected touch opened the adjustment menu. A first tap on the floating non-1× badge also opened it. Opening or dismissing the controls kept pause, position and window geometry intact. The touch-layout speed target measured 84 × 77 pixels. |

The original player kept the window still during both drag gestures, jumped from 1× to 1.25×, and produced no menu on a speed click. During implementation, a native caption drag restored movement but retained focus on the last tabbed-to button. The final build restored the prior focus behavior. [Original behavior](before.json) · [Intermediate focus regression](focus-before-fix.json) · [Final observed results](controls.json) · [Engine clock measurements](engine-speed.json)

## Scope and reproduction

The four scoped cases cover actual window movement, dock geometry, applied playback speed and direct adjustment through the readout. Generated fixtures keep the test independent of the owner's files. [Independent acceptance](../../../tests/acceptance/UI-LOCAL-DRAG-DOCK-RATE.md)

Build the native player and its observer from the `fixes` tree using the project's pinned Windows toolchain. Run CTest in Release and Debug with AddressSanitizer. Stage the interactive test executable with `tests/native/New-LocalSettingsObserver.ps1`, using the matching Release build and the pinned runtime. The observer isolates shortcut and player settings.

```powershell
./tests/native/Test-LocalDockControls.ps1 -Executable $observer -BinDirectory $ffmpegBin -PrivateDirectory $private
./tests/native/Test-LocalPresentedRange.ps1 -Executable $observer -BinDirectory $ffmpegBin -PrivateDirectory $private -Only 'STEP-SLOW,STEP-CANCEL,RANGE-MENU-EOS'
./tests/native/Test-LocalSmoothSize.ps1 -Executable $observer -MediaTools $ffmpegBin -PrivateDirectory $private
```

Build the explicit `test_player_rate_engine` target to repeat the engine measurements. Place the pinned `runtime/mpv.exe` alongside the test executable and pass an empty disposable directory as its only argument. It creates its own videos and settings. For the single-file checks, run `Test-LocalSingleFile.ps1` with the packaged executable, the FFmpeg directory, a private output directory and this issue's `report.json` as `-PlayerVerification`.

## Engineering review

G0 passed formatting and static analysis. Release and Debug with AddressSanitizer each recorded 36 CTest passes and one isolated-clipboard skip. The playlist and inspector panel tests also passed in both builds. The protected frame-step, cancellation and end-of-file loop tests passed. The normal and 0.2× loop trials each presented the last frame and wrapped twice. Nine existing appearance and resize checks passed, including the speed indicator edges. [Static analysis](native-static.json) · [Native suites](native.json) · [Frame and appearance regressions](regressions.json)

The controls dispatch the existing speed commands. The engine reports the applied value. Both the speed field and its commands follow source availability. Empty-window moves use native caption hit testing. These changes introduce no media work in input callbacks or additional video buffers. Windows supplies movement, pointer capture and popup lifetimes. The bounds routine determines the paint and input rectangles at the current DPI. [Keyboard specification](../../../docs/KEYBOARD_SHORTCUTS.md) · [Traceability](../../../docs/TRACEABILITY.md)

The owner changed the speed interval and dock width. The independent reviewer approved updating the affected width and rate expectations and matching the floating indicator's new button role. Existing frame deadlines, clipping, geometry, source integrity and playback-clock assertions were retained. The earlier focus regression and its corrective test are recorded separately. Physical finger and pen interaction, screen-reader operation and cross-monitor DPI transitions were not exercised. Project-wide G1 still requires isolated clipboard and external renderer debug/shutdown evidence. G2 was not run as a milestone gate. G3 requires the outstanding project evidence and owner approval. [Focus baseline](focus-baseline.json) · [Reviewer’s findings](REVIEW.md)
