# Stable playback dock verification

The installed Windows build `81222490` passed **19 independent production-window assertions**. At 168 DPI the previous 1680 × 980 window changed its dock from 1617 × 154 pixels on launch to 682 × 112 during playback. The fixed dock occupied the same centered 756 × 112 pixels from launch through opening, playing, pausing, closing and reopening. All eight interactive control rectangles also stayed fixed. [Measurements and build hashes](controls.log) · [Machine-readable report](report.json)

| Gate | Result | Evidence |
| --- | --- | --- |
| G0 | PASS | Release and AddressSanitizer CTest each passed 11/11. The implementer verified formatting and static analysis. |
| G1, project-wide | BLOCKED | The external D3D11 renderer still requires a debug-layer and shutdown live-object receipt. Scoped dock integration checks passed. |
| G2 | NOT_TESTED | Physical touch feel, human accessibility, power and owner approval remain separate. |
| G3 | NOT_TESTED | Distribution and release decisions remain with the owner. |

## Production-window checks

| Check | Result | Observed behavior |
| --- | --- | --- |
| DK-01, launch and first video | PASS | 629 samples in the 1680 × 980 window, including 299 observations during opening. Dock and control edges moved zero pixels across the complete cycle. The Play and Seek controls were disabled when empty and enabled once the generated file opened. |
| DK-02, narrow window and changing labels | PASS | At 1120 × 630, a 327-sample video switch changed H/W H.264 High to S/W H.264 High 4:4:4 Predictive. The button shortened the longest profile with an ellipsis. The menu and accessibility name exposed the full profile. Switching to 61:01 of audio-only media added 106 samples. The duration displayed as 1:01:01 and the decoder displayed **No video**. No edge moved in either run. |
| DK-03, touch and mouse | PASS | The touch dock measured 756 × 175 physical pixels (432 × 100 DIP). Its play target measured 44 × 44 DIP. Touching Close current source and reopening via the touch Open file button yielded 223 samples with zero edge movement. Device-class mouse movement restored the 432 × 64 DIP mouse dock. Hover and idle hide remained functional. |

## Reproduction and review

1. **Scope.** The issue covers UI-01 and UI-03 dock placement and preserves local PLAY-02 transport, decoder metadata and touch behavior. The [independent acceptance criteria](../../../tests/acceptance/UI-LOCAL-DOCK.md) were approved before implementation.
2. **Geometry and sources.** Launch the player normally with an empty window. Compare the native transport HWND and its eight native controls using window rectangles mapped to main-client coordinates. Select generated files in the normal file picker. The source set contains 30-second H.264 High and H.264 High 4:4:4 Predictive clips, plus 3661 seconds of silent 8 kHz mono PCM. Their hashes and bitstream properties are recorded in the [control log](controls.log).
3. **State and fallback.** Opening observations required the new generated filename and disabled transport. Test playback, pause, source close and reopen with the window geometry held fixed. Repeat in a narrower window, then repeat with Windows-injected touch. The complete run included 1,285 samples across four watches and 350 opening samples. Sampling found a maximum edge movement of zero pixels.
4. **UI work.** The production layout computes fixed control rectangles for each input modality. Reading/changing sources remains on the existing playback worker. The sampler ran outside the product process.
5. **Bounds.** The layout handles the existing fixed control set. In the tested viewport range, its mouse and touch docks each occupied 432 DIP of width with a 12 DIP bottom inset. The touch layout uses extra height for larger targets.
6. **Recovery and resources.** Closing and reopening, switching between generated codecs and opening audio-only media all ran through the normal GUI. The reviewer closed its own test instances. Existing user windows and media were outside the test.
7. **Test changes.** A new independently approved dock contract and an implementer regression test cover the issue. Existing protected contracts remain unchanged. The native regression exercised four widths, five DPI values, both modalities and nine source states, including metadata variations. The implementer also ran it against a frozen pre-fix layout.
8. **Limits.** Native rectangle sampling can resolve the measured states and sampled transitions. It does not trace every compositor frame or certify physical touchscreen performance. The long-profile screenshot intentionally shows ellipsis on the button. Open its details to read the full profile. Generated-window PNGs and raw receipts were retained in `%TEMP%\LightweightPlayerUiReview`.

Independent verdict **APPROVE for local preview**.
