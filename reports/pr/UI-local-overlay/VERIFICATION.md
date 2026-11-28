# In-canvas hover controls and top border verification

Independent local-preview verdict **APPROVE**. The installed Windows build `2B58A9C4` passed 20 real-window assertions on generated footage. The old build `A16CEF57` reproduced both the two-pixel border and full-width hover behavior. Full executable digests, composited pixel values, window measurements, source and capture hashes are in the [control log](controls.log). Structured results are in the [machine-readable report](report.json).

| Gate | Status | Evidence |
| --- | --- | --- |
| G0 | PASS | Release and AddressSanitizer CTest each passed 10/10. The implementer also verified formatting and clang-tidy. |
| G1, project-wide | BLOCKED | The external D3D11 renderer still requires debug-layer warnings and a shutdown live-object receipt. |
| G2 | NOT_TESTED | Owner experience and whole-device power checks remain open. |
| G3 | NOT_TESTED | Release and distribution remain subject to owner approval. |

## Acceptance results

| Additional local checks | Layer | Status | Observation |
| --- | --- | --- | --- |
| OV-01, clean video | L2 | PASS | At 168 DPI the old window displayed two gray top rows on a known green input stripe. On the new build all 15 screen samples matched the stripe within the stated tolerance while playing, then again while paused. Neither state left a title or transport on a stationary center pointer. |
| OV-02, compact hover | L2 | PASS | Center motion revealed only the bottom dock, 389.7 DIP wide in an 877.7-DIP window, with zero measured center offset. The earlier dock measured 841.7 DIP. Moving to the top exposed the window controls while leaving green picture between them. Hovering the dock held it, and moving away restored the clean frame. |
| OV-03, exact codec | L2 | PASS | UI Automation, the rendered dock and the menu agreed on H.264 High. The observed badge switched H/W → S/W → H/W while the paused seek position held at 8.8%. The full badge and codec were visible at 640 DIP width. The menu listed `h264`, profile High and the engine-reported D3D11VA path. |
| OV-04, controls during interaction | L2 | PASS | Keyboard focus, an open menu and a held slider each survived an idle interval. Releasing the seek slider committed 50.1%. Tab reached the decoder, Enter opened its menu and Escape returned focus to the same button. Returning to pointer operation hid both overlays. |

## Method and reproduction

1. Use the project shortcut or the [local setup instructions](../../../README.md). Run a separate player instance on the source below. The operator must be able to see the complete test window.
2. Generate a 384 × 216, 12 fps, 120-second H.264 High `testsrc2` clip. Draw an opaque `0x00CC88` stripe across the top 48 source pixels. Encode 8-bit 4:2:0 with keyframe interval 12. Independently confirm the stream and frame count with ffprobe.
3. At 168 DPI, resize the test client to 1536 × 864. Move the pointer through the center, edge and dock, then hold it still for 3.9 seconds. Use UI Automation and the visible HWNDs for named controls. Compare the top pixels at x = 384, 768, 1152 and y = 0, 1, 2, 8 against the interior at y = 32. The client has the same aspect ratio as the source. Sampling requires the test window to own the point and a strong green signal within ten counts per channel of the interior. Repeat while paused. Check exact codec readability again at 1120 × 630. Follow the [acceptance contract](../../../tests/acceptance/UI-LOCAL-OVERLAY.md).
4. The clean repeat used bounded waits for the Windows hover timer, confirmed that its own HWND remained visible, and checked cursor ownership. A preceding final-build attempt lost its test window's child controls and ended without an exit code. Its later state samples are inconclusive. The complete repeat passed every assertion. The earlier implementation build `4A5A9CC4` also passed its 17-assertion sweep.
5. Local capture files are under `%TEMP%\LightweightPlayerUiReview` and their hashes appear in the log. Review screenshots contain only generated footage and the dedicated player interface.

## Engineering review

1. **Requirements.** This change covers UI-01, the local decoder-control portion of DEC-05 and the owner-requested centered placement. Existing local playback verification remains available in the [original report](../UI-local-player/VERIFICATION.md).
2. **Open coverage.** Native hardware transfer, HDR, touch, screen-reader use and power require separate evidence. Horizontal centering and composited-edge colors were measured on one Windows configuration.
3. **Status and fallback.** The interface presents the runtime's active decoder mode. Generated backend controls also checked selected-stream changes, software fallback and unknown properties. The tested transfer evidence stays marked unknown.
4. **Threading.** Source operations use the existing playback worker. The UI thread reads its snapshot, tracks the local pointer and updates window visibility.
5. **Bounds.** One 140 ms timer samples hover only while video is on screen, including paused video. It skips minimized windows. The existing single-engine command queue is capped at 64 and pending IPC metadata at 1 MiB.
6. **Lifetime.** Old stream-selection details clear on source changes. The production decoder control suite verified that they clear while the new stream is pending. The UI harness targeted only windows it created.
7. **Test changes.** The independent reviewer added the contract before implementation, then incorporated the explicit owner choice of minimum space at bottom center. Previously approved acceptance tests were preserved.
8. **Remaining risk.** The timer remains active over paused video. The battery impact of this interaction change has not been measured.

The independent verdict concerns the tested local interface. The global G1 blocker and owner gates remain open.
