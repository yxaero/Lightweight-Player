#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$CaptureJson,
    [Parameter(Mandatory)][string]$FixtureDirectory,
    [Parameter(Mandatory)][ValidatePattern('^[A-Za-z0-9_-]+$')][string]$SampleId,
    [Parameter(Mandatory)][string]$BinDirectory
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')

function Read-BoundedJson([string]$Path) {
    $file = Get-Phase0LocalItem $Path
    if ($file.Length -gt 4MB) { throw 'Unexpectedly large JSON input.' }
    [IO.File]::ReadAllText($file.FullName) | ConvertFrom-Json
}

function Test-SourceColor($Stream, $Frames) {
    $wanted = @{color_range='tv';color_space='bt709';color_transfer='bt709';color_primaries='bt709'}
    foreach ($name in $wanted.Keys) {
        if ($Stream.$name -and $Stream.$name -notin 'unknown','unspecified','N/A' -and
            $Stream.$name -cne $wanted[$name]) { throw "Conflicting stream color field $name." }
        foreach ($frameTag in $Frames) {
            if ($frameTag.$name -cne $wanted[$name]) { throw "Decoded frame color field $name is absent or contradictory." }
        }
    }
}

# Little-endian planar samples returned by the software decoder without format conversion.
function Read-Code([int]$Position) {
    if ($sampleBytes -eq 1) { return [int]$pixels[$Position] }
    $offset = 2 * $Position
    return ([int]$pixels[$offset] + 256 * [int]$pixels[$offset + 1])
}

function Get-ReferenceRgb([int]$Frame, [int]$X, [int]$Y) {
    $start = $Frame * ($lumaSamples + 2 * $chromaSamples)
    $uv = [int][math]::Floor($Y / $verticalDivisor) * 192 + [int][math]::Floor($X / 2)
    $yCode = Read-Code ($start + $Y*384 + $X)
    $cbCode = Read-Code ($start + $lumaSamples + $uv)
    $crCode = Read-Code ($start + $lumaSamples + $chromaSamples + $uv)
    $yNorm = ($yCode / $codeScale - 16.0) / 219.0
    $cb = ($cbCode / $codeScale - 128.0) / 224.0
    $cr = ($crCode / $codeScale - 128.0) / 224.0
    $red = $yNorm + 2*(1-0.2126)*$cr
    $blue = $yNorm + 2*(1-0.0722)*$cb
    $green = ($yNorm - 0.2126*$red - 0.0722*$blue) / 0.7152
    foreach ($channel in $red,$green,$blue) {
        [int][math]::Round(255*[math]::Min(1.0,[math]::Max(0.0,$channel)),[MidpointRounding]::AwayFromZero)
    }
}

function Is-FlatInterior([int]$Frame, [int]$X, [int]$Y, [int[]]$Center) {
    # A two-code 3x3 neighborhood bound excludes edges. This selects reference sites
    # without inspecting the hardware result, including after chroma subsampling.
    foreach ($dy in -1,0,1) {
        foreach ($dx in -1,0,1) {
            if ($dx -eq 0 -and $dy -eq 0) { continue }
            $neighbor = @(Get-ReferenceRgb $Frame ($X+$dx) ($Y+$dy))
            for ($c=0;$c -lt 3;$c++) {
                if ([math]::Abs($Center[$c]-$neighbor[$c]) -gt 2) { return $false }
            }
        }
    }
    return $true
}

$manifest = Read-BoundedJson (Join-Path $FixtureDirectory 'fixtures.json')
$rows = @($manifest.samples | Where-Object { $_.id -ceq $SampleId })
if ($manifest.source -cne 'synthetic' -or $rows.Count -ne 1 -or $rows[0].source -cne 'synthetic' -or
    $rows[0].file -cne ($SampleId+'.mp4')) { throw 'Expected an identified synthetic sample.' }
$clip = Get-Phase0LocalItem (Join-Path $FixtureDirectory $rows[0].file)
if ($clip.Length -gt 16MB -or (Get-FileHash -LiteralPath $clip.FullName).Hash -ne $rows[0].sha256) {
    throw 'Synthetic fixture size or digest mismatch.'
}
$capture = Read-BoundedJson $CaptureJson
if ($capture.result) { $capture = $capture.result }
$present = $capture.presentation
if ($capture.status -ne 'PASS' -or ($present.size -join ',') -ne '384,64' -or
    ($present.sourceRect -join ',') -ne '0,0,384,64' -or $present.outputFormat -cne 'B8G8R8A8_UNORM' -or
    $present.inputColor -cne 'YCBCR_STUDIO_G22_LEFT_P709' -or $present.outputColor -cne 'RGB_FULL_G22_NONE_P709' -or
    $present.rgbSamples.Count -ne 16 -or $present.validationMaps -ne 16 -or $present.validationCopies -ne 16 -or
    $present.blits -ne 16 -or $present.acceptedPresents -ne 16) { throw 'Incomplete or incompatible SDR capture.' }

$tools = Open-Phase0Tools $BinDirectory
$raw = Join-Path ([IO.Path]::GetTempPath()) ('hw004-reference-'+[guid]::NewGuid().ToString('N')+'.yuv')
try {
    $inputArgs = @('-protocol_whitelist','file','-f','mov','-i',$clip.FullName)
    $referenceUpper = 17
    $listing = Invoke-Phase0Tool $tools['ffprobe.exe'].Name (@('-v','error','-select_streams','v:0','-read_intervals',('%+#'+$referenceUpper),'-show_entries',
        'stream=codec_name,pix_fmt,width,height,color_range,color_space,color_transfer,color_primaries:frame=pix_fmt,width,height,color_range,color_space,color_transfer,color_primaries','-of','json')+$inputArgs) | ConvertFrom-Json
    if ($listing.streams.Count -ne 1 -or $listing.frames.Count -ne 16) { throw 'Expected one video stream and 16 independently decoded frame records.' }
    $stream = $listing.streams[0]
    if ($stream.width -ne 384 -or $stream.height -ne 64 -or $stream.codec_name -cne $rows[0].codec -or
        $stream.pix_fmt -cne $rows[0].pixelFormat -or $stream.pix_fmt -notin 'yuv422p10le','yuv420p10le','yuv420p') { throw 'Source format differs from fixture or SDR contract.' }
    foreach ($frameTag in $listing.frames) {
        if ($frameTag.pix_fmt -cne $stream.pix_fmt -or $frameTag.width -ne 384 -or $frameTag.height -ne 64) { throw 'Decoded frame layout changed.' }
    }
    Test-SourceColor $stream $listing.frames
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name (@('-nostdin','-v','error','-xerror','-hwaccel','none','-threads','1')+$inputArgs+
        @('-map','0:v:0','-an','-sn','-fps_mode','passthrough','-frames:v',[string]$referenceUpper,'-c:v','rawvideo','-pix_fmt',$stream.pix_fmt,'-f','rawvideo',$raw)))
    $verticalDivisor = if ($stream.pix_fmt -ceq 'yuv422p10le') {1} else {2}
    $sampleBytes = if ($stream.pix_fmt -ceq 'yuv420p') {1} else {2}
    $codeScale = if ($sampleBytes -eq 1) {1} else {4}
    $lumaSamples = 384*64
    $chromaSamples = $lumaSamples/(2*$verticalDivisor)
    if ((Get-Item -LiteralPath $raw).Length -ne 16*$sampleBytes*($lumaSamples+2*$chromaSamples)) { throw 'Unexpected reference frame count.' }
    $pixels = [IO.File]::ReadAllBytes($raw)
} finally {
    if ([IO.File]::Exists($raw)) { [IO.File]::Delete($raw) }
    foreach ($handle in $tools.Values) { $handle.Dispose() }
}

$maxFlatError = $null
$flatCount = 0
$dark = $false; $bright = $false; $chromatic = $false
$badMarkers = 0; $badFlat = 0; $badPairs = 0
$differences = @()
for ($n=0;$n -lt 16;$n++) {
    $frame = $present.rgbSamples[$n]
    if ($frame.Count -ne 26) { throw 'Captured point count mismatch.' }
    $bits = 0
    $expectedBlue = @(0,0); $actualBlue = @(0,0)
    for ($i=0;$i -lt 26;$i++) {
        $x = if ($i -lt 24) {8+16*$i} else {160}
        $y = if ($i -lt 24) {8} else {32+$i-24}
        $point = $frame[$i]
        if ($point.Count -ne 5 -or $point[0] -ne $x -or $point[1] -ne $y) { throw 'Captured sample coordinates mismatch.' }
        foreach ($v in $point[2..4]) {
            if ($null -eq $v -or $v -isnot [ValueType] -or $v -is [bool] -or [double]$v -ne [math]::Truncate([double]$v) -or
                $v -lt 0 -or $v -gt 255) { throw 'Captured color is not an eight-bit RGB tuple.' }
        }
        $rgb = @(Get-ReferenceRgb $n $x $y)
        if (Is-FlatInterior $n $x $y $rgb) {
            $flatCount++
            $luma = 0.2126*$rgb[0]+0.7152*$rgb[1]+0.0722*$rgb[2]
            $dark = $dark -or $luma -le 64; $bright = $bright -or $luma -ge 191
            $span = $rgb | Measure-Object -Minimum -Maximum
            $chromatic = $chromatic -or ($span.Maximum-$span.Minimum -ge 16)
            $errorCodes = 0
            for ($c=0;$c -lt 3;$c++) { $errorCodes = [math]::Max($errorCodes,[math]::Abs([int]$point[2+$c]-$rgb[$c])) }
            if ($null -eq $maxFlatError -or $errorCodes -gt $maxFlatError) { $maxFlatError = $errorCodes }
            if ($errorCodes -gt 3) { $badFlat++ }
        }
        if ($i -lt 24) {
            if ((0.2126*$point[2]+0.7152*$point[3]+0.0722*$point[4]) -gt 127.5) { $bits = $bits -bor (1 -shl $i) }
        } else { $expectedBlue[$i-24]=$rgb[2]; $actualBlue[$i-24]=$point[4] }
    }
    $index = $bits -band 0xfffff
    $parity = ($index -bxor ($index -shr 4) -bxor ($index -shr 8) -bxor ($index -shr 12) -bxor ($index -shr 16)) -band 15
    if ($index -ne $n -or ($bits -shr 20) -ne $parity) { $badMarkers++ }
    $delta = $expectedBlue[0]-$expectedBlue[1]
    if ($verticalDivisor -eq 1 -and [math]::Abs($delta) -ge 16) {
        $observedDelta = $actualBlue[0]-$actualBlue[1]
        if ([math]::Sign($delta) -ne [math]::Sign($observedDelta) -or 2*[math]::Abs($observedDelta) -lt [math]::Abs($delta)) { $badPairs++ }
        $differences += [ordered]@{frame=$n; expectedBlueDelta=$delta; observedBlueDelta=$observedDelta}
    }
}
$flatStatus = if ($badFlat) {'FAIL'} elseif ($dark -and $bright -and $chromatic) {'PASS'} else {'BLOCKED'}
$chromaStatus = if ($verticalDivisor -ne 1) {'SKIPPED'} elseif ($badPairs) {'FAIL'} elseif ($differences.Count) {'PASS'} else {'BLOCKED'}
$status = if ($badMarkers -or $flatStatus -eq 'FAIL' -or $chromaStatus -eq 'FAIL') {'FAIL'}
          elseif ($flatStatus -eq 'BLOCKED' -or $chromaStatus -eq 'BLOCKED') {'BLOCKED'} else {'PASS'}
[ordered]@{test='HW-004-SDR-PIXELS';status=$status;syntheticId=$SampleId;sourceFormat=$stream.pix_fmt;frames=16;
    markerErrors=$badMarkers; flatStatus=$flatStatus;flatPoints=$flatCount;maximumFlatChannelError=$maxFlatError;
    flatPointErrors=$badFlat;coverage=@{dark=$dark;bright=$bright;chromatic=$chromatic};vertical422Status=$chromaStatus;
    rowPairErrors=$badPairs;rowPairs=$differences} | ConvertTo-Json -Depth 6
if ($status -ne 'PASS') { exit 1 }
