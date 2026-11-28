# Test plan — independent acceptance design
**Status:** planned; no executable tests or results included. SELF_CHECK_METHODOLOGY owns gates, roles and statuses. PRODUCT_SPEC owns AC-01…18 and TRIM-AC-01…13. KEYBOARD_SHORTCUTS owns KB-001…048. TRACEABILITY maps requirements to planned tests and required layers. Tests are protected and authored/approved independently before implementation.

## 1. Layer and runner plan
| Layer | Environment | Proof |
|---|---|---|
| L1 | portable C++ core, Windows/Linux CI, fake clock/engine/file interfaces | deterministic policy math, parser, state, range, keybinding, ordering, migration; no GPU claims |
| L2 | configured Windows CI/local interactive session, WARP, SW decode | real window messages, UIA automation, capture, presentation logic, export, lifecycle, local protocol server. WARP never proves hardware/overlay/power. |
| L3 | owner XPS 13 and 3090, real driver, physical outputs and real clips | actual decoder, surface import, color/HDR/audio/transfer, target input; no power inference |
| L4 | owner XPS matched energy runs | performance/power with measured uncertainty and comparison |
| L5 | owner human UX/accessibility | interaction, usability, Narrator, screen/touch/appearance; not objective colorimetry |

Tests needing interactive desktop, IME or layout installed are BLOCKED/SKIPPED on nonconfigured runner. Missing target GPU cannot be turned into PASS. CI cannot prove NPU, real HDR, MPO or battery. Protected acceptance test changes need explicit review and owner approval if requirements change. No test-only bypass of production logic.

## 2. Fixture and oracle matrix
- Synthetic CFR/VFR frame-index block sequence (independent oracle validates expected presentation order, boundary PTS/duration; checksum not sufficient alone), XAVC-like H.264 4:2:2 Long GOP and All-Intra and HEVC 4:2:2, conventional 4:2:0 AVC/HEVC, AV1/VP9, high bitrate/interlace; record generator/encoder build, options, hashes and expected metadata. Distinguish synthetic from actual camera clips. Use independent decoded reference and calibrated comparison tolerance; for lossless remux compare decoded frames/audio, not whole-file byte hash.
- Synthetic alternating vertical chroma rows (4:2:2 vs accidental 4:2:0), known limited/full BT.601/709/2020 matrices, gray ramps, HDR PQ/HLG, conflicting/missing metadata. Independent reference transform with known transfer/matrix/rounding; compare pre-display processing and physical output separately. Tolerances justified and frozen before code; no blind exact RGB hash after color conversion. Screen appearance by eye is not objective color proof.
- Timestamped A/V flash/tone clip; sync test with calibrated measurement uncertainty; inspect endpoint format, resampling/mixing, pitch and speed; bit-perfect needs independent digital capture or equivalent at unity/1×.
- Unicode and malformed subtitles/ASS/PGS/font cases; XML with malformed/DTD/deep/oversize metadata; proxy matching/mismatch, timecode and capture-rate edge cases; config v1 migration; natural sort, duplicate paths and unknown command IDs.
- Controlled local HTTP range/HLS/DASH/RTSP servers, timeout/redirect/malformed manifest/TLS errors, live/DVR/no-seek, cancellation, connection cap, credential redaction; test no-network local mode externally.
- Trim fixtures: All-Intra, closed and open GOP, leading pictures, B-frame dependencies across exclusive end, nonzero/negative PTS/DTS, VFR, PCM/AAC, multiple tracks/timecode/rotation/color tags. Decode output fully, compare actual presented frames and audio, verify remux packet dependencies, metadata diff and source unchanged. Test Exact only for supported consumers; QuickTime needs available macOS, Resolve/Catalyst owner environment. Missing apps SKIPPED, no compatibility claim.
- Robustness: zero length/truncated/bit-flipped/media resolution change, invalid input, repeated 100 open/close/switch, 2h playback, canceled capture/export, disk full, sleep/wake, device lost and monitor/endpoint change. Fuzz parser/manifest/URL/config/box parser with ASan; D3D debug layer + live-object report, handle/memory deltas with tolerance agreed before run.
- Real Sony sample manifest kept privately, sanitized metadata and proof only. Synthetic sample generation instructions in SELF_CHECK_METHODOLOGY §6; use binary-safe FFmpeg pipeline.

## 3. Additional gate tests (planned IDs)
| ID | Layer | Pass condition |
|---|---|---|
| [CAM-AC-01](../tests/acceptance/CAM-AC-01.md) | L2/L3 | Open the chosen local camera, verify a changing live picture on a real device, handle loss of access and release it on close or source change. |
| HW-AC-00 | L3 | Actual clip classified by bitstream/profile/metadata; ambiguous subtype remains unknown |
| HW-AC-01 | L3 | Adapter/runtime GUID/format enumeration and output negotiation logged, no claims from query alone |
| HW-AC-02 | L3 | Strict VPL/QSV/D3D11/MF probe proves actual hardware decode or returns explicit failure; independent frame oracle; unsupported profile never silently SW. A separate [Windows decoder output test](../tests/acceptance/HW-002b-WINDOWS-OUTPUT.md) checks installed decoding, source fidelity and timestamps. |
| HW-AC-03 | L3 | Native surface import/render correctness, actual CPU readback/upload counters zero over measured steady interval excluding counted user jobs |
| HW-AC-04 | L3 | Real AVC Long GOP, AVC All-Intra, HEVC separately evaluated; 3090 expected SW and 4:2:0 positive control |
| HW-AC-05 | L3/L4 | Compare hidden and visible overlays on the video buffer and a separate visual. Verify both video pixels and composed-window pixels, then record the observed presentation mode. [Phase 0 acceptance criteria](../tests/acceptance/HW-004-OVERLAY.md) |
| PERF-AC-00 | L4 | Matched Windows Media Player/PotPlayer/mpv/SW baseline with ≥3 runs per supported case; incomparable explicitly reported |
| [PERF-AC-00-PLAYBACK](../tests/acceptance/PERF-AC-00-PLAYBACK.md) | L3 | Identify the installed stock player and verify ordered visual markers on its playback surface. Record the observed decoder and energy evidence separately. |
| [PERF-AC-00-POLL](../tests/acceptance/PERF-AC-00-POLL.md) | L2 and target Windows | Compare settings and battery pack readings, per-poll command launches and elapsed time on AC. |
| [PERF-AC-00-VRR](../tests/acceptance/PERF-AC-00-VRR.md) | L2/L3 | Compare source-paced synchronized and VRR-compatible submissions on the same output. Attribute panel support, actual scanout and any benefit separately. |
| [PERF-AC-00-LOG-ANALYSIS](../tests/acceptance/PERF-AC-00-LOG-ANALYSIS.md) | L2 | Validate mode, progression, timing and output from one pass over closed mpv logs. |
| PERF-AC-01 | L4 | Cold launch, first frame, CPU, memory, cadence/drops, power at matching fidelity; report against proposed targets |
| SONY-AC-01 | L1/L3 | Bounded XML parser and actual camera metadata provenance; no automatic LUT or override of coded signal |
| SONY-AC-02 | L1/L3 | Correct proxy identity/timeline association, mismatch falls back, proxy excluded from navigation, accurate captures use original |
| SONY-AC-03 | L1/L3 | Capture-time speed ratio only for trusted conformed metadata; unsupported/unknown explained |
| PRIV-AC-01 | L2/L3 | Offline normal release playback, external network monitoring including dependencies; no implicit AI/mic/network |
| SEC-AC-01 | L1/L2 | Hardened parsing, safe URL/path and bounded resource usage, no credentials in sanitized exports |
| SEC-AC-02 | L2 | Test pipe restricted developer mode; release endpoint absent/inactive; unauthorized requests rejected |
| SEC-AC-03 | L2 | Read-only source, collision/cancel/temp cleanup, source integrity, safe config migration |
| REL-AC-01 | L2/L3 | Clean install/uninstall, reproducible build/dependency lock, notices/SBOM and license decision reviewed |
| REL-AC-02 | L2/L3 | D3D debug/live objects, ASan, long-run/resource lifecycle and device loss, no unexplained growth |
| [REL-AC-03](../tests/acceptance/REL-AC-03.md) | L2/L3 | User-initiated codec update, activation on next launch, recovery, restore and offline local playback. |
| UX-AC-01 | L5 | Owner human checklist incl DPI, keyboard-only, touchpad, appearance and screen reader, documented exceptions |
| [UX-AC-02](../tests/acceptance/UX-AC-02.md) | L2/L3/L5 | The in-canvas decoder button follows the selected video codec and active mode through switching and fallback. Keyboard and screen-reader users can inspect it and choose a decode preference. |
| AI-AC-01 | L3/L4 | Actual provider/device/model, timestamps/cancellation, offline and opt-in, latency, accuracy and incremental power measured |
| AI-AC-02 | L2/L3 | Cache keyed by source/audio/model/language; no private live cache, export/delete, stale results ignored |

IDs are new proposals, to be approved by reviewer. A PASS on failure-handling is not a capability success; hardware support requires positive actual decode+render proof.

## 4. Automation and evidence
Use same Command Registry in UI, test channel and automation; developer-only pipe, bounded request and snapshot schema, frame readback only in tests. Real Windows input via SendInput/UIA and interactive session. For every acceptance test record: ID, requirement, prerequisite, fixture ID/hash, machine/layer, exact build, expected condition and measured result, PASS/FAIL/NOT_TESTED/SKIPPED/BLOCKED, log or reason. No threshold changed without reviewer sign-off. Use `templates/VERIFICATION.md`, `templates/VERIFICATION_REPORT.json`, `templates/HARDWARE_REPORT.json`. Evidence must link commit and machine. Test verdict independent of developer, owner for L3–L5.

## 5. Gates and regression
G0 commit; G1 PR; G2 M0–M5 as applicable; G3 release. Review independent acceptance tests before each issue; compare reports to previous version; deliberate mutation tests on throwaway branch. No production branches altered for mutation testing. All tests begin NOT_TESTED; traceability updated only with actual evidence. For each release gate list required tests, explicit exceptions and scope, do not aggregate partial PASS into full PASS. See SELF_CHECK_METHODOLOGY §4, §7.
