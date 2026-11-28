# Owner runbook — XPS 13 and desktop validation
Use this runbook to collect private inputs, run the hardware probes and measure whole-laptop energy. [Phase 0 scope](PHASE_0.md) · [Verification rules](SELF_CHECK_METHODOLOGY.md)

## 1. First 15 minutes: clip inventory
1. Keep original camera cards/files backed up and read-only where possible. Pick 2–3 short actual files that showed SW, preferably each recording mode (XAVC S, S-I, HS); add 4:2:0 and a long clip. Retain original XML/proxy structure. Do not upload media unless deliberately authorized.
2. Install a trusted MediaInfo or use a trusted pinned ffprobe/FFmpeg build; no codec pack or driver changes just to collect metadata.
3. Run the commands in PHASE_0 §2. Review metadata for codec_name/profile/pix_fmt, dimensions, frame rate/time base, bit rate, color fields, audio and GOP. MediaInfo helps differentiate All-Intra vs Long GOP. `h264 + yuv422p10le` is the critical AVC route; `hevc + yuv422p10le` is the HEVC route. No guessing from extension.
4. Fill `templates/PRIVATE_SAMPLE_MANIFEST.json` locally, replacing placeholders; keep real paths private. Redact before sharing. Give Codex only sanitized inventory and test outputs as needed.
5. Record Windows build, actual Intel driver/runtime versions, mpv/PotPlayer/Windows Media Player versions, display settings, and baseline file behavior. Do not change drivers mid-comparison.

### HW-000 private collection

Run these commands from the project root in Windows PowerShell 5.1 or later on x64 Windows. Use a local directory under your account outside the repository and the camera card. The example uses Local AppData. The initial download contains ffprobe and the optional synthetic-fixture generator. You can transfer this verified archive to an offline XPS. Collection itself uses local files.

If Windows PowerShell disables local scripts by default, start a session for the reviewed project scripts with `powershell.exe -NoProfile -ExecutionPolicy RemoteSigned`. This setting lasts for that process and respects Group Policy.

~~~powershell
$ErrorActionPreference = 'Stop'
$private = [IO.Directory]::CreateDirectory((Join-Path $env:LOCALAPPDATA 'LightweightPlayer\HW-000')).FullName
$toolsDir = (New-Item -ItemType Directory -Path (Join-Path $private ('tools-' + [guid]::NewGuid().ToString('N')))).FullName
$pin = Get-Content -Raw -LiteralPath .\scripts\hw000-tools.json | ConvertFrom-Json
$zip = Join-Path $toolsDir 'tools.zip'
Invoke-WebRequest -UseBasicParsing -Uri $pin.archiveUrl -OutFile $zip
if ((Get-FileHash -LiteralPath $zip).Hash -ne $pin.archiveSha256) { throw 'Archive SHA-256 mismatch.' }
Expand-Archive -LiteralPath $zip -DestinationPath $toolsDir
$probe = Join-Path $toolsDir $pin.ffprobe
$probeHash = (Get-FileHash -LiteralPath $probe).Hash
~~~

Keep the verified executable and its digest for subsequent runs. The archive URL, release and expected SHA-256 come from the [pinned Windows package manifest](https://raw.githubusercontent.com/microsoft/winget-pkgs/master/manifests/g/Gyan/FFmpeg/Essentials/8.1.1/Gyan.FFmpeg.Essentials.installer.yaml). The binaries are local diagnostic tools. Distribution and licensing remain open for M1.

Replace the example paths with selected originals. First record the reference digests and technical fields for [HW-AC-00](../tests/acceptance/HW-AC-00.md). Run the independent stream listing from [Phase 0 §2](PHASE_0.md). In MediaInfo, open each original and choose **View → Tree**. Record the video track index, format profile, chroma, depth, GOP and timing before inspecting collector output. Independent bitstream evidence can supply the reference when MediaInfo is unavailable. Use camera recording metadata to confirm the XAVC mode. A P- or B-picture establishes inter-picture coding. A first I-picture alone leaves All-Intra unresolved.

~~~powershell
$clips = @('D:\Camera\clip-one.MP4', 'D:\Camera\clip-two.MP4')
$before = @(foreach ($clip in $clips) { (Get-FileHash -LiteralPath $clip -Algorithm SHA256).Hash })
$reference = (New-Item -ItemType Directory -Path (Join-Path $private ('reference-' + [guid]::NewGuid().ToString('N')))).FullName
for ($i = 0; $i -lt $clips.Count; $i++) {
    $report = Join-Path $reference ('sample-{0:D3}.json' -f ($i+1))
    & $probe -v error -protocol_whitelist file -format_whitelist mov,matroska,webm,mxf,mpegts,mpeg,avi,h264,hevc,ivf -show_format -show_streams -of json -o $report -i $clips[$i]
    if ($LASTEXITCODE -ne 0) { throw "Reference probe failed at input $($i+1)." }
}
~~~

Run the collector after recording the reference. Each run creates a fresh private directory with a manifest and a report per clip. Input order determines the opaque sample IDs. Compare the inventory to the reference and recompute each original's hash.

~~~powershell
$manifest = .\scripts\Collect-Hw000.ps1 -ClipPath $clips -PrivateDirectory $private -FfprobePath $probe -FfprobeSha256 $probeHash
$samples = (Get-Content -Raw -Encoding UTF8 -LiteralPath $manifest | ConvertFrom-Json).samples
if ($samples.Count -ne $clips.Count) { throw 'Sample count mismatch.' }
for ($i = 0; $i -lt $clips.Count; $i++) {
    $after = (Get-FileHash -LiteralPath $clips[$i] -Algorithm SHA256).Hash
    if ($after -ne $before[$i] -or $samples[$i].sha256 -ne $after) { throw "Digest mismatch at input $($i+1)." }
}
Get-Item -LiteralPath $manifest
~~~

The per-clip report preserves stream indices, technical audio/video fields, container duration/bitrate and ffprobe build information. The manifest's frame rate is the video stream's reported average rate. Its duration and bitrate come from that stream when available. If several video tracks exist, use the raw report to select the intended index and enter its fields privately. The collector leaves GOP, camera mode and capture timing for owner review. For synthetic controls add the **-Synthetic** switch.

Review a fresh summary before sharing it. Include only the opaque ID, codec/profile, pixel format, chroma/depth, dimensions, average frame rate, GOP and confirmed camera mode. Mark unresolved fields unknown and list missing recording modes. The manifest, raw JSON, private paths, sidecar data, hashes and original clips stay local by default.

## 2. Hardware validation session
### HW-001 environment and fixtures

Use the same verified archive as HW-000. Start in the project root with the private directory, manifest and tool variables from §1. An environment record links the exact manifest hash to the OS build, graphics driver inventory, tool versions and script hashes. Each invocation creates a new private run directory. The collector reads the manifest directly and does not follow media paths inside it.

~~~powershell
$bin = Split-Path -Parent $probe
$environment = .\scripts\Collect-Hw001.ps1 -ManifestPath $manifest -MachineAlias target-xps -BinDirectory $bin -PrivateDirectory $private
$fixtures = .\tools\testmedia\New-Phase0Fixtures.ps1 -BinDirectory $bin -PrivateDirectory $private
$validation = .\tools\testmedia\Test-Phase0Fixtures.ps1 -BinDirectory $bin -FixtureDirectory $fixtures
Get-Item -LiteralPath $environment,$validation
~~~

Five generated files cover AVC and HEVC 4:2:0, AVC 4:2:2 10-bit Long GOP and All-Intra, and HEVC 4:2:2 10-bit Long GOP. The verifier checks every frame index with software decoding, compares the declared and observed stream fields and checks each GOP. A completed generator or validation directory has its respective final JSON. Interrupted runs can leave private partial files. Run the repeat and failure controls with the following command.

~~~powershell
.\tests\collection\Test-Hw001.ps1 -BinDirectory $bin
~~~

### Hardware probes

From the project root in PowerShell, use the private directory, pinned FFmpeg bin, environment report and fixture directory created above. The tool bootstrap downloads portable archives and checks their SHA-256. The native build uses those local sources and writes binary digests to `build-info.json`. Build and test both configurations in separate directories.

~~~powershell
$toolRoot = .\scripts\Get-Phase0BuildTools.ps1 -PrivateDirectory $private
$build = Join-Path $toolRoot 'build-release'
.\scripts\Build-Phase0.ps1 -ToolRoot $toolRoot -BuildDirectory $build
.\scripts\Build-Phase0.ps1 -ToolRoot $toolRoot -BuildDirectory (Join-Path $toolRoot 'build-asan') -AddressSanitizer -Configuration Debug
$identity = Get-Content (Join-Path $build 'build-info.json') -Raw | ConvertFrom-Json
$ctx = @{EnvironmentRecord=$environment; PrivateDirectory=$private}
$query = @{Binary=(Join-Path $build 'decode_probe.exe'); BinarySha256=$identity.probeSha256}
$adapters = .\scripts\Invoke-NativeProbe.ps1 @ctx @query -ProbeArguments adapters
(Get-Content $adapters -Raw | ConvertFrom-Json).result.adapters | Format-List
~~~

Choose the intended hardware adapter from that list for the current Windows boot. Run the profile queries at each input's actual dimensions. A successful profile query records what the API advertised. The MF command enumerates registered hardware MFTs and records their CLSIDs if exposed.

~~~powershell
$luid = Read-Host 'Adapter LUID from the inventory'
$profiles = .\scripts\Invoke-NativeProbe.ps1 @ctx @query -ProbeArguments @('profiles','--adapter',$luid,'--width','384','--height','64')
$mf = .\scripts\Invoke-NativeProbe.ps1 @ctx -Binary (Join-Path $build 'mf_probe.exe') -BinarySha256 $identity.mfProbeSha256 -ProbeArguments discover
$mfAdapter = .\scripts\Invoke-NativeProbe.ps1 @ctx -Binary (Join-Path $build 'mf_probe.exe') -BinarySha256 $identity.mfProbeSha256 -ProbeArguments @('discover-adapter',$luid)
~~~

For the graphics debug run, use the Debug build on a Windows runner with Microsoft's **Graphics Tools** optional feature installed. Run the same adapter query with `--debug`. The private report records debug device creation, queue observations during the query, and DXGI reports taken before, during and after the lifetime of the graphics objects. Inspect the individual statuses if the process exits with code 2. [Debug lifetime criteria](../tests/acceptance/HW-002a-DEBUG-LIFETIME.md)

~~~powershell
$debugArgs = @('profiles','--adapter',$luid,'--width','384','--height','64','--debug')
$debugBuild = Join-Path $toolRoot 'build-asan'
$debugIdentity = Get-Content -LiteralPath (Join-Path $debugBuild 'build-info.json') -Raw | ConvertFrom-Json
$previousPath = $env:Path
try {
    $env:Path = (Join-Path $toolRoot 'llvm/llvm-mingw-20250826-ucrt-x86_64/bin') + ';' + $previousPath
    $debugReport = .\scripts\Invoke-NativeProbe.ps1 @ctx -Binary (Join-Path $debugBuild 'decode_probe.exe') -BinarySha256 $debugIdentity.probeSha256 -ProbeArguments $debugArgs
    $control = Join-Path $debugBuild 'hw002a_debug_control.exe'
    $controlReport = .\scripts\Invoke-NativeProbe.ps1 @ctx -Binary $control -BinarySha256 (Get-FileHash -LiteralPath $control).Hash -ProbeArguments @('--adapter',$luid)
} finally { $env:Path = $previousPath }
(Get-Content -LiteralPath $debugReport -Raw | ConvertFrom-Json).result
(Get-Content -LiteralPath $controlReport -Raw | ConvertFrom-Json).result
~~~

To check the installed Windows video decoders, use the generated fixture directory from HW-001. The Source Reader test runs headless and requests each output format explicitly. It records the negotiated decoder path, end-of-stream, sample storage, frame hashes and source times. For 10-bit 4:2:2, inspect the Y210/Y216 requests before consulting separately labeled 4:2:0 attempts. Each attempt carries its own decode, fidelity, timing and attribution verdict. These observations concern the Windows installation under test. [Windows output acceptance](../tests/acceptance/HW-002b-WINDOWS-OUTPUT.md)

~~~powershell
$windowsMatrix = .\scripts\Test-WindowsDecoder.ps1 @ctx -FixtureDirectory $fixtures -BinDirectory $bin -Binary (Join-Path $build 'mf_reader_probe.exe') -BinarySha256 $identity.mfReaderProbeSha256
$matrix = Get-Content -LiteralPath $windowsMatrix -Raw | ConvertFrom-Json
foreach ($row in $matrix.rows) {
    $row.attempts | Select-Object @{n='sample';e={$row.sampleId}},format,sourceMatching,
        @{n='decode';e={$_.verdict.decodeStatus}},@{n='fidelity';e={$_.verdict.sourceFidelityStatus}}
}
~~~

Run the clock check when decoded pictures match but their absolute timestamps differ. On these fixtures it reads the selected MP4 track's edit list and compares the ordinary movie clock with the original track clock. The result preserves the original verdict and reports the residual for every frame in 100 ns units. Only sequences with matching source pixels support a conclusion about the same pictures. [Edit-list timing criteria](../tests/acceptance/HW-002b-EDIT-TIMING.md)

~~~powershell
$clocks = .\scripts\Compare-MfEditTiming.ps1 -MatrixPath $windowsMatrix -BinDirectory $bin -PrivateDirectory $private -Binary (Join-Path $build 'mf_reader_probe.exe')
Get-Content -LiteralPath $clocks -Raw
~~~

Run the direct oneVPL D3D11 decoder on verified synthetic controls. The wrapper checks the selected input digest, independently decodes the selected stream in software, supplies access-unit lengths and demux timestamps, then compares all returned visible pixels and timestamps. With `-Present`, it opens a visible window for eligible progressive, limited-range BT.709 inputs. For the 16-frame controls it repeats the ordinary run and separately samples the processed back buffer. Each private `validation.json` distinguishes decode, submission, SDR pixel comparison and power.

~~~powershell
$native = @{Binary=(Join-Path $build 'vpl_probe.exe'); BinarySha256=$identity.vplProbeSha256; AdapterLuid=$luid; BinDirectory=$bin}
$fixtureManifest = Join-Path $fixtures 'fixtures.json'
foreach ($s in (Get-Content $fixtureManifest -Raw | ConvertFrom-Json).samples) {
    $result = .\scripts\Test-VplDecode.ps1 @ctx @native -FixtureManifest $fixtureManifest -ClipPath (Join-Path $fixtures $s.file) -SampleId $s.id -Codec $s.codec -PixelFormat $s.pixelFormat -ExpectedFrames 16 -Present
    if ($s.id -eq 'avc422-long') {
        .\tests\native\Test-Phase0NegativeControls.ps1 -ValidationJson $result -Binary $native.Binary -FixtureDirectory $fixtures -BinDirectory $bin -PrivateDirectory $private
    }
    Get-Content -LiteralPath $result -Raw
}
~~~

To test the decoder's handling of timestamp origin, run the following with the same adapter and native build. The headless diagnostic generates both open-GOP AVC inputs, compares all submitted packets and decoded pictures, and records separate full-source decoder results for each clock. The private report links the four native receipts and the negative controls. [Timestamp-origin acceptance](../tests/acceptance/HW-002-TIMESTAMP-ORIGIN.md)

~~~powershell
$origin = .\scripts\Test-VplTimestampOrigin.ps1 @ctx @native
Get-Content -LiteralPath $origin -Raw
$origin422 = .\scripts\Test-VplTimestampOrigin.ps1 @ctx @native -PixelFormat yuv422p10le
Get-Content -LiteralPath $origin422 -Raw
~~~

To compare VRR-compatible presentation against the synchronized control, use `-CompareVariableRefresh` on the same `Test-VplDecode.ps1` command. The flag runs both paths. The candidate uses a windowed flip-model swap chain, requests tearing support and submits each source frame at its own timestamp. Look under `variableRefreshTrial` in `validation.json` for the candidate submission and pixel results. The native receipts record the routed output, negotiated flags and submission clock. The experiment keeps the Windows display mode and driver settings in place. Confirmation of physical VRR requires a separate observation on that output. [VRR acceptance criteria](../tests/acceptance/PERF-AC-00-VRR.md)

For the in-video controls experiment, run the same `Test-VplDecode.ps1` command with `-FixtureManifest` and `-CompareStaticOverlay` on a generated 384×64, 16-frame control. Keep the window visible for all four conditions. The script first verifies exact decoded frames, source timestamps and baseline SDR colors. It then shows and hides a fixed opaque patch both on the video buffer and on a separate DirectComposition visual. The private `validation.json` contains a `staticOverlayTrial.conditions` entry for each route and state. Follow its `ordinary`, `capture` and `pixels` links for draw counts, submission data and independently checked video-buffer pixels. A separate target-window capture is needed to observe the combined image. Keep the desktop and other windows outside that capture. [Overlay acceptance criteria](../tests/acceptance/HW-004-OVERLAY.md)

For an owner-selected input, use the same wrapper with the actual `-ClipPath`, `-SampleId`, `-StreamIndex`, `-Codec`, `-PixelFormat` and a full frame count established by software decoding. Omit `-FixtureManifest` to bind the source to the HW-001 inventory. A decoder corruption flag fails strict decode even when every returned pixel matches. Unknown or contradictory color signaling and strict-decode failures prevent the native presentation check. Validation maps and copies have separate counters from ordinary presentation.

If a full-source report failed solely on a decoder flag and all reference hashes and timestamps matched, an optional diagnostic can test presentation from the first keyframe through EOF. `Test-KeyframeInterval.ps1` freezes the first demuxer key packet and independently decoded key-frame presentation time, rereads every original access unit, and checks each frame's expected timestamp, surface and corruption mask. Its output distinguishes the full-source verdict, the preroll, accepted submissions and unmeasured real RGB fidelity.

~~~powershell
.\scripts\Test-KeyframeInterval.ps1 -FullValidation $fullSourceReport -ClipPath $sourcePath -Binary $native.Binary -BinarySha256 $native.BinarySha256 -BinDirectory $bin -EnvironmentRecord $environment -PrivateDirectory $private
~~~

For stock mpv, obtain the portable archive identified by `scripts/stock-mpv-lock.json`, verify its archive SHA-256 and extract it to a private directory. The wrapper verifies the executable digest, shows a window and records active mode changes, periodic playback position, format and VO in private logs. Use the adapter name as reported by stock mpv. The stock observer does not measure internal transfers.

~~~powershell
$mpvExe = Read-Host 'Full path of the verified mpv.exe'
$gpu = Read-Host 'mpv D3D11 adapter name'
foreach ($s in (Get-Content $fixtureManifest -Raw | ConvertFrom-Json).samples) {
    .\scripts\Test-StockMpv.ps1 -MpvPath $mpvExe -AdapterName $gpu -ClipPath (Join-Path $fixtures $s.file) -SourceSha256 $s.sha256 -PrivateDirectory $private
}
~~~

This runs five explicit modes per clip. A strict mode can reach its 45-second timeout after decoder initialization fails. Its log preserves the failure stage. Check for both a stable active mode and advancing video frames before counting a successful route.

For the separate offline SDR comparison, select the retained stock `window-results.json` with its `window-check.lua`, mode logs and BGR frames, and the matching generated source's native `validation.json` from a run with `-Present`. Use the original fixture directory. Each comparison checks both captures against independently decoded source samples and timestamps. The reported image difference compares the stock renderer's window capture with the native video processor's back buffer. [SDR comparison criteria](../tests/acceptance/HW-004-STOCK-SDR-COMPARISON.md)

~~~powershell
$stockWindowResults = Read-Host 'Path to the stock window capture results'
$nativeValidation = Read-Host 'Path to the matching generated native validation.json'
$sdrComparison = .\scripts\Compare-StockSdr.ps1 -NativeValidation $nativeValidation -StockResults $stockWindowResults -FixtureDirectory $fixtures -BinDirectory $bin -PrivateDirectory $private
Get-Content -LiteralPath $sdrComparison -Raw
~~~

Run the stock FFmpeg comparison against the full-source `validation.json` from `Test-VplDecode.ps1` and the corresponding original input. Choose the adapter index and PCI vendor/device pair from the current DXGI inventory. The PCI pair alone cannot distinguish two identical GPU models.

~~~powershell
$adapterIndex = [int](Read-Host 'DXGI adapter index')
$pciId = Read-Host 'PCI vendor and device as four hex digits each, separated by a colon'
$stockResult = .\scripts\Test-StockFfmpeg.ps1 -ClipPath $sourcePath -ValidationJson $fullSourceReport -BinDirectory $bin -PrivateDirectory $private -AdapterIndex $adapterIndex -ExpectedPciId $pciId
(Get-Content -LiteralPath $stockResult -Raw | ConvertFrom-Json).results |
    Format-Table requested,status,observedDecoderOutput,decodedFrames,outputFrames,matchedOrderedRecords
~~~

For the generated D3D12VA comparison, add `-IncludeD3D12` to the FFmpeg command above. It appends a native hardware-frame sink and a separate validation download. Check `d3d12.progression`, `d3d12.pciAttribution` and `d3d12.orderedPixelAndTimeRecords` independently. The readback compares every frame with the software reference. [D3D12VA criteria](../tests/acceptance/HW-003-D3D12VA.md)

For the five 384×64 generated controls, add `-IncludeQsvD3D11Map` to test mapping Intel Quick Sync output to D3D11 hardware frames. FFmpeg creates a D3D11 device on the selected adapter, derives the QSV device from it and requests a direct, read-only map. Inspect `qsv-map-native` for the per-frame map and hardware-frame sink. The separate `qsv-map-download` row reads the mapped frames back and compares their full pixels and timestamps with the software reference. Both switches can be used together. Actual presentation and driver-internal transfers need their own measurements. [Direct mapping criteria](../tests/acceptance/HW-003-QSV-D3D11-MAP.md)

Each run checks software, D3D11 native output, D3D11 download, QSV native output and QSV download. The native checks require the requested hardware format at both the decoder output and the wrapped-frame sink. When a driver or decoder supplies software frames, the report records their format even if the sink rejects them. Software and explicit downloads compare every frame's timestamps, duration, size and SHA-256 with the saved reference. The report records unmeasured adapter LUID, presentation and energy separately.

Run the same critical sample matrix on 3090 desktop where useful; record expected SW on Sony 4:2:2 and verify 4:2:0 hardware. A successful desktop software run is not proof of 355 hardware. Run HDR tests on capable display only. Use synthetic known frame/color fixtures plus real clips. Copy sanitized reports from target device after review. Reviewer checks logs against claims and architecture recommendation. Missing clips/driver/device is a named blocker, not approval.

### Embedded libmpv on a real D3D11 window

Use the qualified offline codec build and its original mpv source archive. Set `$cold` to the extracted build root containing `player-launcher-manifest-first.json`, `$archive` to the pinned mpv source tarball, and `$toolRoot` to the provisioned native tool directory. Use the adapter LUID reported by the DXGI probe and the five generated SDR fixtures. The build produces the shared library and a small Windows host that renders into its own DXGI back buffer. [Embedded acceptance](../tests/acceptance/HW-003-004-MPV-QSV-D3D11.md)

~~~powershell
$embedded = .\scripts\Build-EmbeddedMpvProbe.ps1 -ColdBuildDirectory $cold -MpvSourceArchive $archive -ToolRoot $toolRoot -PrivateDirectory $private
$case = @{
    HostPath = $embedded.HostPath
    StageManifest = $embedded.StageManifest
    ManifestSha256 = $embedded.ManifestSha256
    FixtureDirectory = $fixtures
    AdapterLuid = $luid
    PrivateDirectory = $private
}
$matrix = .\scripts\Test-EmbeddedMpvD3D11.ps1 @case
$rows = (Get-Content -Raw -LiteralPath $matrix | ConvertFrom-Json).rows
$rows | Format-Table sample,mode,intent,hostPlaybackStatus,exitCode
~~~

The default matrix runs five explicit decode modes. Each case runs ordinary playback to EOF, reads the back buffer in a separate paused frame-step run, or closes the window during playback. Hardware requests disable software fallback. An unsupported selection can reach the host's 15-second deadline. The receipt records the failing mode, exit status, rendered frames, and modules bound to the staged build.

For an independent pixel check, choose a completed `pixels` row and the pinned FFmpeg tool directory. The comparison decodes the same generated input in software and checks the frame markers, the frozen playback position, sampled RGB and vertical chroma contrast. It also checks the host, library, source and process receipt. Ordinary playback runs collect timing and present submissions without reading back the image.

~~~powershell
$row = $rows | Where-Object { $_.sample -eq 'avc420-long' -and $_.mode -eq 'no' -and $_.intent -eq 'pixels' }
$library = Join-Path (Split-Path -Parent $embedded.HostPath) 'libmpv-2.dll'
.\scripts\Compare-EmbeddedMpv.ps1 -HostReceipt $row.report -RunReceipt ($row.report + '.run.json') -SampleId $row.sample -StageManifest $embedded.StageManifest -FixtureDirectory $fixtures -BinDirectory $bin -ExpectedLuid $luid -HostExecutable $embedded.HostPath -RuntimeLibrary $library -PrivateDirectory $private -MutationControls
~~~

For the isolated QSV experiment, use the library manifest digest from the independently reviewed build. `New-EmbeddedMpvProbeStage.ps1` pairs that library with the same diagnostic host and checks that every codec dependency matches the original build. The command creates a fresh private stage.

~~~powershell
$candidate = .\scripts\New-EmbeddedMpvProbeStage.ps1 -HostManifest $embedded.StageManifest -HostManifestSha256 $embedded.ManifestSha256 -LibraryManifest $reviewedLibraryManifest -LibraryManifestSha256 $reviewedLibraryDigest -LibraryDirectory $reviewedLibraryDirectory -PrivateDirectory $private
$case.HostPath = $candidate.HostPath
$case.StageManifest = $candidate.StageManifest
$case.ManifestSha256 = $candidate.ManifestSha256
.\scripts\Test-EmbeddedMpvD3D11.ps1 @case -Modes qsv -Interop qsv-d3d11-m0
~~~

The source-plane validation uses a separate instrumented build to read the mapped decoder texture before conversion. Keep the binaries and physical evidence in the private run folder.

To check the host during real playback and window shutdown, pass `-AddressSanitizer` to the embedded build command and use its resulting stage in the same tests. This instruments the host and pins its sanitizer DLL. The engine and codec libraries keep their qualified Release builds. Each process receipt records any sanitizer diagnostic files and exit status. Use a short private output path if Windows PowerShell reports that it cannot address the generated receipt names.

For the optional shader-startup comparison, use the staged QSV candidate and its original host-build manifest. Run one host configuration at a time with other builds and playback stopped. The runner opens ten fresh processes on the generated AVC 4:2:2 clip. The first populates a private shader directory. The remaining nine interleave cache-off, empty and populated directories. The comparison verifies the shader files and backend reuse messages, then checks first-frame timing and complete source coverage separately. [Shader comparison criteria](../tests/acceptance/HW-003-EMBEDDED-SHADER-CACHE.md)

~~~powershell
$experiment = .\scripts\Test-EmbeddedShaderCache.ps1 @case -HostBuildManifest $embedded.StageManifest -Configuration Release
.\scripts\Compare-EmbeddedShaderCache.ps1 -Experiment $experiment -ExperimentSha256 (Get-FileHash $experiment).Hash -FixtureDirectory $fixtures -BinDirectory $bin -PrivateDirectory $private
~~~

### Local preview shutdown regression

On an interactive Windows desktop, use the ordinary Release build, the mpv executable from the stock runtime lock, and the generated fixture and tool directories. The test stages a private installation and opens 13 short playback windows. Ten receive a Windows close request and three use the in-canvas **Close player** button. The private report records the HWND and process identities, playback progress, elapsed times, exit codes, and any timeout observations or cleanup. [Shutdown acceptance](../tests/acceptance/UI-LOCAL-CLOSE.md)

~~~powershell
.\tests\native\Test-LocalPlayerClose.ps1 -BuildDirectory $releaseBuild -MpvPath $mpv -FixtureDirectory $fixtures -BinDirectory $bin -PrivateDirectory $private
~~~

## 3. Matched power benchmark (PERF-000/001)
Compare Windows Media Player (built-in app), PotPlayer observed SW and any available HW path, stock mpv native hardware and software baseline, minimal candidate/player Eco/Balanced/Reference when implemented. For each tested source record whether playback succeeded, actual decoder path where independently observable, resolution/cadence/drops, output transform, presentation mode, CPU and GPU engines, whole-system energy. If unknown backend, label unknown. No inference from name.

### Setup
- Same laptop, driver, Windows build, power plan/Energy Saver, brightness (fixed value; ideally measured), refresh/resolution, HDR state, audio endpoint/volume, Wi-Fi/background state, app window/fullscreen size, source file, monitor, device temperature and battery SOC range. Prevent auto-brightness/adaptive refresh changing unless specifically measuring.
- Prefer battery discharge at stable SOC and no charging, or suitable external energy measurement with clear boundaries. Record battery wear/capacity, power sensor, sampling cadence and measurement uncertainty. Never compare wall/whole-system watts to CPU package watts. On AC, report charging state and meter boundary.
- Same output quality and playback rate; compare quality differences separately. Disable AI, subtitles, previews and diagnostic UI for baseline unless scenario explicitly calls for them. No unrelated background loads.
- Warm up, settle temperatures, then collect matched idle with same display conditions. Use a long file or repeat policy consistent for all apps (exclude loop transition or document it).

### Run

The Windows harness automates the stock mpv software and QSV copy-back subset. Keep the same internal display, brightness, refresh, HDR setting, power scheme, network state and desktop throughout. The script uses a fixed 960×540 window with audio disabled. Close unrelated workloads, unplug the laptop and leave it undisturbed during measurement. The command keeps the display awake until it finishes. The default three interleaved blocks take approximately 65 minutes.

~~~powershell
$meter = @{ClipPath=$sourcePath; SourceSha256=$sourceDigest; MpvPath=$mpvExe; AdapterName=$gpu; PrivateDirectory=$private}
.\scripts\Measure-Phase0Battery.ps1 @meter -PreflightOnly
$batteryRun = .\scripts\Measure-Phase0Battery.ps1 @meter
$analysis = .\scripts\Compare-Phase0Battery.ps1 -RunDirectory $batteryRun
Get-Content -LiteralPath $analysis -Raw
~~~

Set `$sourcePath` and `$sourceDigest` from the private inventory before running these commands. `-Blocks 1` runs one idle/software/QSV block in about 22 minutes and leaves the three-repeat comparison open. Each trial uses two minutes of warm-up and at least five measured minutes. A change in discharge state, settings, user input during the measured interval, significant background CPU load or missing qualifying playback ends the trial and preserves its trace. Reprepare the same conditions for a new run. Raw traces and launch arguments belong in the private run directory. Use the separate matched-player procedure below for Windows Media Player, PotPlayer and additional rendering candidates.

The meter reads Windows' aggregate remaining energy in mWh, checks a single absolute-capacity system battery, and records its reporting scale. Analysis uses each window's actual elapsed time and pairs active power with the same block's idle measurement. The reporting step and spread across runs determine which differences can be resolved. See the [battery acceptance case](../tests/acceptance/PERF-AC-00-BATTERY.md).

For unattended runs, `-InputRetries 2` allows up to two restarts across the entire run after desktop input interrupts a measured window. Each retry repeats the full warm-up and measurement in the same slot. Rejected receipts use the `rejected-` prefix and retain their own traces. The default stops at the first interruption. Playback logs are closed after the energy endpoint and checked against the measured interval.

`-BackgroundRetries` applies a separate budget of up to two fresh attempts after sustained background CPU load. Its default is zero. After a stopped run, `-FirstSlot N` starts a new private run directory at the interrupted one-based slot in the original order. Verify matching conditions, source, player, collector, observer, playback validator and timing before pairing segments. Keep the previous receipts and document the interruption and elapsed gap. A collector change that alters work during measurement starts a separate series.

New plans retain the localized `display.scheme` text and include its `display.schemeGuid`. Earlier plans contain the GUID in the text. Each sampling tick reads the active GUID, brightness, screen geometry, refresh and battery pack. Active trial receipts also record `playbackWindow.beginSeconds` and `endSeconds` in the player's log time basis. To repeat the playback check on a completed log, pass these offsets and the plan's `windowSeconds` to `scripts/Read-BatteryPlayback.ps1` with `-Log`, `-Mode`, `-BeginSeconds`, `-EndSeconds` and `-WindowSeconds`. The checker requires progressing playback time and estimated frame positions. [Polling criteria](../tests/acceptance/PERF-AC-00-POLL.md) · [Playback log criteria](../tests/acceptance/PERF-AC-00-LOG-ANALYSIS.md)

1. Log idle and active intervals; warm up (suggest 2 min), then 5–10 min minimum measurement, longer for coarse battery telemetry.
2. Repeat at least three times per supported configuration, alternate/interleave order to reduce thermal/SOC bias. Record raw start/end energy, elapsed time and drop counts. Use matched idle before/after or report drift.
3. Calculate mean whole-device W = energy Wh / duration h; incremental W = active minus matched idle. Record individual runs, median, min/max or spread; if measurement precision insufficient mark NOT_TESTED/BLOCKED for exact power target, no fake decimals. Report package power separately, not as whole system.
4. ETW/WPR/WPA, PresentMon or equivalent: capture CPU wake/activity, Video Decode/Video Processing/3D/Copy engine activity, present mode and pacing. Validate transfer path with actual engine instrumentation. Record instrumentation overhead; run separately if it perturbs energy.
5. Repeat relevant scenarios: hidden/visible UI, paused, scrub, subtitles, HDR/SDR, on battery vs AC separately, optional AI off/on (same model/settings). Record whether composition becomes ineligible for independent flip or overlay if observable.
6. Use `templates/POWER_REPORT.json` and `templates/POWER_REPORT.md`. Note unsupported/non-comparable cases instead of ranking them. No claim of 1–3 W or superiority without matched data. Compare to previous milestone; regressions need explanation/ADR.

## 4. Human check (per milestone, ~10 minutes)
- Open camera clip from card folder; first frame and inspector credible, controls inside canvas, no crop/layout shift.
- Hover/scrub across file, exact seek on release; verify proxy matches.
- Play/pause, J/K/L (reverse availability), comma/period, A/B and I/O, previous/next, speed reset; screenshot to file and clipboard, paste in editor; color looks consistent.
- Toggle inspector with Tab and F6 focus navigation; text copy, Chinese IME in URL field when implemented, native Alt/system shortcuts.
- Touchpad scroll does not change volume, pinch zoom if supported; drag zoomed view, double-click fullscreen preserves state. Check UI at 100% and 150% scaling, keyboard-only, Narrator; screen reader focus/labels; actual touch only if present.
- Change external monitor/audio endpoint, unplug charger, sleep/wake; verify geometry, color/audio and no duplicate session. Observe behavior on unsupported profile and explicit fallback.
- When available, test trim in Resolve and Catalyst Browse; verify source hash unchanged; confirm chosen frame and exclusive endpoint, metadata and A/V.
- Log at least one friction point even when tests pass. Use OWNER_SIGNOFF template; unavailable features get SKIPPED/NOT_TESTED, not PASS.

## 5. Sign-off
Send redacted hardware and power reports plus UX findings to independent reviewer. Approve or reject ADR and scope; sign off only on actual build IDs. Code/test changes after sign-off may invalidate results. No automatic acceptance based on agent confidence.
