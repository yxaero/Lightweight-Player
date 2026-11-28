# Actual-size viewing in the local Windows player

The Framing menu and Z toggle between the fitted picture and its centered display size. The verification covers LOCAL-001, PLAY-10 and AC-09. The protected acceptance criteria were approved before implementation. [Criteria](../../../tests/acceptance/LOCAL-ACTUAL-SIZE.md) · [Build and native test records](report.json)

On the Dell XPS at 175% scaling, a 320×180 calibration clip occupied exactly 320×180 physical pixels in both a 1680×945 client and a resized 1618×910 client. On the earlier launcher the first ruler edge stayed 63 pixels from the left after pressing Z, as expected for a fitted 5.25× image. On the revised launcher that edge moved to 12 pixels from the left of the original-size picture, matching the independent software decode. A second 2560×1440 clip kept its native ruler spacing on both axes while the viewport cropped the picture. [Physical measurements and source digests](gui.json)

| Gate | Status | Evidence |
| --- | --- | --- |
| G0 | PASS on the cumulative seek-history build | The 1:1 builds passed 23 native tests each. The cumulative build passed 24 in each configuration plus pinned formatting and static analysis. The isolated clipboard test skipped. [Build receipts](report.json) · [Cumulative checks](../Local-seek-history/report.json) |
| G1 | BLOCKED | All four actual-size groups passed on both builds. Existing global renderer/debug evidence and isolated clipboard coverage remain outstanding. |
| G2 | NOT_TESTED | This local Windows viewing test sampled one SDR desktop. |
| G3 | BLOCKED | Reproducible runtime distribution, clean-recipient validation and owner approval remain open. |

| Test | Layer and result | Observation |
| --- | --- | --- |
| PIXEL-MAP | L2 PASS | The small picture was centered and the large picture cropped about its center. All visible interior ruler transitions matched reference positions within one physical pixel. The paused transport and restored window stayed fixed through each toggle. |
| PIXEL-RESIZE | L2 PASS | A real Framing-menu click enabled actual size. An edge drag changed the viewport, retaining the original physical extent and pitch. Z and Ctrl+0 restored fit and cleared the menu check. |
| PIXEL-FRAMING | L2 PASS | The ordinary zoom increased scale by the existing quarter-stop increment. A pan moved the measured markers 129 pixels. Z recentered them. Repeated pans at actual size reached the expected image boundary and Ctrl+0 restored fit. |
| PIXEL-SOURCE | L2 PASS | The second source opened centered at fit. The menu check cleared on replacement and the action became unavailable after close. |
| Existing fit/perimeter | L2 PASS | Release also passed all 20 existing groups. These include an anamorphic rotated source, 2560×1920 material, resumed sizing after a physical drag, all four edge midpoints at zero through two pixels inset, and source integrity. [Regression receipt](gui.json) |
| Integrated seek-history Release | L2 PASS | Launcher AEE72DBD passed all four actual-size groups with the same pinned runtime. [Integrated receipt](gui.json) |

## Self-review and handoff

1. The standard command registry, both key presets and the Framing menu select the same view. The player sets the pinned renderer’s unscaled display mode and uses its observed state for the checked item.
2. The captured native-size sources had square pixels. Nonsquare pixels, metadata rotation, multiple displays, HDR and physical touch have separate test scope. The existing fit regression included rotation and nonsquare pixels.
3. The player uses the established fit mode on open. The action becomes available after the renderer reports video dimensions. A rejected scale-mode change surfaces an error.
4. The player sends view changes to the existing engine thread. Painting and normal playback have no added readback or calibration work.
5. View updates coalesce in the bounded command queue. Actual size adds one scale mode to the existing zoom and pan state.
6. Source replacement cancels pending work by generation. Viewport changes clamp native-size panning. The generated sources, private raw measurements and launcher processes belong to the test run.
7. The actual-size criteria supplement the existing framing contract. The observer was added as an opt-in mode of the window-aspect test. It compares independent decoded RGB transitions with physical desktop centerlines and checks ownership of the sampled screen coordinates.
8. Treating DPI-scaled logical units or a requested engine property as direct pixel evidence could hide an incorrect scale. The pre-change negative control and both physical dimensions distinguish those errors. The first Debug launch lacked its sanitizer runtime on PATH. The repeated run with the pinned runtime passed all four groups. [Full receipts](gui.json)

Run these commands in an interactive Windows session with a staged preview, pinned FFmpeg tools and a private output directory. For Debug, add the matching LLVM-MinGW runtime directory to the launching process’s PATH. Independent project review and owner sign-off remain pending.

```powershell
.\tests\native\Test-LocalWindowAspect.ps1 -Executable $stage.Executable -BinDirectory $ffmpegBin -PrivateDirectory $private -ActualSizeOnly
.\tests\native\Test-LocalWindowAspect.ps1 -Executable $stage.Executable -BinDirectory $ffmpegBin -PrivateDirectory $private -PerimeterOnly
```
