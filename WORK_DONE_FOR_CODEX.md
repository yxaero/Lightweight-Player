# Work done in `fixes/` (handoff for Codex)

Date: 27 November 2026 · Author: Claude (implementer) · Reviewer: **pending** · Owner approval: **pending**

All work is in this `fixes/` copy of the repository. The original tree was not edited; there is no git. **Nothing here is reviewed or approved.** Treat every result as implementer evidence under [SELF_CHECK_METHODOLOGY](docs/SELF_CHECK_METHODOLOGY.md) and review it with [prompts/REVIEW_PR.md](prompts/REVIEW_PR.md). Statuses use PASS / FAIL / NOT_TESTED / SKIPPED / BLOCKED.

Subsequent corrections, verification and current build identity are tracked in [the local verification record](reports/pr/Local-handoff-corrections/VERIFICATION.md). The build references below describe the original handoff.

## 1. What was asked
The owner asked for:
- **A review and fixes:** "fix everything" from your earlier to-do list (audio stall, network, subtitles, frame marking, camera/clipboard/touch/accessibility verification, Sony 10-bit 4:2:2, HDR10/HLG, second GPU, battery, VRR, codec bundle update).
- **Better audio and HDR:** 5.1/7.1/Dolby audio and fully compatible HDR.
- **Touch:** phone-style touch controls.
- **Size:** a smaller install.
- **Subtitles:** preferred language and image subtitles.
- **Decoding:** hardware decoding for Sony footage under Auto.
- **Scrubbing:** iOS-style fine scrubbing.
- **Hints:** fading shortcut hints.

Owner decisions are recorded in [docs/DECISIONS.md](docs/DECISIONS.md) (entries dated 27 November 2026).

## 2. Changes by area

| Area | What changed | Main files | Evidence |
|---|---|---|---|
| Engine hardening | <ul><li>Timeout handling.</li><li>Playback watchdog (stall → `ao-reload` → `aid=no`/pause; unresponsive runtime → session ends).</li><li>Frame-step queue bound (4).</li><li>Throttled drop counters.</li><li>Broken-pipe handling.</li><li>Bounded `~Session`.</li></ul> | `engine.cpp/.hpp` | [Local-engine-hardening](reports/pr/Local-engine-hardening/VERIFICATION.md) |
| Audio output | Opt-in WASAPI exclusive (`--audio-channels=auto`) and bitstream passthrough (AC-3/E-AC-3/DTS-HD/TrueHD), Settings → Audio output, "Apply now" reopen at the same position, volume locked during passthrough. | `engine.cpp`, `main.cpp` | same |
| Signal reporting | Inspector shows source and output audio format/channels and video source/output signal (HDR10/HLG, "tone mapped" on SDR). | `engine.cpp`, `inspector.cpp` | same (WD-SIGNAL) |
| Frame-step stall | The step probe also reads `audio-pts`. A frozen audio clock for 2.5 s during a native step triggers `ao-reload`, then `aid=no`. Diagnosed: steps over long VFR frames wait on the audio clock. | `engine.cpp` | same ("Frame step during an endpoint stall") |
| Watchdog escalation fix | A stall within 15 s of the last `ao-reload` escalates instead of reloading again. "Recovered" needs 5 s of motion. The real endpoint released briefly after each reload, which caused an endless reload crawl. | `engine.cpp` | same |
| UI and worker efficiency | <ul><li>Repaint-on-change, cached fonts and buffers, adaptive hover polling.</li><li>Exception boundaries, RAII modal guard.</li><li>Proxy decision cache, overlapped decoder waits with cancel.</li><li>Lock-wait instead of polling, exit watchdog.</li></ul> | `main.cpp`, `chrome.*`, `timeline_preview.*`, `thumbnail_*`, `capture.cpp`, `navigation.cpp`, panels | same; independent diff review found 4 regressions, all fixed |
| Touch | <ul><li>Double-tap outer thirds = Back/Forward 5 s, with a streak of +5 s per extra quick tap.</li><li>Middle double-tap = fullscreen.</li><li>Touch reveal shows title and dock together.</li><li>Touch drag on the title caption moves the window: touch-synthesized `WM_NCLBUTTONDOWN`/`HTCAPTION` now reaches `DefWindowProc`.</li></ul> | `main.cpp` | [UI-local-touch-seek](reports/pr/UI-local-touch-seek/VERIFICATION.md) |
| Window edges | Thin-bar trim: after a restored resize the player did not make, bars of 5% or less are trimmed to the picture. Snap, maximize, fullscreen and zoom are excluded. | `window_aspect.hpp` (`trim`), `main.cpp` | hardening report ("Thin-bar trim") |
| Installer size | Keeps the active pair plus one rollback pair. Reinstalling the active build prunes nothing. A running pair survives. Leftover `.remove-*` folders are cleaned. | `scripts/Install-LocalPlayer.ps1` | hardening report; `Test-LocalPlayerInstallPrune.ps1` |
| Subtitles | <ul><li>Preferred language (menu, `HKCU\Software\LightweightPlayer\Preview\SubtitleLanguage`) applied as mpv `slang`.</li><li>`<video>.<lang>.srt` exact-name sidecars, never listing the folder.</li><li>Track labels "image" and "forced".</li><li>PGS/DVD/DVB rendering verified.</li></ul> | `subtitle_language.hpp` (new), `local_file.hpp`, `audio_controls.hpp`, `engine.*`, `main.cpp` | [Local-subtitle-language](reports/pr/Local-subtitle-language/VERIFICATION.md) |
| Auto decode | Auto now offers the runtime its default decoder selection followed by Intel Quick Sync copy-back. | `engine.cpp` `hwOption()` | [Decoder policy and evidence scope](reports/pr/Local-decode-auto/VERIFICATION.md) |
| Fine scrubbing and hints | <ul><li>Timeline drag slows to ½, ¼ and ⅛ beyond 56/112/168 DIP from the rail (touch and mouse), re-anchored with no jump.</li><li>Fading owned layered hint showing the shortcut from `shortcuts.label()`, for zoom, skip buttons, side taps and scrub rate.</li></ul> | `fine_scrub.hpp`, `hint_toast.*` (new), `main.cpp` | [UI-fine-scrub-hints](reports/pr/UI-fine-scrub-hints/VERIFICATION.md) |
| Docs | <ul><li>README: surround, HDR and stall rows.</li><li>KEYBOARD_SHORTCUTS: §4.1 fine scrub row; §4.5 side double-tap, title drag and reveal; KB-033a.</li><li>ROADMAP: MEDIA-002 status.</li><li>DECISIONS: owner entries.</li></ul> | `README.md`, `docs/*` | — |

## 3. Files

**Changed (33):**
- `CMakeLists.txt`, `README.md`, `scripts/Install-LocalPlayer.ps1`.
- `docs/DECISIONS.md`, `docs/KEYBOARD_SHORTCUTS.md`, `docs/ROADMAP.md`.
- `src/player/`: `audio_controls.hpp`, `capture.cpp`, `chrome.cpp/.hpp`, `engine.cpp/.hpp`, `inspector.cpp/.hpp`, `local_file.hpp`, `main.cpp`, `navigation.cpp`, `playlist_panel.cpp`, `resume_store.cpp`, `shortcut_files.cpp`, `thumbnail_decoder.cpp/.hpp`, `thumbnail_service.cpp/.hpp`, `timeline_preview.cpp/.hpp`, `url_panel.cpp`, `window_aspect.hpp`.
- `tests/native/`: `test_player_chrome.cpp`, `test_player_inspector_panel.cpp`, `test_player_resume_store.cpp`, `test_player_window_aspect.cpp`, `test_thumbnail_service.cpp`.

**Added:**
- `src/player/`: `fine_scrub.hpp`, `hint_toast.cpp/.hpp`, `subtitle_language.hpp`.
- `tests/native/`: `test_player_engine_watchdog.cpp`, `test_player_fine_scrub.cpp`, `test_player_subtitle_language.cpp`, `Test-LocalTouchSeek.ps1`, `Test-LocalSubtitleLanguage.ps1`, `Test-LocalPlayerInstallPrune.ps1`.
- `tests/acceptance/`: `UI-LOCAL-TOUCH-SEEK.md` (**draft**), `LOCAL-SUBTITLE-LANGUAGE.md` (**draft**).
- Reports under `reports/pr/` (5 folders listed above).

## 4. Test integrity: please check
- **No protected acceptance file was edited.** The two new acceptance files are implementer drafts and must be approved or rewritten before they count. The hardening report also proposes WD-01, WD-02, WD-03, AUD-OUT-01, AUD-OUT-02 and SIG-01 for approval.
- **`test_thumbnail_service.cpp`.** Three original lines changed. The decoder stub gained the new `void *` cancel-event parameter, and the proxy stub now counts calls. Assertions were only added.
- **`MediaTrack`.** The new `language` field was appended with a default initializer, so existing positional initializers in `test_player_audio.cpp` compile unchanged.
- **Owner decision affecting TC-04.** The outer thirds now seek on double-tap, so UI-LOCAL-TOUCH TC-04's "double-tap = fullscreen" applies to the middle third. The reviewer must acknowledge this.
- **No test-mode code in production paths.** The watchdog test injects faults only from outside by suspending mpv threads. Temporary trace and A/B switches used during diagnosis were removed. Grep for `TOUCH-TRACE` and `LP_AB_OFF` returns nothing.

## 5. Gate status (latest builds)

| Gate | Status | Notes |
|---|---|---|
| G0 | BLOCKED | Release, warnings as errors, clang-format clean; CTest 31 passed, 1 skipped (`player_frame_clipboard_isolated`, pre-existing environment skip). Debug/ASan last run before the touch, step-watchdog, trim, subtitle, decode and scrub changes: **rerun needed**. clang-tidy never run. |
| G1 | BLOCKED | <ul><li>PASS: resume 9/9, seek preview 10/10, surface consistency, window aspect 16/16, close, installer 8 + prune 5, touch TS-01–07, subtitle SL-01–04/06, decoder Auto check, watchdog signal/audio-stall/hang/frames/reopen on a healthy endpoint.</li><li>BLOCKED: the `step-stall` phase on the final engine (real endpoint stalled, so the precondition failed); fine-scrub and hint real-input checks (session locked).</li><li>NOT_TESTED: folder navigation, explicit playlist, file repeat, player review, full presented range on the final build.</li></ul> |
| G2 | NOT_TESTED | HDR display, multichannel speakers or AV receiver, physical touch feel, Narrator/Live Captions, camera, second GPU, VRR, battery/power. |
| G3 | NOT_TESTED | — |

## 6. Known issues and open items
- **Audio endpoint.** The default endpoint (Cirrus Logic) stalls on and off: plain mpv's clock freezes. This invalidates timing-sensitive GUI tests; check with a plain-mpv clock probe before trusting them. Unconfirmed: in some stall modes `ao-reload` itself may block the runtime until the ping deadline ends the session.
- **Presented range under a stall:** fixes 13/14 against the original's 6/14. RANGE-MENU-EOS fails on both builds (environmental).
- **Not implemented from the to-do list:** network items (growing seek range, HTTPS, HLS/DASH, RTSP, shares; need owner scope because the default local playback rule excludes network), frame marking during playback, codec bundle update/rollback (delivery method undecided), real-disc subtitle coverage.
- **Not reproduced:** "dock drawn twice during resize". No change was made.
- **Power not measured.** QSV copy-back has no energy claim until `Measure-Phase0Battery.ps1` runs.
- **Footprint:** idle 3.1 MB private working set, 0.000% CPU over 60 s; launch to window handle 132 ms (window creation, not first paint); player + mpv pair zipped 46.3 MB (mpv is about 97%).
- **TRACEABILITY.md not updated.** Update it only after review, with actual outcomes.

## 7. State of the owner's machine (outside the repository)
- **Shortcut.** `Lightweight Player.lnk` at the repository root was repointed by the installer to the fixes build `c67f88ac…`. Rollback pair `028f81bb…` is kept under `%LOCALAPPDATA%\Programs\Lightweight Player Preview\versions` (0.23 GB, previously 2.9 GB).
- **Cleanup.** Four windowless leftover player processes from 26 November and one orphaned mpv from an earlier close test were ended at the owner's request.
- **Registry.** Tests that set `SubtitleLanguage` restore the previous value.

## 8. How to reproduce
Toolchain:
- LLVM-MinGW 20250826 (clang 21.1.0), CMake 3.31.8, Ninja 1.13.1, nlohmann/json 3.12.0.
- Runtime mpv `v0.42.0-38-gbcde6b93c`, SHA-256 `3EA89FE7…7C85`, matching `scripts/stock-mpv-lock.json`.

```powershell
.\scripts\Build-Phase0.ps1 -ToolRoot $t -BuildDirectory $build -Configuration Release   # stage runtime\mpv.exe in $build
ctest --test-dir $build --output-on-failure
cmake --build $build --target resume_ui_observer
$o = .\tests\native\New-LocalSettingsObserver.ps1 -BuildDirectory $build -Runtime "$build\runtime\mpv.exe" -PrivateDirectory $private
.\tests\native\Test-LocalTouchSeek.ps1        -Executable $o -BinDirectory $bin -PrivateDirectory $private
.\tests\native\Test-LocalSubtitleLanguage.ps1 -Executable $o -BinDirectory $bin -PrivateDirectory $private
.\tests\native\Test-LocalWindowAspect.ps1     -Executable "$build\Lightweight Player.exe" -BinDirectory $bin -PrivateDirectory $private
.\tests\native\Test-LocalPlayerInstallPrune.ps1 -Builds $buildA,$buildB,$buildC -MpvPath "$build\runtime\mpv.exe" -PrivateDirectory $private
& "$build\test_player_engine_watchdog.exe" signal|audio-stall|hang|frames|reopen|step-stall <generated-media> <disposable-settings>
```

Requirements:
- **GUI tests:** an unlocked interactive session. The `-PrivateDirectory` must be outside the repository.
- **Generated media:** `step-stall` needs `slow2fps.mp4` (2 fps H.264 with an AAC track) in the media directory, plus the generated `av51.mp4`/`hdr10.mp4`/`hlg.mp4` used by the other phases.

## 9. Requested next actions
1. **Independent review:** of each report under `reports/pr/` (Local-engine-hardening, UI-local-touch-seek, Local-subtitle-language, Local-decode-auto, UI-fine-scrub-hints), and approve, rewrite or reject the two draft acceptance files.
2. **Reruns:** ASan, the `step-stall` phase with a healthy endpoint, the deferred GUI suites, and the fine-scrub and hint real-input checks in an unlocked session.
3. **Owner checks:** physical touch and scrub feel, hint appearance, HDR display, surround/receiver, and the battery comparison for QSV copy-back.
4. **Owner scope decisions:** network features, codec update delivery, and the licensing/distribution decision before Phase 1.
