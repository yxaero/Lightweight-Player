#requires -Version 5.1
param([Parameter(Mandatory)][string]$RunDirectory)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Phase0.Common.ps1')
$dir=(Get-Phase0LocalItem $RunDirectory -Directory).FullName
$plan=[IO.File]::ReadAllText((Join-Path $dir 'plan.json'))|ConvertFrom-Json
if(!$plan.private -or !$plan.meter -or $plan.windowSeconds -lt 300){throw 'Expected a private battery trial plan.'}
$static=$plan.static
if(([long]$static.Capabilities -band 0x40000000) -or !([long]$static.Capabilities -band 2147483648)){throw 'Absolute system-battery units required.'}
$scales=@(for($i=0;$i -lt 4;$i++){
    $packed=[uint64]$static.("Granularity"+$i)
    if($packed){[pscustomobject]@{upperMWh=$packed -shr 32;stepMWh=$packed -band [uint64]4294967295}}
})|Sort-Object upperMWh
$modes=@('idle','no','qsv-copy')
$seenSlots=@{}
$trials=@(foreach($file in Get-ChildItem -LiteralPath $dir -Filter 'trial-*.json'|Sort-Object Name){
    $r=[IO.File]::ReadAllText($file.FullName)|ConvertFrom-Json
    if([string]$r.block -notmatch '^[1-3]$' -or $r.mode -cnotin $modes){throw 'Unknown battery trial block or mode.'}
    if($null -ne $plan.order){
        $blockStart=3*([int]$r.block-1)
        $plannedModes=@($plan.order | Select-Object -Skip $blockStart -First 3)
        if($r.mode -cnotin $plannedModes){throw 'Trial slot is outside the plan.'}
    }
    $slot="$($r.block)/$($r.mode)"
    if($seenSlots.ContainsKey($slot)){throw 'Duplicate battery trial slot.'}
    $seenSlots[$slot]=$true
    if($r.status -ne 'PASS'){[pscustomobject]@{status=$r.status;mode=$r.mode;block=$r.block;reason=$r.reason};continue}
    $a=@([IO.File]::ReadLines($r.trace)|ForEach-Object {$_|ConvertFrom-Json}|Where-Object {$_.seconds -ge $r.begin.seconds -and $_.seconds -le $r.end.seconds})
    if($a.Count -lt 2){throw 'Insufficient timestamped samples.'}
    $s=$a[0];$e=$a[-1];$seconds=[double]$e.seconds-$s.seconds
    if($seconds -lt $plan.windowSeconds -or $s.mWh -le $e.mWh -or $s.seconds -ne $r.begin.seconds -or $e.seconds -ne $r.end.seconds -or $s.mWh -ne $r.begin.mWh -or $e.mWh -ne $r.end.mWh){throw 'Invalid duration or inconsistent raw endpoints.'}
    $updates=@();$lastChange=$s.seconds;$step=$null;$scaleCoversWindow=$true
    for($i=0;$i -lt $a.Count;$i++){
        $x=$a[$i]
        if($x.ac -ne 0 -or $x.state -ne 'Discharging' -or $x.saver -ne $plan.initial.saver -or $x.lastInput -ne $s.lastInput){throw 'Invalid discharge or desktop state in raw trace.'}
        if($i){
            $prev=$a[$i-1]
            if($x.seconds -le $prev.seconds -or $x.seconds-$prev.seconds -gt 25 -or $x.mWh -gt $prev.mWh){throw 'Discontinuity in raw trace.'}
            if($x.mWh -lt $prev.mWh){$updates+=($x.seconds-$lastChange);$lastChange=$x.seconds}
        }
        $scale=$scales|Where-Object upperMWh -ge $x.mWh|Select-Object -First 1
        if(!$scale -or !$scale.stepMWh){$scaleCoversWindow=$false}
        elseif($scale.stepMWh -gt $step){$step=$scale.stepMWh}
    }
    if(!$scaleCoversWindow){$step=$null}
    $watts=3.6*($s.mWh-$e.mWh)/$seconds
    if([math]::Abs($watts-$r.watts) -gt 0.00001){throw 'Independent endpoint calculation disagrees.'}
    [pscustomobject]@{status='PASS';block=$r.block;mode=$r.mode;durationSeconds=$seconds;energyWh=($s.mWh-$e.mWh)/1000.0;
        averageSystemW=$watts;matchedIdleW=$null;incrementalW=$null;gaugeStepMWh=$step;maxObservedUpdateGapSec=($updates|Measure-Object -Maximum).Maximum;
        endpointQuantizationW=$(if($step){7.2*$step/$seconds}else{$null});incrementalQuantizationW=$null;trace=$r.trace}
})
foreach($row in $trials|Where-Object {$_.status -eq 'PASS' -and $_.mode -ne 'idle'}){
    $idle=@($trials|Where-Object {$_.mode -eq 'idle' -and $_.block -eq $row.block -and $_.status -eq 'PASS'})
    if($idle.Count -eq 1){$row.matchedIdleW=$idle[0].averageSystemW;$row.incrementalW=$row.averageSystemW-$row.matchedIdleW
        if($idle[0].endpointQuantizationW -and $row.endpointQuantizationW){$row.incrementalQuantizationW=$row.endpointQuantizationW+$idle[0].endpointQuantizationW}}
}
$summary=@(foreach($mode in $modes){
    $rows=@($trials|Where-Object {$_.mode -eq $mode -and $_.status -eq 'PASS'}|Sort-Object averageSystemW)
    $enough=$rows.Count -eq 3 -and ($mode -eq 'idle' -or @($rows|Where-Object {$null -eq $_.incrementalW}).Count -eq 0)
    [ordered]@{mode=$mode;valid=$rows.Count;status=$(if($enough){'PASS'}else{'BLOCKED'});rangeW=$(if($rows.Count){@($rows[0].averageSystemW,$rows[-1].averageSystemW)}else{$null});
        medianW=$(if($rows.Count -eq 3){$rows[1].averageSystemW}else{$null});medianIncrementalW=$(if($mode -ne 'idle' -and $enough){($rows|Sort-Object incrementalW)[1].incrementalW}else{$null})}
})
$out=Join-Path $dir ('analysis-'+[guid]::NewGuid().ToString('N')+'.json')
Write-Phase0Json $out ([ordered]@{private=$true;meter=$plan.meter;plan=(Join-Path $dir plan.json);runs=$trials;summary=$summary;
    limit='Gauge endpoint uncertainty excludes calibration, gauge latency, timing and thermal variation. Retain paired idle drift and trial spread. Numerical ranking requires owner review.'})
$out
