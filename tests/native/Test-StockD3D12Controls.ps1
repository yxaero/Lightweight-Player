#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$BaselineJson,
    [Parameter(Mandatory)][string]$ClipPath,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference='Stop'
$scripts=Join-Path $PSScriptRoot '../../scripts'
. (Join-Path $scripts 'Phase0.Common.ps1')
$measure=Join-Path $scripts 'StockD3D12.Common.ps1'
. $measure
$runner=Join-Path $scripts 'Test-StockFfmpeg.ps1'
$baselineFile=Get-Phase0LocalItem $BaselineJson
$base=[IO.File]::ReadAllText($baselineFile.FullName)|ConvertFrom-Json
$ordinary='software','d3d11-native','d3d11-download','qsv-native','qsv-download'
$extended=$ordinary+@('d3d12-native','d3d12-download')
$runnerHash=(Get-FileHash $runner).Hash
$classifierHash=(Get-FileHash $measure).Hash
if($base.source -cne 'synthetic' -or $base.runnerSha256 -cne $runnerHash -or
    ($base.results.requested -join ',') -cne ($extended -join ',') -or
    @($base.results|Where-Object {$_.status -cne 'PASS' -or $_.outputFrames -ne 16}).Count){
    throw 'A seven-row passing generated 16-frame comparison from the current runner is required.'
}
$original=(Get-Phase0LocalItem $base.validationRecord).FullName
$v=[IO.File]::ReadAllText($original)|ConvertFrom-Json
if($v.source -cne 'synthetic' -or (Get-FileHash $original).Hash -cne $base.validationSha256 -or
    (Get-FileHash -LiteralPath (Get-Phase0LocalItem $ClipPath).FullName).Hash -cne $base.sourceSha256 -or
    $v.sourceSha256 -cne $base.sourceSha256 -or (Get-FileHash -LiteralPath $v.reference).Hash -cne $base.referenceSha256 -or
    @($base.results|Where-Object {$_.requested -like 'd3d12-*' -and $_.d3d12.classifierSha256 -cne $classifierHash}).Count){
    throw 'Control input or classifier identity has changed.'
}
$dir=New-Phase0Run $PrivateDirectory 'stock-d3d12-controls'
$arguments=@{ClipPath=$ClipPath;BinDirectory=$BinDirectory;PrivateDirectory=$dir;AdapterIndex=$base.adapterIndex}
$cases=[Collections.Generic.List[object]]::new()
function Record-Check([string]$Name,[bool]$Matched,[string]$Evidence){
    $cases.Add([ordered]@{name=$Name;matched=$Matched;evidence=$Evidence})
}
$defaultRun=& $runner @arguments -ValidationJson $original -ExpectedPciId $base.expectedPciId
$default=([IO.File]::ReadAllText($defaultRun)|ConvertFrom-Json).results
Record-Check 'default row names and order' (($default.requested -join ',') -ceq ($ordinary -join ',')) $defaultRun
for($i=0;$i -lt $ordinary.Count;$i++){
    $keys=@('requested','status','exitCode','timedOut','logTruncated','decodedFrames','outputFrames','decoderErrors','mappingMatched',
        'graphInputFormats','observedDecoderOutput','observedDevicePciIds','nativeSinkMatched','qsvMemoryObservations',
        'qsvVideoMemoryObserved','downloadLayout','matchedOrderedRecords','referenceClockMatched','comparisonError')
    $before=$default[$i]|Select-Object -Property $keys|ConvertTo-Json -Compress
    $after=$base.results[$i]|Select-Object -Property $keys|ConvertTo-Json -Compress
    Record-Check ("default/opt-in parity "+$ordinary[$i]) ($before -ceq $after) $defaultRun
}

# Mutate a new private reference for each assertion and use the ordinary pinned executables.
foreach($change in 'hash','pts','timebase','wrong-pci'){
    $validation=$original
    $pci=$base.expectedPciId
    if($change -ceq 'wrong-pci'){$pci=if($pci -eq 'ffff:ffff'){'0000:0000'}else{'ffff:ffff'}}
    else{
        $record=[IO.File]::ReadAllText($original)|ConvertFrom-Json
        $lines=[IO.File]::ReadAllLines($record.reference)
        $altered=$false
        for($i=0;$i -lt $lines.Length;$i++){
            if($change -ceq 'timebase'){
                if($lines[$i] -notmatch '^#tb 0:\s*(\d+)/(\d+)\s*$'){continue}
                $lines[$i]='#tb 0: '+$Matches[1]+'/'+([long]$Matches[2]+1)
            }else{
                if($lines[$i] -notmatch '^\s*0,'){continue}
                $fields=$lines[$i].Split(',')
                if($change -ceq 'hash'){
                    $hash=$fields[5].Trim()
                    $prefix=if($hash[0] -eq '0'){'1'}else{'0'}
                    $fields[5]=$prefix+$hash.Substring(1)
                }else{$fields[2]=[string]([long]$fields[2]+1)}
                $lines[$i]=$fields -join ','
            }
            $altered=$true
            break
        }
        if(!$altered){throw "No matching reference field for $change."}
        $record.reference=Join-Path $dir ($change+'.framehash')
        [IO.File]::WriteAllLines($record.reference,$lines)
        $validation=Join-Path $dir ($change+'.json')
        Write-Phase0Json $validation $record
    }
    $receipt=& $runner @arguments -IncludeD3D12 -ValidationJson $validation -ExpectedPciId $pci
    $rows=([IO.File]::ReadAllText($receipt)|ConvertFrom-Json).results
    $native=$rows[5];$download=$rows[6]
    $ok=($rows.requested -join ',') -ceq ($extended -join ',') -and
        $native.d3d12.progression -ceq 'PASS' -and $download.d3d12.progression -ceq 'PASS'
    if($change -ceq 'wrong-pci'){
        $ok=$ok -and $native.status -ceq 'FAIL' -and $download.status -ceq 'FAIL' -and
            $native.d3d12.pciAttribution -ceq 'FAIL' -and $download.d3d12.pciAttribution -ceq 'FAIL' -and
            $download.d3d12.orderedPixelAndTimeRecords -ceq 'PASS'
    }else{
        $changedFrame=$change -cne 'timebase'
        $expectedMatches=if($changedFrame){15}else{16}
        $ok=$ok -and $native.status -ceq 'PASS' -and $download.status -ceq 'FAIL' -and
            $download.referenceClockMatched -eq $changedFrame -and $download.matchedOrderedRecords -eq $expectedMatches -and
            $download.d3d12.pciAttribution -ceq 'PASS' -and $download.d3d12.orderedPixelAndTimeRecords -ceq 'FAIL'
    }
    Record-Check ("ordinary runner "+$change) $ok $receipt
}

# Vary a single observation from a verified native row to exercise the same decision function.
$native=$base.results[5]
$fixtures=@(
    @{name='positive';field='decodedFrames';value=16;status='PASS';progress='PASS';pci='PASS'},
    @{name='missing PCI';field='observedDevicePciIds';value=@();status='BLOCKED';progress='PASS';pci='BLOCKED'},
    @{name='conflicting PCI';field='observedDevicePciIds';value=@($base.expectedPciId,'1234:5678');status='FAIL';progress='PASS';pci='FAIL'},
    @{name='empty graph';field='graphInputFormats';value=@()},
    @{name='software graph';field='graphInputFormats';value=@('yuv420p')},
    @{name='mixed graph';field='graphInputFormats';value=@('d3d12','yuv420p')},
    @{name='zero decoded';field='decodedFrames';value=0},
    @{name='missing output count';field='outputFrames';value=$null},
    @{name='incomplete output';field='outputFrames';value=15},
    @{name='missing error count';field='decoderErrors';value=$null},
    @{name='string count';field='decodedFrames';value='16'},
    @{name='wrong sink';field='nativeSinkMatched';value=$false},
    @{name='unknown timeout';field='timedOut';value=$null},
    @{name='missing mapping';field='mappingMatched';value=$false}
)
foreach($fixture in $fixtures){
    $row=$native|ConvertTo-Json -Depth 5 -Compress|ConvertFrom-Json
    $row.($fixture.field)=$fixture.value
    $out=Measure-StockD3D12Row $row $base.expectedPciId
    $expectedStatus=if($fixture.status){$fixture.status}else{'FAIL'}
    $expectedProgress=if($fixture.progress){$fixture.progress}else{'FAIL'}
    $expectedPci=if($fixture.pci){$fixture.pci}else{'PASS'}
    Record-Check ('classifier '+$fixture.name) ($out.status -ceq $expectedStatus -and $out.progression -ceq $expectedProgress -and
        $out.pciAttribution -ceq $expectedPci -and $out.orderedPixelAndTimeRecords -ceq 'NOT_TESTED' -and
        $null -eq $out.actualAdapterLuid -and $null -eq $out.driverInternalTransfers) $baselineFile.FullName
}
$failures=@($cases|Where-Object {!$_.matched})
$result=Join-Path $dir 'controls.json'
Write-Phase0Json $result ([ordered]@{status=$(if($failures.Count){'FAIL'}else{'PASS'});runnerSha256=$runnerHash;classifierSha256=$classifierHash;
    harnessSha256=(Get-FileHash $PSCommandPath).Hash;baselineSha256=(Get-FileHash $baselineFile.FullName).Hash;
    fixtureSha256=$base.sourceSha256;ffmpegSha256=$base.ffmpegSha256;cases=$cases})
$result
if($failures.Count){throw ('Failed controls: '+(($failures.name) -join ', '))}
