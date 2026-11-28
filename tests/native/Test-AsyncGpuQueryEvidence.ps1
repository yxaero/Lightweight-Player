#requires -Version 5.1
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/AsyncGpuQueryEvidence.ps1')

$base=@(
    'R3 start generation=1 capacity=2 observe_every=1 owner_thread=123'
    'R3 enqueue generation=1 serial=1 slot=0 pts=0 qsv=101 pool=123 tex=abc slice=0 pending=1'
    'R3 enqueue generation=1 serial=2 slot=1 pts=0.1 qsv=102 pool=123 tex=abc slice=1 pending=2'
    'MPQ map i=1 pts=0 qsv=101 framepool=123 tex=abc slice=0 direct=READ|DIRECT blit=1 gpu_event=1'
    'R3 retire generation=1 serial=1 slot=0 pts=0 phase=steady pending=1'
    'MPQ map i=2 pts=0.1 qsv=102 framepool=123 tex=abc slice=1 direct=READ|DIRECT blit=1 gpu_event=1'
    'R3 retire generation=1 serial=2 slot=1 pts=0.1 phase=drain pending=0'
    'R3 teardown generation=1 capacity=2 issued=2 retired=2 steady=1 drain=1 peak=2 overflow=0 pending=0 aborted=0 quarantine=0 terminal_flushes=1 owner_thread=1 complete=1'
)
$cases=[Collections.Generic.List[string]]::new()
function Check([string]$Name,[string[]]$Trace,[string]$Accounting,[string]$Coverage) {
    $r=Measure-AsyncGpuQueries $Trace
    if($r.accounting -cne $Accounting -or $r.allEnqueuedAndRequestedWorkCompleted -cne $Coverage) {
        throw "Unexpected queue evidence for $Name ($($r.accounting), $($r.allEnqueuedAndRequestedWorkCompleted))."
    }
    $cases.Add($Name)
}
function Change([int]$Index,[string]$Old,[string]$New) {
    $trace=$base.Clone();$trace[$Index]=$trace[$Index].Replace($Old,$New);return $trace
}
Check 'two slots, one steady and one terminal retirement' $base PASS PASS
Check 'missing teardown' $base[0..6] BLOCKED BLOCKED
Check 'wrong generation' (Change 4 'generation=1' 'generation=2') FAIL FAIL
Check 'slot reused before retirement' (Change 2 'slot=1' 'slot=0') FAIL FAIL
Check 'out-of-range slot' (Change 2 'slot=1' 'slot=2') FAIL FAIL
Check 'duplicate serial' (Change 2 'serial=2' 'serial=1') FAIL FAIL
Check 'reused texture slice with different PTS' (Change 2 'slice=1' 'slice=0') FAIL FAIL
Check 'reused QSV pool and surface with different PTS' (Change 2 'qsv=102' 'qsv=101') FAIL FAIL
Check 'false completion bit' (Change 3 'gpu_event=1' 'gpu_event=0') FAIL FAIL
Check 'wrong completion surface' (Change 3 'qsv=101' 'qsv=122') FAIL FAIL
Check 'retired without positive completion' (@($base[0..2])+@($base[4..7])) FAIL FAIL
Check 'mismatched retirement PTS' (Change 4 'pts=0 ' 'pts=0.1 ') FAIL FAIL
Check 'double retirement' (@($base[0..4]) + @($base[4]) + @($base[5..7])) FAIL FAIL
Check 'wrong peak' (Change 7 'peak=2' 'peak=1') FAIL FAIL
Check 'concealed pending' (Change 7 'pending=0' 'pending=1') FAIL FAIL
Check 'unsupported flush count' (Change 7 'terminal_flushes=1' 'terminal_flushes=2') FAIL FAIL
Check 'completed by a different terminal thread' (Change 7 'owner_thread=1' 'owner_thread=0') FAIL FAIL
$withPressure=@($base[0..2])+@('R3 gap generation=1 pts=0.2 reason=capacity pending=2')+@($base[3..6])+@($base[7].Replace('overflow=0','overflow=1'))
Check 'pressure recorded separately from completed submissions' $withPressure PASS BLOCKED
Check 'pressure hidden from summary' (@($withPressure[0..7])+@($base[7])) FAIL FAIL
$retained=@($base[0..1])+@('R3 teardown generation=1 capacity=2 issued=1 retired=0 steady=0 drain=0 peak=1 overflow=0 pending=1 aborted=1 quarantine=1 terminal_flushes=1 owner_thread=1 complete=0')
Check 'explicit terminal quarantine' $retained PASS BLOCKED
Check 'false successful completion during quarantine' (@($retained[0..1])+@($retained[2].Replace('complete=0','complete=1'))) FAIL FAIL
$fault=@($retained[0..1])+@('R3 query_failed generation=1 serial=1 hr=887a0005')+@($retained[2])
Check 'actual GPU query failure' $fault PASS FAIL
[pscustomobject]@{test='GI-04 generated queue observation controls';status='PASS';cases=$cases.ToArray()}|ConvertTo-Json -Depth 4
