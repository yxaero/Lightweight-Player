#requires -Version 5.1

function Read-IntervalNumber($Value) {
    if ($null -eq $Value -or $Value -is [bool] -or
        ($Value -isnot [double] -and $Value -isnot [decimal] -and $Value -isnot [int] -and
         $Value -isnot [long] -and $Value -isnot [string])) { throw 'Missing or invalid generated timeline value.' }
    $number=0D
    $text=[Convert]::ToString($Value,[Globalization.CultureInfo]::InvariantCulture)
    if (![decimal]::TryParse($text,[Globalization.NumberStyles]::Float,[Globalization.CultureInfo]::InvariantCulture,[ref]$number)) {
        throw 'Invalid generated timeline value.'
    }
    $number
}
function Read-IntervalUs($Value) {
    if (($Value -isnot [long] -and $Value -isnot [int]) -or $Value -lt 0) {throw 'Expected nonnegative monotonic microseconds.'}
    [long]$Value
}

function Measure-GeneratedInterval($Trace,[long[]]$ReferenceTicks,[long]$TimeNum,[long]$TimeDen) {
    if ($Trace.source -cne 'synthetic' -or $TimeNum -lt 1 -or $TimeDen -lt 1 -or !$ReferenceTicks.Count -or
        $ReferenceTicks.Count -gt 20000 -or @($Trace.maps).Count -gt 5000 -or
        @($Trace.presents).Count -gt 10000 -or @($Trace.samples).Count -gt 5000) {throw 'Unexpected or oversized generated interval.'}
    foreach($name in 'maps','presents','samples') {if ($Trace.$name -isnot [array]) {throw "Missing generated $name array."}}
    $origin=Read-IntervalUs $Trace.observerStartUs
    $end=Read-IntervalUs $Trace.observerEndUs
    if ($end -lt $origin) {throw 'End time precedes the observer origin.'}
    $sourceIndices=[Collections.Generic.Dictionary[long,int]]::new()
    for($i=0;$i -lt $ReferenceTicks.Count;$i++) {
        if ($i -gt 0 -and $ReferenceTicks[$i] -le $ReferenceTicks[$i-1]) {throw 'Reference presentation timeline is not unique and ascending.'}
        $sourceIndices.Add($ReferenceTicks[$i],$i)
    }
    $mapPts=[Collections.Generic.HashSet[decimal]]::new()
    $presentPts=[Collections.Generic.HashSet[decimal]]::new()
    $presentIndices=[Collections.Generic.HashSet[int]]::new()
    $decoderMismatches=0; $mapBackwardsOrDuplicate=0; $previous=$null; $firstMapWall=$null; $lastMapWall=$null; $clockErrors=0
    foreach($m in $Trace.maps) {
        $pts=Read-IntervalNumber $m.pts
        if ($null -ne $previous -and $pts -le $previous) {$mapBackwardsOrDuplicate++}
        $previous=$pts
        [void]$mapPts.Add($pts)
        if ($null -ne $m.wallUs){
            $wall=Read-IntervalUs $m.wallUs
            if ($wall -lt $origin -or $wall -gt $end -or ($null -ne $lastMapWall -and $wall -lt $lastMapWall)) {$clockErrors++}
            if ($null -eq $firstMapWall) {$firstMapWall=$wall}
            $lastMapWall=$wall
        }
        if ($m.decoderPts -isnot [long] -and $m.decoderPts -isnot [int]) {$decoderMismatches++;continue}
        $tick=[long]$m.decoderPts
        if (!($sourceIndices.ContainsKey($tick)) -or ![object]::Equals($m.sameSurface,$true) -or
            [math]::Abs($pts-[decimal]$tick*$TimeNum/$TimeDen)*90000 -gt 1) {$decoderMismatches++}
    }
    $unmapped=0; $offReference=0; $backwards=0; $negative=0; $presented=0; $repeats=0
    $firstPts=$null; $lastPts=$null; $firstWall=$null; $lastWall=$null; $maxWallGap=0L
    foreach($p in $Trace.presents) {
        $pts=Read-IntervalNumber $p.pts
        if ($pts -lt 0) {$negative++;continue} # The original observer discards these notifications.
        $wall=Read-IntervalUs $p.wallUs
        if ($wall -lt $origin -or $wall -gt $end -or ($null -ne $lastWall -and $wall -lt $lastWall)) {$clockErrors++}
        if ($null -eq $firstPts) {$firstPts=$pts;$firstWall=$wall}
        if ($null -ne $lastPts -and $pts -lt $lastPts) {$backwards++}
        if ($null -ne $lastWall) {$maxWallGap=[math]::Max($maxWallGap,$wall-$lastWall)}
        if (!$presentPts.Add($pts)) {$repeats++}
        if (!$mapPts.Contains($pts)) {$unmapped++}
        $tick=[long][decimal]::Round($pts*$TimeDen/$TimeNum,0,[MidpointRounding]::AwayFromZero)
        if (!$sourceIndices.ContainsKey($tick) -or [math]::Abs($pts-[decimal]$tick*$TimeNum/$TimeDen)*90000 -gt 1) {$offReference++}
        else {[void]$presentIndices.Add($sourceIndices[$tick])}
        $lastPts=$pts;$lastWall=$wall;$presented++
    }
    $validSamples=0;$mixedSamples=0;$sampleBackwards=0;$firstSample=$null;$lastSample=$null;$sampleWall=$null;$firstSampleWall=$null
    foreach($s in $Trace.samples) {
        if ($s.strict -isnot [bool] -or $s.vo -isnot [bool]) {throw 'Clock samples require actual boolean route and VO flags.'}
        if (!$s.strict -or !$s.vo) {$mixedSamples++;continue}
        $pts=Read-IntervalNumber $s.pts
        $wall=Read-IntervalUs $s.wallUs
        if ($wall -lt $origin -or $wall -gt $end -or ($null -ne $sampleWall -and $wall -lt $sampleWall)) {$clockErrors++}
        if ($null -eq $firstSample){$firstSample=$pts;$firstSampleWall=$wall}
        if ($null -ne $lastSample -and $pts -lt $lastSample){$sampleBackwards++}
        $lastSample=$pts;$sampleWall=$wall;$validSamples++
    }
    $sourceSpan=if($presented){$lastPts-$firstPts}else{0D}
    $sampleSpan=if($validSamples){$lastSample-$firstSample}else{0D}
    $wallSpan=if($presented){[decimal]($lastWall-$firstWall)/1000000}else{$null}
    $correlated=$presented -ge 2 -and $unmapped -eq 0
    $conflict=$backwards -gt 0 -or $mapBackwardsOrDuplicate -gt 0 -or $sampleBackwards -gt 0
    # PI-02 combines precisely these conditions. Its other resource/routing checks are reported separately.
    $original=$correlated -and $sourceSpan -ge 11.80D -and $validSamples -ge 2 -and $sampleSpan -ge 11.55D -and !$conflict
    $gaps=$null
    if($presentIndices.Count){
        $range=$presentIndices|Measure-Object -Minimum -Maximum
        $gaps=[long]$range.Maximum-[long]$range.Minimum+1-$presentIndices.Count
    }
    $startup=if($null -ne $firstWall -and $null -ne $firstMapWall){[decimal]([math]::Max($firstMapWall,$firstWall)-$origin)/1000000}else{$null}
    $wallDuration=[decimal]($end-$origin)/1000000
    [pscustomobject]@{
        originalIntervalProgress=$original; presentedPtsAllMapped=$correlated; submittedSpanThresholdMet=($sourceSpan -ge 11.80D)
        playbackSampleCountMet=($validSamples -ge 2); playbackSpanThresholdMet=($sampleSpan -ge 11.55D); originalClockConflict=$conflict
        mapped=$Trace.maps.Count; decoderMapReferenceMismatches=$decoderMismatches; submitted=$presented; nonnegativeUniquePts=$presentPts.Count
        distinctSourcePictures=$presentIndices.Count; repeatedSubmissions=$repeats; missingInteriorSourcePictures=$gaps; offReferencePresents=$offReference
        missingMapForPresents=$unmapped; backwardsSubmitted=$backwards; backwardsOrRepeatedMap=$mapBackwardsOrDuplicate
        validPlaybackSamples=$validSamples; wrongModeOrVoSamples=$mixedSamples; backwardsPlaybackSamples=$sampleBackwards; negativeNotificationsIgnored=$negative
        submittedSourceSeconds=$sourceSpan; sampledSourceSeconds=$sampleSpan; submittedWallSeconds=$wallSpan; observerWallSeconds=$wallDuration
        firstSubmittedPts=$firstPts; lastSubmittedPts=$lastPts; firstPlaybackSamplePts=$firstSample; lastPlaybackSamplePts=$lastSample
        firstMapWallUs=$firstMapWall; lastMapWallUs=$lastMapWall; firstSubmitWallUs=$firstWall; lastSubmitWallUs=$lastWall
        firstPlaybackSampleWallUs=$firstSampleWall; lastPlaybackSampleWallUs=$sampleWall
        startupWithinEightSeconds=$(if($null -ne $startup -and $startup -ge 0){$startup -le 8}else{$null}); observerWithinTwentyThreeSeconds=($wallDuration -le 23)
        submittedWallMinusSourceSeconds=$(if($null -ne $wallSpan){$wallSpan-$sourceSpan}else{$null}); maxPresentWallGapUs=$maxWallGap
        wallClockErrors=$clockErrors; startupToFirstMapAndSubmitSeconds=$startup; originalStartupBoundSeconds=8; originalObservationSeconds=12; originalOverallBoundSeconds=23
    }
}
