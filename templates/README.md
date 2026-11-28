# Evidence templates
All values intentionally blank or NOT_TESTED. These are starter formats, not test output or executable schemas. Fill with observed values, never replace unknown with zero. Keep private paths/raw logs outside repo. Review redactions before sharing.

- PRIVATE_SAMPLE_MANIFEST.json — owner-local input only; do not commit.
- HARDWARE_REPORT.json / HARDWARE_VALIDATION.md — per sample/path actual hardware proof.
- POWER_REPORT.json / POWER_REPORT.md — matched energy runs.
- VERIFICATION_REPORT.json / VERIFICATION.md — PR evidence and eight self-review answers.
- OWNER_SIGNOFF.md — target device and human acceptance.
- RELEASE_CHECKLIST.md — release evidence, owner approval.
- DEPENDENCY_INVENTORY.csv — fill pinned build dependencies and licenses; not actual SBOM.
- ACCEPTANCE_CASE.md — independent test contract before code.

Use docs/adr/ADR_TEMPLATE.md for decisions. JSON formats are illustrative v1 structures; implementer validates and versions them, preserve status and outcome distinctions.
