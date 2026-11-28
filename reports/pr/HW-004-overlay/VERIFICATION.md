# Static overlays inside the video window

HW-004 compares two ways of drawing controls over a moving SDR video. The first writes a fixed patch to each video buffer. The second attaches an independently drawn surface above the video visual and commits the scene once. `Test-VplDecode.ps1 -CompareStaticOverlay` exercises hidden and visible states on both routes. This diagnostic covers portions of DEC-04, COL-01 and PWR-02. The product title bar, close button and decoder button remain M2 work. [Runbook](../../../docs/OWNER_RUNBOOK.md#hardware-probes) · [Independent acceptance criteria](../../../tests/acceptance/HW-004-OVERLAY.md) · [Verification report](VERIFICATION_REPORT.json)

| Check | Status | Evidence |
|---|---|---|
| Release build and Debug AddressSanitizer build | PASS | Six CTest cases passed in each configuration. |
| Formatting and native static analysis | PASS | The changed native sources passed the pinned formatter. Header-inclusive analysis passed for the presenter translation unit. |
| Overlay routing and pixel verdicts | PASS | Generated cases exercise valid routes, incomplete and contradictory measurements, wrong patch location, leakage, damage outside the patch and source identity. [Control log](controls.log) |
| Existing VRR receipt checks | PASS | All 61 deterministic outcomes passed after the change to shared submission checks. |
| Five-minute receipt stress test | PASS | All 7,373 generated cases received the expected verdict across 22 input variations and eight route/capture combinations. Seed 304031. |
| Owner acceptance of physical observations | BLOCKED | The local evidence package contains the source, build, output, window observations and limitations for owner review. |
| Overlay energy comparison | NOT_TESTED | The hardware exercise ran on AC. |

## Self-review

1. The ordinary synchronized presenter supplies the reference. Both experimental routes require the same verified generated input, timestamps, geometry, conversion, output and synchronization. Every condition records its own negotiated swap chain and visual arrangement.
2. Window capture observes client pixels at the declared sites. DXGI media statistics describe the mode reported when sampled and may repeat a prior present. Physical scanout, energy and full product behavior need separate evidence.
3. A failed scene setup, draw, submission or independent pixel check has an explicit outcome. A mismatched baseline or missing observation blocks the affected comparison. Each route retains its own result.
4. The opt-in diagnostic runs in a bounded child process. The existing message-aware presentation wait handles close and minimize. Window capture runs in a separate process for its own observation, outside the ordinary submission measurements.
5. The overlay procedure accepts the generated 384×64, 16-frame controls. Each validation frame adds six RGB sites to the existing 26. The static surface covers one quarter of the video width and one half of its height.
6. The native presenter owns its swap chain, surfaces, scene and views through COM smart pointers. Validation copies and maps are counted separately. Child process timeouts and unique private run directories bound partial runs.
7. The independent reviewer supplied the add-only overlay contract before implementation. The established SDR oracle still runs. Added coverage includes route receipts, pixel mutations and verdict handling.
8. Application draw counts, accepted submissions and observed pixels answer different questions. Power, driver-internal copies, hardware plane promotion and panel scanout each require evidence at their own observation point.

G0 remains open on the existing vendor warning disposition. G1 also requires the graphics debug layer, shutdown live-object reporting and remaining applicable parser coverage. G2 awaits the rest of the hardware evidence and owner milestone approval. G3 has not run.
