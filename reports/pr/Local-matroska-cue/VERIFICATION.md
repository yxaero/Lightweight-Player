# Long embedded subtitle cues in local Matroska playback

The pinned engine showed the correct embedded cue after switching tracks at 45 seconds and after seeking to 74 seconds. The 100-second generated file contained two visibly distinct SubRip cues, both spanning 0–80 seconds. At 74 seconds the engine also displayed a separately selected Unicode SRT and then switched back to the embedded Beta cue at the same position. [Approved acceptance](../../../tests/acceptance/LOCAL-MATROSKA-CUE.md) · [Measurements and digests](evidence.json)

| Configuration | Switch to Beta at 45 s | Switch back to Alpha at 45 s | Seek to 74 s |
| --- | --- | --- | --- |
| Existing libavformat | Missing | Missing | Missing |
| Native Matroska defaults | Missing | Missing | Missing |
| Native Matroska, 10-second general preroll | Missing | Missing | Missing |
| Native Matroska, 120-second indexed preroll | Beta | Alpha | Alpha |
| Native Matroska, 120-second general preroll, comparison only | Beta | Alpha | Alpha |

The comparison used a separate named-pipe client with the pinned mpv binary, a headless video output and the normal software screenshot command. It checked exact cue text, selected track and media position. It also compared clean and subtitle-inclusive PNGs for every state. At the four failing baseline states the images were identical. Normal-window checks and rendered cue identification are recorded by the [independent GUI review](../Local-review-GUI/VERIFICATION.md).

## Source selection and self-review

1. **Scope.** The player enables index-only preroll for a local main video with an `.mkv` or `.webm` suffix and an EBML signature. Existing path checks run first. The additional signature read requires a fixed or removable drive and a regular file without a reparse point.
2. **Verification layers.** G0 **PASS** for the Release engine build. G1 **PASS** for the pinned-engine comparison. G2 **PASS** for normal engine open plus external inspection of the owned child process on three generated files. The broader interactive acceptance is recorded separately. G3 **NOT_TESTED**.
3. **Ordinary input.** A freshly generated Matroska file opened with native Matroska. A fresh MP4 and the same MP4 renamed with an MKV suffix both opened through libavformat. All three reported loaded video.
4. **Responsiveness.** The playback worker performs a four-byte signature read. Seeking within unusually long cues can add local reads. This test did not measure worst-case seek latency.
5. **Limits.** Index-assisted preroll has a 120-second ceiling. The ordinary unindexed limit read back as one second. The forward demux cache remained 48 MiB. The latest exercised cue target was 74 seconds.
6. **Access and cleanup.** The existing local-path validation and session teardown apply. Runtime readbacks showed reference loading, ordered chapters, automatic sidecars and unsafe playlists disabled. The libavformat protocol whitelist remained `none`. The Matroska branch explicitly selects libavformat for user-selected local SRT files. These checks did not include a network trace or an externally linked chapter fixture.
7. **Test changes.** The independent acceptance remained intact. Generated fixture images and raw receipts were retained in the private run listed in the JSON. The comparison used no private media or clipboard.
8. **Further coverage.** Other container formats, insufficient indexes, bitmap subtitle tracks and cue spans exceeding the limit remain unverified. Independent and owner approvals apply separately.
