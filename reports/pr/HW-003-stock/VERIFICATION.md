# Stock FFmpeg decode comparison

HW-003 adds a Windows diagnostic for comparing the pinned FFmpeg software, D3D11 and QSV paths. It contributes evidence to DEC-01, DEC-02 and DEC-05. The independent reviewer approved the scoped diagnostic and its classifier on synthetic input. The machine and per-source records remain with the owner. [Acceptance criteria](../../../tests/acceptance/HW-003.md) · [Machine-readable verification](VERIFICATION_REPORT.json) · [Control log](controls.log)

| Gate | Status | Evidence or remaining condition |
|---|---|---|
| G0 | BLOCKED | Both existing native configurations passed all six CTest cases. The whole-build warning policy for the pinned dispatcher remains open. |
| G1 | BLOCKED | The scoped classifier and reference controls passed. The native suite still needs graphics debug-layer evidence and parser fuzz coverage. |
| G2 | BLOCKED | Owner hardware sign-off, remaining representative sources, second GPU and matched power trials are pending. |
| G3 | NOT_TESTED | Release verification awaits the earlier gates. |

| Test | Layer | Status | Observation |
|---|---|---|---|
| HW-003-FFMPEG, stream selection | L2 | PASS | The independent reviewer selected video stream index 1 on a synthetic multi-stream input. The software and QSV download paths matched all 16 reference records. |
| HW-003-CLASSIFICATION, log interpretation | L2 | PASS | All 14 controls produced the expected verdict, including conflicting formats, memory types and devices, incomplete output, decoder errors, truncation and timeout. |
| HW-003-CLASSIFICATION, subprocess bounds | L2 | PASS | Nine independent child processes exercised ordinary completion, output at and above the cap, inactivity, slow output and stderr closure before exit. Every child exited. Timeout tests used shorter deadlines. |
| HW-003-CLASSIFICATION, altered reference | L2 with GPU | PASS | Five distinct field changes left 11 of 16 matching records on each of the three CPU-readable paths. Both native checks completed. |
| HW-003-CLASSIFICATION, wrong PCI identity | L2 with GPU | PASS | All five processes completed 16 frames. The four hardware verdicts failed the identity check. The software control passed. |
| Native regression | L1/L2 | PASS | All six existing CTest cases passed in Release and AddressSanitizer builds. |

## Self-review

1. The runner records the selected stream, decoder mapping, observed input format, device PCI pair, input/output frame counts and errors. QSV also requires consistent reports of video-memory surfaces.
2. Stock native output terminates at a wrapped-frame sink. Its per-frame pixels, device-internal copies, exact adapter LUID, physical display and energy require separate observations.
3. A hardware request that emits software frames fails. The private report retains the observed software format even when the native sink exits early.
4. All synchronous work runs in a diagnostic shell process. The command has no player UI, audio or render callback.
5. Input is limited to 8 GiB, each reference snapshot to 4 MiB and the reference to 10,000 frames. Each subprocess has one 180-second execution deadline and a one-second termination grace period. The runner keeps up to 4,194,304 stderr characters, records truncation and fails the row if output exceeds that limit.
6. The runner holds a read lock on the verified input and tool binaries, terminates a timed-out child, disposes handles and publishes the final report in a new private directory. Partial artifacts can be inspected there.
7. The protected contract is unchanged. A new regression command exercises the normal diagnostic with an altered copy of the reference and a deliberately incorrect device ID.
8. A PCI pair can identify several devices of the same model. FFmpeg verbose log wording also depends on the pinned build. Unknown or conflicting observations fail strict classification.

## Reproduction and review

Follow the [owner runbook](../../../docs/OWNER_RUNBOOK.md#hardware-probes) to generate the validated source and run `Test-StockFfmpeg.ps1`. For the two rejection controls, use a synthetic 16-frame 4:2:0 result on which all five modes passed.

~~~powershell
.\tests\native\Test-StockFfmpegControls.ps1 -BaselineJson $stockResult -ClipPath $sourcePath -BinDirectory $bin -PrivateDirectory $private
~~~

The dependency pins and engine decision are unchanged. Full hardware observations and matched-energy results have separate owner acceptance. [Phase 0 verification](../M0-probes/VERIFICATION.md)
