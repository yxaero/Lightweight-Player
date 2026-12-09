# Review fixes for the 9 December mouse and RTMP work

Scope: two independent read-only reviews of the 9 December working tree (see `WORK_DONE_FOR_CLAUDE_2026-12-09.md`), followed by fixes the owner requested. Release `15F8AAABFA44D545CE72B59723488227E5B114D2874DB9F28E6FBEB3E1DCF87A` on the XPS (Core Ultra 7 355, Windows 10.0.26300), pinned LLVM-MinGW 20250826 and CMake 3.31.8. These fixes have not had an independent review. [Machine-readable report](report.json)

## Handoff claims re-checked before the fixes

- **Build:** a clean Release build of the working tree reproduced the stated native build `44FA1631…`. Release and Debug with AddressSanitizer each passed 40 CTest cases and skipped 2; both skipped tests need an isolated clipboard station.
- **Package:** the portable package matched the stated 37,943,296 bytes and SHA-256 `8E4CAE1F…`. The workspace shortcut opened `44FA1631…`.
- **Suites:** mouse 8/8 with real panel brightness, RTMP paste 6/6, RTMP control 3/3, RTMPS certificates 3/3, gestures 8/8, dock 8/8, fullscreen timeline 10/10, the 28 Nov fixes 4/4 and fine scrub all passed. One fullscreen-timeline case failed once with "Foreign hover target" (another window was under the pointer) and passed 10/10 in two reruns.

## Fixes

| Finding (severity) | Change | Evidence |
|---|---|---|
| A forward right-drag scan that reached the end of a local file left it paused, because keep-open pauses at the end (medium) | The scan records whether playback was running. When it moves back from the end or is released short of it, playback resumes. `keepScanPlaying()` in `main.cpp`. | New case MOUSE-SHUTTLE-END. **Without the fix:** reached 999‰, returned to 794‰, still paused. **With the fix:** returned to 803‰ and kept playing (807‰ 1.2 s later). [without](mouse-gestures-without-fix.json) · [with](mouse-gestures.json) |
| A failed brightness write during a mouse drag switched the gesture to volume with a jump (medium) | Volume fallback happens only while the first panel reading is pending. A later failure ends the gesture and shows "Windows didn't change the brightness". | Code inspection only. A WMI write failure could not be induced on this machine (NOT_TESTED). |
| Invisible characters in copied addresses: no-break, zero-width and ideographic spaces, direction marks, byte-order mark (low) | `invisibleAddressCharacter()`: the clipboard reader trims these at both ends, and `validUrlText` rejects them inside any address, RTMP or HTTP. | Unit cases in `test_player_direct_url.cpp`. |
| The RTMP length bound covered only the path, so a long host plus a token in the app segment could truncate FFmpeg's tcUrl (low) | The whole UTF-8 address plus an explicit 6-byte port must be under 1024 bytes. | Boundary and tcUrl unit cases. The previous path-only boundary test was updated to the stricter rule. |
| Cancel in the URL panel did not cancel a pending paste (low) | `requestedPaste.reset()` in the Cancel callback, as every other source choice already does. | Code inspection. |
| A full wheel notch in the opposite direction could be swallowed by a partial touchpad remainder (low) | A full opposite notch resets the remainder. Small opposite jitter still nets out, as the existing test requires. | New unit case. The existing jitter case is unchanged. |

**Not changed:** these remain open from the reviews.
- A short neutral pause during a fast scan can restart from a stale clock.
- On panels with coarse levels, released-drag state can linger.
- A hung clipboard owner disables paste silently.
- A live-stream audio-device stall is reported as a stream failure.
- `OpenClipboard` has no retry.

## Tests on the final build

| Layer | Result |
|---|---|
| CTest, Release | 40 passed, 2 skipped (isolated clipboard), 0 failed |
| CTest, Debug + AddressSanitizer | 40 passed, 2 skipped (isolated clipboard), 0 failed |
| Mouse gestures (`-CheckPanelBrightness`) | 9/9 PASS, including the new MOUSE-SHUTTLE-END |
| RTMP paste / control / certificates | 6/6, 3/3, 3/3 PASS |
| Gestures + taskbar check, dock, fullscreen timeline, 28 Nov fixes, fine scrub | 8/8, 8/8, 10/10, 4/4, PASS |

The "without fix" build was a scratch copy outside `fixes/` with only `keepScanPlaying()` disabled. Formatting is clean on all changed C++ files.

**Still unverified:**
- physical brightness writes on a second display;
- an actual desktop without a touchscreen;
- public streaming services;
- WAN interruptions.

Project gates are unchanged from the handoff: G0 PASS, full G1 BLOCKED, G2 and G3 NOT_TESTED.

## Delivery

The workspace shortcut now opens `versions\15f8aaabfa44d545-3ea89fe7a4284b25`. `Portable\Lightweight Player.exe` is 37,944,320 bytes, SHA-256 `4980039A32D9517DC78CAAD77A761A26CE9B82CCFEBAF0E550CE06A41F8F8313`. It passed concurrent cold start, playback, and repair of missing and altered cache files. [Package result](single-file.json)
