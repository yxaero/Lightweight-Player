# Smooth graphics and window-size presets

The [single-file Windows player](../../../../Portable/Lightweight%20Player.exe) is 37,901,824 bytes. Its SHA-256 is `9E4E46C4324B4338DF055A0D6655EA73F3A59B53D2CDE016B09E4004434BF3B3`. Two independent package builds and the delivered executable matched. The XPS project shortcut opens the same native player and codec. [Package verification](package.json) · [Release record](report.json)

## Using the number row

| Key | Restored window size |
|---|---|
| **1** | Regular, 100% of the video’s display dimensions |
| **2** | Half, 50% |
| **3** | 150% |
| **4** | Double, 200% |
| **5** | Largest window that fits the current monitor’s work area and the video’s aspect ratio |

The five commands also appear in **Menu → Window size**. Rotation and pixel aspect are taken into account. Each size is bounded by the usable monitor area and the minimum dimensions for the controls. Empty and audio-only windows use the starting 960 × 540 DIP reference. On the XPS, a 1152 × 648 video gave exactly 1728 × 972 on **3**, 2304 × 1296 on **4** and 1152 × 648 again on **1**. Typing in an edit field and using the existing content-framing commands were checked independently. [Window measurements](smooth.json)

The first two defaults follow the owner's example of **1** for regular size. PotPlayer's installed English menu resource assigns half size to **1** and regular size to **2**. The existing shortcut editor can change either assignment. Explicit overrides in an existing saved profile take precedence over newly introduced defaults. [Shortcut specification](../../../docs/KEYBOARD_SHORTCUTS.md)

## Engineering and visual verification

| Case | Local result | Evidence |
|---|---|---|
| SM-EDGES | PASS. The original checkmark diagonal and the dock perimeter had zero sampled intermediate colors. The updated checkmark sample had 38 partially covered pixels across ten levels. The dock sample had 42–43 across 18–20 levels. | [Actual pixels enlarged 3×](edges.png) · [Original results](before.json) · [New results](smooth.json) |
| SM-RESIZE | PASS. The native checkmark remained smooth at three distinct window extents during one held corner drag. The dock retained antialiasing through a resize and return to the original width. The passive speed badge also showed fractional coverage over video and hid again at normal playback speed. These are coverage measurements at sampled sizes. | [Held-drag evidence](drag.json) · [Playback](playback.png) |
| SZ-PRESETS and SZ-INPUT | PASS. The five keys and the window-size menu resized generated video within the monitor. Landscape and portrait aspect, previously selected content framing, restoration from fullscreen and maximized modes, and text entry were checked. | [Independent review](REVIEW.md) · [GUI results](smooth.json) |
| Native tests | Release and Debug with AddressSanitizer each passed 32 CTest cases and two additional native panel checks. The clipboard case was skipped in both, as it requires an isolated Windows clipboard. The native edge test covered 96, 144 and 192 DPI, including translated and clipped drawing. Over one million generated and mutated shortcut profiles were exercised with AddressSanitizer. | [Toolchain, source and log identities](native.json) |
| Existing Windows behavior | The glass and panel suites passed. The 16-case window-geometry suite and the mouse and injected-touch fine-scrubbing test also passed on the matched settings observer. | [Glass](glass.json) · [Menus and panels](surfaces.json) · [Geometry and input](interaction.json) |
| Single-file package | Cold concurrent starts, normal playback of two generated clips, cache reuse, and recovery after missing or altered runtime files passed. The package directory contains one EXE. | [Package results](package.json) |

## Scope and review

1. UI-01, UI-03 and KB-01 were the active requirements. Independent criteria were frozen before implementation. The existing native controls and command registry continue to handle input. [Criteria](../../../tests/acceptance/UI-LOCAL-SMOOTH-SIZE.md)
2. Curves, ticks, indicators and focus outlines are drawn at their target resolution. The playback title, transport dock and passive speed badge use transparent edge pixels so Windows can blend the edge over the actual picture. The ordinary opaque paint path is available if composition fails.
3. The title, dock and badge each reuse a buffer sized to the actual window surface. Paint requests for a composited surface are coalesced. The path reads no video frames back to the UI and introduces no animation timer.
4. Interactive native panels retain their Windows window region and editable controls. Their internal artwork and inset border are antialiased. A single pixel step can still be visible at the very outside of those panel windows. Windows also draws its own file and font pickers.
5. A live drag was observed on the XPS. Sustained resize frame pacing, cross-monitor DPI changes, the previously reported second PC, physical touch and live high contrast were not measured in this revision.
6. Existing profile customizations, native scrollbar handling, input focus, source integrity, selection and per-user settings isolation were included in local or native regressions. Generated test pictures supplied all visual evidence.
7. New local acceptance, a native pixel-coverage test and expanded shortcut regression cases accompany the change. Earlier appearance and package acceptance assertions were retained. The previous portable EXE was saved privately during replacement.
8. G0 passed for this issue. The broader G1 gate remains blocked on the external renderer debug/shutdown evidence and isolated clipboard verification. G2 was not run as a milestone gate. G3 remains blocked on project release evidence and owner approval.

## Reproduction

Use the repository's pinned tools. In the following commands the variables hold private local paths. Run foreground checks sequentially on an interactive Windows desktop.

```powershell
./scripts/Build-Phase0.ps1 -ToolRoot $tools -BuildDirectory $release -Configuration Release
./scripts/Build-Phase0.ps1 -ToolRoot $tools -BuildDirectory $debug -Configuration Debug -AddressSanitizer
& $cmake --build $release --target resume_ui_observer test_player_playlist_panel test_player_inspector_panel
$observer = ./tests/native/New-LocalSettingsObserver.ps1 -BuildDirectory $release -Runtime $mpv -PrivateDirectory $private
./tests/native/Test-LocalSmoothSize.ps1 -Executable $observer -MediaTools $ffmpegBin -PrivateDirectory $private
./tests/native/Test-LocalSmoothDrag.ps1 -Executable $observer -PrivateDirectory $private
$record = './reports/pr/Local-smooth-size/report.json'
./scripts/New-SingleFilePlayer.ps1 -ToolRoot $tools -BuildDirectory $release -MpvPath $mpv -OutputPath $newExe -PlayerVerification $record
./tests/native/Test-LocalSingleFile.ps1 -Executable $newExe -BinDirectory $ffmpegBin -PrivateDirectory $private -PlayerVerification $record
```
