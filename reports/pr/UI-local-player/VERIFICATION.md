# Local Windows player preview verification

The independent reviewer approves this build for local preview. The full interface run used executable `15A7BB73`. The installed executable `A16CEF57` also passed a targeted regression for the final unknown-command guard. Full executable and runtime digests, observations and screenshot digests are in the [control log](controls.log). The [machine-readable report](report.json) identifies the build used for each run.

| Gate | Result | Evidence |
| --- | --- | --- |
| G0 | PASS | Release and AddressSanitizer CTest each passed 10/10. The layout test covers 40 combinations of window width, DPI and playback state. The implementer reported a clean formatting check and successful clang-tidy run. |
| G1, project-wide | BLOCKED | The external D3D11 renderer lacks a debug-layer warning and shutdown live-object receipt. Independent local interface cases passed on Windows x64 build 26300. See the [acceptance contract](../../../tests/acceptance/UI-LOCAL-PLAYER.md) and [control log](controls.log). |
| G2, owner acceptance | NOT_TESTED | Owner hardware, power, human accessibility and UX sign-off remain open. |
| G3, release | NOT_TESTED | Private distribution still requires approved packaging, licenses and owner sign-off. |

## User-visible results

| Check | Result | Observation |
| --- | --- | --- |
| Open, play and recover, UI-01 | PASS | Opened a generated file through its native picker and separately via the command line. A malformed local file produced a readable error. The next generated file played in the same window. |
| In-canvas controls, UI-02 | PASS | Dragging the internal title moved the window by 65 × 35 px. Fullscreen expanded from 1680 × 980 to 2560 × 1600. F11 restored the original bounds. |
| Transport, UI-03 | PASS | UI Automation identified buttons and sliders. Invoke and RangeValue changed actual transport and volume. Seeking to 35% of a 180-second clip showed frame 756 at 01:03, exactly 12 fps × 63 s. A five-second forward seek and keyboard Left returned to the original paused time. The bars hid during playback and returned on pointer movement. |
| Decoder, UI-04 | PASS | On an independently identified H.264 High source, selecting software changed the visible label from H/W to S/W. Selecting hardware restored H/W. Both transitions preserved the paused position. The menu displayed the decoder and reported D3D11VA for this source. |
| Camera chooser, UI-05 | PASS | Ctrl+W and Ctrl+J each opened the chooser. Cancel preserved playback. Ctrl+Shift+W closed the current source and left the player open. |
| Component integrity, UI-05 | PASS | Eight checks of the local repair function covered rejecting mismatched input, recognizing the approved build while in use, restoring missing or altered installations and cleaning temporary files. Cross-version updates remain BLOCKED on a second approved package and release decisions. |
| Exit and command guard, UI-06 | PASS | The in-canvas Close button released the player and its mpv process. On the installed build, an unknown WM_COMMAND was ignored. Opening, pausing, seeking to 25% and closing subsequently succeeded. |

## Verification notes

1. **Scope.** The checks exercise PLAY-01, UI-01, UI-02, DEC-05 and REL-01 only as implemented by the local preview. The [product specification](../../../docs/PRODUCT_SPEC.md) and [keyboard map](../../../docs/KEYBOARD_SHORTCUTS.md) own the complete requirements.
2. **Open coverage.** Physical camera streaming, touch, screen readers, whole-device energy, VRR, native frame-transfer proof, multiple video tracks and a GUI upgrade between two distinct packages retain separate gates. UI Automation proved the tested roles and patterns on this Windows session.
3. **Fallback.** The interface reports engine-provided decoder state independently of the selected preference. Neither the button nor this report establishes hardware transfer, zero-copy or output fidelity. The full unsupported-codec fallback matrix remains open.
4. **Threads.** Playback verification, engine startup and IPC run on a worker. Camera discovery and local component repair run asynchronously. The file picker and scoped menus are modal. The UI thread joins outstanding work during shutdown.
5. **Bounds.** The engine limits its command queue to 64, coalesces consecutive slider commands, caps incoming metadata at 1 MiB and configures 48/16 MiB demuxer forward/back limits. The chooser enumerates up to 64 video inputs. Component staging caps input at 512 MiB.
6. **Lifetime and recovery.** Replacing a source increments its generation and drops obsolete queued commands. The player owns its engine in a Windows job. Both processes exited during the test. Malformed input and subsequent recovery ran through the real picker.
7. **Protected tests.** An independent reviewer added the local contract before implementation. The owner explicitly selected Ctrl+W for the camera chooser. The independent reviewer updated the camera checks for the Ctrl+J alias, Ctrl+Shift+W source-close command, and explicit selection of the sole camera. Device selection, cancellation, switching and release coverage remain in the [camera contract](../../../tests/acceptance/CAM-AC-01.md).
8. **Limits of the run.** The full interactive sweep preceded an isolated command-ID guard. A separate smoke test on the installed build covered that guard, playback, pause, seek and teardown. The synthetic fixture contained silent audio, so the volume result verifies control and engine state.

## Reproduction

Use the [project launch instructions](../../../README.md) to build or open the installed preview. Generate a local 180-second 384 × 216 H.264 High testsrc2 clip at 12 fps with silent stereo audio. Confirm the codec, profile, duration and frame count with the pinned ffprobe. Run the [acceptance cases](../../../tests/acceptance/UI-LOCAL-PLAYER.md) using that clip, followed by an invalid generated MP4 and a fresh playable source.

Run `ctest --test-dir <Release build directory> --output-on-failure` and the same command for the AddressSanitizer build. The [control log](controls.log) records the resulting log digests. Local-only raw captures and test harness files reside under `%TEMP%\LightweightPlayerUiReview`. All captured video came from the generated fixtures.
