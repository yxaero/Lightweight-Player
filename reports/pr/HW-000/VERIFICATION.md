# HW-000 collection verification

This change implements private source inventory for the DEC-02 prerequisite in [Phase 0 §2](../../../docs/PHASE_0.md). The six Windows collection controls passed. The owner’s L3 acceptance verdict is pending. The [run log](collection.log) records the runner OS, PowerShell version, tool digests, collector revision and each result. This workspace has no Git commit ID. Use the recorded script SHA-256 as the build ID for this run.

| Gate | Status | Evidence or outstanding work |
|---|---|---|
| G0 | NOT_TESTED | The native build, static checks and portable L1 suite have no targets in this snapshot. |
| G1 | NOT_TESTED | Six applicable script controls ran. The full native integration and sanitizer suites await native targets. |
| G2 | BLOCKED | M0 still needs the owner’s accepted sample matrix, decode/render/power evidence and architecture decision. |
| G3 | NOT_TESTED | Release verification belongs to a later milestone. |

## Reproduce the collection checks

Use Windows PowerShell and the verified archive from the [owner runbook](../../../docs/OWNER_RUNBOOK.md#hw-000-private-collection). From the project root, in the same session used to load the tool variables, run

~~~powershell
.\tests\collection\Test-Hw000.ps1 -FfprobePath $probe -FfprobeSha256 $probeHash -FfmpegPath (Join-Path $toolsDir $pin.ffmpeg)
~~~

The test generates a 64×48 synthetic 10-bit H.264 4:2:2 clip with stereo audio and a misleading mode label in its filename. It checks the technical fields, explicit unknowns and source hash. A second file exercises ambiguous video tracks. Subsequent cases verify all-or-nothing failure, missing input, an incorrect binary digest and repository output rejection. The [machine-readable report](VERIFICATION_REPORT.json) lists each result.

## Self-review

1. **Scope.** HW-000 supplies source classification inputs for DEC-02. The [acceptance case](../../../tests/acceptance/HW-AC-00.md) defines the owner’s independent comparison.
2. **Unrun checks.** Owner L3 sign-off and the full M0 sample matrix are pending. Hardware decoding, GPU presentation and whole-system power remain unmeasured.
3. **Fallback.** A probe failure terminates the batch and reports the affected input locally. Multiple video tracks require an owner choice. Missing fields stay unknown.
4. **Execution.** The collector runs synchronously in an owner-invoked command-line process. It has no player UI, render loop or audio callback.
5. **Resources.** The collector streams SHA-256 computation, runs one child at a time, permits 128 streams per file, sets a 60-second probe timeout and checks the four-MiB report limit before parsing. It retains one inventory row per explicitly selected file. Hashing a long original can take longer than the probe timeout.
6. **Cleanup.** The collector holds read-only handles during hashing and probing, disposes handles and the child process, and publishes a uniquely named directory after every clip succeeds. Handled failures remove staged files. A force-killed PowerShell process may leave an incomplete private staging directory.
7. **Acceptance changes.** An independent Codex reviewer authored and approved HW-AC-00 before implementation. The implementer added the separate collection controls.
8. **Review risks.** The two FFmpeg tools share code. A reference comparison also needs independent bitstream or camera evidence. Pixel formats outside the recognized planar YUV set may require manual review. A source’s precise Sony mode and capture timing require supporting evidence.

Originals, raw tool output and real-clip classifications are private. Owner approval controls publication. The current step is review of the private inventory, followed by separate coverage for remaining recording modes and controls.

**Independent review verdict: APPROVE** for the collector at the recorded digest. The reviewer checked the six log entries against the JSON results and verified file digests. The owner runbook now captures a reference before collection and rechecks each original afterward. Owner L3 sign-off is pending.
