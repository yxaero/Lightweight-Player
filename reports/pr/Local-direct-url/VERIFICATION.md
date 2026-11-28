# Open a direct MP4 address

**Ctrl+U** and **Menu → Open URL** open the same in-canvas address field. Opening the field leaves the current source playing. Submitting an address replaces it. The player downloads one HTTP(S) response to a temporary local file, checks the MP4 container and starts the existing renderer. If a server redirects, the player asks for the final direct address. [Independent acceptance contract](../../../tests/acceptance/LOCAL-DIRECT-URL.md)

## Verification on the XPS

The final Release and Debug/AddressSanitizer builds each passed 29 native tests. The isolated Windows clipboard test was skipped. Two separate build directories produced the same Release player. The five-minute parser run exercised over 6.1 million generated inputs. These are local preview results. Full-player graphics diagnostics, positive trusted HTTPS playback and owner release acceptance remain open. [Machine and build evidence](report.json)

| Case | Observation |
|---|---|
| Playback and seek | Two separately identifiable generated movies advanced on the visible canvas. The reviewer checked the picture reached by a seek after shutting down the server. [Visible player observations](gui.json) |
| Cancellation and replacement | On a held response the test server saw the connection close after cancellation, source replacement and player exit. The completed temporary file matched the generated source byte for byte while playing. A generated local file and an unrelated temporary sentinel survived. [Release and ASan engine checks](engine.json) |
| Trust and rejection | A redirect received no follow-up at its destination. A generated, untrusted loopback HTTPS certificate produced the Windows secure-connection error before any HTTP payload or staged file. Successful playback from a trusted HTTPS source still needs a suitable fixture. [Machine results](report.json) |
| Duration and size | A held response exercised the 30-second deadline. With no length header, the server sent 67,108,865 bytes. An independent read handle showed the temporary file stayed at 67,108,864 bytes when the player reported the error. [Visible player observations](gui.json) |
| Privacy | The reviewer checked a generated query token against the window title, inspector, renderer invocation, staged filename and disposable settings. Ordinary local playback made zero connections to the monitored listener. External connections across the entire system, human IME, physical touch and clipboard paste require separate checks. [Visible player observations](gui.json) |

## Concurrent saved positions

During the full ASan suite, a generated four-process saved-position test lost a write. The same test failed in four of ten runs on the preceding build. The writer had a valid settings epoch. Windows returned access denied when it tried to replace the settings file while another process held a normal read handle allowing deletion. The failed write left the previously committed file in place. [Native observations](report.json) · [Existing resume contract](../../../tests/acceptance/LOCAL-RESUME.md)

The player now flushes the new settings file and publishes it using Windows' extended rename operation. Independent tests on the XPS verified that an existing reader still saw the exact old bytes, a new reader saw the complete new settings, and four writers retained all 32 updates. A reader that explicitly denied replacement still protected the previous contents. The original test also passed 30 times in Release and 30 times under ASan. Filesystems without extended rename support use the prior same-directory operation and have separate coverage needs. [Before-and-after checks](resume-atomic.json) · [Repeated writer tests](../Local-resume/writer-stress.json)

## Repeating the checks

Build Release and Debug/ASan with `scripts/Build-Phase0.ps1`. Build `resume_ui_observer` and `test_player_direct_url_engine` explicitly. Stage the observer with `tests/native/New-LocalSettingsObserver.ps1` and place the matching shipping executable alongside it. Use private output directories and generated media for these commands.

- Run `tests/native/Test-LocalPresentedRange.ps1` with the staged observer, pinned FFmpeg directory, `-VideoOnlyControl` and the `DIRECT-ENTRY,DIRECT-HTTP,DIRECT-REJECT,DIRECT-REDIRECT,DIRECT-BOUNDS,DIRECT-CANCEL,DIRECT-PRIVACY,SOURCE-INTEGRITY` selection.
- Run `tests/native/Test-DirectUrlEngine.ps1` with the Release build directory, staged shipping executable, pinned FFmpeg directory and private output directory.
- Run `tests/native/Test-DirectUrlCertificate.ps1` with the Release build directory and a private output directory. It creates a short-lived loopback server certificate. Windows keeps its usual trust settings.
- The `player_direct_url` CTest exercises the production transport. `test_player_direct_url.exe --fuzz-seconds 300` runs generated URL and MP4 parser variations for five minutes.

## Self-review

1. This change covers the explicitly submitted direct-file portion of NET-01/02, AC-12/16 and SEC-AC-01. [Network requirements](../../../docs/PRODUCT_SPEC.md#11-network-and-streaming-playback)
2. The project still needs trusted HTTPS playback, progressive/range and live streams, other network protocols, a full privacy audit and owner acceptance. [Traceability](../../../docs/TRACEABILITY.md)
3. Fetch, validation and playback failures use address-free messages. The renderer receives the completed local file. Submitted URLs and media titles have no role in selecting a decoder.
4. The transfer runs off the UI thread. The engine handles completion, replacement and cancellation on its worker. Native edits retain the ordinary Windows text-input path.
5. The address limit is 8,192 characters. The loader bounds each read at 64 KiB, the body at 64 MiB, and the MP4 movie metadata at 4 MiB. It accepts a single complete, supported video file with local sample references and conventional sample tables.
6. Source replacement cancels the old generation. A held file handle keeps the accepted bytes available during playback and requests deletion on close. Network sources do not enter saved-position history.
7. The independent acceptance contract was written before the feature. New, generated-only observations cover the engine and normal UI. The acceptance contract hash is recorded with the results.
8. The narrow MP4 container checks can reject valid video files with unsupported track or box layouts. The preview also requires a direct connection to the specified host. Milestone and release approval remain with the owner.
