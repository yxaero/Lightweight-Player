# Windows Live Captions guidance

**Menu → Subtitles → Windows Live Captions** opens a keyboard-accessible guide inside the picture. It gives the Windows shortcut, the route through Settings, the Windows version requirement, and instructions for first-use language setup and optional microphone audio. Windows owns its caption window. The player's subtitle track remains independently selectable. [Acceptance criteria](../../../tests/acceptance/LOCAL-SYSTEM-CAPTIONS.md) · [Microsoft's setup instructions](https://support.microsoft.com/en-us/accessibility/windows/use-live-captions-to-better-understand-audio)

## What the checks cover

| Case | Scope |
|---|---|
| Keyboard profiles | The Player and Editor defaults reserve Alt+C, Alt+T and Alt+B for unavailable internal features. Existing user bindings survive the introduction of the defaults. The system guide has a menu command. The player leaves Windows-key combinations to the OS. |
| Native panel | A read-only text control exposes the setup instructions. Opening it sets focus. Tab reaches Close. Media changes preserve text selection. Switching to detailed media information restores its content and accessible names. |
| Privacy and availability | Independent source review traced the guide to text display and focus, and the three reserved actions to transient feedback. No caption text or audio enters the player through this code. System activation, language installation, unsupported-host behavior, translation, network monitoring and human screen-reader use require separate evidence. |

## XPS results

Release and Debug/AddressSanitizer each passed 27 native tests and skipped the isolated system clipboard test. The native panel test passed in both builds. Pinned formatting and static analysis passed. [Machine and build evidence](report.json)

With a generated video-only source, frames 0, 1 and 2 appeared before the guide opened. Frames 3, 4 and 5 appeared with it open. The separate keyboard trial held the paused frame at 0.36 seconds, preserved 1,307 sampled subtitle pixels, and restored playback after Escape. All three reserved shortcuts displayed the expected notice with media loaded and with the player empty. [Individual cases and serial runs](gui.json)

On the first captions build, a combined run **failed**. Windows accepted the posted close. The player window still existed at 7,027 ms and the process exited normally by 10,503 ms. The following generated source also missed its open check. The individual keyboard run closed in 117 ms. The observation does not identify which shutdown operation took the time. An earlier test with silent AAC also failed its motion check. The video-only trial included a positive motion control before opening the guide. [Exit observations](gui.json) · [Independent audio-clock evidence](../Local-review-transport/default-audio-clock.json)

On the installed release candidate, the serial run **passed all six cases**. Pointer and keyboard guidance, reserved notices, replacement of a source with a manually loaded subtitle, reloading an edited sidecar and generated-source integrity all passed. The five player processes exited in 59–145 ms. The earlier slow close remains unresolved. [Final integrated run](final-integration.json)

The main window remains alive until the playback worker finishes. Its shutdown path can wait for pending pipe I/O and for the renderer process. Future runs issue a bounded Windows responsiveness check if the original seven-second deadline expires. The additional observation preserves the original pass/fail limit.

To repeat the local checks, stage `resume_ui_observer` with `tests/native/New-LocalSettingsObserver.ps1`. Run `tests/native/Test-LocalPresentedRange.ps1` with the staged executable, the pinned FFmpeg directory, a private output directory, `-VideoOnlyControl` and `-Only CAPTION-POINTER,CAPTION-KEYBOARD,CAPTION-RESERVED,SOURCE-INTEGRITY`.

## Self-review

1. CAPTION-SYS covers the player interaction specified by AI-01 and KB-023. The system guide is available before a file opens. [Product specification](../../../docs/PRODUCT_SPEC.md#92-windows-live-captions-integration-p0-for-v10-platform-dependent-deferred-from-v05)
2. Local tests use generated inputs and disposable keyboard settings. The owner controls Windows activation, language downloads and microphone settings.
3. When the Windows option is missing, the guide directs viewers to the player's conventional subtitles. Platform and translation prerequisites are conditional.
4. The UI reads a fixed local string. Opening the guide does not start a worker, renderer or OS process.
5. The guide reuses the existing native information panel and its scrollable text control.
6. The Close button and Escape dismiss the guide. Media snapshots leave the text untouched, and the text is cleared when the panel closes.
7. An independent reviewer froze the new acceptance criteria before implementation. The added native regressions cover profile migration and information-panel switching.
8. Source inspection can establish the absence of caption activation in these command paths. Running transcription on a compatible device and evaluation by a screen-reader user remain separate checks.
