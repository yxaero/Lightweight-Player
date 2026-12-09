# Independent RTMP playback and paste verification

The owner requested direct pasting of a copied streaming address in the Windows player. The acceptance criteria were recorded before implementation. All media in this review was generated on the XPS. [Frozen criteria](../../../tests/acceptance/LOCAL-RTMP-PASTE.md) · [Desktop observations and executable identities](ui-input.json)

| Case | Result | Observation |
| --- | --- | --- |
| Open URL | PASS | Ctrl+U opened the production player's editor. Entering the address left the one-client localhost publisher listening. Submitting it produced both the known red and blue scene while the publisher's TCP connection remained established. |
| Close the live source | PASS | Ctrl+Shift+W closed the connection on the first publisher. The production player exited normally. |
| Ctrl+V opens immediately | PASS | The desktop observer kept the real UI, shortcut registry and playback runtime. Its only substitutions were an isolated settings directory and bounded synthetic clipboard text. Leaving the fixture text available at startup did not connect. Explicit Ctrl+V produced both known colors with no confirmation panel. |
| Invalid paste during playback | PASS | After pasting synthetic unsupported text, the player continued to present both expected scenes from the existing RTMP connection. |
| Paste another stream | PASS | Changing the fixture text alone did not consume the second listener. After Ctrl+V the first connection closed, the second connected and both generated colors were visible from that source. |
| RTMP to direct HTTP MP4 | PASS | Pasting a direct HTTP MP4 address released the RTMP source, completed exactly one 4,291-byte request and displayed the independently generated green picture. |
| Address redaction | PASS for observed sinks | During production URL-panel playback and observer paste/replacement, the main title and the running codec child's command line contained neither the generated stream key nor the RTMP URL. Other processes and owner storage were outside the inspection. |

The desktop results used Windows keyboard input and one-pixel foreground observations restricted to the identified player. The playback runtime hash was `3EA89FE7A4284B25DFF3C72E1BDE83E27324C90CFC4A074FE679293D19EE7C85`. The owner allowed shared-clipboard testing when empty. A count-only check found it occupied. Its contents were neither read nor changed. [Desktop verifier](../../../tests/native/Test-LocalRtmpPaste.ps1)

The first synthetic desktop observer could not start its shortcut profile because it reused a test settings provider restricted to a different executable name. This was corrected in the test-only provider and the complete six-case desktop suite was rerun. The shipped player hash remained identical. [Test-only input provider](../../../tests/native/rtmp_fixture_clipboard.cpp)

## Real Windows clipboard

The XPS's separate test login could create a new non-visible window station using the unnamed, create-only Windows API. Before opening its clipboard, the test verified that the station name differed from the original station and that Windows reported it non-visible. The normal and ASan builds of the clipboard test both passed on that login. Real Windows `CF_UNICODETEXT` containing a single copied link with padding and a final newline returned the expected address. Stale clipboard selection, two pasted lines and oversized content were rejected. The first reader rejected one valid trailing newline; the production fix was confirmed by rerunning both builds. [Reader test and machine results](private-clipboard.json) · [Independent test](../../../tests/native/test_player_rtmp_clipboard.cpp)

Two separate instances of the exact shipped player then used that private clipboard. In the first instance, Ctrl+U followed by Ctrl+V filled the native edit field with exactly the generated address. The editor stayed open with no decoded video. In the second instance, Ctrl+V on the empty picture connected to the same one-client origin and the H.264 decoder badge appeared. A separate observer detected an established TCP connection on the publisher port. The private desktop used directed Windows keyboard messages on attached thread input queues. The foreground desktop checks above used Windows input injection and observed the decoded picture colors. [Private UI verifier](../../../tests/native/rtmp_station_input.hpp)

To reproduce the private UI test, stage the stock Release `Lightweight Player.exe` with its locked `runtime/mpv.exe`. Start `tests/native/Start-RtmpTestStream.ps1 -BinDirectory <pinned-ffmpeg-bin> -Marker generatedPrivate` on the same machine and leave its process alive. In the test login set `LP_RTMP_TEST_PORT` to its returned port and `LP_RTMP_TEST_PLAYER` to the absolute staged EXE path. Run `test_player_rtmp_clipboard.exe --live`, then stop the generated origin. An existing window station or a denied creation returns the test's skip code. [Microsoft window-station naming and create-only behavior](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-createwindowstationw)

The independent checks exercised loopback RTMP and a direct HTTP MP4 on one Windows build. External service behavior, the owner's own streaming addresses and the full set of system socket or persistent storage locations were outside these checks.
