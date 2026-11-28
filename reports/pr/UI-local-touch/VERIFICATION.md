# Touch controls for the local Windows player

The independent reviewer approves this installed build for local preview. The production window passed 32 touch, mouse and keyboard assertions using generated video. The touchscreen experience on physical hardware remains **NOT_TESTED**. The [control log](controls.log) records build digests, OS-injected contacts, observed UI state, screenshot hashes and real backend results. The [machine-readable report](report.json) maps these observations to the [approved criteria](../../../tests/acceptance/UI-LOCAL-TOUCH.md).

| Gate | Status | Evidence |
| --- | --- | --- |
| G0 | PASS | Release and AddressSanitizer CTest each passed 11/11. The implementer verified formatting and clang-tidy. |
| Project-wide G1 | BLOCKED | The external renderer still requires a D3D11 debug-layer and shutdown live-object receipt. The scoped Windows integration checks ran on the installed build. |
| G2 | NOT_TESTED | Physical touchscreen feel, touchpad behavior, human accessibility, power and owner sign-off remain open. |
| G3 | NOT_TESTED | Distribution and release require separate approval. |

## Test outcomes

| Check | L2 result | Observed behavior |
| --- | --- | --- |
| TC-01, taps | PASS | On the previous build, the first tap on hidden controls paused the playing clip. On the installed build, the first tap revealed the dock while preserving playback in both playing and paused states. A separate tap on visible empty video toggled once. |
| TC-02, hit targets | PASS | All eight dock targets measured at least 44 DIP without overlap at both 1536 × 864 and 1120 × 630, at 168 DPI. All four title controls also measured at least 44 DIP. A tap 10 DIP from the top reached them. The picture between title elements responded as video. The exact H.264 High label remained readable at 640 DIP window width. |
| TC-03, sliders and cancellation | PASS | Touching mute and unmute changed each once. A touch on the volume rail set volume to 38. The timeline remained visible through a 4.4 s hold and released at 63.1% with playback paused. Canceling a touch and dragging a single finger on a fitted video preserved pause. |
| TC-04, double tap and hold | PASS | Double taps starting from hidden and visible controls changed fullscreen once and restored paused playback. A long press opened the context menu. Two-finger actions preserved transport and window state. |
| TC-05, input transitions | PASS | Device-class mouse movement restored the 29.7-DIP compact play target. A mouse click resumed, Space paused, and Right sought five seconds. Touching the in-player Open file button opened the ordinary picker. Selecting a fresh generated clip resumed playback. |
| TC-06, pinch and pan | PASS | Window captures measured the red reference rectangle at 116 px in fit view and 198 px after pinching out. Panning translated it 64 px. Pinching back restored its original width and x coordinate. The second blue reference corroborated the zoom direction and scale. |
| TC-07, fit and menu size | PASS | Open file, Fit video to window and Close current source had selectable rows 49.7 DIP high. Touching Fit and pressing Ctrl+0 on separate zoomed frames each restored the reference rectangle to x = 350, width = 116 while holding the same paused position. |

## Reproduction and review

1. **Requirements.** The change addresses touch and focus in the [interaction map](../../../docs/KEYBOARD_SHORTCUTS.md), the video-first UI and source-view positioning. The local scope includes common playback targets, menus, one- and two-contact gestures and the fit command.
2. **Coverage.** Windows touch injection exercises the OS input stack of a normal player process. The reviewer used a fresh process, generated media and coordinates inside its window or its own menu. No physical touch device was used. Manual dexterity, palm rejection, display latency and human comfort remain owner checks. [Microsoft touch injection API](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-injecttouchinput)
3. **Evidence.** For the final suite, generate H.264 High testsrc2 at 384 × 216, 12 fps and 120 seconds. On a dark central band, draw a 40 × 80 red rectangle at (120,68) and a 36 × 80 blue rectangle at (228,68). At fit and at the same paused timestamp, compare their visible center-scanline extents before and after each gesture. The run retained generated-window screenshots in `%TEMP%\LightweightPlayerUiReview`.
4. **Input and threading.** Test contact down, update and up through the documented Windows input API, using two contacts for pan and pinch. Hold contacts with repeated updates. The player routes resulting commands to the existing playback worker. A command should never change the file or clips on disk.
5. **Resource bounds.** The touch UI tracks gesture identities and a bounded number of active transform points. The existing worker limits its queue to 64 commands. The backend controls observed requested and actual transforms, pause, fit and a switch to a rotated source.
6. **Teardown and interruptions.** Canceling a contact, fullscreen transitions, returning to mouse and closing/reopening a source ran through the normal application. The test closed its own window after the run. The seek rail previews the selected time and commits to the engine on release. Decoded scrub thumbnails and live frame previews remain separate PLAY-07 coverage.
7. **Acceptance changes.** The independent reviewer added the local touch contract before implementation. Two additive checks specify visible landmark measurements and equivalent fit behavior for the touch menu and Ctrl+0. Earlier player and overlay contracts remain intact.
8. **Limits.** An early exploratory script moved the cursor without sending a mouse input and addressed a point below the interactive top strip as if it were a title control. The final suite exercised device-class mouse movement and measured both the top strip and the picture gap separately.

The local verdict applies to build `3D4BC2CF`. Trace physical UX and release decisions separately.
