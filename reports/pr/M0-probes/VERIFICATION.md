# Phase 0 diagnostic verification

The probes cover DXGI/D3D11 capability queries, hardware MFT discovery, strict oneVPL decoding, stock engine observation, one native SDR video processor and battery measurement preparation. The requirements in scope are DEC-01, DEC-02, DEC-04, COL-01 and the PWR-02 benchmark prerequisite. See the [machine-readable record](VERIFICATION_REPORT.json), [control log](controls.log) and [owner commands](../../../docs/OWNER_RUNBOOK.md#hardware-probes). The source tree has no Git commit identity. Binary and dependency SHA-256 values identify the builds.

| Gate | Status | Evidence or remaining condition |
|---|---|---|
| G0 | BLOCKED | Both configurations passed CTest. Project sources passed warning-as-error compilation, clang-format and clang-tidy. A clean build of the pinned Intel dispatcher emitted upstream warnings. The whole-build warning policy awaits independent disposition. |
| G1 | BLOCKED | The AddressSanitizer synthetic decode and negative checks passed. The runner lacks the D3D11 debug layer for debug diagnostics and live-object evidence. Parser fuzz coverage remains open. |
| G2 | BLOCKED | Remaining real-input coverage, comparative rendering, physical measurements and owner acceptance are open. |
| G3 | NOT_TESTED | Release verification and owner release approval remain pending. |

| Test | Layer | Status | Scope |
|---|---|---|---|
| Native core | L1 | PASS | The core parser and HRESULT checks passed in Release and Debug ASan. |
| CLI help and input rejection | L2 | PASS | Five Windows subprocess cases passed in both configurations. |
| Synthetic fixture identity and content | L2 | PASS | Five newly produced color-tagged fixtures were independently decoded. All 80 marker indices/checksums and the expected GOP types passed. |
| Direct decode failure controls | L2 / device-backed where applicable | PASS | Absent adapter, no frames, incomplete prefix and absent packet index were rejected. Altered hash, removed tail hash and shifted timestamp were detected separately in Release and ASan. |
| SDR oracle rejection | L2 | PASS | The independent checker rejected frame duplication, incorrect range and loss of the 4:2:2 row pattern on synthetic validation data. |
| Keyframe interval decisions and native submission controls | L2 / device-backed synthetic | PASS | Eight independent boundary and preflight cases and five release-binary cases passed. An incorrect frame expectation stopped further submissions. |
| Stock mode classifier | L2 | PASS | Three controlled log cases distinguished progression, a conflicting mode transition and zero frames. |
| Battery arithmetic and input validation | L2 | PASS | Six generated analysis cases covered a 250 mWh loss in 300 seconds, insufficient repeats, relative units, AC, saver transitions, stale capacity and inconsistent endpoints. |
| Query, decode, interop and stock observations | L3 | BLOCKED for owner acceptance | The owner retains the per-path machine, build and log records. The open acceptance gate includes additional real inputs and a second physical GPU. |
| Battery comparison | L4 | NOT_TESTED for published acceptance | The procedure includes matched idle, software and QSV copy-back trials. An owner-controlled measurement window and review determine the eligible physical evidence. |

## Self-review

1. The probes implement the Phase 0 query, synchronization, reference comparison and SDR submission paths. The battery harness measures remaining system-battery energy in mWh. Each capability has its own result.
2. The alternate renderer, HDR, compositor mode, cross-machine matrix and complete matched power matrix remain open.
3. The oneVPL probe requires a hardware D3D11 session and verifies every returned resource. A corruption flag fails the full source. The optional keyframe interval retains all preroll and records its own verdict. Stock observations include explicit software/copy modes, transitions and unobservable transfer counts.
4. Each tool is a bounded diagnostic process. The SDR presenter uses the immediate D3D11 context and a message-aware pacing wait. Its synchronous decode, GPU validation and window operations are confined to this diagnostic.
5. The decoder caps access units at 8 MiB, frames at 10,000, dimensions at 8,192, the suggested pool at 96 and the conservative estimated plane allocation at 2 GiB. The capability probe caps aggregate query work. The ordinary presenter uses a two-buffer swap chain and one synchronized input frame at a time.
6. Release uses RAII for sessions, views, surfaces and COM objects. Script wrappers hold sources read-only, use unique private run directories, release files and bound child process lifetimes. API failures, cancellations and occlusion do not count as accepted submissions. Validation copies belong to separate runs.
7. An independent reviewer authored the acceptance cases and observers under `tests/acceptance`. The refreshed synthetic fixture adds flat marker interiors and explicitly tagged bitstreams for the approved RGB oracle. Existing private fixtures and observations retain their original identities.
8. The main interpretation risks are treating a requested mode as active, generalizing a synthetic result to real footage, equating submission with scanout and ranking energy measurements beyond the battery gauge's precision. Reports preserve those boundaries.

The independent reviewer approved the packaged diagnostic tooling and its scoped verification record on 26 November 2026. The review covered the 13 interval controls and 14 independent battery analysis and playback controls, the SDR oracle, hardware enumeration observers and the meter's rejection of unknown charge and unavailable full capacity. Owner media stayed private. Owner acceptance and the architecture decision remain open.
