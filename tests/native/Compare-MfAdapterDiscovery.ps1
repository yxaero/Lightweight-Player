#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$ProbeJson,
    [Parameter(Mandatory)][string]$ReferenceTsv,
    [Parameter(Mandatory)][ValidatePattern('^[0-9A-Fa-f]{8}:[0-9A-Fa-f]{8}$')][string]$AdapterLuid
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$json=Get-Phase0LocalItem $ProbeJson
$tsv=Get-Phase0LocalItem $ReferenceTsv
if($json.Length -gt 4MB -or $tsv.Length -gt 256KB){throw 'MF discovery evidence exceeds the diagnostic bound.'}
$r=([IO.File]::ReadAllText($json.FullName)|ConvertFrom-Json)
if($r.result){$r=$r.result}
function Assert-Scalar($Actual,$Expected){
    $integer=$Expected -is [int] -and ($Actual -is [int] -or $Actual -is [long])
    if($null -eq $Actual -or (!$integer -and $Actual.GetType() -ne $Expected.GetType()) -or $Actual -ine $Expected){
        throw "Missing or contradictory evidence for $Expected."
    }
}
Assert-Scalar $r.status 'PASS'
Assert-Scalar $r.enumerationApi 'MFTEnum2'
Assert-Scalar $r.category '{D6C02D4B-6833-45B4-971A-05A4B04BAB91}'
Assert-Scalar $r.adapterFilter.attribute '{1D39518C-E220-4DA8-A07F-BA172552D6B1}'
Assert-Scalar $r.adapterFilter.type 'blob'
Assert-Scalar $r.adapterFilter.bytes 8
Assert-Scalar $r.requestedLuid $AdapterLuid
Assert-Scalar $r.adapterLuid $AdapterLuid
Assert-Scalar $r.decodeStatus 'NOT_TESTED'
Assert-Scalar $r.renderStatus 'NOT_TESTED'
$types=[ordered]@{h264='{34363248-0000-0010-8000-00AA00389B71}';hevc='{43564548-0000-0010-8000-00AA00389B71}'}
$actual=@(
    "adapter`t$AdapterLuid"
    foreach($key in $types.Keys){
        $result=$r.$key
        Assert-Scalar $result.inputSubtype $types[$key]
        Assert-Scalar $result.flags 4
        Assert-Scalar $result.hresult '0x00000000'
        if(!($result.PSObject.Properties['outputFilter']) -or $null -ne $result.outputFilter -or
           ($result.count -isnot [int] -and $result.count -isnot [long]) -or $result.count -lt 0 -or $result.count -gt 512 -or
           $result.candidates -isnot [array] -or $result.count -ne $result.candidates.Count){throw "Invalid $key filter or candidate count."}
        "enumeration`t$key`t$($result.hresult)`t$($result.count)"
        foreach($candidate in $result.candidates){
            Assert-Scalar $candidate.clsidHresult '0x00000000'
            if($candidate.clsid -isnot [string] -or $candidate.clsid -notmatch '^\{[\da-f]{8}(?:-[\da-f]{4}){3}-[\da-f]{12}\}$'){throw 'Invalid transform CLSID.'}
            "candidate`t$key`t$($candidate.clsid)"
        }
    }
) | Sort-Object
$reference=@([IO.File]::ReadAllLines($tsv.FullName)|Sort-Object)
if($actual.Count -ne $reference.Count){throw 'Independent enumeration record count differs.'}
for($i=0;$i -lt $actual.Count;$i++){
    if($actual[$i] -ine $reference[$i]){throw 'Independent enumeration results differ.'}
}
[pscustomobject]@{status='PASS';scope='Adapter-specific hardware MFT registration';h264=$r.h264.count;hevc=$r.hevc.count}
