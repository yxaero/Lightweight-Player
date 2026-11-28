# Presented frames and review ranges

MEDIA-001 covers playback markers for PLAY-04 and PLAY-05 in the local Windows preview. The independent reviewer approved the picture, transition, edit and looping cases before implementation. The test oracle reads each decoded frame's timestamps using ffprobe and identifies pictures by their displayed pixels. [Acceptance contract](../../../tests/acceptance/LOCAL-PRESENTED-RANGE.md) · [Keyboard semantics](../../../docs/KEYBOARD_SHORTCUTS.md#34-range-loop-inout-trim) · [Product requirements](../../../docs/PRODUCT_SPEC.md#43-frame-stepping-and-a-b-loop)

## What passed on the XPS

The Release passed all 14 generated-media GUI groups across two runs. The first verified 11 groups, including 48 rapid step-and-marker pairs across 12 fresh player launches. Its observer lost foreground during the other three groups. A fresh run verified all three, including 100 consecutive returns to In and six additional loops with fractional frame times. The observer sampled 3,065 pictures over 92.823 seconds during the 100-cycle run, with a maximum gap of 83 ms. Every observed frame belonged to the selected interval. [Independent GUI observations](gui.json) · [Build and measurement receipts](report.json)

Pausing and marking the last ordinary picture recorded 10.160 s. Choosing **Set Out to end of file** stored 10.200 s and included the final picture on repeats. Active In edits, marker jumps and single steps were compared with ffprobe times and independently identified pictures. The tested AVC and HEVC files accepted markers, and an unsupported Matroska file preserved normal playback and explained why frame marking was unavailable. [Machine-readable results](report.json)

The same Release also passed all 39 existing regression cases for timeline thumbnails, transport, subtitles, zoom, frame capture, source replacement and closing the window. [Regression receipts](report.json)

## What the source and the player each establish

The pinned codec reports a video time, an audio time or a requested seek time depending on the state of playback. Two equal clock readings can still identify the wrong picture. In an early build, a loop edit on a visible 0.840 s picture stored 0.822 s. The same build included the excluded Out frame on a clip with fractional frame times. [Development observations](report.json)

The player binds the original local file before opening it for playback. On the first frame-marking request a background worker reads the MP4 timing tables. It can reconstruct both decode order and presentation order, including signed composition offsets and a supported edit list. On four generated files, all 96 reconstructed picture times matched the independent ffprobe reference within floating-point precision. The player checks a settled original video frame against the source timing table. An unsupported table or uncertain current frame produces a reason and preserves the existing range. [Timing controls](report.json)

Loop playback uses the verified source endpoints. The player takes mpv's microsecond IPC rounding into account at the excluded Out frame and its accurate-seek tolerance at closely spaced In frames. On a 240 fps control, a direct seek to 12.500 ms reported 8.333 ms. The seek derived from neighboring source timestamps reported 12.500 ms. The native loop is disarmed for paused frame inspection and rearmed on playback when the range is enabled. [Pinned runtime measurements](report.json)

One set of tests stalled on an audio-bearing H.264 file. The picture held at 0.360 s across several player launches. Stock mpv reproduced the stall with default WASAPI audio and null video output. An independent silent Windows shared-mode audio client observed zero device-clock movement over 3.015 seconds. On the same clip, the native paused exact-seek control reached 0.360, 0.840 and 1.280 s. The default audio route subsequently resumed advancing. Both the older and the corrected player then passed the ordinary frame-step baseline. These observations establish a separate intermittent A/V playback problem on this runner. [Failed and recovered runs](report.json)

On a repeat during the audio stall, the Debug/AddressSanitizer A/V run passed eight of 14 groups. A further A/V attempt after a successful audio-client preflight passed six of 14, with repeated step and playback stalls. The matched diagnostic used the identical compressed video and all 24 original frame timestamps in a primary fixture without an audio track. All 14 groups passed on that run. Each of the 80 marker presses during a step was correctly declined across 20 fresh processes. [Sanitizer results](report.json)

## Gates

| Gate | Status | Evidence |
| --- | --- | --- |
| G0 | PASS | The Release and Debug/AddressSanitizer builds each passed 22 native checks. The isolated Windows clipboard check skipped. Formatting and static analysis passed, and a second Release build matched the launcher byte for byte. [Build receipts](report.json) |
| G1 | BLOCKED | The external renderer's D3D11 debug-layer and shutdown live-object evidence and isolated clipboard verification remain outstanding. |
| G2 | NOT_TESTED | Physical-device and owner milestone acceptance remain open. |
| G3 | BLOCKED | The private-sharing package still needs the reproducible codec, source and notices, a clean recipient installation and owner approval. |

## Self-review

1. A/B and In/Out share one pair of endpoints in seconds. B enables a valid selection. I/O retain its looping state on a valid edit. Crossing endpoints keeps both values and suspends looping. The model represents an explicit end of media separately from the timestamp of the last picture.
2. The physical display, real camera media, audio-gap duration and whole-device power require separate acceptance. The generated Windows runs exercise the ordinary player. Range editing on moving video remains outside the verified scope.
3. The seek rail draws both endpoints. Its accessible name exposes the stored times and loop state. The Review range menu also reports the duration and offers the same commands as the keyboard.
4. Keyboard and menu commands use one registry. The input handler binds each marker press to the most recent settled picture reported to the interface. Queueing a step, seek or source change immediately invalidates that picture. The worker compares the captured time with the verified source timestamp before storing a marker. New default shortcuts respect existing custom bindings.
5. The range model stores two optional timestamps and two flags. Painting the rail needs two marker positions. One timing worker can parse up to 4 MiB of movie metadata, 128 top-level boxes, 4,096 nested boxes and 500,000 samples per source. The cached table stores one 64-bit timestamp per picture. The parser skips video and audio payloads.
6. Range state belongs to the current playback session. Clearing removes the endpoints and the active loop. Go to In and Go to Out use their individual endpoints, including when the other endpoint is missing.
7. The existing protected tests retained their original criteria. The new contract calls for 100 cycles for full AC-05 and separate evidence for moving playback and audio gaps.
8. A pending seek and an audio-only tail can both produce a plausible media clock value without identifying the video picture. The pinned player uses different clock sources at different stages of playback. The displayed-pixel checks must distinguish adjacent pictures and the excluded endpoint. [Pinned mpv playback clock](https://github.com/mpv-player/mpv/blob/bcde6b93cc/player/playloop.c#L1054-L1074) · [Pinned mpv video interval handling](https://github.com/mpv-player/mpv/blob/bcde6b93cc/player/video.c#L514-L530)

## Reproduction

Use the project's pinned native tools, approved stock mpv and ffmpeg/ffprobe. Choose a private writable directory outside the source tree. The GUI runner generates all its media and observes the ordinary player window. For Debug playback, also place the pinned LLVM bin on PATH and set `ASAN_OPTIONS=halt_on_error=1`. [Build prerequisites](../../../README.md) · [GUI observer](../../../tests/native/Test-LocalPresentedRange.ps1)

```powershell
.\scripts\Build-Phase0.ps1 -ToolRoot $tools -BuildDirectory $release -Configuration Release
.\scripts\Build-Phase0.ps1 -ToolRoot $tools -BuildDirectory $debug -Configuration Debug -AddressSanitizer
$stage = .\scripts\Install-LocalPlayer.ps1 -BuildDirectory $release -MpvPath $mpv -InstallDirectory $private -ProjectShortcut (Join-Path $private 'review.lnk')
.\tests\native\Test-LocalPresentedRange.ps1 -Executable $stage.Executable -BinDirectory $ffmpegBin -PrivateDirectory $private -Cycles 100 -TransitionTrials 12
& (Join-Path $debug 'test_player_mp4_frame_times.exe') --stress
```
