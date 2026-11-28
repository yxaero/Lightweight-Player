#requires -Version 5.1
param([Parameter(Mandatory)][string]$PrivateDirectory)
$ErrorActionPreference='Stop'
$scripts=Join-Path $PSScriptRoot '../../scripts'
. (Join-Path $scripts 'Phase0.Common.ps1')
$root=New-Phase0Run $PrivateDirectory 'synthetic-meter-controls'
$cases=@(foreach($test in 'known-energy','relative-gauge','ac-transition','stale','lost-endpoint','saver-change','duplicate-slot','out-of-plan','unknown-mode','partial-scale'){
    $dir=[IO.Directory]::CreateDirectory((Join-Path $root $test)).FullName
    $plan=[ordered]@{private=$true;meter='synthetic absolute mWh arithmetic control';windowSeconds=300;initial=@{saver=0};static=@{Capabilities=2147483648;Granularity0=[uint64]42949672960001}}
    if($test -eq 'relative-gauge'){$plan.static.Capabilities=3221225472}
    if($test -eq 'out-of-plan'){$plan.order=@('idle','no','qsv-copy')}
    if($test -eq 'partial-scale'){$plan.static.Granularity0=([uint64]9900 -shl 32) -bor 20}
    Write-Phase0Json (Join-Path $dir plan.json) $plan
    $samples=@(for($n=0;$n -le 30;$n++){
        $capacity=if($test -eq 'stale'){10000}else{10000-[int][math]::Floor($n*250/30)}
        [ordered]@{seconds=10*$n;mWh=$capacity;ac=[int]($test -eq 'ac-transition' -and $n -eq 6);
            state='Discharging';saver=[int]($test -eq 'saver-change' -and $n -eq 8);lastInput=10}
    })
    $trace=Join-Path $dir trace.jsonl
    [IO.File]::WriteAllLines($trace,[string[]]@($samples|ForEach-Object {$_|ConvertTo-Json -Compress}))
    $trial=[ordered]@{mode='idle';block=1;status='PASS';begin=$samples[0];end=$samples[-1];trace=$trace;watts=3}
    if($test -eq 'lost-endpoint'){$trial.end=@{seconds=310;mWh=9750}}
    if($test -eq 'out-of-plan'){$trial.block=2}
    if($test -eq 'unknown-mode'){$trial.mode='unexpected'}
    Write-Phase0Json (Join-Path $dir trial-01-idle.json) $trial
    if($test -eq 'duplicate-slot'){Write-Phase0Json (Join-Path $dir trial-01-copy.json) $trial}
    if($test -eq 'partial-scale'){
        # The playback window fits the 9900 mWh band. Its paired idle crosses into that band.
        foreach($sample in $samples){$sample.mWh-=200}
        $trial.mode='no'
        $trial.trace=Join-Path $dir playback.jsonl
        [IO.File]::WriteAllLines($trial.trace,[string[]]@($samples|ForEach-Object {$_|ConvertTo-Json -Compress}))
        Write-Phase0Json (Join-Path $dir trial-02-no.json) $trial
    }
    $rejected=$false;$valid=$false
    try{
        $result=& (Join-Path $scripts 'Compare-Phase0Battery.ps1') -RunDirectory $dir
        $r=[IO.File]::ReadAllText($result)|ConvertFrom-Json
        $valid=$r.runs[0].averageSystemW -eq 3 -and $r.runs[0].energyWh -eq 0.25 -and $r.summary[0].status -eq 'BLOCKED' -and
            $null -eq $r.summary[0].medianW -and $null -eq $r.summary[0].medianIncrementalW -and $null -eq $r.summary[1].rangeW
        if($test -eq 'partial-scale'){
            $valid=$r.runs[0].averageSystemW -eq 3 -and $null -eq $r.runs[0].gaugeStepMWh -and
                $null -eq $r.runs[0].endpointQuantizationW -and $r.runs[1].gaugeStepMWh -eq 20 -and
                $r.runs[1].endpointQuantizationW -eq 0.48 -and $r.runs[1].incrementalW -eq 0 -and
                $null -eq $r.runs[1].incrementalQuantizationW
        }
    }catch{$rejected=$true}
    $ok=if($test -in 'known-energy','partial-scale'){$valid -and !$rejected}else{$rejected}
    [ordered]@{test=$test;status=$(if($ok){'PASS'}else{'FAIL'})}
})
$out=Join-Path $root 'controls.json'
Write-Phase0Json $out ([ordered]@{inputs='Generated arithmetic test data; no battery trial or performance result.';cases=$cases})
$out
if(@($cases|Where-Object status -ne 'PASS').Count){throw 'Battery analysis control failed.'}
