# Private preview interaction verification

The Windows integration runner starts the staged player with a newly encoded 100-second AVC clip, two embedded SRT tracks, frame-parity and framing markers, and an external Unicode SRT. The clip and output PNGs stay in its unique temporary directory. [Runner](../../../tests/native/Test-LocalPlayerReview.ps1) · [Win32 observer](../../../tests/native/PlayerReviewWindows.cs)

The ordinary keyboard path is tested using Win32 input with an identity-checked foreground player HWND. Menu actions enter through the application's normal command dispatcher. The observer reads the accessible decoder label, seek slider, a verified in-window picture scan line, native dialog controls and generated PNG content. Each repair run creates a new launcher copy with an empty runtime folder. Existing shortcut settings are left alone. The previous capture destination is restored if it still holds the generated test setting.

## Observed results

Staged Release `e22fc3c07f3c899e` passed all **23 GUI cases**. The generated H.264 Constrained Baseline fixture displayed its codec and switched from H/W to S/W. Displayed playback advanced at 0.95×, 1.55× and 0.96× during speed changes and reset. Shuttle reached 3.99× and paused. The 1.25× badge stayed visible while the dock was hidden and disappeared after reset. Zoom and pan moved the generated marker from 0.2125 to 0.1595 to 0.2396 of window width. Fit restored 0.2125. Pressing Ctrl+W opened the camera chooser. Dismissing it preserved the paused movie. No camera was selected. [Machine-readable results](report.json)

Clean and subtitle-inclusive captures retained the 384 × 216 generated source dimensions. The first three frame-parity markers matched decoded presentation order while stepping. Eight S keydowns before keyup produced one PNG. The font picker changed 388 subtitle-region pixels versus the clean frame. Returning to default reproduced the original file digest. The repaired runtime played in the same launcher and survived an attempted installation of mismatched bytes. [Frame, subtitle, shortcut and codec observations](report.json)

Thirty seconds into an 80-second embedded Matroska cue, the previous Release showed the first track but lost the second. On the final Release both tracks rendered at 30 seconds and again at 74 seconds after reopening the file. Cycling changed the bright glyph sample count from seven to 39 at each point, preserving paused time. The independent source oracle and previous failing case are retained. [Long-cue acceptance](../../../tests/acceptance/LOCAL-MATROSKA-CUE.md) · [Measured result](report.json)

Debug/ASan build `e7125ef6f74ae8be` passed both codec-repair GUI cases in a focused rerun. The observer waited for the repair or rejection confirmation to own foreground focus before sending Enter. It confirmed the active child image after repair and measured continued playback after rejection. The process loaded the pinned ASan DLL with `ASAN_OPTIONS=halt_on_error=1` and exited with code zero. [ASan codec receipt](asan-codec.json)

## Scope

| Requirements | L2 Windows evidence |
| --- | --- |
| INPUT-001, ENG-002, UI-002 | Speed/shuttle through the playback surface; zoom, pan and fit through actual displayed marker positions. [Command acceptance](../../../tests/acceptance/LOCAL-COMMAND-TRANSPORT.md) |
| CAP-001, MEDIA-002 | Source-sized disk PNGs, frame identity under paused stepping, repeat filtering, subtitle rendering/selection/appearance/delay and external SRT. [Capture acceptance](../../../tests/acceptance/CAP-001.md) · [Subtitle acceptance](../../../tests/acceptance/LOCAL-SUBTITLE-FRAMING.md) |
| INPUT-001, INPUT-002 | Built-in profile persistence, local JSON import and conflict rejection, native shortcut editor. [Presets](../../../tests/acceptance/LOCAL-SHORTCUT-PRESETS.md) · [Editing](../../../tests/acceptance/LOCAL-SHORTCUT-EDITOR.md) |
| REL-UPDATE-001, preview subset | Installed-component status, local repair and generated playback via the repaired runtime. [Local repair acceptance](../../../tests/acceptance/LOCAL-CODEC-STATUS.md) |

## Gate and self-review

This report records targeted G1/L2 observations. The build audit and portable G0 tests are recorded by the implementation owners. G2 and G3 are **NOT_TESTED** by this interactive suite. The renderer ran on the XPS host. Tests do not establish second-adapter behavior, power, reference color fidelity, clipboard publication on a separate desktop, IME, physical touch, a signed two-version update or release readiness.

The harness bounds its wait for each dialog, file and slider condition, uses only generated sources, and closes only its own launcher processes. The production queues, resource release and capability errors are covered in implementation reports. Earlier preimplementation acceptance files were added independently. No prior protected acceptance criteria were changed. Result interpretation depends on the recorded build digest, runtime digest, exact fixture and observer. Full acceptance for a feature requires all of the cases in its owning document.

Run in an interactive Windows desktop with an isolated player installation, a pinned FFmpeg/ffprobe binary directory and a private temporary parent. The following invocation exercises the UI, including a temporary generated shortcut profile and an isolated missing-runtime repair.

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\tests\native\Test-LocalPlayerReview.ps1 -Executable '<staged player.exe>' -BinDirectory '<pinned ffmpeg bin>' -PrivateDirectory $env:TEMP -Profiles -CodecRepair
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\tests\native\Test-LocalPlayerReview.ps1 -Executable '<staged player.exe>' -BinDirectory '<pinned ffmpeg bin>' -PrivateDirectory $env:TEMP -InterfaceOnly
```
