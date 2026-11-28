# Windows local review controls

The installed preview covers INPUT-001, INPUT-002, ENG-002, MEDIA-001, CAP-001, LOCAL-001, MEDIA-002 and the offline portion of REL-UPDATE-001. The final Release passed 23 Windows interface checks on generated media. Its installed launcher and stock runtime matched the tested SHA-256 digests. The private-sharing package and formal milestone approvals follow their own evidence requirements. [Owner decision](../../../docs/DECISIONS.md) · [Milestone scope](../../../docs/ROADMAP.md) · [Build and test receipts](report.json)

| Gate | Status | Evidence |
| --- | --- | --- |
| G0 | PASS | Pinned Release and Debug/AddressSanitizer builds, L1 CTest, formatting and clang-tidy on the changed player sources. See the machine-readable receipt for runner and binary digests. |
| G1 | BLOCKED | The ordinary GUI was exercised with generated video. End-to-end clipboard testing needs an isolated Windows clipboard. The external renderer's D3D debug-layer output and shutdown live-object report are also outstanding. |
| G2 | NOT_TESTED | Formal target-hardware and owner milestone acceptance remains open. |
| G3 | BLOCKED | Requires the approved distribution package, source/notices review, clean recipient run and owner sign-off. |

| Area | Evidence |
| --- | --- |
| Command routing and transport | A shared registry resolves exact modifier combinations and availability. The default Player and Editor presets, replacement bindings, conflict rejection, frame stepping, seek, speed ladder and J/K/L are exercised at their respective layers. The final Release passed all 13 ordinary close regressions using fresh generated fixtures. [Transport acceptance](../../../tests/acceptance/LOCAL-COMMAND-TRANSPORT.md) · [Interactive observations](../Local-review-GUI/report.json) · [Close criteria](../../../tests/acceptance/UI-LOCAL-CLOSE.md) |
| Framing and subtitles | The Windows observer measures a marker on the actual video surface. Captured glyphs and a timed SRT distinguish subtitle visibility, track selection, delay, font, scaling and restore. Two 80-second embedded cues remained available at 30 and 74 seconds after seeking and changing tracks, including after reopening the file. [Framing and subtitle acceptance](../../../tests/acceptance/LOCAL-SUBTITLE-FRAMING.md) · [Matroska verification](../Local-matroska-cue/VERIFICATION.md) |
| Shortcut editor | Search by action, stable command ID or binding. Edit, clear or restore the selected binding. Preset switches, editor saves and explicit JSON imports use the same profile validator. The previous profile stays active on error. [Preset criteria](../../../tests/acceptance/LOCAL-SHORTCUT-PRESETS.md) · [Editor criteria](../../../tests/acceptance/LOCAL-SHORTCUT-EDITOR.md) |
| Still capture | Source-sized PNGs and a Windows bitmap data object were tested separately. SDR limits, primary/transfer handling, cancellation and exact-frame coverage are recorded per case. [Capture verification](../Local-frame-capture/VERIFICATION.md) |
| Codec servicing | Settings shows the installed verification result separately from the supported version. Approved local files can repair the component. Rechecks, two-process overlap, interrupted activation, retry and restoration from a retained launcher were exercised. [Codec verification](../Local-codec-install/VERIFICATION.md) |

## Self-review

1. The preview delivers local command routing, transport, framing, subtitle controls, configurable shortcuts, frame capture and offline component status/repair. The independent contracts above define the scope.
2. Full HDR capture, end-to-end clipboard publication, physical touch/IME and screen-reader sign-off, final GPU/power validation and two-version codec servicing need additional environments or evidence.
3. J backs down through forward shuttle speeds, then uses a one-second backward seek with a once-per-source notice when reverse playback is unavailable. Unsupported captures report the reason. Codec status and the H/W–S/W badge describe observed results.
4. Commands enqueue work for the engine. Captures, codec hashing/repair and profile import/persistence run on workers. Standard Windows modal file, font and shortcut dialogs retain their own input handling.
5. The playback queue has 64 slots. Superseded seeks coalesce across independent commands. Captures allow one active and two waiting requests. Profiles are bounded to 64 KiB, 256 override records and eight bindings per command.
6. Source replacement starts a fresh engine generation. Closing or seeking cancels pending captures. Profile updates write a unique file, flush it and atomically replace the saved profile. Failed imports preserve the effective mapping.
7. The added contracts were independently approved before implementation. The existing protected contracts were retained. Tests use generated local media and private output directories.
8. The stock backend's reported time can be a pending seek target or an audio clock. Frame-exact A/B and I/O markers require a presentation timestamp contract. Moving-frame capture timing, long-spanning subtitle cues, keyboard layouts, display fidelity and OS clipboard interoperability each need their own evidence.

## Reproduction

On Debug/AddressSanitizer the first GUI run passed 19 of 21 cases. The observer declined to send keys in two codec cases when it could not establish foreground ownership. Both passed on an identity-checked repeat with the same Debug binary and a loaded sanitizer runtime. The launcher exited normally. The five-minute parser run also completed 3,903,264 generated mutations. [Receipts for both runs](report.json)

Use the pinned compiler and stock runtime described in the project README. Build Release using `scripts/Build-Phase0.ps1`, then Debug with `-AddressSanitizer`. Run `tests/native/Test-LocalPlayerReview.ps1` on a staged executable with generated fixtures and a private output directory. The parser mutation test is the `fuzz_player_shortcuts` target in the ASan build. It uses a fixed seed for five minutes. The component and capture reports include their focused test commands. [Interactive runner and options](../Local-review-GUI/VERIFICATION.md)
