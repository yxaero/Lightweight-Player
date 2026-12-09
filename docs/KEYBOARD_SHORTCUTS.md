# Keyboard Shortcuts & Input Interaction Specification

**Project:** Lightweight Windows Media Player
**Document:** `KEYBOARD_SHORTCUTS.md`
**Version:** 1.3 (consolidated proposed baseline)
**Status:** Proposed implementation specification
**Platform:** Windows 11, native desktop application
**Supersedes:** archived keyboard v1.1/v1.2 and old product-spec binding table
**Companion documents:** PRODUCT_SPEC.md v1.2, ARCHITECTURE.md, ROADMAP.md, SELF_CHECK_METHODOLOGY.md

---

## 0. Changes from archived v1.1/v1.2

| # | Change | Reason |
|---|---|---|
| 1 | This document is now the only source of truth for bindings and input behavior. What each command does (capture formats, loop semantics, inspector fields, trim export) is defined in the product specification and only referenced here as `[PS §x]`. | v1.1 and the product spec disagreed on several bindings; duplicated feature text drifts. |
| 2 | Two built-in presets: **Player** (default) and **Editor**. | The core user reviews camera footage and often has NLE muscle memory. |
| 3 | Added **J/K/L shuttle** and **I/O in/out** to both presets. | The universal convention in Resolve, Premiere and Final Cut. |
| 4 | Subtitle and audio delays moved from `J/N`, `Shift+J/N` to the **bracket family**: `Ctrl+[ ] \` and `Ctrl+Shift+[ ] \`. | Frees J/K/L. Brackets now consistently mean "nudge": speed, subtitle delay, audio delay. |
| 5 | Bookmarks moved from `K` / `Shift+K` to `Ctrl+B` / `Ctrl+Shift+B`. | Frees K. |
| 6 | Reserved AI bindings moved from `L` / `Shift+L` / `Alt+L` to `Alt+C` / `Alt+T` / `Alt+B`. | Frees L. These were still reserved commands, so moving them costs nothing. |
| 7 | Inspector alternate moved from `I` to `Ctrl+I`; detailed info from `Shift+I` to `Ctrl+Shift+I`. | Frees I for the in-point. |
| 8 | Restored `Ctrl+Y` (redo seek) and `Alt+Enter` (fullscreen). | Required by PLAY-08; Alt+Enter is the standard Windows player convention. |
| 9 | Speed ladder: removed 0.125×, added 0.2× and 0.4×. | 0.2× and 0.4× are convenient slow-motion viewing rates for native high-frame-rate footage; they do not restore capture-time playback for clips conformed to 24p. |
| 10 | Single click toggles play/pause **immediately**; a double-click restores the pre-click play state if the first click changed it, then toggles fullscreen. | Waiting out the double-click time adds about 500 ms of lag to every click with default Windows settings. |
| 11 | Mouse clicks on overlay buttons no longer take keyboard focus. | Otherwise Space re-activates the last clicked button instead of pausing. |
| 12 | Explicit Alt / menu-mode handling. | A bare Alt tap otherwise swallows the next key, and unhandled Alt+letter combinations beep. |
| 13 | IME composition is disabled only while the playback surface owns keyboard focus. | With a Chinese/Japanese IME active, single-letter shortcuts would otherwise open an IME composition window. |
| 14 | Added touch, touchpad pinch, pan-on-drag when zoomed, wheel over the volume control, and mouse side buttons. | Missing in v1.1; the XPS 13 has a precision touchpad and may have a touchscreen. |
| 15 | Key identity policy decided: bind by virtual-key code, display key names from the active layout. | v1.1 left this open. |
| 16 | Added trim bindings (`Ctrl+T`, `Ctrl+E`, `Shift+I`, `Shift+O`). | New P1 trim feature [PS §10.4]. |

---

## 1. Purpose and principles

This document defines default keyboard bindings, mouse/touchpad/touch interaction, input contexts, focus rules, customization, and the command-dispatch architecture. It can be handed directly to Codex as an implementation brief.

### 1.1 Design goals

- Nearly all routine playback operations work without revealing the on-screen controls.
- Every control, menu, playlist and inspector stays inside the video window.
- Familiar media-player shortcuts work by default. NLE conventions (J/K/L, I/O) are available without remapping.
- Windows text editing, accessibility, IME and system shortcuts are never broken.
- Accidental actions from precision touchpads, high-resolution wheels and touch are avoided.
- Bindings are fully customizable, with presets, conflict detection, reset, import and export.
- Input handling is event-driven. No polling, no redraws while hidden, no background decoding caused by input alone.

### 1.2 Notation

- `Ctrl`, `Shift`, `Alt` are the standard Windows modifiers. `Left/Right/Up/Down` are arrow keys.
- Punctuation is shown in US notation. Bindings are stored as virtual-key codes (Section 6), so `[` means "the key that is `VK_OEM_4`", not the character `[`.
- A slash between keys means alternative bindings, not a sequence. `K+L` means "hold K, press L".
- Shortcuts apply only while the player window is focused. No global hotkeys by default.
- A shortcut runs only when its feature is available and the current input context allows it.

### 1.3 Document boundary

| This document owns | The product specification owns |
|---|---|
| Which input triggers which command, in which context | What the command does |
| Repeat policy, feedback timing, focus behavior | Capture formats and color policy [PS §10.1] |
| Presets, customization, conflict rules | A–B loop semantics [PS §4.3], trim/export behavior [PS §10.4] |
| Input-related acceptance tests | Inspector contents [PS §10.2], speed limits [PS §4.2] |

`[PS §x]` refers to `PRODUCT_SPEC.md`; `[ARCH §x]` refers to `ARCHITECTURE.md`; `[ROADMAP]` refers to `ROADMAP.md`. Historical amendments are incorporated, not live references.

---

## 2. Presets

The persisted configuration is a **preset name plus user overrides** (Section 7). The two built-in presets share most bindings; only these differ:

| Input | Player preset (default) | Editor preset |
|---|---|---|
| `Left` / `Right` | Seek −/+ 5 s | Previous / next frame |
| `Shift+Left` / `Shift+Right` | Seek −/+ 1 s | Seek −/+ 1 s |
| `Ctrl+Left` / `Ctrl+Right` | Seek −/+ 30 s | Seek −/+ 5 s |
| `Alt+Left` / `Alt+Right` | Unbound | Seek −/+ 30 s |
| `,` / `.` | Previous / next frame | Previous / next frame |
| Single click on video | Play / pause | Play / pause |

Everything else in Section 3 applies to both presets. Future presets ("PotPlayer-like", "mpv-like") are optional and must not claim exact compatibility unless verified.

---

## 3. Default bindings

Command IDs are stable and independent of localized labels.

### 3.1 Playback and seeking

| Shortcut | Command ID | Function | Repeat |
|---|---|---|---|
| `Space` | `playback.toggle` | Play / pause | No |
| `Left` / `Right` | `seek.backward.short` / `seek.forward.short` | Seek −/+ 5 s (Player preset) | Coalesced |
| `Shift+Left` / `Shift+Right` | `seek.backward.fine` / `seek.forward.fine` | Seek −/+ 1 s | Coalesced |
| `Ctrl+Left` / `Ctrl+Right` | `seek.backward.long` / `seek.forward.long` | Seek −/+ 30 s (Player preset) | Coalesced |
| `Home` | `seek.start` | Go to start of seekable range | No |
| `End` | `seek.end` | Go to last displayable frame | No |
| `,` / `.` | `frame.previous` / `frame.next` | Pause, then step one presentation frame | Controlled |
| `Ctrl+G` | `seek.goto_timecode` | In-canvas time / timecode entry | No |
| `Ctrl+Z` | `seek.undo` | Return to the position before the last explicit seek | Controlled |
| `Ctrl+Y` / `Ctrl+Shift+Z` | `seek.redo` | Redo an undone seek | Controlled |
| `R` | `loop.file.toggle` | Repeat current file | No |

Input rules:

1. Seeking preserves the current playing/paused state. Only frame-step commands pause.
2. The arrow keys seek by time in the Player preset even when paused; `,` and `.` are always the frame-step keys.
3. Repeated seeks coalesce while the engine is busy; the latest target wins.
4. On non-seekable sources, seek, frame-step and loop commands are disabled or limited to the real DVR range. An explicit press shows a short reason.

### 3.2 Shuttle (J/K/L)

| Shortcut | Command ID | Function |
|---|---|---|
| `L` | `shuttle.forward` | Paused or reversing → play forward at 1×. Already playing forward → next shuttle step (1× → 2× → 4× → 8×). |
| `K` | `shuttle.stop` | Pause. If shuttle raised the speed, restore the speed that was active before shuttling began. |
| `J` | `shuttle.reverse` | Playing forward above 1× → previous shuttle step. Otherwise → reverse playback (−1×, −2×, −4×, −8×) **if the backend supports it for this source**. |
| `K+L` (hold K, press L) | `frame.next` | Step one frame forward (NLE convention). |
| `K+J` (hold K, press J) | `frame.previous` | Step one frame backward. |

Shuttle rules:

- Shuttle speeds bypass the speed ladder but use the same speed display.
- Reverse playback is capability-gated. True reverse on Long GOP 4K is expensive and may be unavailable in V1. When unavailable, `J` falls back to `seek.backward.fine` per press (controlled repeat), and shows "Reverse playback unavailable for this source" once per source.
- Speeds the source or machine can't sustain follow [PS §4.2]: report the effective speed and dropped frames; never fake smoothness.
- While `K` is held, `J`/`L` key repeat produces controlled frame stepping.

### 3.3 Speed

| Shortcut | Command ID | Function |
|---|---|---|
| `[` | `speed.decrease` | Decrease by 0.1× |
| `]` | `speed.increase` | Increase by 0.1× |
| `\` | `speed.reset` | Return to 1.0× without seeking or resetting the view |

- Ordinary steps use tenths of normal speed from 0.1× through 8.0×, with an additional 0.05× minimum. From a custom rate, step to the next supported value in the requested direction. Further steps at either limit keep the current rate.
- Click or tap the speed in the dock or over the picture to open the speed chooser. Use **−10%**, **+10%** or **Normal speed**. The chooser displays the applied rate and stays open for repeated adjustments. The dock speed button and the chooser buttons accept Tab, Enter and Space. **Done** or Escape returns focus to the dock speed button. J/K/L use the shuttle steps in §3.2.
- 0.20×/0.25× on native 120p and 0.40×/0.50× on native 60p produce useful slow-motion rates (24/30 presented source frames per second if supported). A clip already conformed to 24p is different; the capture-time restoration formula and eligibility are defined in [PS §4.2].
- The speed menu offers custom numeric input. Where trustworthy capture-rate metadata exists [PS §10.3], it also offers a "Real time (capture rate)" entry, showing the computed rate and whether it is supported. No default key. Never label a clamped or unsupported speed as real-time.
- Show the speed briefly after a change. Keep it visible while the overlay is visible or the speed is not 1.0×.
- Pitch, audio and frame behavior follow [PS §4.2]. No frame interpolation.

### 3.4 Range: loop, in/out, trim

The A–B loop and the trim range share **one range model** (start marker, end marker) [PS §10.4 B2]. Different keys set the same markers with different side effects.

| Shortcut | Command ID | Function |
|---|---|---|
| `A` | `loop.ab.set_start` | Set range start at the current frame |
| `B` | `loop.ab.set_end` | Set range end; enable looping if the range is valid |
| `Shift+B` | `loop.ab.toggle` | Enable/disable looping without deleting markers |
| `Ctrl+L` | `range.clear` | Disable looping and remove both markers |
| `I` | `range.set_in` | Set range start **without changing loop state** |
| `O` | `range.set_out` | Set range end **without changing loop state** |
| `Shift+I` | `range.goto_in` | Seek to range start |
| `Shift+O` | `range.goto_out` | Seek to range end |
| `Ctrl+T` | `trim.mode.toggle` | Show/hide trim handles on the timeline |
| `Ctrl+E` | `trim.export` | Open the in-canvas export panel for the current range |

Input rules:

- Markers are taken from the currently presented frame's timestamp, never from wall-clock time.
- An invalid range (end ≤ start, or one marker missing) never enables looping or export; suspend an active loop if the new range is invalid, with brief feedback. Markers are not silently swapped. Out is exclusive; provide an explicit end-of-media boundary in the trim UI.
- In trim mode, `Esc` exits trim mode before exiting fullscreen (Section 5.2).
- `Ctrl+E` with no valid range shows "Set in and out points first (I / O)".
- Loop semantics are in [PS §4.3]; export behavior is in [PS §10.4].

### 3.5 Bookmarks

| Shortcut | Command ID | Function |
|---|---|---|
| `Ctrl+B` | `bookmark.add` | Bookmark the current frame position |
| `Ctrl+Shift+B` | `bookmark.manager.toggle` | Open/close the in-canvas bookmark panel |

### 3.6 Frame capture

| Shortcut | Command ID | Function |
|---|---|---|
| `Ctrl+S` | `capture.file.clean` | Save the current frame, no subtitles or UI |
| `Ctrl+C` | `capture.clipboard.clean` | Copy the current frame, no subtitles or UI |
| `Ctrl+Shift+S` | `capture.file.subtitles` | Save the frame with visible subtitles |
| `Ctrl+Shift+C` | `capture.clipboard.subtitles` | Copy the frame with visible subtitles |

Input rules (capture behavior is in [PS §10.1]):

- Capture commands never auto-repeat. Holding the key produces exactly one capture.
- The captured frame is the frame presented when the key went down.
- When a text field or selectable text has focus, `Ctrl+C` and `Ctrl+Shift+C` keep their normal copy behavior.
- Feedback is a short non-modal toast, never included in the capture.

### 3.7 Files and playlist

| Shortcut | Command ID | Function |
|---|---|---|
| `Ctrl+O` | `media.open_file` | Native file picker |
| `Ctrl+W`, `Ctrl+J` | `media.open_camera` | Open the camera chooser. Selecting a video input starts its live preview. |
| `Ctrl+Shift+O` | `media.open_folder` | Open a folder as a media sequence |
| `Ctrl+U` | `media.open_url` | In-canvas URL entry |
| `Ctrl+V` on the player | `media.paste_url` | Open one copied RTMP/RTMPS live playback address or direct HTTP(S) MP4. Pasting in an editable field inserts text. An existing custom binding takes precedence when upgrading. |
| `Page Up` / `Page Down` | `media.previous` / `media.next` | Previous / next file |
| `Ctrl+P` | `playlist.toggle` | In-canvas playlist |
| `Ctrl+Shift+W` | `media.close` | Close the current media and keep the player open. |
| `Alt+F4` | (native) | Standard window close |

Navigation behavior (natural sort, exclusion of Sony proxies/XML, no silent wrap) follows [PS §4.5] and [PS §10.3].

### 3.8 Window and view

| Shortcut | Command ID | Function |
|---|---|---|
| `F` / `F11` / `Alt+Enter` | `window.fullscreen.toggle` | Toggle fullscreen |
| `Esc` | `ui.dismiss` | Dismiss in priority order (Section 5.2) |
| `T` | `window.topmost.toggle` | Always on top |
| `P` | `window.compact.toggle` | Compact (picture-in-picture style) window |
| `Z` | `view.pixel_1to1.toggle` | 1:1 pixel view ↔ fit |
| Number row `1` / `2` / `3` / `4` / `5` | `window.size.normal` / `window.size.half` / `window.size.one_and_a_half` / `window.size.double` / `window.size.fit_screen` | Window size at 100%, 50%, 150%, 200% of display dimensions, or largest aspect-correct size in the monitor work area. Applies to both presets. |
| `Ctrl+=` / `Ctrl+-` | `view.zoom.in` / `view.zoom.out` | Keyboard zoom around the view center |
| `Ctrl+0` | `view.reset` | Fit to window, centered |
| `Ctrl+Shift+Arrows` | `view.pan` | Pan a zoomed view by keyboard |
| `H` | `ui.visibility.toggle` | Clean video-only view ↔ normal auto-hide |

- Keyboard zoom and pan make the view fully usable without a pointer (accessibility).
- `H` never hides a modal prompt, a text field, the focus indicator or a critical error.

### 3.9 Audio

| Shortcut | Command ID | Function | Repeat |
|---|---|---|---|
| `Up` / `Down` | `audio.volume.increase` / `.decrease` | Player volume ±5 points (0–100%) | Controlled |
| `M` | `audio.mute.toggle` | Mute / unmute | No |
| `Shift+M` | `audio.track.next` | Cycle audio track | No |
| `Ctrl+Shift+[` | `audio.delay.earlier` | Audio −100 ms | Controlled |
| `Ctrl+Shift+]` | `audio.delay.later` | Audio +100 ms | Controlled |
| `Ctrl+Shift+\` | `audio.delay.reset` | Audio delay to 0 | No |

Sign convention: positive delay = audio later. In exclusive or passthrough modes without software volume, the volume commands are disabled or explained, never silently applied [PS §8].

### 3.10 Subtitles and optional AI captions

| Shortcut | Command ID | Function |
|---|---|---|
| `C` | `subtitle.visibility.toggle` | Show / hide subtitles |
| `Shift+C` | `subtitle.track.next` | Cycle subtitle track |
| `Ctrl+Shift+T` | `subtitle.open_external` | Load a subtitle file |
| `Ctrl+[` | `subtitle.delay.earlier` | Subtitles −100 ms |
| `Ctrl+]` | `subtitle.delay.later` | Subtitles +100 ms |
| `Ctrl+\` | `subtitle.delay.reset` | Subtitle delay to 0 |
| Unbound | `captions.system.guide` | Open Windows Live Captions guidance from the Subtitles menu |
| Unbound | `subtitle.position.raise` / `subtitle.position.lower` / `subtitle.position.reset` | Raise, lower or restore subtitle placement |
| `Alt+C` | `ai.captions.toggle` | *Reserved:* local AI captions |
| `Alt+T` | `ai.translation.toggle` | *Reserved:* local translation |
| `Alt+B` | `ai.bilingual.toggle` | *Reserved:* bilingual presentation |

- Visibility, track selection and AI generation are independent states.
- Until the AI module is installed, the reserved bindings only show "Not available". They never start a download, open a microphone, make a network request or start inference.
- `Win+Ctrl+L` (Windows Live Captions) is never bound or intercepted.

### 3.11 Inspector, help, settings, focus

| Shortcut | Command ID | Function |
|---|---|---|
| `Caps Lock` (playback surface) / `Ctrl+I` | `inspector.toggle` | Compact video information |
| `Ctrl+Shift+I` | `inspector.details.toggle` | Detailed media information panel |
| `Ctrl+,` | `settings.open` | Settings |
| Unbound | `decode.menu.open` | Open the in-canvas video decoder menu |
| Unbound | `decode.preference.set` | Apply the preference selected in the decoder menu or Settings [PS §5.3] |
| `F1` | `help.shortcuts.open` | Searchable shortcut reference |
| `F6` / `Shift+F6` | `ui.focus.next_region` / `.previous_region` | Move focus between the video surface and UI regions |

Inspector contents and sampling rules: [PS §10.2].

### 3.12 Never bound by default

`Win+*` combinations, `Win+Ctrl+L`, `Alt+Tab`, `Alt+Space` (window menu), `Ctrl+Alt+*` (AltGr on many layouts), and `F10` (stays inert; see Section 5.6). The shortcut editor warns when a user tries to bind these.

---

## 4. Mouse, touchpad and touch

### 4.1 Mouse

| Input | Behavior |
|---|---|
| Left click on video | Play / pause, **immediately** on button-up (Section 4.2) |
| Double left click on video | Toggle fullscreen; restore pre-click state if the first click changed it |
| Right click on video | In-canvas context menu |
| Middle click | Unbound by default (configurable) |
| Back / Forward side buttons (XButton1/2) | Seek −/+ 5 s (configurable) |
| Drag on video, view zoomed in | Pan (Section 4.3) |
| `Ctrl` + drag on video | Pan (alias, any zoom level above fit) |
| Drag in the top band | Move window (native semantics) |
| Drag on video at fit size, windowed | Move window (Windows' own move loop, owner change 29 Nov 2026). A press-release without movement is still a click. No effect in fullscreen. |
| Wheel over video or the volume control | Change player volume by 5 percentage points per detent. Partial detents accumulate. |
| Hold the right button on the picture and drag vertically | Up raises the level and down lowers it. The starting half determines the control for the gesture. Left adjusts the Windows brightness of a controllable built-in panel. Right adjusts player volume. Either side adjusts volume if brightness is unavailable. |
| Hold the right button on the picture and drag horizontally | Scan forward to the right or rewind to the left. Distance from the starting point controls the rate. Holding the pointer in place continues scanning. Release to finish with the previous play/pause state. |
| Wheel over a playlist, inspector, menu or settings | Normal scrolling |
| `Ctrl+Wheel` over video | Zoom around the pointer |
| Hover / drag / release on timeline | Preview / live preview / committed accurate seek [PS §4.4] |
| Drag on timeline, then move up or down away from it | Slower scrubbing: ½ beyond 56 DIP, ¼ beyond 112 DIP, ⅛ ("Fine") beyond 168 DIP, without jumping. Same for touch. |
| Drag trim handles (trim mode) | Move range start/end with frame snapping |
| Click on a visible control | Run that control's command only; never also toggles the video |
| Drop files | Open media, folder or playlist |

An ordinary right click still opens the context menu. A committed right-button drag keeps its original axis until release. On a desktop or workstation without a ready touchscreen, both halves control volume. A laptop can use brightness with a mouse even if it has no touchscreen.

### 4.2 Click and double-click arbitration

- A click counts only below system drag thresholds, within the video surface and with matching pointer/session IDs.
- On the first button-up, apply the configured `clickAction` immediately; record original desired play state, media generation, whether a playback action was actually issued, and its command sequence number.
- If a second click qualifies using system time/rectangle and the same target, consume it, toggle fullscreen, and restore the recorded state with an idempotent `setPaused(originalPaused)` only if the first click changed playback and no intervening independent playback command or file change superseded it. Do not enqueue a blind second toggle. Serialize state commands so late completion cannot undo a newer action.
- If first click only revealed controls or clickAction is `none`, never change playback on double-click. Touch uses its own reveal-only first tap policy (4.5). Ignore drag and capture-loss sequences.
- A brief pause/resume may occur with immediate single-click. Verify no audible pop, unexpected seek/rebuffer or lost state. A delayed-single-click or showControls alternative remains user-configurable if the owner dislikes the behavior.
- `clickAction`: `playPause` (default) | `showControls` | `none`; double-click fullscreen remains independent.

### 4.3 Drag when zoomed

- When the view is zoomed beyond fit, a plain left-drag on the video pans. A press-release without movement is still a click.
- At fit or smaller, a plain drag moves the window once it passes the system drag distance (owner change, 29 Nov 2026; this replaces "a plain drag does nothing"). Fullscreen drags do nothing.
- Pan is clamped so the image can't be lost completely.

### 4.4 Precision touchpad

- Two-finger vertical scroll over the video changes player volume when the touchpad sends wheel input.
- Pinch: Windows delivers precision-touchpad pinch to most apps as `Ctrl+Wheel` by default, so it should map to zoom automatically. **Verify on the XPS 13.** If the app later adopts DirectManipulation, keep the same zoom semantics.
- One-finger click-drag when zoomed: pan (Section 4.3).
- Three- and four-finger gestures belong to Windows and are never intercepted.

### 4.5 Touch (if the device has a touchscreen)

| Gesture | Behavior |
|---|---|
| Tap with controls hidden | Reveal controls only (title bar and dock together, since touch has no hover). Never pauses. |
| Tap on empty video with controls visible | Play / pause |
| Double-tap in the middle third | Toggle fullscreen (state restoration only if the first tap changed playback, Section 4.2) |
| Double-tap in the left or right third | `Back` / `Forward` once (5 s), with the same state restoration. Each further tap on that side within the double-tap time continues the streak with another step, and the title shows the running total ("Back 15 s"). After the streak ends, a single tap is play/pause again. |
| Drag the title bar's text or empty area | Move the window (Windows' own move loop) |
| One-finger vertical swipe on the left half of a playing picture | System display brightness, up to raise. The same setting as the Windows brightness slider; it stays after the player closes. Built-in displays only; elsewhere a hint says it is unavailable. |
| One-finger vertical swipe on the right half of a playing picture | Player volume, up to raise. |
| Long press | Context menu |
| Pinch | Zoom |
| Two-finger drag when zoomed | Pan |
| Drag on timeline | Scrub with preview; slide the finger up for half, quarter and fine rates |

A swipe counts once the finger leaves the system drag rectangle and the motion is mostly vertical (at least 1.5 times the horizontal distance). The side is where the finger landed. The full 0–100 range spans three quarters of the window height. A hint shows the level while the finger moves: the volume sent to the player, or the brightness Windows confirmed. Swipes never tap, seek, toggle fullscreen or open the menu. A second finger ends the swipe and starts a pinch.

Touch targets follow Windows touch-target guidance and grow in the touch layout. Touch never hides the controls while a finger is down.

### 4.6 Overlay visibility

- Controls reveal on pointer movement or a keyboard command that needs them. They auto-hide 2 s after the last interaction during playback.
- They stay visible while the pointer is over them, a menu is open, a text field is active, the user is scrubbing, or a control has keyboard focus.
- While paused, controls stay visible by default; `H` still gives a clean view.
- In clean view (`H`), ordinary pointer movement doesn't restore the UI; `H` again or `Esc` does.
- Never hide the pointer while it's over controls or text.
- Transitions are short and event-driven. No repaint once hidden. Respect the reduced-motion setting.

### 4.7 Taskbar thumbnail buttons

Hovering the player's taskbar button shows five buttons under the thumbnail: Previous file, Back 5 seconds, Play/Pause, Forward 5 seconds and Next file. Each runs the same registry command as its keyboard shortcut and is unavailable exactly when that command is. Play/Pause shows Pause only while playing. Glyphs match the dock and follow the taskbar's light or dark theme. An elevated player gets no buttons, because Windows blocks the shell's messages to it.

---

## 5. Focus, accessibility and precedence

### 5.1 Input contexts

| Context | Behavior |
|---|---|
| `PlaybackSurface` | Full playback bindings. `Tab` focuses controls and `Caps Lock` toggles video information. |
| `OverlayControls` | Keyboard-focused controls: standard focus navigation and activation |
| `TrimMode` | Playback-surface bindings plus trim handle editing; `Esc` exits trim mode |
| `TextInput` | Native editing, selection, clipboard, caret, undo, IME |
| `Menu` | Menu navigation, mnemonics, dismissal |
| `Playlist` | List navigation owns arrows, Page Up/Down, Home/End |
| `Inspector` (interactive) | Focus navigation; normal copy of selected text |
| `Settings` / `ShortcutEditor` | Standard navigation; key capture only when explicitly armed |
| `ModalDialog` | Owns input until dismissed |

### 5.2 Dispatch priority

1. Operating-system shortcuts and native window behavior.
2. Modal dialogs, open menus, IME composition, focused text editing.
3. Armed shortcut capture in the shortcut editor (system combinations still excluded).
4. The focused control's own keyboard behavior and focus navigation.
5. Context-specific bindings (e.g. `TrimMode`, `Playlist`).
6. Playback-surface bindings, if the context allows.
7. Unhandled → normal native processing.

Only suppress native handling when a command actually consumed the event. Clear transient key/chord state (e.g. held `K`) on focus loss.

`Esc` priority: open menu or text entry → temporary panel → trim mode → fullscreen / compact mode. `Esc` never closes the application.

### 5.3 Pointer focus rule

- **Buttons, toggles and sliders activated with the mouse or touch do not take keyboard focus.** Focus stays on `PlaybackSurface`, so `Space` still pauses after clicking the CC button.
- After a timeline drag or trim-handle drag, focus stays on `PlaybackSurface`; arrows keep seeking.
- Menus, panels and text fields opened by pointer **do** take focus while open, and return it to `PlaybackSurface` when closed.
- Controls only hold keyboard focus when the user got there by keyboard (`F6`, then `Tab`).

### 5.4 Tab

- On the playback surface, including after pointer scrubbing, `Tab` moves focus to the controls. `Caps Lock` or `Ctrl+I` toggles compact video information.
- Once a control, menu, text field or UI region has focus, `Tab` / `Shift+Tab` navigate normally.
- `F6` / `Shift+F6` move between the video surface and UI regions.
- Caps Lock in a text field follows Windows typing behavior.
- A passive inspector never steals focus.

### 5.5 Text and IME protection

- While an editable field or selectable text has focus, preserve `Ctrl+C/X/V/A/Z`, arrows, Home/End, Page Up/Down, Space, printable characters, dead keys and IME composition. Typing `A`, `I` or `J` into a URL field never sets markers or shuttles.
- **IME on the playback surface:** use scoped IME/TSF integration to disassociate composition only from the playback surface (e.g. a dedicated HWND where appropriate); restore native composition for editable controls, menus needing text, and focus transitions. Verify the chosen IMM/TSF approach rather than applying a process-wide disable. Otherwise a Chinese or Japanese IME in native-input mode turns single-letter shortcuts into composition input. Test with Microsoft Pinyin in Chinese mode.

### 5.6 Alt and system keys

- Handle `WM_SYSKEYDOWN` for bound Alt combinations (`Alt+Enter`, `Alt+C/T/B`, Editor `Alt+Left/Right`), and don't pass consumed events to `DefWindowProc`. That prevents the "no mnemonic" beep.
- In `WM_SYSCOMMAND`, swallow `SC_KEYMENU` when `lParam == 0` (bare Alt or F10). Otherwise the window enters menu mode and eats the next key press, typically `Space`.
- Pass `SC_KEYMENU` with `lParam == ' '` to `DefWindowProc`, so `Alt+Space` still opens the window menu. `Alt+F4`, `Alt+Tab` and `Win+Arrow` stay native.
- Never install low-level global keyboard hooks.

### 5.7 Repeat and feedback

| Repeat policy | Commands |
|---|---|
| **None** (one action per physical press) | Play/pause, all toggles, captures, open camera, file open/close/next/previous, markers (`A/B/I/O`), bookmarks, trim export, AI commands, fullscreen |
| **Controlled** (system key-repeat, throttled to what the engine sustains) | Frame step, volume, speed, delays, zoom, pan, seek undo/redo |
| **Coalesced** (queue ≤ 1 pending; latest target wins) | All time seeks |

- Unavailable commands are ignored safely. An explicit press shows a short reason.
- Non-modal feedback for volume, speed, delays, markers, captures, shuttle speed and preset changes.
- All overlay controls have accessible names, states, visible focus indicators and tooltips that show the current binding. Expose them through Windows UI Automation.

---

## 6. Key identity and keyboard layouts

- **Store bindings as Windows virtual-key codes plus an exact modifier set.** `Ctrl+Shift+[` is `VK_OEM_4` + Ctrl + Shift, not the character `{`.
- **Display** key names from the active layout (`MapVirtualKeyEx` / `GetKeyNameText`), so a German user sees the right key label.
- Modifier matching is exact: `Ctrl+Shift+C` never also fires `Ctrl+C` or `C`.
- Right Alt on AltGr layouts reports Ctrl+Alt. No default binding uses Ctrl+Alt, and the editor warns against it. Distinguish AltGr from deliberate modifiers; allow IME/text/system handling to win.
- Layouts where `[ ] \ , .` need AltGr (for example German QWERTZ): on first run with such a layout, show a one-time notice suggesting alternatives. Don't silently remap.
- Test matrix: US, UK, German, French AZERTY, Japanese, and US + Microsoft Pinyin IME.

---

## 7. Customization

### 7.1 Shortcut editor

- Searchable by action name, category, key text or localized label.
- Shows the preset default and the current binding, including alternates.
- Reassign, unbind, restore one binding, switch preset, reset all (with confirmation).
- Detects conflicts between overlapping contexts. The same key is allowed in mutually exclusive contexts.
- Warns about system-reserved, AltGr-colliding, text-editing and accessibility conflicts.
- Import/export of versioned JSON. Stable command IDs, independent of localization.

### 7.2 Conflict and import policy

On conflict, show both commands and the affected contexts. Offer replace, choose another key, or cancel. Never silently overwrite.

On import, keep unknown command IDs but never execute them. Invalid key syntax, duplicates, unsupported schema versions and system-wide bindings produce a validation report. Import doesn't apply partially without confirmation.

### 7.3 Configuration schema (illustrative)

User configuration stores the preset name and overrides only. Missing commands inherit from the preset; an empty array unbinds.

```json
{
  "schemaVersion": 2,
  "preset": "player",
  "overrides": {
    "inspector.toggle": ["Caps Lock", "Ctrl+I"],
    "media.next": ["PageDown"]
  },
  "interaction": {
    "overlayAutoHideMs": 2000,
    "clickAction": "playPause",
    "doubleClickFullscreen": true,
    "wheelVolumeEnabled": true,
    "sideButtonsSeekSeconds": 5
  },
  "seek": { "fineSeconds": 1, "shortSeconds": 5, "longSeconds": 30 },
  "shuttle": { "steps": [1, 2, 4, 8], "reverseFallback": "seekFine" },
  "audio": { "volumeStepPercent": 5, "delayStepMs": 100 },
  "subtitles": { "delayStepMs": 100 }
}
```

Key names are normalized (modifier order `Ctrl+Alt+Shift+Key`, `VK`-based names for OEM keys). Settings are saved atomically; the last valid configuration is kept if a write fails. Schema v1 files are migrated with a preview: map known IDs, preserve explicit overrides, detect conflicts with new defaults (especially J/K/L and I/O), retain unknown IDs inert, and require confirmation before applying. Preserve the previous configuration for rollback.

---

## 8. Implementation architecture

### 8.1 Single command registry

Keyboard, mouse, touch, overlay buttons, context menus and accessibility actions all invoke one command registry. No playback logic is duplicated per input type.

```mermaid
flowchart TD
    K[Keyboard] --> D[Input normalizer]
    M[Mouse / touchpad / touch] --> D
    D --> F[Context + focus policy]
    F --> B[Binding resolution: preset + overrides]
    U[Overlay controls and menus] --> R[Command registry]
    A[UI Automation actions] --> R
    B --> R
    R --> C[Availability check]
    C --> E[Playback / view / capture / range / trim / AI services]
    E --> S[State events]
    S --> U
```

Registry fields: `id`, `label`, `category`, `presetBindings` (per preset), `contexts`, `repeatPolicy`, `availability` (predicate + reason), `execute`, `releaseStage`.

### 8.2 Native input handling

- Use standard window messages (`WM_KEYDOWN`, `WM_SYSKEYDOWN`, `WM_POINTER*` or mouse messages, `WM_MOUSEWHEEL`). No global hooks.
- Normalize into typed events: key + exact modifiers + repeat flag, pointer type (mouse/pen/touch/touchpad), wheel delta, gesture.
- Chord support (`K+J`, `K+L`) tracks held keys per focus session and clears them on focus loss.
- Expensive work never runs in the input handler. Commands are async, carry generation IDs, are cancellable and use bounded queues.
- Visible state (button states, shown shortcuts, availability) comes from actual engine state, never from optimistic local flags.
- Never block presentation or the audio callback on settings I/O, capture encoding, trim export or AI.

### 8.3 Delivery stages

| Stage | Commands |
|---|---|
| Phase 0 (hardware validation) | None in production UI; test-harness controls only |
| Sony review build (V0.5, [ROADMAP]) | Play/pause, seeks, frame step, J/K/L (reverse may fall back), speed, A/B and I/O markers, loop, captures, previous/next file, open/close, fullscreen, volume/mute, inspector, clean view, basic scrub, Player + Editor presets |
| Expanded local playback | Bookmarks, go-to-timecode, seek undo/redo, playlist, zoom/pan, compact mode, audio tracks/delay, subtitles, shortcut editor, detailed media info, **trim mode and export** |
| Network and advanced output | URL entry, DVR-aware controls, advanced audio/output settings |
| Optional AI | Reserved AI commands become live |
| Release hardening | Full accessibility pass, layout/IME matrix, persistence and migration, regression and power tests |

V0.5 exposes presets and JSON overrides only; shortcut editor UI, trim and reserved AI commands are not V0.5 requirements. Unavailable commands give truthful feedback.

Focus-safe input, correct native keyboard behavior (Sections 5.3–5.6) and conflict-free defaults are required from the first interactive build. They are not hardening items.

---

## 9. Acceptance tests

Unit tests where possible, Windows integration/manual tests otherwise. These describe expected behavior, not completed results.

| ID | Test | Expected result |
|---|---|---|
| KB-001 | Press Space on the video surface | Exactly one play/pause transition |
| KB-002 | Left/Right with no modifier, Shift, Ctrl, in both presets | Correct per-preset seeks or frame steps; no duplicates |
| KB-003 | `,` / `.` on CFR and VFR media | Pauses; moves exactly one presentation frame |
| KB-004 | Repeated backward frame steps on 4K 4:2:2 Long GOP | Correct frames; history stays within budget [ARCH §6] |
| KB-005 | Walk the speed ladder, then `\` | Correct order, clamping, reset to 1.0× |
| KB-006 | From paused, L, L, L, then K | 1× → 2× → 4×, then pause and restore pre-shuttle speed |
| KB-007 | J on a source without reverse support | Falls back to fine seek; notice shown once per source |
| KB-008 | Hold K, press L / J | One frame forward / back per press |
| KB-009 | A then B; Shift+B; Ctrl+L | Correct loop state; markers cleared |
| KB-010 | I then O during playback | Markers set; loop state unchanged |
| KB-011 | Invalid ranges (B before A, zero length) | No loop, no export; clear feedback |
| KB-012 | Ctrl+T, drag handles, Esc in fullscreen | Trim mode exits first; second Esc exits fullscreen |
| KB-013 | Ctrl+E with and without a valid range | Export panel opens / helpful message |
| KB-014 | All four capture bindings | Correct destination and subtitle inclusion; no UI in output |
| KB-015 | Hold Ctrl+S for 2 s | Exactly one capture |
| KB-016 | Ctrl+C with a URL field focused | Text copied; no frame capture |
| KB-017 | Ctrl+Shift+C on the video surface | Only the subtitle-inclusive clipboard capture fires |
| KB-018 | Click the CC button with the mouse, then press Space | Playback toggles; CC does not toggle again |
| KB-019 | Drag the timeline, release, press Right | Seeks forward; focus never moved to the slider |
| KB-020 | Single click on video | Play/pause changes on button-up with no added delay |
| KB-021 | Double click on video (all clickAction settings; no intervening command) | Fullscreen toggles; final play state equals the starting state |
| KB-022 | Tap Alt alone, then press Space | Playback toggles; no menu mode, no swallowed key |
| KB-023 | Press Alt+C before the AI module exists | "Not available" notice; no beep, no network, no microphone |
| KB-024 | Alt+Space | Native window menu opens |
| KB-025 | Microsoft Pinyin in Chinese mode, press A, C, J on the video surface | Shortcuts fire; no IME composition window |
| KB-026 | Same IME, type in the URL field | Normal Chinese composition works |
| KB-027 | German layout: view F1 reference and shortcut editor | Correct key labels; one-time AltGr notice |
| KB-028 | Two-finger scroll on the XPS touchpad over video | No volume change, no seek |
| KB-029 | Pinch on the XPS touchpad | Zooms around the pointer |
| KB-030 | Zoom in, then drag on video; click without moving | Drag pans; still click toggles play/pause |
| KB-031 | Wheel over the volume control | Volume changes |
| KB-032 | Mouse side buttons | Seek −/+ 5 s |
| KB-033 | Touch: tap with controls hidden, then double-tap sequence | Reveal-only tap keeps playback unchanged; double-tap fullscreen does not introduce a toggle |
| KB-033a | Touch: double-tap the left/right third, then tap again quickly | One 5 s step per double-tap, one more per further streak tap; playback state unchanged; middle third still toggles fullscreen |
| KB-034 | Page Up/Down in a Sony card folder | Natural order; proxies and XML excluded |
| KB-035 | Switch file while preview/seek/export is pending | Stale requests cancelled or ignored; export continues or is cancelled per [PS §10.4] |
| KB-036 | Fullscreen and compact mode across two monitors with mixed DPI | Bounds restored; no duplicate playback session |
| KB-037 | Caps Lock and Tab after a video click or scrub, then Tab in controls | Caps Lock toggles information on the playback surface. Tab traverses controls. |
| KB-038 | Hold Up/Down and Right | Controlled repeat; bounded queue; final state correct |
| KB-039 | Rebind to a conflicting key; export, reset, reimport; import a v1.1 file | Conflict resolved explicitly; round-trip exact; migration report shown |
| KB-040 | Keyboard-only and Narrator navigation of all controls | Names, focus indicators, activation and dismissal work |
| KB-041 | Overlay hidden vs visible during playback | Hidden overlay causes no continuous UI rendering or diagnostics polling |
| KB-042 | Alt+Tab, Alt+F4, Win+Arrow | Native behavior preserved |
| KB-043 | Hide subtitles while an AI session exists | Visibility changes only |
| KB-044 | Change binding, then click the matching overlay button | Same handler and observable result |
| KB-045 | Conformed 120→24, 60→24, native 120p, ambiguous VFR and >8× rate | Correct capture-time ratio when eligible; unsupported/unknown is clearly labeled, never clamped as real-time |
| KB-046 | Double-click with intervening seek/play command, source switch, or drag | No stale restore or accidental playback toggle; correct fullscreen only for qualifying same-target double-click |
| KB-047 | I/O changes an active range to invalid; select last-frame/EOS boundary | Loop suspends; no export until valid; exclusive out-point is correctly represented |
| KB-048 | Import old overrides that conflict with new shuttle/marker defaults | Preview conflict, no partial apply without approval, rollback works |

---

## 10. Codex implementation brief

Build the shared input infrastructure before adding many handlers.

1. Define command IDs, contexts, the binding representation (VK + modifiers + pointer inputs), presets and command descriptors.
2. Implement input normalization, exact modifier matching, chords, repeat policies, and focus-aware dispatch.
3. Implement the native-behavior rules first: pointer focus rule (5.3), IME disassociation (5.5), Alt/`SC_KEYMENU` handling (5.6). Write KB-018 to KB-026 as early integration tests.
4. Register the Sony-review command set (Section 8.3) against the playback service interface.
5. Connect overlay buttons and the context menu to the same registry.
6. Implement click arbitration (4.2), pan-on-drag (4.3), and the overlay visibility state machine (4.6).
7. Add range, capture, shuttle and navigation commands with async cancellation and capability checks.
8. Add remaining commands as their modules arrive; reserved commands show "Not available".
9. Implement the shortcut editor, conflict detection, JSON import/export and v1.1 migration.
10. Run the acceptance tests and record real outcomes. Never mark hardware, IME, accessibility or touch behavior as verified without running it on the device.

**Definition of done:** every published binding maps to its command in its allowed contexts or is visibly marked unavailable; text input, IME, system shortcuts and focus navigation keep working; the overlay can be hidden completely with full keyboard control; conflicts and invalid configurations are handled explicitly; the acceptance tests have recorded outcomes.

---

## 11. Open decisions

- Whether the Editor preset should also remap `Up` / `Down` (NLEs use them for previous/next edit; here they stay volume).
- Whether `A` / `B` should remain bound in the Editor preset, or `I` / `O` alone.
- Whether reverse shuttle is in scope for V1 at all, or stays a fallback until measured on the reference laptop.
- Default `clickAction` once the toggle-back behavior has been tried on real hardware.
- Alternative default bindings for AltGr layouts, or a notice only.
