# Phase 0 — hardware capability and power decision gate
**Version:** 1.2 | **Status:** Diagnostics through the first HW-004 SDR renderer are available. See the [runbook](OWNER_RUNBOOK.md#hardware-probes) and [tool verification record](../reports/pr/M0-probes/VERIFICATION.md). The engine decision and power gate are open.
**Scope:** Diagnostic tooling and evidence only. No production UI, feature engine rewrite, trim, streaming or AI.

## 1. Questions
1. Are the clips that showed SW in PotPlayer actually AVC XAVC S/S-I, HEVC XAVC HS, or something else?
2. Does the 355 expose and successfully decode each real profile through D3D11VA, Intel VPL/QSV, MF (probe), or a vendor path?
3. Can actual decoded 4:2:2 10-bit surfaces reach a correct renderer without steady-state CPU readback?
4. Which presentation candidate is efficient at equivalent quality, and what is the Windows Media Player baseline?
5. Is engine A viable, is B a narrow patch, is C justified, or is D an explicit blocker?

HEVC 4:2:2 is the lower-risk track, not already verified on Windows. AVC 4:2:2 10-bit is the primary technical risk. Published capabilities are hypotheses; real clips and negotiated output are the gate. RTX 3090 is a mainstream 4:2:0 hardware and expected 4:2:2 SW comparison device.

## 2. Prerequisites and first action (HW-000)
The [owner collection procedure](OWNER_RUNBOOK.md#hw-000-private-collection) now includes the PowerShell collector and pinned diagnostic tools. Apply the [HW-AC-00 reference checks](../tests/acceptance/HW-AC-00.md) to the resulting private inventory.

Owner privately selects actual XAVC S, XAVC S-I and XAVC HS 4:2:2 clips if available, ideally at 4K24/30 and 4K60, one long clip for power, and sidecars/proxies. Include 4:2:0 AVC/HEVC positive controls and a known unsupported profile. Do not synthesize missing real samples or upload private clips. Use synthetic AVC/HEVC 4:2:2 fixtures for repeatable tests, labeled synthetic (not Sony certification). Assign opaque sample IDs.

Before writing probe code, collect on Windows:
```powershell
ffprobe -v error -show_format -show_streams -of json "C:\Private\sample.mp4"
Get-FileHash -Algorithm SHA256 -LiteralPath "C:\Private\sample.mp4"
ffmpeg -version
ffmpeg -hwaccels
ffmpeg -decoders | Select-String 'qsv|h264|hevc|av1|vp9'
mpv --version
Get-CimInstance Win32_VideoController | Select-Object Name, DriverVersion, PNPDeviceID
Get-CimInstance Win32_OperatingSystem | Select-Object Caption, Version, BuildNumber
```
Use MediaInfo (Text or JSON), note Format profile/level, GOP/All-Intra evidence, bit depth/chroma, field order, dimensions, PTS/time base, capture vs presentation rate, bitrate, color/range/transfer/primaries, audio tracks. Do not infer exact XAVC subtype from extension or codec alone. Mark ambiguous as unknown; inspect source headers and Sony recording metadata. Keep raw output local, redact filenames/paths/serial/geolocation before reports leave device. Template: `templates/PRIVATE_SAMPLE_MANIFEST.json`.

Document Windows build, GPU PCI/vendor/device IDs and DXGI LUID, driver, runtime, display routing, BIOS/power state, exact FFmpeg/mpv/VPL versions and build/configuration. Confirm binaries are trusted and pinned. No driver update without owner consent; compare versions explicitly.

## 3. Tool deliverables
- `decode_probe` C++20/CMake command-line target with backend selection, strict hardware-only mode and structured JSON, no fallback unless explicitly requested.
- Collect scripts (PowerShell) for environment and clip metadata; optional sanitization with dry-run review.
- Capability enumeration, decode-only and renderer interop harness; avoid shipping test-mode endpoint.
- Unit tests (no hardware), independent acceptance tests, build/run README, dependency manifest, raw logs kept private, sanitized report and architecture ADR.
- Test CLI interface proposal (implement then document exact syntax, do not assume exists):
  `decode_probe --manifest <private.json> --backend <auto|sw|d3d11va|vpl|mf|d3d12> --strict-hw --out <report.json>`; `--strict-hw` incompatible with SW, no successful software substitution. Provide individual sample invocation and `--help`.

## 4. Ordered probes
### HW-001/HW-002a — DXGI and D3D11
Enumerate adapters, actual display/output routing and LUID. Create video-capable D3D11 device on intended hardware; enumerate `ID3D11VideoDevice::GetVideoDecoderProfileCount` / `GetVideoDecoderProfile`; log all GUIDs including unknown vendor IDs. Use `CheckVideoDecoderFormat` for NV12, P010, YUY2, Y210, Y216 and additional runtime formats; log HRESULT, profile/config at real dimensions and sample rate/bitstream where supported. Query is not successful decode. Use real stream, test actual decode with strict selection and verify frames. Unknown GUIDs are discovery clues, not proof of High422 support.

### HW-002b — Media Foundation exploratory probe
Use `MFTEnumEx` video decoder category and hardware enumeration for H264/HEVC; record CLSID, supported types, accept/negotiation results. Handle async MFT and D3D manager setup as appropriate; feed real headers and samples, drain, validate output and resource type. Check Y210/Y216 or alternatives. Do not assume Windows standard H.264 MFT handles High422, or Intel exposes vendor MFT. Enumeration or software fallback is not proof. MF is not default full engine; if only successful path, compare narrow-backend feasibility.

### HW-002 / HW-003 — direct Intel VPL and FFmpeg
Bind oneVPL dispatcher to verified hardware implementation and intended adapter/device; record implementation and acceleration mode, reject software runtime in strict mode. Convert demuxed bitstream as required; use real headers with `MFXVideoDECODE_DecodeHeader`, `MFXVideoDECODE_Query`, surface requirements, initialize, submit, synchronize, drain; distinguish warnings/adjusted params, no-output, failures, format changes and backpressure. Validate output count, PTS, bit depth/chroma, actual FourCC/resource type, reference-frame checksum/tolerance outside steady path. Record device and resource ownership. Interop test uses actual GPU-resident surfaces and records any GPU copies or CPU transfers. If necessary test D3D12 profile/format/config support and actual decoding; no speculative full engine.

Illustrative commands from original spec; adapt flags to pinned build, select intended device and verify verbose logs. These are NOT executed results:
```powershell
ffmpeg -hide_banner -loglevel verbose -benchmark -hwaccel none -i "sample.mp4" -map 0:v:0 -an -sn -dn -f null -
ffmpeg -hide_banner -loglevel verbose -benchmark -hwaccel d3d11va -hwaccel_output_format d3d11 -i "sample.mp4" -map 0:v:0 -an -sn -dn -f null -
ffmpeg -hide_banner -loglevel verbose -benchmark -hwaccel qsv -hwaccel_output_format qsv -c:v h264_qsv -i "sample.mp4" -map 0:v:0 -an -sn -dn -f null -
ffmpeg -hide_banner -loglevel verbose -benchmark -hwaccel qsv -hwaccel_output_format qsv -c:v hevc_qsv -i "sample.mp4" -map 0:v:0 -an -sn -dn -f null -
mpv --no-config --vo=gpu-next --gpu-context=d3d11 --hwdec=d3d11va --log-file=mpv-d3d11.log "sample.mp4"
```
FFmpeg null sink may require software format/transfer; never classify based on exit code or FPS alone. If sink cannot consume native frames, use explicit decode probe. Record actual decoder and surface, full logs, CPU readback counts, frame validity. Compare mpv native versus `d3d11va-copy` only as distinct paths, not equivalents. Verify installed engine's actual API/options from `--help` and upstream docs before use.

### HW-004 — render correctness and interop
Use minimal harness (no production UI) to present frames from successful routes; test GPU-native surface import, processor and shader alternatives, chroma/range/matrix/transfer, HDR/SDR when applicable. Decode and display on same adapter where possible. Use independent software reference and synthetic chroma/range/frame-index fixtures. Instrument GPU copy/CPU readback/upload separately; zero in steady native run, unknown if not observable. Check frame drops, timestamps, output, device lifetime. Evaluate separate UI visual versus single-surface composition using simple static overlay and hidden state. Record actual presentation mode with PresentMon/ETW if available; no overlay guarantee.

## 5. Required comparison matrix
For each representative sample: SW baseline, D3D11 capability and actual decode, FFmpeg native/copy where relevant, direct VPL, FFmpeg QSV, stock mpv, MF probe, D3D12 if warranted, built-in Windows Media Player, PotPlayer current and hardware-configured where available. Each row records independent test status and outcome; skipped paths require reason. Capture decode-only, render, fidelity, steady transfer and power as separate results. Source classification first. Never treat HEVC success as AVC success or All-Intra as Long GOP proof.

Outcome vocabulary (separate from verification statuses): `not_exposed`, `query_rejected`, `init_failed`, `decode_failed`, `render_failed`, `hw_decode_only`, `hw_copy`, `hw_native_verified`, `software`, `unknown`, `not_tested`. `hw_native_verified` requires real hardware output + correct presentation + instrumentation of no ongoing CPU readback/re-upload; retain unknown if evidence absent. `PASS` on an expected-failure test means failure was handled correctly, not hardware support.

## 6. PERF-000 — baseline power
Follow OWNER_RUNBOOK §3 with built-in Windows Media Player, PotPlayer, stock mpv and SW baseline. Record whether each can actually play the file and active hardware indicators. Compare matched source, settings, output fidelity, resolution, screen brightness, refresh, audio, power/thermal state. Unsupported paths excluded from like-for-like numeric ranking, still reported. Run minimal native candidate when available; no claim that Windows Media Player always wins or MF exposes AVC. Separate system power vs package energy, unsupported vs not measured; repeat at least three times.

## 7. Gate and deliverables
- Real sample inventory (sanitized) + tool/build logs and independent reference fixture results.
- `hardware_report.json` and `HARDWARE_VALIDATION.md` using templates, per path/sample, raw private logs kept local; `power_report.json` and readable baseline report.
- ADR-0001 (use template): A/B/C/D per codec, chosen render experiment, proof, unmet gates, alternative and cost; distribution/license decision prior to Phase 1.
- Reviewer pre-authored acceptance criteria and verdict, owner acknowledgement; update traceability, no claims without evidence.
- If AVC and HEVC native paths proven: select A/B or C based on real interop, quality, power and maintenance. If decode-only works: resolve presentation before claiming native. If AVC unavailable: BLOCKED for unique AVC goal; explicit owner decision to investigate runtime/driver, patch, use SW fallback privately or re-scope. Do not mark hardware PASS because UI or SW works. Missing samples/target hardware leaves corresponding tests NOT_TESTED/SKIPPED/BLOCKED; no unqualified shipping claim.
- Gate approval permits M1 implementation only; no automatic permission to ship. Re-estimate after results. See ROADMAP.

## 8. First coding task
Read AGENTS and `prompts/CODEX_PHASE_0.md`. Start with HW-000 sample collection instructions and reviewer-approved test contract, not UI. If target hardware unavailable, build tooling and tests, document exact owner steps, return BLOCKED for hardware conclusions. Owner runs locally; Codex/Claude cannot claim it happened.
