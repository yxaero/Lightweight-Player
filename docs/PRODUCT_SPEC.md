# Lightweight Windows Media Player

## Product Requirements, Technical Architecture & Implementation Specification

**Version:** 1.2 (consolidated proposed engineering baseline)  
**Date:** November 25, 2026  
**Language:** English  
**Target platform:** Windows 11, x64  
**Primary reference device:** Dell XPS 13 (2026), Intel Core Ultra 7 355 (Panther Lake / Core Ultra Series 3)  
**Secondary reference device:** Windows desktop with NVIDIA GeForce RTX 3090 (Ampere; expect software decoding of Sony AVC/HEVC 4:2:2, verify)  
**Working title:** Lightweight Windows Media Player (product name TBD)  
**Intended audience:** Product designer, C++ developer, QA engineer, and Codex coding agent

> **Product thesis:** A beautiful, video-first Windows player that combines the essential capabilities of PotPlayer with a QuickTime-like interface, reliable modern hardware decoding, faithful color and audio reproduction, and exceptional battery efficiency. Professional Sony camera footage is a first-class use case, not an afterthought.

---

## 0. Document status and engineering assumptions

This consolidated specification replaces the original v1.0 and incorporates the proposed v1.1 amendments, shortcut v1.2, verification methodology and subsequent review corrections. All features are planned; no hardware, power, performance, user-interface or acceptance result has been demonstrated by this documentation. Read [README](../README.md) for document precedence, [DECISIONS](DECISIONS.md) for consolidation choices and open questions, and [ROADMAP](ROADMAP.md) for delivery stages. Historical inputs are preserved under `archive/sources/` and are not implementation authority.

Product goals and requirements are owned here; input bindings are owned by [KEYBOARD_SHORTCUTS](KEYBOARD_SHORTCUTS.md), architecture and runtime contracts by [ARCHITECTURE](ARCHITECTURE.md), Phase 0 execution by [PHASE_0](PHASE_0.md), verification policy by [SELF_CHECK_METHODOLOGY](SELF_CHECK_METHODOLOGY.md), test mapping by [TRACEABILITY](TRACEABILITY.md), and milestones by [ROADMAP](ROADMAP.md). A conflict is a documentation bug; stop and log it rather than silently selecting a convenient interpretation. Proposed engineering decisions require owner review; hardware claims require evidence.

**Priority definitions:**

- **P0:** Required for V1.0 public-quality release unless a platform capability is explicitly conditional; V0.5 is a narrower owner-only milestone.
- **P1:** Valuable follow-up; may ship after V1.0. Trim, advanced audio and AI are not V0.5 blockers.
- **P2:** Research or optional extension, not committed.
- **Out of scope:** Excluded unless separately approved.

Delivery milestones and requirement priority are independent. A partial V0.5 implementation of a P0 requirement does not count as full V1.0 acceptance.

## 1. Executive summary

### 1.1 Objectives

1. Play a wide range of ordinary and professional media, prioritizing hardware decoding of Sony H.264/AVC and H.265/HEVC 10-bit 4:2:2 clips on Intel Core Ultra Series 3 hardware.
2. Reduce CPU activity, memory traffic, unnecessary GPU work, and battery drain. Prefer fixed-function media engines and GPU-resident video surfaces.
3. Present video in one clean, borderless-style window with controls, menus, subtitles, and diagnostics overlaid within the video canvas. Never reserve permanent space for playback controls outside the picture.
4. Preserve the source's creative intent, color, dynamic range, cadence, and audio quality as far as the display and output device permit.
5. Offer essential player functions: subtitles, speed control, A-B loop, screenshots to disk and clipboard, seek previews, technical inspection, file navigation, and network streaming.
6. Support optional on-device speech recognition and translation, leveraging the Windows accessibility feature first and dedicated local AI providers later, without burdening ordinary playback.
7. Keep the application fast to start, privacy-conscious, portable where practical, accessible, and free from advertising, accounts, and unnecessary background services.

### 1.2 Non-goals

- Recreate every legacy format, filter, skin, plug-in, and preference in PotPlayer.
- Develop original video codecs, audio codecs, or a complete media engine from scratch when reliable components can be reused.
- Build a video editor, transcoding suite, media server, or large media-library management system. Exception: single-range trim/export of the current local file (§10.4). Multi-clip timelines, joins, titles, effects, grading, batch transcoding remain out of scope.
- Enable AI interpolation, sharpening, noise reduction, or super-resolution by default.
- Circumvent DRM, paywalls, access restrictions, or protected media paths.
- Require a cloud account, telemetry service, model download, or network connection for local file playback.
- Guarantee all profiles or maximum advertised decode rates on every GPU and driver combination.
- Target macOS, Linux, mobile, or Windows on ARM in the initial release.

### 1.3 Intended users and reference workflows

| Workflow | Desired outcome |
|---|---|
| Sony camera footage review | Open 4K 10-bit 4:2:2 clips immediately, see actual hardware decode status, inspect focus and timecode, navigate adjacent clips. |
| Laptop movie playback | Efficient 4K playback on battery with faithful color, audio tracks, styled subtitles, and minimal UI. |
| High-speed sports or motion analysis | Slow playback without invented frames, precise A-B loops, frame stepping, screenshots and bookmarks. |
| Foreign-language viewing | Use existing subtitles, system live captions, or optional offline bilingual transcription/translation. |
| Network viewing | Open permitted direct media URLs, live streams, playlists, and NAS files with stable buffering. |

## 2. Product scope and requirement matrix

| ID | Priority | Requirement |
|---|---|---|
| PLAY-01 | P0 | Open local files via dialog, drag-and-drop, command line and optional file associations. Preview a connected camera from the Open menu (§4.6). |
| PLAY-02 | P0 | Play, pause, resume, seek, stop, fullscreen, volume, mute, and repeat. |
| PLAY-03 | P0 | Variable speed, pitch preservation option, fine slow-motion control, and 1x reset. |
| PLAY-04 | P0 | Frame forward and frame backward; expose limitations on non-seekable media. |
| PLAY-05 | P0 | A-B loop with visible, editable markers and keyboard commands. |
| PLAY-06 | P0 | Previous/next file within current folder or explicit playlist; stable natural sorting. |
| PLAY-07 | P0 | Hover thumbnails and scrub preview; accurate seek when released. |
| PLAY-08 | P0 | Resume position, undo/redo recent seeks, audio/subtitle track selection, delays. |
| PLAY-09 | P1 | User bookmarks, chapter navigation, playback history controls. |
| PLAY-10 | P0 | Zoom/pan, fit/fill, 1:1 pixel viewing, aspect-ratio correction, metadata rotation. |
| UI-01 | P0 | Video-first window and auto-hiding in-canvas controls; no persistent external toolbar. |
| UI-02 | P0 | In-canvas settings, menus, playlist, track selection and video information. |
| UI-03 | P0 | Native window behavior, keyboard accessibility, DPI scaling, fullscreen. |
| UI-04 | P1 | Compact always-on-top mode and configurable overlay placement. |
| DEC-01 | P0 | Discover GPU and hardware decoder capabilities at runtime; automatically select proven hardware paths. |
| DEC-02 | P0 | Validate Sony AVC 4:2:2 10-bit and HEVC 4:2:2 10-bit clips on the Core Ultra 7 355. |
| DEC-03 | P0 | Broad mainstream codec and container compatibility, with graceful software fallback. |
| DEC-04 | P0 | Avoid CPU frame readback during normal native hardware decoding when possible. |
| DEC-05 | P0 | Explain decoder fallback, adapter choice, frame transfer path and errors in the inspector. |
| DEC-06 | P1 | Expand validated decode coverage for other Intel generations, AMD, NVIDIA, and newer codecs. |
| SUB-01 | P0 | Embedded/external text and image-based subtitles; styled ASS/SSA; language selection and timing adjustment. |
| SUB-02 | P0 | Auto-match local sidecar subtitles; manual loading; legible placement and user size control. |
| SUB-03 | P1 | Dual subtitle tracks and separate original/translated lines. |
| AI-01 | P0 | Discover and offer a supported way to use Windows Live Captions, with truthful integration limits. |
| AI-02 | P1 | Optional in-player on-device transcription and translation, NPU acceleration when available. |
| AI-03 | P1 | Cache, edit where appropriate, and export generated subtitles; no default cloud processing. |
| CAP-01 | P0 | Separate configurable shortcuts for saving screenshots locally and copying them to clipboard. |
| CAP-02 | P0 | Source-resolution capture, no controls; optional subtitles; correct color encoding. |
| CAP-03 | P1 | Additional capture modes: high-bit-depth source appearance, display-appearance screenshot, capture metadata. |
| COL-01 | P0 | Accurate source metadata, range, matrix, transfer, primaries, chroma siting, aspect and bit depth handling. |
| COL-02 | P0 | SDR/HDR10/HLG handling, display-aware output and appropriate HDR-to-SDR mapping. |
| COL-03 | P0 | No default artistic adjustments; explicit high-quality reference mode. |
| COL-04 | P1 | User-selected camera LUTs, including Sony S-Log3/S-Gamut3.Cine, and advanced calibration overrides. |
| AUD-01 | P0 | WASAPI output, track selection, sample-rate/channel reporting, shared and optional exclusive operation. |
| AUD-02 | P0 | No default EQ, normalization, virtual surround or unwanted enhancement; optional pitch-correct speed. |
| AUD-03 | P1 | Validated bit-perfect PCM mode and compatible compressed bitstream passthrough. |
| NET-01 | P0 | HTTP(S) direct media, HLS, DASH, network shares and authorized RTSP streams. |
| NET-02 | P0 | Bounded buffers, error handling, reconnect, live/seekable stream distinction. |
| NET-03 | P1 | RTMP and configurable low-latency live profile; optional M3U playlist import. |
| NET-04 | P2 | Separately maintained authorized site resolver integration; no DRM circumvention. |
| META-01 | P0 | Technical inspector with source, decode, render, audio, subtitle and performance state. |
| META-02 | P1 | Sony sidecar XML, recording timecode, capture rate and camera details with provenance; proxy-aware preview/navigation under PLAY-06/07. |
| PWR-01 | P0 | Eco, Balanced and Reference quality modes; no unnecessary background work. |
| PWR-02 | P0 | Event-driven rendering, bounded queues, no busy polling, power comparison with existing players. |
| PRIV-01 | P0 | No telemetry/account/background network requests by default; offline core functionality. |
| REL-01 | P0 | Crash recovery, reliable file/stream switching, diagnostics, reproducible build, dependency inventory and easy updates for the player's bundled codecs (§13.1). |

| TRIM-01 | P1 | One range per file, shared with the A–B loop markers. Set with `I`/`O` or `A`/`B`; adjusted with trim handles in trim mode (`Ctrl+T`). |
| TRIM-02 | P1 | **Lossless export** by stream copy (no re-encoding), aware of keyframe positions. The panel shows the exact resulting start/end before export. |
| TRIM-03 | P1 | **Presentation-exact target for Long GOP** using verified random-access/preroll and an MP4/MOV edit list; compatibility and dependency constraints must be reported. |
| TRIM-04 | P1 | Preserve metadata: color tags, rotation, timecode (offset to the new start), and camera metadata tracks where the container allows; report anything that could not be kept. |
| TRIM-05 | P1 | Never modify the source. Always write a new file, atomically, with a free-space check. |
| TRIM-06 | P1 | Background, cancellable export with progress. Playback is unaffected. |
| TRIM-07 | P1 | Optional **re-encode export**, clearly labeled lossy, using a verified hardware encoder where available. |
| TRIM-08 | P2 | Smart rendering (re-encode only the partial GOPs at each end). Research only; not committed. |

## 3. User interface and interaction design

### 3.1 Design philosophy

**Video first, UI on demand.** The video canvas fills the client area. All ordinary playback controls appear on top of the video or letterboxed canvas, rather than in a separate title bar, permanently docked toolbar, or detached floating window. Opening or closing the controls must not resize the video or change its aspect ratio.

The visual style should be understated and precise: restrained neutral colors, thin familiar icons, rounded panels, a clean sans-serif typeface, high contrast, subtle opacity, and short transition animations. Avoid persistent gradients, neon effects, heavy shadows, and continuous live background blur. Let the picture itself dominate.

### 3.2 Layout (conceptual wireframe)

```text
+----------------------------------------------------------------+
|  C0042.MP4                                      -   []   X      |
|  3840 x 2160 | 29.97 fps                         [optional top] |
|                                                                |
|                                             +----------------+ |
|                                             | Video info     | |
|                 VIDEO CANVAS                | (when enabled) | |
|                                             +----------------+ |
|                                                                |
|             Original subtitle text / translated line           |
|                          +------------+                        |
|                          | Thumbnail  |                        |
|                          | 00:01:24   |                        |
|              +-----------+------------+-------------+          |
|              |-----A=========o======B-------------  |          |
|              | 01:10    < Prev   Play   Next >      |          |
|              |   CC   1.0x   Volume   Loop   Full   |          |
|              | [H/W · HEVC Main 10]                 |          |
|              +--------------------------------------+          |
+----------------------------------------------------------------+
```

The wireframe represents an interaction state with multiple panels visible; most should normally be hidden. The controls should remain readable at narrow window sizes, collapse secondary buttons into an overflow menu, and be usable with touch and keyboard. Subtitles must not be permanently obscured by the controls; place them above the visible overlay when necessary while minimizing movement.

The dock gives the seek track a full row between its side margins. Elapsed and total time appear below the track. Selecting the current playback speed opens a touch-sized chooser that supports repeated 0.1× changes and reset to normal speed.

#### Video decoder button

Show the decode mode and the selected video track’s encoded codec together on a button in the auto-hiding playback controls. Read the codec identity and profile from the stream feeding the main picture. For example, the same HEVC Main 10 track can read **H/W · HEVC Main 10** or **S/W · HEVC Main 10**. In a narrow window keep the mode and codec visible and place the full profile in the menu. The menu also shows source bit depth and chroma sampling when known. Use **Unknown codec** if the stream cannot be identified.

Use the same current playback snapshot as the video information panel. **H/W** requires observed hardware decoding, including hardware decoding with copy-back. **S/W** means the active decoder is using software. Show **Detecting** while opening or switching and **Unknown** if the mode cannot be verified. A known codec can still be shown in either state. Refresh the label on fallback, file, proxy or video-track change. Clear it when the source closes or playback is audio-only.

Click, tap or activate the button from the keyboard to open an in-canvas menu. Opening it leaves playback alone. Show the actual decoder name and backend when available, identify verified native or copy-back operation, and show the reason for any fallback. The menu offers **Auto**, **Hardware preferred** and **Software** through the same commands as Settings. Keep the selected preference separate from the active mode. On a seekable file, applying a change preserves position, selected tracks and play/pause state. Expose the mode and codec in the button’s accessible name.

### 3.3 Overlay states

| State | Behavior |
|---|---|
| Playing, inactive | Hide controls and top overlay after approximately 2 seconds; keep subtitles and deliberately pinned diagnostics visible. In fullscreen, hide cursor when safe. |
| Playing, pointer movement | Reveal a compact dock centered near the bottom with the existing 150–200 ms transition target. Keep the dock and its controls in the same positions from launch through playback for each input mode. Reserve space for both timestamps and the codec label. The top edge reveals the title and window controls. Preserve video geometry. |
| Hover/dragging controls | Keep panel visible; show preview when applicable. |
| Paused | Show the dock on pause. Let it hide after inactivity so the paused frame can be inspected. Hover, keyboard focus and dragging keep the relevant controls visible. |
| Menu/inspector open | Anchor panel within canvas; keep keyboard focus; inspector can be pinned independently. |
| Loading/buffering | Lightweight progress or state label, no permanent animation when not needed. |
| Error | Clear, actionable message within canvas, with diagnostics and retry where appropriate. |
| Fullscreen | The client fills the current monitor to its four square corners, including the taskbar area. Exiting restores the prior window placement and windowed corner treatment. The dock and controls are shared with windowed playback. |

### 3.4 Native window behavior

- Maintain normal Windows resizing, minimizing, maximizing, snap behavior, per-monitor DPI awareness, multi-monitor movement, accessibility, and system shortcuts.
- The restored window starts at 16:9. On opening a video and during edge or corner resizing, fit the window to the picture's display aspect after pixel-aspect correction and rotation. The entire picture fills the client area at default zoom. Maximize, Snap and fullscreen keep their Windows bounds; fitted video can have bars in those modes.
- Prefer native non-client hit testing (or a supported custom-titlebar implementation) for caption and resize behavior. Validate Windows Snap Layout behavior rather than assuming a frameless window automatically supports it.
- Place the media title in a draggable area on the upper left of the video canvas, with **Close (×)** on the upper right. In windowed mode, place Minimize and Maximize/Restore beside Close. Leave the picture visible between these areas and extend the video to the top edge.
- The title bar follows the overlay visibility rules in §3.3. In fullscreen, keep **Exit fullscreen** distinct from **Close**. Exit fullscreen returns to the window, and Close closes the player.
- Use Direct2D/DirectWrite or another low-overhead native rendering solution. Avoid Electron or a persistent WebView for the core shell.
- Controls must look in-canvas, but need not share a swap chain with video. Compare separate video/UI DirectComposition visuals and engine-native composition with the single-surface alternative; measure power, HDR, subtitle composition and overlay eligibility before choosing (ARCHITECTURE §4).
- Keyboard focus, screen-reader names, contrast, high-DPI hit targets, and reduced-motion preference are required. Do not rely exclusively on hover interactions.

### 3.5 Input and shortcuts

[KEYBOARD_SHORTCUTS.md](KEYBOARD_SHORTCUTS.md) is the sole source of truth for bindings, presets, input contexts, pointer behavior, focus, IME and accessibility dispatch. Use its Command Registry for all input. Feature availability is determined by the product and milestone, not by the existence of a binding.

## 4. Playback and navigation behavior

### 4.1 Local playback

Support common containers MP4/MOV/MKV/WebM/MPEG-TS/MXF/AVI and common audio formats. Proprietary or unusual containers should fail with useful messages when unsupported. Respect per-file metadata rather than inferring a codec from an extension.

The engine owns A/V clocks, demuxing, decoder draining, buffering, audio synchronization, frame timing and ordinary format handling. Use timestamps, not a nominal FPS multiplier, for variable-frame-rate media. Correctly handle nonzero start timestamps, negative timestamps, rotation, pixel aspect ratio and discontinuities.

### 4.2 Variable playback speed and slow motion

- Normal playback target range 0.05x-8x, subject to engine and source limitations. Default ladder and custom speed UI are owned by KEYBOARD_SHORTCUTS §3.3. J/K/L shuttle is capability-gated; true reverse is optional, with explicit fine-seek fallback.
- Fine speed increments, visible current speed, immediate 1x reset.
- Provide pitch-correct audio at usable speeds. At extreme rates, offer mute or explicit pitch-shift mode and report practical limits rather than promising distortion-free audio.
- Do not interpolate or invent frames in slow-motion analysis. Display actual source frames according to the intended playback cadence.
- Use monotonic clocks and update scheduling when rate changes. If performance cannot sustain the requested speed, expose dropped frames or effective speed.
- For camera clips, distinguish stored presentation rate and actual capture rate. For constant-rate footage verified to be conformed without frame removal, restoring original elapsed time requires speed = capture FPS / encoded presentation FPS (e.g. 120→24 = 5x, 60→24 = 2.5x); ordinary 120p stored at 120p is 1x. For VFR, dropped frames or uncertain metadata do not infer a ratio. If calculated speed exceeds the supported range, show it and explain the limitation; do not silently clamp and label it real-time.

### 4.3 Frame stepping and A-B loop

- Frame forward advances to the next actual presentation frame. Frame backward uses the byte-bounded decoded-frame history in ARCHITECTURE §6, otherwise seeks to a valid random-access point and decodes forward; latency can be higher on Long GOP content.
- A/B and I/O share one range model with presentation timestamps. B must be greater than A; invalid selections get clear feedback. Interval is [start, end), excluding the frame at end; an explicit end-of-media boundary permits including the final frame. I/O does not enable looping. If a changed marker makes an active loop invalid, suspend the loop and explain why. Never swap markers silently.
- Show both loop markers, duration, enabled/disabled state and ability to adjust them precisely. Provide clear and temporary-disable commands.
- Exact video frame boundaries are the goal for seekable local media; seamless audio and zero-gap looping may require additional buffering and are not guaranteed for all codecs or streams.
- Reset loop when changing files unless explicitly restoring per-file saved loop markers. Non-seekable live streams disable A-B looping.

### 4.4 Seek previews and scrubbing

Use a fast hover thumbnail above the progress bar, including target timecode. During dragging, coalesce requests and display the latest useful preview; release triggers accurate seek on the main playback engine.

Implementation rules:

1. Never decode the entire file up front just to create previews.
2. Generate thumbnails on demand, using a separate bounded helper decoder or an engine-supported thumbnail API. Prefer nearby keyframes for immediate previews; refine only while the pointer remains in place.
3. Cancel stale requests by generation ID and ignore out-of-order results. Avoid disturbing the main playback clock or flushing its decoder on every mouse movement.
4. Use low-resolution textures (e.g., 240-320 pixels wide), a small LRU cache, and strict memory/IO limits. Suspend or reduce work when main playback is at risk, battery saver is enabled, or the pointer leaves the timeline.
5. Keep thumbnail extraction color-aware so HDR/Log clips do not appear misleadingly washed out. Show buffering/unavailable state for remote media when no preview is possible.
6. For exact seek, decode from a valid seek point to the requested presentation timestamp. Do not promise instantaneous arbitrary-frame access for long-GOP files.
7. Detect compatible Sony proxies (§10.3); use them for thumbnails only, never for accurate frame step, capture, seek or export. If a proxy cannot be verified, fall back to bounded original decoding.

### 4.5 Previous/next file and playlists

- Default local navigation is based on supported media files in the current directory, sorted by a stable natural name order (e.g., C2 before C10). Exclude recognized Sony proxy files and XML sidecars; never traverse a whole card recursively by default.
- Explicit playlists override folder order. Define behavior at first/last item and optional repeat/wrap policy; default no wrap. Never auto-play an unrelated file after an explicit single-item playback unless user enables it.
- Show previous and next file names on hover; make unavailable actions disabled. File changes should be asynchronous and cancel stale seeks/thumbnails/AI jobs.
- Save per-file progress if enabled; use a privacy toggle and a clear-history action. Use a lightweight local database or atomic JSON storage; handle renamed/moved files predictably.
- Optional P1 bookmarks, chapters, and a lightweight folder/playlist overlay; no automatic recursive indexing of the entire drive.

### 4.6 Live camera preview

Choose **Open → Camera** or press **Ctrl+W** to open the camera chooser. Show the available video inputs, including when Windows exposes a single camera. Selecting a device starts its live picture in the playback canvas. Canceling the picker leaves the current source playing. Eligible inputs include a built-in webcam, a USB camera in webcam mode and an HDMI capture device that Windows exposes as a video input.

Label the source **Live** and show the selected device name when controls are visible. The inspector shows the negotiated resolution and frame rate when available. Enable the live indicator only once frames arrive. Preview opens video only, with the microphone off and recording off. Closing the source, switching sources or exiting releases the camera. Startup and session restore require a fresh user action to open it.

If access is denied, the device is busy, or the camera disconnects, show the specific reason when Windows provides it and offer a way to retry or choose another input. Clear the live indicator if the feed ends. The [shortcut map](KEYBOARD_SHORTCUTS.md#37-files-and-playlist) owns the binding.

## 5. Hardware decoding: primary engineering priority

### 5.1 Why Panther Lake matters

Intel's Core Ultra Series 3 datasheet (January 2026, document 872188-001, Section 22.1.1.1, Table 80, printed page 190) lists hardware decode coverage that includes H.264 10-bit 4:2:2 and expanded HEVC chroma/bit-depth support [R1]. The document describes series-level capabilities, and actual performance depends on SKU, bitrate and memory configuration. It does not establish that every combination is usable through every Windows API or application.

The reference laptop previously showed SW in PotPlayer on Sony 4K 24/30 fps 4:2:2 clips; their exact codec/profile is not yet known. Classify them before writing probes. HEVC 4:2:2 10-bit has established support on some Intel platforms (including Ice Lake-era hardware) and QSV implementations, but Windows interop and actual negotiated formats must be tested. Historical 2020 QSV patches do not establish current Windows support. AVC High 4:2:2 10-bit is the critical new Series 3 capability: standard DXVA/D3D11VA exposure, FFmpeg mapping and libmpv import are unresolved. Prefer evaluating Intel VPL/QSV independently. Media Foundation is an exploratory probe, not a promise of an AVC decoder or a default playback engine. GPU marketing names and API queries are not proof of successful decoding. On the RTX 3090 expect SW for AVC and HEVC 4:2:2; confirm rather than treating this as a player regression.

### 5.2 Codec coverage targets

| Source/codec family | Typical characteristics | Target behavior on reference device |
|---|---|---|
| Sony XAVC S | AVC/H.264, often Long GOP; 8-bit 4:2:0 or 10-bit 4:2:2 depending on mode | P0: verify both; 10-bit 4:2:2 is a critical success gate. |
| Sony XAVC S-I | AVC/H.264 All-Intra, commonly 10-bit 4:2:2 | P0: verify real clips including high bitrate; independently test from Long GOP. |
| Sony XAVC HS | HEVC/H.265, typically Long GOP; 10-bit 4:2:0 or 4:2:2 | P0: verify both. |
| H.264 conventional media | 8-bit 4:2:0; additional profiles vary | P0: hardware where supported; software fallback. |
| HEVC Main/Main10 and range extensions | 4:2:0, 4:2:2, 4:4:4; 8/10/12-bit combinations | P0 mainstream + Sony; P1 validate additional profiles and bit depths. |
| AV1 and VP9 | Web and modern local media; profile-dependent | P0 mainstream 4:2:0 hardware where supported; verify unusual profiles later. |
| MPEG-2, MJPEG | Legacy media/camera streams | P0 software coverage; hardware where exposed and useful. |
| VVC/H.266 | Newer codec with series-level advertised capability | P1 research: require runtime/API/decoder support before advertising hardware playback. |
| ProRes, DNxHR and other mezzanine codecs | Professional production media | P1 validate software support and performance; do not promise dedicated hardware decoding. |

Recording format names and supported combinations vary by Sony camera model and firmware; always inspect the actual bitstream. No unconditional 8K or high-FPS guarantee is made. Prioritize 4K 23.976/24/25/29.97/30 fps; then validate 50/59.94/60 and higher when possible.

### 5.3 Backend policy

Use runtime capability detection and a known-good test table rather than hardcoding support by CPU marketing name.

1. Enumerate DXGI adapters, recording vendor/device ID, adapter LUID, driver version and whether the adapter is driving the display. Select the power-efficient, appropriate adapter, not automatically the fastest discrete GPU.
2. Evaluate native D3D11VA hardware decode in the selected playback engine. A modern mpv build offers native and copy-back D3D11VA paths; these are distinct [R2].
3. Independently evaluate Intel VPL/oneVPL (QSV) using the Intel hardware runtime on the same adapter. Test FFmpeg's QSV decoders as well as a direct VPL probe. Do not assume stock libmpv exposes a QSV backend equivalent to D3D11VA; this is a Phase 0 integration decision.
4. Investigate D3D12 Video decode for missing profiles if the OS, driver and selected engine can support the required integration. D3D12 is not a V1 requirement if a simpler path works.
5. On other GPUs, use validated native D3D11VA or available vendor backends; support software decoding as a dependable fallback.
6. Prefer a native GPU-resident path over a copy-back hardware path when correctness and stability are comparable. If only hardware-copy or software decode works, select based on measured performance and power and clearly report the fallback.
7. If initialization or rendering fails, try the next compatible path, preserve media position and selected tracks where feasible, and report the reason. Bound retry attempts and avoid loops.

The [video decoder button](#video-decoder-button) and advanced Settings share the Auto, Hardware preferred and Software preferences. Individual available backends can also be selected in advanced Settings. A strict hardware-only diagnostic must report a visible failure if the requested path cannot run.

### 5.4 Phase 0: hardware verification before UI development

[PHASE_0.md](PHASE_0.md) owns the ordered classification, D3D11 decoder GUID/format enumeration, optional Media Foundation and D3D12 probes, direct VPL and FFmpeg/mpv checks, native interop, fidelity, and matched power baseline procedure. Report each path per sample (query vs actual decode vs GPU render), and distinguish `PASS`/`FAIL`/`NOT_TESTED`/`SKIPPED`/`BLOCKED` from backend outcome codes. Produce the machine-readable hardware report, readable validation summary, and owner-reviewed architecture decision record before Phase 1. If the required AVC path is missing, investigate or explicitly re-scope; no full UI or speculative custom engine before the gate. No private media or unredacted metadata in the repository.

### 5.5 Surface formats and zero-copy definition

Support the actual negotiated decode surface formats rather than assuming all hardware decoders output NV12/P010. In particular, investigate Y210 or alternative packed/planar 4:2:2 formats as exposed by the API and driver. Test component ordering, row pitch, bit placement, chroma siting, resource flags, plane views and surface lifetime. Preserve chroma fidelity until a deliberate final conversion or scaling step.

For this project, **native/zero-copy** means there is no per-frame download to CPU-visible buffers and no CPU-to-GPU re-upload during normal video playback. A GPU-side format conversion or texture copy may still be required; track this separately. Integrated GPUs share physical memory with the CPU, but logical transfers, synchronization and bandwidth still matter. Screenshots, thumbnails, diagnostics and software decoding are explicit exceptions.

```mermaid
flowchart TD
    S[Local file or authorized network stream] --> D[Demux and stream metadata]
    D --> B[Backend selection and capability cache]
    B --> H[D3D11VA native or verified VPL hardware decode]
    B --> C[Hardware copy-back fallback]
    B --> F[Software decode fallback]
    H --> V[GPU-resident surface processing]
    C --> U[Explicit upload / transfer]
    F --> U
    U --> V
    V --> R[Color management, scaling and HDR output]
    R --> P[DXGI presentation + lightweight UI composition]
    D --> A[Audio decode and processing]
    A --> W[WASAPI]
    A -. opt-in .-> AI[Local caption provider]
    AI -. subtitle events .-> P
```

## 6. Engine architecture and implementation strategy

[ARCHITECTURE.md](ARCHITECTURE.md) is the canonical technical design and runtime contract. Use C++20/CMake, native Windows UI and proven media libraries; keep decision logic portable and isolate platform/decode/render interfaces. Evaluate options A (libmpv native), B (narrow maintained patch), C (specialized FFmpeg/VPL or other verified hardware backend) and D (software fallback/explicit scope decision) per PHASE_0. Reuse mature engine functionality; do not assume libmpv exposes QSV or that a successful decode implies correct presentation. The architecture document owns repository layout, state machine, async/threading/ownership rules, bounded caches, and power presentation alternatives.

## 7. Video color fidelity and rendering

### 7.1 Reference behavior

The goal is faithful **appearance**, not a claim of bit-identical pixel output after unavoidable color conversion, scaling or display mapping. Derive input color metadata from stream/container data, including matrix coefficients, range, transfer function, primaries, chroma location, bit depth, mastering data and content-light metadata when present.

- Support common SDR standards (BT.601/BT.709), wide-gamut content (BT.2020 and others as applicable), HDR10/PQ and HLG.
- Preserve high precision during video processing; use suitable high-bit-depth or floating-point render targets where needed. Do not silently reduce 4:2:2 to 4:2:0 for convenience or apply a low-precision conversion without reporting it.
- Avoid applying range expansion twice, incorrect YUV matrices, incorrect chroma siting, or unwanted saturation and contrast boosts.
- Use display-aware output. Handle Windows HDR state, monitor capabilities, swap-chain color space, bit depth, and SDR white level appropriately. For SDR displays, use a documented, tested tone-mapping policy for HDR. For HDR displays, use a supported HDR/scRGB path and correct metadata/signaling where applicable.
- Integrate ICC color management where supported for SDR and appropriate display workflows. Test interaction with Windows color management and HDR to prevent double application. Allow user overrides for incorrect/missing metadata, but clearly identify them as overrides.
- Missing or contradictory metadata should produce a documented heuristic and a visible diagnostic, not an unreported assumption. Preserve source logs separately from the actual applied transform.
- Default off: sharpen, denoise, de-band enhancement, AI upscaling, frame interpolation, dynamic artistic contrast, automatic color filters. High-quality chroma reconstruction and necessary dithering are allowed when justified.
- Support camera Log footage without automatic grading. An optional user-selected Sony S-Log3/S-Gamut3 or S-Gamut3.Cine LUT is a P1 monitoring tool, not a destructive edit or source modification.

### 7.2 Scaling and motion

Provide fit, actual size (1:1 display pixel mapping where possible), fill/crop, zoom, pan and source aspect controls. Preserve pixel aspect ratio and rotation. Offer efficient GPU video-processor scaling and a higher-quality renderer path; choose by verified color correctness and power, not by brand alone.

Use source PTS scheduling and sensible refresh synchronization. Optional P1 refresh-rate switching must be reversible, explicitly configurable, safe across monitors, and not disrupt other applications. Do not interpolate frames by default; accept normal display cadence constraints and report frame repeats/drops in diagnostics.

For an adaptive-sync display, offer opt-in variable refresh rate (VRR) presentation when the selected renderer supports it. Submit frames at their presentation timestamps, keep audio and video on the playback clock, and preserve playback speed. Apply the choice to the playback window and recheck its output when the window moves. Keep synchronized presentation available. Diagnostics distinguish the panel's advertised range, the presentation mode used by the app and any independently observed panel refresh behavior. [Phase 0 acceptance criteria](../tests/acceptance/PERF-AC-00-VRR.md)

### 7.3 Rendering choices

Where the application owns presentation, evaluate fixed-function processing + separate video/UI composition, engine-native presentation and high-precision shader rendering as defined in ARCHITECTURE §4. DXGI flip model, DirectComposition, MPO and independent flip are candidates, not guarantees. Every mode must meet correctness requirements; avoid silent 4:2:2 reduction or color errors to win a power benchmark.

## 8. Audio fidelity

- Support common decoded PCM, AAC, FLAC, ALAC, Opus, MP3, and multichannel audio through the selected engine. Additional codecs depend on the licensed build.
- Default to reliable WASAPI shared mode, respecting Windows-selected device. Offer exclusive mode after V0.5 for supported devices and compatible streams; handle device busy, format mismatch, unplug, suspend, Bluetooth device switch and safe fallback.
- Preserve source sample rate, channel layout and precision when output device and mode allow. Report actual output format and resampling/remixing. Shared mode may mix/resample; it is not automatically bit-perfect.
- Do not apply normalization, EQ, dynamic range compression, loudness enhancement or virtual surround by default. Expose optional controls only if they solve common playback needs.
- At 1x and unity gain, compatible exclusive PCM output with no DSP, resampling, channel conversion or other modification is the P1 bit-perfect target. Verify with a controlled digital capture or equivalent measurement. Software volume, time stretching, downmixing and incompatible device modes invalidate that claim.
- Audio speed control should preserve pitch by default in a validated usable range. Offer alternate mode/mute for extreme speed. Explain that processing changes the signal and cannot remain bit-perfect.
- Optional compressed passthrough is device/codec/driver-dependent. Disable pitch processing, volume modification and incompatible mixing when active; never output invalid passthrough to unsupported devices.
- Display A/V offset and user delay adjustment. Use source timing plus the engine clock for synchronization; preserve state across seeking and speed changes.

## 9. Subtitles and optional local AI captions

### 9.1 Conventional subtitles (P0)

Support external and embedded SRT, ASS/SSA, WebVTT, and image-based PGS/VobSub where supported by the selected engine. Use established subtitle rendering (e.g., libass) for styled ASS. Handle character encodings, embedded fonts with resource limits, language tags, forced/default tracks, and subtitle timing. Never execute arbitrary code from a subtitle file.

Automatically match same-base-name sidecars in the current folder, including language suffixes. Allow selecting preferred language, choosing None, loading a local subtitle file, adjusting offset and size, and overriding placement for accessibility. Preserve authored ASS styling by default with explicit override options. Keep subtitle rendering independent from auto-hide of the control overlay.

P1 dual subtitles should support original and translated lines or two existing tracks, with distinct styling and collision handling. Do not obscure critical video content unnecessarily.

### 9.2 Windows Live Captions integration (P0 for V1.0, platform-dependent; deferred from V0.5)

Windows 11 Live Captions can generate captions locally; compatible Copilot+ PCs on Windows 11 24H2 or later can translate supported languages into English or Simplified Chinese [R6]. The system feature can be opened using Win+Ctrl+L or supported accessibility settings. The player should provide an in-canvas menu entry and clear guidance to invoke this system feature, using only a documented invocation mechanism if one is available. Otherwise show the shortcut and native settings instructions.

**Important boundary:** Live Captions is a system-owned caption experience. Its window may overlay the screen, not necessarily the player canvas, and should be treated as an explicit exception to the player's in-canvas UI rule. Do not scrape system caption text, inject undocumented events, or represent this as an API for retrieving translations. Do not claim NPU use without reliable platform/provider evidence. Prompt for language pack installation and handle unavailable features; core playback must remain functional.

### 9.3 Native in-player AI pipeline (P1)

The source specification records that, as of its document date, Microsoft describes its Windows AI Speech Recognition API as experimental, and lists Live Translation as not yet available for developers [R7, R8]. Evaluate these APIs behind a feature flag; never make a production build dependent on experimental APIs or an unavailable translation interface. Independently evaluate Windows ML or Intel OpenVINO/ONNX Runtime with appropriately licensed models. NPU compatibility, operators, quantization, memory and real-time performance must be verified on the actual processor.

```text
Decoded audio (with source timestamps)
   -> bounded audio tap (only when user enables AI)
   -> optional VAD / audio resampling
   -> local ASR provider (NPU preferred when actually supported)
   -> timed source-language subtitle segments
   -> optional local text translation provider
   -> bilingual subtitle queue and in-canvas rendering
   -> opt-in local cache / export
```

**Requirements:**

- No microphone listening by default. Capture only the selected media audio when using an internal provider; disclose limitations for system-wide Live Captions separately.
- No uploads, cloud inference, or hidden network connections. Model download is explicit, user-approved and separate from the core install. Allow users to remove models and caches.
- Select NPU where supported and verified; provide optional CPU/GPU providers with user permission and battery-aware limits. Keep inference isolated from decoder/render scheduling; do not silently switch to a high-power backend.
- Use source timestamps instead of wall-clock-only alignment. Reset/cancel on seek, track change and file change; avoid duplicate/stale captions; handle speed changes. For prerecorded media, optionally pre-transcribe only when explicitly requested.
- Cache generated subtitles by media identity, audio track, language pair, model/version and provider settings. Do not cache credentials, private URLs, or transient live audio by default. Offer local SRT/VTT export with user confirmation.
- Expose actual provider/device, confidence where meaningful, caption latency and model download status. Clearly label generated translations as machine-generated and potentially inaccurate.
- Battery saving: pause inactive inference, throttle when overloaded, prefer cached results, and allow users to disable AI automatically on battery. Never let ASR interrupt primary playback.
- Respect packaging requirements (e.g., MSIX capabilities) if using system AI APIs; keep the portable core independent if feasible.

P1 engineering targets: evaluate real-time factor <= 1, usable caption latency (initial target under 3 seconds for transcription and under 5 seconds for translation, language/model-dependent), accuracy across representative media, no sustained playback drops, and measured incremental power. These are test targets, not guaranteed capabilities.

## 10. Screenshots and media inspection

### 10.1 Capture behavior

Two independent shortcuts and menu actions are mandatory: save a screenshot to disk and copy a screenshot to the clipboard. Neither should pause or seek the media unexpectedly. Capture the actual currently presented decoded frame, not an unrelated desktop screenshot.

- Default local screenshot: source raster resolution (unless a deliberate rotation/aspect policy is selected), no UI, no subtitles by default, correctly color-managed PNG. Optionally choose JPEG for size or high-bit-depth PNG for supported source/processing paths.
- Default clipboard screenshot: broadly compatible SDR sRGB bitmap with correct tone mapping where necessary; use suitable Windows clipboard formats (e.g., DIBV5/PNG when supported). Clipboard operation must not destroy prior contents on capture failure.
- Optional with-subtitles capture and display-appearance capture; clearly distinguish source-resolution image, visible crop/zoom, LUT-applied appearance, and display-rendered image. No hidden conversion from HDR to SDR without an explicit documented capture policy.
- HDR/Log/high-depth preservation is a P1 advanced mode. Define color profile/metadata and precision; a 16-bit PNG does not automatically preserve HDR semantics or raw YUV samples. Do not advertise a screenshot as lossless source bitstream extraction.
- Use asynchronous GPU readback on request only. Avoid CPU frame transfers during ordinary playback. A small bounded capture queue prevents memory growth during repeated hotkeys.
- File naming: `<source_base>_<timestamp>_<sequence>.png` using filesystem-safe timestamp text, with collision avoidance. Default user-configurable Pictures/Player Captures folder; preserve privacy by avoiding sensitive metadata unless selected.
- Show a minimal nonblocking confirmation or error; optionally reveal the saved file. Do not include the confirmation overlay in the capture.

<a id="102-tab-inspector-p0"></a>

### 10.2 Video information (P0)

A compact in-canvas overlay, inspired by PotPlayer's Tab information display. Provide basic and expanded modes, readable in fullscreen without stealing focus during playback. Update runtime metrics no faster than needed (e.g., 1 Hz when visible). Suspend expensive sampling while hidden. Support copying a sanitized diagnostics report on request.

```text
SOURCE
  File                  C0042.MP4
  Container             MP4
  Codec/profile         AVC / High 4:2:2
  Resolution            3840 x 2160
  Frame rate            29.970 fps (example)
  Chroma / bit depth    4:2:2 / 10-bit
  Bitrate               200 Mbps (example)
  Source color          BT.709 / limited / BT.709 transfer

DECODE / RENDER
  Decode backend        D3D11VA or Intel VPL (actual)
  Device                Intel graphics / adapter LUID
  Decoder state         HW Native | HW Copy | SW | Unknown
  Output surface        Y210 (if actually negotiated)
  CPU readback          None | Active | Unknown
  GPU-side copies       Measured/reported where observable
  Render backend        D3D11
  Output                SDR/HDR, actual color space and bit depth
  Tone mapping/LUT      Off or named active transform
  Dropped/repeated      0 / 0 (example)
  Fallback reason       None or structured error

AUDIO / SUBTITLES
  Source audio          PCM 24-bit, 48 kHz, stereo (example)
  Output audio          WASAPI shared/exclusive, negotiated format
  A/V offset            +2 ms (example)
  Active subtitles      track/language/provider
  AI provider/device    Off or verified provider state

PERFORMANCE
  CPU                   process CPU, defined normalization
  GPU                   video decode / 3D / copy engines if available
  Memory                working set + private bytes (definitions shown)
  Power mode            Eco / Balanced / Reference
  Buffer                current buffered duration for streams
```

All values above are illustrative. The implementation must display measured or explicitly unknown data; never infer active hardware decoding from GPU model, or claim zero-copy from the name of a hardware API. Distinguish decode and rendering adapter, source and output color, source and output audio, and nominal vs measured frame cadence. Include driver version, backend errors and application build ID in expanded diagnostics.

### 10.3 Camera metadata (P1; minimal proxy support in V0.5)

Recognize camera card structures such as `PRIVATE/M4ROOT/CLIP/C0001.MP4`, associated `C0001M01.XML`, and `PRIVATE/M4ROOT/SUB/C0001S03.MP4`. Naming and metadata vary; validate against real cards. Open read-only. Parse XML with a bounded hardened parser (no external entities or DTD); report source provenance, discrepancies and absent fields. Prefer sidecar for verified capture-time camera fields (timecode, capture rate, gamma/gamut, model, lens/exposure), not as an unconditional override of authoritative coded signal/range/matrix/transfer metadata. Display source timecode, media PTS and recording wall clock separately. Use trusted conformance metadata for real-time rate (§4.2). If XML identifies S-Log3/S-Gamut3 or S-Gamut3.Cine, suggest a matching validated monitoring LUT; never apply automatically.

Proxy association: match clip identifier within the same validated card structure, compatible timeline/frame rate and duration within one source frame where meaningful; verify start/offset, cadence and mapping, reject ambiguous or mismatched associations. Generate only on-demand preview thumbnails from the proxy. Log rejection and use original-frame thumbnail fallback. Proxy/XML are not playlist items. All accurate seeks, frame steps, captures and exports use the original.

### 10.4 Trim and range export (P1)

#### B1. Purpose

Let the user cut a single range out of the current file and save it as a new file, like QuickTime Player's trim on macOS, without opening an editor. The common case is pulling a usable take out of a long Sony clip with no quality loss.

#### B2. Requirements

| ID | Priority | Requirement |
|---|---|---|
| TRIM-01 | P1 | One range per file, shared with the A–B loop markers. Set with `I`/`O` or `A`/`B`; adjusted with trim handles in trim mode (`Ctrl+T`). |
| TRIM-02 | P1 | **Lossless export** by stream copy (no re-encoding), aware of keyframe positions. The panel shows the exact resulting start/end before export. |
| TRIM-03 | P1 | **Presentation-exact target for Long GOP** using verified random-access/preroll and an MP4/MOV edit list; compatibility and dependency constraints must be reported. |
| TRIM-04 | P1 | Preserve metadata: color tags, rotation, timecode (offset to the new start), and camera metadata tracks where the container allows; report anything that could not be kept. |
| TRIM-05 | P1 | Never modify the source. Always write a new file, atomically, with a free-space check. |
| TRIM-06 | P1 | Background, cancellable export with progress. Playback is unaffected. |
| TRIM-07 | P1 | Optional **re-encode export**, clearly labeled lossy, using a verified hardware encoder where available. |
| TRIM-08 | P2 | Smart rendering (re-encode only the partial GOPs at each end). Research only; not committed. |

**Out of scope:** multiple ranges, joining clips, effects, titles, audio-only edits, overwriting the original, and trimming network streams.

Container scope for V1 trim: MP4/MOV/M4V (covers XAVC S/S-I/HS). MKV is P2. MXF is out of scope initially.

#### B3. Range model and UX

- **One range model:** start marker and end marker on the media timeline, stored as presentation timestamps. The A–B loop uses it for looping; trim uses it for export. Interval convention `[start, end)`, as in §4.3.
- **Trim mode (`Ctrl+T`):** the timeline shows the range as a highlighted band with two draggable handles, a QuickTime-style look adapted to the in-canvas design language. Handles snap to presentation frames. The preview shows the frame under the handle being dragged. `Esc` exits trim mode; markers persist.
- **Export panel (`Ctrl+E`):** an in-canvas panel, not a separate window. It shows:
  - Range start, end and duration, in timecode when available.
  - **Mode:** `Exact` / `Fast (keyframe)` / `Re-encode` (see B4), with the actual resulting cut points for each mode.
  - For keyframe mode on Long GOP: "Starts N frames earlier than your in-point (nearest keyframe)."
  - For Exact mode on Long GOP: "Uses an edit list and retained decode dependencies. Only validated applications are listed as compatible; other apps may show extra frames or reject the result."
  - Destination folder and file name (editable). Default: next to the source if writable, otherwise the configured export folder.
  - Estimated output size, and free space on the destination.
- **After export:** a non-modal toast with "Show in folder". Optionally open the new file.
- **Default mode:** `Fast (keyframe)` for the initial trim release. All-Intra can be exact via stream copy only once verified. Enable Exact mode for validated codec/container/player combinations after dependency and edit-list tests; decide later whether it becomes default (TRIM-AC-04).

#### B4. Export modes

| Mode | Method | Accuracy | Quality |
|---|---|---|---|
| **Exact** | Stream copy from a verified random-access point; retain decode prerequisites and use edit lists/presentation bounds where verified | Frame-exact target only in tested consumers; All-Intra is simpler, still validate. | Lossless |
| **Fast (keyframe)** | Stream copy from a verified random-access point at/before the in-point; no accuracy claim beyond reported bounds | Start may snap earlier; end may extend to a safe dependency boundary | Lossless |
| **Re-encode** | Decode the range, encode with a selected codec and quality | Frame-exact target in verified consumers | Lossy, labeled as such |

Notes:

- Stream-copy boundaries depend on actual random-access semantics (IDR/CRA/recovery points, open GOP, leading pictures), decode order and dependencies, not just packet keyframe flags. Preserve required preroll/postroll packets; do not assume dropping all PTS >= end is safe. Fast mode reports actual presented bounds including any extension before confirmation. Exact mode must hide preroll/postroll reliably in validated consumers and fail visibly if that cannot be proven. Validate DTS/PTS, muxer behavior and A/V sync; never produce undecodable trailing frames.
- **Re-encode** codec options: HEVC through Intel hardware (HEVC 4:2:2 10-bit encode is listed for Intel hardware; verify on the reference laptop) or 4:2:0 for compatibility. Do not assume AVC 4:2:2 10-bit hardware encode is available; evaluate a verified licensed software encoder (e.g., a suitable x264 build) only if permitted by the distribution decision in SECURITY_AND_RELEASE §2. Don't offer a codec/format combination that hasn't been verified.
- **Smart render (TRIM-08)** must match the source's exact sequence parameters and splice cleanly into the copied stream. It is the most error-prone option; AVC 4:2:2 encoding availability and licensing are unresolved. Research only.

#### B5. Metadata preservation

The trimmed file should still be recognized correctly by the owner's tools (Resolve, Catalyst Browse) as the same kind of Sony clip.

- Before implementing, inventory where the owner's clips carry timecode and camera metadata: a timecode track, Sony's per-frame metadata track, `udta`/`meta` atoms, or only the sidecar XML. Use ffprobe, MediaInfo and a box-level MP4 dump on real files.
- **Timecode:** the output's start timecode equals the source timecode at the actual first presented frame; verify track/drop-frame semantics.
- **Color and orientation:** carry over color tags (`colr`/VUI), pixel aspect ratio and rotation unchanged.
- **Tracks the muxer doesn't understand:** copy them through where the container allows, trimmed to the same range. If a track can't be preserved, list it in the export result. Never drop it silently.
- **Sidecar XML (optional, P1):** write a matching `<output>M01.XML` with adjusted duration and timecode. Only if the parser/writer has been validated against real files and a test confirms the target tools accept it. Otherwise, don't write one.
- After export, run an automatic metadata diff between source and output (ffprobe-level) and show a warning if anything important changed.

#### B6. Audio

- Sony LPCM audio cuts on sample boundaries; align the audio range to the video presentation range.
- AAC or other frame-based codecs (other sources) cut on codec-frame boundaries. Use the edit list to trim the audio presentation exactly, and handle encoder priming correctly.
- A/V sync of the output is a test gate (TRIM-AC-07).

#### B7. Implementation notes

- Use FFmpeg's libavformat directly for demux/remux; it is already a dependency. Trim does not go through the libmpv playback instance and never pauses or seeks the player.
- Run export on a background worker with low I/O and CPU priority, a bounded read buffer and cancellation. Export work must not cause dropped frames during playback; throttle it if it does.
- Write to a temporary file in the destination folder and rename on success. Delete the temporary file on cancel or failure. Check free space before starting and keep checking during the write.
- The edit-list behavior of the chosen FFmpeg build's MP4 muxer must be verified. If it doesn't produce the required edit list for stream copy, write or patch the `elst` box explicitly, with tests.
- Source files on camera cards or read-only media are opened read-only; the source file hash is unchanged after any export (tested).
- Generation IDs: changing files cancels pending export *setup*, but an export already running continues to completion unless the user cancels it, because it has its own handle to the source.

#### B8. Acceptance tests

| ID | Test | Pass condition |
|---|---|---|
| TRIM-AC-01 | XAVC S-I clip, any in/out, Exact mode | First presented frame is the in-point; last is immediately before exclusive out-point (or final frame for EOS boundary); compare decoded frames with software reference. |
| TRIM-AC-02 | XAVC S Long GOP, Fast mode | First and last presented frames match reported safe boundaries, including any adjustment; panel reports correct offset |
| TRIM-AC-03 | XAVC S and XAVC HS Long GOP, Exact mode | First presented frame equals in-point and last precedes exclusive out-point; validate decode and A/V in mpv and QuickTime on appropriate machines |
| TRIM-AC-04 | Exact-mode output imported into DaVinci Resolve | Record the actual result (honors edit list or shows extra frames). Use it to set the default mode. |
| TRIM-AC-05 | Metadata diff, source vs. output | Color tags, rotation and PAR unchanged; timecode offset correct; any dropped track listed |
| TRIM-AC-06 | Resolve / Catalyst Browse recognition | Output still recognized with the same gamma/gamut and clip info as the source, or the gap is documented |
| TRIM-AC-07 | A/V sync of output | Steady-state offset within the §12.3 A/V target at both ends of the range |
| TRIM-AC-08 | Source integrity | Source file hash unchanged; works with the source on a read-only card |
| TRIM-AC-09 | Cancel mid-export; fill the disk mid-export | No partial output left; clear error; player unaffected |
| TRIM-AC-10 | Export during 4K playback | No sustained dropped frames in playback |
| TRIM-AC-11 | Out-point inside a B-frame dependency chain | Output decodes cleanly to its last frame; any extension is reported |
| TRIM-AC-12 | 100 consecutive exports | No memory or handle growth |
| TRIM-AC-13 | Re-encode mode | Output labeled lossy; codec/format matches selection; only verified combinations offered |

#### B9. Estimate

See [ROADMAP.md](ROADMAP.md). The original amendment estimates are archived; Long GOP dependencies, edit lists, metadata and target-app verification make a fixed 1–2 day Exact-mode promise inappropriate.

#### B10. Open decisions

- Whether to promote Exact to default after TRIM-AC-04; initial default is Fast.
- Default destination: next to the source vs. a dedicated export folder.
- Whether to write a sidecar XML for trimmed files.
- Output naming pattern (proposed: `<source_base>_<in-timecode>-<out-timecode>.MP4`, collision-safe).
- Whether trim ships in V1.0 or V1.1 (it is P1; the A–B range infrastructure it depends on is P0).

## 11. Network and streaming playback

### 11.1 Supported source types

| Type | Target | Notes |
|---|---|---|
| HTTP(S) direct media file | P0 | Seek using supported range requests, timeout/cancel. |
| HLS (M3U8) | P0 | Live/VOD, variants, discontinuities, standard accessible streams. |
| MPEG-DASH | P0 | Unprotected manifests and representations. |
| RTSP | P0 | Authorized cameras/feeds; configurable TCP/UDP as supported. |
| SMB/NAS files | P0 | Open ordinary authorized UNC paths or mapped drives. |
| M3U playlists | P1 | Import and navigate supported media references. |
| RTMP | P1 | If enabled in the selected maintained build. |
| YouTube/Bilibili-like web page links | P2 | Optional authorized resolver, distinct from direct streaming; maintenance and platform terms apply. |
| DRM-restricted services | Out of scope | No decryption or access-control bypass. |

### 11.2 UX and reliability

`Ctrl+U` opens a compact URL panel inside the video canvas. Allow paste, clear and submit. On the player surface, an explicit `Ctrl+V` opens one supported playback URL from the clipboard, including an RTMP or RTMPS live address. In an editable field, paste edits the text. Distinguish direct video URL, playlist manifest, live stream and local network file. No automatic fetching of arbitrary clipboard contents.

- Provide bounded adaptive buffering, reconnect with capped backoff, cancellation, connection and read timeouts, and useful errors (offline, forbidden, not found, malformed manifest, unsupported format, etc.).
- Expose live indicator and buffered range. Only allow seek, A-B loop, thumbnails and speed control when the source and buffer support them; distinguish a DVR window from a fully seekable file.
- P1 low-latency mode can reduce buffering with a clear stability tradeoff. Do not apply it to all sources by default.
- Validate TLS certificates and use maintained network libraries. Do not disable TLS verification to make streams play. Redact authorization headers, cookies and signed URL query tokens from logs and history. Do not silently download or execute web content, plug-ins or scripts.
- External resolver integrations, if ever added, must be optional and separately updated, operate only on authorized sources, use argument-safe process invocation, and not compromise local player startup or privacy.

## 12. Performance and power design

### 12.1 Profiles

| Mode | Policy |
|---|---|
| Eco | Prefer verified fixed-function decode and efficient GPU processing, minimize frame transfers, limit or suspend background previews/AI and expensive diagnostics, prioritize battery life. Maintain correct color range and matrix. |
| Balanced | Default: native hardware decode, correct color management, responsive previews, good scaling and normal subtitle rendering. |
| Reference | Prioritize color accuracy, precision, quality chroma reconstruction, scaling, appropriate HDR output, and audio fidelity. Disable enhancements unless chosen. May consume more power. |

Optional automatic battery/AC switching is a user preference, not a hidden change to artistic output. Quality mode selection and actual active settings must be visible. Avoid automatically enabling AI when connecting power.

### 12.2 Power and responsiveness rules

- Prefer native hardware surfaces, same-adapter decode/render where possible, and GPU processing without continuous CPU frame readback.
- Bound decoder, renderer, audio, thumbnail and network buffers. See ARCHITECTURE §6 for extra frame-history and other proposed budgets. Size decoder pools for correct reorder and latency; report decoder pool separately. Release inactive resources promptly.
- Avoid busy loops, high-frequency global timers and permanent high-resolution timer requests. Use waitable events, engine notifications, display pacing and audio event-driven output.
- Do not redraw overlays or poll diagnostics when hidden. When paused, render only on input, resize, subtitle/UI changes or explicit capture. Stop preview jobs promptly and keep AI off by default.
- Keep normal playback unaffected by thumbnails, file scanning, AI or screenshot encoding. Use cancellable tasks, backpressure and appropriate thread priority; do not blindly set all threads to real-time/high priority.
- Avoid cross-adapter copies on hybrid laptops unless measured benefits justify them. Test Windows graphics preference and display routing. Do not keep a discrete GPU awake unnecessarily.
- No tray-resident playback service after exit. No scheduled network jobs, ads, or telemetry in the ordinary core. Respect sleep, lock, wake and display changes; use sleep inhibition only during active playback when appropriate.

### 12.3 Proposed measurable targets

Targets below are aspirations for the reference laptop, to be refined after Phase 0 and baseline measurements. Do not fabricate benchmarks or release claims. Report process metrics separately from whole-system power.

| Metric | Initial target / condition |
|---|---|
| Cold launch to ready window | <= 1.0 s on reference SSD, no AI/model init; record median and p95 across runs. |
| First local video frame | Target <= 1.0 s after open for representative indexed clips; cold vs warm reported separately. |
| Core distribution size | Aim 20-50 MB compressed if feasible without reducing required compatibility; report actual installed size and dependency footprint. |
| Idle memory | Aim <= 50 MB private working set for empty window where feasible; report private bytes and total working set separately. Not a hard gate if reliable libraries exceed it. |
| Idle CPU | Near zero with no AI/network/animation; target <= 0.5% normalized total CPU averaged over 60 s. |
| 4K24/30 Sony hardware playback | Target <= 5% normalized process CPU, zero sustained drops over 10 min, native hardware path for validated samples. |
| 4K50/60 | Smooth on supported reference clips, subject to driver/codec limits and measured performance. |
| Normal video CPU readback | Zero ongoing per-frame readback for verified native hardware path, excluding user capture/thumbnail/test jobs. |
| A/V sync | Target absolute measured offset <= 30 ms in steady state, with no progressive drift; specify test method. |
| Preview responsiveness | Initial cached thumbnail <= 100 ms; uncached local target <= 500 ms median where seekable; never block the UI. |
| Input/overlay responsiveness | Responsive during decode and streaming; target UI response <= 100 ms for ordinary interactions. |
| Incremental playback power | Investigate 1-3 W above matched system idle for representative hardware-decoded 4K24/30 footage; not a promised whole-device or achievable value. |
| Power comparison | Demonstrate a measured advantage over a software baseline where comparable, and characterize relative to Windows Media Player, native mpv and PotPlayer. Compare matched output quality. Do not claim superiority without measurements; if Eco cannot approach the system baseline, document why in an ADR. |
| Network activity on local files | None from core application by default. |

Package and memory targets are secondary to correct playback, color and security. If targets conflict, document a tradeoff decision in an ADR rather than silently deleting required features.

### 12.4 Power benchmark methodology

[OWNER_RUNBOOK.md](OWNER_RUNBOOK.md) owns the matched power procedure, including built-in Windows Media Player, PotPlayer, stock mpv and software baseline, repeated measurements, controlled brightness/refresh/HDR, charging/thermal state, real backend and presentation mode. [PHASE_0.md](PHASE_0.md) defines the initial baseline gate. Use actual whole-device energy or discharge measurements, not GPU utilization or package-only power as a substitute. Mark incomparable, unsupported and unmeasurable cases explicitly.

## 13. Security, privacy, packaging and dependencies

[SECURITY_AND_RELEASE.md](SECURITY_AND_RELEASE.md) owns privacy, threat model, dependency and licensing policy, install/release controls, including a mandatory distribution/license decision before Phase 1. No account, background network, telemetry, mandatory cloud/model download or unapproved access; local playback works offline. Treat media and sidecars as untrusted. Do not commit private clips or sensitive diagnostic data. Release requires evidence and owner sign-off.

### 13.1 Updating playback codecs

**Settings → Update codecs** is the single entry point for updating the decoders supplied with the player. Show the installed version, the available update version and whether the player is already up to date when the approved update source can answer that question. When an update is available, offer one **Install update** action. The player selects a compatible package for its build and handles the files. If the codecs ship inside the playback engine or player, the same action offers the complete compatible update and identifies it as such.

Let the current video finish on the active version. Stage the verified update for the next launch and show when it will take effect. If installation is interrupted or the new version fails its startup playback check, open with the last working version and explain what happened. Provide **Restore previous version** in the same settings screen after a successful update. GPU driver servicing stays with Windows or the hardware vendor.

## 14. Verification plan and release gates

### 14.1 Test media matrix

Obtain short real samples from the user's Sony camera and freely distributable synthetic/known reference assets. Include multiple files for each critical combination, diverse motion and GOP structure, variable metadata, and at least one long clip for stability/power testing.

| Group | Required examples |
|---|---|
| Sony critical | AVC 4:2:2 10-bit Long GOP and All-Intra; HEVC 4:2:2 10-bit; actual 4K24/30 clips; 4K60 if available. |
| Baseline | AVC 4:2:0 8-bit, HEVC Main10 4:2:0, AV1 and VP9; 1080p and 4K; MP4/MKV/MOV. |
| Advanced | HEVC 4:4:4/12-bit as available, high bitrate, interlaced legacy, VFR, 120 fps or higher footage. |
| Color | BT.709 limited/full patterns, BT.601, PQ/HDR10, HLG, gradients, chroma edges, gray ramps, S-Log3 sample, missing/conflicting metadata. |
| Audio | 44.1/48/96 kHz, stereo and multichannel, PCM and compressed tracks, delay/timing and pitch tests. |
| Subtitles | SRT Unicode/CJK, ASS styling and embedded fonts, VTT, PGS, forced/default tracks, malformed files. |
| Network | Controlled local HTTP range server, HLS VOD/live, DASH, authorized RTSP, loss/reconnect/timeout/TLS failure. |
| Robustness | Damaged/truncated files, missing tracks, resolution change, extreme seek, slow NAS, suspend/resume, monitor/audio device changes. |

### 14.2 Acceptance criteria

| Test ID | Pass condition |
|---|---|
| AC-01 Hardware proof | Each critical sample has documented actual hardware capability, runtime result, active renderer path, and logs. Reference AVC/HEVC 4:2:2 samples play natively in hardware if the driver/API supports them; unresolved failures block an unqualified hardware-support claim. |
| AC-02 Fidelity | No obvious chroma swap, range error, color matrix error, unwanted artistic processing or HDR clipping beyond documented tone mapping. Compare test patterns and sample frames against trusted reference transforms and agreed tolerances. |
| AC-03 Native transfer | Instrumentation verifies no steady-state CPU frame readback/re-upload for the claimed native path. Copy-back cases correctly labeled. |
| AC-04 Playback | Open, seek, pause/resume, rate change and file switch without crash or progressive A/V drift. Meet measured performance targets or document exceptions. |
| AC-05 A-B loop | Correct markers, boundary behavior and loop state across 100 cycles of a seekable clip; document audio-gap behavior. |
| AC-06 Preview | Latest scrub request wins; correct target time; no playback disruption or unbounded memory growth under rapid seeks. |
| AC-07 Frame stepping | Correct presentation-frame sequence on representative CFR/VFR clips; backstep limitations handled clearly. |
| AC-08 Captures | Disk and clipboard shortcuts independently produce valid images, correct dimensions/color policy, no UI; optional subtitle capture works. |
| AC-09 UI | Controls/menu/inspector appear inside canvas, video geometry remains unchanged; auto-hide, fullscreen, DPI, keyboard focus and window operations work. |
| AC-10 Video information | Displays observed codec, backend, negotiated output and fallback state. Labels unknown metrics and suspends expensive polling while hidden. |
| AC-11 Subtitles | Embedded/external tracks render correctly; ASS styling, Unicode, delay and selection tested; system captions guidance works on eligible OS. |
| AC-12 Streaming | Controlled HTTP/HLS/DASH/RTSP cases play, cancel and recover as designed; protected/unauthorized sources are not bypassed. |
| AC-13 Audio | Verify actual negotiated output format, routing and shared/exclusive behavior; speed/pitch settings work; bit-perfect label only after separate validation. |
| AC-14 Resource lifecycle | No significant unexplained memory/handle growth after repeated open/close/seek, 100 file switches, long playback, and sleep/wake. |
| AC-15 Power | Produce repeatable benchmark report against baseline players. Record energy/quality tradeoffs and regressions. |
| AC-16 Privacy | Local playback works offline with no core network activity; AI off by default; clean exit without persistent processes. |
| AC-17 AI (P1) | Verified local provider, honest accelerator reporting, timestamp sync, cancellation, cache/export, latency and incremental power tests. |
| AC-18 Packaging | Fresh machine can launch with documented dependencies; no unexpected admin requirement; reproducible build, notices and tested uninstall. |

### 14.3 Testing strategy

- Unit tests: natural sorting, timestamp conversion, loop interval logic, seek history, state transitions, profile selection, metadata overrides, filename safety, cache bounds, and URL policy.
- Integration tests: engine events, open/close/seek cycles, screenshot files and clipboard, subtitle tracks, network behavior, failure recovery, and UI commands.
- Hardware tests: automated probes and owner verification on the Intel reference laptop and RTX 3090 desktop; expect software decode for Sony 4:2:2 on Ampere; use 4:2:0 to test mainstream hardware. Older Intel, AMD and Blackwell are optional expansion when available. Do not assume identical capabilities across devices.
- Visual QA: compare overlays at multiple sizes and 100/125/150/200% DPI; check SDR/HDR across displays; validate subtitle placement and usability on keyboard-only operation.
- Long-run tests: 2+ hour playback, repeated loops, rapid scrubbing, monitor hotplug, audio endpoint change, lock/sleep/resume, stream reconnect, and device lost/recovery.
- CI builds and deterministic synthetic tests should run without target hardware. GPU/NPU feature tests are tagged, produce machine-readable reports, and run on the actual device. Missing hardware on an attempted layer is SKIPPED with reason; unrun tests are NOT_TESTED. See SELF_CHECK_METHODOLOGY for gate and evidence policy.

## 15. Development roadmap and estimated effort

[ROADMAP.md](ROADMAP.md) is the canonical milestone, backlog, dependency and estimate owner. Phase 0 precedes architecture commitment; M1 proves basic playback; V0.5 is the private Sony review build; V1.0 includes the full P0 scope; advanced export and AI may follow. Do not confuse a proposed estimate with a commitment. Re-estimate after Phase 0 and V0.5.

## 16. Risks, tradeoffs and open decisions

| Risk / uncertainty | Impact | Mitigation / decision gate |
|---|---|---|
| AVC 4:2:2 10-bit inaccessible in native Windows API / stock engine | Critical | Enumerate GUIDs/output formats, probe VPL/QSV and optional MF; if needed narrow patch or specialized backend; no hardware claim without actual decode/render. |
| HEVC 4:2:2 10-bit fails via selected Windows path | High | Independent D3D11VA and VPL/QSV probes; verify negotiated format and rendering. |
| Stock libmpv hardware route does not expose required AVC profile or import 4:2:2 surface | Critical | Test native render path first; narrow patch or specialized backend only when justified. |
| Correct HDR/ICC and low-power presentation conflict | High | Measure output fidelity and presentation path; maintain correct color in all modes; explicit tradeoff ADR. |
| Thumbnail helper competes for media engine resources | Medium | On-demand bounded caching, cancellation, reduced work on battery, playback-first scheduling. |
| Windows AI API experimental / translation API unavailable | High for AI only | P0 system Live Captions guidance; optional independent local provider; do not block core release. |
| AI on NPU unsupported for selected models or slower than expected | Medium | Benchmark actual provider, model, operator and quantization support; opt-in alternative or disable. |
| Reverse step / exact loop latency with Long GOP or network media | Medium | Decode forward from valid seek point; bounded frame cache; truthful unavailable state. |
| Broad codec support increases binary size and licensing scope | Medium | Pin lean but compatible build; review obligations and measured package size; do not remove critical codecs blindly. |
| Website streaming resolvers break or violate access constraints | Medium | Keep outside core, authorized sources only; no requirement for DRM services. |
| Over-customized window reduces native accessibility or snap support | Medium | Native non-client behavior, UI automation, DPI/window tests, simpler overlay implementation if needed. |
| Claimed bit-perfect output or zero-copy is not actually achieved | High | Verify with independent instrumentation; label actual and unknown states; separate source/output conditions. |
| User has not supplied original Sony sample files yet | Critical for validation | Request 2-3 short representative clips and `ffprobe` reports; never substitute guessed profiles for test results. |

**Open product decisions:** final product name/icon; distribution/license model; exact default caption/overlay positions; whether previous/next auto-advance is enabled; default quality mode on AC/battery; optional AI provider and supported language pairs; how many legacy formats are worth shipping; whether 16-bit/HDR capture and camera metadata belong in V1.0 or V1.1. Preserve the user's requested core capabilities regardless of these proposed defaults.

## 17. Codex implementation handoff

Start with root [AGENTS.md](../AGENTS.md), then [PHASE_0.md](PHASE_0.md) and [prompts/CODEX_PHASE_0.md](../prompts/CODEX_PHASE_0.md). The independent review protocol is in SELF_CHECK_METHODOLOGY and reviewer prompts. The full ordered backlog is in ROADMAP. Templates and the traceability matrix begin with no completed results. The owner must run hardware/power/UX checks on the target machine, provide redacted reports, and approve architecture/scope decisions. Do not start product UI, AI or trim in Phase 0.

## 18. Technical references and verification baseline

The following public reference links are inherited from the source specification; they were not independently re-fetched in this consolidation. Pin relevant versions and recheck current documentation at build time. The product requirements, estimates and proposed design above are original planning recommendations, not measurements from these sources.

- **[R1] Intel Core Ultra Processors (Series 3), Datasheet Volume 1 of 2**, document 872188-001, January 2026, Section 22.1.1.1 and Table 80 (printed p. 190): https://cdrdv2-public.intel.com/872188/872188-001.pdf — series-level media decode capability, including AVC 10-bit 4:2:2; SKU/API/runtime validation remains necessary.
- **[R2] mpv stable manual:** https://mpv.io/manual/stable/ — hardware decoding, native vs copy-back modes, renderer options, subtitle, capture, playback and audio settings.
- **[R3] Intel VPL / oneVPL dispatcher, samples and specification links:** https://github.com/media-library/oneVPL — runtime discovery and examples.
- **[R4] oneAPI VPL specification (VideoDECODE API):** https://d1c71xsfq9wxv8.cloudfront.net/ci/main/elements/oneVPL/source/API_ref/VPL_func_vid_decode.html — query, header parsing, initialization and decode procedures. Use version matching the chosen runtime; specification root: https://oneapi-spec.uxlfoundation.org/
- **[R5] mpv 0.42.0 release announcement (November 5, 2026):** https://github.com/mpv-player/mpv/discussions/18763 — D3D11 libmpv render API and floating OSD; verify renderer interoperability.
- **[R6] Microsoft Support, Use live captions to better understand audio:** https://support.microsoft.com/en-us/accessibility/windows/use-live-captions-to-better-understand-audio — system-level offline captions, translation availability, shortcut and hardware requirements.
- **[R7] Microsoft Learn, Speech Recognition with Windows AI APIs:** https://learn.microsoft.com/en-us/windows/ai/apis/speech-recognition — experimental status, supported devices and packaging requirements.
- **[R8] Microsoft Learn, Windows AI APIs overview:** https://learn.microsoft.com/en-us/windows/ai/apis — developer API status, including planned Live Translation; recheck before implementation.
- **[R9] FFmpeg documentation:** https://ffmpeg.org/ffmpeg.html — hardware acceleration and device selection; verify build-specific flags with local help.
- **[R10] FFprobe documentation:** https://ffmpeg.org/ffprobe.html — reproducible source metadata collection.
- **[R11] Microsoft Learn, DirectX graphics and gaming:** https://learn.microsoft.com/en-us/windows/win32/directx — D3D11/D3D12, DXGI, presentation and display integration reference.
- **[R12] Microsoft Learn, Windows Audio Session API (WASAPI):** https://learn.microsoft.com/en-us/windows/win32/coreaudio/wasapi — endpoint and audio-session implementation reference.
- **[R13] OpenVINO documentation:** https://docs.openvino.ai/ — candidate optional local inference provider; verify specific models/devices before selecting.
- **[R14] FFmpeg legal information:** https://ffmpeg.org/legal.html — distribution and license review starting point.

---

## 19. Definition of product success

A successful first release opens a real Sony 4K 10-bit 4:2:2 clip, demonstrates the most efficient validated hardware path available on the actual Intel reference laptop, presents the video faithfully in a beautiful unobstructed window, and makes the essential playback functions immediately available without clutter. It can explain when hardware decoding is not possible. It remains reliable for mainstream files and authorized network streams, uses no unnecessary compute or network activity, and does not sacrifice accurate color or audio to create misleading performance claims. Optional AI is a modular enhancement, not a dependency for watching a video.

**The first next action is to classify the original Sony clips, implement/run the Phase 0 probes, and obtain an owner-reviewed architecture decision.** All subsequent implementation decisions should follow the evidence.
