# Interrupted direct MP4 downloads

When a direct MP4 download loses its connection partway through, the player can ask for the missing bytes. It needs the original total length, advertised byte-range support and a strong ETag identifying the file version. The in-canvas panel shows **Reconnecting download…** and keeps **Cancel** available. Playback starts after the entire MP4 has been validated. [Acceptance criteria](../../../tests/acceptance/LOCAL-DIRECT-URL-RECOVERY.md)

The player sends another GET to the same address with the accepted byte offset and the original ETag. It appends the reply only when its status is 206, its validator matches, and the range covers the expected offset through the last byte of the original file. If the server returns a different version or sends a full replacement, the player drops the partial copy and offers a fresh open. [HTTP conditional range semantics](https://www.rfc-editor.org/rfc/rfc9110.html#section-13.1.5)

## XPS verification

Release and Debug/AddressSanitizer each passed 29 native tests and skipped the isolated Windows clipboard test. Both exercised 38 generated transport cases. In the two-interruption case, the server observed continuations at bytes 65,536 and 131,072, and the test compared all 262,710 bytes of the result with the original. Two separate offline build trees produced the same Release executable. [Native checks](native.json) · [Build identities](report.json)

| Check | Evidence |
|---|---|
| Complete file after a disconnect | Generated fixtures allowed the native test to compare the returned bytes and the visible observer to compare a staged-file digest, advancing pictures and a seek with the server stopped. [Native tests](native.json) · [Visible playback](gui.json) |
| Identity and limits | Checks cover changed validators, ambiguous or inconsistent lengths, invalid ranges, full responses to range requests, ordinary HTTP errors, both retry slots, exhaustion and the original deadline. [Native tests](native.json) · [Visible playback](gui.json) |
| Cancel, replacement and exit | The observer checked cancellation during backoff, cancellation of a held reply and subsequent source changes. Existing direct-file lifetime tests ran with the Release and ASan engine hosts. [GUI results](gui.json) · [Build and engine results](report.json) |
| Privacy and TLS | The fixture compared query and validator equality in memory. Published receipts omit their values. The existing untrusted HTTPS server also exercised the final binary. Trusted HTTPS recovery, proxies and process-wide socket inspection require separate evidence. [GUI results](gui.json) · [Trust check](report.json) |

One intermediate build accepted an unsupported HTTP transfer coding when the response omitted its length and the bytes resembled an MP4. The final build rejects that reply before appending its body. A positive control verified that an actual chunked suffix still reconstructs the file correctly. [Before-and-after results](native.json)

On another combined run, an ordinary close took 12.862 seconds against a seven-second limit and a separate rejection check saw no request at its listener. Both checks passed individually on that build. All seven preceding direct-file cases then passed in fresh profiles on the final build. The cause of the earlier observations remains open. [Visible-run history](gui.json)

## Repeat on Windows

Build Release and Debug/ASan with `scripts/Build-Phase0.ps1` and the pinned offline toolchain. CTest runs the direct URL regressions in both configurations. The native executable also supports `--recovery-only` and `--fuzz-recovery-seconds 300`.

For visible checks, build `resume_ui_observer`, stage it with `tests/native/New-LocalSettingsObserver.ps1` and run `tests/native/Test-LocalPresentedRange.ps1` with the staged observer, pinned FFmpeg directory and a private output directory. Use `-VideoOnlyControl` and `-Only 'RECOVER-PLAY,RECOVER-REJECT,RECOVER-LIFETIME,RECOVER-TIME,SOURCE-INTEGRITY'`. Use a separate ordinary direct-file run to exercise the preceding URL acceptance contract. [Original direct MP4 checks](../Local-direct-url/VERIFICATION.md)

## Self-review

1. The change implements part of NET-02 and AC-12 for an explicitly opened HTTP(S) MP4. The roadmap still tracks network seeking, progressive presentation and live sources.
2. Loopback on the XPS exercises ordinary Windows networking and player commands. Public-network performance, trusted HTTPS playback, physical accessibility and distribution remain unverified.
3. A server must confirm the same representation. A terminal reply, absent prerequisites or a failed continuation produces address-free feedback. The existing MP4 admission and renderer restrictions still apply to the assembled file.
4. The fetch worker waits for the network and backoff. A single event lets the engine publish the recovery state to the panel and canvas. Commands and completion have precedence over a pending status update.
5. There can be three GETs in total. The two retry delays are 350 ms and 700 ms. All attempts share one 64 MiB file budget, a 30-second monotonic deadline and one temporary file. Each outstanding read buffer is at most 64 KiB.
6. Each request owns its callback context through closure. Only successfully written bytes count toward a continuation offset. Cancel, replacement and exit terminate the old generation. Failed transfers release their temporary files.
7. The independent reviewer froze the supplemental criteria before implementation. New generated tests exercise the real WinHTTP fetcher and normal UI. The original protected direct-file contract retains its existing assertions.
8. Eligibility is intentionally conservative. The player requires an ASCII strong ETag and a complete suffix with a consistent total. A service that streams live data, omits a validator or ignores range requests needs a different playback path. [Scope and remaining gates](../../../docs/TRACEABILITY.md)
