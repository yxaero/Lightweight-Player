# HW-004 — Private first-keyframe-to-EOF diagnostic

| Requirement link | Scope | Layer | Status |
|---|---|---|---|
| DEC-04 / HW-AC-03 subset | Strict decode and SDR video-processor submissions over one independently defined interval | L2 for interval decisions. L3 for the observed hardware route. | NOT_TESTED |

Independent reviewer: Codex, 2026-11-26. Contract verdict: **APPROVE** for an opt-in supplementary experiment. Its output has a separate verdict and references the original full-source result. Preserve the observed full-source strict failure, including its driver corruption flags. The [full direct oneVPL case](HW-AC-02-VPL.md) and [SDR renderer case](HW-AC-03-SDR.md) retain their criteria. This follow-up was proposed after a full-source anomaly and cannot independently clear it.

## Freeze the boundary

Before running the interval diagnostic, privately record the source hash and stream, selected adapter, build, tool versions and hash of the complete independent software frame/PTS reference. For the selected stream, take the **presentation timestamp** of the first demuxer key packet in input order. Confirm that the first independently software-decoded key frame has the same PTS after exact rational rescaling to the same origin. Record the packet and displayed-frame indices, both original timestamps and time bases, and the reference's final frame. Define the interval as all reference presentation frames starting with that key frame and ending with the last drained frame, inclusive. Record the expected prefix, interval and total counts.

Missing or inconsistent key flags, missing timestamps, an ambiguous boundary tie, nonmonotonic presentation order, an empty interval or input outside the existing size/time limits blocks this experiment. The first demuxer key packet's DTS is not the boundary. Do not choose a later keyframe using driver flags, pixel matches or a search for clean output. Do not vary the rule after viewing the result.

## HW-004-INTERVAL-PREFLIGHT

1. Retain the prior full-source report and its digest. Preserve all its frame/flag data and verdict. Use a separate output directory for the interval experiment. The default full-source strict command still fails on **any** driver corruption flag.
2. Decode every original access unit from the beginning, including leading/reordered B pictures, in both ordinary and validation passes. Preserve packet boundaries, source PTS/DTS, selected track, decoder/device identity, negotiated format and resource checks. Do not seek, discard prefix packets, substitute software pictures, regenerate timestamps or reset the decoder at the keyframe. Drain to EOF.
3. Compare every ordinary/validation output in presentation order. Require matching counts, independently verified PTS (existing one-tick-at-90-kHz comparison), texture identity conditions and identical per-frame corruption masks between passes. In the validation pass require exact visible-plane hash equality to the full independent reference for **every** frame, including every prefix frame. Preserve all nonzero flag indices, PTS and masks; clean prefix pictures are also identified. A missing, extra, reordered or mismatched frame, mismatched flags, or failed strict stage disqualifies the interval.
4. Require zero corruption flags or other decode errors on every interval frame. A flag on the first included frame is inside the interval. Only flags strictly before that boundary may coexist with an interval experiment. Record prefix anomalies without assigning a cause to the driver or source. Ordinary runs retain zero application frame readbacks/uploads; count validation maps separately. The private reference and observed output do not leave the owner’s machine.

## HW-004-INTERVAL-PRESENT

After a successful preflight, start a fresh, bounded render pass using the identical source/packet sequence and strict decoder. Decode the prefix to establish reference state. Verify its frame identities/PTS and corruption masks against preflight; it receives zero processor blits and zero presents. Check each frame's corresponding expected PTS, layout/owner and corruption mask before selecting it for rendering. On the first mismatch, including any interval flag, stop before blitting or presenting the affected frame. Previously submitted frames remain attributable to the failed partial run.

For an interval pass require a complete drain, all expected decoded frames, exact prefix and interval counts, zero in-interval flags, and one successful video-processor blit and normal successful visible Present submission per interval frame in order. Record start/end, prefix skipped for presentation, flagged prefix/interval counts and indices, blits, accepted presents, failures/occlusion and application transfer counters. The full VPL validation hashes refer to decoder output. Leave pre-compositor **real RGB output fidelity** unmeasured unless separately verified on the processed output. Scanout, power, whole-source acceptance and the cause of the prefix anomaly remain separate.

## Failure controls and verdict

With a controlled input or comparison data, verify rejection of a mismatched keyframe reference, a missing or altered prefix frame, disagreeing run masks and an interval flag at the boundary or later. Verify that an independently established clean interval can be selected with flags restricted to an intact prefix. No test-only switch in the hardware/production path may clear or inject flags. Freeze expectations before the run and record which rejection conditions actually ran.

Report full-source strict status, interval preflight, render submissions and real RGB fidelity separately using [the project verification statuses](../../docs/SELF_CHECK_METHODOLOGY.md). A pass here describes only the measured interval and its observed resource/submission path. All executions are pending.
