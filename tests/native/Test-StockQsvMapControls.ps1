#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$BaselineJson,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference='Stop'
$scripts=Join-Path $PSScriptRoot '../../scripts'
. (Join-Path $scripts 'Phase0.Common.ps1')
$classifier=Join-Path $scripts 'StockQsvMap.Common.ps1'
. $classifier
$runner=Join-Path $scripts 'Test-StockFfmpeg.ps1'
$baselineFile=(Get-Phase0LocalItem $BaselineJson).FullName
$baseline=[IO.File]::ReadAllText($baselineFile)|ConvertFrom-Json
$ordinary='software','d3d11-native','d3d11-download','qsv-native','qsv-download'
$d3d12='d3d12-native','d3d12-download'
$qsvMap='qsv-map-native','qsv-map-download'
$allModes=$ordinary+$d3d12+$qsvMap
$runnerHash=(Get-FileHash -LiteralPath $runner).Hash
$classifierHash=(Get-FileHash -LiteralPath $classifier).Hash
if($baseline.source -cne 'synthetic' -or $baseline.runnerSha256 -ne $runnerHash -or
   ($baseline.results.requested -join ',') -cne ($allModes -join ',')){
    throw 'Use a generated combined-mode receipt produced by the current runner.'
}
$v=[IO.File]::ReadAllText((Get-Phase0LocalItem $baseline.validationRecord).FullName)|ConvertFrom-Json
$mapRows=@($baseline.results|Where-Object {$_.requested -cin $qsvMap})
if($v.source -cne 'synthetic' -or $v.expectedFrames -ne 16 -or $v.streamIndex -ne 0 -or $v.sourceSha256 -cne $baseline.sourceSha256 -or
   (Get-FileHash -LiteralPath $baseline.validationRecord).Hash -cne $baseline.validationSha256 -or
   $v.reference -cne $baseline.reference -or (Get-FileHash -LiteralPath $v.reference).Hash -cne $baseline.referenceSha256 -or
   $mapRows.Count -ne 2 -or @($mapRows | Where-Object {$_.qsvMap.classifierSha256 -cne $classifierHash}).Count){
    throw 'Generated reference, validation or classifier identity mismatch.'
}
$inputIndex=[Array]::IndexOf($mapRows[0].arguments,'-i')
if($inputIndex -lt 0){throw 'Missing input path'}
$clip=(Get-Phase0LocalItem $mapRows[0].arguments[$inputIndex+1]).FullName
if((Get-FileHash -LiteralPath $clip).Hash -cne $baseline.sourceSha256){throw 'Generated source digest differs'}
$tools=Open-Phase0Tools $BinDirectory
try{if((Get-FileHash -LiteralPath $tools['ffmpeg.exe'].Name).Hash -cne $baseline.ffmpegSha256){throw 'FFmpeg identity mismatch'}}finally{foreach($handle in $tools.Values){$handle.Dispose()}}
$dir=New-Phase0Run $PrivateDirectory 'stock-qsv-map-controls'
$cases=[Collections.Generic.List[object]]::new()
function Check([string]$Name,[bool]$Matched,[object]$Observed,[string]$Evidence){
    $cases.Add([ordered]@{name=$Name;matched=$Matched;observed=$Observed;evidence=$Evidence})
}
# Provide the clock and ordered DTS/PTS/duration/size/digest from the bound independent framehash.
$records=[Collections.Generic.List[string]]::new()
$timebase=$null
foreach($line in [IO.File]::ReadAllLines($v.reference)){
    if($line -match '^#tb 0:\s*(\d+/\d+)$'){$timebase=$Matches[1]}
    elseif($line -match '^\s*0,'){
        $parts=$line.Split(',')|ForEach-Object {$_.Trim()}
        if($parts.Count -ne 6 -or $parts[5] -cnotmatch '^[a-f0-9]{64}$'){throw 'Unexpected generated framehash'}
        $records.Add(($parts[1..5] -join ','))
    }
}
if(!$timebase -or $records.Count -ne 16){throw 'Expected a complete independent reference'}
$reference=[pscustomobject]@{timeBase=$timebase;frames=$records}
$native=$mapRows[0]
$download=$mapRows[1]
$nativeLog=[IO.File]::ReadAllText((Get-Phase0LocalItem $native.log).FullName)
$downloadLog=[IO.File]::ReadAllText((Get-Phase0LocalItem $download.log).FullName)
$badPci=if($baseline.expectedPciId -ieq 'ffff:ffff'){'eeee:eeee'}else{'ffff:ffff'}
function Classify($Row,[string]$Log){
    Measure-StockQsvMap $Row $Log $baseline.adapterIndex $baseline.expectedPciId $v.sourcePixelFormat $reference $v.codec
}
function Duplicate($Value){$Value|ConvertTo-Json -Depth 9 -Compress|ConvertFrom-Json}
function Replay($Why,$Row,[string]$Log,[string]$Want='FAIL'){
    $observed=Classify $Row $Log
    Check ('replay '+$Why) ($observed.status -ceq $Want) $observed $baselineFile
}
function AlterLog([string]$Why,$Row,[string]$Log,[string]$Pattern,[string]$Replacement,[string]$Want='FAIL'){
    $changed=[regex]::Replace($Log,$Pattern,$Replacement)
    if($changed -ceq $Log){throw "Replay did not modify an observation for $Why"}
    Replay $Why $Row $changed $Want
}
function AlterArgument([string]$Why,$Row,[string]$Log,[string]$Old,[string]$New){
    $copy=Duplicate $Row
    $i=[Array]::IndexOf($copy.arguments,$Old)
    if($i -lt 0){throw "Missing argument for control $Why"}
    $copy.arguments[$i]=$New
    Replay $Why $copy $Log
}
foreach($source in $mapRows){
    $e=Classify $source ([IO.File]::ReadAllText($source.log))
    Check ('original '+$source.requested) ($e.status -ceq 'PASS' -and $e.directMapping -and $e.matchedDecodeAndDrain -and $e.devicePciStatus -ceq 'PASS' -and
        $null -eq $e.actualAdapterLuid -and $null -eq $e.physicalResourceIdentity -and $null -eq $e.driverInternalTransfers -and
        $e.presentation -ceq 'NOT_TESTED' -and $e.power -ceq 'NOT_TESTED') $e $baselineFile
}

# Isolate the requested parent, decoder, stream and mandatory hardware format in saved arguments.
$decoder=$v.codec+'_qsv'
foreach($change in @(
    @{name='wrong input decoder';old=$decoder;new=$v.codec},
    @{name='wrong input stream';old='0:0';new='0:1'},
    @{name='wrong parent index';old=('d3d11va=dx:'+$baseline.adapterIndex);new=('d3d11va=dx:'+($baseline.adapterIndex+1))},
    @{name='wrong QSV parent';old='qsv=qs@dx';new='qsv=qs@other'},
    @{name='permitted auto-conversion';old='-noauto_conversion_filters';new='-auto_conversion_filters'},
    @{name='wrong sink pixel format';old='+d3d11';new='+nv12'},
    @{name='wrong native muxer';old='null';new='framehash'},
    @{name='wrong sink encoder';old='wrapped_avframe';new='rawvideo'}
)){
    AlterArgument $change.name $native $nativeLog $change.old $change.new
}
foreach($row in $mapRows){
    $filter=$row.arguments[([Array]::IndexOf($row.arguments,'-vf')+1)]
    $log=[IO.File]::ReadAllText($row.log)
    AlterArgument ($row.requested+' no direct flag') $row $log $filter $filter.Replace('read+direct','read')
    AlterArgument ($row.requested+' wrong intermediate format') $row $log $filter $filter.Replace('format=d3d11','format=nv12')
    AlterArgument ($row.requested+' early CPU download') $row $log $filter ('hwdownload,'+$filter)
}
$graphLine='(?m)^\[graph [^\]\r\n]+ input from stream 0:0 @ [^\]\r\n]+\][^\r\n]*\bpixfmt:qsv tb:[^\r\n]+'
$memoryLine='(?m)^\['+$decoder+' @ [^\]\r\n]+\] Decoder: output is video memory surface\r?$'
$deviceLine='(?im)^\[D3D11VA @ [^\]\r\n]+\] Using device [0-9a-f]{4}:[0-9a-f]{4}\b[^\r\n]*'
$sinkLine='(?m)^[ \t]*Stream #0:0[^\r\n]*?: Video: wrapped_avframe,[^\r\n]*\bd3d11[^\r\n]+'
AlterLog 'missing graph input' $native $nativeLog $graphLine ''
AlterLog 'software graph' $native $nativeLog 'pixfmt:qsv tb:' 'pixfmt:nv12 tb:'
$g=[regex]::Match($nativeLog,$graphLine).Value
Replay 'mixed graph log' $native ($nativeLog+[Environment]::NewLine+$g.Replace('pixfmt:qsv','pixfmt:nv12'))
AlterLog 'system memory' $native $nativeLog 'Decoder: output is video memory surface' 'Decoder: output is system memory surface'
$memory=[regex]::Match($nativeLog,$memoryLine).Value.Trim()
if(!$memory){throw 'Missing original QSV memory observation'}
Replay 'conflicting decoder memory' $native ($nativeLog+[Environment]::NewLine+$memory.Replace('video memory','system memory'))
AlterLog 'missing PCI' $native $nativeLog $deviceLine '' 'BLOCKED'
AlterLog 'wrong PCI' $native $nativeLog ([regex]::Escape($baseline.expectedPciId)) $badPci
Replay 'conflicting PCI' $native ($nativeLog+[Environment]::NewLine+'[D3D11VA @ 0123] Using device '+$badPci+' (control).')
AlterLog 'no recorded direct mode' $native $nativeLog "Setting 'mode' to value 'read\+direct'" "Setting 'mode' to value 'read'"
AlterLog 'no D3D11 map config' $native $nativeLog 'Configure hwmap qsv -> d3d11\.' 'Configure hwmap qsv -> nv12.'
AlterLog 'missing D3D11 native sink' $native $nativeLog $sinkLine ''
$sink=[regex]::Match($nativeLog,$sinkLine).Value.Trim()
Replay 'conflicting D3D11 native sink' $native ($nativeLog+[Environment]::NewLine+$sink.Replace('d3d11','nv12'))
AlterLog 'wrong sink stream' $native $nativeLog $sinkLine $sink.Replace('Stream #0:0','Stream #0:1')
AlterLog 'wrong filter output' $download $downloadLog 'Filter output: d3d11,' 'Filter output: nv12,'
AlterLog 'wrong filter input' $native $nativeLog 'Filter input: qsv,' 'Filter input: nv12,'
AlterLog 'incomplete filter events' $native $nativeLog '(?m)^\[hwmap @ [^\]]+\] Filter output: d3d11, 384x64 \(0\)\.\r?$' ''
AlterLog 'wrong stream mapping report' $native $nativeLog 'Stream #0:0 -> #0:0' 'Stream #0:1 -> #0:0'
AlterLog 'missing drain' $native $nativeLog '16 frames decoded; 0 decode errors' '15 frames decoded; 0 decode errors'
AlterLog 'missing sink frame' $native $nativeLog '16 frames encoded; 16 packets muxed' '15 frames encoded; 15 packets muxed'
foreach($change in @(
    @{name='software graph field';field='graphInputFormats';value=@('nv12')},
    @{name='mixed graph field';field='graphInputFormats';value=@('qsv','nv12')},
    @{name='system memory field';field='qsvMemoryObservations';value=@('output is system memory surface')},
    @{name='two memory field types';field='qsvMemoryObservations';value=@('output is video memory surface','output is system memory surface')},
    @{name='missing decode count';field='decodedFrames';value=$null},
    @{name='incomplete output field';field='outputFrames';value=15},
    @{name='string count';field='decodedFrames';value='16'},
    @{name='string expected count';field='expectedFrames';value='16'},
    @{name='missing native sink field';field='nativeSinkMatched';value=$null},
    @{name='string zero errors';field='decoderErrors';value='0'},
    @{name='missing timeout status';field='timedOut';value=$null},
    @{name='truncated log';field='logTruncated';value=$true}
)){
    $copy=Duplicate $native
    $copy.($change.field)=$change.value
    Replay $change.name $copy $nativeLog
}
# Rerun the normal entry point with both independent opt-ins off, then D3D12 only.
$runArgs=@{ClipPath=$clip;BinDirectory=$BinDirectory;PrivateDirectory=$dir;AdapterIndex=$baseline.adapterIndex}
$keys='requested','status','exitCode','timedOut','logTruncated','decodedFrames','outputFrames','decoderErrors','mappingMatched','graphInputFormats','observedDecoderOutput','observedDevicePciIds','nativeSinkMatched','qsvMemoryObservations','downloadLayout','matchedOrderedRecords','referenceClockMatched','comparisonError'
foreach($enable in $false,$true){
    $receipt=& $runner @runArgs -ValidationJson $baseline.validationRecord -ExpectedPciId $baseline.expectedPciId -IncludeD3D12:$enable
    $rows=([IO.File]::ReadAllText($receipt)|ConvertFrom-Json).results
    $expected=if($enable){$ordinary+$d3d12}else{$ordinary}
    Check ("row order D3D12=$enable") (($rows.requested -join ',') -ceq ($expected -join ',')) @($rows.requested) $receipt
    foreach($i in 0..($expected.Count-1)){
        $before=$baseline.results[$i]|Select-Object -Property $keys|ConvertTo-Json -Depth 4 -Compress
        $after=$rows[$i]|Select-Object -Property $keys|ConvertTo-Json -Depth 4 -Compress
        Check ("baseline D3D12=$enable "+$expected[$i]) ($before -ceq $after) $rows[$i].status $receipt
    }
}
# Change one independently bound field per trial and confirm actual reruns preserve hardware evidence.
foreach($change in 'pixel','pts','wrong-pci'){
    $validation=$baseline.validationRecord
    $pci=$baseline.expectedPciId
    if($change -eq 'wrong-pci'){$pci=$badPci}
    else{
        $record=Duplicate $v
        $lines=[IO.File]::ReadAllLines($v.reference)
        $dataIndex=-1
        for($i=$lines.Count-1;$i -ge 0;$i--){if($lines[$i] -match '^\s*0,'){$dataIndex=$i;break}}
        if($dataIndex -lt 0){throw 'Expected a drained frame record'}
        $parts=$lines[$dataIndex].Split(',')
        if($change -eq 'pts'){$parts[2]=[string]([long]$parts[2]+1)}
        else{$digest=$parts[5].Trim();$prefix=if($digest[0] -eq 'a'){'b'}else{'a'};$parts[5]=$prefix+$digest.Substring(1)}
        $lines[$dataIndex]=$parts -join ','
        $record.reference=Join-Path $dir ($change+'.framehash')
        [IO.File]::WriteAllLines($record.reference,$lines)
        $validation=Join-Path $dir ($change+'-validation.json')
        Write-Phase0Json $validation $record
    }
    $receipt=& $runner @runArgs -ValidationJson $validation -ExpectedPciId $pci -IncludeQsvD3D11Map
    $c=[IO.File]::ReadAllText($receipt)|ConvertFrom-Json
    $n=$c.results[-2];$d=$c.results[-1]
    $namesOK=($c.results.requested -join ',') -ceq (($ordinary+$qsvMap) -join ',')
    $matched=$namesOK -and $n.qsvMap.matchedDecodeAndDrain -and $d.qsvMap.matchedDecodeAndDrain -and $d.status -ceq 'FAIL'
    if($change -eq 'wrong-pci'){$matched=$matched -and $n.status -ceq 'FAIL' -and $d.qsvMap.devicePciStatus -ceq 'FAIL' -and $d.matchedOrderedRecords -eq 16}
    else{$matched=$matched -and $d.matchedOrderedRecords -eq 15 -and $d.referenceClockMatched -and $d.qsvMap.orderedPixelAndTimeRecords -ceq 'FAIL'}
    Check ('real runner '+$change) $matched ([ordered]@{native=$n.qsvMap;download=$d.qsvMap;matchedRecords=$d.matchedOrderedRecords}) $receipt
}
$failed=@($cases|Where-Object {!$_.matched})
$rawEvidence=@{}
foreach($file in @($native.log,$download.log,$download.framehash,$v.reference)+@($cases.evidence|Sort-Object -Unique)){
    $rawEvidence[$file]=(Get-FileHash -LiteralPath $file).Hash
}
if($runnerHash -cne (Get-FileHash -LiteralPath $runner).Hash -or $classifierHash -cne (Get-FileHash -LiteralPath $classifier).Hash){
    throw 'The runner or classifier changed during qualification. Use fresh capture and controls.'
}
$result=Join-Path $dir 'controls.json'
Write-Phase0Json $result ([ordered]@{status=$(if($failed.Count){'FAIL'}else{'PASS'});test='QM-04';baseline=$baselineFile;baselineSha256=(Get-FileHash -LiteralPath $baselineFile).Hash;
    approvalSha256=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/HW-003-QSV-D3D11-MAP.md')).Hash;
    runnerSha256=$runnerHash;classifierSha256=$classifierHash;harnessSha256=(Get-FileHash -LiteralPath $PSCommandPath).Hash;
    sourceSha256=$baseline.sourceSha256;referenceSha256=$baseline.referenceSha256;ffmpegSha256=$baseline.ffmpegSha256;rawEvidence=$rawEvidence;cases=$cases})
$result
if($failed.Count){throw ('Failed controls: '+($failed.name -join ', '))}

