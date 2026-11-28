# Local folder browsing in the Windows preview

NAV-001 adds same-folder browsing to the existing native player. Open a folder with Ctrl+Shift+O, use Page Up or Page Down from a file, or select a neighboring filename from the player menu. The current file stays open if the chosen folder is empty or a neighbor disappears before selection. The tests use generated local clips. [Independent criteria](../../../tests/acceptance/LOCAL-FOLDER-NAV.md) · [Product §4.5](../../../docs/PRODUCT_SPEC.md#45-previousnext-file-and-playlists) · [Build and case receipts](report.json)

| Gate | Status | Evidence |
| --- | --- | --- |
| G0 | PASS | The native Release and Debug/AddressSanitizer suites exercised the folder scanner, natural ordering and saved-profile migration. The machine-readable report identifies both builds and CTest logs. |
| G1 | BLOCKED | Full G1 still needs the external renderer's D3D11 debug output and a shutdown live-object report. The isolated clipboard check also needs a Windows session that permits a separate window station. |
| G2 | NOT_TESTED | Target hardware, milestone reliability and owner checks remain open. |
| G3 | BLOCKED | Distribution requires an approved reproducible codec package, source and notices, recipient verification and owner signoff. |

The final Release and Debug/AddressSanitizer players each passed all six interactive groups. Each run checked 27 generated embedded titles against the visible picture. A separate Release run made 100 deliberate file switches across four generated videos and verified that all 100 observed playback children exited. A fresh Release build directory produced a byte-identical player executable on this machine. The ordinary project shortcut points to that tested player and verified stock runtime. [Interactive results and earlier observer failures](gui.json) · [Build and installation evidence](report.json)

## Self-review

1. This slice covers local filename ordering, navigation boundaries, folder open, source lifetime and shortcut dispatch under PLAY-06 and KB-034. Opening a file by drag-and-drop, the command line or the regular file chooser establishes the same navigation context. Playlists, progress history and preview thumbnails have their own acceptance work.
2. Directory junction rejection was exercised on NTFS. Windows denied creation of the separate symbolic-link fixtures. The GUI ran on this Windows machine with generated clips. Physical touch and owner media checks retain their earlier scope.
3. At a boundary the menu disables that direction. At EOF the file remains selected. A failed folder scan reports the condition, discards an incomplete list and preserves playback. If a neighbor disappears, the player refreshes the list against the current file so the next deliberate selection can succeed.
4. The UI queues directory work and receives a completion message. One worker validates local-drive paths and directory ancestors, enumerates, sorts and revalidates selected filenames. Playback uses the existing asynchronous engine.
5. Each scan allows up to 16,384 directory entries, 4,096 eligible files, 524,288 UTF-16 filename units and 256 directory handles including the root. There is one pending request, one in-flight request and one completed result. Directory enumeration is nonrecursive. A fresh selection supersedes pending work.
6. Opening a new file, selecting a camera or closing a source invalidates the prior navigation context. Cancellation interrupts outstanding synchronous I/O where Windows supports it. Generation checks discard stale completions. File and search handles close on success, cancellation and errors.
7. The reviewer authored the folder-navigation criteria before the implementation. The added tests exercise the ordinary player, a real native menu and folder dialog, the production scanner, and both shortcut profiles. In two runs of the existing shutdown harness, Windows initially reported an unavailable UI Automation pattern on three launches before the harness sent a close request. The reviewer approved polling for that same seek pattern inside the existing 15-second startup deadline. The contract still requires a verified child process, three advancing samples and a seven-second shutdown deadline. [Shutdown criteria](../../../tests/acceptance/UI-LOCAL-CLOSE.md) · [Original receipts and rerun](report.json)
8. Directory contents can change between validation and the playback engine opening the file. A late failure follows the engine's ordinary open-error path. Ordering treats ASCII letter case and decimal runs specially and otherwise uses ordinal filename order. An older custom mapping can keep a key that is now a navigation default. The corresponding menu command remains available.

## Reproduction

Use the pinned tool directory, stock runtime and fixture-generation tools described in the README. Choose an existing private output directory outside this project. The GUI run uses the staged player with its adjacent runtime. For the Debug GUI, add the pinned LLVM bin directory to PATH and set ASAN_OPTIONS to halt_on_error=1.

```powershell
.\scripts\Build-Phase0.ps1 -ToolRoot $tools -BuildDirectory $release -Configuration Release
.\scripts\Build-Phase0.ps1 -ToolRoot $tools -BuildDirectory $debug -Configuration Debug -AddressSanitizer
$stage = .\scripts\Install-LocalPlayer.ps1 -BuildDirectory $release -MpvPath $mpv -InstallDirectory $private -ProjectShortcut (Join-Path $private 'folder-test.lnk')
.\tests\native\Test-LocalFolderNavigation.ps1 -Executable $stage.Executable -BinDirectory $ffmpegBin -PrivateDirectory $private
.\tests\native\Test-LocalFolderNavigation.ps1 -Executable $stage.Executable -BinDirectory $ffmpegBin -PrivateDirectory $private -SwitchesOnly
```

The sanitized report records the observed results, receipt hashes and remaining exclusions. Raw window observations and generated input files stay in the private test directory. [Machine-readable evidence](report.json)
