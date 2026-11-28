# PERF-000 measurement and recovery

The Windows harness collects absolute battery energy across matched idle and playback windows for PWR-02. It reads the active power scheme in-process on each tick and requests the display properties used to validate that window. After the endpoint it closes its player and verifies the completed log in one pass. Bounded retries preserve interrupted attempts, and an insufficient number of repeats leaves the median empty. [Measurement procedure](../../../docs/OWNER_RUNBOOK.md#run) · [Battery acceptance contract](../../../tests/acceptance/PERF-AC-00-BATTERY.md) · [Machine-readable verification](VERIFICATION_REPORT.json)

| Gate | Status | Evidence or remaining condition |
|---|---|---|
| G0 | BLOCKED | Six native CTest cases passed in each of Release and AddressSanitizer. The existing vendor warning disposition is open. |
| G1 | BLOCKED | The synthetic battery controls passed. The existing graphics debug-layer and fuzz coverage gaps remain open. |
| G2 | BLOCKED | Three valid matched repeats, the remaining player comparisons and owner acceptance are required. |
| G3 | NOT_TESTED | Release verification follows the earlier gates. |

| Test | Layer | Status | Evidence |
|---|---|---|---|
| Battery endpoint arithmetic and invalid conditions | L2 | PASS | All ten generated cases passed. A 250 mWh loss over 300 seconds yields 3 W. Duplicate slots, unknown modes and out-of-plan blocks are rejected. A partially covered gauge range leaves uncertainty unknown in the matched difference. |
| Stock mpv log closure | L2 with physical GPU | PASS | Two short synthetic runs closed the launched player and read its mode and frame records after exit. |
| Private JSON publication | L2 | PASS | A long destination path worked with the shorter temporary name. A second publication preserved the first file and cleaned up its temporary file. |
| Native regression | L1/L2 | PASS | Six of six existing CTest cases passed in both builds. |
| Display and power scheme polling | L2 | PASS | The independent reviewer exercised 25 generated conditions for distinct schemes, changed or missing display data, pack changes, and API and label failures. A separate private AC run compared the native GUID with the command output and timed the polling path. [Polling criteria](../../../tests/acceptance/PERF-AC-00-POLL.md) |
| Stock mpv playback log validation | L2 | PASS | All 39 generated cases passed through the ordinary reader. They cover genuine observer records, false records from other modules, measured boundaries, loops, frozen frames, fallback, quality and drops. Every generated input retained its digest. [Acceptance criteria](../../../tests/acceptance/PERF-AC-00-LOG-ANALYSIS.md) · [Regression controls](../../../tests/native/Test-BatteryPlayback.ps1) |

## Self-review

1. The measurement keeps the original two-minute warm-up, five-minute minimum window, order, energy formula, playback checks and per-block idle pairing. Each planned block and mode can contribute one receipt to the analyzer.
2. The product UI, overall power ranking and release verification await their respective gates. Owner-specific records remain in the private review folder.
3. Strict playback classification uses the observed mode and progressing frames. A failed mode or invalid window retains its reason and raw trace.
4. Collection runs offline in a diagnostic process. The collector queries the active scheme on every tick and obtains its readable description once at preflight. It frees the GUID returned by Windows with `LocalFree`. [Windows API contract](https://learn.microsoft.com/en-us/windows/win32/api/powersetting/nf-powersetting-powergetactivescheme)
5. The default stops on invalid conditions. Input and background retries each have an optional budget of up to two across an invocation. Each replacement repeats warm-up and measurement in the same slot.
6. Shutdown targets the launched process with bounded waits. The reader streams the closed log after the energy endpoint and retains the preceding sample and output signature. The plan records the reader digest and the active trial records its log offsets. Private JSON uses an atomic move. Combining segments requires matching collectors, conditions and quality and reconciling timestamps, slots and rejected attempts.
7. The unit control for insufficient repeats now also checks the serialized nulls. Four additional controls exercise duplicate slots, out-of-plan blocks, unknown modes and partial reporting-scale coverage. A separate independent contract covers AC-only visual playback observations in installed players.
8. The meter includes the display and other system activity. Gauge resolution, input, display changes, background work and unmeasured thermal drift limit comparisons. AC-only observations cannot supply discharge watts.

The independent reviewers approved the polling change, the closed-log reader and its integration. The battery analyzer's ten repository controls and nine independently generated cases passed. The owner retains physical acceptance. Run `tests/native/Test-BatteryArithmetic.ps1` and `tests/native/Test-BatteryPlayback.ps1`, each with `-PrivateDirectory <local-private-directory>`. Raw AC timings and saved playback observations are retained privately. [Generated control results](controls.log) · [Installed-player acceptance contract](../../../tests/acceptance/PERF-AC-00-PLAYBACK.md)
