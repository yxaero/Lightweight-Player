# Review fixes and open-time reductions

Change: speed-panel focus, unavailable menu rows, share-to-share replacement, H.264 decoder order and shader cache | Issue: 28 November code review | Requirements: KB-01, UI-03, PLAY-06, NET-01 (share portion), open time | Acceptance: [LOCAL-REVIEW-FIXES-1128](../../../tests/acceptance/LOCAL-REVIEW-FIXES-1128.md)
Release `6D79B3074987E9D954DD7E9F035C5001538DF9D31237FFD1467091B844A5DF95`, runtime `3EA89FE7…7C85`, pinned LLVM-MinGW clang and CMake 3.31.8 on the XPS (Core Ultra 7 355, Windows 10.0.26300). [Machine-readable report](report.json)

The owner approved this scope in the session on 28 November, including turning on the runtime's shader cache. The implementer wrote the acceptance criteria after that approval. **They have not had an independent review, and this change has not been reviewed.**

## What changed

| Area | Change | Files |
|---|---|---|
| Speed panel focus | Closing the panel from F11, Close, a menu command or loss of playback rate moved nothing, so focus stayed on a hidden button. Hiding now moves focus to the Speed control or the player window. Deactivation leaves focus alone so Alt+Tab is not undone. `key()` only treats focus as "in the panel" while it is visible. | `speed_panel.cpp/.hpp`, `main.cpp` |
| Held Space | Auto-repeated Space no longer presses the step button that receives focus when the panel opens. | `speed_panel.cpp` |
| Unavailable menu rows | Rows reached by the arrow keys show an outline even when unavailable. Their text keeps the unavailable colour. | `popup_menu.cpp` |
| Share replacement | A share open that arrives while the previous share runtime is still in redirector I/O now waits for it on the worker's normal wait, up to 20 s, instead of failing after 750 ms. A newer open, Stop or failure cancels the wait. | `engine.cpp` |
| Decoder order | For a local MP4/MOV/M4V whose H.264 configuration declares 4:2:2/4:4:4 chroma or more than 8 bits, Auto requests `nvdec-copy,qsv-copy,auto` and Hardware requests `qsv-copy,d3d11va`. FFmpeg offers DXVA2/D3D11VA for H.264 only as 8-bit 4:2:0, so the skipped attempts cannot succeed. Every other source keeps its previous request. | `engine.cpp`, `mp4_frame_times.cpp/.hpp` |
| Shader cache | The runtime gets `--gpu-shader-cache-dir` under `<settings>\ShaderCache\<runtime hash prefix>`. If that folder cannot be created as a plain local folder, the cache stays off as before. | `engine.cpp` |

## Gates

| Gate | Status | Evidence / reason |
|---|---|---|
| G0 | PASS | clang-format clean on all 8 changed C++ files. Release and Debug with AddressSanitizer each passed 38 CTest cases including the new `player_avc_format`. `player_frame_clipboard_isolated` was SKIPPED in both, as in earlier reports. |
| G1 | PASS with exceptions | The new UI and share cases and the dock, fullscreen-timeline and share regressions ran on the staged disposable-settings observer with generated media. See the exceptions below. Static analysis was NOT_TESTED. |
| G2 | NOT_TESTED | No owner hardware, NAS or power run. |
| G3 | NOT_TESTED | No release. |

## Tests

| Test ID | Layer / build / sample | Status | Expected vs observed | Evidence |
|---|---|---|---|---|
| SPEED-FOCUS | L1, observer, generated H.264 | PASS | After F11 with focus in the panel, focus is on the player (id 0), Space keeps 1×, Escape leaves fullscreen. Ctrl+Shift+W also leaves focus on the player. **Before:** focus stayed on hidden control 331 (+10%). | [after](review-fixes-after.json), [before](review-fixes-before.json) |
| SPEED-REPEAT | L1, observer | PASS | Twelve Space key-downs open the panel and keep 1×. A single press on the focused step changes it to 1.1×. Escape returns focus to Speed. The before run did not isolate this case, because focus was already stuck from the previous case. | [after](review-fixes-after.json) |
| MENU-GREYED | L1, observer, default theme | PASS | The arrow keys landed on unavailable row 19. 2,648 of 31,977 pixels differ from the same row when it is not highlighted. **Before:** 0 differ. High contrast was NOT_TESTED. | [after](review-fixes-after.json), [before](review-fixes-before.json) |
| SHARE-NEXT | L1, observer, loopback SMB with a held oplock | PASS | The second share file did not fail while the first runtime was held for 2.9 s, and it played 0.3 s after release. **Before** (same harness, wait disabled): the replacement never played. Owner NAS and 20 s expiry NOT_TESTED. | [after](share-handoff-after.json), [before](share-handoff-before.json) |
| AVC-ORDER | Unit + runtime log | PASS | Unit test: parsing, truncation, overrun, missing or invalid extension, other codecs, two video tracks. On the generated 4K 4:2:2 10-bit MP4 the runtime tried only `h264_qsv-qsv-copy`, previously d3d11va, d3d11va-copy, dxva2-copy and then QSV. Same active decoder. First frame 0.79–0.82 s vs 0.88–0.91 s in three paired standalone runs. | `test_player_avc_format.cpp` |
| SHADER-CACHE | L1, observer | PASS | The first open wrote 7 shader files to `ShaderCache\3EA89FE7A4284B25` in the disposable profile. Later opens were faster, see OPEN-TIME. | [timing](first-picture.csv) |
| OPEN-TIME | L1, observer, interleaved | PASS | Time from launch to the decoder label first showing H/W, median of 5 runs. Camera sample 1288 → 1135 ms. Generated 4:2:2 10-bit 978 → 867 ms. Generated 4:2:0 617 → 501 ms. Applies to this machine only. | [all runs](first-picture.csv) |
| Dock regression | Test-LocalDockControls | PASS | 8/8 | [result](dock-controls.json) |
| Fullscreen regression | `-FullscreenTimeline` | PASS | 10/10, including SPEED-KEYBOARD | [result](fullscreen-timeline.json) |
| Portable package | Test-LocalSingleFile on `Portable\Lightweight Player.exe` (SHA-256 `B5AE161E3256B00AB89010A73A660B1D3981EC0CC5A6473E7C85F09AE7EF0500`, 37,920,256 bytes) | PASS | Concurrent cold start, playback, missing and altered cache repair | [result](single-file.json) |
| Installed build | Owner-requested install to the project shortcut | PASS | Shortcut opens `versions\6d79b3074987e9d9-3ea89fe7a4284b25`, and 7161… is kept for rollback. Camera sample: 4.9 s on the first launch after the new runtime copy, then 1.10–1.19 s. | Session observation |
| Share regression | Test-LocalSelectedShare | FAIL (environment) | 7/8 on new and baseline builds, including STALLED-SMB-REPLACE and CLOSE. MISSING-SHARE-RECOVER failed identically on both at the screenshot precondition "Player bounds not entirely exposed" (a topmost shell window). | run1–run3 |

The "before" builds were made from a scratch copy of `fixes/` with only the relevant hunks disabled. The OPEN-TIME baseline disabled the decoder order and the shader cache. It still contained the UI fixes, which do not affect open time.

## Self-review
1. **Implemented:** the review findings ranked high and medium (speed focus, share replacement, unavailable rows), the related held-Space defect, and two open-time items. The other low-severity review findings are not addressed.
2. **Not run:** Alt+Tab deactivation, high contrast, the owner's NAS, expiry of the 20 s share wait and static analysis. At the owner's request the build was installed to the shortcut and packaged as the portable executable.
3. **Fallback:** if the shader folder fails, the cache is off. The decoder order changes only which attempts come first, and Auto still ends in the runtime's full list. The inspector continues to report the runtime's active decoder.
4. **Blocking:** the share wait uses the worker's existing `WaitForMultipleObjects` and stays responsive to commands. The MP4 configuration read happens on the worker after the runtime has started, on a file already pinned for local frame timing, and reads at most the 4 MiB movie box.
5. **Bounds:** the share wait is bounded at 20 s. The shader cache is one folder per runtime build. It held 7 files of about 32 KB in a standalone check. Folders for older runtimes are not pruned (follow-up).
6. **Cancellation:** the deferred share open is cleared on any source replacement, Stop, failure or close.
7. **Protected tests:** none were edited. New tests: `test_player_avc_format.cpp`, `Test-LocalReviewFixes.ps1` with `ReviewFixesWindows.cs`, and `Test-LocalShareHandoff.ps1`. One CMake target was added.
8. **Likely reviewer concerns:**
   - The shader cache reverses the cache-off default that HW-003 kept for its experiment. Its files are parsed by the runtime and the GPU driver, and only the same Windows account can write them.
   - The decoder rule relies on FFmpeg's current H.264 hardware-format list.

## Review handoff
Commands: `scripts/Build-Phase0.ps1` (Release, and Debug `-AddressSanitizer`), `tests/native/New-LocalSettingsObserver.ps1`, then `Test-LocalReviewFixes.ps1`, `Test-LocalShareHandoff.ps1`, `Test-LocalDockControls.ps1` (with and without `-FullscreenTimeline`) and `Test-LocalSelectedShare.ps1`, each with `-Executable <observer> -BinDirectory <pinned ffmpeg> -PrivateDirectory <short temp>`.

The pinned tool folder `lp-m0-tools-*` in Temp has an incomplete CMake share directory. These builds used the identical pinned versions from the `lp-glass-build-*` copy.

Privacy: the camera sample appears only as "camera sample". No private paths are in this folder. TRACEABILITY is not updated. Reviewer verdict and owner approval are pending.
