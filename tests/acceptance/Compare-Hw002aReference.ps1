#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$ProbeJson,
    [Parameter(Mandatory)][string]$ReferenceTsv
)
$ErrorActionPreference = 'Stop'
$probe = Get-Content -LiteralPath $ProbeJson -Raw -Encoding UTF8 | ConvertFrom-Json
$reference = @(Get-Content -LiteralPath $ReferenceTsv)
if (!$probe.query -or $probe.command -ne 'profiles' -or !$reference.Count) {
    throw 'Comparison needs a completed observer process and a native profile query.'
}
if ($probe.requestedLuid -ne $probe.query.actualLuid -or $null -ne $probe.negotiatedSurface) {
    throw 'Adapter identity or negotiated-surface state is inconsistent.'
}
foreach ($field in 'initStatus','decodeStatus','renderStatus','fidelityStatus','transferStatus','powerStatus') {
    if ($probe.$field -ne 'NOT_TESTED') { throw "Unexpected capability-only result for $field." }
}

# Project only the independently observed fields. Preserve multiplicity, indices, failed API calls
# and nulls. Hexadecimal case and report ordering do not affect a tuple's identity.
$observed = @(foreach ($a in $probe.adapters) {
    if (!$a.luid) { throw 'Cannot cross-check an adapter lacking a LUID.' }
    @('adapter',$a.luid,$a.vendorId,$a.deviceId,[int]$a.software) -join "`t"
    foreach ($o in $a.outputs) {
        if ($o.enumHresult) { @('output-error',$a.luid,$o.index,$o.enumHresult) -join "`t" }
        elseif ($null -eq $o.attached) { @('description-error',$a.luid,$o.index,$o.descriptionHresult) -join "`t" }
        else { (@('output',$a.luid,$o.index,[int]$o.attached) + @($o.desktopRect)) -join "`t" }
    }
}
@('device',$probe.query.actualLuid,$probe.query.profileCount,$probe.width,$probe.height) -join "`t"
foreach ($p in $probe.query.profiles) {
    $guid = if ($null -eq $p.guid) {'-'} else {$p.guid}
    @('profile',$p.index,$p.hresult,$guid) -join "`t"
    foreach ($f in $p.formats) {
        $supported = if ($null -eq $f.supported) {'-'} else {[int]$f.supported}
        @('format',$p.index,$f.dxgiFormat,$f.hresult,$supported) -join "`t"
        if ($null -eq $f.configurations) { continue }
        $c = $f.configurations
        $count = if ($null -eq $c.count) {'-'} else {$c.count}
        @('count',$p.index,$f.dxgiFormat,$c.countHresult,$count) -join "`t"
        foreach ($e in $c.entries) {
            $fields = @('config',$p.index,$f.dxgiFormat,$e.index,$e.hresult)
            if ($null -ne $e.bitstreamRaw) { $fields += @($e.bitstreamRaw,$e.minRenderTargets,$e.decoderSpecific) + @($e.encryption) }
            $fields -join "`t"
        }
    }
})

$expected = @($reference | ForEach-Object { $_.ToLowerInvariant() } | Sort-Object)
$actual = @($observed | ForEach-Object { $_.ToLowerInvariant() } | Sort-Object)
if ($actual.Count -ne $expected.Count) { throw "Row count differs: probe $($actual.Count), observer $($expected.Count)." }
for ($i = 0; $i -lt $expected.Count; $i++) {
    if ($expected[$i] -cne $actual[$i]) {
        $rowType = $expected[$i].Split([char]9)[0]
        throw "Private query outputs differ near sorted row $i ($rowType)."
    }
}
"Matched $($actual.Count) private capability observations."
