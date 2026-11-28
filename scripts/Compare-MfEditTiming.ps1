#requires -Version 5.1
param([Parameter(Mandatory)][string]$MatrixPath,[Parameter(Mandatory)][string]$BinDirectory,
      [Parameter(Mandatory)][string]$PrivateDirectory,[string]$Binary)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Phase0.Common.ps1')
. (Join-Path $PSScriptRoot 'MfEditTiming.Common.ps1')
function Read-ClockJson([string]$Path,[int]$Limit=4194304){
    $file=Get-Phase0LocalItem $Path
    if($file.Length -gt $Limit){throw 'Oversized clock evidence.'}
    return [IO.File]::ReadAllText($file.FullName)|ConvertFrom-Json
}
function Read-FrameClock([string]$Ignore){
    # -copyts retains the original track origin; ffmpeg's normal output start adjustment would hide the edit.
    $argsForFfmpeg=@('-v','error','-nostdin','-xerror','-copyts','-hwaccel','none','-threads','1','-c:v',$s.codec,
        '-protocol_whitelist','file','-ignore_editlist',$Ignore,'-f','mov','-i',$clip.FullName,'-map','0:v:0','-an','-sn','-dn',
        '-frames:v','17','-fps_mode','passthrough','-enc_time_base:v','demux','-pix_fmt',('+'+$s.pixelFormat),
        '-c:v','rawvideo','-threads:v','1','-f','framehash','-hash','sha256','-')
    $lines=(Invoke-Phase0Tool $tools['ffmpeg.exe'].Name $argsForFfmpeg 30000) -split '\r?\n'
    if($lines -cnotcontains '#tb 0: 1/30000' -or $lines -cnotcontains '#dimensions 0: 384x64' -or $lines -cnotcontains '#hash: SHA256'){throw 'Unexpected generated framehash header.'}
    $pts=@(); $hashes=@()
    foreach($line in $lines){
        if(!$line.Trim() -or $line.StartsWith('#')){continue}
        if($line -notmatch '^\s*0,\s*\d+,\s*(\d+),\s*1001,\s*\d+,\s*([0-9a-f]{64})\s*$'){throw 'Malformed generated framehash entry.'}
        $pts+=@([long]$Matches[1]); $hashes+=@($Matches[2])
    }
    if($pts.Count -ne 16 -or @($hashes|Sort-Object -Unique).Count -ne 16){throw 'Expected sixteen distinct decoded video frames.'}
    return [pscustomobject]@{pts=$pts;hashes=$hashes;arguments=$argsForFfmpeg}
}
$evidenceLocks=[Collections.Generic.List[IO.FileStream]]::new()
try{
$matrixFile=Get-Phase0LocalItem $MatrixPath
$evidenceLocks.Add($matrixFile.OpenRead())
$matrix=Read-ClockJson $matrixFile.FullName
$lockedMatrixHash=(Get-FileHash -LiteralPath $matrixFile.FullName).Hash
if($matrix.source -cne 'synthetic' -or $matrix.rows.Count -ne 5 -or $matrix.binarySha256 -notmatch '^[a-f0-9]{64}$'){throw 'Expected a five-fixture generated reader matrix.'}
if($Binary -and (Get-FileHash -LiteralPath (Get-Phase0LocalItem $Binary).FullName).Hash -ine $matrix.binarySha256){throw 'Native binary digest mismatch.'}
$evidence=Get-Phase0LocalItem $matrix.verifiedFixtures
$evidenceLocks.Add($evidence.OpenRead())
$fixtureDir=$evidence.Directory.Parent.FullName
$verified=Read-ClockJson $evidence.FullName
$manifest=Read-ClockJson (Join-Path $fixtureDir 'fixtures.json')
$specDir=Join-Path $PSScriptRoot '../tools/testmedia'
$spec=Read-ClockJson (Join-Path $specDir 'fixtures.json')
if($verified.status -cne 'PASS' -or $verified.samples.Count -ne 5 -or $manifest.source -cne 'synthetic' -or
   $manifest.specificationSha256 -ine (Get-FileHash -LiteralPath (Join-Path $specDir 'fixtures.json')).Hash -or
   $manifest.generatorSha256 -ine (Get-FileHash -LiteralPath (Join-Path $specDir 'New-Phase0Fixtures.ps1')).Hash -or
   $verified.verifierSha256 -ine (Get-FileHash -LiteralPath (Join-Path $specDir 'Test-Phase0Fixtures.ps1')).Hash){
    throw 'Missing canonical generated fixture verification.'
}
$tools=Open-Phase0Tools $BinDirectory
try{
    $ffHash=(Get-FileHash -LiteralPath $tools['ffmpeg.exe'].Name).Hash
    $fpHash=(Get-FileHash -LiteralPath $tools['ffprobe.exe'].Name).Hash
    if($matrix.ffmpegSha256 -ine $ffHash -or $verified.ffprobeSha256 -ine $fpHash){throw 'Matrix tool digests do not match the locked FFmpeg build.'}
    $rows=@(foreach($s in $spec.samples){
        $clip=Get-Phase0LocalItem (Join-Path $fixtureDir ($s.id+'.mp4'))
        if($clip.Length -gt 16MB){throw 'Oversized generated input.'}
        $handle=$clip.Open([IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
        try{
            $sha=(Get-FileHash -InputStream $handle).Hash
            $row=@($matrix.rows|Where-Object sampleId -ceq $s.id)
            $valid=@($verified.samples|Where-Object id -ceq $s.id)
            $entry=@($manifest.samples|Where-Object id -ceq $s.id)
            if($row.Count -ne 1 -or $valid.Count -ne 1 -or $entry.Count -ne 1 -or $valid[0].status -cne 'PASS' -or
               $valid[0].validatedFrames -ne 16 -or $entry[0].file -cne $clip.Name -or $valid[0].sha256 -ine $sha -or
               $entry[0].sha256 -ine $sha -or $row[0].sourceSha256 -ine $sha -or $row[0].codec -cne $s.codec -or
               $row[0].sourcePixelFormat -cne $s.pixelFormat){throw 'Generated source or matrix identity differs.'}
            $infoArgs=@('-v','error','-protocol_whitelist','file','-f','mov','-show_entries','stream=index,id,codec_name,codec_type,pix_fmt,time_base','-of','json','-i',$clip.FullName)
            $info=Invoke-Phase0Tool $tools['ffprobe.exe'].Name $infoArgs|ConvertFrom-Json
            $st=$info.streams[0]
            if($info.streams.Count -ne 1 -or $st.index -ne 0 -or $st.codec_type -cne 'video' -or $st.time_base -cne '1/30000' -or
               $st.codec_name -cne $s.codec -or $st.pix_fmt -cne $s.pixelFormat -or $st.id -notmatch '^0x[0-9a-f]{1,8}$'){throw 'Unexpected generated video track.'}
            try{$edit=Read-Mp4Edit ([IO.File]::ReadAllBytes($clip.FullName)) ([convert]::ToInt64($st.id,16))}
            catch{[ordered]@{id=$s.id;sha256=$sha;mappingStatus='BLOCKED';reason=$_.Exception.Message;attempts=@()};continue}
            $edited=Read-FrameClock '0'
            $track=Read-FrameClock '1'
            for($i=0;$i -lt 16;$i++){if($track.hashes[$i] -ine $edited.hashes[$i]){throw 'Edit settings changed the independently decoded frame sequence.'}}
            # Evaluate the box mapping on source timestamps even for formats rejected by Windows.
            $synthetic=@(foreach($v in $track.pts){[long][Math]::Round([decimal]$v*10000000/30000)})
            $map=(Measure-ReaderClock $synthetic $track.pts $edited.pts $edit 30000).mappingStatus
            $expectedFormats=switch($s.pixelFormat){'yuv422p10le'{@('Y210','Y216','P010','NV12')};'yuv420p10le'{@('P010','NV12')};'yuv420p'{@('NV12')}}
            $observedFormats=@($row[0].attempts | ForEach-Object {$_.format})
            if((@($expectedFormats|Sort-Object) -join ',') -cne (@($observedFormats|Sort-Object) -join ',')){throw 'Incomplete or unexpected set of native formats.'}
            $attempts=@(foreach($a in $row[0].attempts){
                $file=Get-Phase0LocalItem $a.receipt
                if($file.Name -ine 'report.json' -or $file.Directory.Parent.FullName -ine $matrixFile.DirectoryName){throw 'Receipt must belong to this matrix run.'}
                $evidenceLocks.Add($file.OpenRead())
                $receipt=Read-ClockJson $file.FullName
                Assert-MfTimingBinding $receipt $clip.FullName $sha $matrix.binarySha256 $a.format $s.codec
                $r=$receipt.result
                $ob=[ordered]@{format=$a.format;receipt=$file.FullName;receiptSha256=(Get-FileHash -LiteralPath $file.FullName).Hash;
                    nativeStage=$r.stage;frames=$r.decodedFrames;storedTiming=$a.verdict.timingStatus;originalTiming='NOT_TESTED';sourcePictures='NOT_TESTED';clock=$null;reason=$null}
                if($r.status -cne 'PASS' -or $r.decodedFrames -ne 16 -or $r.drained -isnot [bool] -or !$r.drained){
                    $ob.reason='Complete drained native output unavailable.'; $ob; continue
                }
                if($receipt.exitCode -ne 0 -or $r.frames.Count -ne 16 -or $r.frameHashes.Count -ne 16){throw 'Inconsistent native completion receipt.'}
                $reference=Get-Phase0LocalItem $row[0].reference
                if($reference.DirectoryName -ine $matrixFile.DirectoryName -or $reference.Name -cne ($s.id+'.framehash')){throw 'Wrong matrix source reference.'}
                $evidenceLocks.Add($reference.OpenRead())
                $checked=& (Join-Path $PSScriptRoot '../tests/acceptance/Compare-MfReaderOutput.ps1') -NativeReport $file.FullName -ClipPath $clip.FullName -SourceSha256 $sha -BinarySha256 $matrix.binarySha256 -SourcePixelFormat $s.pixelFormat -RequestedFormat $a.format -SampleId $s.id -Reference $reference.FullName -ReferenceSha256 $row[0].referenceSha256
                if($checked -is [string]){$checked=$checked|ConvertFrom-Json}
                if($checked.receiptStatus -cne 'PASS' -or $checked.decodeStatus -cne 'PASS'){throw 'Native output receipt did not pass independent decode verification.'}
                $ob.originalTiming=$checked.timingStatus
                $ob.storedTimingAgrees=$a.verdict.timingStatus -ceq $checked.timingStatus
                $same=$true
                for($i=0;$i -lt 16;$i++){
                    $f=$r.frames[$i]
                    if($f.sha256 -cne $r.frameHashes[$i] -or $f.pts100ns -ne $r.timestamps100ns[$i] -or
                       $f.sampleTime100ns -ne $r.timestamps100ns[$i]){throw 'Contradictory native frame identity or time.'}
                    if($f.sha256 -ine $track.hashes[$i]){$same=$false}
                }
                $ob.sourcePictures=if(!$same -or $checked.storageStatus -ceq 'FAIL' -or $checked.sourceFidelityStatus -ceq 'FAIL'){'FAIL'}
                    elseif($checked.storageStatus -ceq 'PASS' -and $checked.sourceFidelityStatus -ceq 'PASS'){'PASS'}else{'BLOCKED'}
                $ob.native100ns=$r.timestamps100ns
                $ob.clock=Measure-ReaderClock $r.timestamps100ns $track.pts $edited.pts $edit 30000
                $ob.scope=if($ob.sourcePictures -ceq 'PASS'){'timing of source-identical pictures'}else{'cadence only; original pictures unverified'}
                $ob
            })
            [ordered]@{id=$s.id;sha256=$sha;track=$st;edit=$edit;mappingStatus=$map;edited=$edited;unedited=$track;attempts=$attempts}
        }finally{$handle.Dispose()}
    })
    $dir=New-Phase0Run $PrivateDirectory 'mf-edit-clock'
    $path=Join-Path $dir 'clocks.json'
    Write-Phase0Json $path ([ordered]@{private=$true;source='synthetic';matrix=$matrixFile.FullName;matrixSha256=$lockedMatrixHash;
        binarySha256=$matrix.binarySha256;ffprobeSha256=$fpHash;ffmpegSha256=$ffHash;checkerSha256=(Get-FileHash $PSCommandPath).Hash;
        parserSha256=(Get-FileHash (Join-Path $PSScriptRoot 'MfEditTiming.Common.ps1')).Hash;unit='100 ns';toleranceTicks=1;rows=$rows})
    $path
}finally{foreach($t in $tools.Values){$t.Dispose()}}
}finally{foreach($handle in $evidenceLocks){$handle.Dispose()}}
