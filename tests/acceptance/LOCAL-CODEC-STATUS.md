# Installed codec component status and local repair

Independent preimplementation verdict **APPROVE** for the M4 private-preview status and local repair slice. Initial status **NOT_TESTED**. Use the actual pinned mpv runtime and an isolated working launcher installation. Keep [REL-AC-03](REL-AC-03.md) as the acceptance authority for a release update between two independently trusted packages.

| Case | Setup and observation |
| --- | --- |
| CODEC-IDENTITY | On separate launches with a valid pinned runtime, a missing runtime and a different local binary, open the ordinary Update codecs settings. Show the approved version separately from the installed result. Only fully verified bytes display the installed approved version. Checking, missing and verification failure are distinct. Record the independently computed installed and expected image hashes. Opening settings and playback controls remain responsive during the check. |
| CODEC-REPAIR | With the missing or altered runtime, select the matching local runtime in the normal chooser. In the same launcher session, check that settings transitions to a verified installed version. Open the generated clip normally and independently identify the actual launched runtime image and advancing video. A recheck must reflect the actual file on disk. |
| CODEC-REJECT | With a good installation, select wrong bytes and separately cancel selection. Preserve the original installed hash and verified status. Report the rejection or cancellation clearly. A failed repair with an already missing component must keep the missing state accurate. |
| CODEC-CROSS-LAUNCHER | Start two launcher processes from the same isolated installation, arrange a verification/repair overlap, and check that neither process adopts an unfinished or rejected component. On completion or recheck both report the same verified runtime. Record what was exercised. |

Keep the local files and any generated capture paths outside the repository. Record the build, runner, observed UI and ordinary child image identities. Two distinct trusted packages, signed update/rollback, network evidence and owner release sign-off remain separately tracked in REL-AC-03.
