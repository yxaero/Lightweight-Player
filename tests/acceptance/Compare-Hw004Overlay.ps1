#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$CaptureJson,
    [Parameter(Mandatory)][string]$FixtureDirectory,
    [Parameter(Mandatory)][ValidatePattern('^[A-Za-z0-9_-]{1,64}$')][string]$SampleId,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][ValidateSet('frame-hidden','frame-shown','visual-hidden','visual-shown')][string]$Mode,
    [string]$ReferenceCaptureJson
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')

function Read-LocalJson([string]$Path) {
    $file = Get-Phase0LocalItem $Path
    if ($file.Length -gt 4MB) { throw 'JSON input exceeds four MiB.' }
    [IO.File]::ReadAllText($file.FullName) | ConvertFrom-Json
}

function Test-Integer($Value) { return $Value -is [int] -or $Value -is [long] }

function Assert-Tuple($Actual, [int[]]$Wanted, [string]$Name) {
    if ($Actual -isnot [array] -or $Actual.Count -ne $Wanted.Count) { throw "Invalid $Name length." }
    for ($i=0; $i -lt $Wanted.Count; $i++) {
        if (!(Test-Integer $Actual[$i]) -or $Actual[$i] -ne $Wanted[$i]) { throw "Unexpected $Name at index $i." }
    }
}

function Read-Capture([string]$Path, [string]$Condition) {
    $capture = Read-LocalJson $Path
    $run = $capture.result
    $p = $run.presentation
    $o = $p.overlay
    $wantedPath = if ($Condition.StartsWith('frame-')) { 'in-frame' } else { 'separate-visual' }
    $wantedCodec = if ($canonical[0].codec -ceq 'h264') { 'avc' } else { 'hevc' }
    if ($capture.arguments -isnot [array] -or $capture.arguments.Count -ne 6) { throw [IO.EndOfStreamException]::new('Missing native capture arguments.') }
    if ($capture.arguments[5] -cne "overlay-$Condition-check" -or $capture.arguments[1] -cne $wantedCodec -or
        $capture.arguments[4] -cne '16' -or $capture.arguments[0] -notmatch '^[0-9a-f]{8}:[0-9a-f]{8}$' -or
        $capture.arguments[0] -ine $run.requestedLuid -or $capture.arguments[0] -ine $p.outputLuid -or
        $capture.arguments[0] -ine $run.surface.adapterLuid) { throw 'Native capture arguments do not match the expected stage, source format, frame count or adapter.' }
    if ($capture.sourceSha256 -isnot [string] -or $capture.sourceSha256 -ine $report.sourceSha256) { throw 'Capture source digest differs from the selected generated source.' }
    if ($run.status -cne 'PASS' -or $run.renderStatus -cne 'PASS' -or $capture.exitCode -ne 0 -or
        $o.path -cne $wantedPath -or $o.shown -isnot [bool] -or $o.shown -ne $Condition.EndsWith('-shown')) {
        throw "Capture does not establish the requested $Condition path and state."
    }
    Assert-Tuple $p.size @(384,64) 'buffer size'
    Assert-Tuple $p.sourceRect @(0,0,384,64) 'source rectangle'
    Assert-Tuple $p.destinationRect @(0,0,384,64) 'destination rectangle'
    Assert-Tuple $o.rect @(192,16,288,48) 'overlay rectangle'
    Assert-Tuple $o.rgba @(240,64,192,255) 'opaque overlay RGBA'
    $expectedColors=@{outputFormat='B8G8R8A8_UNORM';inputColor='YCBCR_STUDIO_G22_LEFT_P709';outputColor='RGB_FULL_G22_NONE_P709'}
    foreach ($key in $expectedColors.Keys) {
        if ($p.$key -isnot [string] -or [string]::IsNullOrWhiteSpace($p.$key)) { throw [IO.EndOfStreamException]::new("Missing observed $key.") }
        if ($p.$key -cne $expectedColors[$key]) { throw "Observed $key differs from the SDR control." }
    }
    if ($run.timestamps90k -isnot [array]) { throw [IO.EndOfStreamException]::new('Missing source timestamps.') }
    Assert-Tuple $run.timestamps90k $expectedPts 'canonical source timestamps'
    foreach ($name in 'blits','acceptedPresents','validationCopies','validationMaps') {
        if (!(Test-Integer $p.$name) -or $p.$name -ne 16) { throw "Incomplete capture counter $name." }
    }
    if (!(Test-Integer $run.decodedFrames) -or $run.decodedFrames -ne 16 -or
        $o.rgbSamples -isnot [array] -or $o.rgbSamples.Count -ne 16) { throw 'Expected 16 decoded frames and 16 overlay sample sets.' }
    for ($frame=0; $frame -lt 16; $frame++) {
        $points = $o.rgbSamples[$frame]
        if ($points -isnot [array] -or $points.Count -ne 6) { throw "Expected six overlay points at frame $frame." }
        for ($i=0; $i -lt 6; $i++) {
            $point = $points[$i]
            if ($point -isnot [array] -or $point.Count -ne 5) { throw "Malformed overlay point $i at frame $frame." }
            Assert-Tuple ($point[0..1]) $sites[$i] "overlay coordinates at frame $frame, site $i"
            foreach ($v in $point[2..4]) {
                if (!(Test-Integer $v) -or $v -lt 0 -or $v -gt 255) { throw "Invalid eight-bit RGB at frame $frame, site $i." }
            }
        }
    }
    return $capture
}

function Assert-ReferencePair($Candidate,$Reference) {
    foreach ($field in 'machineAlias','probeSha256','environmentSha256') {
        if ([string]::IsNullOrWhiteSpace($Candidate.$field) -or $Candidate.$field -cne $Reference.$field) { throw "Frame-hidden reference has a different or missing $field." }
    }
    $a = $Candidate.result.presentation
    $b = $Reference.result.presentation
    for ($i=0; $i -lt 5; $i++) {
        if ($Candidate.arguments[$i] -isnot [string] -or [string]::IsNullOrWhiteSpace($Candidate.arguments[$i]) -or
            $Candidate.arguments[$i] -cne $Reference.arguments[$i]) { throw 'Native reference and candidate inputs differ.' }
    }
    foreach ($name in 'outputDevice','outputLuid','outputFormat','inputColor','outputColor','processorInputFormat') {
        if ([string]::IsNullOrWhiteSpace([string]$a.$name) -or $a.$name -cne $b.$name) { throw "Frame-hidden reference has a different or missing $name." }
    }
    Assert-Tuple $a.destinationRect $b.destinationRect 'matched destination rectangle'
    $pts = $Candidate.result.timestamps90k
    if ($pts -isnot [array] -or $pts.Count -ne 16) { throw 'Missing candidate source timeline.' }
    Assert-Tuple $Reference.result.timestamps90k $pts 'matched 90 kHz source timeline'
}

# Same limited-range BT.709 transform and same 3x3 flatness bound as HW-004-SDR-PIXELS.
function Read-PlaneCode([int]$Index) {
    if ($bytesPerCode -eq 1) { return [int]$pixels[$Index] }
    return [int]$pixels[2*$Index] + 256*[int]$pixels[2*$Index+1]
}

function Get-SourceRgb([int]$Frame,[int]$X,[int]$Y) {
    $start = $Frame*(24576+2*$chromaSamples)
    $uv = [int][math]::Floor($Y/$verticalDivisor)*192 + [int][math]::Floor($X/2)
    $luma = ((Read-PlaneCode ($start+384*$Y+$X))/$codeScale-16)/219
    $cb = ((Read-PlaneCode ($start+24576+$uv))/$codeScale-128)/224
    $cr = ((Read-PlaneCode ($start+24576+$chromaSamples+$uv))/$codeScale-128)/224
    $red = $luma+1.5748*$cr
    $blue = $luma+1.8556*$cb
    $green = ($luma-0.2126*$red-0.0722*$blue)/0.7152
    foreach ($v in $red,$green,$blue) { [int][math]::Round(255*[math]::Max(0.0,[math]::Min(1.0,$v)),[MidpointRounding]::AwayFromZero) }
}

function Record-Mismatch([int]$Frame,[int]$Index,[string]$Kind,$Actual,$Lower,$Upper) {
    if ($failedPoints.Add(6*$Frame+$Index)) { $report.pixelErrors++ }
    if ($report.firstMismatches.Count -lt 8) {
        $report.firstMismatches += [ordered]@{frame=$Frame;site=$sites[$Index];check=$Kind;actual=$Actual;minimum=$Lower;maximum=$Upper}
    }
}

$sites = @(@(208,24),@(240,32),@(272,40),@(176,24),@(304,32),@(240,56))
$failedPoints = [Collections.Generic.HashSet[int]]::new()
$report = [ordered]@{test='HW-004-OVERLAY-BUFFER'; status='BLOCKED'; reason=$null; observation='video back buffer before composition';
    mode=$Mode; syntheticId=$SampleId; sourceSha256=$null; sdr=$null; hiddenReference=$null; frames=0; sites=$sites; independentFlatPoints=0;
    independentPatchPoints=0; edgeEnvelopePoints=0; exactEdgeSource='no non-flat video sites'; matchedHiddenEdgePoints=0;
    maxComparableChannelError=0; pixelErrors=0; firstMismatches=@()}
$errorStatus = 'BLOCKED'
$sourceHandle=$null; $tools=$null; $raw=$null
try {
    $specFile = Join-Path $PSScriptRoot '../../tools/testmedia/fixtures.json'
    $spec = Read-LocalJson $specFile
    $manifest = Read-LocalJson (Join-Path $FixtureDirectory 'fixtures.json')
    $entry = @($manifest.samples | Where-Object id -ceq $SampleId)
    $canonical = @($spec.samples | Where-Object id -ceq $SampleId)
    $errorStatus = 'FAIL'
    if ($spec.frames -ne 16 -or $spec.rate -cne '30000/1001' -or $manifest.frames -ne $spec.frames -or $manifest.rate -cne $spec.rate -or
        $manifest.source -cne 'synthetic' -or $manifest.specificationSha256 -ine (Get-FileHash -LiteralPath $specFile).Hash -or
        $manifest.generatorSha256 -ine (Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../../tools/testmedia/New-Phase0Fixtures.ps1')).Hash -or
        $canonical.Count -ne 1 -or $entry.Count -ne 1 -or $entry[0].source -cne 'synthetic' -or $entry[0].file -cne ($SampleId+'.mp4') -or
        $entry[0].codec -cne $canonical[0].codec -or $entry[0].pixelFormat -cne $canonical[0].pixelFormat -or $entry[0].gop -cne $canonical[0].gop) {
        throw 'Fixture identity differs from the canonical generated specification.'
    }
    $clip = Get-Phase0LocalItem (Join-Path $FixtureDirectory $entry[0].file)
    if ($clip.Length -gt 16MB) { throw 'Synthetic input exceeds sixteen MiB.' }
    $sourceHandle = $clip.Open([IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
    $report.sourceSha256 = (Get-FileHash -InputStream $sourceHandle).Hash
    if ($entry[0].sha256 -ine $report.sourceSha256) { throw 'Synthetic fixture digest mismatch.' }
    $expectedPts=@(for ($i=0;$i -lt 16;$i++) { $i*3003 })
    $capture = Read-Capture $CaptureJson $Mode
    $reference = $null
    if ($ReferenceCaptureJson -and $Mode -cne 'frame-hidden') {
        $reference = Read-Capture $ReferenceCaptureJson 'frame-hidden'
        Assert-ReferencePair $capture $reference
        # Verify the proposed reference as its own generated control. This also checks its
        # frame markers, all original SDR sites and all six video sites. Depth is bounded to one.
        $refVerdict=(& $PSCommandPath -CaptureJson $ReferenceCaptureJson -FixtureDirectory $FixtureDirectory -SampleId $SampleId -BinDirectory $BinDirectory -Mode frame-hidden) | ConvertFrom-Json
        $report.hiddenReference=[ordered]@{status=$refVerdict.status;reason=$refVerdict.reason}
        if ($refVerdict.status -cne 'PASS') {
            $errorStatus=if ($refVerdict.status -ceq 'FAIL') {'FAIL'} else {'BLOCKED'}
            throw ('Frame-hidden reference did not pass independent verification. '+$refVerdict.reason)
        }
    }
    $errorStatus = 'BLOCKED'
    # Invoke as a child script so its exit code cannot discard its structured FAIL.
    $sdrScript = Join-Path $PSScriptRoot 'Compare-Hw004Sdr.ps1'
    $sdr = (& $sdrScript -CaptureJson $CaptureJson -FixtureDirectory $FixtureDirectory -SampleId $SampleId -BinDirectory $BinDirectory) | ConvertFrom-Json
    if ($sdr.status -cnotin 'PASS','FAIL','BLOCKED') { throw 'Existing marker and SDR oracle did not return a recognized verdict.' }
    $report.sdr = [ordered]@{status=$sdr.status;markerErrors=$sdr.markerErrors;flatPointErrors=$sdr.flatPointErrors;rowPairErrors=$sdr.rowPairErrors}
    if ($sdr.status -cne 'PASS') { $errorStatus=$sdr.status; throw 'Existing 26-point marker and SDR checks did not pass.' }
    $tools=Open-Phase0Tools $BinDirectory
    $clockArgs=@('-v','error','-select_streams','v:0','-read_intervals','%+#17','-show_entries','stream=time_base:frame=pts',
        '-of','json','-protocol_whitelist','file','-f','mov','-i',$clip.FullName)
    $clock=(Invoke-Phase0Tool $tools['ffprobe.exe'].Name $clockArgs) | ConvertFrom-Json
    if ($clock.streams.Count -ne 1 -or $clock.frames.Count -ne 16 -or $clock.streams[0].time_base -notmatch '^([1-9]\d*)/([1-9]\d*)$') { throw 'Missing independent source timeline.' }
    $numerator=[long]$Matches[1]; $denominator=[long]$Matches[2]
    for ($i=0; $i -lt 16; $i++) {
        $pts=$clock.frames[$i].pts
        if (!(Test-Integer $pts) -or [decimal]$pts*$numerator*90000 -ne [decimal]$expectedPts[$i]*$denominator) {
            $errorStatus='FAIL'; throw "Generated file PTS differs from canonical timeline at frame $i."
        }
    }
    $raw=Join-Path ([IO.Path]::GetTempPath()) ('hw004-overlay-'+[guid]::NewGuid().ToString('N')+'.yuv')
    $format=$canonical[0].pixelFormat
    $argsForDecode=@('-nostdin','-v','error','-xerror','-hwaccel','none','-threads','1','-protocol_whitelist','file','-f','mov',
        '-c:v',$canonical[0].codec,'-i',$clip.FullName,'-map','0:v:0','-an','-sn','-fps_mode','passthrough','-frames:v','17','-pix_fmt',$format,'-f','rawvideo',$raw)
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name $argsForDecode)
    $bytesPerCode=if ($format -ceq 'yuv420p') {1} else {2}
    $codeScale=if ($bytesPerCode -eq 1) {1} else {4}
    $verticalDivisor=if ($format -ceq 'yuv422p10le') {1} else {2}
    $chromaSamples=24576/(2*$verticalDivisor)
    if ((Get-Item -LiteralPath $raw).Length -ne 16*$bytesPerCode*(24576+2*$chromaSamples)) { throw 'Software decode has an unexpected size.' }
    $pixels=[IO.File]::ReadAllBytes($raw)
    $missingReference=$false
    for ($f=0; $f -lt 16; $f++) {
        for ($i=0; $i -lt $sites.Count; $i++) {
            $x,$y=$sites[$i]
            $actual=$capture.result.presentation.overlay.rgbSamples[$f][$i][2..4]
            if ($Mode -ceq 'frame-shown' -and $i -lt 3) {
                $wanted=@(240,64,192)
                $check='opaque patch'
                $report.independentPatchPoints++
            } else {
                $center=@(Get-SourceRgb $f $x $y)
                $lo=$center.Clone(); $hi=$center.Clone()
                foreach ($dy in -1,0,1) {
                    foreach ($dx in -1,0,1) {
                        $rgb=@(Get-SourceRgb $f ($x+$dx) ($y+$dy))
                        for ($c=0; $c -lt 3; $c++) { $lo[$c]=[math]::Min($lo[$c],$rgb[$c]); $hi[$c]=[math]::Max($hi[$c],$rgb[$c]) }
                    }
                }
                $flat=$true
                for ($c=0; $c -lt 3; $c++) { if ($center[$c]-$lo[$c] -gt 2 -or $hi[$c]-$center[$c] -gt 2) { $flat=$false } }
                if ($flat) { $report.independentFlatPoints++; $wanted=$center; $check='software flat RGB' }
                else {
                    $report.edgeEnvelopePoints++
                    $lower=@($lo | ForEach-Object {[math]::Max(0,$_-3)})
                    $upper=@($hi | ForEach-Object {[math]::Min(255,$_+3)})
                    for ($c=0; $c -lt 3; $c++) {
                        if ($actual[$c] -lt $lower[$c] -or $actual[$c] -gt $upper[$c]) {
                            Record-Mismatch $f $i 'software neighborhood envelope' $actual $lower $upper
                            break
                        }
                    }
                    if ($Mode -ceq 'frame-hidden') { $report.exactEdgeSource='reference-only'; continue }
                    $report.exactEdgeSource='matched frame-hidden capture'
                    if (!$reference) { $missingReference=$true; continue }
                    $wanted=$reference.result.presentation.overlay.rgbSamples[$f][$i][2..4]
                    $check='matched frame-hidden edge RGB'
                    $report.matchedHiddenEdgePoints++
                }
            }
            $distance=0
            for ($c=0; $c -lt 3; $c++) { $distance=[math]::Max($distance,[math]::Abs([int]$wanted[$c]-[int]$actual[$c])) }
            $report.maxComparableChannelError=[math]::Max($distance,$report.maxComparableChannelError)
            if ($distance -gt 3) {
                $lower=@($wanted | ForEach-Object {[math]::Max(0,$_-3)})
                $upper=@($wanted | ForEach-Object {[math]::Min(255,$_+3)})
                Record-Mismatch $f $i $check $actual $lower $upper
            }
        }
        $report.frames++
    }
    if ($report.pixelErrors) { $report.status='FAIL'; $report.reason='Captured RGB differs from a bounded source, patch or matched hidden reference.' }
    elseif ($missingReference) { $report.reason='Non-flat video sites require the matched frame-hidden capture.' }
    else {
        $report.status='PASS'
        $report.reason='The original marker and SDR checks passed. All six video-buffer sites per frame met their listed source, patch or matched-reference checks.'
    }
} catch [IO.EndOfStreamException] {
    $report.status='BLOCKED'
    $report.reason=$_.Exception.Message
} catch {
    $report.status=$errorStatus
    $report.reason=$_.Exception.Message
} finally {
    if ($raw -and [IO.File]::Exists($raw)) { [IO.File]::Delete($raw) }
    if ($tools) { foreach ($h in $tools.Values) { $h.Dispose() } }
    if ($sourceHandle) { $sourceHandle.Dispose() }
}
$report | ConvertTo-Json -Depth 8
