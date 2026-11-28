# Manually selected WebVTT, ASS and SSA subtitles

The player’s subtitle picker accepts local WebVTT, ASS and SSA alongside SubRip. The playback worker verifies the selected file, keeps it read-only through the renderer handoff and sends it to the current movie session. Automatic lookup still considers the one exact-name SRT sibling. This M3 MEDIA-002 slice covers part of SUB-01, SUB-02 and AC-11. [Product specification](../../../docs/PRODUCT_SPEC.md#91-conventional-subtitles-p0) · [Frozen acceptance](../../../tests/acceptance/LOCAL-MANUAL-TEXT-SUBTITLES.md) · [File admission](file-admission.json)

All nine GUI cases passed on the first complete feature-candidate run. The observer exercised the ordinary window, controls and playback engine from Release `5FCE0F8F` with a disposable settings-directory resolver. It recorded 18 track snapshots, 32 rendered-region observations and 21 additional SRT controls. Input hashes and last-write times remained unchanged. The prior Release `A01B4B7A` failed the picker requirement because it omitted WebVTT. [GUI results, exact binaries and prior negative control](gui.json)

After installation, the project’s **Lightweight Player** shortcut resolved to the versioned local preview with no arguments. An independent read-only check at 13:14 UTC confirmed the installed launcher and its adjacent runtime matched the tested Release and pinned runtime byte hashes. [Installation receipt](report.json)

| Gate | Status | Evidence |
| --- | --- | --- |
| G0 | PASS | Release `5FCE0F8F` and Debug/AddressSanitizer `278C501C` each passed 27 native checks and skipped the isolated clipboard check. Pinned formatting and clang-tidy completed using the build’s translation-unit compile commands. [Build, CTest and static-analysis hashes](report.json) |
| G1 | BLOCKED | The scoped file, renderer and GUI checks passed. External renderer debug and live-object checks and isolated clipboard coverage remain open for the broader preview. [GUI receipt](gui.json) · [Pinned renderer](renderer.json) |
| G2 | NOT_TESTED | Formal milestone, physical-device and owner UX review remain open. |
| G3 | BLOCKED | Private distribution still needs approved licensing, trusted codec updates, recipient tests and owner sign-off. [Package audit](../Local-codec-install/bundle-audit.json) |

## Authored appearance

At 1.2 seconds, independent readback from the pinned standalone renderer found white WebVTT glyphs, red ASS glyphs in the upper left and green SSA glyphs in the lower right. All three readbacks showed zero matching glyph pixels at 3.3 seconds. For ASS, the renderer's default `sub-ass-override=scale` produced 812 red pixels. A 1.3× size change raised the count to 1,350. Restoring defaults reproduced the initial PNG byte for byte. The generated fixtures use installed fonts. Network tracing and monitoring Windows font installation remain untested. [Renderer version, images and pixel counts](renderer.json)

| Player case | Result | What the visible player did |
| --- | --- | --- |
| TEXT-PICK | PASS | The native picker and subtitle menu selected differently named VTT, ASS and SSA files. The picture and seek position stayed on paused frame 3. Cancel preserved the selection, and playback continued. |
| TEXT-VTT | PASS | Two differently sized cues and an empty interval gave 1,615, 112 and zero sampled white pixels, matching independent SubRip references. Moving subtitles 200 ms earlier crossed the first cue boundary on the same picture. Reset restored the empty region. |
| TEXT-STYLES | PASS | The authored ASS cue produced 1,729 red samples in the upper left. The size control raised this to 2,960 and reset restored 1,729. SSA v4 produced 1,803 green samples in the lower right. Hidden and quiet-region checks passed for both. |
| TEXT-SOURCE, SIDECAR-MATCH, SIDECAR-PRECEDENCE, SIDECAR-RELOAD | PASS | Closing or replacing immediately after a load left the next movie free of stale manual tracks. VTT, ASS and SSA siblings remained manual. Exact-name SRT discovery, embedded default selection and reloading an edited automatic SRT each passed. |
| TEXT-INPUT, SOURCE-INTEGRITY | PASS | Empty, malformed, mismatched and 4 MiB + 1 inputs displayed the error and preserved the selected subtitle. An exactly 4 MiB WebVTT then rendered successfully. |

The on-screen sampler counted qualifying pixels on every third row and column. The standalone renderer used its own fixtures and PNG pixel counts. [On-screen samples and reference regions](gui.json) · [Standalone controls](renderer.json)

## Input handling

On the XPS, the Release and Debug/AddressSanitizer versions of `player_local_srt_sidecar` admitted all four generated formats, including a Unicode filename, UTF-8 WebVTT and UTF-16LE SubRip. A competing handle could neither write nor delete a file while the checked handle remained open. The worker accepted a valid file of 4,194,304 bytes and rejected the one-byte-over input. It also rejected malformed or unsupported inputs, locked files, device and network path forms and a real NTFS junction. Windows denied creation of the optional file and directory symbolic-link fixtures. [Test binaries, logs and limits](file-admission.json)

## Self-review

1. Ctrl+Shift+T and the subtitle menu use the existing picker and command registry. Manual loading supports four text formats. The exact-name SRT discovery rule and existing controls retain their earlier acceptance checks. [SRT contract](../../../tests/acceptance/LOCAL-SRT-SIDECAR.md) · [Subtitle controls](../../../tests/acceptance/LOCAL-SUBTITLE-FRAMING.md)
2. Embedded font coverage, image subtitles, full WebVTT CSS behavior, language-suffix discovery, target hardware and owner UX review have their own scope. The native filesystem check covers selection and access. Rendered appearance needs an independent pixel observation.
3. Invalid local input and an unsuccessful renderer reply produce a subtitle message. The worker records the renderer’s selected track from its actual track information. It uses the original file for decoding.
4. A playback worker reads the selected caption file and checks its text envelope. The UI opens the native chooser. Audio and render callbacks do no subtitle-file validation.
5. The worker accepts up to 4 MiB of text. It keeps one manual read handle until the correlated response and one replaceable pending picker path. The existing automatic SRT operation has its own bounded handle.
6. A source owns its subtitle operation. Replacement or close destroys that session. A deliberate track change clears a pending selection after reload. The renderer handles full cue parsing and styling.
7. The independent acceptance criteria preceded implementation. New filesystem cases cover manual eligibility and read-handle lifetime. The first standalone rendering script requested a runtime script-directory property that was unavailable. The corrected observer used its generated fixture directory explicitly and bounded every child lifetime. [File admission](file-admission.json) · [Renderer observer history](renderer.json)
8. A successful load and track entry establish neither cue visibility nor fidelity. The rendered tests must compare authored color, position, timing and empty intervals, and distinguish the pinned renderer alone from the player’s ordinary input path.

## Reproduction

Against a configured Windows build, run `cmake --build <build> --target test_player_sidecar` followed by `ctest --test-dir <build> -R "^player_local_srt_sidecar$" --output-on-failure`. For Debug/ASan, put the pinned LLVM-MinGW runtime directory on the test process’s DLL search path. Use generated media and a disposable settings directory for the ordinary player observations. The [Windows GUI observer](../../../tests/native/ManualTextSubtitleCases.ps1) defines the checks. Formal milestone and release decisions remain with the independent reviewer and owner.
