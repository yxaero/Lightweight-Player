# HW-AC-00 — Classify the owner's original clips

| Issue | Requirement and scope | Layer | Test status |
|---|---|---|---|
| HW-000 | DEC-02, source inventory only | L3, owner on XPS 13 | NOT_TESTED |

Independent reviewer: Codex acting solely as the acceptance reviewer, 2026-11-25. Contract verdict: **APPROVE** for HW-000 collection scaffolding. The owner selects the samples, resolves evidence for individual camera modes, reviews any export and records the L3 outcome. Baseline and architecture approvals belong to the owner.

## Fixtures and independent oracle

1. Select original problem clips from the owner's camera card. Assign opaque IDs. Seek examples of AVC 4:2:2 10-bit Long GOP, AVC 4:2:2 10-bit All-Intra, HEVC 4:2:2 10-bit and a 4:2:0 control where available. Record any missing coverage. Preserve related card metadata privately. Reference [Phase 0 §2](../../docs/PHASE_0.md) and the [owner runbook §1](../../docs/OWNER_RUNBOOK.md).
2. Before using the collector, record a private reference for each clip. Use the Phase 0 commands for its SHA-256 and the stream listing from a trusted, identified ffprobe build. Read the video track in MediaInfo or inspect independent bitstream evidence. Record the video stream index, codec, reported profile/level, pixel format, chroma subsampling, coded bit depth, dimensions, frame rate, time base and GOP evidence. Keep color, field order, audio and any available timing/bitrate detail with the private evidence. Distinguish container-level values from stream-level values. Capture rate and camera mode require supporting evidence of their own.
3. Fix the expected values before looking at the inventory. Record supported mode labels from the original recording metadata and stream evidence. An inter-predicted picture disproves All-Intra. A first I-picture alone cannot establish it. Where the available sources conflict or lack evidence, record which field remains unknown and keep the independently established fields.

## Run and compare

Use the documented collection procedure with the same selected originals and a private output location outside the repository. Review the artifacts per input and recompute the SHA-256 of each original. Apply these checks to the completed inventory, including any owner-entered fields.

| Check | Expected result |
|---|---|
| Identity and source integrity | Each selected, readable clip maps to its opaque ID and private reference. Hashes before and after collection match byte-for-byte. No source or sidecar was overwritten. |
| Technical classification | Codec, profile, chroma, bit depth, dimensions and available GOP classification agree with the reference for that video stream. Integer values match exactly. For recorded rates and time bases, equivalent rationals are equal. Preserve reported precision and provenance for nominal or estimated fields. Each material unknown is identifiable. |
| Camera mode | Record S, S-I or HS only when the reference supports that mode. A clip whose codec and chroma are known but whose mode lacks evidence retains those technical fields and has an unknown subtype. Renaming a working copy to a suggestive filename does not change the result. |
| Failure and missing samples | Exercise an absent input and an unreadable or invalid file. Collection surfaces the problem and identifies the affected input privately. No invented successful sample row or completed inventory is derived from failed inputs. Missing real examples and controls are recorded as gaps. |
| Private handling | Inspect the repository and a candidate shareable inventory, if produced. Raw reports, media, paths, private names, serials, recording dates and locations stay private. Only owner-reviewed technical fields and opaque IDs may be shared, with hashes only by owner choice. Owner review precedes sharing. |

For an early collection check on a development runner, use a labeled synthetic file with known technical fields or the manual procedure with private test inputs. Check that the documented output stays outside the repository, technical fields can be traced to the raw report, and unknowns and failures remain visible. Record the result as a collection check. The owner’s real-clip case retains its own L3 status. HW-000 supplies source evidence only. Decoder selection, surface negotiation, readback counters and power each require later tests.

## Verdict and evidence

Record each sample ID, owner-machine alias, OS/build and driver, collector revision or script digest, tool build(s), expected and observed fields, status and private evidence reference. Record release of a sanitized inventory separately after owner review. Keep private references on the owner's machine.

- `PASS` requires a real-clip run and agreement with the oracle for that sample, including any correctly identified unknowns. Record remaining format coverage separately.
- `FAIL` covers a disagreement with established evidence, an asserted mode lacking support, an input modification, or private data in a shareable artifact.
- Use `NOT_TESTED` for a case awaiting execution, `BLOCKED` for a named missing prerequisite and `SKIPPED` for an attempted runner lacking the necessary capability. Record the reason per case. A missing real inventory blocks HW-000 completion.

Actual run, machine/build and evidence: pending. This pre-implementation review approves the criteria only. Changes to this case need independent review under [the verification methodology](../../docs/SELF_CHECK_METHODOLOGY.md).
