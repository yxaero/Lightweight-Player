# Engine, UI and worker hardening; audio output and signal reporting

The signal and audio-mode wording below records the earlier implementer's build. Its HDR, tone-mapping and exclusive-mode labels describe strings observed in that build. The follow-up distinguishes source tags, renderer target, requested audio policy and observed audio formats. Display negotiation, applied tone mapping and endpoint access mode each require separate evidence. [Inspector correction and verification](../Local-handoff-corrections/signals.json)

Change: reliability, smoothness and efficiency fixes from the 27 November 2026 code review, plus opt-in audio output modes, audio/HDR signal reporting and audio-stall recovery | Issue/gate: local preview (no issue ID assigned) | Requirements: AUD-01, COL-02 (reporting only), PLAY-02/04 (unchanged behavior), UI-LOCAL-CLOSE | Owning sections: [ARCHITECTURE §5](../../../docs/ARCHITECTURE.md#5-core-contract-and-concurrency), [PRODUCT_SPEC §7–8](../../../docs/PRODUCT_SPEC.md)

Build: pinned LLVM-MinGW 20250826 (clang 21.1.0), CMake 3.31.8, Ninja 1.13.1, nlohmann/json 3.12.0, runtime mpv `v0.42.0-38-gbcde6b93c` (exe SHA-256 `3EA89FE7…7C85`, matches `scripts/stock-mpv-lock.json`). Windows 10.0.26300, XPS default endpoint "Speakers (Cirrus Logic XU)". Final binary hashes are in [report.json](report.json).

**Process note.** The owner asked for these fixes directly. The independent pre-implementation acceptance review required by AGENTS.md did not happen; the changes sit in this separate `fixes/` copy for review. The proposed acceptance criteria below need independent approval before merge. No protected acceptance test was changed.

| Gate | Status | Evidence / reason |
|---|---|---|
| G0 | BLOCKED | Static analysis was outstanding for this historical build.  Clean Release and Debug/AddressSanitizer builds with warnings as errors. Each CTest run: 29 passed, 1 skipped (`player_frame_clipboard_isolated`, unchanged environment skip). clang-format applied to every changed file. clang-tidy was not run. |
| G1 | BLOCKED | Engine integration passed on Release and ASan with the real runtime. In the later unlocked session, resume, seek preview, surface consistency and window aspect passed (see "Unlocked-session results"). Presented range is blocked by a named dependency: the default audio endpoint stall. While it is active, the original-tree build fails the same frame-step cases. External renderer debug-layer evidence and the isolated clipboard remain open, as before. |
| G2 | NOT_TESTED | Physical HDR display, multichannel speakers, an AV receiver, and owner UX review are required. |
| G3 | NOT_TESTED | — |

| Test ID | Layer / build | Status | Expected vs observed | Log / reason |
|---|---|---|---|---|
| CTest suite | L1 Release, Debug/ASan | PASS | 29/30 pass, clipboard isolation skipped in both | Build-Phase0 output |
| Panel tests (`test_player_inspector_panel`, `test_player_playlist_panel`) | L1 Release, ASan | PASS | exit 0, including new inspector rows | — |
| WD-SIGNAL | L2 Release, ASan; generated 5.1 AAC, HDR10 PQ HEVC, HLG HEVC | PASS | 5.1 source → `5.1 · 48 kHz · floatp`, output `5.1 · 48 kHz · float` via wasapi, 6→6 channels. HDR10 → `HDR10 · PQ · bt.2020 · 1000 nits`; HLG → `HLG · bt.2020`. On the SDR panel both report `SDR output · gamma2.2 · bt.709 · tone mapped`. | `test_player_engine_watchdog signal` |
| WD-AUDIO-STALL | L2 Release, ASan | PASS | Suspending the runtime's `ao/*` thread stops the audio clock with IPC alive. Detected in 4.05 s, `ao-reload` sent, "Audio output recovered." after the thread resumed, playback continued. | `… audio-stall` |
| WD-HANG | L2 Release, ASan | PASS | Suspending the whole runtime: "The playback engine stopped responding…" after 9.08 s (4 s stall + 5 s ping). A following open plays. | `… hang` |
| WD-FRAMES | L2 Release, ASan | PASS | 40 queued frame steps, then resume: playback resumed within 1.18 s; resume was not dropped. Pre-change negative control not run (the observer uses the new API). | `… frames` |
| WD-REOPEN | L2 Release, ASan | PASS | Exclusive mode, reopen while paused at 1.033 s: reopened paused at 1.033 s; exclusive output negotiated `5.1 · 48 kHz · s32`. | `… reopen` |
| UI-LOCAL-CLOSE (CLOSE-01..03) | L2 Release, generated fixtures | PASS | Existing protected close contract passes with the new shutdown path. | `Test-LocalPlayerClose.ps1` |
| Thumbnail decoder (real runtime) | L2 Release | PASS | Existing `Test-ThumbnailDecoder.ps1`, run twice by the workers implementer. | private run directory |
| LOCAL-RESUME engine | L2 Release, unlocked | PASS | 9/9 cases. | `Test-LocalResumeEngine.ps1` |
| Seek preview | L2 Release, unlocked | PASS | 10/10, including the HDR and log fixtures. | `Test-LocalSeekPreview.ps1` |
| Surface consistency | L2 Release, unlocked | PASS | Screenshots matched. The run needed the observer profile, staged with `New-LocalSettingsObserver.ps1`. | `Test-PlayerSurfaceConsistency.ps1` |
| Window aspect | L2 Release, unlocked | PASS (1 intermittent) | 16/16 in two runs. One earlier run failed a single empty-area drag case. Reruns passed, so this is likely timing in the synthesized-mouse test. | `Test-LocalWindowAspect.ps1` |
| Presented range | L2 Release and original-tree control | BLOCKED (audio endpoint) | Before the stall returned: fixes 2 of 6 full passes, control 3 of 3. While stalled, both builds failed ORACLE-BASELINE and PTS-PICTURE 4/4 with "Expected visible frame 2 [transport=Pause lastFrame=1]". Plain mpv on the default endpoint: clock 0.100 → 0.100 s over 4 s. With audio disabled, stepping works. The early fixes-vs-control difference needs interleaved A/B runs once the endpoint is healthy. | see Findings |
| Folder navigation, explicit playlist, file repeat, player review | L2 | NOT_TESTED | Deferred: frame-step and timing results are unreliable while the endpoint stalls. | commands below |
| Audio stall on the real XPS endpoint | L2 | NOT_TESTED (recovery) | The stall reproduced at first (clock 0.022 s after 6 s for tone and silence). After one exclusive-mode open it did not reproduce in any later run (more than 15 shared-mode runs plus the observer phases), so recovery could not be shown on the real fault. | see Findings |
| HDR output on an HDR display, multichannel speakers, passthrough to a receiver | L3 | NOT_TESTED | Hardware not available. | owner |

## What changed

**Engine (`engine.cpp/.hpp`)**
- A wait that returns before `GetTickCount64` reaches its deadline no longer reaches the catch-all "source took too long to open" path or cancels an in-progress seek. Only an expired open or a due timeline deadline is handled; every other timeout returns to the deadline checks.
- Playback watchdog: while the transport should advance, an unchanged clock for 4 s sends a ping. No reply in 5 s ends the session with a message. With a live runtime and an audio track: `ao-reload` once, then video continues with `aid=no` or audio-only playback pauses, each with a notice.
- At most 4 queued frame steps; auto-repeat beyond that is skipped so Pause and other controls are not dropped at the 64-command bound.
- Drop counters update the snapshot but use the 120 ms notification throttle.
- A cancelled or partial pipe write marks the session broken; the capture path ends the session instead of appending to a damaged line.
- `~Session` waits at most 5 s for the runtime, then terminates it.
- Opt-in `--audio-exclusive=yes --audio-channels=auto` and `--audio-spdif=ac3,eac3,dts-hd,truehd`, applied at launch. `setAudioOutput()` and `reopenCurrent()` (same position and pause state, no resume lookup).
- Observes `audio-params`, `audio-out-params`, `current-ao`, `video-target-params`. Volume and mute are not sent while the output format is `spdif-*`.

**UI (`main.cpp`, `chrome.cpp`, `timeline_preview.cpp`, `inspector.cpp`, panels)**: repaint only on visible change, cached GDI+ fonts and back buffers, adaptive hover polling stopped when minimized, cheap refresh path, notice layout without full relayout, immediate hide and bounded close, detached background tasks, RAII modal guard and deferred results, exception boundaries, double-buffered preview and badge, single layout on DPI change, Settings → Audio output, passthrough volume lock, stall notices, inspector rows.

**Workers**: proxy decision cache, overlapped decoder waits with cancel event, LockFileEx wait instead of `Sleep(10)` polling, message-pumping capture waits, effective directory/file pins (attribute-only pins were shown not to block renames on NTFS), shortcut import through the validated handle, `noexcept` thread entry points, runtime lock released on source change.

## Independent diff review and corrections
A separate reviewer compared every changed hunk with the original. Four regressions were confirmed and fixed before the final builds above:
1. A drag, hover or focus repaint left the dock's repaint cache stale, so a cancelled scrub could keep showing the dragged time while paused. All direct dock repaints now go through `invalidatePlane()`, which clears the cache, and hiding the dock clears it too.
2. Notices raised the title bar above the playlist, inspector and URL panels. The notice path now resizes the title without changing z-order.
3. Rail-sized thumbnail bins moved the picture up to about 14 s from the shown time on long files, contradicting the accepted quarter-second interval. The preview again uses 0.25 s bins. The service still accepts coarser bins for a future owner-approved change.
4. Bars revealed while paused could wait up to 500 ms for the faster hover rate. Revealing the bars and touch-down now reschedule it immediately.

Also addressed from the suspected list:
- The stronger file and folder pins also fall back on `ERROR_SHARING_VIOLATION`.
- A dying thumbnail worker answers the newest request with an empty result, so the card shows time only.
- Menu commands are ignored once the window is closing.

Still open, as documented risks:
- Close timing:
  - The 5 s close deadline and 10 s exit watchdog can end a process whose engine worker is blocked for longer, losing that session's resume position.
  - The watchdog starts only after the message loop ends.
- Detached background tasks (codec repair, shortcut save) are abandoned at exit. Staged writes prevent corruption.
- The full-window canvas back buffer stays allocated while video covers it.

After the corrections, the following were all rerun on the final code and passed:
- Release and ASan CTest.
- Panel tests.
- All five watchdog phases on both builds.
- UI-LOCAL-CLOSE.
- The real-runtime thumbnail decoder test.

## Findings recorded during verification
- **Default-endpoint audio stall.** The pinned runtime advanced 22 ms in 6 s on the default shared endpoint, with an audible tone and with silence. The first exclusive-mode open of the device played normally, and every later shared-mode run (default buffer, explicit device, `--ao=wasapi`, buffers 0.2–0.75 s) played normally. One observation does not establish that exclusive access resets the endpoint. A driver update for the Cirrus Logic device is worth checking.
- Writing `audio-device` with its unchanged value does not re-create the audio output on the pinned runtime. `ao-reload`, which the mpv manual lists only as an internal command, does. Both were observed with the pinned binary.
- `audio-out-params` reports the format mpv hands to WASAPI. In shared mode Windows accepted 5.1 on stereo laptop speakers, so any Windows-side downmix is not visible to the player. "Downmixed" reflects only mpv's conversion.

## Unlocked-session results and later findings (27 November 2026)
- **Frame step during an endpoint stall: diagnosis.** On the pinned runtime, a native frame step plays until the next picture, so it waits on the audio clock. With plain mpv (`--vo=null`) on `individually-colored-vfr.mp4`:
  - Healthy (`--ao=null`): `audio-pts` advanced 0.004 → 0.31 s during the 0.36 → 0.84 s step.
  - Simulated stall (`--ao=null --ao-null-speed=0`): `audio-pts` froze at 0, and steps 2–3 never completed.
  - Real stalled endpoint: `audio-pts` froze at 0.022 s, and steps 2–3 never completed.
  - Constant-rate `av51.mp4` stepped normally while stalled.
  - On the real stall, `ao-reload` released the stuck step, but the next long step hung again. `aid=no` released it, and later steps worked.
- **Frame-step watchdog (new).** The step probe now also reads `audio-pts`. While a step is still playing, an audio clock unchanged for 2.5 s triggers the playback ladder: `ao-reload` with the existing notice, then `aid=no` with the existing "Playing without sound" notice. It applies only to video with a selected audio track.
- **Watchdog escalation fix.** The real endpoint releases for a moment after each `ao-reload` and then stalls again. In the real app, `av51.mp4` advanced only 0.8 s in 20 s. The old ladder treated that brief motion as recovery, reset itself, and reloaded every few seconds without escalating. Now a stall within 15 s of the last reload escalates, and "Audio output recovered." needs 5 s of motion after the reload. With the device stalled, the `signal` phase then showed two notices and playback continued to 11 s without sound. The phase itself failed its audio-format check, as expected without sound.
- **Evidence for the step work:**

  | Run | Build | Endpoint | Result |
  |---|---|---|---|
  | Presented range ORACLE-BASELINE + PTS-PICTURE, interleaved | step watchdog without the escalation fix (intermediate, hash not recorded) | stalled, checked before each run | fixes PASS 4/4; original-tree control FAIL 3/3 ("Expected visible frame 2"/"18") |
  | Full presented range | same intermediate build | stalled | fixes 13/14 (RANGE-MENU-EOS FAIL); original 6/14 (ORACLE-BASELINE, PTS-PICTURE, PTS-TRANSITION, RANGE-MOVING-GUARD, RANGE-EDIT, RANGE-LOOP, PTS-UNINDEXED-MOVIE, RANGE-MENU-EOS FAIL). RANGE-MENU-EOS fails on both. |
  | Presented range ORACLE-BASELINE + PTS-PICTURE | final build `4F40C8DF…` | not confirmed; healthy right after | PASS 2/2 |
  | Watchdog `step-stall` (new phase: 2 fps clip with audio, `ao/` thread suspended during a step) | intermediate build | real stall also active | PASS 3/3: reload at 2.56–2.61 s, then "without sound" at 2.52–2.60 s, then normal steps |
  | Watchdog `step-stall` | final build | stalled | BLOCKED: the precondition (no watchdog action before the phase) failed in 3/3 runs. Needs a healthy endpoint. |
  | Watchdog `signal`, `audio-stall`, `hang`, `frames`, `reopen` | final build | healthy (1.5 → 5.5 s) | PASS 5/5. Audio-stall detected at 4.04 s and recovered. |
  | CTest | final build | — | 29 passed, 1 skipped |

  The step-stall phase found two test-harness faults, both fixed in the harness. `ao-reload` replaces the audio thread, so it is now looked up for every round. A stall during startup now reports a failed precondition instead of a wrong ladder step.
- **Unresolved:** with the device stalled, five earlier phase runs on intermediate builds stayed at 0.83 s for 15 s without a reported notice or error. If `ao-reload` itself blocks the runtime in some stall modes, the ping deadline would end the session at about 14–15 s. This was not confirmed.
- **Window edges ("bezel").** Recorded pixel by pixel at the window edges. Black bars appear when something other than an edge drag resizes the window, because the window is not re-fitted. Examples: Snap, Win+arrow, restore, a monitor or scale change, another app. Measured strips were 4 px at 1880×1065 and about 70 px at a larger mismatch. The spec allows bars here and asks to preserve system positioning. Separately, the black video window shows for 15–120 ms after a resize, before the picture catches up. On the first frame of a resize, the dock was drawn in both its old and new positions. White edges did not reproduce. Possible fixes, each needing an owner decision: re-fit after outside resizes, paint the backdrop in the theme colour, or square corners during playback.
- **Footprint** (isolated-profile build `69D408B5…`, Windows 10.0.26300, 8 logical CPUs):

  | Measure | Result | PRODUCT_SPEC §12.3 target |
  |---|---|---|
  | Process start to main window handle, empty window (5 runs) | 77–165 ms, median 132 ms. This is window creation, not first paint. | ≤ 1.0 s to ready window |
  | Idle empty window | 3.1 MB private working set, 24.8 MB working set, 4.5 MB private bytes. No runtime process. | ≤ 50 MB private working set |
  | Idle CPU, 60 s | 0.000% (0.00 CPU-s for the process tree) | ≤ 0.5% |
  | Playing 1280×720p30 H.264, no audio | Player 3.2 MB private working set. mpv 103.9 MB private working set, 166.8 MB working set, 137.6 MB private bytes. 1.46% CPU. | — |
  | Distribution | Player 3.1 MB (1.0 MB zipped). mpv 116.2 MB. Pair 119.2 MB installed, 46.3 MB zipped. | 20–50 MB compressed |

  The runtime is about 97% of the size. Making it smaller means changing the pinned dependency, which is an owner/ADR decision.
- **Installer retention.** Before this change, the installer kept every pair; the owner's preview install holds 25 pairs, 2.90 GB. It now keeps the active pair and one rollback pair, which is the pair the shortcut opened before. Reinstalling the active build removes nothing. If the old shortcut pointed outside the installation, the newest other pair is kept. A pair whose launcher is open survives until a later activation. Leftover `.remove-*` folders are finished on the next install. `Test-LocalPlayerInstall.ps1` passes (8 cases). New `Test-LocalPlayerInstallPrune.ps1` passes 5 cases on three distinct launchers, including an open-launcher case. The same test fails against the original installer, which kept all three pairs. The owner's existing 25 pairs are untouched until the next install.
- **Thin-bar trim (owner choice, 27 November 2026).** After a restored resize the player did not make (`WM_SIZE` outside its own edge drag), the window shrinks the barred dimension to the picture. It applies only when the bars are at most 5% of that dimension, keeps the window centred, and never goes below the minimum size. Snap (`IsWindowArranged`), maximize, fullscreen, zoom and actual size are excluded, as PRODUCT_SPEC §3.4 requires. `WindowAspect::trim` has unit tests in `test_player_window_aspect`. Real app, final build `9087C31F…`:
  - 8 px taller: 1680×953 → 1680×945, centred, no bars.
  - 30 px wider: → 1680×945, no bars.
  - About 20% mismatch: left as placed.
  - The original tree kept 4 px and 15 px bars.
  - `Test-LocalWindowAspect.ps1`: 16/16 PASS, including snap, maximize and fullscreen. CTest 29 passed, 1 skipped. Touch TS-01–TS-07 PASS.
- **Dock drawn twice during a resize:** not reproduced. On both builds, 0 of 6 first-frame captures after a programmatic resize with the dock shown had dock pixels left at the old position. No change was made.
- **Leftover processes:** the owner's preview install had four windowless `Lightweight Player.exe` processes from builds of 26 November that had run for about 22 hours. This matches the old close path, which never ended the process. Nineteen unused version folders were deleted (2.20 GB). The four running folders remain, because ending those processes was not permitted in this session.
- **Touch.** Side double-tap seeking, touch title drag and the touch reveal are reported separately in [UI-local-touch-seek](../UI-local-touch-seek/VERIFICATION.md).

## Proposed acceptance criteria (need independent approval)
- WD-01: A stopped audio clock with a responsive runtime is detected within 6 s of playback, reported, and recovered without user action when the device recovers.
- WD-02: An unresponsive runtime ends the session within 12 s with an error, and the next open works.
- WD-03: Holding frame-step does not delay a following Pause by more than 4 verified steps.
- AUD-OUT-01: Exclusive and passthrough are off by default, persist per user, and apply on the next open or Apply now at the same position and pause state.
- AUD-OUT-02: During passthrough, volume and mute controls are unavailable with feedback.
- SIG-01: Inspector shows source and output audio formats and source/display video signals; HDR on an SDR target is labelled tone mapped.

## Self-review
1. Review findings for engine/UI/workers; AUD-01 output modes and reporting; COL-02 reporting only. HDR output on HDR displays is unchanged mpv behavior (`target-colorspace-hint=auto`).
2. Pixel GUI observers (locked session), the real-endpoint recovery, physical HDR/surround/receiver checks, clang-tidy and the pre-change frame-burst control did not run.
3. Fallbacks: audio-less video or pause after a failed reload, each with a notice. Exclusive failure shows the observed output or "Not reported". Passthrough is reported only from `spdif-*` output formats.
4. No new blocking work on the UI thread. The engine thread sends one ping or reload per stall stage.
5. New bounds: 4 queued frame steps; one ping in flight; watchdog stages per stall.
6. A broken pipe or unanswered ping ends the session; `~Session` waits are bounded.
7. None.
8. Likely: the 4 s stall threshold at very slow speeds on long still frames (audio recovery is limited to speed ≥ 0.25 with an audio track); `ao-reload` being internal to mpv; the UI exit watchdog terminating after 10 s.

## Review handoff
Rerun in an unlocked session from the repository root (`$t` toolchain root, `$bin` with the pinned ffmpeg/ffprobe, `$private` outside the project):

```powershell
.\scripts\Build-Phase0.ps1 -ToolRoot $t -BuildDirectory $build -Configuration Release
# stage runtime\mpv.exe beside "Lightweight Player.exe" and test_player_engine_watchdog.exe
.\tests\native\Test-LocalResumeEngine.ps1 -BuildDirectory $build -Executable "$build\Lightweight Player.exe" -BinDirectory $bin -PrivateDirectory $private
.\tests\native\Test-LocalSeekPreview.ps1 -Executable "$build\Lightweight Player.exe" -BinDirectory $bin -PrivateDirectory $private
.\tests\native\Test-PlayerSurfaceConsistency.ps1 -Executable "$build\Lightweight Player.exe" -PrivateDirectory $private
& "$stage\test_player_engine_watchdog.exe" signal|audio-stall|hang|frames|reopen <generated-media> <disposable-settings>
```

Reviewer verdict pending. Owner hardware approval pending. TRACEABILITY not updated.
