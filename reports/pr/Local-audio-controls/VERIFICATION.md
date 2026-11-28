# Audio track selection and delay

Shift+M cycles between available tracks. The Audio menu identifies tracks by stream ID, language and title and checks the applied selection. Ctrl+Shift+[ and Ctrl+Shift+] adjust audio in 100 ms steps. Ctrl+Shift+backslash restores zero delay. [Acceptance](../../../tests/acceptance/LOCAL-AUDIO-TRACKS.md)

The ordinary player passed all three control groups on the XPS. The reviewer tested keyboard and menu selection, rapid mixed-sign adjustments, a single held toggle, paused positions and audio-only and video-only replacements. An independent PCM render of the two selected streams measured 440 and 880 Hz. The physical default WASAPI clock stalled, so heard track changes and real-time A/V offset remain open. [Measured controls](gui.json)

The cumulative Release also passed 18 generated tests for subtitles, seek history, review steps, markers and source integrity. Manually reopening an edited, automatically discovered SRT refreshed its rendered cue twice and preserved one track. [Combined regression](../Local-srt-sidecar/final-regression.json)

## Review

1. This covers the local track and delay parts of PLAY-08 and AUD-01. Separate checks establish physical routing and output fidelity.
2. Release and AddressSanitizer passed 26 native checks each. A clipboard check requires an isolated Windows clipboard and skipped. No external adapter, recipient, or physical listening assessment ran.
3. Checked track and delay feedback use the runtime's reported properties. Selecting on an empty, live, or missing-track source exposes the corresponding availability state.
4. The native UI dispatches existing asynchronous engine commands. It does not decode audio, query the device or estimate applied settings.
5. Track lists are bounded to 128 per type. Rapid delay changes reach the playback worker in order and use the runtime's current offset.
6. Source replacement destroys the earlier session. Malformed track IDs and unavailable controls do not become successful selections.
7. The independent audio contract preceded production changes. Tests exercise stream parsing, availability and saved shortcut assignments. Existing subtitle, marker and history criteria remained in force.
8. A valid selection readback and a PCM-file result cannot establish audible A/V sync on a stalled device. The separate endpoint failure remains recorded. [WASAPI results](../Local-review-transport/file-repeat.json)

G0 passed for the cumulative build. G1 remains blocked, G2 is untested, and G3 still requires the distribution and clean-machine checks. [Builds and evidence](report.json)
