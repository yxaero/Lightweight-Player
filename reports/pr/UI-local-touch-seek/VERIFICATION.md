# Touch seek streaks, title drag and touch reveal

Change: Double-tapping the left or right third steps Back or Forward. Further taps continue the streak. Dragging the title bar moves the window. A touch reveal shows the title with the dock. | Issue/gate: local preview, owner request of 27 November 2026 (no issue ID) | Requirements: [interaction map §4.5](../../../docs/KEYBOARD_SHORTCUTS.md#45-touch-if-the-device-has-a-touchscreen), UI-LOCAL-TOUCH TC-01/TC-04 (middle third), draft UI-LOCAL-TOUCH-SEEK | Owning sections: [DECISIONS](../../../docs/DECISIONS.md), [KEYBOARD_SHORTCUTS §4.5](../../../docs/KEYBOARD_SHORTCUTS.md#45-touch-if-the-device-has-a-touchscreen)

Build: pinned LLVM-MinGW 20250826 (clang 21.1.0), CMake 3.31.8, Ninja 1.13.1. Release `Lightweight Player.exe` SHA-256 `6133F35B428B607EF929867AE9B08239218AD9555BF4408ACF1697BB32088D24` (3,204,096 bytes). Local-settings observer `69D408B5727DDAE7818384E8B8DC86FC0ED426A99986E489CF69641FD1C1C05F`. Original-tree control observer `7445888B5A2B903FBF494E27F0C9684AD39B76098B0B474B2BF766A9279DC47E`. Runtime mpv SHA-256 `3EA89FE7…7C85` (matches the lock). Test script `0D4BEACD…433B`. Windows 10.0.26300, 2560×1600 at 175%.

**Later build.** After these runs, only `engine.cpp` changed: the frame-step watchdog and the escalation fix, reported in [Local-engine-hardening](../Local-engine-hardening/VERIFICATION.md). The thin-bar window trim followed. On the resulting player `9087C31FF00D6A55769D3AA2A8C245834150CCD2727D8D4B4E8E2D4B184349D8`, TS-01–TS-07 passed again: +4.99/+9.75/−5.14/−15.26 s, title drag 160,90 px.

**Process note.** The owner asked for this directly. The criteria in [UI-LOCAL-TOUCH-SEEK](../../../tests/acceptance/UI-LOCAL-TOUCH-SEEK.md) were written by the implementer. They are a **draft** until an independent reviewer approves them. No protected acceptance file was edited. The owner request moves TC-04's double-tap fullscreen to the middle third. That needs reviewer acknowledgement in UI-LOCAL-TOUCH.

| Gate | Status | Evidence / reason |
|---|---|---|
| G0 | BLOCKED | Static analysis was outstanding for this historical build.  Release build with warnings as errors; `clang-format --dry-run` clean on `main.cpp`. CTest 29 passed, 1 skipped (`player_frame_clipboard_isolated`, unchanged environment skip). ASan build not rerun for this change. |
| G1 | BLOCKED | Only the listed draft cases were exercised.  `Test-LocalTouchSeek.ps1`: TS-01–TS-07 PASS on the fixes build. The original-tree control fails every case ([run-original-control.json](run-original-control.json)). |
| G2 | NOT_TESTED | Physical touchscreen feel, palm rejection and latency are owner L5 checks. |
| G3 | NOT_TESTED | — |

| Test ID | Layer / build | Status | Expected vs observed | Log |
|---|---|---|---|---|
| TS-01 | L2, fixes | PASS | Hidden controls, then a tap in the middle and on a side. Title and dock both shown, playback unchanged. | [run-fixes.json](run-fixes.json) |
| TS-02 | L2, fixes | PASS | 160,90 px touch drag on a caption point. Window moved 160,90 px, size unchanged. Sensitivity A/B on a temporary build: with the passthrough disabled, 0,0 px (two runs); enabled, 160,90 px (two runs). | run-fixes.json; A/B console output |
| TS-03 | L2, fixes | PASS | Right ×2 +4.81 s, left ×2 −5.29 s (expected ±5 ±0.6). Playback state unchanged. | run-fixes.json |
| TS-04 | L2, fixes | PASS | Right ×3 +9.81 s, left ×4 −15.26 s (expected +10/−15). Playback state unchanged. | run-fixes.json |
| TS-05 | L2, fixes | PASS | Middle double-tap: 1680×945 → 2560×1600 (monitor) → 1680×945 at the same position. Playback unchanged. | run-fixes.json |
| TS-06 | L2, fixes | PASS | Single side tap after the streak expired. Playback toggled once, position change 0.12 s. | run-fixes.json |
| TS-07 | L2, fixes | PASS | Hidden controls, then a side double-tap. First tap revealed only; one +5.04 s step, playback unchanged. | run-fixes.json |
| TS-08 | — | NOT_TESTED | Needs a camera or live source. | — |
| Control: TS-01–TS-07 | L2, original tree | FAIL (expected) | TS-01: the title stays hidden. TS-02: no caption point. TS-03/04/07: no jump, because double-taps toggled fullscreen. TS-05/06 failed as a cascade. Earlier side double-taps toggled fullscreen, and later taps then landed outside the restored window. They do not show a fullscreen defect in the original. | [run-original-control.json](run-original-control.json) |
| Exploratory probe | L2, fixes | PASS | Three further full runs of the scratch probe gave the same results. One run before the reveal fix showed the title hidden after a tap that toggled playback, which led to the reveal change below. | console output |
| UI-LOCAL-TOUCH TC-02, TC-03, TC-05–TC-07 | — | NOT_TESTED | The reviewer harness from the earlier touch report is not in the repository. TC-05 (mouse after touch) is untouched by code paths that only run in the touch layout, but it was not rerun. | — |

## What changed (`src/player/main.cpp`)

- **Side seeking.** A picture double-tap in the outer thirds dispatches `Back`/`Forward` through the command registry, not fullscreen. It restores the first tap's playback toggle as Section 4.2 requires. Within the double-tap time, a further tap on the same side dispatches another step. The title shows the running total through `feedback()`. An unavailable step (for example, a source that cannot seek) shows the existing reason and ends the streak. `transportStepSeconds` now holds the 5 s step for both the command switch and the total.
- **Title drag.** A touch-synthesized `WM_NCLBUTTONDOWN` with `HTCAPTION` now reaches `DefWindowProc`, so Windows runs its own move loop. Previously every touch-sourced non-client button-down was swallowed. That code was inherited from the original tree.
- **Touch reveal.** In the touch layout, `reveal()` shows the title and the dock together. Before, the dock alone was shown, and any play/pause or canvas change hid the title again. Mouse behavior is unchanged.

## Self-review

1. **Requirements.** §4.5 rows for side double-tap and title drag, recorded as an owner decision. TC-04 now applies to the middle third.
2. **Not run.** TS-08, the remaining UI-LOCAL-TOUCH checks, ASan, and physical touch.
3. **Fallback.** None. A step that is not allowed reports the existing reason.
4. **Blocking.** No new blocking work. Steps use the existing asynchronous engine queue (64-command bound).
5. **Bounds.** Three integers of streak state. Each tap issues one command, so the streak rate is bounded by touch input.
6. **Reset.** `clearContacts()` (new source, DPI change, deactivation, cancel mode) clears the streak.
7. **Protected tests.** None changed. The draft criteria file is new.
8. **What a reviewer may question.**
   - The outer thirds now take over a double-tap that used to mean fullscreen; the owner requested this.
   - Measuring position through the seek rail resolves to about 0.06 s.
   - Injected touch is not physical touch.

## Review handoff

Commands, from an unlocked session:

```powershell
cmake --build <build> ; cmake --build <build> --target resume_ui_observer
$o = tests/native/New-LocalSettingsObserver.ps1 -BuildDirectory <build> -Runtime <build>/runtime/mpv.exe -PrivateDirectory <private>
tests/native/Test-LocalTouchSeek.ps1 -Executable $o -BinDirectory <ffmpeg-bin> -PrivateDirectory <private>
```

Owner next action: approve or adjust the draft criteria, and try the gestures on a physical touchscreen. Optional settings: step length (5 s now; YouTube uses 10 s) and the size of the side zones. Reviewer verdict pending; no self-approval.
