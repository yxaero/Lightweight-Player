# Single-file Windows preview

This report records the initial single-file build. The updated player and its current checksums are recorded in the [glass interface verification](../Local-glass/VERIFICATION.md).

The portable entry point bundles the existing Windows x64 player and its pinned decoder. The deliverable folder contains one executable. Opening it prepares a per-user copy of the two playback components and starts the normal player. Launching from a different working directory passes that directory and the media arguments to the player. [Independent acceptance criteria](../../../tests/acceptance/LOCAL-SINGLE-FILE.md)

## Delivered executable

[Portable/Lightweight Player.exe](../../../../Portable/Lightweight%20Player.exe) is 37,891,584 bytes (36.14 MiB). Its SHA-256 is `9B5A8980323740B67DF7A28ECC4B5B212D10D3A29ED5B1D1F12A4ED5BF39A324`. The outer executable has the Windows GUI subsystem. Its startup imports are Windows system libraries and the Windows Universal CRT.

The first launch unpacks 119.24 MiB under `%LOCALAPPDATA%\LightweightPlayer\SingleFile`. Subsequent launches reuse the verified cache. The native player and mpv digests match the previously reviewed release. The packager uses Windows LZMS compression with 8 MiB blocks. [Build script](../../../scripts/New-SingleFilePlayer.ps1) · [Reviewed payload identities](../Local-handoff-corrections/report.json)

## Results on the XPS

| Case | Result | Observation |
|---|---|---|
| ONE-FILE | PASS | The package opened without elevation in a fresh folder containing only the EXE. Two independent package builds and the delivered copy had the same SHA-256. [Build evidence](build.json) |
| ONE-PLAY | PASS | The ordinary player showed distinct reference pictures from two generated videos supplied as relative filenames with spaces and Unicode. Playlist order, media hashes and the exit of the owned processes were checked. [Playback evidence](gui.json) |
| ONE-REPEAT | PASS | Two simultaneous first opens completed using the same disposable cache. Later opens reused the pair. A missing runtime with an interrupted extraction and a same-size altered runtime recovered the expected file hashes. [Independent review](REVIEW.md) |

G0 passed for the packaging change. The wrapper compiled with warnings as errors and passed the pinned formatter and static analyzer. Its separate AddressSanitizer build passed cold and warm startup using the same payloads. G1 remains blocked for the wider project on the external renderer's debug-layer and shutdown evidence and isolated Windows clipboard verification. G2 milestone qualification was not run. G3 distribution approval is outstanding. [Native checks](native-checks.json) · [Sanitizer results](asan.json) · [Package record](report.json)

## Scope and self-review

1. REL-01 covers packaging the reviewed local build. This preview reuses the player and codec hashes from the [verified playback build](../Local-handoff-corrections/report.json).
2. The local test uses generated video on the XPS. Clean-recipient and private-distribution approval retain their existing gates.
3. The package includes its playback engine. Runtime selection and decoder reporting inside the player use the ordinary playback code.
4. Compression runs during package creation. Cache preparation and process startup run in the launcher before the player's UI opens.
5. The package contains two fixed payloads. This version's extracted files occupy 125,031,936 bytes in total.
6. The test contract exercises concurrent starts and safely handles an incomplete cache in an isolated location.
7. The independent reviewer specified the acceptance checks before implementation. Existing playback acceptance criteria still apply.
8. The one-file package changes how the app starts. Physical HDR, audio, power and hardware qualification are tracked in their existing records.
