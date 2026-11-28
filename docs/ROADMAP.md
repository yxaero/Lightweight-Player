# Roadmap, backlog and estimates
**Version:** 1.2 | **Status:** proposed milestone baseline. The local preview has working features across M1–M4. M0 and distribution signoff remain open. [Verified preview controls](../reports/pr/Local-review-controls/VERIFICATION.md)
Priority P0/P1/P2 belongs to PRODUCT_SPEC. Delivery stage is independent. M0–M5 are review gates, not calendar commitments.

| Gate / delivery | Required scope | Explicitly deferred |
|---|---|---|
| M0 / Phase 0 | HW-000 through HW-004, PERF-000, ARCH-001, LIC-001; real sample classification, probes, interop, baseline, ADR | Product UI, trim, AI, production playback engine |
| M1 / foundation | Reproducible build, portable core, minimal native playback window, truthful inspector, fallback, engine state, native input safety | Elaborate styling, full features |
| M2 / V0.5 Sony review (private) | Native in-canvas controls, fullscreen/native windows, honest HW/SW, 4K Sony source, frame stepping, J/K/L fallback, speed, A/B + I/O, 8-bit disk/clipboard screenshots, proxy-backed scrub, previous/next, SDR/basic HDR10/HLG tone mapping, audio shared, Player/Editor presets + JSON overrides | Network, bookmark/history/playlist import, advanced ICC/exclusive/passthrough, shortcut editor UI, AI/system captions entry, high-depth capture, trim/export |
| M3 / expanded local then network & fidelity | Full local P0, conventional subtitles, zoom/pan, undo/redo/resume, tracks/delay, shortcut editor, full HDR/ICC where applicable, WASAPI options, network/URL panel, reliability; optional trim Fast behind separate gate | Exact trim and re-encode until validated, AI separate |
| M4 / V1.0 | All P0 or documented approved exceptions; release QA, privacy, clean install, notices, SBOM, honest release scope | P1/P2 not required; advanced trim and local AI may follow |
| M5 / optional AI and P1 | Validated local ASR/translation, bilingual cache/export, optional advanced capture/audio/metadata/trim features | Smart rendering research; no DRM bypass |

Native focus/IME/accessibility foundations are required in first interactive build; final screen-reader/layout audit before release. V0.5 does not require all later P0 acceptance; no public-quality label. V0.5 includes basic Sony proxy association (META-02 subset), broader sidecar data/LUT P1. Conventional subtitles are a post-V0.5 P0; no feature removal from V1.0. Trim is P1, after M2, optional V1.0/V1.1 based on owner decision. A/B and I/O reusable model is P0.

## Planning estimates
One experienced developer + coding agent, effective workdays, not calendar or measured.
- M0: 2–5 days for first probe/baseline attempt if tools and real clips available; blocked driver/interop investigation can extend indefinitely. Re-estimate after evidence.
- V0.5: source amendment suggests about 15–25 workdays if A works (treat as post-M0 planning range; confirm overlap at ADR). If C required, add 3–6+ weeks; not a commitment. B depends on patch size.
- V1.0: previous 27–45 days was optimistic; provisional 50–90 workdays overall in prior review is a planning envelope, not a validated total. Re-estimate M0 and M2; don't sum overlapping ranges.
- AI: provisional extra 10–20 days for basic provider integration, potentially longer for NPU/model availability, latency/accuracy validation and packaging.
- Trim: separate Fast stream-copy and metadata/compatibility spike; no fixed estimate until random-access, dependencies and muxer tested. Original 2–3 days Fast and 1–2 days Exact were guesses, likely underestimate verification. Smart rendering research only (weeks or more).
- Owner hardware/UX checks, independent reviewer time, licensing/legal review, external blockers are not included in developer effort.

## Ordered implementation backlog
IDs retained where practical. Requirement IDs are not issue IDs; `TRACEABILITY.md` owns mapping. Each issue requires reviewer-authored/approved tests before code, G0/G1 evidence, and gate signoff as applicable.

| Issue | Gate | Task / definition of done | Dependencies |
|---|---|---|---|
| HW-000 | M0 | Real sample classification and sanitized inventory | owner clips |
| HW-001 | M0 | Manifest + machine/build metadata, fixture controls | HW-000 |
| HW-002a | M0 | D3D11 GUID/output format results | HW-001 |
| HW-002b | M0 | MF hardware decoder probe | HW-001 |
| HW-002 | M0 | Strict VPL/DXGI decode probe with logs | HW-001 |
| HW-003 | M0 | FFmpeg/mpv native/copy/SW results, no silent fallback | HW-002/a |
| HW-004 | M0 | GPU interop, fidelity and render comparison | successful probes |
| PERF-000 | M0 | Matched Windows Media Player/PotPlayer/mpv/SW baseline | HW-000 |
| ARCH-001 | M0 | Owner-reviewed backend/presentation ADR, estimate | HW-002/003/004, PERF-000 |
| LIC-001 | M0 | Distribution and license decision before Phase 1 | owner/legal review |
| ENG-001 | M1 | Pinned CMake build, dependency inventory, CI | ARCH-001, LIC-001 |
| ENG-002 | M1 | Portable async state machine + interface, bounded queues and cancellation | ENG-001 |
| INPUT-001 | M1 | Registry/presets, focus/IME/Alt/context dispatch, tests | ENG-002 |
| DEC-IMPL | M1 | Chosen backend, strict fallback, real snapshot evidence | ARCH-001, ENG-002 |
| UI-001 | M1 | Minimal native video-first window, lifecycle | DEC-IMPL |
| DIAG-001 | M1 | The [local video information panel](../reports/pr/Local-inspector/VERIFICATION.md) displays the observed codec, decoder, track, geometry and available drop counters. Display-output and transfer proof depend on the renderer. | DEC-IMPL |
| UI-002 | M2 | Floating auto-hide controls with the [H/W or S/W button and active video codec](PRODUCT_SPEC.md#video-decoder-button), fullscreen/DPI, native semantics | UI-001, INPUT-001, DIAG-001 |
| MEDIA-001 | M2 | [Frame step, speed and shuttle](../reports/pr/Local-review-controls/VERIFICATION.md), [A/B marking on supported local MP4s](../reports/pr/Local-presented-range/VERIFICATION.md), and [whole-file video repeat and slow frame stepping](../reports/pr/Local-review-transport/VERIFICATION.md). Default-device audio-only repeat, moving-frame marking and broader source coverage remain open. | ENG-002 |
| CAP-001 | M2 | 8-bit disk/clipboard clean and subtitle variant when available | DEC-IMPL, INPUT-001 |
| NAV-001 | M2 | [Local folder ordering and previous/next](../reports/pr/Local-folder-navigation/VERIFICATION.md), [on-demand SDR timeline thumbnails](../reports/pr/Local-seek-preview/VERIFICATION.md) and [opt-in file resume](../reports/pr/Local-resume/VERIFICATION.md) are verified on generated sources. Wider media coverage remains open. | MEDIA-001 |
| SONY-001 | M2/M3 | [Verified proxy selection on generated Sony-style fixtures](../reports/pr/Local-seek-preview/VERIFICATION.md). Real card layouts, additional time mappings, broader metadata, timecode and LUT suggestions remain open. | NAV-001, sample card structure |
| AV-001 | M2/M3 | SDR/basic HDR then reference fidelity, shared/exclusive, output validation | DEC-IMPL |
| PERF-001 | M2/M3 | Compare UI hidden/visible, power profiles and regressions | UI-002, PERF-000 |
| LOCAL-001 | M3 | The preview includes [actual-size viewing](../reports/pr/Local-actual-size/VERIFICATION.md), [seek undo/redo](../reports/pr/Local-seek-history/VERIFICATION.md), [opt-in resume](../reports/pr/Local-resume/VERIFICATION.md), [audio tracks and delay](../reports/pr/Local-audio-controls/VERIFICATION.md) and an [in-canvas playlist](../reports/pr/Local-explicit-playlist/VERIFICATION.md). Physical A/V timing remains open. | M2 |
| CAM-001 | M3 | Open a local camera in the playback canvas, select among video inputs, report unavailable devices and release the camera when preview ends. Verify with CAM-AC-01. | M2, DEC-IMPL, INPUT-001 |
| MEDIA-002 | M3 | [Manual WebVTT, ASS, SSA and SRT](../reports/pr/Local-manual-text-subtitles/VERIFICATION.md), [styling and timing](../reports/pr/Local-review-GUI/VERIFICATION.md), [vertical placement](../reports/pr/Local-subtitle-position/VERIFICATION.md) and [exact-name local SRT discovery](../reports/pr/Local-srt-sidecar/VERIFICATION.md) are verified on generated local inputs. [Preferred languages, language-named sidecars and image (PGS/DVD/DVB) rendering](../reports/pr/Local-subtitle-language/VERIFICATION.md) are implemented, with draft acceptance awaiting review. Other matching conventions and real-disc coverage remain open. | M2 |
| INPUT-002 | M3 | Shortcut editor/conflicts/import/export/migration | INPUT-001 |
| NET-001 | M3 | Direct MP4s normally download in full. Eligible fast-start, video-only AVC files support opt-in playback and seeking across an initial three-second section while the rest downloads. Interrupted transfers can resume against the same file version. A continuously expanding seek range, broader track layouts, trusted HTTPS, live/adaptive sources and network shares remain open. [Early playback](../reports/pr/Local-direct-url-progressive/VERIFICATION.md) · [Download recovery](../reports/pr/Local-direct-url-recovery/VERIFICATION.md) | M2, SECURITY_AND_RELEASE |
| CAPTION-SYS | M3 | [Windows Live Captions guidance](../reports/pr/Local-system-captions/VERIFICATION.md) passed pointer and keyboard checks on the XPS. System activation, setup and human accessibility remain open. | M2 |
| TRIM-001 | M3+ P1 | Fast mode safety and metadata, then Exact if verified, optional re-encode | MEDIA-001, LIC-001, tests |
| REL-UPDATE-001 | M4 | [Same-version repair and cancellation](../reports/pr/Local-codec-install/VERIFICATION.md) work in the private preview. The [bundle audit](../reports/pr/Local-codec-install/bundle-audit.json) compares both 34-file candidate builds. Full-bundle trust, a second compatible version and clean-recipient update/restore remain open. | ARCH-001, LIC-001, ENG-001 |
| RELEASE-001 | M4 | Full P0 evidence, reproducible package, SBOM, privacy, accessibility, signoff | M3, REL-UPDATE-001 |
| AI-001 | M5 | Optional local ASR/translation, provider proof, cache/export | stable core, model license |
| DOC-001 | each gate | Update traceability, ADRs, docs; report drift | every issue |

Track milestone signoff separately from verified local features. If the product scope expands, require a change record and re-estimate before coding.
