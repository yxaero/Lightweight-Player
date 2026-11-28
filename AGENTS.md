# AGENTS.md — repository instructions
## Scope and order
Read README for document ownership. Active documents under docs/ are the proposed baseline; archive/ is history only. Owner approves the baseline and ADRs. For first task use docs/PHASE_0.md and prompts/CODEX_PHASE_0.md. No full UI, speculative custom engine, trim or AI before M0. Implement only the active issue, not every future feature.

## Engineering rules
- C++20/CMake, pinned trusted dependencies, portable pure core, native Windows platform interfaces, one active playback engine, no network/AI in default local playback. Follow ARCHITECTURE and SECURITY_AND_RELEASE.
- Real backend and negotiated surface, no silent fallback. Capability query, actual decode, native presentation, fidelity and power are independent evidence. Never claim HW/NPU/zero-copy/HDR/bit-perfect/MPO from API or GPU name.
- Preserve source read-only; private media, raw metadata and paths outside repository. Sanitized reports only after owner review.
- Async commands and snapshots; generation/cancellation, bounded buffers, no blocking UI/render/audio callback. All input uses one command registry. Do not alter accepted behavior or scope to make tests easier.
- Check supported APIs in installed SDK/docs; illustrative command examples are not existing binaries. Do not invent API symbols, dependency versions or measurements.

## Independent verification
- SELF_CHECK_METHODOLOGY owns G0–G3 and status vocabulary: PASS, FAIL, NOT_TESTED, SKIPPED, BLOCKED. Every claim links machine/build/log. Missing hardware is SKIPPED on attempted non-capable runner, never PASS. Unrun is NOT_TESTED; named unresolved dependency is BLOCKED.
- Before implementing issue, independent reviewer/owner writes or approves acceptance criteria in tests/acceptance/. Do not weaken, skip, edit or delete protected tests to pass. Changes require explicit rationale and reviewer approval, owner approval for requirement changes. Codex may add unit tests.
- Run applicable G0/G1 checks; record blocked/skipped tasks instead of claiming execution. No test-mode production shortcuts; use real command path. Hardware/power/IME/touch/accessibility proof needs appropriate real environment. Owner runs L3/L4/L5 and signs off. WARP/CI does not prove physical GPU or power.
- Every PR contains templates/VERIFICATION.md and machine-readable report, requirements, test IDs/layers/results/evidence, self-review questions, fallback behavior, resource bounds, risks and test changes. Update TRACEABILITY only with actual outcomes. Independent reviewer uses prompts/REVIEW_PR.md; no self-approval.
- Licensing/distribution decision before Phase 1. No release or public claims until G3 and owner approval.

## When blocked
Deliver exact build/run instructions and honest blocker, not simulated data. If a documentation conflict exists, cite owning files and request decision. Do not continue to an unapproved architecture or broaden scope to avoid a failing gate.
