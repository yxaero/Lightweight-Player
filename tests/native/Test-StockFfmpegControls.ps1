#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$BaselineJson,
    [Parameter(Mandatory)][string]$ClipPath,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$runner = Join-Path $PSScriptRoot '../../scripts/Test-StockFfmpeg.ps1'
$baseline = [IO.File]::ReadAllText((Get-Phase0LocalItem $BaselineJson).FullName) | ConvertFrom-Json
$modes = @('software','d3d11-native','d3d11-download','qsv-native','qsv-download')
if ($baseline.source -cne 'synthetic' -or $baseline.runnerSha256 -ne (Get-FileHash $runner).Hash -or
    $baseline.results.Count -ne 5 -or ($baseline.results.requested -join ',') -cne ($modes -join ',') -or
    @($baseline.results | Where-Object { $_.status -cne 'PASS' -or $_.outputFrames -ne 16 }).Count) {
    throw 'These controls require a 16-frame synthetic baseline with five passing stock modes from this runner.'
}
$original = (Get-Phase0LocalItem $baseline.validationRecord).FullName
$record = [IO.File]::ReadAllText($original) | ConvertFrom-Json
if ($record.source -cne 'synthetic' -or $record.sourceSha256 -ne $baseline.sourceSha256 -or
    (Get-FileHash $original).Hash -ne $baseline.validationSha256 -or
    (Get-FileHash -LiteralPath $record.reference).Hash -ne $baseline.referenceSha256) {
    throw 'Baseline and independent reference identity differ.'
}
$dir = New-Phase0Run $PrivateDirectory 'stock-ffmpeg-controls'
$lines = [IO.File]::ReadAllLines($record.reference)
$n = 0
for ($i = 0; $i -lt $lines.Length; $i++) {
    if ($lines[$i] -notmatch '^\s*0,') { continue }
    $fields = $lines[$i].Split(',')
    # Change DTS, PTS, duration, size and hash on five different frame records.
    if ($n -in 1,2,3,4) { $fields[$n] = [string]([long]$fields[$n] + 1) }
    if ($n -eq 5) { $fields[5] = '0' * 64 }
    $lines[$i] = $fields -join ','
    $n++
}
$record.reference = Join-Path $dir 'altered.framehash'
[IO.File]::WriteAllLines($record.reference,$lines)
$altered = Join-Path $dir 'altered.json'
Write-Phase0Json $altered $record
$run = @{ClipPath=$ClipPath; BinDirectory=$BinDirectory; PrivateDirectory=$dir; AdapterIndex=$baseline.adapterIndex}
$wrongId = if ($baseline.expectedPciId -eq 'ffff:ffff') { '0000:0000' } else { 'ffff:ffff' }
$cases = @(foreach ($name in 'changed-reference','wrong-pci') {
    $reference = if ($name -eq 'changed-reference') { $altered } else { $original }
    $pci = if ($name -eq 'changed-reference') { $baseline.expectedPciId } else { $wrongId }
    $path = & $runner @run -ValidationJson $reference -ExpectedPciId $pci
    $rows = ([IO.File]::ReadAllText($path) | ConvertFrom-Json).results
    if (($rows.requested -join ',') -cne ($modes -join ',')) { throw 'Missing or unexpected mode.' }
    foreach ($row in $rows) {
        $expectedPass = if ($name -eq 'wrong-pci') { $row.requested -ceq 'software' } else { $row.requested.EndsWith('-native') }
        if (($row.status -ceq 'PASS') -ne $expectedPass -or $row.exitCode -ne 0 -or $row.outputFrames -ne 16) {
            throw "Unexpected outcome for $name / $($row.requested). See $path"
        }
        if ($name -eq 'changed-reference' -and !$expectedPass -and $row.matchedOrderedRecords -ne 11) {
            throw "Expected five different mismatching frames. See $path"
        }
    }
    [ordered]@{name=$name; status='PASS'; evidence=$path}
})
$output = Join-Path $dir 'controls.json'
Write-Phase0Json $output ([ordered]@{private=$true; baseline=$BaselineJson; runnerSha256=$baseline.runnerSha256; cases=$cases})
$output
