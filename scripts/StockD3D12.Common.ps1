# A hardware-frame null sink and a validation download are separate observations.
function Measure-StockD3D12Row($Row,[string]$ExpectedPciId) {
    $native=$Row.requested -ceq 'd3d12-native'
    if(!$native -and $Row.requested -cne 'd3d12-download'){throw 'Expected a D3D12VA comparison row.'}
    $ids=@($Row.observedDevicePciIds | Where-Object {$_} | Sort-Object -Unique)
    $device=if(!$ids.Count){'BLOCKED'}elseif($ids.Count -eq 1 -and $ids[0] -ieq $ExpectedPciId){'PASS'}else{'FAIL'}
    $formats=@($Row.graphInputFormats)
    $countsValid=$true
    foreach($field in 'exitCode','expectedFrames','decodedFrames','outputFrames','decoderErrors'){
        $value=$Row.$field
        if($value -isnot [int] -and $value -isnot [long]){$countsValid=$false}
    }
    $progress=$countsValid -and $Row.exitCode -eq 0 -and [object]::Equals($Row.timedOut,$false) -and
        [object]::Equals($Row.logTruncated,$false) -and [object]::Equals($Row.mappingMatched,$true) -and
        $Row.graphInputFormats -is [array] -and $formats.Count -eq 1 -and $formats[0] -ceq 'd3d12' -and $Row.expectedFrames -gt 0 -and
        $Row.decodedFrames -eq $Row.expectedFrames -and $Row.outputFrames -eq $Row.expectedFrames -and
        $Row.decoderErrors -eq 0 -and (!$native -or [object]::Equals($Row.nativeSinkMatched,$true))
    $pixels=if($native){'NOT_TESTED'}
            elseif($progress -and [object]::Equals($Row.referenceClockMatched,$true) -and
                ($Row.matchedOrderedRecords -is [int] -or $Row.matchedOrderedRecords -is [long]) -and
                $Row.matchedOrderedRecords -eq $Row.expectedFrames){'PASS'}
            else{'FAIL'}
    $status=if(!$progress -or $pixels -ceq 'FAIL' -or $device -ceq 'FAIL'){'FAIL'}else{$device}
    [ordered]@{status=$status;progression=$(if($progress){'PASS'}else{'FAIL'});pciAttribution=$device;
        orderedPixelAndTimeRecords=$pixels;actualAdapterLuid=$null;driverInternalTransfers=$null;
        operation=$(if($native){'Native hardware-frame null sink'}else{'Intentional validation readback'})}
}
