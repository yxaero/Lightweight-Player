#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'resume-integration'
$tools=Open-Phase0Tools $BinDirectory
$ff=$tools['ffmpeg.exe'].Name
$probe=$tools['ffprobe.exe'].Name
$build=(Get-Phase0LocalItem $BuildDirectory -Directory).FullName
$launcher=(Get-Phase0LocalItem $Executable).FullName
$cases=[Collections.Generic.List[object]]::new()
$storeChecks=[Collections.Generic.List[object]]::new()
$fixtures=[ordered]@{}
$palette=[ordered]@{}
$report=[ordered]@{
    id='LOCAL-RESUME';scope='Production Engine and ResumeStore in test-owned Win32 window; separate processes and isolated settings.'
    utc=[DateTime]::UtcNow.ToString('o');windows=[Environment]::OSVersion.Version.ToString()
    acceptanceSha256=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/LOCAL-RESUME.md')).Hash
    runnerSha256=(Get-FileHash -LiteralPath $PSCommandPath).Hash;launcherSha256=(Get-FileHash -LiteralPath $launcher).Hash
    decoderSha256=(Get-FileHash -LiteralPath $ff).Hash;fixtures=$fixtures;cases=$cases;isolatedStoreObservations=$storeChecks
}
function Need([bool]$ok,[string]$reason) {if(!$ok){throw $reason}}
function Write-Fixture([string]$key,[string]$path,[string[]]$colors) {
    $filter="color=c=0x$($colors[0]):s=320x180:r=10:d=60"
    for($i=1;$i -lt $colors.Count;$i++){
        $start=$i*10-5
        $filter+=",drawbox=x=0:y=0:w=iw:h=ih:c=0x$($colors[$i]):t=fill:enable='gte(t,$start)'"
    }
    $filter+=",select='not(mod(n,3))+not(mod(n,5))'"
    [void](Invoke-Phase0Tool $ff @('-nostdin','-v','error','-n','-f','lavfi','-i',$filter,'-an','-c:v','libx264','-preset','veryfast','-threads','2','-g','20','-bf','2','-fps_mode','vfr','-pix_fmt','yuv420p','-colorspace','bt709','-color_primaries','bt709','-color_trc','bt709','-metadata',"title=Generated resume canary $key",$path))
    $info=Invoke-Phase0Tool $probe @('-v','error','-select_streams','v:0','-show_frames','-show_entries','frame=best_effort_timestamp_time','-of','json',$path) | ConvertFrom-Json
    $pts=@($info.frames | ForEach-Object {[double]::Parse($_.best_effort_timestamp_time,[Globalization.CultureInfo]::InvariantCulture)})
    $raw=Join-Path $run "$key-decoded.rgb"
    [void](Invoke-Phase0Tool $ff @('-nostdin','-v','error','-n','-hwaccel','none','-i',$path,'-vf','scale=1:1:flags=neighbor','-fps_mode','passthrough','-pix_fmt','rgb24','-f','rawvideo',$raw))
    $rgb=[IO.File]::ReadAllBytes($raw)
    Need ($pts.Count -gt 100 -and $rgb.Length -eq $pts.Count*3) 'Independent frame count and raster count differ.'
    $deltas=@(for($i=1;$i -lt $pts.Count;$i++){[int][Math]::Round(1000*($pts[$i]-$pts[$i-1]))}) | Sort-Object -Unique
    Need ($deltas.Count -gt 1 -and $deltas[0] -gt 0) 'The generated control was not distinct VFR.'
    $samples=[ordered]@{}
    foreach($mark in 0,10,20,30,40) {
        $index=0
        for($i=1;$i -lt $pts.Count -and $pts[$i] -le $mark;$i++){$index=$i}
        $samples[[string]$mark]=@([int]$rgb[$index*3],[int]$rgb[$index*3+1],[int]$rgb[$index*3+2])
    }
    $palette[$key]=$samples
    $fixtures[$key]=[ordered]@{sha256=(Get-FileHash $path).Hash;decodedRgbSha256=(Get-FileHash $raw).Hash;durationLastPTS=$pts[-1];frames=$pts.Count;frameDeltasMs=$deltas;referenceRgb=$samples}
}
function Sample-Store([string]$phase) {
    $file=Join-Path $profile 'resume.json'
    $row=[ordered]@{after=$phase;exists=[IO.File]::Exists($file);entries=0}
    if($row.exists) {
        $bytes=(Get-Item -LiteralPath $file).Length
        Need ($bytes -le 32768) 'Stored history exceeded its bound.'
        $text=[IO.File]::ReadAllText($file)
        $json=$text | ConvertFrom-Json
        Need ($text -notmatch 'canary|generated|media-a|media-b|\.mp4|[A-Za-z]:|[/\\]' -and $json.version -eq 1 -and $json.epoch -gt 0) 'Generated history contained a source identifier or an unexpected format.'
        $entries=$json.positions
        Need ($entries.Count -le 128) 'Too many saved positions.'
        foreach($entry in $entries){Need ($entry.Count -eq 2 -and $entry[0] -cmatch '^[0-9a-f]{64}$' -and [double]$entry[1] -gt 0) 'Stored resume row did not use an opaque identity and a valid time.'}
        $row.entries=$entries.Count
        $row.enabled=$json.enabled
        $row.bytes=$bytes
        $row.seconds=@($entries|ForEach-Object {$_[1]})
    }
    $storeChecks.Add($row)
    if($phase -in 'default','identity','clear','disabled','toggles'){Need ($row.entries -eq 0) "Stale progress persisted after $phase."}
    if($phase -eq 'confirm'){foreach($seconds in $row.seconds){Need ($seconds -lt 1.75) 'A position from disabled playback was resurrected.'}}
}
function Run-Phase([string]$phase) {
    $entry=[ordered]@{phase=$phase;status='NOT_TESTED'}
    $cases.Add($entry)
    $hashA=(Get-FileHash -LiteralPath $first).Hash
    $hashB=(Get-FileHash -LiteralPath $second).Hash
    $writeA=(Get-Item -LiteralPath $first).LastWriteTimeUtc.Ticks
    $writeB=(Get-Item -LiteralPath $second).LastWriteTimeUtc.Ticks
    try {
        $entry.observations=@(Invoke-Phase0Tool $observer @($phase) 110000 | ConvertFrom-Json)
        Sample-Store $phase
        Need ($hashA -ceq (Get-FileHash $first).Hash -and $hashB -ceq (Get-FileHash $second).Hash -and $writeA -eq (Get-Item -LiteralPath $first).LastWriteTimeUtc.Ticks -and $writeB -eq (Get-Item -LiteralPath $second).LastWriteTimeUtc.Ticks) 'Playback changed a generated source.'
        $entry.status='PASS'
        Write-Host "$phase PASS"
    } catch {$entry.status='FAIL';$entry.reason=$_.Exception.GetBaseException().Message;throw}
}
try {
    $stock=(Get-Phase0LocalItem (Join-Path (Split-Path -Parent $launcher) 'runtime/mpv.exe')).FullName
    $expected=(Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot '../../scripts/stock-mpv-lock.json')|ConvertFrom-Json).exeSha256
    Need ((Get-FileHash $stock).Hash -ceq $expected) 'Staged runtime differs from the approved image.'
    Need ((Get-FileHash (Join-Path $build 'Lightweight Player.exe')).Hash -ceq $report.launcherSha256) 'Selected launcher does not match the observer build tree.'
    $report.runtimeSha256=$expected
    $stage=(New-Item -ItemType Directory -Path (Join-Path $run 'stage')).FullName
    $runtime=(New-Item -ItemType Directory -Path (Join-Path $stage 'runtime')).FullName
    $profile=(New-Item -ItemType Directory -Path (Join-Path $run 'profile')).FullName
    $a=(New-Item -ItemType Directory -Path (Join-Path $run 'media-a')).FullName
    $b=(New-Item -ItemType Directory -Path (Join-Path $run 'media-b')).FullName
    $observer=Join-Path $stage 'resume-observer.exe'
    [IO.File]::Copy((Join-Path $build 'test_player_resume_engine.exe'),$observer)
    [IO.File]::Copy($stock,(Join-Path $runtime 'mpv.exe'))
    $report.observerSha256=(Get-FileHash $observer).Hash
    $report.observerSourceSha256=(Get-FileHash (Join-Path $PSScriptRoot 'test_player_resume_engine.cpp')).Hash
    $first=Join-Path $a 'generated resume canary.mp4'
    $second=Join-Path $b 'generated resume canary.mp4'
    Write-Fixture A $first @('246FA6','AE452E','36A356','B5762C','934DAE')
    Write-Fixture B $second @('B53473','47A59A','A64D25','3B64AD','809F2E')
    Write-Phase0Json (Join-Path $run 'reference.json') $palette
    foreach($phase in 'default','saves','restart'){Run-Phase $phase}
    # Mutate only these disposable inputs, between processes, to distinguish a move
    # from in-place editing and replacement at the original name.
    $renamed=Join-Path $a 'renamed canary.mp4'
    foreach($path in @($first,$renamed)){Need ((Split-Path -Parent ([IO.Path]::GetFullPath($path))) -ceq $a) 'Move outside the generated source directory.'}
    Move-Item -LiteralPath $first -Destination $renamed
    [IO.File]::Copy($second,$first)
    $append=[IO.File]::Open($second,[IO.FileMode]::Append,[IO.FileAccess]::Write,[IO.FileShare]::None)
    try {$atom=[byte[]]@(0,0,0,8,102,114,101,101);$append.Write($atom,0,$atom.Length)}finally{$append.Dispose()}
    $report.fixtureEdits=[ordered]@{renamedDigest=(Get-FileHash $renamed).Hash;replacementDigest=(Get-FileHash $first).Hash;inPlaceEditedDigest=(Get-FileHash $second).Hash}
    Need ($report.fixtureEdits.renamedDigest -ceq $fixtures.A.sha256 -and $report.fixtureEdits.replacementDigest -ceq $fixtures.B.sha256 -and $report.fixtureEdits.inPlaceEditedDigest -cne $fixtures.B.sha256) 'Generated identity mutation did not match the planned fixture.'
    foreach($phase in 'identity','clear','disabled','confirm','toggles','after-toggles'){Run-Phase $phase}
    Need ((Get-FileHash $renamed).Hash -ceq $fixtures.A.sha256) 'The generated renamed file changed during playback.'
} finally {
    foreach($tool in $tools.Values){$tool.Dispose()}
    Write-Phase0Json (Join-Path $run 'result.json') $report
    Write-Output $run
}
