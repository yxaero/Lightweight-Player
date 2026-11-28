#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$TracePath,
    [Parameter(Mandatory)][string]$ClipPath,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [string]$FixtureManifest,
    [string]$QueryLogPath,
    [string]$ExpectedQueryLogSha256
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Phase0.Common.ps1')
. (Join-Path $PSScriptRoot 'GeneratedIntervalEvidence.ps1')
. (Join-Path $PSScriptRoot 'AsyncGpuQueryEvidence.ps1')

$inputTrace=Get-Phase0LocalItem $TracePath
if ($inputTrace.Length -gt 16MB) {throw 'Oversized generated trace.'}
$trace=[IO.File]::ReadAllText($inputTrace.FullName)|ConvertFrom-Json
if ($trace.source -cne 'synthetic' -or $trace.sourceSha256 -notmatch '^[0-9a-f]{64}$') {throw 'A generated, digest-bound trace is required.'}
$clip=Get-Phase0LocalItem $ClipPath
if (!$FixtureManifest) {$FixtureManifest=Join-Path $clip.DirectoryName 'generated-controls.json'}
$manifest=Get-Phase0LocalItem $FixtureManifest
if ($manifest.Length -gt 1MB -or (Get-FileHash $manifest.FullName).Hash -ine $trace.generatedManifestSha256) {throw 'Generated fixture manifest identity differs.'}
$fixtures=[IO.File]::ReadAllText($manifest.FullName)|ConvertFrom-Json
$rows=@($fixtures.rows|Where-Object {$_.id -ceq $trace.fixture})
if ($rows.Count -ne 1 -or $rows[0].sourceSha256 -ine $trace.sourceSha256 -or
    [IO.Path]::GetFileName($rows[0].file) -ine $clip.Name -or $manifest.DirectoryName -ine $clip.DirectoryName -or
    $clip.Length -ne $rows[0].bytes -or $clip.Length -gt 1GB) {throw 'Source is not the bounded generated manifest entry.'}
$fixture=$rows[0]
$guards=[Collections.Generic.List[IO.Stream]]::new();$tools=@{}
try {
    foreach($f in $inputTrace,$clip,$manifest){$guards.Add($f.OpenRead())}
    if ((Get-FileHash $clip.FullName).Hash -ine $trace.sourceSha256) {throw 'Generated source hash changed.'}
    $timelineName=[IO.Path]::GetFileName($fixture.sourcePTSFile)
    $timelineFile=Get-Phase0LocalItem (Join-Path $clip.DirectoryName $timelineName)
    $guards.Add($timelineFile.OpenRead())
    if($timelineFile.Length -gt 1MB -or (Get-FileHash $timelineFile.FullName).Hash -ine $fixture.sourcePTSSha256) {throw 'Generated timeline changed.'}
    $timeline=[IO.File]::ReadAllText($timelineFile.FullName)|ConvertFrom-Json
    $tools=Open-Phase0Tools $BinDirectory
    $entries='stream=index,codec_name,width,height,pix_fmt,time_base,color_space,color_range,color_transfer,color_primaries:packet=stream_index,pts'
    $probe=Invoke-Phase0Tool $tools['ffprobe.exe'].Name @('-v','error','-protocol_whitelist','file','-f','mov','-i',$clip.FullName,
        '-select_streams','v','-show_entries',$entries,'-of','json')|ConvertFrom-Json
    $stream=$probe.streams[0]
    if ($probe.streams.Count -ne 1 -or $stream.codec_name -cne 'h264' -or $stream.pix_fmt -cnotin 'yuv420p','yuv420p10le','yuv422p10le' -or
        $stream.pix_fmt -cne $fixture.pixfmt -or $stream.width -ne $fixture.geometry[0] -or $stream.height -ne $fixture.geometry[1] -or
        ("$($stream.width)x$($stream.height)" -cnotin '1920x1080','3840x2160') -or $stream.index -ne $trace.streamIndex -or
        $stream.time_base -cne $trace.timeBase -or $stream.time_base -cne $fixture.stream.time_base -or
        $stream.time_base -cnotmatch '^([1-9][0-9]{0,8})/([1-9][0-9]{0,8})$') {throw 'Unexpected generated AVC stream or time base.'}
    $num=[long]$Matches[1];$den=[long]$Matches[2]
    if ($stream.color_space -cne 'bt709' -or $stream.color_transfer -cne 'bt709' -or $stream.color_primaries -cne 'bt709' -or $stream.color_range -cne 'tv') {
        throw 'Expected generated limited-range SDR BT.709 source.'
    }
    $pts=[long[]]@(foreach($p in $probe.packets){
        if($p.stream_index -ne $stream.index -or ($p.pts -isnot [int] -and $p.pts -isnot [long])){throw 'Missing demux timestamp.'}
        [long]$p.pts
    })
    [array]::Sort($pts)
    if ($pts.Count -ne $fixture.sourceFrames -or $pts.Count -ne $timeline.pts.Count -or $timeline.sourceSha256 -ine $trace.sourceSha256 -or
        $timeline.fixture -cne $trace.fixture -or $pts.Count -lt 2) {throw 'Incomplete generated presentation timeline.'}
    for($i=0;$i -lt $pts.Count;$i++){if ($pts[$i] -ne $timeline.pts[$i]) {throw 'Retained and independently demuxed PTS differ.'}}
    $measurement=Measure-GeneratedInterval $trace $pts $num $den
    $collectorAgrees=$null
    if ($null -ne $trace.oldObserverChecks.intervalProgress) {
        if ($trace.oldObserverChecks.intervalProgress -isnot [bool]) {throw 'Invalid original interval observer result.'}
        $collectorAgrees=$measurement.originalIntervalProgress -eq $trace.oldObserverChecks.intervalProgress
    }
    $queueScore=$null; $queryHash=$null
    if($QueryLogPath -or $ExpectedQueryLogSha256){
        if(!$QueryLogPath){throw 'Missing generated query log.'}
        $queryFile=Get-Phase0LocalItem $QueryLogPath
        if($queryFile.Length -gt 32MB){throw 'Oversized generated query log.'}
        $guards.Add($queryFile.OpenRead())
        $queryHash=(Get-FileHash $queryFile.FullName).Hash
        $pin=if($ExpectedQueryLogSha256){$ExpectedQueryLogSha256}elseif($trace.queryLogSha256){$trace.queryLogSha256}else{$trace.rawSha256}
        if($pin -notmatch '^[0-9a-f]{64}$' -or $pin -ine $queryHash -or
            ($trace.queryLogSha256 -and $trace.queryLogSha256 -ine $queryHash) -or
            (!$trace.queryLogSha256 -and $trace.rawSha256 -and $trace.rawSha256 -ine $queryHash)){throw 'Generated query log binding differs.'}
        $queueScore=Measure-AsyncGpuQueries ([IO.File]::ReadAllLines($queryFile.FullName))
    }
    $dir=New-Phase0Run $PrivateDirectory 'generated-interval-review'
    $receipt=Join-Path $dir 'verification.json'
    Write-Phase0Json $receipt ([ordered]@{
        test='GI-02'; source='synthetic'; fixture=$trace.fixture; sourceSha256=$trace.sourceSha256
        evaluated=$true; originalIntervalStatus=$(if($measurement.originalIntervalProgress){'PASS'}else{'FAIL'})
        timeBase=$stream.time_base; sourcePictures=$pts.Count; reference='source-bound, separately demuxed presentation timestamps'
        measurements=$measurement; observerEndReason=$trace.endReason; collectorBounds=$trace.bounds; collectorAgreesWithIndependentProgress=$collectorAgrees
        observedTimeout=$trace.timedOut; collectorStreamsDrained=$trace.drainedStreams; processExit=$trace.processExit; activeCloseSent=$trace.activeCloseSent
        queueEvidence=$trace.queue; queryLogSha256=$queryHash; independentQueueScore=$queueScore
        traceSha256=(Get-FileHash $inputTrace.FullName).Hash
        manifestSha256=(Get-FileHash $manifest.FullName).Hash; timelineSha256=(Get-FileHash $timelineFile.FullName).Hash
        classifierSha256=(Get-FileHash (Join-Path $PSScriptRoot 'GeneratedIntervalEvidence.ps1')).Hash
        queryClassifierSha256=$(if($queryHash){(Get-FileHash (Join-Path $PSScriptRoot 'AsyncGpuQueryEvidence.ps1')).Hash}else{$null})
        verifierSha256=(Get-FileHash $PSCommandPath).Hash
    })
    $receipt
} finally {
    foreach($t in $tools.Values){$t.Dispose()}
    foreach($g in $guards){$g.Dispose()}
}
