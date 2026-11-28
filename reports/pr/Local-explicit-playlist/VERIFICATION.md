# Explicit local playlists in the Windows preview

Open several local files with Ctrl+O, the File menu, a shell drop or quoted launch arguments. The player uses their supplied order. Ctrl+P opens the playlist inside the video window. Opening a single file restores the existing natural folder order. This LOCAL-001 change covers PLAY-06 and the playlist portion of UI-02. [Requirements](../../../docs/PRODUCT_SPEC.md#45-previousnext-file-and-playlists) · [Frozen acceptance](../../../tests/acceptance/LOCAL-EXPLICIT-PLAYLIST.md) · [Builds and status](report.json)

The integrated Release `50BA8AFD` passed all seven Windows GUI groups, including navigation in both shortcut presets. Across 124 observations, the observer confirmed the generated picture and embedded title 73 times. The maximum observed wait for a picture was 3.198 seconds. Digests and last-write times agreed for all nine generated inputs. [Integrated GUI receipt](gui-integrated.json)

| Gate | Status | Evidence |
| --- | --- | --- |
| G0 | PASS | The combined Release and Debug/AddressSanitizer builds each passed 27 native checks and skipped the isolated clipboard check. Both configurations passed the folder worker and filename ordering tests. The worker receipt records formatting and static analysis. [Build records](../Local-resume/report.json) · [Worker results](worker.json) |
| G1 | BLOCKED | Generated-media integration and native control checks passed on the XPS. External renderer debug/live-object evidence and isolated clipboard coverage remain open for the broader preview. [Integrated GUI](gui-integrated.json) · [Control results](panel.json) |
| G2 | NOT_TESTED | Physical touch, screen-reader operation, cross-monitor DPI transitions and owner milestone review require their own runs. |
| G3 | BLOCKED | The preview still requires private-distribution licensing, an approved codec package, recipient installation and owner sign-off. [Codec package audit](../Local-codec-install/bundle-audit.json) |

## Player observations

Both Releases used pinned runtime `3EA89FE7` on Windows x64 10.0.26300.0. The earlier Release `5650D325` produced 66 independent title-and-picture confirmations. One later test of that older build recorded a missing picture in the Editor preset. [Earlier GUI receipt](gui.json) · [Integrated rerun](gui-integrated.json)

| Case | Integrated result | Observation |
| --- | --- | --- |
| DROP-CALIBRATION and LIST-OPEN | PASS | Native picker results, quoted arguments and shell drop preserved their supplied order, including a Unicode filename and two files with the same basename in different directories. Cancel retained the current file and sequence. |
| LIST-PANEL | PASS | The panel fit inside the restored and fullscreen player. Browsing retained playback of the active file. Enter and a real double-click played distinguishable files with the same name. Escape closed the panel first and restored playback-surface focus. |
| LIST-NAV | PASS | Next/previous, including a held key, moved once. At both ends the unavailable direction was disabled. With whole-file repeat off, each tested file stayed at its own EOF until deliberate navigation. |
| LIST-REPLACE | PASS | Ordinary single-file open restored an omitted natural neighbor. Folder mode excluded a proxy, XML and a nested movie. A missing explicit item left playback intact with visible feedback. Rapid replacement and close superseded pending work. |
| LIST-INPUT | PASS | Invalid manifest, text, directory and junction inputs retained the current source. Mixed input kept eligible files in order. Both over-limit batches preserved the previous list and displayed the error. |
| LIST-PRESETS | PASS | Both isolated preset routes played the expected destination after held Page Down. On the earlier Release one run passed both routes and another failed in Editor when the selected row had no matching picture or title within 6.5 seconds. The integrated rerun kept the same deadline. [Prior observations](gui.json) · [Integrated observations](gui-integrated.json) |

The worker accepted exactly 4,096 entries and 524,288 UTF-16 path units at their respective boundaries. It rejected each one-over input without publishing a partial list. Native UI Automation exposed the playing marker on the second item and the independent browse selection on the third. Row rectangles measured 44, 66 and 88 pixels at requested layout DPI 96, 144 and 192. [Worker evidence](worker.json) · [Control evidence](panel.json)

## Self-review

1. Explicit input order takes precedence while the sequence is open. The existing single-file and folder contracts continue to apply when the user opens one file or a folder. [Folder acceptance](../../../tests/acceptance/LOCAL-FOLDER-NAV.md)
2. NTFS junctions were exercised. Windows denied creation of the optional file and directory symbolic-link fixtures. The tests used a software-generated shell drag and a real pointer double-click. Physical touchscreen and assistive-technology use remain open.
3. An invalid batch, failed revalidation or missing item preserves the current source. Mixed input omits rejected entries and reports the omission. External playlist parsing and network loading lie outside this change.
4. The UI collects a bounded file selection. A worker validates local media and rechecks the chosen file before activation. The playback engine receives the selected file through its existing asynchronous path.
5. Along with the entry and path-storage caps, the worker keeps one active request, one replaceable pending request and one completion. The native control displays the validated list on request.
6. Replacement and close invalidate older work. Tests interleaved explicit, direct-entry and folder requests. On a supported generated junction the worker also rejected traversal through a reparse ancestor. [Filesystem cases](worker.json)
7. The independent acceptance text preceded the production changes. An early shell-drop observer read its own UTF-8 data using Windows PowerShell's default encoding and changed a generated Greek filename. After the reader selected UTF-8 explicitly, an independent OLE target verified the exact dropped names and order through DragQueryFileW. The product assertion and frozen criteria were retained. [Calibrated run](gui.json)
8. A selected row alone cannot establish which file actually played. The playlist observer also checked the generated title and rendered color. The earlier Editor preset failure shows why those checks are independent.

## Reproduction and review

Use the configured Windows build and a fresh generated profile. Run `ctest --test-dir <build> -R "player_(folder_scan|navigation_names)" --output-on-failure`, then `cmake --build <build> --target test_player_playlist_panel` and run `<build>/test_player_playlist_panel.exe`. For the full player, run the playlist observer with the built launcher, pinned diagnostic binaries, a fresh private run directory and the disposable preset observer. The required parameters are declared in the [GUI runner](../../../tests/native/Test-LocalExplicitPlaylist.ps1). The receipts bind exact binaries, fixtures and results. Independent milestone review and owner approval remain open.
