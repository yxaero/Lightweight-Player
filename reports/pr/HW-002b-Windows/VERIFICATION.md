# Windows decoder output

HW-002b tests a decoder already installed on the Windows machine. A generated-file runner exercises Media Foundation Source Reader separately from hardware transform discovery. The report records whether the requested output completed, how the samples were stored, whether their pixels and timestamps matched the source, and which decoder identity was available. This covers diagnostic portions of DEC-01, DEC-02 and DEC-05. [Runbook](../../../docs/OWNER_RUNBOOK.md#hardware-probes) · [Output acceptance](../../../tests/acceptance/HW-002b-WINDOWS-OUTPUT.md) · [MP4 timing acceptance](../../../tests/acceptance/HW-002b-EDIT-TIMING.md) · [Machine-readable evidence](VERIFICATION_REPORT.json)

| Gate | Status | Evidence |
|---|---|---|
| G0 | BLOCKED | The project-owned targets use warnings as errors. The previous clean build recorded five compiler warnings in the pinned Intel dispatcher. Its disposition remains open. |
| G1 | BLOCKED | Release and AddressSanitizer runs cover the generated decoder paths. Project-wide graphics debug-layer and live-object evidence remain outstanding. |
| G2 | BLOCKED | Owner review, the remaining real-input and hardware coverage, and matched power evidence remain open. |
| G3 | NOT_TESTED | Release qualification belongs to a later milestone. |

## Self-review

1. The optional OS decoder test covers all five generated inputs. It tries NV12 for 8-bit 4:2:0, P010 for 10-bit 4:2:0 and Y210/Y216 for 10-bit 4:2:2. Additional attempts check what happens if the output has fewer chroma samples or fewer bits per component.
2. The independent oracle checks every frame, original movie time and sample backing. Real footage, actual GPU decoding through the reader, visible presentation, audio synchronization and energy remain separate investigations.
3. Each attempt requests one output subtype. A failed negotiation or a decoder changing to a different format produces a separate diagnostic. A missing decoder class identifier blocks named attribution. Module and category observations remain available.
4. The synchronous reader runs in a dedicated, time-limited diagnostic process. The harness uses local generated files and opens no playback windows.
5. Native output is bounded to 384×64, 16 frames, 128 reads and a bounded transform chain. The fixture runner restricts file size and verifies all source identities before decoding. The plane validator excludes row padding and checks component precision.
6. Sources are held read-only during the comparison. COM objects, Media Foundation lifetime, buffers and child processes have scoped cleanup. Partial and end-of-stream observations remain distinguishable. Validation locks and copies are reported.
7. Independent reviewers authored the add-only acceptance contracts. The original MF discovery tests and ordinary discovery entry point remain available. The generated cases cover changed media type, wrong clock, changed pixels, incomplete output, unproven backing and incomplete identity.
8. A CPU-accessible sample, a decoder DLL on disk or a registered transform alone cannot establish hardware decoding. MP4 track time and the edited movie timeline can differ. The original movie-clock verdict is retained alongside the separate timing diagnostic.

The local owner packet identifies the build, environment, inputs and machine receipts. The generic test log records reproducible checks. [Control log](controls.log)

From the project root, use a private output directory outside the repository to reproduce the generated controls on Windows PowerShell. The receipt stress test and MP4 parser stress test each run for five minutes.

```powershell
.\tests\native\Test-MfReaderOutput.ps1 -PrivateDirectory $private -StressSeconds 300 -Seed 260216
.\tests\native\Test-MfEditTiming.ps1 -PrivateDirectory $private
.\tests\native\Test-MfEditParserStress.ps1 -PrivateDirectory $private -DurationSeconds 300 -Seed 260421
```
