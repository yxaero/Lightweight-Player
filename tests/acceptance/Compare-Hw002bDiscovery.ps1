#requires -Version 5.1
param([Parameter(Mandatory)][string]$ProbeJson, [Parameter(Mandatory)][string]$ReferenceTsv)
$ErrorActionPreference = 'Stop'
$probe = Get-Content -LiteralPath $ProbeJson -Raw -Encoding UTF8 | ConvertFrom-Json
if ($probe.result) { $probe = $probe.result }
if ($probe.category -ine '{D6C02D4B-6833-45B4-971A-05A4B04BAB91}' -or
    $probe.decodeStatus -ne 'NOT_TESTED' -or $probe.renderStatus -ne 'NOT_TESTED') { throw 'Unexpected MF discovery scope.' }
$subtypes = @{ h264='{34363248-0000-0010-8000-00AA00389B71}'; hevc='{43564548-0000-0010-8000-00AA00389B71}' }
$actual = @(foreach ($codec in 'h264','hevc') {
    $result = $probe.$codec
    if ($result.flags -ne 4 -or $null -ne $result.outputFilter -or $result.inputSubtype -ine $subtypes[$codec]) { throw 'Input filter mismatch.' }
    $count = if ($null -eq $result.count) {'-'} else {$result.count}
    @('enumeration',$codec,$result.hresult,$count) -join "`t"
    if ($result.candidates.Count -ne $result.count) { throw 'Candidate count mismatch.' }
    foreach ($candidate in $result.candidates) {
        if (!$candidate.clsid) { throw 'Candidate CLSID unavailable.' }
        @('candidate',$codec,$candidate.clsid) -join "`t"
    }
})
$expected = @(Get-Content -LiteralPath $ReferenceTsv | ForEach-Object { $_.ToLowerInvariant() } | Sort-Object)
$observed = @($actual | ForEach-Object { $_.ToLowerInvariant() } | Sort-Object)
if ($expected.Count -ne $observed.Count) { throw 'Reference and probe MF record counts differ.' }
for ($i=0;$i -lt $expected.Count;$i++) {
    if ($expected[$i] -cne $observed[$i]) { throw 'Reference and probe MF observations differ.' }
}
"Matched hardware MFT enumeration for H.264 and HEVC ($($observed.Count-2) registration rows)."
