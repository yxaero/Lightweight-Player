# Undo and redo local seeks

Ctrl+Z returns to the position before a completed seek. Ctrl+Y and Ctrl+Shift+Z redo it. The Playback menu exposes the same actions. This covers keyboard seeks, committed timeline drags and jumps to In or Out. Opening another file clears the history. Native text fields keep their ordinary editing shortcuts. [Independent acceptance](../../../tests/acceptance/LOCAL-SEEK-HISTORY.md)

The Windows observer used a generated variable-frame-rate original. Two explicit seeks landed on pictures 3 and 15 at 1.280 s and 6.640 s. Undo and redo recovered the displayed pictures and matching timeline positions. During ordinary playback, Undo returned to picture 3 and playback continued. The previous Release remained on picture 15 after Ctrl+Z. Branch replacement, completing or cancelling a drag, marker navigation and replacing the source also passed. All twelve combined seek, step, range and integrity groups passed on the Release build. [Windows observations](gui.json) · [Build receipts](report.json)

## Review

1. The change implements the seek-history portion of PLAY-08. Resume across sessions and audio-track controls are separate work.
2. The XPS ran Release and Debug/AddressSanitizer. Each passed 24 native checks. The isolated clipboard test skipped. Physical touch, another graphics adapter and owner acceptance remain open.
3. A successful decoder seek, restart and readback of the landed position commit an entry. Unconfirmed moves leave previously committed history available. The worker reports a missing confirmation.
4. The UI dispatches typed commands. Codec IPC and commit processing run on the existing worker. Only two availability flags enter the UI snapshot.
5. Each open session has a fixed ring of 32 origin/destination pairs and one pending request. Eighty successful model seeks exercised eviction. Continuous playback and thumbnail previews create no entries.
6. A new completed seek after Undo discards the redo branch. Close and replacement invalidate queued work and the previous session. The model rejects invalid times and ignores stale responses.
7. The independent reviewer approved the contract before implementation. A new native test covers bounds, failure, supersession, a new branch and repeated undo/redo. The reviewer ran the original range and step regressions on the same Release.
8. A variable-frame-rate seek can land on a different timestamp from the one requested. The observer checked the actual picture after settling. Fault paths that cannot be scheduled reliably in the live player use deterministic native tests. [History model checks](../../../tests/native/test_player_seek_history.cpp)

G0 passed for the cumulative build, including pinned formatting and static analysis. G1 remains blocked by the outstanding renderer and isolated clipboard evidence. G2 is untested and G3 is blocked by the remaining package and recipient checks. [Evidence and build IDs](report.json)
