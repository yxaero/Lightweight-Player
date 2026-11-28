# Seek and track change within a long local Matroska subtitle cue

Independent preimplementation verdict **APPROVE** for the scoped Matroska playback correction. Baseline **FAIL** on private preview `e591e7c7079f9f01`. [Observed baseline](../../reports/pr/Local-review-GUI/report.json) · [Subtitle behavior](LOCAL-SUBTITLE-FRAMING.md)

1. Start the normal launcher with a generated local Matroska containing a 25 fps marked image and two embedded, visibly different SRT cues spanning 0–80 seconds. Identify Alpha and Beta by their distinct rendered rasters. Account for the Off entry when cycling.
2. On Alpha, seek while paused to 30 s within the cue. The first capture must still show Alpha. Switch with Shift+C. The next capture must show Beta at the same media position, including after a repeated source open. A blank cue fails. Compare both against a clean, source-sized PNG. A menu check or changed track ID alone is insufficient.
3. Exercise a second late cue time in a pinned-engine comparison. Probe a properly indexed generated Matroska, ordinary local non-Matroska playback and an explicitly loaded local SRT. Preserve the existing network, automatic-sidecar, executable-script and external-reference restrictions in the preview. If index information or the allowed seek window is insufficient, record the exact tested limit.

Retain the actual build, pinned runtime, generated source and result digests. Scope is embedded text cues under local playback. Treat other containers, bitmap subtitles, arbitrary cue durations and malformed/indexless sources as separate cases until demonstrated.
