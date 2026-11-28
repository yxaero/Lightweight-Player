#requires -Version 5.1
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/StockSdrReference.ps1')

# Tiny synthetic RGB tuples exercise the scorer without standing in for a renderer capture.
function New-SampleControl([string]$Format='yuv422p10le') {
    $points=[object[]]::new(16)
    $frames=[object[]]::new(16)
    for ($n=0;$n -lt 16;$n++) {
        $points[$n]=[object[]]::new(26); $frames[$n]=[object[]]::new(26)
        # For indices 0..15 the XOR parity of the five nibbles equals the index.
        $marker=$n -bor ($n -shl 20)
        for ($i=0;$i -lt 26;$i++) {
            $x=if ($i -lt 24) {8+16*$i} else {160}
            $y=if ($i -lt 24) {8} else {32+$i-24}
            $rgb=if ($i -eq 18) {12,26,47} elseif ($i -eq 24) {30,80,150}
                elseif ($i -eq 25) {100,70,36} elseif ($marker -band (1 -shl $i)) {240,240,240} else {8,8,8}
            $frames[$n][$i]=[pscustomobject]@{x=$x;y=$y;rgb=$rgb;flat=($i -lt 24)}
            $points[$n][$i]=@($x,$y)+$rgb
        }
    }
    [pscustomobject]@{points=$points;reference=[pscustomobject]@{pixelFormat=$Format;frames=$frames}}
}
function Assert-Control([bool]$Predicate,[string]$Name) {
    if (!$Predicate) { throw "Unexpected SDR scoring result for $Name." }
    $checks.Add($Name)
}
$checks=[Collections.Generic.List[string]]::new()
$control=New-SampleControl
$score=Measure-StockSdrSamples $control.points $control.reference 'yuv422p10le'
Assert-Control ($score.status -ceq 'PASS' -and $score.markerErrors -eq 0 -and $score.flatPoints -eq 384 -and
    $score.maxFlatError -eq 0 -and $score.vertical422Status -ceq 'PASS' -and $score.rowPairs.Count -eq 16) 'identity'

$control.points[5][18][2]+=3
$score=Measure-StockSdrSamples $control.points $control.reference 'yuv422p10le'
Assert-Control ($score.status -ceq 'PASS' -and $score.maxFlatError -eq 3) 'three-code boundary'
$control.points[5][18][2]++
$score=Measure-StockSdrSamples $control.points $control.reference 'yuv422p10le'
Assert-Control ($score.status -ceq 'FAIL' -and $score.flatErrors -eq 1 -and $score.maxFlatError -eq 4 -and
    $score.markerErrors -eq 0 -and $score.rowPairErrors -eq 0) 'changed flat color'

$control=New-SampleControl
$site=$control.points[5][18]
$site[2],$site[4]=$site[4],$site[2]
$score=Measure-StockSdrSamples $control.points $control.reference 'yuv422p10le'
Assert-Control ($score.status -ceq 'FAIL' -and $score.flatErrors -eq 1 -and $score.maxFlatError -eq 35 -and
    $score.markerErrors -eq 0) 'BGR read as RGB on chromatic interior'

$control=New-SampleControl
$control.points[7]=$control.points[6]
$score=Measure-StockSdrSamples $control.points $control.reference 'yuv422p10le'
Assert-Control ($score.status -ceq 'FAIL' -and $score.markerErrors -eq 1 -and $score.rowPairErrors -eq 0) 'substituted ordered frame'
$control=New-SampleControl
$control.points[0][20]=@(328,8,240,240,240)
$score=Measure-StockSdrSamples $control.points $control.reference 'yuv422p10le'
Assert-Control ($score.status -ceq 'FAIL' -and $score.markerErrors -eq 1) 'invalid parity'

$control=New-SampleControl
$control.points[7][24][4]=93
$score=Measure-StockSdrSamples $control.points $control.reference 'yuv422p10le'
Assert-Control ($score.status -ceq 'PASS' -and $score.rowPairs[7].observedBlueDelta -eq 57) 'half row contrast'
$control.points[7][24][4]=36
$score=Measure-StockSdrSamples $control.points $control.reference 'yuv422p10le'
Assert-Control ($score.status -ceq 'FAIL' -and $score.vertical422Status -ceq 'FAIL' -and $score.rowPairErrors -eq 1 -and
    $score.flatErrors -eq 0 -and $score.markerErrors -eq 0) 'collapsed 422 row'

$control=New-SampleControl 'yuv420p'
$score=Measure-StockSdrSamples $control.points $control.reference 'yuv420p'
Assert-Control ($score.status -ceq 'PASS' -and $score.vertical422Status -ceq 'SKIPPED' -and $score.rowPairs.Count -eq 0) '420 row criterion inapplicable'
foreach ($sites in $control.reference.frames) { $sites[18].flat=$false }
$score=Measure-StockSdrSamples $control.points $control.reference 'yuv420p'
Assert-Control ($score.status -ceq 'BLOCKED' -and !$score.coverage.chromatic) 'missing chromatic coverage'

$control.points[0][0][0]=7
$rejected=$false
try { $null=Measure-StockSdrSamples $control.points $control.reference 'yuv420p' } catch { $rejected=$_.Exception.Message -ceq 'Sample coordinate mismatch.' }
Assert-Control $rejected 'wrong site rejected'
[pscustomobject]@{test='HW-004-STOCK-SDR-SAMPLES';status='PASS';cases=$checks} | ConvertTo-Json -Depth 4
