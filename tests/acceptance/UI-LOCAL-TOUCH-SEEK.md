# Local player touch seek and title drag

**Status: DRAFT. Written by the implementer and awaiting independent review and owner approval.** It may not count as acceptance until a reviewer approves or rewrites it. The [touch acceptance](UI-LOCAL-TOUCH.md) remains in force. Under the [27 November 2026 owner request](../../docs/DECISIONS.md), its TC-04 double-tap check applies to the middle third.

Use generated video with no audio track in a new production window with an isolated settings profile. Read the window rectangle, the overlay planes' visibility, the transport's Play/Pause label and the seek rail position. Account for playback time that passes during a gesture when playing.

| Check | Action and observation |
| --- | --- |
| TS-01 | With controls hidden, tap the middle, then a side third. Each first tap shows the title bar and the dock together. Playback does not change. |
| TS-02 | With the title bar shown, drag a title text or empty point that hit-tests as caption. The window moves by the drag distance and keeps its size. Repeat with the title drag passthrough disabled in a control build. The window then does not move, which shows the check is sensitive. |
| TS-03 | Double-tap the right third, then the left third. Position changes by +5 s and −5 s (±0.5 s). The Play/Pause state after the gesture equals the state before it. |
| TS-04 | Triple-tap the right third and quadruple-tap the left third within the double-tap time. Position changes by +10 s and −15 s, or stops at the start of the file. Playback state is unchanged. The title shows the running total. |
| TS-05 | Double-tap the middle third. Fullscreen is entered and a second double-tap leaves it. The pre-gesture playback state survives both. |
| TS-06 | After a side streak, wait longer than the double-tap time and tap that side once with controls shown. Playback toggles once and position does not jump. |
| TS-07 | With controls hidden, double-tap a side. The first tap only reveals. The second performs one 5 s step without a playback toggle. |
| TS-08 | On a source that cannot seek (camera or live), a side double-tap shows the existing unavailable message and does not start a streak. |

Record Windows-injected contact tests as L2 and name the input API. Physical touchscreen feel and comfort remain owner L5 checks. Mark cases that were not run as NOT_TESTED.
