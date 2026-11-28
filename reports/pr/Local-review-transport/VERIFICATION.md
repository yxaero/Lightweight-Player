# Whole-file repeat and slow review

Press **R** to repeat a seekable local file. The Playback menu shows the applied setting. An enabled A/B range takes priority. Replacing the source starts the new file with repeat off. Period and Comma step through consecutive displayed pictures at slow review speeds on supported local MP4s. [Repeat criteria](../../../tests/acceptance/LOCAL-FILE-REPEAT.md) · [Frame-step criteria](../../../tests/acceptance/LOCAL-REVIEW-STEP.md)

On the XPS, the previous Release failed to advance from the second to the third picture within two seconds at 0.05×. The corrected Release took 22–56 ms per step across nine forward and backward inputs on the generated variable-frame-rate clip. Returning to 1× and stepping took 21 ms. The independent observer compared the displayed colors with a separate decode and checked the paused state, playback speed and marker times. Eight frame and range groups passed. [Independent frame evidence](review-step.json)

Two native builds passed 23 tests each. The isolated clipboard check skipped on this machine. The repeat observer exercises native menus and shortcuts, full-file and exclusive A/B wraps, source replacement, terminal EOF and error recovery. [Builds](report.json) · [Repeat observations](file-repeat.json)

Five of six repeat groups passed in the visible player. The generated video wrapped twice, returned to full-file repeat after A/B was disabled, and held the final picture with repeat off. A forced missing acknowledgment stopped the owned helper in 4.005 seconds, showed the recovery message and allowed the file to reopen. Audio-only repeat **failed** on the default Windows output. On the same silent WAV the standalone pinned runtime advanced only 32 ms in 12.5 seconds through WASAPI. With null audio output it wrapped twice and reached EOF after disabling repeat. Audio-only playback on a working endpoint needs a new measurement. [Independent repeat evidence](file-repeat.json)

## Review and reproduction

1. The changed paths implement the local PLAY-02 whole-file toggle and PLAY-04 paused stepping. PLAY-05 supplies the independent existing A/B contract. The generated clips remained byte-identical. [Product scope](../../../docs/PRODUCT_SPEC.md)
2. External GPU, physical power, real-source acceptance and clean installation on a recipient machine remain separate pending checks. Audio endpoint evidence is recorded per output path.
3. The slow path verifies the displayed origin against the source presentation table, seeks to an adjacent timestamp and verifies the result. Unsupported timing data retains native stepping. A verified adjacent picture can continue on the same path after a rate change. The player preserves the selected playback rate and pause state.
4. Timing inspection and playback requests run off the UI thread. Only the playback worker talks to the codec process.
5. The engine holds at most 64 queued commands and one pending file-repeat change. It accepts the checked state only after the pinned runtime acknowledges the setter. A four-second deadline bounds an unanswered request.
6. Closing or replacing the source invalidates its generation, clears queued work, cancels the timing lookup and closes the old helper. An uncertain repeat setting stops the affected session with an error.
7. Independent reviewers added the two linked contracts before implementation. The older range, shortcut and clipboard contracts still apply. No private footage supplied evidence.
8. A stuck audio endpoint can leave the transport stationary even with a confirmed repeat setting. The file-repeat receipt distinguishes Windows output from the independent runtime and video-only controls.

A separate native shared-mode WASAPI client reproduced the clock stall while rendering digital silence. The default endpoint reported active and both Windows audio services were running. Over five seconds its audio clock advanced 20 ms in event mode and 0 ms in polling mode. The player’s pinned runtime advanced 32 ms in 12.525 seconds. No endpoint or Windows audio setting was changed. [Default endpoint measurements](default-audio-clock.json)

Run the pinned native build in Release and Debug with AddressSanitizer. Stage the normal player with the locked runtime. Run the frame observer with generated video-only controls and the repeat observer in a separate foreground session. Both write their raw measurements to the private directory. [Build script](../../../scripts/Build-Phase0.ps1) · [Frame observer](../../../tests/native/Test-LocalPresentedRange.ps1) · [Repeat observer](../../../tests/native/Test-LocalFileRepeat.ps1)
