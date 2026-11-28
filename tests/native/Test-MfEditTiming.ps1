#requires -Version 5.1
param([string]$PrivateDirectory=[IO.Path]::GetTempPath(),[string]$MatrixPath,[string]$BinDirectory)
$ErrorActionPreference='Stop'
$repo=(Get-Item -LiteralPath (Join-Path $PSScriptRoot '../..')).FullName
. (Join-Path $repo 'scripts/Phase0.Common.ps1')
$common=Get-Phase0LocalItem (Join-Path $repo 'scripts/MfEditTiming.Common.ps1')
. $common.FullName
$root=New-Phase0Run $PrivateDirectory 'mf-edit-controls'

function Set-Be32([byte[]]$Dest,[int]$Index,[long]$Value){
    $Dest[$Index]=($Value -shr 24) -band 255
    $Dest[$Index+1]=($Value -shr 16) -band 255
    $Dest[$Index+2]=($Value -shr 8) -band 255
    $Dest[$Index+3]=$Value -band 255
}
function New-TestBox([string]$Type,[byte[]]$Payload){
    $b=[byte[]]::new(8+$Payload.Length)
    Set-Be32 $b 0 $b.Length
    [Text.Encoding]::ASCII.GetBytes($Type).CopyTo($b,4)
    $Payload.CopyTo($b,8)
    return ,$b
}
function New-TestMovie([hashtable]$Opts=@{}){
    $values=@{movieScale=30000;mediaScale=30000;editStart=2002;duration=16016;rate=1;fraction=0;handler='vide';version=0;entries=1;
        trackId=7;mvhdVersion=0;tkhdVersion=0;mdhdVersion=0;hdlrVersion=0}
    foreach($k in $Opts.Keys){$values[$k]=$Opts[$k]}
    # v0 mvhd, tkhd, mdhd and elst use big-endian MovieBox fields from ISO BMFF.
    $mh=[byte[]]::new(100);Set-Be32 $mh 12 $values.movieScale;Set-Be32 $mh 16 16016
    $th=[byte[]]::new(84);$th[3]=3;Set-Be32 $th 12 $values.trackId;Set-Be32 $th 20 16016
    $dh=[byte[]]::new(24);Set-Be32 $dh 12 $values.mediaScale;Set-Be32 $dh 16 18018
    $hd=[byte[]]::new(24);[Text.Encoding]::ASCII.GetBytes($values.handler).CopyTo($hd,8)
    $mh[0]=$values.mvhdVersion
    $th[0]=$values.tkhdVersion
    $dh[0]=$values.mdhdVersion
    $hd[0]=$values.hdlrVersion
    $el=[byte[]]::new(8+12*$values.entries);$el[0]=$values.version;Set-Be32 $el 4 $values.entries
    for($i=0;$i -lt $values.entries;$i++){
        $p=8+12*$i
        Set-Be32 $el $p $values.duration;Set-Be32 $el ($p+4) $values.editStart
        $el[$p+9]=$values.rate;$el[$p+11]=$values.fraction
    }
    $edit=New-TestBox 'elst' $el
    if($Opts.duplicateElst){$edit=[byte[]]($edit+$edit)}
    $mdhd=New-TestBox 'mdhd' $dh
    $hdlr=New-TestBox 'hdlr' $hd
    $tkhd=New-TestBox 'tkhd' $th
    $edts=New-TestBox 'edts' $edit
    if($Opts.mdhdOutsideMedia){
        $media=New-TestBox 'mdia' $hdlr
        $trak=New-TestBox 'trak' ([byte[]]($tkhd+$edts+$media+$mdhd))
    }elseif($Opts.reorderSiblings){
        $padding=New-TestBox 'free' ([byte[]](11,22,33))
        $media=New-TestBox 'mdia' ([byte[]]($hdlr+$padding+$mdhd))
        $trak=New-TestBox 'trak' ([byte[]]($tkhd+$media+$edts))
    }else{
        $media=New-TestBox 'mdia' ([byte[]]($mdhd+$hdlr))
        $trak=New-TestBox 'trak' ([byte[]]($tkhd+$edts+$media))
    }
    if($Opts.duplicateTrack){$trak=[byte[]]($trak+$trak)}
    return ,(New-TestBox 'moov' ([byte[]]((New-TestBox 'mvhd' $mh)+$trak)))
}
function New-Result([string]$Name,[bool]$Match,[string]$Detail){[pscustomobject]@{name=$Name;matched=$Match;detail=$Detail}}
function Test-Rejection([string]$Name,[scriptblock]$Attempt){
    try{$null=& $Attempt;New-Result $Name $false 'Unexpected success.'}
    catch{New-Result $Name $true $_.Exception.Message}
}
$bytes=New-TestMovie
$edit=Read-Mp4Edit $bytes 7
$results=@(New-Result 'one-standard-video-track-and-nonempty-edit' ($edit.trackId -eq 7 -and $edit.mediaStart -eq 2002 -and
    $edit.movieTimescale -eq 30000 -and $edit.mediaTimescale -eq 30000 -and $edit.duration -eq 16016 -and
    $edit.rateInteger -eq 1 -and $edit.rateFraction -eq 0) 'Independent v0 box construction.')
foreach($case in @(
    @{name='zero movie timescale';options=@{movieScale=0}},
    @{name='zero track timescale';options=@{mediaScale=0}},
    @{name='negative media start';options=@{editStart=-1}},
    @{name='zero duration';options=@{duration=0}},
    @{name='nonunit rate';options=@{rate=2}},
    @{name='fractional rate';options=@{fraction=1}},
    @{name='unsupported edit version';options=@{version=1}},
    @{name='empty edit list';options=@{entries=0}},
    @{name='multiple edits';options=@{entries=2}},
    @{name='duplicate list';options=@{duplicateElst=$true}},
    @{name='ambiguous selected track';options=@{duplicateTrack=$true}},
    @{name='selected track is audio';options=@{handler='soun'}}
)){
    $invalid=New-TestMovie $case.options
    $results+=Test-Rejection $case.name {Read-Mp4Edit $invalid 7}
}
$results+=Test-Rejection 'absent selected track' {Read-Mp4Edit $bytes 8}
foreach($n in 1,7,9,42,127,($bytes.Length-1)){
    $truncated=[byte[]]$bytes[0..($n-1)]
    $results+=Test-Rejection "truncated-$n" {Read-Mp4Edit $truncated 7}
}
foreach($size in 0,1,4,2147483647){
    $badSize=[byte[]]$bytes.Clone();Set-Be32 $badSize 8 $size
    $results+=Test-Rejection "invalid-child-size-$size" {Read-Mp4Edit $badSize 7}
}
$moviePts=@(for($i=0;$i -lt 16;$i++){[long]($i*1001)})
$trackPts=@($moviePts|ForEach-Object{[long]($_+2002)})
$native=@($trackPts|ForEach-Object{[long][math]::Round([decimal]$_*10000000/30000)})
$clock=Measure-ReaderClock $native $trackPts $moviePts $edit 30000
$results+=New-Result 'positive-media-start' ($clock.edited.status -ceq 'FAIL' -and $clock.raw.status -ceq 'PASS' -and
    $clock.corrected.status -ceq 'PASS' -and $clock.mappingStatus -ceq 'PASS' -and $clock.raw.matched -eq 16) 'Edited timestamps differ while all raw and corrected samples match.'
$differentScales=Read-Mp4Edit (New-TestMovie @{movieScale=1000;duration=534}) 7
$clock=Measure-ReaderClock $native $trackPts $moviePts $differentScales 30000
$results+=New-Result 'independent-movie-and-media-timescales' ($clock.raw.matched -eq 16 -and $clock.corrected.matched -eq 16 -and $clock.mappingStatus -ceq 'PASS') 'Edit duration in 1/1000 s units. Track start in 1/30000 s units.'
$tooShort=Read-Mp4Edit (New-TestMovie @{movieScale=1000;duration=500}) 7
$results+=Test-Rejection 'window-end-uses-movie-timescale' {Measure-ReaderClock $native $trackPts $moviePts $tooShort 30000}
$noEdit=Read-Mp4Edit (New-TestMovie @{editStart=0}) 7
$movieClock=@($moviePts|ForEach-Object{[long][math]::Round([decimal]$_*10000000/30000)})
$zero=Measure-ReaderClock $movieClock $moviePts $moviePts $noEdit 30000
$results+=New-Result 'zero-start' ($zero.edited.status -ceq 'PASS' -and $zero.raw.status -ceq 'PASS' -and $zero.corrected.status -ceq 'PASS') 'All clocks match.'
$badSource=$native.Clone();$badSource[8]+=2
$bad=Measure-ReaderClock $badSource $trackPts $moviePts $edit 30000
$results+=New-Result 'two-tick-individual-timestamp-error' ($bad.raw.status -ceq 'FAIL' -and $bad.raw.matched -eq 15 -and $bad.corrected.status -ceq 'FAIL') 'Single altered sample.'
$shifted=@($native|ForEach-Object{[long]($_+100)})
$bad=Measure-ReaderClock $shifted $trackPts $moviePts $edit 30000
$results+=New-Result 'unexplained-constant-shift' ($bad.raw.status -ceq 'FAIL' -and $bad.raw.matched -eq 0 -and $bad.corrected.status -ceq 'FAIL') 'Do not normalize to first frame.'
$badPts=$moviePts.Clone();$badPts[4]+=7
$bad=Measure-ReaderClock $native $trackPts $badPts $edit 30000
$results+=New-Result 'edit-does-not-explain-one-movie-timestamp' ($bad.mappingStatus -ceq 'FAIL' -and $bad.corrected.status -ceq 'FAIL') 'Movie timestamp altered independently of track timestamps.'
$results+=Test-Rejection 'mismatched-track-timescale' {Measure-ReaderClock $native $trackPts $moviePts $edit 15000}
$results+=Test-Rejection 'truncated-native-clock' {Measure-ReaderClock $native[0..14] $trackPts $moviePts $edit 30000}
$backward=$trackPts.Clone();$backward[7]=$backward[6]
$results+=Test-Rejection 'duplicate-reference-timestamp' {Measure-ReaderClock $native $backward $moviePts $edit 30000}
$past=$trackPts.Clone();$past[-1]=[long]($edit.mediaStart+$edit.duration+5)
$results+=Test-Rejection 'out-of-edit-range' {Measure-ReaderClock $native $past $moviePts $edit 30000}
$path=Join-Path $root 'generated.mp4'
$sourceHash='A'*64;$buildHash='B'*64
$envelope=@{arguments=@($path,'hevc','Y210','16');sourceSha256=$sourceHash;probeSha256=$buildHash}
try{Assert-MfTimingBinding $envelope $path $sourceHash $buildHash 'Y210' 'hevc';$results+=New-Result 'source-binding' $true 'Matched.'}
catch{$results+=New-Result 'source-binding' $false $_.Exception.Message}
$results+=Test-Rejection 'foreign-source' {Assert-MfTimingBinding $envelope $path ('F'*64) $buildHash 'Y210' 'hevc'}
$results+=Test-Rejection 'foreign-build' {Assert-MfTimingBinding $envelope $path $sourceHash ('D'*64) 'Y210' 'hevc'}
$results+=Test-Rejection 'foreign-format' {Assert-MfTimingBinding $envelope $path $sourceHash $buildHash 'NV12' 'hevc'}
$results+=Test-Rejection 'foreign-codec' {Assert-MfTimingBinding $envelope $path $sourceHash $buildHash 'Y210' 'h264'}
if($MatrixPath){
    if(!$BinDirectory){throw 'BinDirectory is required to run the full timestamp comparison.'}
    $matrixFile=Get-Phase0LocalItem $MatrixPath
    if($matrixFile.Length -gt 4MB){throw 'Oversized matrix.'}
    $copy=([IO.File]::ReadAllText($matrixFile.FullName)|ConvertFrom-Json)
    if($copy.source -cne 'synthetic' -or $copy.rows.Count -ne 5){throw 'Integration controls require a generated five-source matrix.'}
    $index=0
    foreach($row in $copy.rows){
        $ref=Get-Phase0LocalItem $row.reference
        if($ref.Length -gt 1MB -or $ref.DirectoryName -ine $matrixFile.DirectoryName -or $row.sampleId -notmatch '^[a-z0-9-]+$' -or
            $ref.Name -cne ($row.sampleId+'.framehash')){throw 'Unexpected generated reference.'}
        $dest=Join-Path $root $ref.Name
        [IO.File]::Copy($ref.FullName,$dest)
        $row.reference=$dest
        foreach($a in $row.attempts){
            $original=Get-Phase0LocalItem $a.receipt
            if($original.Length -gt 4MB -or $original.Directory.Parent.FullName -ine $matrixFile.DirectoryName){throw 'Unexpected generated receipt.'}
            $receipt=[IO.File]::ReadAllText($original.FullName)|ConvertFrom-Json
            if($row.sampleId -ceq 'avc420-long' -and $a.format -ceq 'NV12'){
                $receipt.result.frames[1].bytes=24000
                $a.verdict.timingStatus='PASS'
            }
            $dir=[IO.Directory]::CreateDirectory((Join-Path $root ("trial-"+$index++)))
            $a.receipt=Join-Path $dir.FullName 'report.json'
            Write-Phase0Json $a.receipt $receipt
        }
    }
    $mPath=Join-Path $root 'matrix.json'
    Write-Phase0Json $mPath $copy
    $verdict=& (Join-Path $repo 'scripts/Compare-MfEditTiming.ps1') -MatrixPath $mPath -BinDirectory $BinDirectory -PrivateDirectory $root
    $report=Get-Content -LiteralPath $verdict -Raw|ConvertFrom-Json
    $field=@($report.rows|Where-Object id -ceq 'avc420-long')[0].attempts[0]
    $results+=New-Result 'altered-storage-cannot-claim-source-identical-pictures' ($field.sourcePictures -ceq 'FAIL') 'Checked through the ordinary timing driver.'
    $results+=New-Result 'forged-passing-absolute-time-verdict-recomputed' ($field.storedTimingAgrees -eq $false -and
        $field.originalTiming -ceq 'FAIL' -and $field.storedTiming -ceq 'PASS') 'Checked through the ordinary timing driver.'
}
# Boundary fixtures use exact integer clocks, independent of decoder or platform rounding.
$selected=New-TestMovie @{trackId=23;movieScale=1000;mediaScale=2000;editStart=41;duration=16;reorderSiblings=$true}
$boundaryEdit=Read-Mp4Edit $selected 23
$expected=@{trackId=23;movieTimescale=1000;mediaTimescale=2000;mediaStart=41;duration=16;rateInteger=1;rateFraction=0}
$differences=@($expected.Keys | Where-Object {$boundaryEdit.$_ -ne $expected[$_]})
$results+=New-Result 'EP-01 selected track and reordered siblings' ($differences.Count -eq 0) ($boundaryEdit|ConvertTo-Json -Compress)
$results+=Test-Rejection 'EP-01 same bytes with wrong track' {Read-Mp4Edit $selected 7}

foreach($box in 'mvhd','tkhd','mdhd','hdlr'){
    $options=@{}
    $options[$box+'Version']=1
    $unsupported=New-TestMovie $options
    $results+=Test-Rejection "EP-02 unsupported ${box} version" {Read-Mp4Edit $unsupported 7}
}
$misplaced=New-TestMovie @{mdhdOutsideMedia=$true}
$results+=Test-Rejection 'EP-02 mdhd outside its media container' {Read-Mp4Edit $misplaced 7}

$editedPts=@(for($i=0;$i -lt 16;$i++){2*$i})
$rawPts=@($editedPts|ForEach-Object {41+$_})
$nativePts=@($rawPts|ForEach-Object {5000*$_})
foreach($delta in 0,1,-1,2,-2){
    $sampleTimes=$nativePts.Clone()
    $sampleTimes[8]+=$delta
    $comparison=Measure-ReaderClock $sampleTimes $rawPts $editedPts $boundaryEdit 2000
    $expectedMatches=if([Math]::Abs($delta) -le 1){16}else{15}
    $expectedStatus=if($expectedMatches -eq 16){'PASS'}else{'FAIL'}
    $ok=$comparison.raw.matched -eq $expectedMatches -and $comparison.raw.status -ceq $expectedStatus -and
        $comparison.corrected.matched -eq $expectedMatches -and $comparison.corrected.status -ceq $expectedStatus -and
        $comparison.edited.matched -eq 0 -and $comparison.edited.status -ceq 'FAIL' -and $comparison.mappingStatus -ceq 'PASS'
    $id=if($delta -eq 0){'EP-03'}else{'EP-04'}
    $detail="raw=$($comparison.raw.matched) corrected=$($comparison.corrected.matched) edited=$($comparison.edited.matched) mapping=$($comparison.mappingStatus)"
    $results+=New-Result "$id interior timestamp offset $delta ticks" $ok $detail
}
$endEdit=Read-Mp4Edit (New-TestMovie @{trackId=23;movieScale=1000;mediaScale=2000;editStart=41;duration=15}) 23
$results+=Test-Rejection 'EP-03 final timestamp exactly at edit end' {Measure-ReaderClock $nativePts $rawPts $editedPts $endEdit 2000}

$fail=@($results|Where-Object {!$_.matched})
$out=Join-Path $root 'controls.json'
Write-Phase0Json $out ([ordered]@{test='HW-002b-EDIT-TIMING';status=$(if($fail.Count){'FAIL'}else{'PASS'});
    source='Generated boxes, receipts and rational clocks';checkerSha256=(Get-FileHash $common.FullName).Hash;harnessSha256=(Get-FileHash $PSCommandPath).Hash;cases=$results})
$out
if($fail.Count){throw ('Unexpected edit/clock results: '+(($fail|ForEach-Object {"$($_.name) ($($_.detail))"}) -join ', '))}
