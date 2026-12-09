# Lightweight Player — review handoff for Claude

**9 December 2026 · Windows x64 local preview**

The owner requested two changes today. Mouse users can now adjust volume and brightness and scan through a video by dragging. They can also copy an RTMP live address, open the player, and press **Ctrl+V** to watch. Both changes are in the current single-file EXE.

**Review target.** Use the `fixes` repository containing this file. The changes are in the working tree on top of `f2f59908d45baab59738f43a0169361c3b0ef307`. Run `git status --short` alongside `git diff HEAD` so the review includes new source files, tests and evidence directories.

## Mouse controls and display brightness

| Input over the picture | Intended behavior |
| --- | --- |
| Wheel | Each notch over the picture or volume control changes player volume by 5 percentage points. High-resolution wheel deltas accumulate. Ctrl+wheel still zooms around the pointer. |
| Hold right button and drag vertically | Up raises the level and down lowers it. The starting half selects the control for the entire drag. On a supported laptop panel, left adjusts Windows brightness and right adjusts player volume. Both halves adjust volume on a touchless desktop or a display without usable brightness control. |
| Hold right button and drag horizontally | Right scans forward and left rewinds. Holding the pointer in place keeps scanning. Distance from the starting point sets the rate, up to 64× at half a window width. Release preserves the previous play/pause state. One local-file drag creates one undoable seek. |
| Right click | A stationary click or slight pointer movement opens the existing menu. A committed drag locks its axis and suppresses the menu. |

The review found two defects in the previous brightness implementation. It could read the first active panel and write to multiple panels. A quick touch swipe could also finish before the initial brightness reading arrived and lose its movement. The worker now resolves the display where the gesture began to one matching WMI instance, binds pending work to its monitor and gesture, and reads back the resulting level. Mouse and touch retain their displacement while the initial reading is pending. A separate scan fix samples the current playback clock when leaving the neutral zone, so resuming a drag during playback starts from the current position. [Brightness worker](src/player/screen_brightness.cpp) · [Mouse policy and rate curve](src/player/swipe_level.hpp) · [Seek history](src/player/seek_history.hpp) · [Mouse acceptance criteria](tests/acceptance/UI-LOCAL-MOUSE-GESTURES.md)

## Paste-to-play and RTMP streaming

- **Ctrl+V** on the player or **Paste and play URL** in the menu opens one copied RTMP or RTMPS playback address. Pasting a second valid address switches streams. Invalid text leaves the current video playing. **Ctrl+U** opens the address editor, where Ctrl+V inserts text for review before submission. **Ctrl+Shift+W** disconnects.
- The command works in the Player and Editor shortcut presets. Upgrading preserves an existing custom Ctrl+V assignment. Only an explicit paste requests clipboard text. A worker reads bounded Unicode text, and a later source choice supersedes pending work. [Clipboard reader](src/player/clipboard_address.cpp) · [Shortcut migration](src/player/shortcuts.cpp) · [Command dispatch](src/player/main.cpp)
- RTMP uses the existing pinned mpv runtime with an FLV demuxer and a memory cache. The playback clock shows **Live**, and seeking is disabled for these streams. The URL travels over the inherited control pipe. Titles and errors use generic wording, and remote URLs stay out of resume history. RTMPS verifies certificates. Direct HTTP(S) MP4 links retain the existing WinHTTP download path. [URL validation](src/player/direct_url.cpp) · [Engine](src/player/engine.cpp) · [RTMP acceptance criteria](tests/acceptance/LOCAL-RTMP-PASTE.md)

## What was verified

| Area | Evidence from the XPS |
| --- | --- |
| Mouse | On the same generated clip and harness, the previous build passed 2 of 7 cases and the mouse build passed all 7. Volume went 40 → 73 → 29 on an up/down drag. Offsets of +7%, +32% and −26% of window width produced approximately +1×, +27× and −17× scans. [Mouse review](reports/pr/Local-mouse-gestures/MOUSE_REVIEW.md) |
| Brightness | The production worker identified the XPS internal panel and read its level. Software tests covered touchless-desktop fallback and delayed results. Physical brightness writes, a second display and an actual touchless desktop remain unverified. [Display evidence](reports/pr/Local-mouse-gestures/VERIFICATION.md) |
| Clipboard and playback | The production EXE consumed real Windows clipboard text on an isolated window station. Ctrl+V in the editor only inserted text. On the player it connected to the generated RTMP origin and reported H.264. Six foreground cases covered changing red/blue pictures, stream replacement, invalid paste, close and switching to an HTTP MP4. Foreground keyboard cases used a test-only clipboard reader. The owner's occupied clipboard stayed untouched. [Private-station results](reports/pr/Local-rtmp-paste/private-clipboard.json) · [Foreground input review](reports/pr/Local-rtmp-paste/INPUT_REVIEW.md) |
| Network and parser | All 7 existing HTTP engine cases passed. A silent RTMP origin failed after 12.388 seconds and released the socket and child process. The pinned runtime rejected untrusted and wrong-host certificates and decoded 30 RTMPS frames with a test-only CA. AddressSanitizer completed 2,141,367 generated URL/MP4 parser variations in five minutes. All media endpoints were local test fixtures. [Network verification](reports/pr/Local-rtmp-paste/VERIFICATION.md) |
| Builds | Release and Debug/ASan each recorded 40 passes, zero failures and one skip on the mouse build. The final build recorded 40 passes, zero failures and two skips per configuration. Both skips involved isolated clipboard tests. The new address-reader test passed separately in both configurations on a login that could create a private station. [Mouse build results](reports/pr/Local-mouse-gestures/report.json) · [Final build results](reports/pr/Local-rtmp-paste/report.json) |

## Delivery and remaining review

The final package is `Portable/Lightweight Player.exe` in the parent workspace. It is **37,943,296 bytes**, SHA-256 `8E4CAE1F5EEED4AA9F4456BAF35D20AC359D2B2142A2DE01C2C76E0C15ECC8BA`. Two packaging runs produced this digest. The single-file checks covered concurrent cold launch, playback, and repair of missing or altered cached payloads. The packaging script now defaults to the current verification record. The workspace shortcut opens the matching native build, and the previous native build remains installed for rollback. [Delivery fingerprints](reports/pr/Local-rtmp-paste/delivery.json) · [Package tests](reports/pr/Local-rtmp-paste/single-file.json)

When matching logs to binaries, the seven-case mouse run used the intermediate native build beginning `E06F114B`. The cumulative native build begins `44FA1631`. Both use the same runtime beginning `3EA89FE7`. [Mouse delivery record](reports/pr/Local-mouse-gestures/delivery.json) · [Final delivery record](reports/pr/Local-rtmp-paste/delivery.json)

**Please review these paths first.** Check what happens when capture or focus changes during a scan, when a stale brightness reply arrives after a source switch, and when two paste requests race a close or replacement. Trace a signed stream address from the clipboard through validation, child startup and error handling. Confirm that ordinary local playback and text-field paste retain their existing behavior.

**Known open items from today's audit**

- Zoomed left-button dragging still lacks the documented pan behavior. Dragging away and back to the starting point can also toggle playback.
- The codec-repair picker may recall a cloud-only executable when verifying a selected file. This finding comes from source inspection. A cloud-provider download was not reproduced.
- A temporarily busy clipboard and invalid clipboard text share the same hint. Public streaming-service interoperability and WAN interruptions remain untested.
- Project status is **G0 PASS**, **full G1 BLOCKED** pending D3D debug-layer and live-object evidence, and **G2/G3 NOT_TESTED**. Private distribution still needs the reproducible codec build materials and accompanying notices. [Review of the previous build](reports/pr/Local-mouse-gestures/CODE_REVIEW.md) · [RTMP source review](reports/pr/Local-rtmp-paste/CODE_REVIEW.md)
