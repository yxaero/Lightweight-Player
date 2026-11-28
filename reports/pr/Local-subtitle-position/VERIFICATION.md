# Vertical position of text subtitles

Choose **Menu → Subtitles → Position** to raise, lower or reset the current text subtitle. Each step changes the renderer's position setting by five points. The player stops at 100%, the original position, when lowering text. Reset affects placement independently of timing, size and replacement font. [Acceptance criteria](../../../tests/acceptance/LOCAL-SUBTITLE-POSITION.md) · [Renderer documentation](https://github.com/mpv-player/mpv/blob/bcde6b93cc/DOCS/man/options.rst#L2312-L2326)

## XPS checks

The independent 640×360 renderer produced 28 generated frames. The top of the SRT dialogue moved from row 328 to 311 and then 293 at settings 100, 95 and 90. Ordinary ASS dialogue moved from row 316 to 300 and then 282. A sign with explicit coordinates stayed at rows 74–92. Reset reproduced the initial images. [Fixture measurements](renderer.json)

The final release candidate passed all four placement cases and source integrity in the visible XPS player. In a 1680×945 viewport, one upward step moved the SRT glyphs 45 pixels and ordinary ASS dialogue 36 pixels. Lowering returned each to its baseline. The fixed ASS sign matched its original glyph mask throughout. Menu navigation, the two limits and reset with 110% custom text size passed. All four player processes exited normally in 86–173 ms. [Player measurements and earlier test results](gui.json)

The existing project shortcut points to the checked Release executable and its pinned runtime. The integrated captions, file replacement and edited-sidecar checks passed on the same build. [Installation receipt](report.json) · [Final integrated run](../Local-system-captions/final-integration.json)

Review of deferred subtitle loading exposed a race when an edited SRT reload or a queued file picker selection changed the selected track. The worker now invalidates placement for every command that may select a track. It waits for the latest selection reply, confirms the selected track, then reads back its position. A failed selection read clears the previous track identity. The regression exercises the selection state used by the player. [Native tests and source review](report.json)

For a repeat run, build the Release and `resume_ui_observer` targets and stage the latter with `tests/native/New-LocalSettingsObserver.ps1`. Run `tests/native/Test-LocalPresentedRange.ps1` with the staged executable, the pinned FFmpeg directory, a private output directory, `-VideoOnlyControl` and `-Only POS-MENU,POS-SRT,POS-ASS,POS-BOUNDS,SOURCE-INTEGRITY`.

## Self-review

1. This work addresses vertical placement under SUB-02. Movement depends on the renderer's handling of the selected subtitle. The menu discloses that explicitly positioned signs may stay anchored.
2. Verification uses local generated subtitle files, the pinned renderer and a disposable settings resolver. Broader subtitle matching and image-based subtitle qualification are separate requirements.
3. The UI uses the observed playback setting for the current track. Missing observations leave placement unavailable. The percentage is the renderer's setting.
4. The player dispatches changes through the existing command registry and playback worker. The menu reads the current snapshot.
5. The user-facing range is 0–100. The renderer documents clipping past 100. State for a requested change and its readback is bounded.
6. A fresh playback session supplies its own observed state. Reset requests the original position and leaves other styling alone.
7. An independent reviewer approved the new placement contract before implementation. It preserves existing subtitle styling and loading requirements.
8. A changed numeric value alone cannot prove that a subtitle moved. Pixel checks distinguish ordinary dialogue from a fixed-position ASS sign. Human legibility and physical accessibility remain owner checks.
