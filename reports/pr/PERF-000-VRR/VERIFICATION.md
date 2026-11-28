# Variable refresh presentation

The Phase 0 D3D11 presenter can opt into windowed, source-timed VRR-compatible submission. Run the existing verified decode and presentation procedure with `-CompareVariableRefresh`. The comparison uses the same bitstream, timestamps, video processor, colors and window size. [Runbook](../../../docs/OWNER_RUNBOOK.md#hardware-probes) · [Independent acceptance criteria](../../../tests/acceptance/PERF-AC-00-VRR.md) · [Machine-readable verification](VERIFICATION_REPORT.json)

| Check | Status | Result |
|---|---|---|
| Release and AddressSanitizer | PASS | Both native builds passed all six CTest cases. |
| Receipt interpretation | PASS | All 61 generated cases passed, including a failed or mismatched baseline, duplicate submission clocks, wrong flags and missing evidence. [Generated control log](controls.log) |
| Owner acceptance of target presentation and RGB evidence | BLOCKED | Source identity, native receipts, independent display observations and the separate pixel checks are in the private target report for owner review. |
| Physical adaptive scanout | BLOCKED | Per-frame adaptive refresh remains unconfirmed on the tested output. |
| Battery benefit | NOT_TESTED | The timing comparison ran on AC. |

## Self-review

1. The ordinary path still calls `Present(1, 0)`. The opt-in checks DXGI capability, the negotiated flip chain, the target monitor and windowed state before using interval zero with the allow-tearing flag. Unsupported capability and failed setup have distinct results. [Microsoft DXGI guidance](https://learn.microsoft.com/en-us/windows/win32/direct3ddxgi/variable-refresh-rate-displays)
2. The opt-in prepares the frame, then waits for its original source timestamp. One window-owned, one-shot timer handles deadlines and lets close or minimize cancel the wait. Each deadline is bounded by the diagnostic's 90-second media span. A missing timer blocks the trial. [Windows timer API](https://learn.microsoft.com/en-us/windows/win32/api/synchapi/nf-synchapi-createwaitabletimerexw)
3. Both paths report output identity, submission flags, accepted presentations and application-clock samples. The wrapper verifies complete timestamps and identical conditions before marking a pair comparable. The independent pixel oracle runs on the established generated controls. Internal driver behavior and panel scanout require their own evidence.
4. The diagnostic stays offline. Input digests and immutable reference timestamps bind the paired runs. It keeps at most 10,000 timing observations per invocation. Raw output identifiers, driver queries and timing measurements stay in the private results folder.
5. The independent reviewer wrote the new acceptance contract before implementation. The existing SDR oracle also applies to the candidate. Reproduce the deterministic checks with `tests/native/Test-VariableRefreshReceipts.ps1 -PrivateDirectory <local-private-directory>`.
6. G0 remains blocked on the project’s existing vendor warning disposition. G1 remains blocked on the graphics debug-layer and fuzz coverage gaps. G2 awaits the remaining hardware evidence and owner approval. G3 is untested.
