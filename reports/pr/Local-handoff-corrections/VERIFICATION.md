# Review and corrections to the local preview

The owner requested corrections to the 27 November work handoff and verification of the preview used by the project shortcut. Work is confined to the `fixes/` source tree. The independent reviewer approved [the acceptance criteria](../../../tests/acceptance/LOCAL-HANDOFF-CORRECTIONS.md) before production edits.

## Work record

| Area | Change and verification scope |
|---|---|
| Private source | Removed source-specific classifications and results from the handoff, decoder report, decision record and decoder comment. Retained the general decoder preference and the outstanding hardware and power gates. No media was opened for this correction. |
| Previous gate labels | Corrected historical G0 and G1 labels where the implementer's reports listed pending checks or draft observations as a gate pass. The historical build identities and individual test outcomes remain available. |
| Installer | Two overlapping ordinary installs left the older implementation's shortcut pointing to a missing launcher. The corrected installer serializes activation and retention for the Windows account. All six overlap checks, eight existing installation checks and five retention checks passed in disposable installations. [Installer evidence](installer.json) |
| Inspector | Generated SDR, PQ and HLG media took the normal engine-to-inspector path. The panel now shows source tags, the renderer target, requested audio mode and observed formats. The generated 5.1 fixture verified the reported PCM fields. Physical display output and device access mode remain unknown. [Signal and audio evidence](signals.json) |
| Scrubbing and hints | The final UI uses the shared palette and Windows animation preference, with one scheduled wake during the static hold. The Windows observer checked rail geometry, the released playhead, the visible hint and its dismissal using mouse and injected touch. [Input evidence](scrub.json) |
| Static analysis | Analysis of the cumulative native changes identified padding in the playback state and window state. Grouping existing scalar fields cleared the findings and preserved their defaults. The final binary and its corresponding disposable-settings observer were staged again after those corrections. |

The decoder policy and historical report edits can be checked separately. [Privacy review](privacy.json) · [Superseded handoff](../../../WORK_DONE_FOR_CODEX.md)

## Native checks on the final build

The installed player is `D5EDA9E1113C761D2121B8FF6E844F2736C6E1D89E0CE7C7E28D1BB8A8886DF5`. Release and Debug with AddressSanitizer each passed 31 CTest cases and the two additional native panel checks. The clipboard case was skipped in both configurations because it requires an isolated Windows clipboard session. The formatter passed for 35 changed files. The analyzer checked 22 translation units across 34 distinct compiler configurations and reported zero diagnostics on the corrected sources. [Exact tool, source, binary and log identities](native.json)

All 25 additional generated-media regression groups passed on the final candidate. The 14 frame-range groups included 100 A/B cycles and the end-of-file menu case. The six repeat groups plus source integrity included two audio-only wraps on the default output and a successful reopen after a forced timeout. Playlist panel and navigation checks passed. Folder navigation completed 100 switches and retired the old playback processes. The audio result applies to this session on the XPS. The earlier intermittent endpoint failure remains in the project history. [Regression evidence](regressions.json)

| Gate | Result | Scope |
|---|---|---|
| G0 | PASS | Changed native sources, formatter, analyzer, and native tests for this local candidate. |
| G1 | BLOCKED | The independent reviewer approved the six local correction cases. The external renderer's D3D11 debug-layer and DXGI shutdown evidence and a disposable Windows clipboard session are outstanding. [Independent review](REVIEW.md) |
| G2 | NOT_TESTED | Full milestone and owner hardware acceptance. |
| G3 | BLOCKED | Private distribution still needs release qualification and owner approval. |

## Local installation

The corrected installer updated the existing project shortcut. Windows Shell launched that shortcut into an empty player window, the running executable matched the verified build, and closing the window returned exit code zero. The previous `C67F88AC` pair remains installed for rollback. Before routine pruning, the older launcher's exact bytes were also saved in the private verification directory. All three versions use the same pinned runtime. [Installation, rollback and launch receipt](report.json)

## Reproducing the focused checks

Use the pinned toolchain with the existing Build-Phase0 script, once for Release and once for Debug with AddressSanitizer. Run the normal installer concurrency test with three distinct launcher builds, the pinned runtime and a disposable installation root. The fine-scrub test uses generated media, the matching staged settings observer, the pinned FFmpeg tools and an unlocked desktop. Run foreground suites one at a time. [Build script](../../../scripts/Build-Phase0.ps1) · [Concurrent installer test](../../../tests/native/Test-LocalPlayerInstallConcurrent.ps1) · [Mouse and touch test](../../../tests/native/Test-LocalFineScrub.ps1)

## Scope and self-review

1. The correction covers REL-01, META-01, COL-01/02, AUD-01, PRIV-01 and the existing UI interaction requirements. Decoder policy and audio-stall recovery are separate from the new reporting labels.
2. The test contract distinguishes Windows-injected touch from physical touch. HDR scanout, receiver negotiation and sustained audible recovery require device-specific evidence.
3. Absent renderer or device evidence stays unknown. Windows supplies the high-contrast palette. When Windows animation preferences cannot be read the hint appears without a fade.
4. Signal reporting uses existing asynchronous engine state. The installer runs separately from playback. The hint repaints on transitions and schedules its hold deadline.
5. The work adds no media queue, background networking or retained media. Installer synchronization covers activation and retention in one transaction.
6. Regression checks use isolated installations, synthetic sources and disposable player settings. Runtime and shortcut identities are checked separately.
7. New corrective criteria precede implementation. Changes to implementer tests are recorded against their original expectations and the independent criteria.
8. A passing local correction does not establish overall release readiness. License approval, physical device checks and clean-recipient testing retain their existing project gates.
