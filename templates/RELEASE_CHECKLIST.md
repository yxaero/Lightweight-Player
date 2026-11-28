# Release checklist — template
Version/build/commit: <pending> | Status: NOT_TESTED

- [ ] Full required P0 acceptance across L1–L5, traceability and actual reports; explicit owner-approved exceptions without changing status
- [ ] Real supported codec/device matrix, honest known limitations, no unsupported HW/power/NPU/zero-copy/bit-perfect/MPO claims
- [ ] G0/G1/G2/G3 actual evidence, independent approval
- [ ] Clean Windows install/launch/uninstall/upgrade, rollback, opt-in associations, no admin requirement for normal playback
- [ ] Release test endpoint disabled/omitted; external network and offline/privacy checks
- [ ] Security fuzz/sanitizer/debug-layer/resource lifecycle tests and reviewed dependencies
- [ ] License/distribution decision approved, actual build flags/transitive notices, patent/licensing review where applicable, actual SBOM
- [ ] Artifact hashes/signatures and pinned reproducible build instructions
- [ ] Owner human sign-off, accessible input/layout, power regressions explained
- [ ] Release notes, documentation, known issues and rollback plan

Do not ship without owner approval. All checks begin NOT_TESTED; document actual evidence and unresolved blockers. No legal clearance implied.
