# Aspect-matched playback windows

The local Windows preview starts with a 16:9 canvas and uses the video's displayed shape while it plays in a normal window. Pixel aspect ratio and rotation come from the same playback-engine update. The player preserves the user's preferred picture area in device-independent pixels and reduces it when needed to fit the current monitor. [Product scope](../../../docs/PRODUCT_SPEC.md#34-native-window-behavior) · [Independent acceptance criteria](../../../tests/acceptance/LOCAL-WINDOW-ASPECT.md)

## Observations

On the XPS at 175% scaling, the previous launcher first appeared at 1680×980. The revised Release opened at 1680×945. It resized to 1455×1091 for 4:3, 853×1516 for 9:16 portrait and 1091×1454 for a rotated anamorphic 3:4 picture. A generated reference pattern distinguished each edge, each corner and the center. The Windows observer sampled displayed pixels at fit zoom after the controls hid. [GUI evidence](gui.json) · [Build and test receipts](report.json)

The perimeter run also tested 2560×1920 material at two smaller window sizes. It compared source colors with the midpoint of each of the four straight edges at insets of zero, one and two physical pixels on seven source shapes, then repeated the comparisons after four off-grid drags. The first build left one black bottom row on 1091×1455 and 1386×1040 viewports. Matching the renderer’s whole-pixel fit produced 1091×1454 and 1386×1039 instead. Both bottom-edge samples then showed the expected source color. [GUI evidence](gui.json) · [Pinned renderer sizing](https://github.com/mpv-player/mpv/blob/bcde6b93cc/video/out/aspect.c#L25-L39)

All four edges and all four corners supported inward and outward dragging with a fixed opposite anchor. Opening portrait video in a snapped window kept its Windows-assigned 1280×1516 column; restoring the window fitted the entire portrait picture. Maximize and fullscreen kept their assigned areas across file changes. Closing the file and opening audio-only media restored 16:9. [GUI evidence](gui.json)

Release and Debug/AddressSanitizer passed all 16 ordinary window checks. The final Release also passed the 20 perimeter checks and 16 existing integrated playback controls. The project shortcut points to the reviewed Release, and its installed launcher and codec hashes matched the tested files. [Build and test receipts](report.json)

## Gates and scope

| Gate | Status | Evidence |
| --- | --- | --- |
| G0 | PASS | Release and Debug/AddressSanitizer each passed 23 native checks. The isolated clipboard check skipped. Pinned formatting and static analysis passed. [Receipts](report.json) |
| G1 | BLOCKED | External D3D11 debug-layer and renderer shutdown evidence and the isolated clipboard check remain outstanding. |
| G2 | NOT_TESTED | Real multi-monitor movement across different scale factors, physical touch and owner hardware acceptance remain open. |
| G3 | BLOCKED | The reproducible distribution package and owner release approval remain open. |

## Self-review and reproduction

1. This change covers the restored window, its native border drags and restoration from Windows-managed states. It uses one geometry update from the pinned renderer for both the window and existing zoom/pan controls. [Pinned mpv aspect handling](https://github.com/mpv-player/mpv/blob/bcde6b93cc/video/out/aspect.c#L125-L149)
2. The arithmetic checks include monitor work areas with negative origins, multiple DPI values, limited space, and invalid or extreme ratios. The visible tests used one physical monitor. [Arithmetic tests](../../../tests/native/test_player_window_aspect.cpp)
3. Missing video geometry uses 16:9. Fullscreen, maximized and snapped frames use the standard fit behavior; the source can be narrower or wider than the available space. Bars already encoded into a movie form part of its picture.
4. Native sizing uses bounded arithmetic on the UI thread. The event-driven engine supplies the post-filter display geometry. Ordinary playback and overlay repainting do not schedule periodic resizes.
5. At most one placement message is posted at a time. The window stores a preferred area and ratio. An edge drag modifies the native drag rectangle, leaving Windows in charge of the drag. [Windows sizing messages](https://learn.microsoft.com/en-us/windows/win32/winmsg/wm-sizing)
6. Engine source changes invalidate the old session. While a window is snapped, minimized, maximized or fullscreen the latest requested size waits for restoration. Snap detection uses the Windows arrangement query. [Windows arrangement query](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-iswindowarranged)
7. The reviewer approved the original window contract before implementation. The first build sampled two pixels inside each side and missed one black row on an odd-sized window. The supplemental check measures the actual outermost side pixels and keeps the original criteria intact. The existing chrome unit test also gained a check that the empty Open button clears the dock at the minimum touch size. [Outermost-pixel criteria](../../../tests/acceptance/LOCAL-WINDOW-ASPECT-OUTER-PIXELS.md)
8. Coded dimensions alone give the wrong window shape for nonsquare pixels and metadata rotation. The visible tests include both on the same file and check actual picture colors. A separate null-output experiment exposed a rotation-filter difference with that combination. [Runtime measurements](report.json)

Use the pinned tool directory and the verified local runtime. The GUI observer generates its own material in a private directory. [Observer](../../../tests/native/Test-LocalWindowAspect.ps1)

```powershell
.\scripts\Build-Phase0.ps1 -ToolRoot $tools -BuildDirectory $build -Configuration Release
$stage = .\scripts\Install-LocalPlayer.ps1 -BuildDirectory $build -MpvPath $mpv -InstallDirectory $private -ProjectShortcut (Join-Path $private 'aspect.lnk')
.\tests\native\Test-LocalWindowAspect.ps1 -Executable $stage.Executable -BinDirectory $ffmpegBin -PrivateDirectory $private
```
