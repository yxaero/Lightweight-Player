# Fine scrubbing and fading shortcut hints

Change: variable-rate timeline scrubbing for touch and mouse (moving away from the rail slows the scrub, as in iOS), and a fading hint label for zoom, skip and scrub actions that shows the relevant keyboard shortcut | Issue/gate: owner request, 27 November 2026 | Requirements: [interaction map §4](../../../docs/KEYBOARD_SHORTCUTS.md) (timeline drag, touch); the single command registry supplies key labels through `shortcuts.label()`

**Behaviour**
- **Timeline drag (touch and mouse).** Within 56 DIP of the rail, the thumb follows the pointer. Further away (up or down), the rates are ½ (56–112 DIP), ¼ (112–168 DIP) and ⅛ beyond that, labelled "Half-speed", "Quarter-speed" and "Fine scrubbing". On a band change the position re-anchors, so the thumb never jumps. After a slower band it stays relative, even back at full speed. The first three drags in a run show "Drag up for finer scrubbing". Volume keeps absolute dragging.
- **Hints.** A click-through, non-activating, owned layered popup. It fades in over 140 ms, holds for 1.4 s and fades out over 420 ms. Content: a label, a key chip and an optional trailing word.
  - Zoom: "Zoom 1.5× [Ctrl+0] fit to window" whenever zoom moves beyond fit, from keys, Ctrl+wheel or pinch.
  - Skips: "Forward 5 s [Right] on keyboard" for dock Back/Forward clicks or taps, and side double-tap streaks with the running total. Side streaks no longer use the title notice.
  - Scrub rate changes are shown above the dock.
  - Keyboard-triggered skips show nothing.
  - The hint hides when the window moves or resizes.

| Test | Layer | Status | Observation |
|---|---|---|---|
| `test_player_fine_scrub` | L1 | PASS | Band thresholds in both directions; absolute at full speed; no jump on band change; half and eighth rates; relative continuation after returning; clamping; zero-width rail. |
| CTest | L1 | PASS | 31 passed, 1 skipped (`player_frame_clipboard_isolated`, unchanged). |
| Build | G0 | BLOCKED | Static analysis was outstanding for this historical build.  Release, warnings as errors, clang-format applied. |
| Real-input scrub (mouse and touch), hint visibility and appearance | L2 | BLOCKED | The probe ran while the Windows session was locked (LogonUI running; screen capture failed with "The handle is invalid"). Injected mouse and touch input did not reach the player, so those readings are void. Rerun `scrub-probe` (scratch tool, to be turned into a repository test) in an unlocked session. |
| Physical touch feel | L5 | NOT_TESTED | Owner. |

Self-review: the scrub arithmetic is pure and unit-tested. The hint owns one popup, a DIB sized to its text and a 15 ms timer only while fading. No new engine traffic: a scrub still issues one seek on release. Risks: hint placement over an open panel, and how the bands feel on small windows, where the bar sits near the top of the screen. No protected test changed. Reviewer verdict pending.
