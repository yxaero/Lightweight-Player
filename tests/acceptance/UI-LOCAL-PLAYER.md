# Local desktop player preview

An independent reviewer approves these acceptance criteria before implementation. They cover a local Windows preview. Release and distribution decisions require separate owner approval.

| ID | Action | Expected result |
| --- | --- | --- |
| UI-01 | Launch without a file, then open a generated local video through the player. | An operable empty window becomes a playing video with advancing time. A file-open failure leaves the player usable and explains the failure. |
| UI-02 | Inspect the playing window. Use its title area and window controls. | Title and close controls sit inside the playback surface. The window can be moved, toggled into and out of fullscreen, and closed through its own controls. |
| UI-03 | Pause, resume, seek, and change volume through displayed controls. Repeat supported transport actions with documented keys. | Playback, elapsed time, seek position and volume reflect the requested changes. Controls return after hiding and remain usable with the keyboard. |
| UI-04 | Check the decoder control while playing a generated file. Select software decoding, then request hardware decoding. | The control identifies the current video codec and observed decoding mode. The player distinguishes requests from actual decoder selection and reports fallback, unavailable information or failure honestly. |
| UI-05 | Inspect the camera and codec maintenance entry points. | The camera command is reachable through Ctrl+W and Ctrl+J per the [keyboard map](../../docs/KEYBOARD_SHORTCUTS.md). Opening a camera requires an explicit user action. Ctrl+Shift+W closes the current source. Any shipped codec update flow identifies and verifies its local package before activation. |
| UI-06 | Close the player after testing playback. | The player exits and releases its managed playback process. Test evidence uses generated media and omits private footage and device identifiers. |

Record build, fixture, actions and observed results for each exercised check. Use PASS, FAIL, NOT_TESTED, SKIPPED or BLOCKED and identify unexercised assertions explicitly. Owner hardware, power, accessibility and release sign-off remain separate gates.
