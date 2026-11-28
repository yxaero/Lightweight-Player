#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$FfprobePath,
    [Parameter(Mandatory)][string]$FfprobeSha256,
    [Parameter(Mandatory)][string]$FfmpegPath
)

$ErrorActionPreference = 'Stop'
$repo = (Get-Item -LiteralPath (Join-Path $PSScriptRoot '../..')).FullName
$collector = Join-Path $repo 'scripts/Collect-Hw000.ps1'
$testRoot = Join-Path ([IO.Path]::GetTempPath()) ('hw000-test-' + [guid]::NewGuid().ToString('N'))
$inputs = [IO.Directory]::CreateDirectory((Join-Path $testRoot 'synthetic input')).FullName
$output = [IO.Directory]::CreateDirectory((Join-Path $testRoot 'private output')).FullName
$options = @{ PrivateDirectory = $output; FfprobePath = $FfprobePath; FfprobeSha256 = $FfprobeSha256; Synthetic = $true }

function Assert-True([bool]$Condition, [string]$Message) {
    if (!$Condition) { throw $Message }
}

function Assert-Rejected([string]$Name, [scriptblock]$Action, [string]$ErrorPattern) {
    $before = @(Get-ChildItem -LiteralPath $output -Force).Count
    $message = ''
    try { & $Action | Out-Null } catch { $message = $_.Exception.Message }
    Assert-True ($message -match $ErrorPattern) "$Name did not return the expected failure: $message"
    Assert-True (@(Get-ChildItem -LiteralPath $output -Force).Count -eq $before) "$Name left partial output."
    Write-Output "PASS $Name"
}

try {
    $clip = Join-Path $inputs 'CONTROL [claimed XAVC HS].mp4'
    & $FfmpegPath -nostdin -v error -f lavfi -i 'testsrc2=size=64x48:rate=30000/1001' -f lavfi -i 'anullsrc=r=48000:cl=stereo' -map 0:v -map 1:a -t 0.2 -c:v libx264 -threads:v 1 -pix_fmt yuv422p10le -g 3 -colorspace bt709 -color_primaries bt709 -color_trc bt709 -c:a aac $clip
    if ($LASTEXITCODE -ne 0) { throw 'Generating the synthetic AVC control failed.' }
    $before = (Get-FileHash -LiteralPath $clip).Hash
    $path = & $collector @options -ClipPath $clip
    $manifest = [IO.File]::ReadAllText($path) | ConvertFrom-Json
    $sample = $manifest.samples[0]
    $raw = [IO.File]::ReadAllText($sample.ffprobeLocalReport) | ConvertFrom-Json
    Assert-True ($manifest.private -and $manifest.classificationStatus -eq 'NOT_TESTED' -and $manifest.samples.Count -eq 1) 'Unexpected inventory state.'
    Assert-True ($sample.sha256 -eq $before -and (Get-FileHash -LiteralPath $clip).Hash -eq $before) 'Source identity changed.'
    Assert-True ($sample.id -ceq 'sample-001' -and $sample.source -ceq 'synthetic' -and $sample.localPath -ceq $clip) 'Input identity mismatch.'
    Assert-True ($sample.kind -ceq 'unknown' -and $null -eq $sample.gop -and $null -eq $sample.captureRate -and $null -eq $sample.conformed) 'Unsupported inference.'
    Assert-True ($sample.videoStreamIndex -eq 0 -and $sample.codec -ceq 'h264' -and $sample.profile -ceq 'High 4:2:2') 'Unexpected synthetic video stream.'
    Assert-True ($sample.pixelFormat -ceq 'yuv422p10le' -and $sample.chroma -ceq '4:2:2' -and $sample.bitDepth -eq 10) 'Incorrect color sampling or depth.'
    Assert-True ($sample.width -eq 64 -and $sample.height -eq 48 -and $sample.frameRate -ceq '30000/1001' -and $sample.color.matrix -ceq 'bt709') 'Incorrect dimensions, rate or matrix.'
    Assert-True ($raw.streams[1].codec_type -eq 'audio' -and $raw.streams[1].sample_rate -eq 48000 -and $raw.program_version.version) 'Missing audio or tool provenance.'
    Write-Output 'PASS synthetic-avc-inventory'

    $multi = Join-Path $inputs 'two tracks.mp4'
    & $FfmpegPath -nostdin -v error -i $clip -map 0:v -map 0:v -c copy $multi
    if ($LASTEXITCODE -ne 0) { throw 'Generating the two-stream control failed.' }
    $path = & $collector @options -ClipPath @($clip, $multi)
    $manifest = [IO.File]::ReadAllText($path) | ConvertFrom-Json
    $second = $manifest.samples[1]
    $raw = [IO.File]::ReadAllText($second.ffprobeLocalReport) | ConvertFrom-Json
    Assert-True ($manifest.samples.Count -eq 2 -and $second.id -ceq 'sample-002' -and $null -eq $second.codec -and $second.notes -match 'Multiple video streams' -and $raw.streams.Count -eq 2) 'Ambiguous stream selection or lost input.'
    Write-Output 'PASS multiple-clips-and-streams'

    $bad = Join-Path $inputs 'invalid.mp4'
    [IO.File]::WriteAllText($bad, 'synthetic invalid file')
    Assert-Rejected 'invalid-later-clip' { & $collector @options -ClipPath @($clip, $bad) } 'sample-002.*ffprobe failed'
    Assert-Rejected 'missing-input' { & $collector @options -ClipPath (Join-Path $inputs 'absent.mp4') } 'absent.mp4'
    $options.FfprobeSha256 = '0' * 64
    Assert-Rejected 'tool-pin-mismatch' { & $collector @options -ClipPath $clip } 'differs from the supplied pin'
    $options.PrivateDirectory = $repo
    Assert-Rejected 'repository-output' { & $collector @options -ClipPath $clip } 'outside the project'
} finally {
    # Only remove this invocation's newly generated scratch directory under the system temp folder.
    $target = [IO.Path]::GetFullPath($testRoot)
    $parent = [IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd('\')
    if ([IO.Path]::GetDirectoryName($target) -ne $parent -or
        [IO.Path]::GetFileName($target) -notmatch '^hw000-test-[0-9a-f]{32}$') { throw 'Unexpected scratch location.' }
    Remove-Item -LiteralPath $target -Recurse -Force
}
