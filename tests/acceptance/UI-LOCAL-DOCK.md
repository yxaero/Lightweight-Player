# Stable player dock on launch and source changes

Independent preimplementation acceptance for the owner's launch-to-playback layout issue. Use the actual production window and generated media. Compare signed client-relative screen rectangles at fixed window size, DPI and input modality. The existing [overlay](UI-LOCAL-OVERLAY.md) and [touch](UI-LOCAL-TOUCH.md) contracts continue to apply.

| Check | Action and expected result |
| --- | --- |
| DK-01 | Launch with no source. Open a generated video through the native file picker, pause, close the source and reopen it. When visible, the dock stays compact and centered at the bottom throughout idle, opening, playing, paused and source changes. At the same viewport and modality its rectangle and matching control hit rectangles stay fixed within one physical pixel. Collect the opening transition as well as steady-state samples. |
| DK-02 | Repeat at a smaller supported window size and open a source with a different codec/profile text width. Read the active codec and mode from the button and the complete name/profile from its details. The dock and hit targets remain stable within each viewport, and long text does not overlap adjacent actions. |
| DK-03 | Exercise a transport control and close/reopen the source with touch mode active. Touch targets retain the established enlargement and remain stable through the source transition. Actual mouse movement restores the compact mouse form. Verify source-dependent enablement, playback hover/reveal and accessible control names remain functional. |

Record the build, size, DPI, before/after rectangles and actual control actions. Report any transient state that could not be sampled separately. Physical touchscreen feel and release approval remain owner gates.
