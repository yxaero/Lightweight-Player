# The software layout conversion takes place only after the validation download.
function Get-StockQsvMapFilter([bool]$Native,[string]$DownloadLayout,[string]$SourceFormat) {
    $graph='hwmap=derive_device=d3d11va:mode=read+direct,format=d3d11'
    if($Native){return $graph}
    return "$graph,hwdownload,format=$DownloadLayout,scale=iw:ih,format=$SourceFormat"
}

function Measure-StockQsvMap($Row,[string]$Log,[int]$AdapterIndex,[string]$PciId,[string]$SourceFormat,$Reference,[string]$Codec) {
    $native=$Row.requested -ceq 'qsv-map-native'
    if(!$native -and $Row.requested -cne 'qsv-map-download'){throw 'Expected a QSV mapping row.'}
    if($Codec -cnotin 'h264','hevc'){throw 'Expected a generated AVC or HEVC control.'}
    $layout=switch($SourceFormat){'yuv420p'{'nv12'} 'yuv420p10le'{'p010le'} 'yuv422p10le'{'y210le'}}
    $decoder=$Codec+'_qsv'
    $encoder=if($native){'wrapped_avframe'}else{'rawvideo'}
    $outputFormat=if($native){'+d3d11'}else{$SourceFormat}
    $muxer=if($native){'null'}else{'framehash'}
    $options=$Row.arguments
    $graph=Get-StockQsvMapFilter $native $layout $SourceFormat
    $expectedOptions=[ordered]@{
        '-init_hw_device'=@("d3d11va=dx:$AdapterIndex",'qsv=qs@dx'); '-filter_hw_device'=@('dx')
        '-hwaccel'=@('qsv'); '-hwaccel_device'=@('qs'); '-hwaccel_output_format'=@('qsv'); '-vf'=@($graph)
        '-c:v'=@($decoder,$encoder); '-map'=@('0:0')
        '-pix_fmt'=@($outputFormat); '-f'=@($muxer)
    }
    $configurationOK=$null -ne $layout -and @($options -ceq '-noauto_conversion_filters').Count -eq 1
    foreach($key in $expectedOptions.Keys){
        $values=@(for($i=0;$i -lt $options.Count-1;$i++){if($options[$i] -ceq $key){$options[$i+1]}})
        if(($values -join '|') -cne ($expectedOptions[$key] -join '|')){$configurationOK=$false}
    }
    $devices=@([regex]::Matches($Log,'(?im)^\[D3D11VA @ [^\]]+\] Using device ([0-9a-f]{4}:[0-9a-f]{4})\b') |
        ForEach-Object {$_.Groups[1].Value.ToLowerInvariant()} | Sort-Object -Unique)
    $device=if(!$devices.Count -or !$Row.observedDevicePciIds.Count){'BLOCKED'}
        elseif($devices.Count -eq 1 -and $devices[0] -ieq $PciId -and $Row.observedDevicePciIds -is [array] -and
            $Row.observedDevicePciIds.Count -eq 1 -and $Row.observedDevicePciIds[0] -ieq $PciId){'PASS'}else{'FAIL'}
    $mapConfigs=@([regex]::Matches($Log,'(?m)^\[Parsed_hwmap_\d+ @ [^\]]+\] Configure hwmap ([^\r\n]+)') |
        ForEach-Object {$_.Groups[1].Value.Trim()})
    $modeLogs=@([regex]::Matches($Log,"(?m)^\[AVFilterGraph @ [^\]]+\] Setting 'mode' to value '([^']+)'\s*$") |
        ForEach-Object {$_.Groups[1].Value} | Sort-Object -Unique)
    $events=[regex]::Matches($Log,'(?m)^\[hwmap @ ([^\]]+)\] Filter (input|output): ([^,]+), (\d+x\d+) \((-?\d+)\)\.\r?$')
    $count=$Row.expectedFrames
    $framesOK=[object]::Equals($count,16) -and $Reference.frames.Count -eq $count -and $events.Count -eq 2*$count
    for($i=0;$framesOK -and $i -lt $count;$i++){
        $inputGroups=$events[2*$i].Groups
        $outputGroups=$events[2*$i+1].Groups
        $pts=$Reference.frames[$i].Split(',')[1]
        $framesOK=$inputGroups[1].Value -ceq $outputGroups[1].Value -and $inputGroups[2].Value -ceq 'input' -and
            $outputGroups[2].Value -ceq 'output' -and $inputGroups[3].Value -ceq 'qsv' -and $outputGroups[3].Value -ceq 'd3d11' -and
            $inputGroups[4].Value -ceq '384x64' -and $outputGroups[4].Value -ceq '384x64' -and
            $inputGroups[5].Value -ceq $pts -and $outputGroups[5].Value -ceq $pts
    }
    $inputLayouts=@([regex]::Matches($Log,'(?m)^\[graph [^\r\n\]]+ input from stream 0:0 @ [^\]]+\][^\r\n]*\bpixfmt:(\S+) tb:(\S+)') |
        ForEach-Object {$_.Groups[1].Value+' '+$_.Groups[2].Value} | Sort-Object -Unique)
    $clockMatches=$inputLayouts.Count -eq 1 -and $inputLayouts[0] -ceq ('qsv '+$Reference.timeBase)
    $strictMap=$configurationOK -and $mapConfigs.Count -eq 1 -and $mapConfigs[0] -ceq 'qsv -> d3d11.' -and
        $modeLogs.Count -eq 1 -and $modeLogs[0] -ceq 'read+direct' -and $clockMatches -and $framesOK
    $streamMap=$Log -cmatch ('(?m)^\s*Stream #0:0 -> #0:0 \('+[regex]::Escape($Codec)+' \('+[regex]::Escape($decoder)+'\) -> '+$encoder+' \(native\)\)')
    $memory=@([regex]::Matches($Log,('(?m)^\['+$decoder+' @ [^\]]+\]\s+Decoder:\s*([^\r\n]+)')) |
        ForEach-Object {$_.Groups[1].Value.Trim()} | Sort-Object -Unique)
    $complete=$streamMap -and [object]::Equals($Row.timedOut,$false) -and [object]::Equals($Row.logTruncated,$false) -and
        [object]::Equals($Row.mappingMatched,$true) -and $Row.graphInputFormats -is [array] -and $Row.graphInputFormats.Count -eq 1 -and $Row.graphInputFormats[0] -ceq 'qsv' -and
        $Row.qsvMemoryObservations -is [array] -and $Row.qsvMemoryObservations.Count -eq 1 -and $Row.qsvMemoryObservations[0] -ceq 'output is video memory surface' -and
        $memory.Count -eq 1 -and $memory[0] -ceq 'output is video memory surface' -and
        [object]::Equals($Row.decodedFrames,16) -and [object]::Equals($Row.outputFrames,16) -and [object]::Equals($Row.decoderErrors,0) -and
        [object]::Equals($Row.exitCode,0) -and $Log -cmatch '(?m)Input stream #0:0 \(video\): 16 packets read [^\r\n]+; 16 frames decoded; 0 decode errors' -and
        $Log -cmatch '(?m)Output stream #0:0 \(video\): 16 frames encoded; 16 packets muxed'
    # FFmpeg's debug stream listing includes an index and time base before the colon.
    $wrappedListings=@([regex]::Matches($Log,'(?m)^[ \t]*Stream #0:0(?:\([^\r\n)]*\))?(?:, \d+, \d+/\d+)?: Video: wrapped_avframe,([^\r\n]+)'))
    $sinkOK=$native -and [object]::Equals($Row.nativeSinkMatched,$true) -and $wrappedListings.Count -eq 1 -and
        $wrappedListings[0].Groups[1].Value -cmatch '^(?: \d+ reference frames?,)? d3d11(?:\(|,)'
    $pixels=if($native){'NOT_TESTED'}elseif($complete -and $strictMap -and [object]::Equals($Row.referenceClockMatched,$true) -and
        $Row.downloadLayout -ceq $layout -and [object]::Equals($Row.matchedOrderedRecords,16)){'PASS'}else{'FAIL'}
    $status=if(!$strictMap -or !$complete -or ($native -and !$sinkOK) -or $pixels -ceq 'FAIL'){'FAIL'}else{$device}
    [ordered]@{status=$status;devicePciStatus=$device;observedPci=$devices;directMapping=$strictMap;
        mappedFrameEvents=$events.Count;matchedDecodeAndDrain=$complete;wrappedD3D11Sink=$(if($native){$sinkOK}else{$null});
        orderedPixelAndTimeRecords=$pixels;validationDownloadRequested=!$native;physicalResourceIdentity=$null;
        actualAdapterLuid=$null;driverInternalTransfers=$null;presentation='NOT_TESTED';power='NOT_TESTED'}
}
