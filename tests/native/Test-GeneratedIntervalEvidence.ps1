#requires -Version 5.1
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/GeneratedIntervalEvidence.ps1')

# One normalized table of generated observations, with deliberately independent source and wall clocks.
$ticks=[long[]]@(for($i=0;$i -le 120;$i++){100*$i})
$trace=[ordered]@{source='synthetic';observerStartUs=0;observerEndUs=14000000
    maps=@(for($i=0;$i -le 120;$i++){@{pts=$i/10D;decoderPts=$ticks[$i];sameSurface=$true;wallUs=990000+$i*100000}})
    presents=@(for($i=0;$i -le 120;$i++){@{pts=$i/10D;wallUs=1000000+$i*100000}})
    samples=@(@{pts=0D;wallUs=1000000;strict=$true;vo=$true},@{pts=12D;wallUs=13000000;strict=$true;vo=$true})}
$prototype=$trace|ConvertTo-Json -Depth 6 -Compress
$checks=[Collections.Generic.List[string]]::new()
function Test-Table([string]$Name,[scriptblock]$Mutation,[scriptblock]$Expected) {
    $copy=$prototype|ConvertFrom-Json
    & $Mutation $copy
    $result=Measure-GeneratedInterval $copy $ticks 1 1000
    if (!(& $Expected $result)) {throw "Generated interval control failed: $Name"}
    $checks.Add($Name)
}
Test-Table 'full moving interval' {} {param($r) $r.originalIntervalProgress -and $r.distinctSourcePictures -eq 121 -and $r.repeatedSubmissions -eq 0 -and $r.submittedWallSeconds -eq 12 -and $r.missingInteriorSourcePictures -eq 0 -and $r.decoderMapReferenceMismatches -eq 0}
Test-Table 'submitted source absent from map' {param($v) $v.maps=@($v.maps[0..59]) + @($v.maps[61..120])} {param($r) !$r.originalIntervalProgress -and $r.missingMapForPresents -eq 1}
Test-Table 'late mapped frame changes order' {param($v) $v.maps[40],$v.maps[41]=$v.maps[41],$v.maps[40]} {param($r) !$r.originalIntervalProgress -and $r.backwardsOrRepeatedMap -eq 1}
Test-Table 'shifted mapped source time' {param($v) $v.maps[50].pts+=0.02D} {param($r) !$r.originalIntervalProgress -and $r.decoderMapReferenceMismatches -eq 1}
Test-Table 'wrong decoder tick' {param($v) $v.maps[50].decoderPts+=20} {param($r) $r.originalIntervalProgress -and $r.decoderMapReferenceMismatches -eq 1}
Test-Table 'wrong surface identity' {param($v) $v.maps[50].sameSurface=$false} {param($r) $r.originalIntervalProgress -and $r.decoderMapReferenceMismatches -eq 1}
Test-Table 'repeat hides missing interior picture' {param($v) $v.presents[50].pts=$v.presents[49].pts} {param($r) $r.originalIntervalProgress -and $r.repeatedSubmissions -eq 1 -and $r.missingInteriorSourcePictures -eq 1}
Test-Table 'interior gap alone' {param($v) $v.presents=@($v.presents[0..59]) + @($v.presents[61..120])} {param($r) $r.originalIntervalProgress -and $r.missingInteriorSourcePictures -eq 1 -and $r.repeatedSubmissions -eq 0}
Test-Table 'present timestamp goes backward' {param($v) $v.presents[55].pts=5.2D} {param($r) !$r.originalIntervalProgress -and $r.backwardsSubmitted -eq 1}
Test-Table 'submitted source span short' {param($v) $v.presents=@($v.presents[0..100])} {param($r) !$r.originalIntervalProgress -and !$r.submittedSpanThresholdMet -and $r.playbackSpanThresholdMet}
Test-Table 'playback sample span short' {param($v) $v.samples[1].pts=11.54D} {param($r) !$r.originalIntervalProgress -and $r.submittedSpanThresholdMet -and !$r.playbackSpanThresholdMet}
Test-Table 'insufficient playback samples' {param($v) $v.samples=@($v.samples[0])} {param($r) !$r.originalIntervalProgress -and !$r.playbackSampleCountMet}
Test-Table 'wrong-mode samples do not qualify' {param($v) $v.samples[1].strict=$false} {param($r) !$r.originalIntervalProgress -and $r.wrongModeOrVoSamples -eq 1}
Test-Table 'playback clock goes backward' {param($v) $v.samples=@($v.samples[0],@{pts=0.5D;wallUs=1400000;strict=$true;vo=$true},@{pts=0.4D;wallUs=1500000;strict=$true;vo=$true},$v.samples[1])} {param($r) !$r.originalIntervalProgress -and $r.backwardsPlaybackSamples -eq 1}
Test-Table 'slow wall clock with full source span' {param($v) foreach($s in $v.presents){$s.wallUs=[long]($s.wallUs*1.5)};$v.observerEndUs=21000000} {param($r) $r.originalIntervalProgress -and $r.submittedWallSeconds -eq 18 -and $r.submittedWallMinusSourceSeconds -eq 6}
Test-Table 'nonmonotonic observer wall clock' {param($v) $v.presents[50].wallUs=$v.presents[48].wallUs} {param($r) $r.originalIntervalProgress -and $r.wallClockErrors -gt 0}
Test-Table 'negative pre-video notification' {param($v) $v.presents=@(@{pts=-1D;wallUs=1})+@($v.presents)} {param($r) $r.originalIntervalProgress -and $r.negativeNotificationsIgnored -eq 1}
Test-Table 'deadline boundaries are inclusive' {param($v) foreach($s in @($v.maps)+@($v.presents)+@($v.samples)){$s.wallUs+=7000000};$v.observerEndUs=23000000} {param($r) $r.originalIntervalProgress -and $r.startupWithinEightSeconds -and $r.observerWithinTwentyThreeSeconds}
Test-Table 'late startup and overall deadline are independent of source progression' {param($v) foreach($s in @($v.maps)+@($v.presents)+@($v.samples)){$s.wallUs+=7000001};$v.observerEndUs=23000001} {param($r) $r.originalIntervalProgress -and !$r.startupWithinEightSeconds -and !$r.observerWithinTwentyThreeSeconds}
Test-Table 'missing first map leaves startup unknown' {param($v) $v.maps=@()} {param($r) !$r.originalIntervalProgress -and $null -eq $r.startupWithinEightSeconds -and $r.observerWithinTwentyThreeSeconds}
[pscustomobject]@{test='GI-03';status='PASS';cases=$checks.ToArray()}|ConvertTo-Json -Depth 4
