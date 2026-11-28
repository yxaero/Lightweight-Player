# Remember playback positions

The local preview can resume an unfinished file after it closes, another file replaces it or the player exits. In **Menu → Settings**, turn on **Remember playback positions**. **Clear saved playback positions** keeps the preference and removes the bookmarks. Turning the preference off removes them too. The default is off. [PLAY-08 acceptance](../../../tests/acceptance/LOCAL-RESUME.md)

| Test | XPS observation |
| --- | --- |
| Store identity and privacy, L1 | Four writer processes retained their separate bookmarks. A writer delayed across a clear or disable could not restore its old record. A rename on the same volume preserved identity. Replacing or changing the file invalidated the bookmark. The store rejected damaged and oversized data. [Native store observations](store.json) |
| Playback lifecycle, L2 | Nine processes opened generated clips with known picture colors. The observer checked close, direct replacement, restart, actual EOF, undo after resume and two rapid preference changes. The final two stored times in the save phase were 30 and 40 seconds. [Engine and visible pictures](engine-integration.json) |
| Ordinary window exit, L2 | The initial build sometimes lost a paused 5.36-second bookmark during window destruction. The corrected player kept the video host alive through the save. Four new profiles recovered the same 5.36-second picture on ordinary exit and returned to the start after clearing or disabling. [Initial window tests](window-exit-baseline.json) · [Four repeated trials](window-exit-regression.json) |

## Review

1. The implemented part of PLAY-08 covers opt-in local resume and deletion. The current source's explicit seek history remains in memory.
2. The visible Settings tests use the ordinary UI with one link-time substitution for its Windows settings directory. The installed executable resolves its normal per-user directory. The test never enables remembering in the owner's profile.
3. A missing or invalid record starts playback normally. A failed preference change can report an error in the window.
4. The playback worker performs file identification, lookup and persistence. Window close signals the worker and continues to dispatch Windows messages.
5. The store accepts 128 entries and at most 32 KiB of JSON. Keys are opaque digests of file identity, size and modification information. A versioned document holds the preference, deletion generation and saved positions.
6. Saves use a serialized, atomic file replacement. A clear, disable or source change invalidates old work. Reaching EOF removes the saved position, and an automatic resume does not create a seek-undo entry.
7. The independent acceptance contract preceded implementation. Storage, real engine and native menu observers use generated fixtures.
8. The earlier engine-only exit test kept its playback window alive. Exercising the normal close button exposed the teardown race. Release, sanitizer and final window results are recorded with their exact builds. [Test report](report.json)

To reproduce, use the pinned toolchain with `scripts/Build-Phase0.ps1`. Build the opt-in targets `test_player_resume_engine` and `resume_ui_observer`. Run `tests/native/Test-LocalResumeEngine.ps1` with the build, staged launcher, pinned FFmpeg bin directory and a private output directory, and `tests/native/Test-LocalResumeSettings.ps1` with the build, pinned mpv executable, FFmpeg bin directory and private output directory.
