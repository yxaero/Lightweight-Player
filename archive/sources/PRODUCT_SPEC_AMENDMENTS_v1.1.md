# Lightweight Windows Media Player — Specification Amendments

**Document:** `PRODUCT_SPEC_AMENDMENTS.md`
**Version:** 1.1
**Amends:** `PRODUCT_SPEC.md` v1.0 (engineering draft, November 25, 2026)
**Companion:** `KEYBOARD_SHORTCUTS.md` v1.2
**Status:** Proposed. Apply before Phase 0 begins.
**Intended audience:** Product owner, C++ developer, QA, Codex coding agent

> Where this document and `PRODUCT_SPEC.md` v1.0 disagree, this document wins. Part A amends existing sections. Part B adds a new feature section (Trim and range export). When the product spec is next revised, fold these changes in and retire this file.

---

## Summary of changes

| ID | Affects | Change |
|---|---|---|
| A1 | §1.2 Non-goals | Carve-out for single-range lossless trim |
| A2 | §5.1, §5.2, §5.4, §16 | Split the decode risk: HEVC 4:2:2 is likely solvable; AVC 4:2:2 10-bit is the real gate. New Phase 0 steps. |
| A3 | Header, §14.3 | Secondary RTX 3090 device: expect software decode for Sony 4:2:2 |
| A4 | §5.4, §12.3, §12.4 | Add Media Foundation as a probe path and Windows Media Player as a power baseline |
| A5 | §15 | New V0.5 "Sony review build" milestone; V1.0 estimate marked as needing re-estimation |
| A6 | §4.4, §4.5, §10.3, COL-04 | Sony sidecar XML and proxy files as first-class inputs |
| A7 | §4.3, §12.2 | Concrete memory budget for backward frame-step history |
| A8 | §13 | License and distribution decision moved before Phase 1 |
| A9 | §3.5, §17 | Keyboard map moves to `KEYBOARD_SHORTCUTS.md`; documentation sync rule |
| A10 | §17.2 | Backlog additions |
| B | New §10.4 | Trim and range export (TRIM-01 … TRIM-08) |

---

# Part A — Amendments to existing sections

## A1. Non-goals (§1.2)

Replace the bullet *"Build a video editor, transcoding suite, media server, or large media-library management system."* with:

> Build a video editor, transcoding suite, media server, or large media-library management system. **Exception:** single-range trim and export of the current file (Part B) is in scope, because it reuses the A–B range, frame stepping and preview infrastructure. Multi-clip timelines, joins, effects, titles, color grading and batch transcoding remain out of scope.

## A2. Hardware decode: split the risk (§5.1, §5.2, §5.4, §16)

### A2.1 What is known

- Intel documents **HEVC 4:2:2 10-bit** hardware decode on Intel processors since the 10th generation, and FFmpeg's QSV decoder has supported HEVC 4:2:2 8/10-bit since 2020. Sony **XAVC HS** 4:2:2 clips are therefore expected to decode in hardware on the reference laptop through at least one path. This still needs verification, but it is not the main risk.
- Intel lists **H.264 (AVC) 4:2:2 10-bit** decode as **new in Core Ultra Series 3**. Sony **XAVC S** (Long GOP) and **XAVC S-I** (All-Intra) 10-bit 4:2:2 depend on it.
- Public reports indicate that the standard DXVA/D3D11VA H.264 decoder profile does not cover High 10 / High 4:2:2 even on the newest NVIDIA GPUs. Until proven otherwise, assume **mpv's `--hwdec=d3d11va` may not see AVC 4:2:2 on the reference laptop**, and that Intel VPL/QSV (or a vendor-specific D3D11/D3D12 profile) is the likelier route.
- Consequence: if AVC 4:2:2 decodes only through VPL, **Option C** (§6.1, specialized FFmpeg + VPL engine) becomes likely for that codec, with the schedule impact §15 already describes. Plan for that outcome rather than discovering it late.

### A2.2 Additional Phase 0 steps (insert before the existing §5.4 steps)

1. **Classify the actual clips first.** For every sample, record `ffprobe` `codec_name`, `profile`, `pix_fmt` (e.g. `yuv422p10le`), `field_order` and color tags, plus MediaInfo's "Format profile" (e.g. `High 4:2:2 Intra@L5.1` for XAVC S-I). Label each sample XAVC S / XAVC S-I / XAVC HS. **Do this before any probe code is written.** It answers whether PotPlayer's earlier "SW" label was the AVC limitation or a configuration issue.
2. **Enumerate D3D11 decoder profiles.** Using `ID3D11VideoDevice::GetVideoDecoderProfileCount` / `GetVideoDecoderProfile`, log every decoder GUID the driver exposes, including unknown vendor-specific GUIDs. For each candidate, log `CheckVideoDecoderFormat` results for `NV12`, `P010`, `YUY2`, `Y210`, `Y216`. This shows whether Intel exposes H.264 4:2:2 through D3D11 at all, independent of FFmpeg.
3. **Probe Media Foundation (see A4).**
4. Then continue with the existing D3D11VA, VPL/QSV and mpv steps in §5.4.

### A2.3 Phase 0 report additions

Per sample and per path, add `dxva_profile_guid` (if any), `mf_decoder_clsid` (if any), and `negotiated_output_format`.

### A2.4 Risk table (§16) — replace the first row with two rows

| Risk | Impact | Mitigation / gate |
|---|---|---|
| **AVC 4:2:2 10-bit** reachable only through VPL, not D3D11VA/libmpv | Critical | Phase 0 steps A2.2 (2–3). If confirmed, decide between an upstream FFmpeg/mpv patch (if a D3D11 profile exists but isn't mapped) and Option C for AVC only. Re-estimate immediately. |
| **HEVC 4:2:2 10-bit** fails through the chosen path | High (less likely) | Verify D3D11VA and QSV separately; record the `Y210` negotiation. |

## A3. Secondary device: RTX 3090 (header, §14.3)

Add to §14.3 "Hardware tests":

> On the RTX 3090 (Ampere NVDEC), **expect software decoding for Sony 4:2:2 in both AVC and HEVC**; NVIDIA added 4:2:2 decode in later GPU generations. Verify, record the result, and treat software decode there as the expected behavior, not a defect. The desktop CPU should handle it; record CPU load and frame drops. The 3090 remains useful for testing mainstream 4:2:0 hardware paths, the HDR output path, and the inspector's software/hardware reporting.

## A4. Media Foundation probe and power baseline (§5.4, §12.3, §12.4)

### A4.1 Probe

Add a Media Foundation path to `decode_probe`:

- `MFTEnumEx` with `MFT_CATEGORY_VIDEO_DECODER` and `MFT_ENUM_FLAG_HARDWARE` for `MFVideoFormat_H264` and `MFVideoFormat_HEVC`.
- For each hardware decoder, try setting the real input type from the sample's headers. Record whether a 4:2:2 profile is accepted, the offered output subtypes (look for `Y210`/`Y216`) and actual decode success.
- Intel's own hardware decoder for Media Foundation may expose AVC 4:2:2 before FFmpeg's D3D11VA mapping does. This is unverified and worth testing because it's cheap.

Media Foundation is **not** proposed as the playback engine (it lacks the subtitle, format and control breadth of libmpv). The point is: (a) learning what the driver can actually do, and (b) a possible narrow decode backend if it is the only working AVC 4:2:2 path.

### A4.2 Power baseline

In §12.4 step 3, add the **built-in Windows Media Player app** to the comparison set, alongside PotPlayer, stock mpv and the software baseline. On Windows laptops, a Media Foundation pipeline with the GPU's fixed-function video processor and hardware overlay planes is typically the most power-efficient way to play video. libmpv's `gpu-next` renderer runs shader passes on every frame, so it may not beat it.

Change §12.3 "Power comparison" to:

> Demonstrate a measured advantage over the software-decoding baseline. Characterize power **relative to the built-in Windows Media Player** (the most likely efficiency leader) and relative to native hardware playback in mpv/PotPlayer. Do not claim superiority over any of them without matched measurements. If the Eco profile cannot approach Windows Media Player, record why (renderer passes, presentation mode, overlay eligibility) in an ADR.

For Windows Media Player, also record whether the clip played at all, and whether Task Manager / GPU counters show the Video Decode engine active. That doubles as a quick "does the driver decode this?" signal.

## A5. Scope and schedule (§15)

### A5.1 New milestone: V0.5 "Sony review build"

Insert between M1 and M2:

| In V0.5 | Deferred to V1.0 or later |
|---|---|
| Hardware decode with honest inspector reporting | Network streaming (HTTP/HLS/DASH/RTSP/SMB beyond local paths) |
| In-canvas controls, auto-hide, fullscreen, native window behavior | WASAPI exclusive mode, bit-perfect validation, passthrough |
| Frame step, J/K/L shuttle, speed ladder, A–B loop, I/O markers | ICC color management and calibration overrides |
| Screenshots to file and clipboard (8-bit) | High-bit-depth/HDR capture modes |
| Scrub previews (proxy-backed where available, A6) | Live Captions entry, AI providers |
| Previous/next file with Sony folder awareness | URL panel, playlist import, bookmarks, history |
| SDR + basic HDR10/HLG tone mapping, correct matrix/range | Shortcut editor UI (presets + JSON config only in V0.5) |
| Player and Editor key presets | Trim and export (P1, Part B) |

V0.5 is for the owner's own Sony workflow. It must still meet the honesty rules (no unverified hardware claims) but is not a public release.

### A5.2 Estimates

- The V1.0 total of **27–45 workdays is optimistic** for the full P0 list. The UI composited over the video in the same swap chain, with HDR, per-monitor DPI, Snap Layouts and accessibility, is a significant workstream on its own.
- Planning guess for **V0.5: about 15–25 workdays if Phase 0 selects Option A** (libmpv native D3D11VA works for the Sony samples). If AVC 4:2:2 requires Option C, add **3–6+ weeks**, re-estimated after Phase 0.
- Re-estimate V1.0 after Phase 0 and after V0.5 is in daily use. These are planning guesses, not commitments.

## A6. Sony sidecar XML and proxy files (§4.4, §4.5, §10.3, COL-04)

Sony cameras store clips in a card structure such as `PRIVATE/M4ROOT/CLIP/C0001.MP4`. Each clip has a sidecar XML (e.g. `C0001M01.XML`), and cameras that record proxies put them under `PRIVATE/M4ROOT/SUB/` (e.g. `C0001S03.MP4`). Naming and contents vary by camera generation; verify against the owner's actual cards.

### A6.1 Sidecar XML (META-02, COL-04)

- The XML is the most reliable source for camera metadata. Sony's XML is reported to carry fields such as the timecode change table, capture vs. format frame rate, capture gamma and color primaries, device model, and lens information (element names to be confirmed from real files).
- META-02 reads the sidecar first and in-stream metadata second. The inspector shows which source each value came from.
- The parser is a hardened, size-limited XML reader. The XML is untrusted input: no external entities, no DTD processing.
- Capture frame rate from the XML drives the "Real time (capture rate)" speed entry (`KEYBOARD_SHORTCUTS.md` §3.3).
- **LUT suggestion:** when the XML says S-Log3 / S-Gamut3 or S-Gamut3.Cine, offer the matching monitoring LUT in a non-blocking prompt. **Never apply a LUT automatically**; the source is shown as-is until the user chooses.

### A6.2 Proxy files (§4.4 thumbnails)

- When a proxy exists, generate scrub thumbnails from it instead of the 4K original. This is far cheaper in decode, memory and power.
- Association rule: same clip number, durations within one source frame duration of each other, and a compatible frame rate. Map preview timestamps onto the original's timeline. If any check fails, fall back to the bounded on-demand thumbnail decoder and log why.
- Proxy and XML files never appear as separate items in previous/next navigation (§4.5).
- Accurate seeks, frame stepping, captures and trims always use the original, never the proxy.

## A7. Frame-step history memory budget (§4.3, §12.2)

Decoded 4K surface sizes (3840 × 2160 = 8,294,400 pixels):

| Format | Bytes per pixel | One 4K frame |
|---|---:|---:|
| NV12 (8-bit 4:2:0) | 1.5 | ≈ 12.4 MB |
| YUY2 (8-bit 4:2:2) | 2 | ≈ 16.6 MB |
| P010 (10-bit 4:2:0) | 3 | ≈ 24.9 MB |
| Y210 / Y216 (10/16-bit 4:2:2) | 4 | ≈ 33.2 MB |

Add to §4.3:

- The backward frame-step history is a **byte budget**, not a frame count. Proposed defaults: **512 MB** in Balanced/Reference (≈ 15 frames of 4K Y210), **192 MB** in Eco (≈ 5 frames), user-configurable.
- This budget is separate from the decoder's own reference-picture pool (H.264 can hold up to 16 reference frames), which must also be counted in total memory reporting.
- On an integrated GPU, this memory comes from shared system RAM. The inspector reports actual history usage.
- When the budget is exhausted, backward steps fall back to "seek to previous keyframe and decode forward", as §4.3 already describes. All-Intra (XAVC S-I) clips need almost no history because every frame is a keyframe.

## A8. License and distribution decision timing (§13)

Move the license/distribution decision from "before public release" to **before Phase 1**. If the product may be sold or distributed commercially (e.g. under Genki), the FFmpeg/libmpv build configuration (LGPL vs GPL components), x264 use (GPL, relevant to Part B re-encoding), and AVC/HEVC patent licensing affect which components can be linked and how. Changing this after Phase 1 means rebuilding the dependency baseline. This document is not legal advice; get qualified review.

## A9. Keyboard map and documentation sync (§3.5, §17)

- Replace the table in §3.5 with: *"See `KEYBOARD_SHORTCUTS.md` v1.2. That document is the only source of truth for bindings and input behavior."* The v1.0 table conflicted with it (e.g. Shift+Arrow distance, screenshot keys, C behavior, wheel volume).
- Sync rule for all project docs: each fact lives in exactly one document. Other documents reference it by section and do not restate it. Codex must treat a restated fact that disagrees with its owning document as a documentation bug and report it, not pick one.

## A10. Backlog additions (§17.2)

Insert at the top and in sequence:

| Issue | Task | Definition of done |
|---|---|---|
| HW-000 | Classify the owner's Sony clips | Each sample labeled XAVC S / S-I / HS with ffprobe + MediaInfo output committed (metadata only, no media) |
| HW-002a | D3D11 decoder profile enumeration | Full GUID + output-format table for the reference laptop |
| HW-002b | Media Foundation hardware decoder probe | Per-sample accept/decode/output-format results |
| PERF-000 | Windows Media Player baseline | Playback success, decode-engine activity and power for the Sony samples |
| SONY-001 | Sidecar XML parser and proxy association | Hardened parser; metadata provenance in the inspector; proxy-backed thumbnails with fallback |
| DOC-001 | Fold amendments into `PRODUCT_SPEC.md` v1.1 | Single consistent spec; this file retired |
| TRIM-001 | Trim and range export (Part B) | TRIM-AC tests recorded |

---

# Part B — New section: Trim and range export

Insert as **§10.4** of the product specification (after Camera metadata), and add the requirement rows to the §2 matrix.

## B1. Purpose

Let the user cut a single range out of the current file and save it as a new file, like QuickTime Player's trim on macOS, without opening an editor. The common case is pulling a usable take out of a long Sony clip with no quality loss.

## B2. Requirements

| ID | Priority | Requirement |
|---|---|---|
| TRIM-01 | P1 | One range per file, shared with the A–B loop markers. Set with `I`/`O` or `A`/`B`; adjusted with trim handles in trim mode (`Ctrl+T`). |
| TRIM-02 | P1 | **Lossless export** by stream copy (no re-encoding), aware of keyframe positions. The panel shows the exact resulting start/end before export. |
| TRIM-03 | P1 | **Frame-exact option for Long GOP** using an MP4/MOV edit list, with a clear compatibility note. |
| TRIM-04 | P1 | Preserve metadata: color tags, rotation, timecode (offset to the new start), and camera metadata tracks where the container allows; report anything that could not be kept. |
| TRIM-05 | P1 | Never modify the source. Always write a new file, atomically, with a free-space check. |
| TRIM-06 | P1 | Background, cancellable export with progress. Playback is unaffected. |
| TRIM-07 | P1 | Optional **re-encode export**, clearly labeled lossy, using a verified hardware encoder where available. |
| TRIM-08 | P2 | Smart rendering (re-encode only the partial GOPs at each end). Research only; not committed. |

**Out of scope:** multiple ranges, joining clips, effects, titles, audio-only edits, overwriting the original, and trimming network streams.

Container scope for V1 trim: MP4/MOV/M4V (covers XAVC S/S-I/HS). MKV is P2. MXF is out of scope initially.

## B3. Range model and UX

- **One range model:** start marker and end marker on the media timeline, stored as presentation timestamps. The A–B loop uses it for looping; trim uses it for export. Interval convention `[start, end)`, as in §4.3.
- **Trim mode (`Ctrl+T`):** the timeline shows the range as a highlighted band with two draggable handles, a QuickTime-style look adapted to the in-canvas design language. Handles snap to presentation frames. The preview shows the frame under the handle being dragged. `Esc` exits trim mode; markers persist.
- **Export panel (`Ctrl+E`):** an in-canvas panel, not a separate window. It shows:
  - Range start, end and duration, in timecode when available.
  - **Mode:** `Exact` / `Fast (keyframe)` / `Re-encode` (see B4), with the actual resulting cut points for each mode.
  - For keyframe mode on Long GOP: "Starts N frames earlier than your in-point (nearest keyframe)."
  - For Exact mode on Long GOP: "Uses an edit list. Frame-exact in QuickTime and mpv. Some editing apps may show N extra frames at the start."
  - Destination folder and file name (editable). Default: next to the source if writable, otherwise the configured export folder.
  - Estimated output size, and free space on the destination.
- **After export:** a non-modal toast with "Show in folder". Optionally open the new file.
- **Default mode:** `Exact`. All-Intra sources achieve it by plain stream copy; Long GOP sources use the edit list. Revisit the default after testing in Resolve (B8 TRIM-AC-04).

## B4. Export modes

| Mode | Method | Accuracy | Quality |
|---|---|---|---|
| **Exact** | Stream copy from the keyframe at or before the in-point; MP4/MOV edit list hides the leading frames; video ends at the out-point | Frame-exact in players that honor edit lists. For All-Intra, frame-exact everywhere without an edit list. | Lossless |
| **Fast (keyframe)** | Stream copy from the keyframe at or before the in-point; no edit list | Start snaps earlier to a keyframe; end is frame-exact | Lossless |
| **Re-encode** | Decode the range, encode with a selected codec and quality | Frame-exact everywhere | Lossy, labeled as such |

Notes:

- The **end** point is frame-exact in stream copy because frames after the out-point are dropped. If a B-frame inside the range references a frame beyond the out-point, the exporter must extend the end to the end of that dependency chain (normally a few frames for Long GOP) or report it. Never write a file with undecodable trailing frames.
- **Re-encode** codec options: HEVC through Intel hardware (HEVC 4:2:2 10-bit encode is listed for Intel hardware; verify on the reference laptop) or 4:2:0 for compatibility. AVC 4:2:2 10-bit re-encoding would need a software encoder (x264, GPL; see A8). Don't offer a codec/format combination that hasn't been verified.
- **Smart render (TRIM-08)** must match the source's exact sequence parameters and splice cleanly into the copied stream. It is the most error-prone option, and for AVC 4:2:2 it again needs a software encoder. Research only.

## B5. Metadata preservation

The trimmed file should still be recognized correctly by the owner's tools (Resolve, Catalyst Browse) as the same kind of Sony clip.

- Before implementing, inventory where the owner's clips carry timecode and camera metadata: a timecode track, Sony's per-frame metadata track, `udta`/`meta` atoms, or only the sidecar XML. Use ffprobe, MediaInfo and a box-level MP4 dump on real files.
- **Timecode:** the output's start timecode equals the source timecode at the actual first presented frame (the in-point in Exact mode, the keyframe in Fast mode).
- **Color and orientation:** carry over color tags (`colr`/VUI), pixel aspect ratio and rotation unchanged.
- **Tracks the muxer doesn't understand:** copy them through where the container allows, trimmed to the same range. If a track can't be preserved, list it in the export result. Never drop it silently.
- **Sidecar XML (optional, P1):** write a matching `<output>M01.XML` with adjusted duration and timecode. Only if the parser/writer has been validated against real files and a test confirms the target tools accept it. Otherwise, don't write one.
- After export, run an automatic metadata diff between source and output (ffprobe-level) and show a warning if anything important changed.

## B6. Audio

- Sony LPCM audio cuts on sample boundaries; align the audio range to the video presentation range.
- AAC or other frame-based codecs (other sources) cut on codec-frame boundaries. Use the edit list to trim the audio presentation exactly, and handle encoder priming correctly.
- A/V sync of the output is a test gate (B8).

## B7. Implementation notes

- Use FFmpeg's libavformat directly for demux/remux; it is already a dependency. Trim does not go through the libmpv playback instance and never pauses or seeks the player.
- Run export on a background worker with low I/O and CPU priority, a bounded read buffer and cancellation. Export work must not cause dropped frames during playback; throttle it if it does.
- Write to a temporary file in the destination folder and rename on success. Delete the temporary file on cancel or failure. Check free space before starting and keep checking during the write.
- The edit-list behavior of the chosen FFmpeg build's MP4 muxer must be verified. If it doesn't produce the required edit list for stream copy, write or patch the `elst` box explicitly, with tests.
- Source files on camera cards or read-only media are opened read-only; the source file hash is unchanged after any export (tested).
- Generation IDs: changing files cancels pending export *setup*, but an export already running continues to completion unless the user cancels it, because it has its own handle to the source.

## B8. Acceptance tests

| ID | Test | Pass condition |
|---|---|---|
| TRIM-AC-01 | XAVC S-I clip, any in/out, Exact mode | First and last frames match the selected frames exactly (frame-hash compare against software decode of the source) |
| TRIM-AC-02 | XAVC S Long GOP, Fast mode | Start equals the reported keyframe; panel's "N frames earlier" is correct |
| TRIM-AC-03 | XAVC S and XAVC HS Long GOP, Exact mode | First presented frame equals the in-point in mpv and QuickTime |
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

## B9. Estimate

Planning guess for one developer, on top of the existing A–B range work:

| Scope | Workdays |
|---|---:|
| Stream-copy export, Fast mode, export panel, atomic writes, cancellation | 2–3 |
| Exact mode via edit list, plus verification across players | 1–2 |
| Metadata inventory, preservation and diff report | 1–2 |
| Re-encode mode with verified hardware HEVC | 2–3 |
| Smart render (TRIM-08) | Weeks; not estimated |

## B10. Open decisions

- Default export mode after TRIM-AC-04 (Exact vs. Fast for Long GOP).
- Default destination: next to the source vs. a dedicated export folder.
- Whether to write a sidecar XML for trimmed files.
- Output naming pattern (proposed: `<source_base>_<in-timecode>-<out-timecode>.MP4`, collision-safe).
- Whether trim ships in V1.0 or V1.1 (it is P1; the A–B range infrastructure it depends on is P0).
