# Mouse controls and review of the Windows preview

The owner requested wheel volume, right-button vertical level adjustments and variable-rate navigation on 9 December 2026. The implementation uses the existing player and runtime. The source review covers the previously delivered build at `f2f5990`. [Independent review](CODE_REVIEW.md) · [Frozen acceptance criteria](../../../tests/acceptance/UI-LOCAL-MOUSE-GESTURES.md) · [Machine and build results](report.json)

## Behavior and scope

| Input over the picture | Result |
| --- | --- |
| Mouse wheel | Each full detent changes player volume by 5 percentage points. High-resolution input accumulates. Ctrl+wheel retains pointer-centered zoom. |
| Right-button vertical drag | The side where the gesture starts selects the control. On eligible laptop panels the left side changes Windows brightness. The right side changes player volume. Both sides change volume on touchless desktops and on displays without usable brightness control. |
| Right-button horizontal drag | Distance from the starting point controls the scan rate in either direction. The neutral zone gives fine control. Half a window width reaches 64 media seconds per second. Scanning stops on release or cancellation. A completed local-file gesture occupies one seek-history entry. |
| Right click | A press and release within the drag threshold opens the menu. |

## Build and device evidence

The project-pinned LLVM-MinGW 20250826 compiler, CMake 3.31.8, Ninja, JSON and oneVPL sources were used offline on the XPS. The normal Release player and the observer use the same input, UI, playback and display-worker sources. The observer substitutes the local settings directory for the test. Release and Debug with AddressSanitizer each passed 40 of 41 registered tests. The isolated Windows clipboard test returned its skip code in both runs. [Per-test results and executable hashes](report.json)

The read-only hardware probe called the production display worker on the primary monitor. The XPS reported a mobile platform. Both touch and mouse queries resolved a unique internal display with a matching active brightness getter and setter and returned a level in range. A missing monitor returned unavailable. Eight compile-time cases cover Windows platform role and touch capabilities. Separate unit cases exercise the actual gesture model when brightness responds late or cannot be used. [Display probe](../../../tests/native/test_player_brightness_target.cpp) · [Gesture tests](../../../tests/native/test_player_swipe_level.cpp)

The 37,940,736-byte standalone EXE was built twice with identical SHA-256. The single-file tests launched two cold instances, observed playback of generated sources and recovered from both missing and modified files in a disposable cache. The portable copy and the normal shortcut now point to the tested package and native player respectively. The previous native installation remains available. [Playback and repair results](single-file.json) · [Installation and fingerprints](delivery.json)

The independent harness delivered Windows mouse input to the foreground player and read its controls on a 120-second generated clip. All seven cases passed. A quarter detent left volume at 55. The completed detent took it to 60, and one reverse detent restored 55. A right-side drag took volume from 40 to 73, kept it at 73 during sideways motion, then reduced it to 29. At offsets of 7% and 32% of window width, forward scans traversed about 1 and 27 media seconds per held second. Dragging left by 26% yielded about 17 seconds of rewind per held second. The tests also checked cancellation, the neutral zone, restoration of ordinary playback, and a stationary right click. [Foreground mouse results](mouse-input.json)

Running the identical fixture and harness against the previous committed source produced five failures and two passes. An earlier targeted window-message attempt interfered with mouse capture while no physical button state was held. The independent review records that attempt separately from the successful desktop-input run. [Previous-source results](mouse-baseline.json) · [Independent input review](MOUSE_REVIEW.md)

| Gate | Status | Evidence |
| --- | --- | --- |
| G0 | PASS | Both configurations built with warnings treated as errors. The unit suites passed. The changed C++ files passed clang-format. Clang's core, C++ and dead-code analyzer checks produced no diagnostics for the main window, engine, brightness worker and component installer. The isolated clipboard integration check was skipped. |
| G1, full project | BLOCKED | The scoped mouse and single-file tests exercised the actual player. The full project gate also requests D3D debug-layer and live-object evidence. Those graphics checks were not run for this input change. |
| G2 | NOT_TESTED | Physical desktop and multi-monitor acceptance and owner milestone sign-off remain open. |
| G3 | NOT_TESTED | Local preview delivery only. The codec source and notice bundle for distribution remains open. |

## Engineering review

1. **Requirements.** The change covers KB-01, UI-01 and the navigation portion of PLAY-02. The owning keyboard specification describes wheel and drag behavior in section 4. [Keyboard shortcuts](../../../docs/KEYBOARD_SHORTCUTS.md)
2. **Hardware coverage.** A second physical machine, an external display, receiver passthrough and a physical touch gesture were outside this run. The panel check above uses no brightness writes.
3. **Fallback.** Mouse brightness uses the internal display on which the gesture began. An ambiguous clone, unrecognized or inaccessible panel, or failed method selects volume. Passthrough keeps its existing receiver-owned volume behavior. Touch retains its own unavailable feedback.
4. **Threading.** Display topology, device identification, WMI reads, method execution and level readback run on the brightness worker. The UI enqueues playback and level commands. Scanning uses a timer only while the button is held in a seek gesture.
5. **Bounds.** The brightness worker retains one pending request. Monitor enumeration and WMI row enumeration have explicit retry or row limits. The shuttle timer bounds elapsed time after a missed tick, clamps to the input's usable media range and reuses the 32-entry seek history.
6. **Cancellation.** Each pending brightness write keeps its level, monitor and gesture tag together. Superseded queued work is discarded. A Windows method already executing can finish on its selected panel. Its stale reply is discarded. The worker cannot post after shutdown. Mouse capture loss, source changes, focus changes and release stop the corresponding scan.
7. **Test changes.** The independent reviewer recorded the criteria before production edits. Existing acceptance criteria were retained. New unit coverage includes fractional detents, scan rates, delayed level selection, seek-history grouping and display eligibility. The Windows harness launches a generated clip and observes the real player's controls. [Mouse harness](../../../tests/native/Test-LocalMouseGestures.ps1)
8. **Review limits.** Checks on a single laptop cannot characterize every display driver's brightness reporting or every source's seek latency. Remaining findings concerning zoomed left-button panning, the codec picker and the distribution bundle appear in the independent review. [Source review](CODE_REVIEW.md)

## Reproducing the checks

With the pinned offline build tools, configure the canonical `fixes` tree as in `scripts/Build-Phase0.ps1` and build Release and Debug/ASan. Run `ctest --test-dir <build> --output-on-failure`. On an XPS with a controllable primary panel run `test_player_brightness_target.exe --read-primary`. Stage `resume_ui_observer` with `tests/native/New-LocalSettingsObserver.ps1`. Supply the returned executable, the locked FFmpeg bin directory and a private temporary directory to the mouse harness. The default harness does not request a physical brightness change.

The display worker resolves the current display interface to its owning device and associates that device with a unique WMI monitor instance. It checks the provider response when present and reads the resulting level back. [Windows display interface details](https://learn.microsoft.com/en-us/windows/win32/api/setupapi/nf-setupapi-setupdigetdeviceinterfacedetailw) · [Windows brightness method](https://learn.microsoft.com/en-us/windows/win32/wmicoreprov/wmisetbrightness-method-in-class-wmimonitorbrightnessmethods)
