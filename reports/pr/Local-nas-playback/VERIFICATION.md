# Windows network-share playback and submenu arrows

Choose **Open file**, paste a path such as `\\server\share\movie.mp4`, or open a movie on a mapped drive such as `Z:\movie.mp4`. Dropping a file from File Explorer and opening a quoted path from the command line use the same selection rules. Select multiple files to make an ordered playlist. Windows supplies the account’s existing share access. The media information panel identifies this source as **Network share**.

The package tested for this report was one 37,912,064-byte executable with SHA-256 `02D0D1F69B25E3F0B8DB8714896A59BF0A6E0FA6B8E6F7A4C5EDDA4555FC51DE`. The portable player and project shortcut have since been updated with the dock and speed controls. [Current build](../Local-dock-controls/VERIFICATION.md) · [Package verification for the NAS change](package.json) · [Independent review](REVIEW.md)

The single-file package opened a quoted UNC path containing a Unicode filename, rendered the expected generated picture and advanced the playback clock. Both the file picker and drag-and-drop passed with the native player. All test files retained their original contents and modification times. [Actual package on SMB](package-smb.json) · [All share playback routes](playback-smb.json)

## Playback

The reported screenshot showed “No readable, supported local media in the selection.” The old selection handler rejected UNC paths and mapped drives. The engine also rejected the same file if it reached playback. Before the fix, the identical generated movie played from disk and failed from the share even though Windows could read it over SMB. [Baseline observation](baseline-smb.json)

The player now recognizes ordinary Windows share paths and resolves mapped drives on a bounded worker. Only the selected file goes to the bundled playback engine. An unavailable share produces a connection or access message. The player does not walk a share to build a list of neighboring files. Source-backed thumbnail generation, frame indexing and automatic sidecar discovery remain local-file features. Settings, component repair and capture destinations keep their existing local rules.

A generated test held a real SMB read open using a Windows file lock. An early implementation could play accessible shares but failed to replace a stalled file. The final implementation performs a metadata-only check and lets the playback process open the data. Closing its Windows job terminates a superseded network playback process. A late validation result is discarded. The scanner has one network probe, with a five-second per-file wait and a 30-second share-probe budget per selection. The engine retains at most one terminating network playback process. A local replacement and player shutdown can complete before the network releases the file. [Earlier stalled test](stalled-smb-before.json) · [Corrected behavior](stalled-smb-after.json)

## Menus

Windows was painting a filled triangle beneath the player’s submenu mark. The player now paints one thin, antialiased chevron in the indicator area after native drawing. Leaf rows stay clear. The menu retains Windows keyboard navigation, pointer tracking and accessibility. Windows supplies the high-contrast indicator. [Before and after](submenu-before-after.png) · [Menu verification](menu.json)

The live desktop capture showed the chevron in resting, selected and nested rows. In a separate offscreen Windows print of the same menu, the selected row omitted its chevron. The report records both measurements. [Menu measurements](menu.json)

## Verification scope

The tests use generated media and a loopback Windows SMB share on the XPS. They exercise the SMB redirector and the mapped-drive path. The owner’s NAS, its credentials and its footage were not used. The menu was inspected on the XPS at 175% display scaling. [Independent criteria](../../../tests/acceptance/PLAY-SELECTED-SHARE.md)

Release and Debug with AddressSanitizer each passed 36 CTest cases, and the playlist and inspector panel tests passed in both configurations. One isolated-clipboard case was skipped in each configuration. G0 passed. The project-wide G1 gate remains blocked on isolated clipboard and external renderer debug/shutdown evidence. G2 was not run as a milestone gate. G3 still requires the outstanding project evidence and owner approval. [Native results](native.json) · [Static verification](native-static.json)

The staged shipping executable passed all seven explicit-playlist checks and six folder-navigation checks. The playlist test used a separate disposable observer for its two shortcut presets. The packaged player also passed cold-start, playback and cache-repair checks. [Local regressions](local-regressions.json) · [Package verification](package.json) · [Machine-readable summary](report.json)

## Engineering review

The scoped requirements are PLAY-06, NAV-001, UI-03 and the Windows file-share portion of NET-01. The independent reviewer recorded the expectations before implementation. Existing protected acceptance criteria were retained. The new tests cover path classification, displayed source type, actual remote-file presentation, cancellation and the composed submenu. [Criteria and case IDs](../../../tests/acceptance/PLAY-SELECTED-SHARE.md) · [Traceability](../../../docs/TRACEABILITY.md)

The engine uses the same pinned renderer for a valid share selection. A missing or inaccessible file yields visible feedback. Windows handles the account session. Network path validation and file reads run outside the UI, render and audio callbacks. Replacing a selection invalidates the previous generation. The remaining operational uncertainty is behavior across a physical NAS connection, especially its server timeouts and bandwidth. [Scoped verdict](REVIEW.md) · [Build and runtime identities](native.json)

## Reproduction

1. Configure and build `fixes` with the pinned CMake and Windows compiler. Build `lightweight_player`, `resume_ui_observer`, and the native tests. Run CTest for Release and Debug/AddressSanitizer.
2. Stage the matching disposable observer with `tests/native/New-LocalSettingsObserver.ps1`. Run `tests/native/Test-LocalSelectedShare.ps1` on an interactive Windows desktop using the pinned FFmpeg directory and a private fixture directory. The harness uses an already accessible loopback share and discards its temporary drive mapping.
3. Package using `scripts/New-SingleFilePlayer.ps1`. Pass the package as `-Executable` and the matching verification receipt as `-PackageVerification` to `Test-LocalSelectedShare.ps1` to exercise the actual one-file NAS launch.
