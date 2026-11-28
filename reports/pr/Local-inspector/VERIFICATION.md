# Compact video information and detailed media information

Press **Caps Lock** on the playback surface or **Ctrl+I** to see the compact view. The H/W or S/W label comes from the same playback snapshot as the decoder button. **Ctrl+Shift+I** opens selectable, scrollable details. **Tab** moves focus through the playback controls after a click or scrub. [Owner's shortcut choice](../../../docs/DECISIONS.md) · [Acceptance](../../../tests/acceptance/LOCAL-INSPECTOR-CAPS-LOCK.md)

| Test | XPS observation |
| --- | --- |
| Native snapshot, L1/L2 | Three runs opened AVC, HEVC, raw video and audio-only sources and then closed them. A temporary 960×540 RGBA image reported by the renderer during audio-only startup exposed a stale-data risk. The published video snapshot now requires a loaded video and a real playback restart. [Observed properties and fixture hashes](snapshot.json) |
| Native presentation, L2 | The detail control kept its text selection and scroll position during counter changes. Unknown source pixel format, known renderer input and actual display output appeared as separate fields. [Panel evidence](panel.json) |
| Ordinary player controls, L2 | Both presets handled Caps Lock once per press, including repeated key-downs, and Ctrl+I remained available. Tab reached the decoder after a scrub. Caps Lock left the volume slider, shortcut search and file chooser in control of their input. A custom End shortcut opened information on the surface and moved the text caret from 0 to 6 in the detail panel. [Visible controls and media evidence](gui.json) |
| Build and installation | Both native configurations passed 27 tests. The system clipboard case skipped. The installer resolved the project shortcut to the checked Release and pinned runtime. [Build and regression details](report.json) |
| Combined playback and shutdown, L2 | The earlier build passed eight playback cases and 100 A/B loops, then exceeded the seven-second exit check. On the build corresponding to the installed preview, all eight cases passed again. The observer counted 100 loops across 2,988 picture observations. All eight player processes closed in 42–217 ms and returned exit code 0. The cause of the earlier timeout remains open. [Earlier run](combined-baseline.json) · [Repeat run](combined-regression.json) |

## Review

1. This implements the locally observable portion of META-01 and the owner's Caps Lock/Tab mapping. The compact view is passive. Detailed text supports normal keyboard selection and scrolling.
2. The GUI observer used generated clips and ordinary Windows controls with a disposable settings resolver. Physical Caps Lock indicators, assistive-technology behavior on a recipient machine, and reference display or audio output require separate evidence.
3. A missing observation renders as unknown or unavailable. A container-reported image size, post-filter renderer input and negotiated display output are separate fields.
4. The inspector uses playback snapshots already available to the player. It opens no additional media decoder and adds no poll while hidden. The visible counter display is rate-limited to once per second for steady updates.
5. Metadata strings are bounded and control characters are sanitized before rendering. Hiding the panel clears the native text controls.
6. Replacing or closing the source clears old observations. Compact information preserves playback focus. Normal controls, editable fields and dialogs receive the keyboard input they own.
7. The independent inspector contract and owner-shortcut addendum preceded the implementation. Unit tests verify both presets, shortcut migration and custom aliases. The native GUI tests cover the actual rendered windows.
8. The XPS renderer can report a synthetic surface while opening a source. The audio-only and raw-video regressions check this consequence directly. Output transfer, HDR and physical adapter information still require independent measurements.

Run the pinned Release or ASan build, build `resume_ui_observer` and stage it with `tests/native/New-LocalSettingsObserver.ps1`. Run `tests/native/Test-LocalPresentedRange.ps1` with `-VideoOnlyControl -Only INFO-KEYS,INFO-MEDIA,INFO-PRESETS`, the staged executable, the pinned FFmpeg bin directory and a private output directory.
