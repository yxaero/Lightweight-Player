#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$FixtureDirectory,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$Binary,
    [Parameter(Mandatory)][ValidatePattern('^[a-fA-F0-9]{64}$')][string]$BinarySha256,
    [Parameter(Mandatory)][string]$EnvironmentRecord,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Phase0.Common.ps1')
$fixtureDir=(Get-Phase0LocalItem $FixtureDirectory -Directory).FullName
$specDir=Join-Path $PSScriptRoot '../tools/testmedia'
$spec=[IO.File]::ReadAllText((Join-Path $specDir 'fixtures.json'))|ConvertFrom-Json
$manifestFile=Get-Phase0LocalItem (Join-Path $fixtureDir 'fixtures.json')
if($manifestFile.Length -gt 1MB){throw 'Fixture manifest exceeds the diagnostic limit.'}
$runDir=New-Phase0Run $PrivateDirectory 'mf-reader'
$checker=Join-Path $PSScriptRoot '../tests/acceptance/Compare-MfReaderOutput.ps1'
$runArgs=@{Binary=$Binary;BinarySha256=$BinarySha256;EnvironmentRecord=$EnvironmentRecord;PrivateDirectory=$runDir}
$tools=Open-Phase0Tools $BinDirectory
$locks=[Collections.Generic.List[IO.FileStream]]::new()
try{
    $locks.Add($manifestFile.OpenRead())
    $manifest=[IO.File]::ReadAllText($manifestFile.FullName)|ConvertFrom-Json
    if($manifest.generatorSha256 -ine (Get-FileHash -LiteralPath (Join-Path $specDir 'New-Phase0Fixtures.ps1')).Hash){
        throw 'Generated fixture manifest does not identify the current generator.'
    }
    foreach($s in $spec.samples){
        $file=Get-Phase0LocalItem (Join-Path $fixtureDir ($s.id+'.mp4'))
        if($file.Length -gt 16MB){throw 'Generated control exceeds sixteen MiB.'}
        $locks.Add($file.OpenRead())
    }
    $fixtureEvidence=& (Join-Path $specDir 'Test-Phase0Fixtures.ps1') -BinDirectory $BinDirectory -FixtureDirectory $fixtureDir
    $verified=[IO.File]::ReadAllText($fixtureEvidence)|ConvertFrom-Json
    if($verified.status -cne 'PASS'){throw 'Generated marker and source preflight did not pass.'}
    $rows=@(foreach($s in $spec.samples){
        $id=$s.id
        $clip=Join-Path $fixtureDir ($id+'.mp4')
        $pinned=@($verified.samples | Where-Object id -ceq $id)
        if($pinned.Count -ne 1 -or $pinned[0].status -cne 'PASS' -or $pinned[0].validatedFrames -ne $spec.frames){
            throw "Missing generated reference evidence for $id."
        }
        $digest=$pinned[0].sha256
        $reference=Join-Path $runDir ($id+'.framehash')
        $referenceArgs=@('-nostdin','-v','error','-xerror','-hwaccel','none','-threads','1','-c:v',$s.codec,
            '-protocol_whitelist','file','-f','mov','-i',$clip,'-map','0:v:0','-an','-sn','-dn',
            '-frames:v','17','-fps_mode','passthrough','-enc_time_base:v','demux','-pix_fmt',('+'+$s.pixelFormat),
            '-c:v','rawvideo','-threads:v','1','-f','framehash','-hash','sha256',$reference)
        [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name $referenceArgs)
        $referenceDigest=(Get-FileHash -LiteralPath $reference).Hash
        $sourceFormats=switch($s.pixelFormat){'yuv420p'{'NV12'} 'yuv420p10le'{'P010'} 'yuv422p10le'{'Y210';'Y216'} default{throw 'Unexpected generated input format.'}}
        $formats=@($sourceFormats)
        if($s.pixelFormat -eq 'yuv422p10le'){$formats+='P010'}
        if($s.pixelFormat -ne 'yuv420p'){$formats+='NV12'}
        $attempts=@(foreach($format in $formats){
            $receipt=$null
            try{
                $receipt=& (Join-Path $PSScriptRoot 'Invoke-NativeProbe.ps1') @runArgs -SourceSha256 $digest -ProbeArguments @($clip,$s.codec,$format,'16')
                $checkArgs=@{NativeReport=$receipt;ClipPath=$clip;Reference=$reference;ReferenceSha256=$referenceDigest;SampleId=$id;SourceSha256=$digest;
                    SourcePixelFormat=$s.pixelFormat;RequestedFormat=$format;BinarySha256=$BinarySha256}
                $verdict=& $checker @checkArgs
                if($verdict -is [string]){$verdict=$verdict|ConvertFrom-Json}
                if(!$verdict -or !$verdict.PSObject.Properties['decodeStatus']){throw 'Independent decoder checker returned no decode verdict.'}
                [ordered]@{format=$format;sourceMatching=$format -in $sourceFormats;receipt=$receipt;verdict=$verdict}
            }catch{
                [ordered]@{format=$format;sourceMatching=$format -in $sourceFormats;receipt=$receipt;
                    verdict=[ordered]@{status='BLOCKED';decodeStatus='BLOCKED';sourceFidelityStatus='BLOCKED';reason=$_.Exception.Message}}
            }
        })
        [ordered]@{sampleId=$id;codec=$s.codec;sourcePixelFormat=$s.pixelFormat;sourceSha256=$digest;
            reference=$reference;referenceSha256=$referenceDigest;referenceArguments=$referenceArgs;attempts=$attempts}
    })
    $out=Join-Path $runDir 'matrix.json'
    Write-Phase0Json $out ([ordered]@{schemaVersion=1;private=$true;source='synthetic';environmentRecord=$EnvironmentRecord;
        binarySha256=$BinarySha256;ffmpegSha256=(Get-FileHash -LiteralPath $tools['ffmpeg.exe'].Name).Hash;
        checkerSha256=(Get-FileHash -LiteralPath $checker).Hash;verifiedFixtures=$fixtureEvidence;rows=$rows;
        renderStatus='NOT_TESTED';powerStatus='NOT_TESTED';hardwareAcceleration=$null})
    $out
}finally{
    foreach($lock in $locks){$lock.Dispose()}
    foreach($tool in $tools.Values){$tool.Dispose()}
}
