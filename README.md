# Lightweight Windows Media Player — development documentation pack
**Baseline:** v1.2 / keyboard v1.3 / verification v1.1 (proposed consolidated draft, 25 November 2026)
**Target:** Windows 11 x64, Dell XPS 13 Core Ultra 7 355; secondary RTX 3090 desktop
**Status:** Phase 0 includes source inventory, DXGI/D3D11 queries, direct oneVPL decode, Windows decoder output and bounded SDR presentation diagnostics. The Windows tests check actual decoded pixels and MP4 timestamps across five generated clips. Physical evidence stays with the owner. M0 awaits owner acceptance. [Phase 0 verification](reports/pr/M0-probes/VERIFICATION.md) · [Windows decoder verification](reports/pr/HW-002b-Windows/VERIFICATION.md)

A video-first native Windows player with in-canvas controls, faithful playback, modern Sony 10-bit 4:2:2 decode, measured battery efficiency and optional local AI. This pack is designed to become the initial documentation directory of a Codex-driven repository, with independent review and real-device acceptance by the owner.

## Run the local Windows player

For the single-file version, download `Lightweight-Player.exe` from the [latest release](../../releases/latest) and double-click it. You can move the EXE to another folder or drop videos onto it. On first launch it extracts the bundled player and codecs into your local Windows profile and reuses them on later launches. [Fullscreen and playback controls](reports/pr/Local-fullscreen-timeline/VERIFICATION.md) · [NAS playback](reports/pr/Local-nas-playback/VERIFICATION.md) · [UI audit](reports/pr/Local-pixel-audit/VERIFICATION.md)

Double-click **Lightweight Player** in this folder. Choose **Open file** or drop a video from File Explorer. This works for local files, Windows network shares such as `\\server\share\movie.mp4`, and mapped drives such as `Z:\movie.mp4`. Move the pointer over the picture to show the compact playback dock at the bottom center. Hover over the dock to keep it open, or move to the top edge for the title, menu and window buttons. The overlays hide when the pointer rests over the picture, including while paused. Tab reveals the focused control.

Drag the empty space on the opening screen to move the window. The centered bottom bar keeps the same width as a video opens or closes. The timeline spans the bar, with elapsed time below its left end and duration below its right end. Select **1×** or the current speed to open the touch controls. Press **−10%** or **+10%** repeatedly, or choose **Normal speed**. **Done** closes the chooser. The bracket keys **[** and **]** also change speed by 0.1×. Press **backslash** to return to 1×.

Open URL, the options menus, playlist, video information and keyboard shortcut editor share the dock’s charcoal surfaces, light text and amber accents. Menu shortcuts line up on the right. In Open URL, **Clear** sits on the left and **Open** and **Cancel** sit together on the right. [Player appearance and screenshots](reports/pr/Local-player-appearance/VERIFICATION.md)

The window opens at 16:9 and changes shape to match the video, including portrait and anamorphic footage. Drag any edge or corner to resize while keeping the full picture. Closing the video returns the window to 16:9. In fullscreen, maximized or snapped windows, the player keeps the whole picture visible, so bars can appear if the screen and video have different shapes.

Use the number row or **Menu → Window size** to resize the player. **1** gives regular size (one screen pixel per video display pixel), **2** half size, **3** 150%, **4** double size, and **5** the largest window that fits above the taskbar. All five sizes respect the monitor and the controls’ minimum size. The opening screen and audio-only playback use a 960 × 540 logical-pixel reference.

On a touchscreen, tap the picture once to reveal larger controls. Tap empty video again to play or pause. Drag the timeline to seek or the volume rail to change volume. Tap near the top edge for window controls, or press and hold the picture for the menu. Double-tap the picture to toggle fullscreen.

Pinch to zoom and drag with two fingers to move around a zoomed frame. Press **Z** or choose **Framing → Actual size (1:1)** to see the video at its native display size. A small picture is centered, and a large picture shows its center crop. Press **Z** again or **Ctrl+0** to fit the whole picture. Moving the mouse brings back the compact dock.

| Action | Control |
| --- | --- |
| Open a local file | Ctrl+O or drag and drop |
| Paste a playback link | Copy a complete RTMP or RTMPS playback address, focus the player and press **Ctrl+V**. Playback starts immediately when the stream is available. **Menu → Paste and play URL** does the same. Pasting a direct HTTP(S) MP4 link opens it with the existing download behavior. |
| Enter a live address manually | Press **Ctrl+U**, paste the address in the URL field and choose **Open**. The dock shows **Live** for RTMP streams. Press **Ctrl+Shift+W** to disconnect. |
| Open a direct MP4 address | Press **Ctrl+U**, enter a direct HTTP or HTTPS address and choose **Open**. By default the player waits for the full download. Select **Play available part early** to watch and seek through the first three seconds of eligible fast-start, constant-frame-rate, video-only H.264 files. The timeline shows the last available picture. After the download finishes, playback continues from your position, including when paused. Other supported MP4s open after downloading. Reopen **Ctrl+U** and choose **Cancel** to stop a pending download. [Early playback](reports/pr/Local-direct-url-progressive/VERIFICATION.md) |
| Interrupted downloads | **Reconnecting download…** means the player is requesting the missing bytes. Recovery requires a server that supports byte ranges and identifies the file version. The total download limit is 64 MiB and 30 seconds. [Reconnect checks](reports/pr/Local-direct-url-recovery/VERIFICATION.md) |
| Play a selection of local files | Select several files in **Ctrl+O** or drop them together. **Ctrl+P** opens the playlist inside the picture. Choose a row and press **Enter** or **Play selected**. With the list closed, **Page Up** and **Page Down** move through the selected files in order. Opening a single file returns to folder navigation. |
| Open a local folder | Ctrl+Shift+O or Menu → Open folder. Playback starts with the first supported file in filename order (C2 before C10). |
| Move between files in the same folder | Page Up goes back one file and Page Down goes forward one. Menu → Files in this folder shows the two neighboring filenames. Playback stays on the current file at the end. |
| Play or pause | Space |
| Resume a local file after reopening it | Turn on **Menu → Settings → Remember playback positions**. The default is off. Closing the file or exiting saves its position. Reaching the end removes it. **Clear saved playback positions** erases the saved positions, and turning remembering off also erases them. |
| Seek five seconds | Left or Right |
| Undo or redo a seek | **Ctrl+Z** returns to the position before a keyboard seek, timeline release or jump to a marker. **Ctrl+Y** or **Ctrl+Shift+Z** goes forward again. The player keeps 32 completed seeks for the current file. |
| Preview a point on the timeline | Hover over the seek bar, or press and drag it with a mouse or finger. The card shows the target time and a nearby picture. Release to seek the original video. |
| Step one frame in a video file | Comma for the previous frame, Period for the next |
| Repeat the current file | Press **R** or choose **Playback → Repeat current file**. The check mark shows when repeat is on. An active A/B range takes priority. Opening another file starts with repeat off. |
| Mark a range | Pause on a frame. **I** sets In and **O** sets the exclusive Out. **A** sets the same In point and **B** sets Out and enables looping. |
| Use the marked range | **Shift+B** toggles looping, **Shift+I** or **Shift+O** jumps to a marker, and **Ctrl+L** clears both. Menu → Review range shows both times and their duration. Choose **Set Out to end of file** to include the final picture. |
| Change volume or mute | Scroll over the picture or volume control, or press Up or Down. Each wheel notch changes player volume by 5 percentage points. Press M to mute. |
| Change brightness or volume with the mouse | Hold the right button on the picture and drag up to raise the level or down to lower it. Start on the left for Windows brightness on a supported built-in display. Start on the right for player volume. Both sides adjust volume on a touchless desktop or a display without usable brightness control. |
| Scan through a video | Hold the right button and drag horizontally. Move right to go forward or left to rewind. Moving farther from the starting point increases the rate. Release to stop scanning. A right click opens the menu. |
| Switch audio tracks | Press **Shift+M** to cycle, or choose a named track under **Menu → Audio**. |
| See video information | Press **Caps Lock** on the video or **Ctrl+I** for compact information. **Ctrl+Shift+I** opens detailed media information. **Tab** moves focus through the playback controls. |
| Adjust audio timing | **Ctrl+Shift+[** advances audio by 100 ms. **Ctrl+Shift+]** delays it by 100 ms. **Ctrl+Shift+backslash** resets the offset. |
| Enter or leave fullscreen | F11 or Alt+Enter fills the current monitor with square corners. Escape restores the previous window. |
| Choose a camera | Ctrl+W, Ctrl+J or Menu → Open camera |
| Close the current source | Ctrl+Shift+W or Menu → Close current source |
| Inspect the codec or change decode preference | Select the decoder badge next to the clock |
| Change speed or shuttle | `[` / `]` step through 0.05×–8×. Backslash restores 1×. L shuttles forward, K pauses and J backs down or seeks back one second. Hold K and press J or L to step frames. |
| Save a still frame | Ctrl+S saves a clean PNG. Ctrl+Shift+S includes visible subtitles. Choose the destination under Menu → Frame capture. The default is Pictures → Player Captures. |
| Zoom and pan | Ctrl+= / Ctrl+- zoom from the center. Ctrl+wheel zooms at the pointer. Ctrl+Shift+arrows pan the picture and Ctrl+0 fits it to the window. |
| Show, choose or load subtitles | **Ctrl+Shift+T** opens a local SRT, WebVTT (.vtt), ASS or SSA file. The default view respects authored ASS/SSA styling. A matching `Travel.cut.srt` beside `Travel.cut.mp4` loads automatically and preserves an already selected embedded track. **C** shows or hides subtitles, **Shift+C** cycles tracks, and **Menu → Subtitles** controls size, timing and font. |
| Adjust subtitle timing | Ctrl+[ moves cues 100 ms earlier, Ctrl+] moves them 100 ms later, and Ctrl+backslash resets the delay. |
| Move subtitles higher or lower | **Menu → Subtitles → Position** raises or lowers text in 5-point steps. **Reset position** restores its original height. ASS signs with explicit coordinates can keep their authored placement. |
| Use Windows Live Captions | Open **Menu → Subtitles → Windows Live Captions** for setup instructions. On Windows 11 22H2 or later, **Windows+Ctrl+L** opens the system caption window. **Esc** closes the player's guide and returns focus to playback. |
| Customize keys | Menu → Keyboard shortcuts offers Player and Editor presets, a searchable editor and local JSON import. In Editor, Left and Right step frames, Ctrl+arrows seek five seconds, and Alt+arrows seek thirty. |
| Check or repair the playback component | Menu → Settings → Update codecs shows the installed verification result and opens the local component picker. |
| Surround, exclusive output and Dolby/DTS receivers | Under **Menu → Settings → Audio output**, request WASAPI exclusive mode or AC-3, E-AC-3, TrueHD and DTS-HD bitstream output. Both preferences are off by default. They apply on the next open, or choose **Apply now** to reopen at the same position. Video information shows the requested mode alongside the runtime's reported channel layout, sample format and output driver. A reported bitstream gives the receiver volume control. Physical surround and exclusive access still need device verification. |
| Video signal | Video information shows the source transfer and primaries alongside the renderer's target. For example, a source may report **PQ · bt.2020** while the renderer targets **gamma2.2 · bt.709**. Physical display output is shown as **Unknown**. Frame capture accepts SDR sources. |
| Audio output stops | If the playback clock stops while playing, the player restarts the audio output. If the output still does not respond, video continues without sound, or an audio-only file pauses, with a notice. If the playback engine stops answering, the player closes the source with a message. |

Frame capture supports SDR sources within the format and dimension limits reported by the player. The frame-capture menu also offers clean and subtitle-inclusive clipboard commands. The clipboard bitmap has been checked independently in memory. Publishing it to an isolated Windows clipboard still needs verification.

Timeline thumbnails are generated on demand and cached in memory. The card marks a verified Sony preview copy **Proxy**. When a candidate does not match, the player tries the original. Battery saver, playback pressure, HDR/Log and unverified color can limit the card to the target time. The thumbnail represents a nearby quarter-second interval. The release seek uses the exact time selected on the rail. [Timeline preview verification](reports/pr/Local-seek-preview/VERIFICATION.md)

Frame marking uses the original file. It is available on supported local MP4s with a single AVC or HEVC video track and a readable frame timing table. Pause before setting a point. If you press a marker key during a frame step or seek, the player can ask you to wait. Press the key again once the picture settles. [Review range checks](reports/pr/Local-presented-range/VERIFICATION.md)

For indexed local Matroska video, the player looks back up to 120 seconds for an embedded subtitle that spans a seek or track change. On the generated test movie, switching between two 80-second cues at 30 and 74 seconds preserved the paused position and displayed the selected text. Files without a usable subtitle index retain the shorter lookup window. [Subtitle verification](reports/pr/Local-matroska-cue/VERIFICATION.md)

The H/W–S/W button shows the primary video track’s codec and available profile, such as **H.264 High** or **HEVC Main 10**. Select it to see the raw codec ID, active decoder and decode preferences. While the decoder changes, the button shows **Detecting** until the runtime reports the result. This preview accepts the runtime pinned to its build. Install a newer player build to move to a different codec version.

To rebuild on Windows with the project's provisioned native tool directory and stock mpv executable, run the following from the project root. Set the variables to the corresponding local paths first.

```powershell
.\scripts\Build-Phase0.ps1 -ToolRoot $toolRoot -BuildDirectory $buildDirectory -Configuration Release
.\scripts\Install-LocalPlayer.ps1 -BuildDirectory $buildDirectory -MpvPath $mpvPath
```

The installer verifies the runtime, creates a versioned per-user installation and points the folder shortcut to that build. The [local preview acceptance criteria](tests/acceptance/UI-LOCAL-PLAYER.md) govern this interface. The architecture and release gates below still apply to distributing it.

For private sharing, the player will include its codec runtime and the notices for that exact version. M0 checks whether clean builds reproduce the package and whether the extracted player loads those files. The owner reviews the package and its corresponding source before sharing. [Codec build checks](tests/acceptance/LIC-001-CODEC.md) · [Packaging decision](docs/DECISIONS.md)

The M0 embedded-player diagnostic checks what the selected decoder actually sends to a native D3D11 window, compares the back buffer with generated reference frames, and tests closing during playback. A separate startup test measures fresh processes with empty and populated shader caches. [Embedded D3D11 runbook](docs/OWNER_RUNBOOK.md#embedded-libmpv-on-a-real-d3d11-window)

## Start here
1. Read this file, [AGENTS.md](AGENTS.md) and [DECISIONS](docs/DECISIONS.md); approve proposed defaults or record changes.
2. Owner: use [the HW-000 collection commands](docs/OWNER_RUNBOOK.md#hw-000-private-collection) and the [accepted test procedure](tests/acceptance/HW-AC-00.md) to inventory selected Sony files locally. Keep media and raw reports outside this folder.
3. Independent reviewer (Claude or another reviewer): use [REVIEW_ACCEPTANCE](prompts/REVIEW_ACCEPTANCE.md) to write/approve tests for Phase 0.
4. Codex: open [PHASE_0](docs/PHASE_0.md), then use [CODEX_PHASE_0](prompts/CODEX_PHASE_0.md). Work on one issue at a time, no full UI yet.
5. Owner runs probes and benchmarks on actual machines. Reviewer audits evidence; owner approves backend ADR and licensing decision. Only then start M1.

## Document map and ownership
| File | Authority |
|---|---|
| [PRODUCT_SPEC](docs/PRODUCT_SPEC.md) | Product goals, 54 requirement IDs, playback/UI/AV/AI/network/trim semantics and acceptance conditions |
| [ARCHITECTURE](docs/ARCHITECTURE.md) | Backend candidates, interfaces, concurrency, presentation and resource budgets |
| [PHASE_0](docs/PHASE_0.md) | Ordered technical experiments and architecture gate |
| [KEYBOARD_SHORTCUTS](docs/KEYBOARD_SHORTCUTS.md) | All input bindings, focus, gestures, presets, commands, 48 input tests |
| [SELF_CHECK_METHODOLOGY](docs/SELF_CHECK_METHODOLOGY.md) | Implementer/reviewer/owner roles, status and gate/evidence policy |
| [TEST_PLAN](docs/TEST_PLAN.md) | Test layers, fixtures, independent oracles, supplementary acceptance design |
| [TRACEABILITY](docs/TRACEABILITY.md) | Initial requirement-to-test map; all untested |
| [ROADMAP](docs/ROADMAP.md) | Milestones, scope, estimates and issue order |
| [OWNER_RUNBOOK](docs/OWNER_RUNBOOK.md) | Physical-device setup, power protocol and UX check |
| [SECURITY_AND_RELEASE](docs/SECURITY_AND_RELEASE.md) | Privacy, untrusted input, dependencies/licensing, release gates |
| [DECISIONS](docs/DECISIONS.md) | Change provenance, resolved proposals, unresolved owner decisions |
| [ADR template](docs/adr/ADR_TEMPLATE.md) | Evidence-based architecture decision record |
| [AGENTS](AGENTS.md) | Short repository-wide coding-agent instructions |
| [prompts](prompts/README.md) | Copy/paste work briefs for Codex and independent reviewer |
| [templates](templates/README.md) | Empty report/manifest, PR, benchmark, owner signoff and release templates |
| [archive](archive/README.md) | Exact original inputs, historical reference only |

### Precedence and change control
The active product spec incorporates the amendments. The archived v1.0 spec and v1.1 amendments, old keyboard docs and original verification draft are not live authority. Each active document owns its domain as above. On overlap, the owning file wins; genuine ambiguity or conflict is a documentation bug: log it and obtain clarification before changing behavior. Do not create a second independent keyboard map, list of power defaults or schedule. Record owner-approved changes in DECISIONS/ADR, update the relevant owning doc and traceability, request independent review. Prompts summarize instructions, never override normative docs.

## Delivery model
M0 hardware validation → M1 foundation → M2 private V0.5 Sony review → M3 expanded local/network/fidelity → M4 V1.0 → M5 optional local AI/advanced features. Phase 0 must precede full UI. Licensing and distribution decision precedes Phase 1. P0 means V1.0 scope, not all features in V0.5. No dates promised.

## Files to commit vs keep private
Commit active docs, sanitized reports approved by owner, source code, protected acceptance tests, fixtures with verified rights, dependency locks and generated release notices. Keep originals, actual camera cards, paths/raw logs, machine identifiers/PII and model caches outside repo or in explicitly private ignored directories. The archive contains specification text only, no real footage. Do not treat examples as implemented scripts or test outputs. Templates intentionally contain nulls/NOT_TESTED; fill them after actual execution.

## Pack verification
The pack was checked for source preservation, internal Markdown link targets, JSON template parsing, archive integrity and requirement-ID coverage. That is document QA only. No fresh external technical audit or target-machine execution occurred. Published technical references are inherited from the original specification and must be rechecked against pinned versions.

## License
The player's source code is licensed under the [GNU General Public License v3.0](LICENSE). The portable release also contains a GPL build of mpv and FFmpeg; see [THIRD-PARTY-NOTICES](THIRD-PARTY-NOTICES.md) for versions and source locations.
