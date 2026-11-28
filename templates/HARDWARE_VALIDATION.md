# Hardware validation report — template
Status: NOT_TESTED | Commit/build: <pending> | Machine: <opaque ID> | OS/driver/runtime: <pending>

## Source inventory
Link sanitized sample IDs, classifications, ffprobe/MediaInfo metadata and controls. List absent samples.

## Results (one row per sample and path)
| Sample | Requested path | Actual backend/device | GUID / MFT CLSID / VPL | Negotiated surface | Query | Decode | Render | Fidelity | Transfers | Outcome | Evidence |
|---|---|---|---|---|---|---|---|---|---|---|---|
| TBD | TBD | unknown | unknown | unknown | NOT_TESTED | NOT_TESTED | NOT_TESTED | NOT_TESTED | NOT_TESTED | not_tested | — |

Record frame counts, PTS, reference comparison, actual CPU readbacks/uploads, GPU copies where observable, presentation mode and logs. Report errors and unsupported vs missing. For 3090 record 4:2:0 positive control and 4:2:2 SW expectation separately. Do not infer actual output from query. Link hardware_report.json.

## Decision
A/B/C/D per profile, blockers, proposed architecture and ADR link, estimate impact. Owner approval and independent verdict pending.
