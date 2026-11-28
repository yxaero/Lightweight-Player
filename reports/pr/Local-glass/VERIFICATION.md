# Glass interface for the local Windows player

This report records the original glass revision. The [smooth graphics and window-size build](../Local-smooth-size/VERIFICATION.md) contains the current executable and checksum.

The earlier player could show a square white button and its accessibility caption after a press. The XPS reproduced the decoder defect using generated video. The new build draws the same artwork for a control when its parent paints, when Windows asks the control to draw independently, and when focus or button state changes. The player’s menus, fields, scrollbar gutters and overlays share the same graphite palette, light text and amber selection. [Before](before.png) · [Playback](playback.png) · [Opening screen](empty.png) · [Open URL](url.png) · [Shortcut editor](shortcuts.png)

The current [single-file EXE](../../../../Portable/Lightweight%20Player.exe) is 37,898,752 bytes. Its SHA-256 is `1C18508CDDFE5A46C00659384721AEA3B3F766CF356291FBC7C346A504D3B480`. Two independent packaging runs and the delivered file matched. The project shortcut opens the tested player with the same pinned codec. [Build identities](report.json) · [Single-file and shortcut checks](package.json)

## Tests on the XPS

| Test | Result | Observation |
|---|---|---|
| GL-CONTROLS | PASS | The old pressed Menu and decoder rendered more than 93% pale pixels. The new controls retained their artwork through hover, press and keyboard focus. The H/W badge displayed the full H.264 Constrained Baseline label in the compact dock. [Original measurement](before.json) · [Final window results](glass.json) |
| GL-CONTROLS independent child drawing | PASS | Release and AddressSanitizer each ran an empty player and generated playback. Both Windows print messages produced exactly the same pixels as the parent’s control artwork, including press and release. All four processes closed normally. [Child paint evidence](print.json) |
| GL-GLASS | PASS | With Windows composition active, 11.8% of the red and blue source color changes reached the measured dock area. When the dock hid, all 64 sampled pixels fell within the adjacent picture’s color palette. The restored window had zero measured client insets and zero bright samples along 1,500 tested edge positions. [Pixel and geometry results](glass.json) |
| GL-INPUT and VIS-URL/MENU/PANELS/LAYOUT | PASS | Fourteen player-owned surfaces were inspected at 175% display scaling. Windows-injected touch produced 44-DIP menu rows. The shortcut editor’s scrollbar accepted a native thumb drag. The final aspect suite passed all 16 cases. A scrub run that could not acquire foreground focus passed on retry with the same executable and script. [Surface checks](surfaces.json) · [Sizing and scrubbing](interaction.json) |
| Release and Debug with AddressSanitizer | PASS for the executed tests | Both configurations passed 31 CTest cases plus native playlist and inspector checks. The isolated clipboard case was skipped in each configuration. The 14 changed production C++ sources and headers passed formatting, and all ten affected translation units passed static analysis. [Native results and source hashes](native.json) |
| ONE-FILE, ONE-PLAY and ONE-REPEAT | PASS | An isolated directory held only the renamed package. Two simultaneous cold launches succeeded. The extracted player displayed the expected colors for two generated videos, reused its cache and recovered missing and altered runtime files. [Package checks](package.json) |

## Implementation and scope

1. The active issue covers UI-01/02/03. Decoder selection, the codec runtime, command routing and media geometry use the existing implementation. The independent reviewer froze the acceptance criteria before production edits. [Acceptance](../../../tests/acceptance/UI-LOCAL-GLASS.md) · [Review](REVIEW.md)
2. The reporting computer, human accessibility evaluation, physical touch, live high contrast and Windows with transparency disabled were not exercised. The system-color, opacity and reduced-motion branches received source review. Windows continues to draw its own file and font pickers.
3. The compositor blends the title and transport surfaces over playback. When a system setting or unavailable compositor prevents layering, the player drops the layered style and draws the themed opaque surface. The embedded application manifest requests Windows 10/11 compatibility and standard common controls. [Microsoft layered-window documentation](https://learn.microsoft.com/en-us/windows/win32/winmsg/using-windows#using-layered-windows)
4. The player reuses a retained paint buffer per chrome plane. Individual controls copy their own rectangle from that buffer. The glass effect adds no video readback, blur pass, worker queue or per-frame timer. The nonclient scrollbar skin uses Windows’ existing hit regions and thumb position.
5. Keyboard focus, native control names, menu actions and touch hit targets retain their original routes. The compact dock retains its geometry across open and play. Long decoder labels still have a complete accessible name and decoder-details entry.
6. Generated-only evidence identifies the tested machine, build and runtime. The owner's screenshots and footage are outside the evidence bundle. The previous portable binary was preserved privately during replacement.
7. The optional verification-receipt argument on the existing package test preserves its historical default and hash assertions. The reviewer approved the change so the same test could check this new player. [Single-file test](../../../tests/native/Test-LocalSingleFile.ps1)
8. A passing local appearance check leaves the physical recipient and full release gates open. G0 passed for the scoped production changes. G1 remains blocked on the wider renderer debug/shutdown and isolated clipboard checks. G2 was not run for this revision. G3 remains blocked pending project release evidence and owner approval.

## Reproduce the local checks

Use the pinned tools and generated media with the repository's build and staging scripts. Run the foreground tests sequentially on the interactive desktop. Substitute your private paths for the PowerShell variables below. The packaging verification record pins both payloads.

```powershell
./scripts/Build-Phase0.ps1 -ToolRoot $tools -BuildDirectory $release -Configuration Release
./scripts/Build-Phase0.ps1 -ToolRoot $tools -BuildDirectory $debug -Configuration Debug -AddressSanitizer
& $cmake --build $release --target resume_ui_observer test_player_chrome_print test_player_playlist_panel test_player_inspector_panel
$observer = ./tests/native/New-LocalSettingsObserver.ps1 -BuildDirectory $release -Runtime $mpv -PrivateDirectory $private
./tests/native/Test-PlayerGlass.ps1 -Executable $observer -MediaTools $ffmpegBin -PrivateDirectory $private
./tests/native/Test-PlayerSurfaceConsistency.ps1 -Executable $observer -PrivateDirectory $private -GeneratedFixture $generatedVideo
./tests/native/Test-LocalWindowAspect.ps1 -Executable $observer -BinDirectory $ffmpegBin -PrivateDirectory $private
./tests/native/Test-LocalFineScrub.ps1 -Executable $observer -BinDirectory $ffmpegBin -PrivateDirectory $private
$record = './reports/pr/Local-glass/report.json'
./scripts/New-SingleFilePlayer.ps1 -ToolRoot $tools -BuildDirectory $release -MpvPath $mpv -OutputPath $newExe -PlayerVerification $record
./tests/native/Test-LocalSingleFile.ps1 -Executable $newExe -BinDirectory $ffmpegBin -PrivateDirectory $private -PlayerVerification $record
```
