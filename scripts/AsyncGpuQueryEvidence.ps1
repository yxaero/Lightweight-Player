#requires -Version 5.1

# Offline observer for the experimental R3 query trace. None of this code runs on a render thread.
function Measure-AsyncGpuQueries([string[]]$Lines,[int]$CapacityLimit=8) {
    if($CapacityLimit -lt 1 -or $CapacityLimit -gt 64 -or $Lines.Count -gt 100000){throw 'Unbounded query trace.'}
    $states=@{}
    $issues=[Collections.Generic.List[string]]::new()
    function Number($fields,[string]$key) {
        if ($fields[$key] -notmatch '^(0|[1-9]\d{0,8})$') {throw "Invalid queue $key."}
        return [int]$fields[$key]
    }
    function Address($fields,[string]$key) {
        if ($fields[$key] -notmatch '^(?!0+$)[0-9a-f]{1,16}$') {throw "Invalid queue $key reference."}
        return $fields[$key].ToUpperInvariant()
    }
    function Pts($fields) {
        if ($fields.pts -notmatch '^-?\d+(\.\d{1,9})?$') {throw 'Invalid query PTS.'}
        return [decimal]::Parse($fields.pts,[Globalization.CultureInfo]::InvariantCulture)
    }
    foreach($line in $Lines){
        if ($line -notmatch '(?:^|\] )(R3 (?:start|enqueue|retire|gap|query_failed|teardown)|MPQ map)\s+(.*)$') {continue}
        $kind=$Matches[1];$fields=@{}
        foreach($m in [regex]::Matches($Matches[2].Trim(),'(?:^| )([A-Za-z_]+)=([^ ]+)')) {
            if($fields.ContainsKey($m.Groups[1].Value)){throw 'Duplicate asynchronous queue trace field.'}
            $fields.Add($m.Groups[1].Value,$m.Groups[2].Value)
        }
        try {
            if($kind -ceq 'MPQ map'){
                $serial=Number $fields i; $pts=Pts $fields
                $surface=Address $fields qsv; $pool=Address $fields framepool; $texture=Address $fields tex; $slice=Number $fields slice
                $candidates=@(foreach($g in $states.Values){foreach($work in $g.slots.Values){
                    if($work.serial -eq $serial -and $work.pts -eq $pts -and $work.surface -eq $surface -and
                        $work.pool -eq $pool -and $work.texture -eq $texture -and $work.slice -eq $slice){$work}
                }})
                if($candidates.Count -ne 1 -or $candidates[0].completed -or $fields.gpu_event -cne '1' -or
                    $fields.blit -cne '1' -or $fields.direct -cne 'READ|DIRECT'){throw 'Unmatched or duplicate GPU completion.'}
                $candidates[0].completed=$true
                continue
            }
            $generation=Number $fields generation
            if($kind -ceq 'R3 start'){
                $capacity=Number $fields capacity
                if($capacity -lt 1 -or $capacity -gt $CapacityLimit -or $states.ContainsKey($generation) -or
                    $states.Count -ge 256 -or (Number $fields owner_thread) -lt 1){throw 'Invalid query owner, generation or capacity.'}
                $states[$generation]=@{capacity=$capacity;slots=@{};issued=0;retired=0;steady=0;drain=0;peak=0;gaps=0;
                    abort=0;quarantine=0;queryErrors=0;closed=$false;terminal=$false;fullyReleased=$false}
                continue
            }
            if(!$states.ContainsKey($generation) -or $states[$generation].closed){throw 'Event outside its active generation.'}
            $g=$states[$generation]
            if($kind -ceq 'R3 enqueue'){
                $slot=Number $fields slot;$serial=Number $fields serial;$pts=Pts $fields
                $surface=Address $fields qsv;$pool=Address $fields pool;$tex=Address $fields tex;$slice=Number $fields slice
                if($g.terminal -or $slot -ge $g.capacity -or $g.slots.ContainsKey($slot) -or $serial -ne $g.issued+1 -or
                    (Number $fields pending) -ne $g.slots.Count+1){throw 'Overwritten slot, serial mismatch or invalid pending count.'}
                foreach($other in $g.slots.Values){
                    if(($other.pool -eq $pool -and $other.surface -eq $surface -or $other.texture -eq $tex -and $other.slice -eq $slice) -and
                        $other.pts -ne $pts){throw 'Live decoder surface or texture slice was reused for a different PTS.'}
                }
                $g.slots[$slot]=@{serial=$serial;pts=$pts;surface=$surface;pool=$pool;texture=$tex;slice=$slice;completed=$false}
                $g.issued++;$g.peak=[math]::Max($g.peak,$g.slots.Count)
            } elseif($kind -ceq 'R3 retire'){
                $slot=Number $fields slot;$serial=Number $fields serial;$pts=Pts $fields
                $work=$g.slots[$slot]
                if(!$work -or !$work.completed -or $work.serial -ne $serial -or $serial -ne $g.retired+1 -or $work.pts -ne $pts -or
                    (Number $fields pending) -ne $g.slots.Count-1 -or $fields.phase -cnotin 'steady','drain' -or
                    ($g.terminal -and $fields.phase -cne 'drain')){throw 'Invalid retirement or missing resource-bound GPU completion.'}
                if($fields.phase -ceq 'drain'){$g.terminal=$true;$g.drain++}else{$g.steady++}
                $g.slots.Remove($slot);$g.retired++
            } elseif($kind -ceq 'R3 gap'){
                if($fields.reason -cne 'capacity' -or (Number $fields pending) -ne $g.capacity -or
                    $g.slots.Count -ne $g.capacity){throw 'Unexplained pressure gap.'}
                $null=Pts $fields
                $g.gaps++
            } elseif($kind -ceq 'R3 query_failed'){
                $serial=Number $fields serial
                if(!($g.slots.Values|Where-Object {$_.serial -eq $serial})){throw 'Query error references no live submission.'}
                $g.queryErrors++
            } else {
                foreach($k in 'capacity','issued','retired','steady','drain','peak'){
                    if((Number $fields $k) -ne $g[$k]){throw "Teardown disagrees with observed $k."}
                }
                if((Number $fields overflow) -ne $g.gaps -or (Number $fields pending) -ne $g.slots.Count){throw 'Teardown loses pending work or pressure gaps.'}
                $g.abort=Number $fields aborted;$g.quarantine=Number $fields quarantine
                if($g.abort -ne $g.slots.Count -or $g.quarantine -ne $g.abort -or
                    (Number $fields terminal_flushes) -gt 1 -or $fields.complete -cnotin '0','1' -or
                    ($fields.complete -ceq '1' -and ($g.abort -or $g.queryErrors -or $fields.owner_thread -cne '1'))){throw 'Unsupported terminal release or completion claim.'}
                $g.closed=$true;$g.fullyReleased=$fields.complete -ceq '1'
            }
        } catch {
            $issues.Add($_.Exception.Message)
            break
        }
    }
    $groups=@(foreach($id in @($states.Keys|Sort-Object)){
        $s=$states[$id]
        [pscustomobject]@{generation=$id;capacity=$s.capacity;issued=$s.issued;retired=$s.retired;steady=$s.steady;drain=$s.drain;
            peak=$s.peak;overflow=$s.gaps;pending=$s.slots.Count;aborted=$s.abort;quarantine=$s.quarantine;queryErrors=$s.queryErrors;
            teardownRecorded=$s.closed;allResourcesReleased=$s.fullyReleased}
    })
    $accounting=if($issues.Count){'FAIL'}elseif(!$groups.Count -or @($groups|Where-Object {!$_.teardownRecorded}).Count){'BLOCKED'}else{'PASS'}
    $full=if($accounting -cne 'PASS'){$accounting}
        elseif(@($groups|Where-Object {$_.queryErrors}).Count){'FAIL'}
        elseif(@($groups|Where-Object {$_.issued -eq 0 -or $_.overflow -or $_.pending -or !$_.allResourcesReleased}).Count){'BLOCKED'}
        else{'PASS'}
    [pscustomobject]@{accounting=$accounting;allEnqueuedAndRequestedWorkCompleted=$full;generations=$groups;errors=$issues.ToArray()}
}
