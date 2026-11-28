# HW-001 provenance and fixture controls

All three L2 cases in the [independent contract](../../../tests/acceptance/HW-001.md) passed. The [run log](controls.log) identifies the scripts, specification, tool lock, machine environment and exact results. There is no Git commit in this workspace. The current real-sample inventory and machine records remain private.

| Gate | Status | Basis |
|---|---|---|
| G0, G1 | NOT_TESTED | The script and FFmpeg controls ran. Native build, analysis and sanitizer checks do not apply to these scripts. No complete project-wide gate ran. |
| G2 | BLOCKED | Owner sample acceptance, backend experiments and matched power evidence are outstanding. |
| G3 | NOT_TESTED | Release gate awaits later milestones. |

## Self-review

1. HW-001 supplies environment and control identities for DEC-02. The [owner runbook](../../../docs/OWNER_RUNBOOK.md#hw-001-environment-and-fixtures) gives the collection and independent verification commands.
2. GPU decode, render, power and owner acceptance have separate cases. The generated controls are identified as synthetic.
3. When CIM is unavailable, the collector labels its registry observations and qualifies device presence. The tool records absent runtime and routing observations explicitly.
4. All work runs in offline diagnostic processes outside the player.
5. The input manifest limit is four MiB and 1,024 rows. Fixture dimensions, frame count and command arguments are fixed by the versioned specification. Each process has a 60-second timeout. Decode reads a known-size buffer after checking its length.
6. Read locks, child processes and transient raw frames are released. Every run uses a fresh directory. Only completed runs publish their final JSON.
7. The independent reviewer authored the HW-001 contract before implementation. New tooling tests exercise valid, missing, malformed and substituted inputs and repeated collection.
8. A decoded fixture proves stream identity, GOP and frame order under software decode. Physical GPU support and color fidelity need separate tests. Both FFmpeg executables come from the same pinned build.

Independent review approved this scope after checking the published log and the additional negative test for conflicting manifest metadata. Owner L3 acceptance remains pending.
