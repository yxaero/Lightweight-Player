# Read only the single-video-track, version-zero MP4 layout used by the generated controls.
function Read-Mp4Edit([byte[]]$Bytes,[long]$TrackId){
    if(!$Bytes -or $Bytes.Length -gt 16MB){throw 'Missing or oversized MP4.'}
    function Read-BE32([int]$p){
        return [long]$Bytes[$p]*16777216 + [long]$Bytes[$p+1]*65536 + [long]$Bytes[$p+2]*256 + $Bytes[$p+3]
    }
    function Get-ChildBox([int]$Start,[int]$End,[string]$Type){
        $p=$Start; $match=$null; $count=0
        while($p -lt $End){
            if(++$count -gt 512 -or $End-$p -lt 8){throw 'Invalid MP4 box list.'}
            $length=Read-BE32 $p
            if($length -lt 8 -or $length -gt $End-$p){throw 'Unsupported MP4 box size or extent.'}
            if([Text.Encoding]::ASCII.GetString($Bytes,$p+4,4) -ceq $Type){
                if($null -ne $match){throw "Ambiguous MP4 $Type boxes."}
                $match=@($p+8; $p+$length)
            }
            $p+=$length
        }
        if(!$match){throw "Missing MP4 $Type box."}
        return $match
    }
    function Check-FullBox($Box,[int]$Size,[bool]$Exact=$true){
        $length=$Box[1]-$Box[0]
        if($length -lt $Size -or ($Exact -and $length -ne $Size) -or $Bytes[$Box[0]] -ne 0){throw 'Unsupported full-box version or length.'}
    }
    $moov=Get-ChildBox 0 $Bytes.Length 'moov'
    $mvhd=Get-ChildBox $moov[0] $moov[1] 'mvhd'
    $trak=Get-ChildBox $moov[0] $moov[1] 'trak'
    $tkhd=Get-ChildBox $trak[0] $trak[1] 'tkhd'
    $mdia=Get-ChildBox $trak[0] $trak[1] 'mdia'
    $mdhd=Get-ChildBox $mdia[0] $mdia[1] 'mdhd'
    $hdlr=Get-ChildBox $mdia[0] $mdia[1] 'hdlr'
    $edts=Get-ChildBox $trak[0] $trak[1] 'edts'
    $elst=Get-ChildBox $edts[0] $edts[1] 'elst'
    Check-FullBox $mvhd 100; Check-FullBox $tkhd 84; Check-FullBox $mdhd 24
    Check-FullBox $hdlr 24 $false; Check-FullBox $elst 20
    $p=$elst[0]; $track=Read-BE32 ($tkhd[0]+12)
    $movieRate=Read-BE32 ($mvhd[0]+12); $mediaRate=Read-BE32 ($mdhd[0]+12)
    $duration=Read-BE32 ($p+8); $start=Read-BE32 ($p+12)
    if($TrackId -le 0 -or $track -ne $TrackId -or [Text.Encoding]::ASCII.GetString($Bytes,$hdlr[0]+8,4) -cne 'vide' -or
       !$movieRate -or !$mediaRate -or !$duration -or $start -gt [int]::MaxValue -or
       (Read-BE32 $p) -ne 0 -or (Read-BE32 ($p+4)) -ne 1 -or (Read-BE32 ($p+16)) -ne 65536){
        throw 'Unsupported track, clock, edit entry, duration or playback rate.'
    }
    return [pscustomobject]@{trackId=$track;movieTimescale=$movieRate;mediaTimescale=$mediaRate;mediaStart=$start;
        duration=$duration;rateInteger=1;rateFraction=0}
}
function Measure-ReaderClock($Native,$TrackPts,$MoviePts,$Edit,[long]$DemuxTimescale){
    if($DemuxTimescale -le 0 -or $Edit.mediaTimescale -ne $DemuxTimescale -or $Edit.movieTimescale -le 0 -or
       $Edit.duration -le 0 -or $Edit.mediaStart -lt 0 -or $Edit.rateInteger -ne 1 -or $Edit.rateFraction -ne 0){throw 'Inconsistent MP4 clock or edit.'}
    foreach($values in @($Native,$TrackPts,$MoviePts)){
        if($values -isnot [array] -or $values.Count -ne 16){throw 'Expected exactly sixteen ordered timestamps.'}
        for($i=0;$i -lt 16;$i++){
            $v=$values[$i]
            if(($v -isnot [int] -and $v -isnot [long]) -or $v -lt 0 -or $v -gt 1000000000 -or
               ($i -gt 0 -and $v -le $values[$i-1])){throw 'Unsupported timestamp range, order or type.'}
        }
    }
    $result=[ordered]@{}
    foreach($key in 'edited','raw','corrected'){
        $result[$key]=[ordered]@{status='FAIL';matched=0;maxAbsNumerator=0;denominator=$DemuxTimescale;deltaNumerators=@()}
    }
    $result.mappingStatus='PASS'
    for($i=0;$i -lt 16;$i++){
        $movieTick=[decimal]$TrackPts[$i]-$Edit.mediaStart
        if($movieTick -lt 0 -or $movieTick*$Edit.movieTimescale -ge [decimal]$Edit.duration*$DemuxTimescale){throw 'Sample start lies outside the single edit.'}
        if($movieTick -ne $MoviePts[$i]){$result.mappingStatus='FAIL'}
        $nativeScaled=[decimal]$Native[$i]*$DemuxTimescale
        $edited=$nativeScaled-[decimal]$MoviePts[$i]*10000000
        $deltas=@{edited=$edited;raw=$nativeScaled-[decimal]$TrackPts[$i]*10000000;corrected=$edited-[decimal]$Edit.mediaStart*10000000}
        foreach($key in $deltas.Keys){
            $v=$deltas[$key]; $out=$result[$key]
            $out.deltaNumerators+=@($v)
            $out.maxAbsNumerator=[Math]::Max([decimal]$out.maxAbsNumerator,[Math]::Abs($v))
            if([Math]::Abs($v) -le $DemuxTimescale){$out.matched++}
        }
    }
    foreach($key in 'edited','raw','corrected'){if($result[$key].matched -eq 16){$result[$key].status='PASS'}}
    return [pscustomobject]$result
}
function Assert-MfTimingBinding($Receipt,[string]$SourcePath,[string]$SourceHash,[string]$BuildHash,[string]$Format,[string]$Codec){
    if($SourceHash -notmatch '^[a-f0-9]{64}$' -or $BuildHash -notmatch '^[a-f0-9]{64}$' -or
       $Receipt.sourceSha256 -isnot [string] -or $Receipt.sourceSha256 -ine $SourceHash -or
       $Receipt.probeSha256 -isnot [string] -or $Receipt.probeSha256 -ine $BuildHash -or
       $Receipt.arguments -isnot [array] -or $Receipt.arguments.Count -ne 4){throw 'Unbound source or native receipt.'}
    $expected=@($SourcePath,$Codec,$Format,'16')
    for($i=0;$i -lt 4;$i++){
        if($Receipt.arguments[$i] -isnot [string] -or $Receipt.arguments[$i] -cne $expected[$i]){throw 'Wrong native source, format or count.'}
    }
}
