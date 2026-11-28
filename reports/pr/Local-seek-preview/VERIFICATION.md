# Timeline previews in the local Windows player

This NAV-001 slice covers on-demand local preview pictures for PLAY-07 and the KB-019 release-seek interaction. The seek rail shows the requested time. Its thumbnail samples a quarter-second interval. Moving along the rail leaves the main playback clock alone until the user releases a drag. [Independent acceptance contract](../../../tests/acceptance/LOCAL-SEEK-PREVIEW.md) · [Product requirements](../../../docs/PRODUCT_SPEC.md#44-seek-previews-and-scrubbing) · [Machine and build receipts](report.json)

## Observed on the XPS

The installed Release passed 10 of 10 ordinary Windows GUI checks. The Debug AddressSanitizer build passed the same 10. Six fresh Release launches each produced the expected picture and target time on the first stationary hover. The generated Sony pair had different original and proxy colors, so the tests could distinguish thumbnail selection from playback, released seeks and PNG capture. [Independent Release observations and earlier attempts](gui.json) · [Build and test receipts](report.json)

The same Release passed all six existing folder-navigation cases and all 13 shutdown cases. The project shortcut resolved under the owner's profile to a launcher and codec with the same SHA-256 digests as the tested pair. [Regression and installation receipts](report.json)

On a paused 16-second 384 × 216 SDR video, the median time from pointer movement to the visible target time and expected color was **209 ms** across four new targets and **32 ms** across three repeated targets. All three repeated targets appeared within 33 ms. These observations meet the project's 500 ms uncached median and 100 ms cached targets for this sample. Performance on real camera footage needs separate measurement. [Visible pixel observations](gui.json) · [Product performance targets](../../../docs/PRODUCT_SPEC.md)

| Gate | Status | Evidence |
| --- | --- | --- |
| G0 | PASS | Pinned Release and Debug/ASan builds, formatting, static analysis and L1 checks. Each native suite passed 20 checks and skipped the isolated Windows clipboard integration check. |
| G1 | BLOCKED | Local decoder, GUI and sanitizer checks ran. External renderer D3D11 debug-layer and shutdown live-object evidence and the isolated clipboard run are outstanding. |
| G2 | NOT_TESTED | Formal milestone audit and physical-device acceptance remain open. |
| G3 | BLOCKED | Private sharing still requires the reproducible codec package, corresponding source and notices, clean recipient validation and owner approval. |

## Self-review

1. The local player handles mouse hover, mouse drag and touch drag using the existing seek control. The released position goes to the existing exact-seek command on the original video. The test compares original playback pixels, preview pixels and the target clock independently.
2. Physical touch, real Sony cards, display colorimetry, whole-device power and all supported hardware profiles need their respective owner checks. This work uses generated local SDR, PQ and Sony-style media. Color and geometry outside the supported preview path receive a target time without a decoded picture.
3. Each thumbnail uses a separate, short-lived invocation of the same pinned runtime. A verified Sony proxy can supply the picture after identity, cadence, timing, geometry, color and local containment checks. A rejected candidate falls back to the original where its color is supported. The card labels a verified proxy or an original used after proxy rejection. Playback, capture and release seek use the main original.
4. The UI schedules, positions and paints the preview. A worker validates metadata, starts the decoder and reads bounded output through pipes. No preview file is written to disk. Battery saver, playback buffering and recent dropped frames suppress thumbnail decoding.
5. One worker services one active and one replaceable pending request. The memory cache holds up to 64 thumbnails and 16 MiB of pixels for the current source. Output is at most 256 × 144 pixels. The helper runs below normal priority with one video decode thread and a 768 MiB process commit cap. Retiring a prior helper and waiting for output share a 2.5-second budget. Windows process creation and preliminary filesystem access can add time. Sony metadata reads use an explicit movie-box, XML and box-count budget.
6. Leaving the rail cancels pending work. Source replacement resets the cache and invalidates results from the old generation. A Windows job object limits the helper to one process and ends it when the job closes. The normal player keeps its verified executable read-locked. The helper can reuse that verification after checking the named file's Windows identity.
7. An independent reviewer approved the six acceptance groups before production edits. The scheduler unit test controls decoder completion. Separate checks use the packaged player, its real codec helper and generated clips. Earlier observer failures and final outcomes are identified in the machine-readable receipts.
8. Camera metadata varies across products. Compatibility currently requires a constrained Sony CLIP/SUB layout with supported MP4 sample tables and matching embedded material identifiers. Files with unknown transfer, rotation or anamorphic geometry can receive a time-only card. A thumbnail can represent an earlier picture within its quarter-second interval. The exact target time displayed is the release-seek destination.

The card matcher checks case sensitivity on the opened directory. If that query is unavailable, it can also accept a volume that explicitly reports case-sensitive names are unsupported. The test covers the decision matrix. Physical removable media remain an owner check. [Windows volume capability flags](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-getvolumeinformationbyhandlew)

## Reproduction

Use the pinned native toolchain and approved stock runtime in the README. Choose a private directory outside the repository for the generated test clips and receipts.

```powershell
.\scripts\Build-Phase0.ps1 -ToolRoot $tools -BuildDirectory $release -Configuration Release
.\scripts\Build-Phase0.ps1 -ToolRoot $tools -BuildDirectory $debug -Configuration Debug -AddressSanitizer
$stage = .\scripts\Install-LocalPlayer.ps1 -BuildDirectory $release -MpvPath $mpv -InstallDirectory $private -ProjectShortcut (Join-Path $private 'preview-test.lnk')
.\tests\native\Test-LocalSeekPreview.ps1 -Executable $stage.Executable -BinDirectory $ffmpegBin -PrivateDirectory $private
.\tests\native\Test-LocalSeekPreview.ps1 -Executable $stage.Executable -BinDirectory $ffmpegBin -PrivateDirectory $private -StartupOnly
```

For the Debug GUI, put the pinned LLVM bin directory on PATH and set ASAN_OPTIONS to halt_on_error=1. The folder-navigation and shutdown regressions have separate runners. [Folder verification](../Local-folder-navigation/VERIFICATION.md)

## Independent review

The independent reviewer approved this local M2 change after tracing source replacement, retry, cancellation, shutdown and the use of the original for capture and seek. They verified the final Release, fresh-start and Debug/ASan receipts. Each uncached Sony target currently rereads bounded metadata, so the next performance check for this feature is latency on a physical card. Formal milestone and distribution approval remain with the owner. [Review record](report.json)
