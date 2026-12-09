# Independent RTMP and paste source review

Reviewed the 9 December 2026 Windows preview against the preimplementation [paste and live-stream criteria](../../../tests/acceptance/LOCAL-RTMP-PASTE.md). The review covered production clipboard access, input focus, shortcut migration, URL validation, runtime launch, playback controls, source replacement and error handling.

**Finding, minor.** A temporarily busy clipboard and a clipboard with unsupported text produce the same “Copy one … link” hint. If another process holds the clipboard briefly, retrying the paste is sufficient. This affects feedback for a failed read. [Clipboard reader](../../../src/player/clipboard_address.cpp) · [Command and completion handlers](../../../src/player/main.cpp)

| Area | Source observation |
| --- | --- |
| Input | The registered paste command snapshots the clipboard sequence on explicit invocation. The worker reads one bounded Unicode address, and the UI retains only the latest requested sequence. Native editing gets its normal paste behavior. Invalid text is rejected before replacing the source. [Window input](../../../src/player/main.cpp) · [Shortcut profiles](../../../src/player/shortcuts.cpp) |
| Routing | HTTP(S) MP4 retains its downloader. RTMP(S) takes the live path after checking the authority, text and UTF-8 path length. The child receives the address over its inherited IPC channel. Live opening restricts the transport protocols, forces the FLV demuxer and enables TLS verification. [URL validation](../../../src/player/direct_url.cpp) · [Engine](../../../src/player/engine.cpp) |
| Privacy | The live source's address is excluded from child arguments, the player title, resume state and the local-file reopen path. Displayed failure messages use fixed text. Live playback disables the on-disk media cache. |
| Lifetime | Source replacement increments the generation, clears queued source work and retires the previous runtime. Opening has a 20-second deadline. A second progress deadline covers a loaded live stream while playing. Live sessions expose an unknown duration, disable seeking and show the live label. |

I independently ran the Release shortcut regression executable on the XPS. It exited successfully, SHA-256 `ADAF2AF62B393F8501635897C5CE8796CAD653542DD06ACDBDA4A7881C2194D1`. I also inspected the [pinned-runtime TLS results](rtmps-certificates.json). They record zero application bytes for untrusted and wrong-host certificates and 1,537 RTMP handshake bytes for the matching test certificate. Other observations above are from source inspection. Foreground playback, clipboard and package results are recorded by the independent integration runs. [Verification](VERIFICATION.md)
