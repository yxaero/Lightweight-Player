# Matching local subtitle files

Opening a video finds an SRT with the same full stem in the same folder. With no selected subtitle it displays the matching cue. When an embedded subtitle is already selected the player adds the SRT to the track menu and keeps the embedded selection. [Acceptance criteria](../../../tests/acceptance/LOCAL-SRT-SIDECAR.md)

On the XPS, the Windows observer counted 0 white cue samples on the subtitle-free frame, 84 on the embedded cue, and 1,733 on the matching external cue. It observed selection, choosing None, reselecting the track, a file change, and continued playback with invalid candidates. Unicode, spaces and multiple dots in the filename were exercised. Six Release and five sanitizer GUI groups passed. [Independent observations](gui.json) · [Build receipts](report.json)

## Review

1. The change covers exact-stem local SRT discovery and embedded selection precedence under SUB-02. Other formats and language suffixes have their own scope.
2. Windows let the native test create a real NTFS junction, which the loader rejected. The two native symbolic-link creation subcases skipped for lack of permission. One isolated clipboard test also skipped in each build.
3. The worker constructs one sibling path on a selected local video. A missing, unreadable, over-limit or invalid candidate leaves the original video usable. The SubRip check used a real subtitle-free rendering as the reference.
4. The playback worker inspects the filesystem. The UI, video and audio callbacks perform no sidecar reads. General mpv subtitle directory scanning stays disabled.
5. Each open examines one optional SRT up to 4 MiB. The held handle denies writes and deletion while the renderer loads that file. Selection respects an existing embedded track or a manual choice.
6. The worker releases the handle upon the add reply or source teardown. Old generation replies cannot add a subtitle to a replacement session. Optional decoder rejection produces a subtitle message. [Pinned subtitle command](https://github.com/mpv-player/mpv/blob/bcde6b93cc/DOCS/man/input.rst#L618-L636)
7. The independently written sidecar contract preceded implementation. Native filesystem tests and a separate generated-video observer supplement the existing manual subtitle and folder tests.
8. A local drive letter can still lead into a junction or a cloud placeholder. The path checks reject reparse ancestors and offline candidates, and verify the resolved name on the retained handle. [Filesystem checks](../../../tests/native/test_player_sidecar.cpp)

Reopening an edited, automatically attached SRT refreshed the visible cue on the D3CF14C2 Release. The observer counted one subtitle track before and after the text changed. The run also exercised seek history, frame stepping and A/B playback. [Combined regression](final-regression.json)

G0 passed. G1, G2 and G3 retain the hardware, release and independent sign-offs recorded in the build report. [Gate details](report.json)
