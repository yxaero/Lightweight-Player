# CAM-AC-01 — Open a local camera for live preview

| Requirement | Layers | Status | Independent reviewer |
|---|---|---|---|
| PLAY-01, local video capture | L2 Windows integration and L3 owner-operated physical devices | NOT_TESTED | Codex, 2026-11-26 |

Use the normal player on Windows. L2 may use controllable local video sources with distinct names and changing test patterns. For L3 use a physical camera or capture device. With two connected sources, give each a different numbered chart or generated input. The operator changes the selected input three times in a predeclared order and checks the canvas against that sequence. Keep cameras pointed at test charts. Record only build, Windows version, device class and pass/fail observations in the public report.

| Case | Action and acceptance |
|---|---|
| Open and select | Invoke **Open → Camera** and both `Ctrl+W` and `Ctrl+J` in separate runs. All dispatch `media.open_camera`. Show the chooser before streaming even if there is only one input. Verify explicitly selecting the sole device starts its live view, and canceling the chooser preserves file playback. With multiple inputs, show their names before streaming. Cancel once while a file plays and verify the file continues and zero streams opened. Then select each input separately. The other input stays inactive. |
| Verify live output | Check the selected input's three changes appear in order on the ordinary playback canvas. The visible controls identify the selected device. **Live** appears only after frames arrive. Compare the inspector's negotiated size and rate with independent device-session observations when available. |
| Fail and retry | Exercise no device, Windows permission denied, a device confirmed busy, and physical unplug during preview. Each event produces a visible, actionable status consistent with the observed cause. After unplug, the UI ceases to indicate live video. Restore the precondition, including reconnecting the device, and verify that no stream opens until explicit retry or a new Open Camera action. The selected source then passes the live-pattern check. An OS that shares a device requires a separately reproducible busy case. |
| Close and switch | During active preview, separately press `Ctrl+Shift+W`, switch to a local file, and exit the player. Also close or switch while opening. Verify the capture session ends on each path using an independent OS/device session observation. Verify a fresh client can acquire the device. `Ctrl+Shift+W` closes the source and leaves the app open. After a switch, only the new source appears, including after delayed callbacks from the old device. |
| Privacy and offline use | Observe fresh launch, file playback, opening and dismissing the Open menu, and relaunch after a previous camera session. Each produces zero camera-stream activations. From explicit activation through close, observe video capture only, zero microphone-stream opens, zero recorded-media file writes and zero player/helper network attempts. Use external capture-session, file and network observations. The local preview also works offline. |

Keep per-case results and machine/build/evidence references. If a required device, failure condition or external observation is unavailable, record that limit and retain the unverified case. Physical-device execution and owner sign-off remain pending. **Preimplementation contract — APPROVE.** [Keyboard rules](../../docs/KEYBOARD_SHORTCUTS.md) · [Test layers](../../docs/TEST_PLAN.md) · [Privacy policy](../../docs/SECURITY_AND_RELEASE.md)

Independent reviewer approves the binding update following the explicit owner choice. The camera-open, cancel, close, switching and device-release assertions still apply.
