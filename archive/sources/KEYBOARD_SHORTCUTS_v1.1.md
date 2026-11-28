# Keyboard Shortcuts & Input Interaction Specification

**Project:** Lightweight Windows Media Player  
**Document:** `KEYBOARD_SHORTCUTS.md`  
**Version:** 1.1  
**Status:** Proposed implementation specification  
**Platform:** Windows 11, native desktop application  
**Language:** English

## 1. Purpose and design principles

This document defines the default keyboard shortcuts, mouse and touchpad interactions, contextual input behavior, and command-dispatch architecture for a lightweight Windows media player. It is a standalone companion to the product and architecture specifications and can be used directly as an implementation brief for Codex.

The player is designed around efficient local and network video playback, professional camera footage review, hardware decoding, faithful audiovisual presentation, and an unobtrusive in-video overlay interface. Its interaction model should combine the simplicity of QuickTime with the keyboard-driven efficiency of PotPlayer.

### 1.1 Design goals

- Allow nearly all routine playback operations without revealing the on-screen controls.
- Keep every playback control, menu, playlist, and inspector inside the video window whenever practical.
- Preserve familiar media-player shortcuts while respecting conventional Windows text editing and accessibility behavior.
- Make frame-accurate review, screenshots, A–B looping, and media navigation especially convenient.
- Avoid accidental actions from high-resolution mouse wheels and precision touchpads.
- Allow full customization, conflict detection, reset, import, and export of keyboard bindings.
- Keep input handling event-driven; do not introduce persistent polling, unnecessary redraws, or background decoding.
- Treat future capabilities as reserved commands rather than dependencies of the initial player build.

### 1.2 Notation and scope

- `Ctrl`, `Shift`, and `Alt` refer to standard Windows modifiers.
- `Left`, `Right`, `Up`, and `Down` refer to arrow keys.
- `Page Up` and `Page Down` refer to the dedicated navigation keys.
- Punctuation keys are shown using US English keyboard notation; the input system must also support non-US layouts and user remapping.
- Shortcuts apply to the focused player window, not globally across Windows. Global hotkeys and multimedia keys may be considered separately.
- A slash between keys indicates alternative bindings, not a key sequence.
- A shortcut is only executable when its feature is available and the current input context permits it.

## 2. Default keyboard reference

The tables below form the canonical proposed default binding set. Command identifiers are stable implementation names, independent of localized UI labels and user-customized shortcuts.

### 2.1 Playback and seeking

| Shortcut | Command ID | Function | Default behavior |
|---|---|---|---|
| `Space` | `playback.toggle` | Play / Pause | Toggle playback without changing the current position. |
| `Left` | `seek.backward.short` | Seek Backward | Seek backward 5 seconds. |
| `Right` | `seek.forward.short` | Seek Forward | Seek forward 5 seconds. |
| `Shift+Left` | `seek.backward.fine` | Fine Seek Backward | Seek backward 1 second. |
| `Shift+Right` | `seek.forward.fine` | Fine Seek Forward | Seek forward 1 second. |
| `Ctrl+Left` | `seek.backward.long` | Large Seek Backward | Seek backward 30 seconds. |
| `Ctrl+Right` | `seek.forward.long` | Large Seek Forward | Seek forward 30 seconds. |
| `Home` | `seek.start` | Go to Start | Seek to the beginning of the seekable media. |
| `End` | `seek.end` | Go to End | Seek to the end or last displayable frame of seekable media. |
| `,` | `frame.previous` | Previous Frame | Pause, then display the previous presentation-order frame. |
| `.` | `frame.next` | Next Frame | Pause, then display the next presentation-order frame. |
| `[` | `speed.decrease` | Decrease Speed | Select the next lower playback-speed preset. |
| `]` | `speed.increase` | Increase Speed | Select the next higher playback-speed preset. |
| `\` | `speed.reset` | Reset Speed | Return to 1.0× playback. |
| `Ctrl+G` | `seek.goto_timecode` | Go to Timecode | Open an in-canvas time or timecode entry field. |
| `Ctrl+Z` | `seek.undo` | Undo Last Seek | Return to the position immediately before the most recent explicit seek. |
| `R` | `loop.file.toggle` | Repeat Current File | Toggle single-file repeat. |

**Playback rules**

1. Seeking must preserve the previous playing or paused state unless the user explicitly requests a frame step.
2. Frame stepping must pause playback and advance or reverse by one actual decoded presentation frame, not by an approximate constant time interval.
3. For variable-frame-rate media, use presentation timestamps and actual frame order. Do not calculate frame position solely from nominal FPS.
4. Backward frame stepping may require a bounded history cache or a keyframe seek followed by forward decoding. It must not accumulate an unbounded history of full-resolution video surfaces.
5. Repeated seek commands may coalesce while the decoder is busy; the final requested position must remain authoritative.
6. The normal playback arrows continue to seek by time even when paused. Comma and period are the dedicated frame-step commands, avoiding ambiguous behavior.
7. If a stream is not seekable, disable the relevant commands or restrict them to its actual DVR/seekable range. Provide a brief explanation when requested.

### 2.2 Playback speed presets

Default speed ladder:

```text
0.05×, 0.10×, 0.125×, 0.25×, 0.50×, 0.75×, 1.00×,
1.25×, 1.50×, 1.75×, 2.00×, 3.00×, 4.00×, 8.00×
```

- The decrease/increase commands step through this ordered list and clamp at its ends.
- From a custom speed, select the nearest preset strictly below or above the current speed, respectively.
- The playback speed menu also provides custom numeric input within the supported range.
- Preserve pitch when the selected audio processing path and speed permit it. At extreme speeds, audio may be muted or unavailable; communicate this explicitly rather than implying bit-perfect audio or full-quality time stretching.
- Slow-motion playback must use the actual source frames. Frame interpolation is disabled by default and is not a requirement of this shortcut system.
- Show the active speed briefly after adjustment and persistently only when useful (for example, while the overlay is visible or the speed is not 1.0×).
- `\` returns to 1.0× without seeking or resetting the current video view.

The extreme speed presets are proposed targets, not a guarantee that every codec, live stream, audio device, or machine can sustain them. If unsupported, report the actual effective speed and use a documented fallback.

### 2.3 A–B looping and bookmarks

| Shortcut | Command ID | Function | Default behavior |
|---|---|---|---|
| `A` | `loop.ab.set_start` | Set Loop Start | Store the current presentation position as point A. |
| `B` | `loop.ab.set_end` | Set Loop End | Store point B and enable looping when the range is valid. |
| `Shift+B` | `loop.ab.toggle` | Toggle A–B Loop | Enable or disable the existing range without deleting its markers. |
| `Ctrl+L` | `loop.ab.clear` | Clear A–B Loop | Disable looping and remove both markers. |
| `K` | `bookmark.add` | Add Bookmark | Save the current time or frame position for the media. |
| `Shift+K` | `bookmark.manager.toggle` | Bookmark Manager | Open or close the in-canvas bookmark panel. |

**Loop rules**

- Store markers in the media's timeline, with actual presentation timestamps where available.
- A valid range requires A before B. Do not silently swap reversed markers or enable a zero-length loop.
- If B is set without a valid A, provide brief feedback and leave looping disabled until both markers are valid.
- Setting new markers must update the visible timeline range.
- Define the loop as starting at A and returning to A at the B boundary. The implementation should use a documented interval convention such as `[A, B)` to prevent duplicate boundary frames.
- If setting A invalidates an existing B, disable the loop and request a new valid endpoint.
- A–B looping takes precedence over single-file repeat while enabled. Disabling A–B looping restores the previous file-repeat behavior.
- The range must be as frame-accurate as the source and backend permit. Seamless audio looping is desirable but must not be advertised as guaranteed for all long-GOP files or network streams.
- Bookmarks belong to the source media, not a temporary thumbnail or proxy. Support later renaming and deletion through the bookmark panel.
- Do not enable A–B looping for unseekable live sources; a seekable live DVR range may be supported separately.

### 2.4 Frame capture and screenshots

| Shortcut | Command ID | Function | Default behavior |
|---|---|---|---|
| `Ctrl+S` | `capture.file.clean` | Save Frame | Save the current video frame to local storage, without subtitles or player UI. |
| `Ctrl+C` | `capture.clipboard.clean` | Copy Frame | Copy the current video frame to the Windows clipboard, without subtitles or player UI. |
| `Ctrl+Shift+S` | `capture.file.subtitles` | Save Frame with Subtitles | Save the frame with currently visible subtitles composited into it. |
| `Ctrl+Shift+C` | `capture.clipboard.subtitles` | Copy Frame with Subtitles | Copy the frame with currently visible subtitles composited into it. |

**Capture requirements**

- Capture the currently presented video frame, not the next decoded frame or an arbitrary wall-clock timestamp.
- Default to the source's native image dimensions rather than the current window dimensions. Respect source display orientation and document any pixel-aspect-ratio handling.
- Never include the player controls, window decorations, inspector, playlist, cursor, or transient notifications in a video-frame capture.
- When subtitles are requested, composite them in the capture's output coordinate space, independently of window size.
- Provide 8-bit PNG and optional 16-bit PNG for local capture; JPEG may be offered as an explicitly lossy alternative.
- Allow a capture configuration for source-faithful conversion versus the displayed LUT/tone-mapped appearance. Source-faithful capture still requires correct conversion from the decoded YUV representation to a supported image format; it does not mean an untouched compressed bitstream or lossless preservation of every source color component.
- Embed appropriate color metadata when the image format supports it. Use a documented, interoperable sRGB conversion for ordinary clipboard workflows, especially with HDR source material.
- Use a configurable local destination and collision-safe names. Example: `C0042_00-01-24-583.png`.
- Display a short nonmodal success or error notification after the operation completes. Do not interrupt playback with a file dialog on every capture.
- Use GPU readback only when required for an explicit capture. A capture must not switch the normal playback path into continuous CPU frame copying.
- Clipboard output should work with common Windows image-aware applications. Offer standard bitmap data and, where useful and supported, an additional PNG representation.
- While a text field or selectable text owns focus, `Ctrl+C` and `Ctrl+Shift+C` must preserve their contextual copy behavior rather than capture video.

### 2.5 File and playlist navigation

| Shortcut | Command ID | Function | Default behavior |
|---|---|---|---|
| `Ctrl+O` | `media.open_file` | Open File | Open a standard local media file picker. |
| `Ctrl+Shift+O` | `media.open_folder` | Open Folder | Open a folder and construct a media sequence. |
| `Ctrl+U` | `media.open_url` | Open Network URL | Open a minimal in-canvas URL entry panel. |
| `Page Up` | `media.previous` | Previous File | Open the previous media item. |
| `Page Down` | `media.next` | Next File | Open the next media item. |
| `Ctrl+P` | `playlist.toggle` | Toggle Playlist | Open or close the in-canvas playlist. |
| `Ctrl+W` | `media.close` | Close Media | Close the current media and return to the empty player state. |
| `Alt+F4` | `app.exit` | Exit Application | Preserve the standard Windows window-close behavior. |

**Navigation rules**

- An explicitly loaded playlist takes precedence over folder navigation.
- Without a playlist, enumerate eligible media files in the current folder and sort using deterministic natural filename ordering, such as `C2.MP4` before `C10.MP4`.
- Avoid automatically mixing Sony proxy files, sidecar XML files, thumbnails, or unsupported files into the main playback sequence. A proxy is associated with its original clip, not normally an independent next/previous item.
- Do not silently wrap from the last item to the first unless playlist looping is enabled.
- Previous and next file commands navigate files, not chapters or frames.
- Opening a different item cancels outstanding seek and preview requests for the old source and resets source-specific loop markers and frame history. Per-file resume positions and bookmarks may be restored when appropriate.
- Network input must validate and handle URLs as data. Do not run them as shell commands, automatically expose credentials in logs, or invoke unapproved external tools.
- File and folder pickers may use the native Windows dialog; routine navigation and playlist controls remain within the player window.

### 2.6 Window and video view

| Shortcut | Command ID | Function | Default behavior |
|---|---|---|---|
| `F` / `F11` | `window.fullscreen.toggle` | Toggle Fullscreen | Switch between fullscreen and the previous windowed state. |
| `Esc` | `ui.dismiss` | Dismiss / Exit Fullscreen | Dismiss the active temporary panel or exit fullscreen if no panel takes priority. |
| `T` | `window.topmost.toggle` | Always on Top | Toggle topmost status. |
| `P` | `window.pip.toggle` | Picture-in-Picture | Toggle a compact player window. |
| `Z` | `view.pixel_1to1.toggle` | 1:1 Pixel View | Toggle native-pixel display and the normal fit-to-window view. |
| `Ctrl+0` | `view.reset` | Reset View | Restore the normal fit-to-window scale and centered pan. |
| `Ctrl+Mouse Wheel` | `view.zoom` | Zoom Video | Zoom around the pointer, subject to sensible bounds. |
| `Ctrl+Left Mouse Drag` | `view.pan` | Pan Video | Pan the zoomed video within the viewport. |
| `H` | `ui.visibility.toggle` | Toggle Interface Visibility | Switch between normal auto-hide behavior and a deliberately clean video-only view. |

**Window/view rules**

- Preserve the aspect ratio by default. A zoomed view is a display operation, not a modification of the source or the default capture resolution.
- 1:1 mode targets one display pixel per source image pixel where applicable; document scaling for non-square pixels, rotation, and display DPI.
- Clamp pan so users cannot lose the image completely. Reset view also exits temporary pan/zoom overrides.
- Restore previous window bounds and state after fullscreen or compact mode. Handle monitor changes, mixed DPI, and disconnected displays safely.
- Compact mode does not create a second decoder or require a second independent playback session.
- `H` must not hide a modal prompt, text-entry field, accessibility focus indication, or critical error. Pressing it again restores normal overlay behavior.
- `Esc` dismisses in this priority order: active menu/dialog or text-entry operation, temporary overlay panel, fullscreen/compact state if applicable. It must not unexpectedly close the entire application.
- Preserve Windows system shortcuts such as `Alt+Tab`, `Win+Arrow`, and standard title-bar/window navigation; do not install hooks that intercept them globally.

### 2.7 Audio

| Shortcut | Command ID | Function | Default behavior |
|---|---|---|---|
| `Up` | `audio.volume.increase` | Volume Up | Increase player volume by 5 percentage points. |
| `Down` | `audio.volume.decrease` | Volume Down | Decrease player volume by 5 percentage points. |
| `M` | `audio.mute.toggle` | Mute / Unmute | Toggle mute, preserving the previous volume. |
| `Shift+M` | `audio.track.next` | Cycle Audio Track | Select the next available audio track. |
| `Shift+J` | `audio.delay.earlier` | Audio Earlier | Advance audio relative to video by 100 ms. |
| `Shift+N` | `audio.delay.later` | Audio Later | Delay audio relative to video by 100 ms. |

**Audio rules**

- Default volume range is 0–100%; amplification above 100% is not enabled implicitly.
- Use player-level volume control by default, not a global system-volume change.
- Expose delay values using a clear convention: positive means audio occurs later, negative means earlier.
- Track selection and delay adjustments must not introduce persistent synchronization drift.
- In an exclusive or passthrough mode that does not support software volume, disable or explicitly adapt the volume commands rather than implying bit-perfect output while modifying samples.
- EQ, loudness normalization, virtual surround, and dynamic compression remain disabled by default. Output device and fidelity settings belong in the settings panel.
- An unavailable audio track or non-adjustable output mode must not cause a crash or an unexplained state change.

### 2.8 Subtitles and optional local AI

| Shortcut | Command ID | Function | Default behavior |
|---|---|---|---|
| `C` | `subtitle.visibility.toggle` | Toggle Subtitles | Show or hide the active subtitle presentation. |
| `Shift+C` | `subtitle.track.next` | Cycle Subtitle Track | Select the next available subtitle track. |
| `Ctrl+Shift+T` | `subtitle.open_external` | Load External Subtitle | Open a subtitle file picker. |
| `J` | `subtitle.delay.earlier` | Subtitle Earlier | Advance subtitles by 100 ms. |
| `N` | `subtitle.delay.later` | Subtitle Later | Delay subtitles by 100 ms. |
| `L` | `ai.captions.toggle` | Toggle Local AI Captions | Enable or disable local AI caption generation when available. |
| `Shift+L` | `ai.translation.toggle` | Toggle Translation | Enable or disable the configured local subtitle translation path. |
| `Alt+L` | `ai.bilingual.toggle` | Toggle Bilingual Subtitles | Switch between single-language and bilingual caption presentation. |

**Subtitle and AI rules**

- Subtitle visibility, source track selection, and AI generation are separate states. Hiding subtitles does not implicitly enable or disable transcription, change language, or replace an existing track.
- External and embedded subtitle tracks should appear in the same selector. Automatically discovered same-name subtitles may be offered without requiring repeated file selection.
- Use the same delay sign convention as audio: positive means later; negative means earlier.
- The AI bindings are reserved until the optional module is available. Do not start model downloads, activate a microphone, send audio to the cloud, or start a background inference job merely because a reserved shortcut is pressed.
- Use the video's audio as the default input for any player-owned transcription feature. Microphone capture, if ever implemented, requires a separate explicit action and permission.
- Local captions, translation, and bilingual rendering must report actual capability and processing state. NPU use is optional and depends on verified model/runtime/device support.
- Windows Live Captions is a separate system feature. Its system-level invocation must not be represented as access to caption text, an embeddable subtitle track, or a third-party translation API unless a supported integration is verified. An optional system-caption command may be offered in the menu without overriding Windows shortcuts.
- AI generation should be cancellable, reuse existing local subtitle caches where supported, and remain unloaded when unused.
- Keep `Alt+L` scoped to playback; standard system/menu access keys have priority when a menu is open.

### 2.9 Inspector, help, and settings

| Shortcut | Command ID | Function | Default behavior |
|---|---|---|---|
| `Tab` / `I` | `inspector.toggle` | Toggle Playback Inspector | Show or hide the compact in-canvas technical overlay. |
| `Shift+I` | `inspector.details.toggle` | Detailed Media Information | Open or close the detailed technical information panel. |
| `Ctrl+,` | `settings.open` | Settings | Open the settings interface. |
| `F1` | `help.shortcuts.open` | Keyboard Shortcuts | Open a searchable shortcut reference. |
| `F6` | `ui.focus.next_region` | Switch Focus Region | Move focus between the video surface and available UI regions. |

The compact Inspector must provide useful information without opening an external diagnostics window:

- Current source filename, container, video codec and profile.
- Resolution, frame rate, chroma subsampling, bit depth, and bitrate.
- Active decoder and actual hardware/software state.
- Decode API, GPU adapter, decoded surface format, and verified frame-copy or zero-copy state.
- Rendering/presentation mode, color space, HDR state, and selected LUT if applicable.
- Audio codec, sample rate, channel configuration, and output mode.
- Dropped frames, synchronization offset, and available performance counters.
- Active power profile and, where available, GPU-engine activity.
- Camera capture frame rate, source timecode, gamma/gamut, and Sony metadata when available.
- A clear hardware-decoding failure or fallback reason when one can be determined.

Detailed information may include driver/runtime versions, output surface negotiation, source metadata provenance, and presentation diagnostics. Display unknown values as unavailable; never invent utilization, power, zero-copy, overlay-plane, or hardware-decoding status.

The inspector should sample live statistics at a modest, bounded rate only while visible. Static properties should not be polled on every frame. Hiding it must stop unnecessary inspector updates.

## 3. Mouse, touchpad, and timeline interactions

| Input | Command / behavior |
|---|---|
| Single left click on video | Toggle play/pause. |
| Double left click on video | Toggle fullscreen. |
| Right click on video | Open a lightweight in-canvas context menu. |
| Pointer movement over player | Reveal controls when automatic visibility is enabled. |
| Pointer idle for 2 seconds during playback | Hide controls; hide the pointer where appropriate. |
| Hover over timeline | Show a thumbnail preview and precise target time. |
| Drag timeline | Update the requested seek position and display responsive preview. |
| Release timeline | Commit a precise seek to the final target position. |
| Drag blank top window region | Move the window using native window semantics. |
| Mouse wheel / touchpad two-finger scroll over video | No playback action by default. |
| `Ctrl+Mouse Wheel` | Zoom video around the pointer. |
| `Ctrl+Left Mouse Drag` | Pan the zoomed image. |
| Click a visible control | Dispatch its associated command; do not also toggle the video. |
| Drag and drop local media | Open supported media or a supported folder/playlist according to the drop context. |

### 3.1 Single-click and double-click arbitration

Use the Windows double-click time and movement thresholds to distinguish single clicks from double clicks. A double click must not accidentally trigger two play/pause commands. A click on a button, timeline, menu, selectable text, or resize/title region must not propagate into the video click handler.

### 3.2 Overlay behavior

- Controls are visually over the video, not in a separate permanent toolbar below it.
- Reveal the controls when the pointer moves or a keyboard command requests them. Pointer movement while the user has selected the clean view (`H`) must not unexpectedly restore the UI.
- Keep the controls visible while the pointer is over them, a menu is open, an input field is active, the user is scrubbing, or a keyboard-accessible control has focus.
- When playing and interaction has ended, auto-hide after the default two-second timeout. While paused, keeping controls visible is the proposed default; manual clean-view mode remains available.
- Never hide the pointer while the user interacts with controls or text.
- Use short, event-driven visibility transitions. Do not continuously repaint static controls or require per-frame UI animation after they are hidden.
- Respect accessibility preferences, including reduced-motion settings.

### 3.3 Scrub preview and power behavior

- Preview and committed playback seek are different operations; a preview must not necessarily move the main playhead.
- Coalesce pointer-move events, throttle preview generation, and cancel stale requests.
- Use an associated Sony camera proxy when valid and available; map preview timestamps to the original source timeline and verify the association. Otherwise use a bounded, on-demand thumbnail decoder/cache.
- Do not decode the entire 4K file in the background to generate thumbnails by default.
- Make preview jobs lower priority than playback and suspend or degrade preview work if it causes dropped frames, thermal pressure, or excessive resource use.
- During an active drag, update the requested position and preview responsively. On release, resolve the final target accurately using the backend's supported seek semantics.
- Display actual timecode and valid A–B ranges and bookmarks in the same timeline without changing the source.
- For live or non-seekable streams, expose only the meaningful seekable range and disable unavailable preview operations.

### 3.4 Optional wheel-to-volume binding

Wheel volume adjustment may be enabled in settings but is off by default. This avoids accidental volume changes on Windows precision touchpads. Scrolling inside a playlist, inspector, or settings panel always retains ordinary scrolling behavior. `Ctrl+Mouse Wheel` remains the default zoom gesture only when the video surface owns the interaction.

## 4. Focus, accessibility, and shortcut precedence

### 4.1 Input contexts

The input dispatcher must track the active logical focus context, not merely whether the native window has focus.

| Context | Expected behavior |
|---|---|
| `PlaybackSurface` | Full playback shortcut set; `Tab` toggles the Inspector. |
| `OverlayControls` | Standard keyboard focus navigation, control activation, and applicable non-conflicting commands. |
| `TextInput` | Native editing, selection, clipboard, caret navigation, and undo behavior. |
| `Menu` | Standard menu navigation, mnemonics, selection, and dismissal. |
| `Playlist` | Focused list navigation and selection; do not hijack arrows or page keys intended for the list. |
| `Inspector` | Normal focus navigation for interactive diagnostics; ordinary copy for selected text. |
| `Settings` / `ShortcutEditor` | Standard navigation; shortcut capture is explicitly armed, not active everywhere. |
| `ModalDialog` | The dialog owns input until dismissed. |
| `AccessibilityNavigation` | Conventional focus traversal, accessible names, and control activation. |

### 4.2 Dispatch priority

Process keyboard events in the following order:

1. Operating-system-reserved shortcuts and native window behavior.
2. Modal dialogs, active menus, IME composition, and focused text editing.
3. Explicit shortcut-capture mode in the shortcut editor, subject to system-reserved combinations.
4. Accessibility/focus navigation and the focused control's own keyboard behavior.
5. Context-specific player bindings.
6. Playback-surface bindings if the active context permits them.
7. Unhandled input passed through normal native processing.

Do not suppress default native behavior unless a player command has actually consumed the event. Focus changes and deactivation must clear transient key/gesture state to prevent stuck modifiers.

### 4.3 Special handling of Tab

The PotPlayer-style `Tab` Inspector is a deliberate playback-surface shortcut, not a global override of the Windows focus system.

- On the plain video surface, `Tab` toggles the compact Inspector.
- `I` is an alternative Inspector shortcut and remains discoverable in the menu and F1 reference.
- `F6` switches to the next accessible UI focus region; optionally support the conventional `Shift+F6` reverse traversal as an accessibility enhancement.
- Once a control, menu, text field, settings view, or accessible UI region has focus, `Tab` and `Shift+Tab` must navigate normally.
- A user who needs conventional `Tab` traversal at all times must be able to disable the playback-only Tab binding or replace it with another key.
- The Inspector must not automatically steal focus when merely displayed as a passive overlay. Detailed interactive diagnostics must have a clear focus-entry and exit path.

### 4.4 Text editing protection

While an editable field or selectable text owns focus, preserve expected operations including:

- `Ctrl+C`, `Ctrl+X`, `Ctrl+V`, `Ctrl+A`, and `Ctrl+Z`.
- Arrow keys, Home, End, Page Up, Page Down, Space, and printable characters as applicable.
- Punctuation input, international keyboard layouts, dead keys, and IME composition.

For example, copying a selected stream URL or subtitle sentence must not capture a video frame. Typing `A` or `B` in an input field must not set loop markers.

### 4.5 Key repeat and feedback

- Permit controlled key repeat for incremental seek, frame step, volume, speed, and other explicitly repeatable adjustments where the backend can keep up.
- Do not auto-repeat state toggles, file opening, screenshots, bookmark creation, AI activation, or A–B marker placement.
- Coalesce expensive repeated commands and bound their queues. Prefer the latest target for repeated seeks.
- Ignore unavailable commands safely. Show a short explanatory notification when the user explicitly requests an unavailable action.
- Provide nonmodal visual feedback for changes such as volume, speed, subtitle/audio delay, loop markers, and capture completion.
- Expose keyboard focus clearly and provide accessible names, states, and tooltips for all interactive overlay controls. Support keyboard-only operation and Windows UI Automation where feasible.

## 5. Customization and shortcut management

The settings interface must include a dedicated, searchable Keyboard Shortcuts page.

### 5.1 Required capabilities

- Search by action name, command category, shortcut text, or localized label.
- Show default and current bindings, including alternate bindings.
- Reassign or remove individual shortcuts and restore a single binding to default.
- Reset all shortcuts to the default profile with explicit confirmation.
- Detect duplicate bindings whose input contexts overlap.
- Permit the same key in mutually exclusive contexts when the behavior is unambiguous.
- Warn about system-reserved combinations, likely accessibility conflicts, and text-editing conflicts.
- Support import/export of a versioned JSON configuration.
- Keep stable command identifiers independent of localization and display names.
- Optionally offer future PotPlayer, mpv, or VLC-inspired preset profiles. These are not required for the initial release and should not be advertised as exact compatibility unless verified.

### 5.2 Conflict policy

When a new binding conflicts with another action in an overlapping context, show both actions and the affected contexts. Offer the user a choice to replace the existing binding, select a different binding, or cancel. Do not silently overwrite an unrelated shortcut.

Unknown command IDs and unavailable feature bindings in imported profiles should be preserved where practical for forward/backward compatibility but never executed. Invalid key syntax, duplicate assignments, unsupported schema versions, and unsafe system-wide bindings must produce a clear validation result. Import should not partially overwrite the active configuration without confirmation.

### 5.3 Illustrative configuration schema

The following is a proposed format, not a required literal implementation. Defaults are supplied by the command registry; persisted user configuration contains overrides only. A JSON example omits most bindings for brevity.

```json
{
  "schemaVersion": 1,
  "profile": "default",
  "overrides": {
    "playback.toggle": ["Space"],
    "capture.file.clean": ["Ctrl+S"],
    "capture.clipboard.clean": ["Ctrl+C"],
    "inspector.toggle": ["Tab", "I"],
    "speed.reset": ["\\"],
    "loop.ab.clear": ["Ctrl+L"]
  },
  "interaction": {
    "overlayAutoHideMs": 2000,
    "wheelVolumeEnabled": false,
    "playbackTabInspectorEnabled": true,
    "singleClickPlayPause": true,
    "doubleClickFullscreen": true
  },
  "seek": {
    "fineSeconds": 1,
    "shortSeconds": 5,
    "longSeconds": 30
  },
  "audio": {
    "volumeStepPercent": 5,
    "delayStepMs": 100
  },
  "subtitles": {
    "delayStepMs": 100
  }
}
```

An explicitly empty array unbinds a customizable command; a missing command inherits the default. Validate and normalize key names, modifier order, punctuation escaping, and layout-dependent key representations. Save settings atomically and retain the last valid configuration if writing fails.

## 6. Implementation architecture

### 6.1 Single command registry

Keyboard shortcuts, mouse gestures, overlay buttons, context menus, and accessible controls must invoke a shared command registry rather than maintain separate implementations of playback logic.

```mermaid
flowchart TD
    K[Keyboard input] --> D[Input Dispatcher]
    M[Mouse and touchpad] --> D
    U[Overlay controls and menus] --> R[Command Registry]
    A[Accessibility actions] --> R
    D --> F[Focus and context policy]
    F --> B[Binding resolution]
    B --> R
    R --> C[Capability and state checks]
    C --> E[Playback / UI / capture / AI services]
    E --> S[State and completion events]
    S --> U
```

The command registry should expose, at minimum:

| Field | Purpose |
|---|---|
| `id` | Stable command identifier. |
| `label` | Localizable user-facing name. |
| `category` | Playback, Loop, Capture, Navigation, View, Audio, Subtitles, AI, or Inspector. |
| `defaultBindings` | One or more default keyboard/gesture bindings. |
| `contexts` | Contexts in which the command may consume input. |
| `repeatPolicy` | None, controlled repeat, or coalesced repeat. |
| `availability` | State/capability predicate and an optional unavailable reason. |
| `execute` | Single command handler or dispatch route. |
| `releaseStage` | Feature availability phase; independent from the command's stable ID. |

### 6.2 Native input handling

- Prefer standard native window input and focus events; avoid low-level global keyboard hooks.
- Normalize key-down/up, modifiers, repeat state, mouse wheel delta, and pointer gestures into typed input events.
- Distinguish exact modifier combinations: `Ctrl+Shift+C` must not also trigger `Ctrl+C` or `C`.
- Support keyboard-layout-aware display and editing of OEM punctuation keys. Do not assume US scan codes on every keyboard. Provide an explicit physical-key or logical-key policy if both are supported.
- Handle AltGr, IME input, and dead keys without misinterpreting text entry as playback commands.
- Keep all expensive media operations off the UI event handler. Use asynchronous commands, generation IDs for source/seek requests, cancellation, and bounded work queues.
- UI state, command availability, and visible shortcuts should update from actual player state rather than optimistic duplicated flags.
- Do not block the video presentation or audio callback on shortcut settings, file I/O, screenshot encoding, or AI inference.

### 6.3 Command availability and milestones

The full default map describes the intended product, not a requirement to implement every command in the first build.

| Delivery stage | Shortcut groups and functions |
|---|---|
| Phase 0: hardware/renderer validation | No production shortcut UI required. Test harness controls as needed. |
| Initial Sony-review build | Play/pause, seeks, frame step, speed, A–B loop, captures, previous/next file, open/close, fullscreen, volume/mute, Inspector, overlay visibility, basic scrub interactions. |
| Expanded local playback | Bookmarks, go-to-timecode, undo seek, folder/playlist management, zoom/pan, compact mode, audio track/delay, conventional subtitles, customizable shortcuts, detailed media information. |
| Network and advanced output | URL input, supported streaming/DVR controls, advanced audio modes and view/output settings. |
| Optional local AI | Captions, translation, bilingual rendering, capability reporting, and local model integration. |
| Release hardening | Complete accessibility navigation, keyboard-layout testing, customization persistence, regression and power tests. |

Basic focus-safe input, correct native keyboard behavior, and non-conflicting shortcuts are mandatory from the first interactive build. Later release hardening does not justify deferring those fundamentals. Reserved commands must remain disabled or clearly marked until implemented; pressing them must not trigger unrelated features.

## 7. Acceptance tests

The following tests should be implemented as unit tests where possible and supplemented by Windows integration/manual tests. They describe expected behavior, not results of completed testing.

| ID | Test | Expected result |
|---|---|---|
| KB-001 | Press Space with video focused. | Exactly one play/pause transition. |
| KB-002 | Press Left/Right with no modifier, Shift, and Ctrl. | Correct signed 5 s, 1 s, and 30 s seeks; no duplicate commands. |
| KB-003 | Press comma/period on constant- and variable-frame-rate media. | Playback pauses and moves one actual presentation frame. |
| KB-004 | Repeatedly step backward through 4K 4:2:2 footage. | Correct frames; bounded history memory; cache misses decoded safely. |
| KB-005 | Change speed through presets, then press backslash. | Correct step ordering, endpoint clamping, and reset to 1.0×. |
| KB-006 | Set A then valid B; toggle and clear the loop. | Correct marker state, loop behavior, and restoration of file-repeat state. |
| KB-007 | Set B before a valid A or use reversed/zero-length markers. | No invalid loop; clear feedback. |
| KB-008 | Save and copy a frame with all four capture bindings. | Correct destination, subtitle inclusion, dimensions, and no player UI in output. |
| KB-009 | Copy a selected URL or text with Ctrl+C. | Text is copied; no screenshot is generated. |
| KB-010 | Use Ctrl+Shift+C on the video surface. | Only the subtitle-inclusive clipboard capture command fires. |
| KB-011 | Use Page Up/Down in a folder and in a playlist. | Correct ordering and boundary behavior; proxies/sidecars excluded from automatic folder sequence. |
| KB-012 | Switch source while a preview or seek is pending. | Old requests are canceled or ignored; no stale frame appears. |
| KB-013 | Enter/exit fullscreen and compact mode on multiple monitors. | Window state and bounds restored; no lost input or duplicate playback session. |
| KB-014 | Use 1:1 view, zoom, pan, and reset. | Correct scaling, bounded pan, restored fit view; source unchanged. |
| KB-015 | Scroll with an XPS precision touchpad over video. | No volume change with wheel-volume disabled. |
| KB-016 | Scroll over a playlist or settings panel. | Normal panel scrolling; no playback seek/volume change. |
| KB-017 | Double-click video. | Fullscreen toggles once without two play/pause transitions. |
| KB-018 | Hover and scrub rapidly through a long-GOP source. | Responsive preview, latest target wins, bounded decoding/cache usage. |
| KB-019 | Idle while a menu or keyboard-focused control is active. | Controls remain visible; no focus loss. |
| KB-020 | Idle during normal playback, then move the pointer. | Overlay hides after the configured delay and reappears as expected. |
| KB-021 | Toggle clean view with H. | Overlay stays hidden during ordinary pointer movement and returns on explicit request. |
| KB-022 | Press Tab on video, then use F6 and Tab in UI controls. | Inspector toggles only on video; standard focus traversal works in UI. |
| KB-023 | Enter text with an IME or a non-US keyboard layout. | Text entry is preserved; no accidental playback actions. |
| KB-024 | Hold a screenshot or toggle key. | One action per intended key press; no unintended repeated captures/toggles. |
| KB-025 | Hold a seek or volume key. | Controlled repeat; bounded work queue; final requested state correct. |
| KB-026 | Reassign a shortcut to an existing overlapping binding. | Conflict is detected and resolved explicitly. |
| KB-027 | Export, reset, and reimport customized mappings. | Equivalent bindings restored; invalid imports do not corrupt settings. |
| KB-028 | Press AI shortcuts before the AI module is installed. | Safe unavailable state; no network request, microphone activation, or model download. |
| KB-029 | Invoke seek, A–B loop, or frame step on an unseekable stream. | Command disabled or correctly constrained; meaningful feedback. |
| KB-030 | Compare playback with overlay hidden versus active. | Hidden overlay produces no avoidable continuous UI rendering or diagnostics polling. |
| KB-031 | Press Alt+Tab, Alt+F4, or Windows window-management shortcuts. | Native system behavior is preserved. |
| KB-032 | Navigate controls with only the keyboard and a screen reader. | Accessible labels, focus indicators, activation, and dismissal operate correctly. |
| KB-033 | Adjust audio/subtitle delay in both directions. | Correct sign, 100 ms increments, and displayed synchronization offset. |
| KB-034 | Hide subtitles while an AI generation session exists. | Visibility changes without implicitly changing generation or translation state. |
| KB-035 | Change shortcut profile and click the corresponding overlay button. | Keyboard and UI use the same command handler and observable behavior. |

## 8. Codex implementation brief

Use this document as the canonical default mapping reference. Implement the shared input and command infrastructure before adding large numbers of individual handlers.

Recommended order:

1. Define typed command identifiers, input contexts, binding representations, and command descriptors.
2. Implement native input normalization, focus-aware dispatch, exact modifier matching, and repeat handling.
3. Register the initial Sony-review playback commands against the existing playback service interfaces.
4. Connect overlay buttons and the in-canvas context menu to the same command registry.
5. Implement the Inspector/Tab exception, F6 focus navigation, and text-editing protections.
6. Add capture, A–B loop, frame step, and source-navigation handlers with asynchronous cancellation and capability checks.
7. Implement the pointer/overlay state machine and bounded, cancellable scrub-preview workflow.
8. Add remaining feature commands as their respective modules become available.
9. Implement the shortcut editor, conflict validation, versioned JSON import/export, and safe persistence.
10. Run the acceptance tests and record actual results. Do not claim untested hardware, AI, accessibility, or power behavior as verified.

### Definition of done

- All implemented actions have stable command IDs and are accessible through a shared dispatch path.
- Every published shortcut is mapped to the intended action in its allowed context, or is clearly marked unavailable.
- Text input, system shortcuts, and conventional focus navigation remain functional.
- Capture and seek commands operate on the actual current media state and do not disrupt the normal hardware-decoding pipeline unnecessarily.
- The in-video UI can be hidden completely during playback without disabling routine keyboard control.
- Shortcut conflicts and invalid configurations are handled explicitly, and the documented acceptance tests have recorded outcomes.

## 9. Decisions and remaining verification

The default mapping preserves the previously proposed V1.1 shortcuts, including `Ctrl+S` for saving frames, `Ctrl+C` for clipboard capture, `Tab` for the playback Inspector, and no default wheel-volume action. Additional implementation choices in this document clarify ambiguous behavior: dedicated comma/period frame stepping, context-sensitive Tab, an explicit loop-boundary convention, a proposed visible-controls policy while paused, and a versioned JSON override format. They are proposed defaults and may be revised without changing the product goals.

The command IDs, implementation examples, release-stage assignments, and acceptance tests are specifications, not existing code. No actual playback-engine integration, Windows/NPU feature validation, accessibility audit, or hardware performance test has been performed as part of this document. The main project must validate backend-specific support for precise seeking, extreme playback rates, GPU frame capture, streaming, and AI captions before marking the corresponding features complete.

---

**End of specification.**
