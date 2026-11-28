# Local frame capture verification

The local Windows preview saved the full 160 × 96 video image while the playback view was zoomed to 2×. A separate FFmpeg decode and four interior corner patches gave a maximum channel error of **0** on the sRGB clip and **3** on the BT.709 limited-range clip. Both produced one 8-bit sRGB PNG and preserved the paused position. The probe sampled a patch from its own live video window before zooming. [Measurements, hashes and receipts](evidence.json)

This report covers the frame worker and the normal playback-engine API. Requirements are CAP-01, CAP-02, AC-08 and KB-014 through KB-017. The owning documents are [CAP-001](../../../tests/acceptance/CAP-001.md), [Product specification §10.1](../../../docs/PRODUCT_SPEC.md#101-capture-behavior) and [Keyboard shortcuts](../../../docs/KEYBOARD_SHORTCUTS.md).

| Gate | Status | Scope |
| --- | --- | --- |
| G0 | PASS | Pinned Windows Release toolchain compiled the exercised native targets with warnings as errors. |
| G1 | PASS | Native worker, disk and clipboard data-object regression. The Debug AddressSanitizer build passed five consecutive runs. |
| G2 | BLOCKED | The real-clipboard assertions require an isolated window station. Windows denied creation with error 5. |
| G3 | NOT_TESTED | Owner hardware and release sign-off remain open. |

| CAP-001 case | Exercised assertions | Status |
| --- | --- | --- |
| CAP-FILE | Production engine, pinned mpv, custom local destination, paused known source, clean full raster during zoom, four patch values, depth, unique filename and unchanged transport | PASS for these engine assertions |
| CAP-COPY | Read CF_DIBV5 from the actual OLE data object in memory. Checked all four synthetic pixels, top-down orientation, dimensions and sRGB color space | PASS for the data object |
| CAP-COPY | Publish to a real isolated clipboard, verify from a second process, and check the existing clipboard survives failure and file save | BLOCKED by Windows station creation permissions |
| CAP-ERROR | Preoccupied candidate retained its bytes. Missing destination and rejected engine response produced no saved output. Subsequent valid saves succeeded | PASS at worker layer |
| CAP-BOUND | Held three reservations, rejected the fourth, canceled pending work and saved three later discrete requests | PASS at worker layer |
| CAP-TIME, CAP-INPUT, CAP-SUB | Key-down timing during motion, keyboard routing, repeat, text focus, default destination, and subtitle visibility belong to normal-window integration | NOT_TESTED in this probe |

## Implementation and self-review

1. **Content and destinations.** The engine asks mpv for its current video frame or its subtitle-inclusive frame. A distinct local named pipe ending in `.png` carries each result. The worker checks the writer PID and the command reply. Save publishes one file to the requested local directory. Copy constructs an sRGB CF_DIBV5 data object entirely in memory.
2. **Coverage.** Both source fixtures used FFV1. One used full-range RGB with sRGB transfer and BT.709 primaries. The other used limited-range YUV420 with independently checked BT.709 tags. The oracle decoded YUV with the BT.709 matrix, applied an ideal-black BT.1886 EOTF, then encoded sRGB using its piecewise OETF. High-depth sources, HDR, camera capture, non-BT.709 primaries and all other approved SDR power-law transfers have no color proof from this run.
3. **Color and fallback.** Native mpv software screenshots read the current presented frame on demand, including an on-demand download for a hardware frame when supported. The worker preserves already-sRGB RGB values and explicitly converts supported power-law SDR to sRGB. It strips image metadata and writes a standard sRGB tag. Main playback settings stay independent. The pre-fix implementation missed the independent sRGB and BT.1886 references by up to 8 and 13 levels respectively. The source color policy uses the effective video parameters reported by the engine. Untagged footage may inherit inferred parameters.
4. **Responsiveness.** The UI queues requests. A dedicated worker receives and converts image data, writes files and interacts with OLE. Ordinary playback performs no capture readback. This test makes no latency or power claim.
5. **Bounds.** One reader works while at most two additional requests wait. The source limit is 9,437,184 pixels, including 4096 × 2304. The compressed-frame input limit is 38,797,312 bytes. The worker processes power-law conversion in strips of at most 32 rows and checks cancellation between strips. WIC and mpv also allocate their own buffers. Peak process memory remains unmeasured.
6. **Lifetime and recovery.** Source changes, seeks, frame steps, decoder preference changes and teardown cancel outstanding work. A source generation accompanies each feedback message. Each save uses a newly created file on the destination volume, flushes complete bytes and renames without replacement. The worker avoids publishing until the clipboard image is ready. A failed initial OLE publication performs no explicit restoration. After publication, a failed flush attempts restoration only while OLE reports that this process still owns the clipboard. Recovery under an actual clipboard-manager race remains unverified.
7. **Test changes.** Added native regression coverage for the bounded pipe, metadata cleanup, file publication, image conversion, and isolated clipboard. The protected CAP-001 acceptance document was retained.
8. **Review limits.** The color comparison deliberately uses stable source patches. Selecting the exact frame while media advances requires an independent moving frame-ID oracle. Windows returned access denied before the clipboard test could touch a clipboard. The application gates capture on SDR transfer, BT.709/sRGB primaries, a square-pixel unrotated raster and its size bound.

## Repeat the native checks

```powershell
cmake --build <configured-Windows-build> --target test_player_capture
ctest --test-dir <configured-Windows-build> -R player_frame -V
ctest --test-dir <configured-Windows-ASan-build> -R '^player_frame_capture$' --repeat until-fail:5 --output-on-failure
```

The explicit clipboard case exits with code 77 when it cannot verify a private noninteractive window station. Raw generated PNGs, the independent decode and the presentation probe remain in the private run identified in the JSON. No private footage participated in these tests. Independent and owner approvals are pending.
