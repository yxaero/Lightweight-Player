#requires -Version 5.1
param([Parameter(Mandatory)][string]$Log,[Parameter(Mandatory)][string]$Mode,
    $ExitCode,[bool]$TimedOut)
$ErrorActionPreference='Stop'
$observed=[Collections.Generic.List[object]]::new()
$changes=[Collections.Generic.List[string]]::new()
foreach($line in [IO.File]::ReadLines($Log)){
    if($line -match '\[mpv_observe\] PHASE0_OBSERVATION (\{.+\})\s*$'){$observed.Add(($Matches[1]|ConvertFrom-Json))}
    if($line -match '\[mpv_observe\] PHASE0_MODE (\{.+\})\s*$'){$changes.Add(($Matches[1]|ConvertFrom-Json).mode)}
}
$conflicts=@($changes|Where-Object {$_ -cne 'unavailable' -and $_ -cne $Mode})
$active=@($observed|ForEach-Object {$_.'hwdec-current'}|Sort-Object -Unique)
$times=@($observed|ForEach-Object playbackTime|Sort-Object -Unique)
$frames=@($observed|ForEach-Object estimatedFrame|Sort-Object -Unique)
$bad=@($observed|Where-Object {$_.'current-vo' -cne 'gpu-next' -or !$_.'video-params/pixelformat' -or
    $null -eq $_.playbackTime -or $null -eq $_.estimatedFrame -or $_.'hwdec-current' -cne $Mode})
$verified=!$TimedOut -and [string]$ExitCode -ceq '0' -and !$conflicts.Count -and $times.Count -ge 2 -and $frames.Count -ge 2 -and !$bad.Count
[ordered]@{requested=$Mode;exitCode=$ExitCode;timedOut=$TimedOut;activeModeStatus=$(if($verified){'PASS'}else{'FAIL'});
    observedHwdec=$active;modeChanges=$changes.ToArray();distinctObservedTimes=$times.Count;
    firstObservation=($observed|Select-Object -First 1);lastObservation=($observed|Select-Object -Last 1);
    actualVisiblePixels='NOT_TESTED';transferCounters=$null;log=$Log}
