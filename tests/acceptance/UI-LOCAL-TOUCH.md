# Local player touch controls

Independent preimplementation acceptance for the current Windows preview. Use generated media in a new production window. Read the actual transport state, hit rectangles and accessible controls. The [interaction map](../../docs/KEYBOARD_SHORTCUTS.md) owns gesture semantics. The [overlay acceptance](UI-LOCAL-OVERLAY.md) owns the compact mouse presentation and idle canvas.

| Check | Action and observation |
| --- | --- |
| TC-01 | With a playing video and hidden controls, tap empty video. The first tap only reveals touch controls. Another deliberate single tap on visible empty video toggles once. Repeat from paused. Holding a finger down keeps visible controls available. |
| TC-02 | Inspect touch-mode hit rectangles at normal and narrow supported sizes. Principal buttons and sliders provide at least 40 × 40 DIP effective targets without overlap. The decoder remains identifiable, and file/window commands are reachable without hover. Opening or closing touch controls preserves video geometry. |
| TC-03 | Tap a transport button, change volume, and drag the timeline, holding past the normal idle delay. The intended action runs once, position or volume changes as requested, and playback controls remain usable after release. A drag away, cancellation or interrupted contact must not be interpreted as a fresh tap. |
| TC-04 | Double-tap empty video. Fullscreen toggles once and the pre-gesture playback state survives. Long-press opens the context menu without changing playback. Extra fingers cannot cause independent single-tap actions. Pinch-to-zoom and two-finger pan have their own source-view requirements in the interaction map; record coverage truthfully. |
| TC-05 | Return to mouse and keyboard. Ordinary center motion reveals the compact dock; title controls remain localized. Verify actual mouse click, Space and an arrow command following a touch interaction. |
| TC-06 | Pause on a recognizable generated frame. Pinch outward around an interior point, then drag both contacts together while zoomed. Image landmarks enlarge around the anchor and translate under pan. Minimize zoom again and verify fit, without changing the paused frame, opening a menu or toggling fullscreen. |
| TC-07 | Open a menu with touch and measure a selectable command row. It has at least 40 DIP of usable height. From a zoomed paused frame, use **Fit video to window**, then repeat using Ctrl+0. Both restore the original framing and preserve playback state. |

Record Windows-injected contact tests as L2, naming the input API and source. Physical touch feel, hardware contact behavior and human accessibility remain separate owner checks. Keep build-specific results for each tested gesture and explicitly identify unexercised cases.
