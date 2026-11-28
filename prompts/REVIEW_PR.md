# Copy/paste — Independent PR review
Review PR <number> at commit <id>. Inputs: diff, approved acceptance tests, docs/PRODUCT_SPEC.md and owning docs, actual CI logs, PR verification report and target hardware/power reports if applicable. Follow SELF_CHECK_METHODOLOGY §7.2.

Check spec conformity and scope; evidence for each claimed PASS and machine/build; no skipped/modified/weakened acceptance test; independent oracles, no hidden test-only path; explicit fallback and actual counter; no blocking UI/render/audio, bounded queues, cancellations, lifetime; untrusted inputs, privacy, security; docs/traceability sync. Watch for hardcoded output, ignored exceptions, widened tolerance, implied HW from GPU model, unsupported metrics, false zero-copy/NPU/power, silent code path fallback. Compare actual status and capability claims. Do not implement fixes yourself.

Return `APPROVE | REQUEST_CHANGES | BLOCKED`, numbered findings with file:line, impact and evidence; list logs checked and owner decisions separately. Approval not owner sign-off or hardware proof. If no logs, say NOT_TESTED/BLOCKED, not PASS.
