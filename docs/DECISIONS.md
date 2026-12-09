# Consolidation decisions and open items
**Status:** proposed for owner approval; not recorded as accepted ADRs. This pack includes all five source files byte-for-byte in archive/sources. The user requested a complete pack incorporating prior discussion, including the subsequent review of the amendments and shortcut docs. The following modifications are explicit; no new external hardware audit was performed.

**Owner shortcut choice, 26 November 2026.** Tab moves focus to playback controls, including after pointer scrubbing. Caps Lock opens compact video information on the playback surface. Ctrl+I also opens compact information and Ctrl+Shift+I opens detailed information. Windows retains normal Caps Lock behavior in text fields. [Keyboard map](KEYBOARD_SHORTCUTS.md#54-tab) · [Owner shortcut acceptance](../tests/acceptance/LOCAL-INSPECTOR-CAPS-LOCK.md)

## 1. Decisions proposed in this consolidation
| ID | Decision | Origin / reason | Where owned |
|---|---|---|---|
| D01 | Separate HEVC lower risk from AVC High422 critical gate; HEVC Windows path remains unverified; MF exploratory; 3090 expected SW for 4:2:2 | Amendments A2–A4, prior technical review | PRODUCT_SPEC §5, PHASE_0 |
| D02 | Compare built-in Windows Media Player, stock mpv, PotPlayer, software; no presumed efficiency leader | A4 + prior review | OWNER_RUNBOOK §3 |
| D03 | Visual overlay inside same top-level window; separate video/UI composition candidate, fixed-function Eco vs precision shader candidate | Prior review; no requirement of same swap chain | ARCHITECTURE §4 |
| D04 | Extra history 64/128/256 MiB for Eco/Balanced/Reference; actual allocated bytes, separate DPB, measure | Prior review recommended smaller budgets; replaces amendment 192/512 MB | ARCHITECTURE §6 |
| D05 | Sony sidecar/proxy association; source provenance; coded signal color tags not blindly overridden; LUT suggestion only | A6 + clarification | PRODUCT_SPEC §10.3 |
| D06 | Real-world speed = capture/encoded rate when actual conforming is proven; 120→24 = 5×; ordinary native 120p = 1×; unsupported >8× reported | Prior review correction | PRODUCT_SPEC §4.2; KEYBOARD_SHORTCUTS §3.3 references |
| D07 | Player/Editor presets, J/K/L/I/O, Ctrl+S file, Ctrl+C clipboard, Tab context; reserve AI combos; wheel over picture or volume control adjusts player volume (owner request, 9 Dec 2026) | Keyboard v1.2 with owner mouse update | KEYBOARD_SHORTCUTS |
| D08 | Restore recorded pre-click state only if first action changed it and no superseding command; no blind toggle on reveal-only tap | Prior review correction; extra generation safety | KEYBOARD_SHORTCUTS §4.2 |
| D09 | Shared half-open range; invalid active range suspends; EOS boundary includes final frame; trim P1 Fast first, Exact only after open-GOP/consumer tests; no unqualified end-accuracy guarantee | A/B amendments + prior review | PRODUCT_SPEC §4.3/10.4 |
| D10 | M2 private V0.5 narrowed review build, all P0 still V1.0; M3 includes network and full fidelity, M5 AI | A5 and subsequent sequencing | ROADMAP |
| D11 | License/distribution before Phase 1; optional test encoders separate; no legal clearance implied | A8 | SECURITY_AND_RELEASE |
| D12 | Separate implementer, independent acceptance/review, owner L3/L4/L5; fixed statuses, protected tests, portable core, WARP only L2 | Self-check original | SELF_CHECK_METHODOLOGY |
| D13 | Developer-only test automation channel with ACL/nonce; externally observe release-mode network; sanitization of metadata/hash consent; protect acceptance tests via branch controls where possible | Additional proposed security hardening; original allowed test-mode in all builds and raw metadata | SECURITY_AND_RELEASE / SELF_CHECK_METHODOLOGY |
| D14 | Single owning document per topic; originals preserved, amendments incorporated and retired from active instruction | A9 and user request | README |
| D15 | Provisional bounded workers/network/cache defaults; review when real bitrates and memory measured | Additional engineering proposal | ARCHITECTURE §6 |
| D16 | 48 keyboard acceptance cases (44 original + 4 additional correction tests); additional hardware/security/UX tests and 54-row traceability plan | Consolidation expansion, not executed evidence | KEYBOARD_SHORTCUTS, TEST_PLAN, TRACEABILITY |

## 2. Owner decisions required
| Decision | When | Current state |
|---|---|---|
| Actual source formats, card structure and representative clips | M0 first | Missing real inventory; don't infer |
| Actual driver/API and backend A/B/C/D per profile, presentation candidate | M0 gate | NOT_TESTED |
| First working player audience and codec packaging | Before M1 | On 2026-11-26 the owner chose private sharing and a reproducible codec build bundled with the player and its notices. The exact runtime, build options and redistribution terms still require review and owner approval. [Packaging requirements](SECURITY_AND_RELEASE.md) |
| Final app name/icon, default AC/battery profile, caption layout/visual design, auto-advance | Before related UI issue | OPEN |
| Initial budgets and measured thresholds; no quality loss for power | M0/M2 | Proposed, validate |
| Shortcut layout alternatives/AltGr, Editor Up/Down and A/B, immediate click feel, reverse shuttle | M1/M2 | Proposed defaults; user feedback |
| Which Sony metadata fields and proxy layouts work, real-time playback limit | M2/M3 | Require real files |
| Export destination/name, sidecar writer, consumer compatibility and Exact default, V1.0 vs V1.1 trim | Before TRIM-001 | Fast first proposed; remaining OPEN |
| Supported output HDR/ICC and exclusive/passthrough modes, actual devices | M3 | Platform-gated |
| NPU runtime/model/languages/packaging, actual ASR/translation quality and latency | M5 | OPEN; API availability recheck |
| Scope exceptions, release claims and supported hardware matrix | M4 | Owner sign-off only |

## 3. Evidence limits and change process

**Owner request, 26 November 2026.** Take advantage of adaptive sync on capable displays. Phase 0 provides an explicit windowed VRR presentation comparison on generated video. The future player preference is specified in [Scaling and motion](PRODUCT_SPEC.md#72-scaling-and-motion). The backend and release decisions remain with the owner.

**Owner request, 26 November 2026.** Build a working interface now. The local Windows preview embeds the pinned stock player previously used for diagnostics, with an in-canvas window and transport. The owner’s request advances this interface for local use. Engine selection for distribution and M0 approval remain open. [Preview acceptance](../tests/acceptance/UI-LOCAL-PLAYER.md)

**Owner overlay preference, 26 November 2026.** Use minimal space at the bottom center of the picture. The preview groups transport and observed codec information in a dock sized to its contents. Hovering the top edge reveals the title and window buttons. The inactive video extends to the top edge. [Overlay acceptance](../tests/acceptance/UI-LOCAL-OVERLAY.md)

**Owner touch request, 26 November 2026.** A finger tap expands the existing bottom-center dock with larger buttons, seek and volume targets. The touch layout uses the tap, double-tap, long-press, pinch and pan gestures in the keyboard and pointer map. Mouse movement restores the compact dock. [Touch acceptance](../tests/acceptance/UI-LOCAL-TOUCH.md)

**Owner touch request, 27 November 2026.** Make touch work like a phone video player. Dragging the title bar moves the window. A double-tap on the left or right side steps back or forward, and further taps continue the streak. A double-tap in the middle keeps fullscreen. A tap shows the title bar with the dock. This changes the double-tap row of the interaction map for the outer thirds, which TC-04 previously covered as fullscreen. TC-04 now applies to the middle third. [Interaction map §4.5](KEYBOARD_SHORTCUTS.md#45-touch-if-the-device-has-a-touchscreen) · [Draft acceptance](../tests/acceptance/UI-LOCAL-TOUCH-SEEK.md)

**Owner requests, 27 November 2026 (later).**
- **Auto decode.** Auto should use hardware whenever a proven hardware path exists. The preview offers the runtime its default selection followed by Intel Quick Sync copy-back. [Decoder policy and evidence scope](../reports/pr/Local-decode-auto/VERIFICATION.md)
- **Fine scrubbing.** iOS-style fine scrubbing on the timeline for touch and mouse.
- **Shortcut hints.** Short fading hints that show the shortcut after zoom and skip actions. [Scrub and hint report](../reports/pr/UI-fine-scrub-hints/VERIFICATION.md)

**Owner window-edge choice, 27 November 2026.** Remove thin black bars around a normal window. When something other than the player's own edge drag resizes a restored window and leaves bars of at most 5%, the window trims to the picture. Snap, maximize and fullscreen keep their Windows bounds, consistent with [§3.4](PRODUCT_SPEC.md#34-native-window-behavior). The backdrop stays black and the corners stay rounded. Double-tap skipping stays at 5 s per tap, and quick extra taps add 5 s each.

**Owner dock correction, 26 November 2026.** Keep one compact bottom-center dock from launch through playback. The dock reserves space for timestamps and the active codec. Media state changes update the text and available actions within those slots. Touch retains its taller targets. [Dock acceptance](../tests/acceptance/UI-LOCAL-DOCK.md)

**Owner milestone choice, 26 November 2026.** Keep new player features in milestone order. Frame capture follows CAP-001 in M2. Expanded subtitle controls and the shortcut editor follow in M3. The existing local preview remains available for verification. [Roadmap](ROADMAP.md#ordered-implementation-backlog) · [Frame capture criteria](../tests/acceptance/CAP-001.md)

**Owner request, 26 November 2026.** Show H/W or S/W and the exact codec of the playing video on an in-canvas button. UI-002 includes it in M2. Opening the button exposes decoder details and the existing decode preferences. [Video decoder button](PRODUCT_SPEC.md#video-decoder-button)

**Owner request, 26 November 2026.** Add a PotPlayer-style way to check a connected camera. [PRODUCT_SPEC §4.6](PRODUCT_SPEC.md#46-live-camera-preview) defines a live preview inside the player. The proposed default is the webcam binding in PotPlayer's installed menu, `Ctrl+J`. The player's existing `Ctrl+W` command closes the current source, including a camera preview. CAM-001 is planned with expanded local playback in M3.

**Owner shortcut selection, 26 November 2026.** The owner chose **Open the camera chooser** for Ctrl+W. This supersedes the earlier proposed binding. Ctrl+J also opens the chooser. Ctrl+Shift+W and the menu close the active file or camera. Selecting a device starts its preview. [Keyboard map](KEYBOARD_SHORTCUTS.md)

**Owner preference, 26 November 2026.** Put the title bar and Close button inside the playback screen. [PRODUCT_SPEC §3.4](PRODUCT_SPEC.md#34-native-window-behavior) specifies their placement for the planned player UI.

**Owner scheduling request, 26 November 2026.** Continue GPU-independent work from M1 through M4 in the local preview while the external GPU is unavailable. Exercise software features on generated local media. The hardware comparison, distribution engine decision and release sign-off keep their existing acceptance gates.

**Owner window-sizing request, 26 November 2026.** The normal player window defaults to 16:9 and follows the video's displayed shape when opening media and dragging its borders. [Window behavior](PRODUCT_SPEC.md#34-native-window-behavior)

**Owner request, 26 November 2026.** Make playback codec updates easy. [PRODUCT_SPEC §13.1](PRODUCT_SPEC.md#131-updating-playback-codecs) describes a single Settings entry point, version feedback and restore. [REL-UPDATE-001](ROADMAP.md#ordered-implementation-backlog) schedules it with release packaging. Re-estimate the issue once the playback engine and package format are known. Delivery through an explicit online check or a local update file is open. The existing offline policy applies until a delivery choice is recorded.

No original Sony media or ffprobe/MediaInfo report, runtime logs, implementation repository, target-device measurements, legal decision or independent acceptance results provided. Do not advertise hardware/energy superiority. Inherited references need revalidation when pinned; scope/estimates are proposals. Record a change in this file and ADR if architectural, update owning document + TRACEABILITY, reviewer approves affected tests before code; preserve old decision for audit. Archive files remain unchanged.
