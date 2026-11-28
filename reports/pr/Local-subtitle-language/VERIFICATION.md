# Preferred subtitle language, language-named sidecars and image subtitle coverage

Change: preferred subtitle language (menu, saved per user, applied to embedded tracks and sidecars), `<video>.<lang>.srt` discovery, and image/forced track labels | Issue/gate: MEDIA-002 open items, local preview | Requirements: [PRODUCT_SPEC subtitles](../../../docs/PRODUCT_SPEC.md) ("selecting preferred language", "language suffixes", PGS/VobSub), draft [LOCAL-SUBTITLE-LANGUAGE](../../../tests/acceptance/LOCAL-SUBTITLE-LANGUAGE.md)

Build: pinned LLVM-MinGW 20250826 (clang 21.1.0), CMake 3.31.8, Ninja 1.13.1, Release. Player `028F81BB5BC36DC6792BB4BE4E887286033CAA0E6774306290BD820CB5BC3124`. Local-settings observer `0F30F0E358C7022D6EF5FD1F4A28A5FFEFCD2D650F41D51C0C3F5F8A01C30E70`. Original-tree control observer `7445888B…C47E`. Runtime mpv `3EA89FE7…7C85`. Test script `E242F04A…A5BE`. Windows 10.0.26300.

**Process note.** The owner asked for this ("go") after I suggested it as the next item. The acceptance file is an implementer **draft** awaiting independent approval. No protected acceptance file was changed. One existing unit test constrained the design: it builds `MediaTrack` positionally, so the new field was appended with a default initializer instead of editing that test.

| Gate | Status | Evidence / reason |
|---|---|---|
| G0 | BLOCKED | Static analysis was outstanding for this historical build.  Release build with warnings as errors; clang-format applied to every changed file. CTest 30 passed, 1 skipped (`player_frame_clipboard_isolated`, unchanged), including the new `player_subtitle_language`. ASan not rerun. |
| G1 | BLOCKED | Only the listed draft cases were exercised.  `Test-LocalSubtitleLanguage.ps1` 6/6 on the fixes build. The original control fails both preference cases ([run-original-control.json](run-original-control.json)). SL-05 (menu path) and SL-07 at GUI level are NOT_TESTED; SL-07 is covered by unit tests. |
| G2 | NOT_TESTED | Real discs, real forced-track material, owner UX. |
| G3 | NOT_TESTED | — |

| Test ID | Layer / build | Status | Expected vs observed | Log |
|---|---|---|---|---|
| Unit: `test_player_subtitle_language` | L1 | PASS | Tag validation rejects spaces, path characters, dots and over-long tags. ISO 639 aliases: `en-US` → en-us,en,eng; `chi` → chi,zh,zho. slang value `ja,jpn`. Matching `jpn`~`ja`, `ger`~`de`. Sidecar names in order. Track language, "image" and "forced" labels. Exact-name discovery in a temporary folder: no preference → `clip.srt`; `ja` → `clip.jpn.srt`; a missing language falls back to `clip.srt`; an empty language file is rejected. | CTest |
| SL-01 | L2 fixes | PASS | English default (box top-left) + Japanese (box top-right) PGS tracks. No preference: TL 4585 / TR 0. `ja` preferred: TL 0 / TR 4585. | [run-fixes.json](run-fixes.json) |
| SL-02 | L2 fixes | PASS | `en` preferred with an `eng` track shows English: TL 4585 / TR 0. The `ja`↔`jpn` equivalence is exercised by SL-01. | run-fixes.json |
| SL-03 | L2 fixes | PASS | `clip.srt` (bottom-left) + `clip.ja.srt` (top-right), `ja` preferred: TR 469 / BL 0. | run-fixes.json |
| SL-04 | L2 fixes | PASS | No preference: BL 399 / TR 0. `en` preferred with no English sidecar: BL 399 / TR 0. | run-fixes.json |
| Control | L2 original | FAIL as expected for SL-01 preferred and SL-03; PASS for the unchanged-behaviour cases | The preference is ignored. | run-original-control.json |
| SL-06 image rendering | L2 fixes and original | PASS | PGS (hand-built `.sup`; ffmpeg's decoder independently draws the box at the same place), DVD and DVB in MKV. Player pixel at the box: white while shown. PGS returns to the background after its end time on both builds. The converted DVD/DVB tracks stay on screen after 5 s in both the player and ffmpeg's reference: a conversion artefact (unbounded duration), not a player defect. Labels: unit test only. | console output |
| SL-05 menu | — | NOT_TESTED | The menu was not driven through automation. The preference was set through the same registry value the menu writes. | — |

## What changed

- `subtitle_language.hpp` (new, pure):
  - Validated lowercase tags.
  - ISO 639-1/2 equivalents for 30 common languages.
  - The runtime `slang` value.
  - Exact sidecar names.
- `local_file.hpp`:
  - `openSubtitleSidecar` tries `<video>.<alias>.srt` for the preference, then `<video>.srt`, using the existing bounded, redirect-checked open.
  - It never lists the folder.
- `engine.cpp/.hpp`:
  - `setSubtitleLanguage()`.
  - The preference is captured per opened source and applied as `slang` before `loadfile`.
  - A language-named sidecar is selected over an embedded track in another language, unless the user already chose a track.
- `audio_controls.hpp`: tracks keep a validated `language`, and labels note "image" (PGS, DVD, DVB) and "forced".
- `main.cpp`:
  - Subtitles → Preferred language: File default, the Windows display language, the languages in the open source.
  - The choice is saved as `SubtitleLanguage` under the existing per-user key and applied at startup.
  - Choosing a language selects a matching track in the open source at once.

## Self-review

1. MEDIA-002 open items: preferred language, language suffixes, image coverage.
2. Not run: the menu path (SL-05), ASan, real discs and real forced-track material.
3. No fallback beyond the file default. An invalid saved value is ignored.
4. No blocking work. Sidecar discovery opens at most 4 exact names on the existing engine path.
5. Bounds: tags of 16 characters or fewer, 40 language menu entries, at most 4 sidecar opens.
6. Rejected names use the existing bounded subtitle open.
7. No protected test changed. New tests: `test_player_subtitle_language.cpp` and `Test-LocalSubtitleLanguage.ps1`.
8. Likely review points:
   - The test changes a per-user registry value shared with the normal player, saved and restored around the run.
   - `slang` relies on the runtime's matching beyond the supplied aliases.
   - Forced-only behaviour follows the runtime's defaults.

## Review handoff

```powershell
cmake --build <build> ; cmake --build <build> --target resume_ui_observer
$o = tests/native/New-LocalSettingsObserver.ps1 -BuildDirectory <build> -Runtime <build>/runtime/mpv.exe -PrivateDirectory <private>
tests/native/Test-LocalSubtitleLanguage.ps1 -Executable $o -BinDirectory <ffmpeg-bin> -PrivateDirectory <private>
```

Reviewer verdict pending; no self-approval.
