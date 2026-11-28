# Lightweight Windows Media Player

## Product Requirements, Technical Architecture & Implementation Specification

**Version:** 1.0 (engineering draft)  
**Date:** November 25, 2026  
**Language:** English  
**Target platform:** Windows 11, x64  
**Primary reference device:** Dell XPS 13 (2026), Intel Core Ultra 7 355 (Panther Lake / Core Ultra Series 3)  
**Secondary reference device:** Windows desktop with NVIDIA GeForce RTX 3090  
**Working title:** Lightweight Windows Media Player (product name TBD)  
**Intended audience:** Product designer, C++ developer, QA engineer, and Codex coding agent

> **Product thesis:** A beautiful, video-first Windows player that combines the essential capabilities of PotPlayer with a QuickTime-like interface, reliable modern hardware decoding, faithful color and audio reproduction, and exceptional battery efficiency. Professional Sony camera footage is a first-class use case, not an afterthought.

---

## 0. Document status and engineering assumptions

This document consolidates the requested product behavior and proposes a technically realistic implementation. It is a specification, not a claim that the software has been built or tested. The hardware capabilities in Section 5 are based on published documentation; the actual driver, API, decoder, renderer, and power behavior on the reference laptop remain to be measured.

The following decisions are proposed rather than finalized: the working title, keyboard shortcuts, initial dependency choices, exact size/performance budgets, prioritization of additional features, and release schedule. These may be adjusted based on the first hardware tests and usability review. Do not change the underlying product goals merely to make implementation easier.

**Priority definitions:**

- **P0:** Required for the first dependable public-quality version (V1.0), except where a platform capability is explicitly conditional.
- **P1:** Valuable follow-up feature; may ship after V1.0 if it adds risk to the core player.
- **P2:** Optional extension, not necessary for the intended product.
- **Out of scope:** Deliberately excluded unless separately approved.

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
- Build a video editor, transcoding suite, media server, or large media-library management system.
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
| PLAY-01 | P0 | Open local files via dialog, drag-and-drop, command line, and optional file associations. |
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
| UI-02 | P0 | In-canvas settings, menus, playlist, track selection and Tab inspector. |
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
| META-02 | P1 | Sony metadata, recording timecode, camera details when supported by source tags. |
| PWR-01 | P0 | Eco, Balanced and Reference quality modes; no unnecessary background work. |
| PWR-02 | P0 | Event-driven rendering, bounded queues, no busy polling, power comparison with existing players. |
| PRIV-01 | P0 | No telemetry/account/background network requests by default; offline core functionality. |
| REL-01 | P0 | Crash recovery, reliable file/stream switching, diagnostics, reproducible build and dependency inventory. |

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
|                                             | Tab Inspector  | |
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
|              | 4:2:2 10-bit    QSV/D3D11  |  Native |          |
|              +--------------------------------------+          |
+----------------------------------------------------------------+
```

The wireframe represents an interaction state with multiple panels visible; most should normally be hidden. The controls should remain readable at narrow window sizes, collapse secondary buttons into an overflow menu, and be usable with touch and keyboard. Subtitles must not be permanently obscured by the controls; place them above the visible overlay when necessary while minimizing movement.

### 3.3 Overlay states

| State | Behavior |
|---|---|
| Playing, inactive | Hide controls and top overlay after approximately 2 seconds; keep subtitles and deliberately pinned diagnostics visible. In fullscreen, hide cursor when safe. |
| Playing, pointer movement | Reveal controls with a short 150-200 ms transition; preserve video geometry. |
| Hover/dragging controls | Keep panel visible; show preview when applicable. |
| Paused | Show controls by default, allow manual hide; render only when content changes. |
| Menu/inspector open | Anchor panel within canvas; keep keyboard focus; inspector can be pinned independently. |
| Loading/buffering | Lightweight progress or state label, no permanent animation when not needed. |
| Error | Clear, actionable message within canvas, with diagnostics and retry where appropriate. |
| Fullscreen | Same design language and controls, no separate fullscreen UI. |

### 3.4 Native window behavior

- Maintain normal Windows resizing, minimizing, maximizing, snap behavior, per-monitor DPI awareness, multi-monitor movement, accessibility, and system shortcuts.
- Prefer native non-client hit testing (or a supported custom-titlebar implementation) for caption and resize behavior. Validate Windows Snap Layout behavior rather than assuming a frameless window automatically supports it.
- Keep the top title and window controls inside the visual canvas; show on demand in normal mode. Ensure close and exit fullscreen are discoverable.
- Use Direct2D/DirectWrite or another low-overhead native rendering solution. Avoid Electron or a persistent WebView for the core shell.
- Use a single video presentation surface where possible. If a separate compositor visual is needed for controls, verify its impact on DXGI presentation, hardware overlays, HDR, and power.
- Keyboard focus, screen-reader names, contrast, high-DPI hit targets, and reduced-motion preference are required. Do not rely exclusively on hover interactions.

### 3.5 Proposed keyboard map (fully configurable)

The map intentionally avoids depending on a fixed mapping to an existing player. Provide a searchable keybinding editor, conflict detection, reset to defaults, and optional PotPlayer-style preset later.

| Shortcut | Command |
|---|---|
| Space | Play/pause |
| Tab | Toggle technical inspector (preserve normal Tab focus navigation when an interactive panel has focus) |
| Left / Right | Seek -/+ 5 seconds |
| Shift + Left / Right | Seek -/+ 30 seconds |
| , / . | Previous/next decoded presentation frame; pause as needed |
| [ / ] | Decrease/increase speed |
| Backslash | Reset speed to 1.0x |
| S | Save screenshot to local folder |
| Ctrl+S | Copy screenshot to clipboard |
| Shift+S | Save screenshot with subtitles |
| A / B | Set A/B loop boundary |
| Ctrl+L | Clear A-B loop |
| Page Up / Page Down | Previous/next file |
| Ctrl+O | Open local media |
| Ctrl+U | Open network URL |
| Ctrl+Z | Undo last seek |
| Ctrl+Y | Redo seek |
| M | Toggle mute |
| F or Alt+Enter | Toggle fullscreen |
| Esc | Close the topmost panel, or exit fullscreen |
| T | Toggle always-on-top |
| C | Cycle subtitle tracks |
| L | Toggle available live-caption feature/panel |
| Ctrl+Mouse Wheel | Zoom video |
| Mouse Wheel | Volume |
| Double Click Canvas | Fullscreen toggle |
| Single Click Canvas | Play/pause, unless selecting a control or dragging |
| Right Click Canvas | In-canvas contextual menu |

Do not steal the system shortcut Win+Ctrl+L, which opens Windows Live Captions. Avoid accidental play/pause on double-click by resolving click timing or using a consistent gesture policy.

## 4. Playback and navigation behavior

### 4.1 Local playback

Support common containers MP4/MOV/MKV/WebM/MPEG-TS/MXF/AVI and common audio formats. Proprietary or unusual containers should fail with useful messages when unsupported. Respect per-file metadata rather than inferring a codec from an extension.

The engine owns A/V clocks, demuxing, decoder draining, buffering, audio synchronization, frame timing and ordinary format handling. Use timestamps, not a nominal FPS multiplier, for variable-frame-rate media. Correctly handle nonzero start timestamps, negative timestamps, rotation, pixel aspect ratio and discontinuities.

### 4.2 Variable playback speed and slow motion

- Standard presets: 0.1x, 0.25x, 0.5x, 0.75x, 1x, 1.25x, 1.5x, 2x, 3x, 4x; advanced requested target range 0.05x-8x, subject to engine and source limitations.
- Fine speed increments, visible current speed, immediate 1x reset.
- Provide pitch-correct audio at usable speeds. At extreme rates, offer mute or explicit pitch-shift mode and report practical limits rather than promising distortion-free audio.
- Do not interpolate or invent frames in slow-motion analysis. Display actual source frames according to the intended playback cadence.
- Use monotonic clocks and update scheduling when rate changes. If performance cannot sustain the requested speed, expose dropped frames or effective speed.
- For camera clips conformed to a lower frame rate, distinguish stored presentation frame rate from recording/capture frame rate when trustworthy metadata exists.

### 4.3 Frame stepping and A-B loop

- Frame forward advances to the next actual display-order frame. Frame backward uses bounded decoded-frame history, otherwise seeks to an earlier keyframe and decodes forward; latency can be higher on Long GOP content.
- A and B are media timestamps selected from the current displayed frame. B must be greater than A; invalid selection gets a clear message. Default loop interval is [A, B), with B acting as the exclusive endpoint.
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

### 4.5 Previous/next file and playlists

- Default local navigation is based on supported media files in the current directory, sorted by a stable natural name order (e.g., C2 before C10).
- Explicit playlists override folder order. Define behavior at first/last item and optional repeat/wrap policy; default no wrap. Never auto-play an unrelated file after an explicit single-item playback unless user enables it.
- Show previous and next file names on hover; make unavailable actions disabled. File changes should be asynchronous and cancel stale seeks/thumbnails/AI jobs.
- Save per-file progress if enabled; use a privacy toggle and a clear-history action. Use a lightweight local database or atomic JSON storage; handle renamed/moved files predictably.
- Optional P1 bookmarks, chapters, and a lightweight folder/playlist overlay; no automatic recursive indexing of the entire drive.

## 5. Hardware decoding: primary engineering priority

### 5.1 Why Panther Lake matters

Intel's Core Ultra Series 3 datasheet (January 2026, document 872188-001, Section 22.1.1.1, Table 80, printed page 190) lists hardware decode coverage that includes H.264 10-bit 4:2:2 and expanded HEVC chroma/bit-depth support [R1]. The document describes series-level capabilities, and actual performance depends on SKU, bitrate and memory configuration. It does not establish that every combination is usable through every Windows API or application.

The reference laptop has previously shown software decoding in PotPlayer when viewing Sony 4K 24/30 fps 4:2:2 clips. The exact encoding/profile of those original clips is not yet known. Do not interpret PotPlayer's SW label as proof of unsupported silicon, and do not assume all Sony files are HEVC.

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

Manual overrides for Auto, Hardware preferred, software, and individual available backends belong in an advanced settings panel. A strict hardware-only diagnostic mode must fail visibly rather than silently fall back.

### 5.4 Phase 0: hardware verification before UI development

Create a standalone `decode_probe` command-line tool and a reference sample manifest. This is a release gate for the product's unique selling point.

**Inputs to record per test:** source ID and local path, file hash, codec, profile/level, chroma, bit depth, coded dimensions, display dimensions, bitrate, frame rate/time base, GOP characteristics, color metadata, driver/OS versions, adapter LUID, decoder and renderer build IDs. Do not commit copyrighted or private camera media to a public repository.

**Illustrative Windows terminal commands:** use a pinned current FFmpeg build with the required D3D11 and VPL/QSV features. Check the local build first; adapt device initialization and decoder names to that build and the hardware. These commands are examples, not results from the reference laptop.

```powershell
ffmpeg -version
ffmpeg -hwaccels
ffmpeg -decoders | Select-String 'qsv|h264|hevc|av1|vp9'
ffprobe -v error -select_streams v:0 -show_streams -show_format -of json "sample.mp4"

# Software baseline
ffmpeg -hide_banner -loglevel verbose -benchmark -hwaccel none -i "sample.mp4" -map 0:v:0 -an -sn -dn -f null -

# Native D3D11 hardware frames; confirm actual selected format in logs
ffmpeg -hide_banner -loglevel verbose -benchmark -hwaccel d3d11va -hwaccel_output_format d3d11 -i "sample.mp4" -map 0:v:0 -an -sn -dn -f null -

# Intel QSV: AVC input, explicitly select QSV decoder
ffmpeg -hide_banner -loglevel verbose -benchmark -hwaccel qsv -hwaccel_output_format qsv -c:v h264_qsv -i "sample.mp4" -map 0:v:0 -an -sn -dn -f null -

# Intel QSV: HEVC input
ffmpeg -hide_banner -loglevel verbose -benchmark -hwaccel qsv -hwaccel_output_format qsv -c:v hevc_qsv -i "sample.mp4" -map 0:v:0 -an -sn -dn -f null -

# Verify actual renderer behavior, separately from decode-only tests
mpv --no-config --vo=gpu-next --gpu-context=d3d11 --hwdec=d3d11va --log-file=mpv-d3d11.log "sample.mp4"
```

The null-output FFmpeg commands measure a limited decoding pipeline, not playback power, actual presentation, or guaranteed no-copy behavior. Record failures and inspect negotiated frame formats and runtime state. If the null sink/build cannot consume hardware frames, implement an explicit decoder-only probe rather than inserting a hidden CPU download and calling it native decode.

For direct VPL testing [R3, R4]:

- Create a dispatcher session bound to the intended hardware implementation and D3D11 device; reject software runtime for hardware-only tests.
- Parse real headers with `MFXVideoDECODE_DecodeHeader` after preparing appropriate elementary stream data (e.g., container-to-Annex-B conversion when necessary).
- Check parameters with `MFXVideoDECODE_Query`, compare returned values, and log warnings or rejected profiles. Query alone is not proof of actual successful playback.
- Query surface requirements as applicable, initialize decode, submit frames, synchronize and drain. Handle format changes and backpressure correctly; maintain safe surface ownership.
- Record actual FourCC, frame surface type, device binding, decode output timestamps, frame counts, errors and throughput. Validate representative frame output against a software reference using controlled readback outside the production fast path.
- Prove that frames can be imported or processed in the target renderer without an ongoing CPU readback; measure separately from decode-only performance.
- Test D3D11 native decode profile enumeration and output format support, and use D3D12 capability queries only if required.

**Phase 0 gate:** produce `hardware_report.json` and a readable `HARDWARE_VALIDATION.md` with results for each Sony sample and each backend: `not_exposed`, `query_rejected`, `init_failed`, `decode_failed`, `hw_copy`, `hw_native_verified`, or `not_tested`. If hardware decode succeeds but renderer import fails, retain that distinction. If 4:2:2 cannot be decoded in hardware through available drivers/APIs, stop and investigate; do not market unverified support or proceed as though UI work resolved the underlying limitation.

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

### 6.1 Reuse first; specialize only where necessary

The recommended initial architecture is a **C++ native player shell with libmpv as the primary playback engine**. Reuse mature synchronization, decoding, audio, subtitle, seek and streaming behavior. Recent mpv 0.42.0 includes a D3D11 render API for libmpv and a floating OSD layout [R5], making this path worth evaluating. Pin a tested revision; the existence of a D3D11 render API is not a guarantee that it interoperates with every hardware surface or HDR configuration.

Avoid an immediate full rewrite of the media engine. A specialized FFmpeg/VPL path is justified only if Phase 0 proves a meaningful hardware decode advantage unavailable from the primary engine.

| Option | Trigger | Decision |
|---|---|---|
| A: libmpv native render / D3D11VA | Sony samples decode and present correctly with no CPU frame readback | Preferred V1 architecture. |
| B: targeted upstream contribution or maintained engine patch | Driver supports required profile but existing decoder selection, surface format, or renderer import is missing | Prefer small, documented changes and tests. Evaluate maintenance/license impact. |
| C: specialized FFmpeg + VPL engine | VPL can decode and render required Sony media, but A/B cannot reasonably expose it | Build behind a stable engine interface. Reuse FFmpeg/VPL; do not run two full playback engines simultaneously. Budget extra integration and synchronization work. |
| D: software fallback | Hardware, runtime or driver lacks required support | Keep basic playback reliable and clearly report limitation. Do not claim HW support. |

An embedded libmpv D3D11 render context is the first experiment. A native engine-owned video window with an in-window composition/overlay is an alternative if it offers better HDR signaling, power, or interop. Do not choose an OpenGL copy-back route just because it is convenient. Validate video timing, actual presentation mode, compositor interaction, captions, screenshots, and resizing in both candidates.

### 6.2 Proposed technology stack

| Layer | Proposed technology |
|---|---|
| Language | C++20 or newer where supported, RAII, modern standard library |
| Build | CMake + Ninja or Visual Studio generator; pinned compiler and Windows SDK |
| Windowing | Win32, with supported Windows composition APIs as needed |
| Text/UI | Direct2D, DirectWrite; vector icons and native accessibility integration |
| Primary engine | libmpv with tested FFmpeg/libass/libplacebo build |
| Capability probe | FFmpeg/ffprobe, Intel VPL dispatcher/runtime, DXGI/D3D11/D3D12 feature queries |
| Graphics | D3D11 preferred; DXGI flip-model swap chain where application owns presentation |
| Audio | Engine-provided WASAPI; shared/exclusive modes as available |
| State | Small local settings store (atomic JSON or SQLite), bounded LRU caches |
| AI (optional) | Windows Live Captions; experimental Windows AI APIs in a separate provider; evaluated Windows ML/OpenVINO/ONNX providers |
| Test tooling | CTest, unit/integration tests, FFmpeg reference clips, ETW/WPR/WPA, PresentMon or equivalent |
| Distribution | Portable build + optional signed installer; optional MSIX package only when required and validated |

Choose static or dynamic linking after reviewing license obligations and measured footprint. Do not assume that linking a library dynamically automatically satisfies its license.

### 6.3 Logical modules

```text
player/
  CMakeLists.txt
  CMakePresets.json
  README.md
  docs/
    PRODUCT_SPEC.md
    HARDWARE_VALIDATION.md
    ARCHITECTURE.md
    TEST_PLAN.md
    LICENSE_NOTICES.md
    adr/
  src/
    app/                # lifecycle, commands, settings, main thread
    ui/                 # canvas overlay, menus, keyboard, accessibility
    media/              # engine interface, mpv adapter, track/clock state
    decode/             # capability discovery, selection, diagnostics
    render/             # D3D11 surfaces, output color, composition
    audio/              # output policy and device status
    captions/           # track management and subtitle coordination
    capture/            # file and clipboard screenshots
    timeline/           # thumbnail cache, scrubbing, loop and bookmarks
    playlist/           # folder sorting, explicit playlist, navigation
    streaming/          # URL validation and network policy
    telemetry_local/    # in-process metrics and user-requested logs only
    ai/                 # optional provider interfaces, never auto-loaded
    platform/windows/   # Win32/DXGI/WASAPI integration
  tools/
    decode_probe/
    benchmark/
  tests/
    unit/
    integration/
    fixtures/           # synthetic/re-distributable samples only
    hardware/           # manifests, runner scripts, no private samples
  third_party/          # pinned manifests/patches, not arbitrary binaries
  packaging/
```

The structure is illustrative; use simpler module boundaries if the primary engine covers more functionality. Do not create unused abstractions solely to match the tree.

### 6.4 Engine contract and threading

The UI should depend on a small engine interface with typed, asynchronous commands and immutable state snapshots. Keep engine implementation details out of presentation code. Example contract (pseudocode, not a finalized C++ API):

```cpp
class IPlaybackEngine {
public:
    virtual void open(MediaRequest request, RequestId id) = 0;
    virtual void close() = 0;
    virtual void setPaused(bool paused) = 0;
    virtual void seek(MediaTime time, SeekMode mode, RequestId id) = 0;
    virtual void stepFrame(int direction) = 0;
    virtual void setSpeed(double speed) = 0;
    virtual void setLoop(std::optional<LoopRange> range) = 0;
    virtual void selectTrack(TrackKind kind, TrackId id) = 0;
    virtual void requestCapture(CaptureRequest request, RequestId id) = 0;
    virtual PlaybackSnapshot snapshot() const = 0;
    virtual ~IPlaybackEngine() = default;
};
```

Use libmpv asynchronous commands, event notifications and property observation where appropriate; avoid blocking the UI on decode, network I/O or GPU completion. One thread or serialized executor owns engine control; renderer resources obey the selected API's thread-affinity rules. UI reacts to events and schedules presentation only as needed. Background workers use bounded queues and cancellable requests. Snapshot and thumbnail requests carry generation IDs tied to the active media session.

Explicit states: `Idle`, `Opening`, `Playing`, `Paused`, `Seeking`, `Buffering`, `Ended`, `Error`, `Closing`. Handle new-file requests, device reset, display changes, audio device loss and cancellation without deadlock, leaks, use-after-free, or orphan worker processes.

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

### 7.3 Rendering choices

Where the application owns the swap chain, prefer tested DXGI flip-model presentation with bounded frame latency and event-driven pacing. Investigate DirectComposition or engine-native composition only after measuring effects on presentation mode and power. Hardware overlays/independent flip are optimizations, not guarantees; subtitle and UI composition can affect eligibility. Do not force a low-power rendering path that damages color fidelity.

## 8. Audio fidelity

- Support common decoded PCM, AAC, FLAC, ALAC, Opus, MP3, and multichannel audio through the selected engine. Additional codecs depend on the licensed build.
- Default to reliable WASAPI shared mode, respecting Windows-selected device. Offer exclusive mode for supported devices and compatible streams; handle device busy, format mismatch, unplug, suspend, Bluetooth device switch and safe fallback.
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

### 9.2 Windows Live Captions integration (P0, platform-dependent)

Windows 11 Live Captions can generate captions locally; compatible Copilot+ PCs on Windows 11 24H2 or later can translate supported languages into English or Simplified Chinese [R6]. The system feature can be opened using Win+Ctrl+L or supported accessibility settings. The player should provide an in-canvas menu entry and clear guidance to invoke this system feature, using only a documented invocation mechanism if one is available. Otherwise show the shortcut and native settings instructions.

**Important boundary:** Live Captions is a system-owned caption experience. Its window may overlay the screen, not necessarily the player canvas, and should be treated as an explicit exception to the player's in-canvas UI rule. Do not scrape system caption text, inject undocumented events, or represent this as an API for retrieving translations. Do not claim NPU use without reliable platform/provider evidence. Prompt for language pack installation and handle unavailable features; core playback must remain functional.

### 9.3 Native in-player AI pipeline (P1)

As of the document date, Microsoft describes its Windows AI Speech Recognition API as experimental, and lists Live Translation as not yet available for developers [R7, R8]. Evaluate these APIs behind a feature flag; never make a production build dependent on experimental APIs or an unavailable translation interface. Independently evaluate Windows ML or Intel OpenVINO/ONNX Runtime with appropriately licensed models. NPU compatibility, operators, quantization, memory and real-time performance must be verified on the actual processor.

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

### 10.2 Tab Inspector (P0)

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

### 10.3 Camera metadata (P1)

Show source timecode, clip start time, recorded frame rate, camera model, lens, exposure, white balance, gamma/gamut, and other relevant metadata only when the source carries it and a verified parser can read it. Do not invent unavailable Sony metadata. Distinguish container timeline, embedded timecode and wall-clock recording timestamp. Offer a copyable metadata view and optional timecode-based screenshot naming.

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

`Ctrl+U` opens a compact URL panel inside the video canvas. Allow paste, clear and submit. Distinguish direct video URL, playlist manifest, live stream and local network file. No automatic fetching of arbitrary clipboard contents.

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
- Bound decoder, renderer, audio, thumbnail and network buffers. Size them for reorder and latency requirements rather than maximal caching. Release inactive resources promptly.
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
| Power comparison | Demonstrate a measured advantage over software-decoding baseline and characterize relative to native hardware playback in mpv/PotPlayer. Do not assume superiority over a mature hardware player. |
| Network activity on local files | None from core application by default. |

Package and memory targets are secondary to correct playback, color and security. If targets conflict, document a tradeoff decision in an ADR rather than silently deleting required features.

### 12.4 Power benchmark methodology

Test on the actual XPS 13 with the same file, display brightness, resolution, refresh rate, HDR setting, speaker/headphone volume, Windows power mode, GPU driver, charging/battery state, thermal conditions and background tasks. Separate comparison of equivalent output quality from comparison of maximum battery-saving modes. Disable live captions and thumbnails for the base test; measure each optional feature separately.

1. Capture matched system idle power and CPU/GPU utilization after settling.
2. Warm up playback; measure at least 5-10 minutes, repeat at least three times and record median plus variation. Use longer runs where battery telemetry is coarse.
3. Compare our player with PotPlayer configured as observed, PotPlayer with any working HW path, stock mpv using the same hardware backend, and software decode baseline. Record app versions, all relevant settings and actual backend.
4. Use ETW/WPR/WPA, GPU engine counters and presentation traces to determine media/3D/copy activity, CPU wakes, dropped frames and presentation mode; validate transfer path through engine instrumentation. GPU utilization alone does not prove zero-copy.
5. Report measured system power using reliable battery discharge telemetry or suitable external measurement, where available, and optionally package/GPU estimates separately. Account for battery charging and display/system load. Do not compare package-only power to whole-device power.
6. Repeat with paused media, UI visible, seeking, HDR, subtitles, network streams, and optional AI. Investigate regressions and preserve a baseline report in the repo.

## 13. Security, privacy, packaging and dependencies

- No account, telemetry, ads or update polling by default. Local file playback must function offline without model downloads. Network requests occur only for user-opened streams or explicit opt-in actions.
- Use supported OS security features and maintained decoder/network builds; media containers, fonts, playlists, subtitle tracks and streams are untrusted inputs. Apply resource limits, integer-overflow checks, safe path handling, and fuzz/integration regression tests.
- Load only known libraries from trusted application/system locations; prevent DLL search-order hijacking. Do not execute embedded scripts or arbitrary mpv user scripts by default; use isolated config and explicit opt-in advanced customization.
- Store minimal user settings and history locally. Provide clear/reset/delete controls, private mode and configurable screenshot/cache locations. Redact sensitive paths/URLs from diagnostic exports as appropriate; no automatic diagnostic upload.
- Pin exact dependency versions, build hashes/configuration, source URLs and licenses. Generate an SBOM and notices; retain a straightforward upgrade/security patch process. Avoid downloading executable binaries from unverified sources.
- Review actual FFmpeg, libmpv, libass, libplacebo, VPL, model and optional resolver licenses, including their build flags and transitive dependencies. GPL/LGPL obligations depend on the selected build and distribution method; patent/codec licensing may be separate. Decide license and distribution strategy before public release. This document is not legal clearance.
- Portable application core preferred; optional installer supports per-user install, opt-in file associations, clean uninstall, and signing for public builds. AI model packages must remain separate. No forced admin access for normal use.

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
| AC-10 Tab inspector | Displays true codec, backend, negotiated output and fallback state; unknown metrics labeled unknown. No expensive polling while hidden. |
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
- Hardware tests: automated probe plus manual validation on Intel reference laptop, older Intel GPU if available, NVIDIA desktop, and AMD hardware when available. Do not assume identical capabilities across devices.
- Visual QA: compare overlays at multiple sizes and 100/125/150/200% DPI; check SDR/HDR across displays; validate subtitle placement and usability on keyboard-only operation.
- Long-run tests: 2+ hour playback, repeated loops, rapid scrubbing, monitor hotplug, audio endpoint change, lock/sleep/resume, stream reconnect, and device lost/recovery.
- CI builds and deterministic synthetic tests should run without target hardware. GPU/NPU feature tests are tagged, produce machine-readable reports, and run on the actual device. Missing hardware is SKIPPED/NOT TESTED, never PASS.

## 15. Development roadmap and estimated effort

Estimates are effective developer workdays for one experienced C++/media developer using Codex and existing media components. They assume access to the physical reference device and representative Sony clips. They are rough planning estimates, not delivery promises. Workstreams may overlap; unanticipated driver issues or a specialized engine can substantially change the schedule.

| Phase | Scope | Estimated workdays |
|---|---|---:|
| 0 - Capability gate | Gather actual clips, FFprobe metadata, VPL/D3D11 probes, native render/power baselines, engine decision | 2-3 |
| 1 - Engine foundation | CMake, dependency lock, playback engine adapter, async state, hardware backend/fallback | 5-8 |
| 2 - Native UI | In-canvas controls and menus, window management, input, Tab overlay, DPI/accessibility | 4-6 |
| 3 - Core playback features | Captures, subtitles, speed, A-B loop, frame stepping, basic system captions entry | 3-5 |
| 4 - Timeline/navigation | On-demand thumbnails, seek history, folder/playlist navigation, progress persistence | 3-5 |
| 5 - Fidelity | Color/HDR, scaling, audio policies and correctness testing | 4-7 |
| 6 - Network | HTTP/HLS/DASH/RTSP, buffering, URL panel, privacy/error behavior | 2-4 |
| 7 - Release hardening | Power tuning, device/driver regression testing, packaging, documentation and security | 4-7 |
| **V1.0 total** | **Primary engine reuse and conditional hardware integration** | **27-45** |
| 8 - Optional local AI | ASR/translation provider evaluation, NPU validation, bilingual subtitles, cache and export | +7-15 |

A minimal hardware validation and UI proof of concept can precede the full product, but must not be confused with a stable release. If the primary engine cannot access the required Intel path and a separate FFmpeg/VPL playback backend is necessary, re-estimate after Phase 0; a targeted patch might add days, whereas a separate robust backend with A/V synchronization, seek, color and audio handling could add several weeks or more. AI work may be longer if reliable translation models or NPU execution are not readily available.

### 15.1 Deliverables by milestone

- **M0:** `decode_probe`, sample manifest, reference-device report, engine selection ADR, baseline measurements and identified blockers.
- **M1:** Minimal playable native window, verified actual HW/SW status, tested fallback, asynchronous control and repeatable build.
- **M2:** Complete in-canvas UI, keybindings, inspector, core playback and capture features, conventional subtitles.
- **M3:** Professional fidelity, frame review, scrub preview, network playback and navigation; power benchmark and test matrix.
- **M4:** V1.0 portable/installer distribution, documentation, notices, known limitations, verified acceptance results.
- **M5:** Optional AI model/provider packages and integrated local bilingual subtitles after separate validation.

## 16. Risks, tradeoffs and open decisions

| Risk / uncertainty | Impact | Mitigation / decision gate |
|---|---|---|
| Intel advertised 4:2:2 capability not exposed by reference Windows driver or runtime | Critical | Real VPL/D3D11 probes on actual 355, log exact versions; investigate alternate API or driver; no unsupported marketing claim. |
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

### 17.1 Working instructions for the coding agent

Treat this file as the product and engineering specification. The first task is not to create a beautiful UI; it is to determine whether the unique hardware-decoding objective is achievable on the reference machine.

1. Read this specification; create a short implementation plan, `README.md`, issue list grouped by phase, and ADR template. Initialize a reproducible Windows x64 C++ build with pinned dependencies.
2. Implement `decode_probe` and scripts for collecting source metadata, GPU/driver details and reproducible test results. Provide usage instructions for the owner to run on the XPS 13. Do not claim hardware validation unless real logs are supplied.
3. Evaluate a minimal libmpv D3D11 player and VPL/FFmpeg diagnostic paths against the same samples. Select architecture A/B/C/D as described in Section 6 and write down evidence, alternatives and consequences. Do not commit to a custom player engine without this gate.
4. Implement milestones incrementally, beginning with playback control and accurate inspector, followed by the in-canvas UI and remaining P0 functions. Build and test each change. Avoid adding features not justified by the requirements.
5. Maintain an engine-agnostic state model, async event flow, bounded memory, reproducible dependency manifest, and clear diagnostics. Keep GPU resources and media timestamps correct. Do not invent unsupported API functions, driver capabilities, benchmark results or implementation status.
6. Add AI only behind a separate optional provider interface. No model auto-download, cloud inference, undocumented Windows caption scraping or required experimental SDK in the stable core.
7. Record any scope or design deviation in ADRs and update the requirements traceability matrix. Keep `NOT TESTED` separate from failures and passes. For all hardware-dependent claims, attach the actual sample/driver/build IDs and evidence.
8. Deliver build commands, artifact hashes, known issues, test reports and license notices with each milestone. Do not ship a version represented as fully supported until the relevant hardware and QA gates are satisfied.

### 17.2 Initial issue backlog (ordered)

| Issue | Task | Definition of done |
|---|---|---|
| HW-001 | Collect reference sample manifest | Real metadata and expected profile/chroma/depth recorded for supplied clips. |
| HW-002 | Implement hardware capability probe | DXGI adapters, VPL session, actual decode results and structured output. |
| HW-003 | Test mpv native D3D11 and QSV/VPL paths | Logs, frame validity and native/copy status for all critical samples. |
| ARCH-001 | Choose playback engine strategy | ADR with evidence and explicit blockers; no speculative backend rewrite. |
| ENG-001 | CMake and pinned dependency baseline | Reproducible Windows build and minimal smoke test. |
| ENG-002 | Async engine controller and snapshots | Open/play/pause/seek/close state transitions and cancellation tested. |
| UI-001 | Video-first native window | Video canvas and native window interactions, no external control bar. |
| UI-002 | Overlay and keyboard commands | In-canvas controls, auto-hide, context menus, configurable keybindings. |
| DIAG-001 | Real Tab inspector | Actual backend, negotiated surface, color/audio and fallback reporting. |
| MEDIA-001 | Speed/frames/A-B | Core controls and timestamp tests. |
| MEDIA-002 | Subtitle and capture workflows | Correct conventional captions plus independent disk/clipboard actions. |
| NAV-001 | Timeline and file navigation | Bounded previews, next/previous, seek history, optional resume. |
| AV-001 | Fidelity modes and output validation | Color patterns, HDR/SDR and negotiated WASAPI output tested. |
| NET-001 | Authorized streaming | Protocol tests, cancellation, reconnect, URL sanitization. |
| PERF-001 | Measure and optimize power | Reproducible matched benchmark report; no unsupported claims. |
| RELEASE-001 | Package and QA | Acceptance matrix, clean machine test, dependency notices and release notes. |
| AI-001 | Optional local captions/translation | Provider/device/latency/privacy validation; isolated optional package. |

### 17.3 Suggested initial Codex prompt

```text
Implement Phase 0 of the Lightweight Windows Media Player specification.
Target Windows 11 x64 on a Dell XPS 13 with Intel Core Ultra 7 355.
The critical objective is actual hardware decoding and rendering of Sony
AVC and HEVC 10-bit 4:2:2 media, ideally without per-frame CPU readback.

Start with a reproducible C++20/CMake project, an explicit dependency
manifest, a hardware decode probe, and a sample/benchmark reporting format.
Evaluate native D3D11VA in libmpv and a separate Intel VPL/FFmpeg QSV probe.
Do not assume stock libmpv exposes QSV or that an advertised profile works.
Use real sample headers, actual decode, negotiated frame surfaces, and a
renderer interoperability test. Report failures and unknowns explicitly.
Do not build a full custom playback engine before the Phase 0 decision gate.

Produce a README with exact local build/run commands, sample manifest
instructions, structured JSON reports, a readable hardware validation
report template, and an ADR comparing engine strategies. Add unit tests
that can run without the target GPU. Hardware tests must be skipped or
reported as not tested until executed on the physical reference machine.
Do not claim benchmark values, NPU acceleration, or native zero-copy
without evidence. Follow the product requirements in this specification.
```

## 18. Technical references and verification baseline

The following public primary documentation was consulted or is recommended for implementation. Pin relevant versions and recheck current documentation at build time. The product requirements, estimates and proposed design above are original planning recommendations, not measurements from these sources.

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

**The first next action is to run Phase 0 on the physical XPS 13 with original Sony samples.** All subsequent implementation decisions should follow the evidence.
