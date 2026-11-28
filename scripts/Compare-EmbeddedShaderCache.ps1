#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$Experiment,
    [Parameter(Mandatory)][ValidatePattern('^[a-fA-F0-9]{64}$')][string]$ExperimentSha256,
    [Parameter(Mandatory)][string]$FixtureDirectory,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Phase0.Common.ps1')
. (Join-Path $PSScriptRoot 'EmbeddedMpvEvidence.ps1')

function Read-BoundJson([string]$Path,[string]$Digest) {
    $file=Get-Phase0LocalItem $Path
    if($file.Length -gt 8MB -or (Get-FileHash -LiteralPath $file.FullName).Hash -ine $Digest){
        throw 'Changed or oversized shader-cache evidence.'
    }
    [IO.File]::ReadAllText($file.FullName)|ConvertFrom-Json
}
function Get-Range($Values) {
    $numbers=@($Values|Sort-Object)
    if($numbers.Count -ne 3){return $null}
    [ordered]@{min=$numbers[0];median=$numbers[1];max=$numbers[2]}
}
function Test-Inventory($Items) {
    $names=@{}
    [long]$total=0
    foreach($f in $Items){
        if(!$f.name -or $f.name -match '(?:^|/)\.\.?(?:/|$)|[:\\]|^/' -or $names.ContainsKey($f.name) -or
           $f.sha256 -cnotmatch '^[A-F0-9]{64}$' -or !(Test-EmbeddedInteger $f.bytes) -or $f.bytes -lt 0){
            throw 'Invalid cache inventory.'
        }
        $total+=$f.bytes
        $names[$f.name]=$true
    }
    if($names.Count -gt 128 -or $total -gt 8MB){throw 'Oversized cache inventory.'}
}
function Compare-Inventory($Left,$Right) {
    $a=@($Left|Sort-Object name)
    $b=@($Right|Sort-Object name)
    if($a.Count -ne $b.Count){return $false}
    for($i=0;$i -lt $a.Count;$i++){
        if($a[$i].name -cne $b[$i].name -or $a[$i].bytes -ne $b[$i].bytes -or $a[$i].sha256 -cne $b[$i].sha256){return $false}
    }
    return $true
}
function Get-OptionSignature($Options) {
    @($Options.PSObject.Properties|Where-Object Name -notin 'gpu-shader-cache','gpu-shader-cache-dir' |
        Sort-Object Name|ForEach-Object {$_.Name+'='+$_.Value}) -join '|'
}

$file=Get-Phase0LocalItem $Experiment
$root=$file.DirectoryName
$data=Read-BoundJson $file.FullName $ExperimentSha256
$schedule=Read-BoundJson (Join-Path $root 'schedule.json') $data.scheduleSha256
$plan=@('seed','off','empty','warm','empty','warm','off','warm','off','empty')
if($data.cases.Count -ne 10 -or ($schedule.arms -join '|') -cne ($plan -join '|') -or
   $schedule.sample -cne 'avc422-long' -or $schedule.mode -cne 'qsv' -or $schedule.intent -cne 'steady' -or
   $schedule.interop -cne 'qsv-d3d11-m0' -or $schedule.configuration -cnotin 'Debug','Release'){
    throw 'Unexpected fixed condition or measurement order.'
}
$stage=Read-BoundJson $schedule.stageManifest $schedule.stageManifestSha256
$hostBuild=Read-BoundJson $schedule.hostBuildManifest $schedule.hostBuildManifestSha256
if($stage.hostManifestSha256 -ine $schedule.hostBuildManifestSha256 -or $stage.libraryManifestSha256 -ine $schedule.libraryManifestSha256 -or
   $stage.hostSourceSha256 -ine $hostBuild.hostSourceSha256 -or $hostBuild.compilerSha256 -ine $schedule.compilerSha256 -or
   [object]::Equals($stage.hostAddressSanitizer,$true) -ne ($schedule.configuration -ceq 'Debug')){
    throw 'Cache comparison is not bound to the specified host and engine.'
}
$library=Join-Path (Split-Path -Parent $schedule.host) 'libmpv-2.dll'
$review=New-Phase0Run $PrivateDirectory 'sc-review'
$seenPids=@{}
$seed=$null
$fixedOptions=$null
$rows=[Collections.Generic.List[object]]::new()
for($i=0;$i -lt $plan.Count;$i++){
    $c=$data.cases[$i];$arm=$plan[$i];$case=Join-Path $root ('{0:d2}-{1}' -f $i,$arm)
    if($c.ordinal -ne $i -or $c.arm -cne $arm){throw 'Swapped trial or arm.'}
    if($arm -ceq 'warm' -and $c.status -ceq 'BLOCKED' -and !$seed.Count){
        $rows.Add([pscustomobject]@{ordinal=$i;arm=$arm;status='BLOCKED';use='Missing seed'})
        continue
    }
    $round=if($i){1+[int][Math]::Floor(($i-1)/3)}else{0}
    if($c.round -ne $round){throw 'Trial assigned to a different preselected round.'}
    $expectMode=if($arm -ceq 'off'){'off'}else{'on'}
    if($c.cache -ine (Join-Path $case 'cache') -or $c.cacheMode -cne $expectMode -or
       !(Test-EmbeddedInteger $c.pid) -or $seenPids.ContainsKey($c.pid)){
        throw 'Unmatched cache directory, setting or process.'
    }
    $seenPids[$c.pid]=$true
    $recordRoot=(Get-Phase0LocalItem $c.report).DirectoryName
    if([IO.Path]::GetDirectoryName($recordRoot) -ine $case -or $c.external -ine ($c.report+'.run.json') -or
       $c.matrix -ine (Join-Path $recordRoot 'matrix.json')){throw 'Evidence outside the named trial.'}
    $mx=Read-BoundJson $c.matrix $c.matrixSha256
    $ext=Read-BoundJson $c.external $c.externalSha256
    $r=Read-BoundJson $c.report $c.reportSha256
    if($mx.rows.Count -ne 1 -or $mx.rows[0].pid -ne $c.pid -or $ext.pid -ne $c.pid -or $ext.report -ine $c.report -or
       $ext.sourceSha256 -ine $schedule.sourceSha256 -or $ext.host -ine $schedule.host -or $ext.timedOut -ne $false -or
       $ext.stageManifestSha256 -ine $schedule.stageManifestSha256 -or $r.cacheExperiment.directory -ine $c.cache -or
       $r.cacheExperiment.mode -cne $expectMode -or $r.options.'gpu-shader-cache-dir' -ine $c.cache -or
       $r.options.'gpu-shader-cache' -cne $(if($expectMode -ceq 'on'){'yes'}else{'no'}) -or
       $r.optionResults.'gpu-shader-cache' -ne 0 -or $r.optionResults.'gpu-shader-cache-dir' -ne 0){
        throw 'Actual host cache, invocation or source differs from the trial.'
    }
    $signature=Get-OptionSignature $r.options
    if($i -eq 0){$fixedOptions=$signature}
    $pci='PCI\VEN_{0:X4}&DEV_{1:X4}' -f [int]$r.vendorId,[int]$r.deviceId
    if($signature -cne $fixedOptions -or $r.adapterLuid -ine $schedule.adapterLuid -or
       $r.adapterName -cne $schedule.driver.Name -or !$schedule.driver.DriverVersion -or
       !$schedule.driver.PNPDeviceID.StartsWith($pci,[StringComparison]::OrdinalIgnoreCase) -or $r.target.width -ne 384 -or
       $r.target.height -ne 64 -or $r.target.format -cne 'B8G8R8A8_UNORM'){throw 'Rendering configuration changed between arms.'}
    Test-Inventory $c.before
    Test-Inventory $c.after
    $physical=@(foreach($entry in Get-ChildItem -LiteralPath $c.cache -Recurse -Force -File){
        $safe=Get-Phase0LocalItem $entry.FullName
        [pscustomobject]@{name=$safe.FullName.Substring($c.cache.Length+1).Replace('\','/');bytes=$safe.Length;sha256=(Get-FileHash -LiteralPath $safe.FullName).Hash}
    })
    if(!(Compare-Inventory $physical $c.after) -or ($arm -cne 'warm' -and $c.before.Count) -or
       ($arm -ceq 'warm' -and (!(Compare-Inventory $c.before $seed) -or !$seed.Count))){throw 'Cache files differ from the bound seed or run.'}
    if($i -eq 0){$seed=@($c.after)}
    $timing=@($r.presented|Where-Object {($_.flags -band 7) -eq 1})|Select-Object -First 1
    if(!$timing -or !(Test-EmbeddedInteger $timing.beginUs) -or !(Test-EmbeddedInteger $timing.renderReturnUs) -or
       !(Test-EmbeddedInteger $timing.presentUs) -or $timing.renderReturnUs -lt $timing.beginUs -or $timing.presentUs -lt $timing.renderReturnUs){
        throw 'Invalid timing interval for the first new video frame.'
    }
    $compiled=@();$hits=@();$warnings=@()
    foreach($event in $r.log){
        if($event -isnot [array] -or $event.Count -ne 2){continue}
        $message=$event[1].Trim()
        if($event[0] -ceq 'libmpv_render' -and $message -cmatch '^Compiled a (vertex|fragment|compute) shader in ([0-9]+)ns$'){
            $compiled += [pscustomobject]@{stage=$Matches[1];durationNs=[long]$Matches[2]}
        }elseif($event[0] -ceq 'libmpv_render' -and $message -cmatch '^Using cached (vertex|fragment|compute) shader$'){
            $hits += $Matches[1]
        }elseif($event[0] -ceq 'vo/libmpv' -and $message -cin 'mpv_render_context_render() not being called or stuck.','mpv_render_report_swap() not being called.'){
            $warnings += $message
        }
    }
    $oracle=& (Join-Path $PSScriptRoot 'Compare-EmbeddedMpv.ps1') -HostReceipt $c.report -SampleId $schedule.sample -FixtureDirectory $FixtureDirectory -BinDirectory $BinDirectory -ExpectedLuid $schedule.adapterLuid -HostExecutable $schedule.host -RuntimeLibrary $library -PrivateDirectory $review -RunReceipt $c.external -StageManifest $schedule.stageManifest
    $scores=[IO.File]::ReadAllText($oracle)|ConvertFrom-Json
    $dropProperties=@($r.events|Where-Object {$_.name -cin 'frame-drop-count','decoder-frame-drop-count' -and $null -ne $_.value}|Select-Object name,value,us)
    $decoderEvent=$r.events|Where-Object {$_.name -ceq 'hwdec-current' -and $_.value -ceq 'qsv'}|Select-Object -First 1
    $clockEvent=$r.events|Where-Object {$_.name -ceq 'time-pos' -and $null -ne $_.value}|Select-Object -First 1
    $cacheObserved=if($arm -ceq 'off'){!$c.after.Count -and !$hits.Count}
        elseif($arm -ceq 'warm'){$hits -ccontains 'vertex' -and $hits -ccontains 'fragment'}
        else{$c.after.Count -gt 0 -and $compiled.stage -ccontains 'vertex' -and $compiled.stage -ccontains 'fragment'}
    $rows.Add([pscustomobject]@{ordinal=$i;round=$round;arm=$arm;pid=$c.pid;status=$scores.status;cacheObserved=$cacheObserved;
        beginUs=$timing.beginUs;renderReturnUs=$timing.renderReturnUs;presentUs=$timing.presentUs;
        renderUs=([long]$timing.renderReturnUs-[long]$timing.beginUs);firstFrameUs=([long]$timing.presentUs-[long]$timing.beginUs);
        firstFrameSwapUs=([long]$timing.presentUs-[long]$timing.renderReturnUs);firstDecoderObservationUs=$decoderEvent.us;
        firstPlaybackClockObservationUs=$clockEvent.us;teardownStartUs=$r.teardownStartUs;teardownEndUs=$r.teardownEndUs;
        engineWaitMessages=$warnings;observedDropProperties=$dropProperties;
        cacheBefore=$c.before.Count;cacheAfter=$c.after.Count;compiled=$compiled;hits=$hits;hostSubmissions=$scores.score.newFrameSubmissions;
        coverage=$scores.score.sourceFrameCoverage;presentedFramePts=$scores.score.presentedFramePts;route=$scores.score.decoderSelection;
        lineage=$scores.score.nativeResourceLineage;teardown=$scores.score.endAndTeardown;present=$scores.score.renderAndPresent;
        results=$oracle;resultsSha256=(Get-FileHash -LiteralPath $oracle).Hash;reportSha256=$c.reportSha256})
}
$arms=[ordered]@{}
foreach($arm in 'off','empty','warm'){
    $trials=@($rows|Where-Object arm -ceq $arm)
    $complete=@($trials|Where-Object {$null -ne $_.firstFrameUs})
    $arms[$arm]=[ordered]@{observations=$complete.Count;renderUs=(Get-Range $complete.renderUs);firstFrameUs=(Get-Range $complete.firstFrameUs);
        startupToFirstPresentUs=(Get-Range $complete.presentUs);backendProven=($complete.Count -eq 3 -and !@($complete|Where-Object {!$_.cacheObserved}).Count);
        allHostFrameCountsComplete=($complete.Count -eq 3 -and !@($complete|Where-Object coverage -cne 'PASS').Count)}
}
$paired=@(foreach($round in 1..3){
    $cycle=@($rows|Where-Object round -eq $round)
    $w=$cycle|Where-Object arm -ceq 'warm';$off=$cycle|Where-Object arm -ceq 'off';$empty=$cycle|Where-Object arm -ceq 'empty'
    if($null -ne $w.firstFrameUs -and $null -ne $off.firstFrameUs -and $null -ne $empty.firstFrameUs){
        [pscustomobject]@{round=$round;warmMinusOffUs=($w.firstFrameUs-$off.firstFrameUs);warmMinusEmptyUs=($w.firstFrameUs-$empty.firstFrameUs)}
    }
})
$reused=$rows[0].cacheObserved -and $arms.empty.backendProven -and $arms.warm.backendProven -and $arms.off.backendProven
$matchedRoute=@($rows|Where-Object { $_.route -cne 'PASS' -or $_.present -cne 'PASS' -or $_.teardown -cne 'PASS'}).Count -eq 0
$improved=$reused -and $matchedRoute -and $paired.Count -eq 3 -and !@($paired|Where-Object {$_.warmMinusOffUs -ge 0 -or $_.warmMinusEmptyUs -ge 0}).Count
$out=Join-Path $review 'comparison.json'
Write-Phase0Json $out ([ordered]@{test='SC-01/04';configuration=$schedule.configuration;experiment=$file.FullName;experimentSha256=$ExperimentSha256;
    scorerSha256=(Get-FileHash -LiteralPath $PSCommandPath).Hash;stageManifestSha256=$schedule.stageManifestSha256;gpuDriver=$schedule.driver;adapterLuid=$schedule.adapterLuid;
    fixtureSha256=$schedule.sourceSha256;seedFiles=$seed;allArmsBackendProven=$reused;pairedTiming=$paired;arms=$arms;
    warmFirstFrameFasterInEveryMatchedRound=$improved;allHadStrictDecodePresentAndTeardown=$matchedRoute;rows=$rows.ToArray();
    scope='begin to Present return for first new frame, in microseconds; separate from internal 200 ms limit. Application cache; OS/driver state uncontrolled. Ordinary host frame counts do not identify individual presented source PTS.'})
$out
