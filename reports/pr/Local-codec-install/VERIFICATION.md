# Local codec status, repair and retained launcher restore

REL-01 and REL-UPDATE-001, local Windows preview. The preview verifies the installed mpv executable on its worker and checks it again after a user requests repair. Source changes preserve component status. The owner selected bundled reproducible codecs for private sharing. The preview still uses its existing stock runtime pin. [Installed status criteria](../../../tests/acceptance/LOCAL-CODEC-STATUS.md) · [Release update criteria](../../../tests/acceptance/REL-AC-03.md) · [Structured results and hashes](report.json)

| Gate | Status | Scope |
| --- | --- | --- |
| G0, changed native worker | PASS | Pinned LLVM-MinGW compiled the real worker and component installer with warnings treated as errors. |
| G1, release update | BLOCKED | A second compatible, publisher-approved codec package and its trust configuration are required. |
| G2, owner installation | NOT_TESTED | The local installer used two isolated launcher builds on the development machine. |
| G3, release | BLOCKED | Reproducible approved distribution build, notices and source review, clean recipient machine, independent review and owner sign-off remain open. |

| Check | Layer | Result | Observation |
| --- | --- | --- | --- |
| Preview installation | L2 | PASS | Verified the actual shortcut, working directory and both file hashes. Installing the same pair again retained one version. Invalid runtime bytes left the first launch target intact. |
| Activation failure and retry | L2 | PASS | A read-held shortcut forced Windows to reject the replacement. The first pair stayed active. Repeating the normal installer after releasing the lock activated the second launcher. |
| Manual retained restore | L2 | PASS | With only the retained first pair as input, the installer restored its exact launcher and runtime. A damaged inactive second runtime then failed verification. Staging left zero temporary links or install directories. |
| CODEC-IDENTITY, worker | L1 | PASS | Independent processes reported missing, damaged and verified states. A new process recognized the repaired file and its SHA-256 matched the approved digest. |
| CODEC-REPAIR and CODEC-REJECT, worker and component | L1 | PASS | An invalid local selection preserved both a missing installation and a working one. Installing the pinned bytes changed the existing worker from failed to verified. A separate component-API run exercised an exclusively locked invalid target and successful retry. |
| CODEC-CROSS-LAUNCHER, engine hosts | L2 | PASS | Two Windows processes shared one test installation. An observer requested 20 rechecks while the other repaired it, then independently verified the committed file. |
| CODEC-REPAIR-GUI and CODEC-REJECT-GUI | L2 | PASS | On launcher 525F40AC, Settings showed the missing component. The normal picker accepted the pinned local file, Settings showed it verified in the same launcher, and the generated clip advanced with the hash-matched repaired child. Choosing a different EXE preserved the original digest and playback. [Independent GUI receipt](../Local-review-GUI/report.json) |
| CODEC-CANCEL-GUI | L2 | PASS | On launcher AEE72DBD, canceling the ordinary local-file chooser showed a distinct temporary title-bar notice. The title returned, playback continued and the approved hash and verified version matched the values before cancellation. [Settings and hash observations](settings-status.json) |
| CODEC-ALTERED-START-GUI | L2 | PASS | A separate private install reported failed verification for generated wrong bytes at startup. After local repair and recheck, the same launcher showed the verified version. The running child matched the approved SHA-256 and presented three alternating reference color phases while the playhead advanced. [Display observations](settings-status.json) |
| Signed update, automatic recovery and offline network behavior | L2/L3 | BLOCKED | The two tested launchers both used the same verified stock codec. Version-to-version codec change, automatic decoder-startup rollback and network tracing require separate evidence. |

The separate distribution candidate has 34 runtime files. Two builds have identical filenames, sizes and hashes. An independent audit also rehashed all 654 items in its source archive and compared the notices. The private review packages contain different unsigned launchers with identical codecs. A version-to-version update still requires a second compatible codec version, full-bundle verification in the current player, and a clean recipient installation. [Candidate and package comparison](bundle-audit.json)

## Reproduction

For the settings branches, use the staged launcher, hash-checked FFmpeg tools and an empty private output parent. The observer creates separate test installations and generated videos under that parent. It checks the standard picker, observed runtime identity, restored title and presented picture colors. [Settings observer](../../../tests/native/CodecStatusCases.ps1)

```powershell
.\tests\native\Test-LocalPlayerReview.ps1 -Executable $stage.Executable -BinDirectory $ffmpegBin -PrivateDirectory $private -CodecOnly -CodecStatusBranches
```

Run [Test-LocalPlayerInstall.ps1](../../../tests/native/Test-LocalPlayerInstall.ps1) with two different, previously built Release launchers, the approved stock mpv executable and a private output parent outside the project.

```powershell
.\tests\native\Test-LocalPlayerInstall.ps1 -FirstBuild $first -SecondBuild $second -MpvPath $mpv -PrivateDirectory $private
```

Build [test_player_codec_status.cpp](../../../tests/native/test_player_codec_status.cpp) in an empty private directory with the pinned LLVM-MinGW compiler. Set `$tools` to the provisioned tool root and `$stage` to the newly created private directory. This invokes the ordinary component installer and engine methods. Each process hashes the real installed file.

```powershell
$compiler = Join-Path $tools 'llvm/llvm-mingw-20250826-ucrt-x86_64/bin/clang++.exe'
$json = Join-Path $tools 'json/json-3.12.0/include'
$mpv = Join-Path $tools 'mpv/mpv.exe'
$pin = (Get-Content scripts/stock-mpv-lock.json -Raw | ConvertFrom-Json).exeSha256
$definition = '-DLP_MPV_SHA256=\"' + $pin + '\"'
$exe = Join-Path $stage 'codec-status.exe'
& $compiler -std=c++20 -O2 -static -Wall -Wextra -Wpedantic -Werror -DNOMINMAX -DUNICODE -D_UNICODE `
  -DWIN32_LEAN_AND_MEAN -D_WIN32_WINNT=0x0A00 $definition -I $json -Isrc src/player/engine.cpp `
  src/player/capture.cpp src/player/components.cpp tests/native/test_player_codec_status.cpp `
  -municode -lole32 -lshell32 -lgdi32 -ladvapi32 -loleaut32 -lwindowscodecs -lstrmiids `
  -lbcrypt -luuid -luser32 -o $exe
if ($LASTEXITCODE) { throw 'Build failed' }
$observer = Start-Process $exe -ArgumentList "observer `"$mpv`"" -WindowStyle Hidden -PassThru
& $exe repair $mpv
if ($LASTEXITCODE) { throw 'Repair control failed' }
$observer.WaitForExit()
if ($observer.ExitCode) { throw 'Second process verification failed' }
& $exe verified $mpv
if ($LASTEXITCODE) { throw 'Restart check failed' }
```

## Self-review and handoff

1. The implemented scope covers installed identity and manual local repair. Eight installer checks exercised the existing versioned installation and retained launch target.
2. No isolated recipient OS, network trace, second signed codec version or automatic recovery after failing decoder startup ran in these checks.
3. Missing, unreadable, invalid size and hash mismatch produce explicit verification results. The approved version becomes installed status after successful verification.
4. The UI requests a recheck and reads a snapshot. A playback worker hashes the file. The component installer performs its own staging on a separate task.
5. The verifier limits its input to 512 MiB and reads 256 KiB per iteration. There is one active verification and one latest request revision.
6. The engine keeps the verified file handle open across playback. Replacement stages verified bytes before activation. The installer retained the old target throughout the forced activation failure.
7. An independent reviewer supplied the new local-status acceptance criteria before the implementation. The two regression harnesses use production paths. Existing release acceptance criteria remain in force.
8. Manual rollback here selects a retained launcher with the same codec. Testing a production version transition through Settings requires a trusted compatible second package, startup verification and recipient evidence. Independent review and owner sign-off are pending.
