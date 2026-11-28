# Self-Check & Verification Methodology

**Project:** Lightweight Windows Media Player
**Document:** `SELF_CHECK_METHODOLOGY.md`
**Version:** 1.1 (consolidated proposed working method)
**Status:** Proposed working method
**Companions:** PRODUCT_SPEC.md v1.2, KEYBOARD_SHORTCUTS.md v1.3, ARCHITECTURE.md, TEST_PLAN.md, TRACEABILITY.md, PHASE_0.md, OWNER_RUNBOOK.md

This document defines how the app is verified while being built by a coding agent (Codex), reviewed by an independent agent (Claude), and accepted by the owner on the real hardware. It covers what each party checks, where each kind of test can run, what counts as evidence, and how to keep an agent from grading its own work.

---

## 1. Roles

| Role | Does | Never does |
|---|---|---|
| **Codex (implementer)** | Writes code, unit tests and test tooling; runs every check it can run; attaches evidence to each change | Marks hardware, power, IME, touch or accessibility results as passing without a report produced on the target machine; edits acceptance tests to make them pass |
| **Claude (independent reviewer)** | Writes acceptance tests from the spec before implementation; reviews each change against the spec and the evidence; audits test quality at milestones; compares hardware reports with claims | Writes the implementation it is reviewing |
| **Owner** | Runs hardware, power and real-clip tests on the XPS 13; runs the human UX check; makes product calls and final sign-off | Accepts a claim without a log or report behind it |

The rule behind the split: **the author of the code is never the only author of the tests that judge it.**

---

## 2. Core rules

1. **Evidence over claims.** Every "works", "passes" or "verified" in a PR, report or chat must point to a log, a test report or a hardware report. A statement without evidence is treated as `NOT_TESTED`.
2. **Fixed status vocabulary.** Every test and requirement uses exactly one of:

   | Status | Meaning |
   |---|---|
   | `PASS` | Ran on the stated machine/build and met the stated condition |
   | `FAIL` | Ran and did not meet the condition |
   | `NOT_TESTED` | Not run (yet) |
   | `SKIPPED` | Deliberately not run here, with a reason (e.g. "no Intel GPU on CI runner") |
   | `BLOCKED` | Can't run until something else is resolved; name the blocker |

   Missing hardware in an attempted test environment is `SKIPPED` with reason, never `PASS`; a test not yet attempted is `NOT_TESTED`. `BLOCKED` means a named prerequisite must be resolved. These five statuses apply to verification; backend outcome codes are separate. No gate may be labeled PASS when required checks are pending or failed.
3. **Acceptance tests are protected.** Files under `tests/acceptance/` are written or approved by Claude/owner. Codex may add new tests anywhere, but changing, weakening, skipping or deleting an acceptance test requires an explicit note in the PR explaining why, and independent reviewer approval plus owner approval if a requirement is changed. Enforce this with protected branches/CODEOWNERS where available, not merely an instruction in a prompt.
4. **No silent fallbacks in tests.** A test for a hardware path asserts the *active* path reported by the engine's counters. A test that passes on software decode while claiming hardware is a defect in the test.
5. **Reproducible results.** Every report records build ID, commit, compiler, dependency manifest hash, OS build, GPU driver version and test media IDs.
6. **Private media stays private.** The owner's Sony clips are never committed. Only owner-approved, sanitized metadata, opaque sample IDs, optional hashes and redacted results go into the repo. Paths, serial numbers, location, private filenames, URLs, recording dates and other personal metadata can be sensitive. Store raw reports/manifests privately; review before publishing.

---

## 3. Test layers

### 3.1 Where each layer runs

| Layer | Scope | Runs in | Who can mark `PASS` |
|---|---|---|---|
| **L1 Logic** | Pure C++: range model, loop interval math, natural sort, command registry and binding resolution, speed ladder, click/double-click state machine, overlay visibility state machine, config parsing and migration, edit-list math, Sony XML parsing, URL policy | Anywhere: Codex sandbox, any CI runner | Automated |
| **L2 Windows integration** | Window creation, input dispatch with real messages, D3D11 rendering on WARP, software-decode playback, capture to file/clipboard, trim export, resource lifecycle | Windows CI or local Windows integration runner; WARP for software graphics, no claim of real GPU | Automated |
| **L3 Hardware** | Intel decode paths (D3D11VA, VPL/QSV, Media Foundation), negotiated surface formats, zero-copy counters, HDR output, real Sony clips | Owner's XPS 13 (and the RTX 3090 desktop) | Only via a hardware report from that machine |
| **L4 Performance & power** | CPU, GPU engine activity, presentation mode, dropped frames, battery discharge | Owner's XPS 13 under controlled conditions | Only via a benchmark report |
| **L5 Human** | Look and feel, color by eye, touchpad/touch feel, accessibility with a screen reader | Owner | Owner |

### 3.2 Architecture requirement that makes L1 large

Keep all decision logic in a **portable core library** with no Windows, D3D or libmpv headers. The core talks to the platform through small interfaces (clock, input events, engine commands, file system) that tests replace with fakes. Then most of the app's behavior can be built and tested even inside a Linux sandbox. This costs little now and is hard to retrofit later.

### 3.3 Graphics on CI

L2 rendering tests run on **WARP** (Direct3D's software rasterizer), selected by creating the D3D11 device with `D3D_DRIVER_TYPE_WARP`. WARP checks API usage, shader correctness and composition logic. It says nothing about hardware decode, overlays or power; those stay in L3/L4.

---

## 4. Self-check gates

Codex runs these before declaring any task done. Each gate's output goes into the evidence package (Section 5).

### G0 — Every commit (local, fast)

- [ ] Builds without warnings at the agreed warning level (warnings as errors in CI).
- [ ] Formatter and static analysis clean (clang-format, clang-tidy or MSVC `/analyze` with the agreed rule set).
- [ ] All L1 tests pass.

### G1 — Every pull request

- [ ] G0 passes.
- [ ] All applicable L2 tests pass on a configured Windows runner with an interactive desktop session where necessary. If unavailable, report BLOCKED/SKIPPED; do not waive without owner/reviewer approval.
- [ ] Debug build runs the L2 suite with the **D3D11 debug layer** enabled; zero errors and zero warnings outside a versioned, reviewer-approved allowlist. Missing debug layer is not a pass.
- [ ] At shutdown in the debug build, `IDXGIDebug::ReportLiveObjects` reports no leaked D3D/DXGI objects.
- [ ] **AddressSanitizer** build runs the L1 suite (and L2 where supported) with no findings.
- [ ] New or changed parsers have fuzz targets; a short fuzz run (e.g. 5 minutes per target) found nothing new.
- [ ] Every requirement ID the PR touches is listed, with the tests that cover it and their status.
- [ ] No acceptance test was modified, or the modification is explained (rule 3).
- [ ] The self-review questions (4.1) are answered in the PR description.

### G2 — Every milestone (M0–M5)

- [ ] Full applicable L1 + L2 suites, including long-running tests for shipped features (100 file switches, 2-hour playback on WARP/software decode, 100 trim exports when trim is implemented).
- [ ] Longer fuzz runs (e.g. 1 hour per target).
- [ ] Claude's milestone audit (Section 7.3).
- [ ] Owner's L3/L4 runs for the features in that milestone, with reports committed.
- [ ] Owner's human check (Section 8.2).
- [ ] Traceability matrix updated (Section 9).

### G3 — Release

- [ ] All P0 requirements are `PASS` on required layers or have a documented, owner-approved exception with impact and release wording; exception does not change underlying test status. Security-critical failures and misleading capability claims cannot be waived into PASS.
- [ ] Clean-machine install/uninstall test.
- [ ] License notices and SBOM generated from the actual build.
- [ ] Privacy check: no network activity during local playback (Section 6.6).

### 4.1 Self-review questions (answered in every PR)

1. Which spec sections and requirement IDs does this change implement?
2. What did you **not** test, and why (`SKIPPED` / `NOT_TESTED` with reasons)?
3. Does any code path fall back silently (decode path, audio mode, color transform, keyboard context)? Where is the fallback reported to the user and the inspector?
4. Does any new work run on the UI thread, the render thread or the audio callback that could block?
5. Is every new queue, cache and buffer bounded? What is the bound?
6. Are any new resources (D3D objects, handles, threads, temp files) released on every exit path, including cancellation and errors?
7. Did you change any acceptance test? If so, why?
8. What would a reviewer most likely find wrong with this change?

---

## 5. Evidence package

Every PR includes a `VERIFICATION.md` section in its description, or a file under `reports/pr/<number>/`:

```text
Change:            <one line>
Requirements:      PLAY-04, KB-003, KB-004
Spec sections:     PS §4.3, KEYBOARD_SHORTCUTS §3.1
Build:             <commit>, <compiler>, <deps manifest hash>
Gates:             G0 PASS, G1 PASS (log links)
Tests added:       tests/unit/frame_history_test.cpp (6 cases)
Acceptance tests:  KB-003 PASS (L2, software decode)
                   KB-004 SKIPPED (needs 4K 4:2:2 hardware decode, L3)
Not tested:        Intel D3D11VA path (no GPU on runner)
Fallbacks:         History budget exhausted → keyframe seek; reported in inspector "Frame history"
Known issues:      None
Acceptance tests modified: No
```

Machine-readable results go into JSON alongside it:

```json
{
  "schemaVersion": 1,
  "build": { "commit": "abc1234", "compiler": "MSVC 19.xx", "depsHash": "…" },
  "machine": { "id": "ci-windows", "gpu": "WARP", "driver": null, "os": "…" },
  "results": [
    { "test": "KB-003", "status": "PASS", "layer": "L2", "durationMs": 4120, "log": "logs/kb-003.txt" },
    { "test": "KB-004", "status": "SKIPPED", "layer": "L3", "reason": "requires Intel hardware decode" }
  ]
}
```

---

## 6. Verification toolkit

### 6.1 Self-checking test media

Synthetic clips are generated by a script in `tools/testmedia/`, are redistributable, and live in the repo (or are generated by CI). Each clip has a manifest entry with its exact parameters and the expected values tests assert against.

**Frame code.** Every frame carries a machine-readable frame index:

- A row of 24 large blocks (e.g. 64 × 64 px each, top-left corner): 20 bits of frame index, 4 bits of checksum (plus a manifest of expected decoded frames; do not rely on checksum alone). Black = 0, white = 1.
- Readers sample the center of each block and threshold at mid-gray, so normal compression and scaling don't break decoding.
- A generator script writes raw frames to stdin of FFmpeg. Example encodes (adapt to the pinned FFmpeg build). Use Python subprocess binary pipes or a binary-safe shell (PowerShell native byte-stream behavior varies by version); do not pipe raw pixels through text conversion. Generate fixture encoders separately from distributed core if licensing requires:

```powershell
# H.264 High 4:2:2 10-bit, Long GOP (XAVC S-like)
python tools/testmedia/gen.py --w 3840 --h 2160 --fps 30000/1001 --frames 600 --pix yuv422p10le |
  ffmpeg -f rawvideo -pix_fmt yuv422p10le -s 3840x2160 -r 30000/1001 -i - `
    -c:v libx264 -profile:v high422 -pix_fmt yuv422p10le -g 30 -bf 2 -crf 12 `
    -color_primaries bt709 -color_trc bt709 -colorspace bt709 -color_range tv `
    avc422_longgop.mp4

# H.264 High 4:2:2 10-bit, All-Intra (XAVC S-I-like)
#   ... -c:v libx264 -profile:v high422 -pix_fmt yuv422p10le -x264-params keyint=1 ...

# HEVC Main 4:2:2 10, Long GOP (XAVC HS-like)
#   ... -c:v libx265 -profile:v main422-10 -pix_fmt yuv422p10le -x265-params keyint=30 ...
```

This makes frame accuracy machine-checkable: a test runs a command (seek, frame step, loop, trim), captures the presented frame, reads the code and compares it with the expected index. Used for PLAY-04, PLAY-05, PLAY-07, CAP-02, KB-003/004/006/008, TRIM-AC-01…03.

**4:2:2 chroma test.** Alternating one-pixel-high rows of two strongly different chroma values. 4:2:2 keeps full vertical chroma resolution, so the rows stay distinct; any silent conversion to 4:2:0 averages neighboring rows. The test measures row-to-row chroma difference in a capture. Used for COL-01 and the "don't silently reduce 4:2:2" rule.

**Color patches.** Flat patches at known Y′CbCr code values, generated in limited and full range, tagged BT.601, BT.709 and BT.2020, plus a gray ramp. Tests capture the frame and compare RGB values with reference values computed by an independent reference implementation (e.g. a small NumPy script), within an agreed tolerance. Catches wrong matrix, double range expansion and wrong transfer. Used for COL-01…03, CAP-02.

**A/V sync clip.** A full-white frame and a 1 kHz tone burst at the same timestamp every 2 s. L2 checks timestamps through the engine; L3 can also be screened with a high-speed phone recording of screen and audio; calibrate capture/audio offset and uncertainty before asserting a ±30 ms measurement.

**VFR clip.** Known irregular per-frame timestamps (e.g. muxed with `mkvmerge --timestamps`) plus the frame code. Used for KB-003 and PS §4.1.

**Damaged files.** Truncated files, bit-flipped files, missing moov atom, zero-length tracks, resolution change mid-stream. Used for robustness and fuzz seeds.

**Owner's real clips.** Listed in a private manifest (path, hash, classification from HW-000). Used only in L3/L4.

### 6.2 Test mode and automation channel

Developer/test builds support `--test-mode`:

- **Command channel:** JSON messages over a named pipe that call the **same command registry** used by keyboard, mouse and buttons (`{"cmd":"frame.next"}`), and return state snapshots (`{"query":"snapshot"}`).
- **Determinism:** auto-hide timers, animations, update checks and thumbnail prefetch become manually driven or disabled; window size and DPI are fixed by arguments; a fake clock is available for L1.
- **Capture on request:** return the presented frame as raw pixels plus its PTS, so tests can read the frame code and color values.
- Test mode is available in explicit developer/test builds only; production release builds disable or omit the automation endpoint. Named pipe ACL restricted to the current user and session; use a random per-run pipe name/nonce, bounded JSON messages and timeouts, no arbitrary code/process execution or remote access. Do not enable on private media unless the owner explicitly authorizes capture; automation artifacts remain private. Test mode must not alter the real decode/render/command semantics.

### 6.3 Instrumentation counters

Exposed in the inspector and through the test channel. Tests assert on them instead of trusting labels.

| Counter | Used to verify |
|---|---|
| `decode.activePath` (`d3d11va-native`, `d3d11va-copy`, `vpl`, `mf`, `software`) | DEC-01, DEC-05, AC-01 |
| `decode.surfaceFormat` (`NV12`, `P010`, `Y210`, …) | 4:2:2 preserved end to end |
| `transfer.cpuReadbacks`, `transfer.cpuUploads` | AC-03 "no steady-state readback" (`== 0` over 60 s, excluding capture/thumbnail jobs, which are counted separately) |
| `present.framesPresented`, `.framesDropped`, `.framesRepeated` | AC-04, PWR-02 |
| `ui.redrawsWhileHidden` | KB-041, PWR-02 (`== 0`) |
| `inspector.samplesWhileHidden` | AC-10 (`== 0`) |
| `history.bytesUsed`, `history.budget` | ARCHITECTURE §6 |
| `net.connectionsOpened` | PRIV-01 (`== 0` for local playback) |

### 6.4 Input tests

- L1: the dispatcher, contexts, chords and click arbitration are tested with synthetic input events and a fake clock.
- L2: real input through `SendInput` and Windows UI Automation (e.g. FlaUI or pywinauto). This covers the focus rule (KB-018/019), Alt handling (KB-022…024), Tab/F6 behavior and text-field protection.
- IME tests (KB-025/026) and keyboard-layout tests (KB-027) need the layout or IME installed. Run them on a configured Windows machine; on CI they are `SKIPPED` unless the runner is configured.

### 6.5 Robustness and safety

- **Fuzzing:** libFuzzer targets for Sony XML, settings/keybinding JSON, sidecar subtitle matching, playlist parsing, URL validation and any custom container handling. Seeds come from the damaged-files set.
- **Sanitizers:** AddressSanitizer for L1/L2 builds.
- **Graphics validation:** D3D11 debug layer on all debug L2 runs; DXGI live-object report at shutdown.
- **Lifecycle:** loops of open/close/seek/switch (100×) with handle count, private bytes and D3D live objects recorded before and after.

### 6.6 Privacy check

During local playback in test mode, assert `net.connectionsOpened == 0`. At milestones also test normal release-mode playback with external observation (ETW/network monitor/process tree and explicit offline/firewall test); a firewall block alone is not proof that no connection was attempted. Include dependency and child-process traffic; scope to application rather than unrelated OS traffic.

### 6.7 Hardware and power (owner-run)

Codex writes the scripts; the owner runs them on the XPS:

- `decode_probe` over the private clip manifest → `hardware_report.json`.
- Playback runs with counters recorded → verifies `activePath`, `surfaceFormat`, `cpuReadbacks == 0` per clip.
- Windows Performance Recorder traces and PresentMon (presentation mode, e.g. whether independent flip is reached) per OWNER_RUNBOOK.
- Power runs per OWNER_RUNBOOK including Windows Media Player baseline, including Windows Media Player as a baseline.

Conditions are fixed and recorded (brightness, power mode, charger state, refresh rate, HDR, background apps). Sanitized reports are committed without media after owner review.

---

## 7. Claude review protocol

### 7.1 Before implementation: writing acceptance tests

For each backlog issue, Claude:

1. Reads the owning spec sections.
2. Writes the acceptance tests for that issue into `tests/acceptance/`, using the test media, the test channel and the counters.
3. Marks which tests need L3/L4 and will be `SKIPPED` in CI.
4. Lists any spec ambiguity found while writing tests, for the owner to decide before Codex starts.

### 7.2 Per-PR review

**Inputs:** the diff, the PR's evidence package, CI logs, the relevant spec sections, and for hardware-related PRs the owner's latest hardware report.

**Checklist:**

- [ ] The change does what the referenced spec sections say, and nothing unrequested.
- [ ] Every claim has evidence; every `PASS` comes from a run on an appropriate machine.
- [ ] No acceptance test was weakened, skipped, deleted or rewritten without an explained, acceptable reason.
- [ ] New tests actually test behavior: they don't just assert what a mock returns, don't hardcode outputs copied from the implementation, and would fail if the feature were broken.
- [ ] No silent fallback; fallbacks are reported in the inspector and the counters.
- [ ] No blocking work on the UI, render or audio threads.
- [ ] Every new queue, cache and buffer has a bound.
- [ ] Resources are released on all paths, including cancellation.
- [ ] Untrusted input (files, XML, subtitles, URLs, config) is validated and size-limited.
- [ ] Docs: requirement traceability and any affected spec sections updated; no fact restated in a second document (README document ownership policy).

**Red flags** that should block a PR on their own:

- `#ifdef TEST`-style branches that change production behavior.
- Tests that catch and ignore exceptions, or have no assertions.
- Timeouts or tolerances widened without explanation.
- Hardware status inferred from the GPU model or API name instead of measured.
- "Works on my machine" style claims with no log.

**Verdict format:**

```text
Verdict:   APPROVE | REQUEST_CHANGES | BLOCKED
Findings:  numbered, each with file:line, the problem, and why it matters
Evidence:  which logs/reports were checked
Open:      questions for the owner (product decisions only)
```

### 7.3 Milestone audit

At each milestone Claude also runs:

1. **Trace sampling:** pick 5 random requirements and trace each to tests, the latest result and its evidence. Any gap is a finding.
2. **Test-strength spot check:** on a throwaway branch, introduce 3–5 deliberate bugs in important logic (e.g. off-by-one in the loop end, wrong keyframe choice in trim, a dropped modifier in key matching). Run the suite. Every bug that survives means a missing or weak test.
3. **Claims check:** compare every capability claimed in README, release notes and the inspector with the latest hardware and benchmark reports.
4. **Report diff:** compare the new hardware and benchmark reports with the previous milestone and flag regressions.

---

## 8. Owner checks

### 8.1 Hardware run (each milestone with decode/render/power changes)

1. Update the driver only deliberately; record the version.
2. Run `decode_probe` and the playback counter script on the private clip set.
3. Run the power procedure when the milestone touches decode, rendering or the overlay.
4. Review and commit only sanitized reports. Ask Claude to compare them with the PR claims and the previous reports.

### 8.2 Ten-minute human check (each milestone build)

- [ ] Open a real Sony clip from a card folder; first frame appears quickly; inspector shows the expected decode path.
- [ ] Scrub across the timeline; previews follow without stutter.
- [ ] J/K/L, frame step both ways, A–B loop, I/O markers.
- [ ] `Ctrl+C` a frame and paste into an image editor; colors look right next to the player.
- [ ] Fullscreen on the external monitor and back; window position restored.
- [ ] Touchpad: two-finger scroll does nothing, pinch zooms, drag pans when zoomed.
- [ ] Unplug the charger during playback; nothing changes unexpectedly.
- [ ] Controls look right at 100% and 150% scaling; nothing clipped.
- [ ] One thing that felt wrong, written down even if no test covers it.

---

## 9. Traceability matrix

Kept in `docs/TRACEABILITY.md` (or generated from test reports):

| Requirement | Tests | Layer | Latest status | Machine | Build | Evidence |
|---|---|---|---|---|---|---|
| DEC-02 | AC-01, HW-003 | L3 | NOT_TESTED | — | — | — |
| PLAY-04 | KB-003, KB-004 | L2 / L3 | PASS / SKIPPED | ci-windows / — | abc1234 | reports/… |
| TRIM-02 | TRIM-AC-02 | L2 | PASS | ci-windows | abc1234 | reports/… |

A requirement is done only when all required tests are PASS on the layers that can actually prove it. Scope/owner-approved exceptions are recorded separately, not converted to PASS. Samples in this document are illustrative; the actual initial matrix in TRACEABILITY.md contains NOT_TESTED only.

---

## 10. Cadence

| When | Who | What |
|---|---|---|
| Every commit | Codex | G0 |
| Every PR | Codex → Claude | G1 + evidence package → Claude review (7.2) |
| Before each issue starts | Claude | Acceptance tests written (7.1) |
| Each milestone | Owner + Claude | G2, hardware/power run, human check, milestone audit (7.3) |
| Release | All | G3, sign-off |

---

## 11. Working briefs

See root [AGENTS.md](../AGENTS.md), [CODEX_PHASE_0](../prompts/CODEX_PHASE_0.md), [REVIEW_ACCEPTANCE](../prompts/REVIEW_ACCEPTANCE.md), [REVIEW_PR](../prompts/REVIEW_PR.md), and [REVIEW_MILESTONE](../prompts/REVIEW_MILESTONE.md). Use the report templates under `templates/`. The archived source retains the original copy-paste examples; the active files own agent-facing instructions.
