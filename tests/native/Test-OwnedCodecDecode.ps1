#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$CandidateBin,
    [Parameter(Mandatory)][string]$StockReferenceReceipt,
    [Parameter(Mandatory)][string]$ClipPath,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')

function Read-FrameRecords([string]$Path){
    $file=Get-Phase0LocalItem $Path
    if($file.Length -gt 64KB){throw 'Oversized generated reference.'}
    $frames=[Collections.Generic.List[string]]::new()
    $base=$null
    $algorithm=$null
    foreach($line in [IO.File]::ReadAllLines($file.FullName)){
        if($line -match '^#tb 0:\s*(\d+/[1-9]\d*)$'){$base=$Matches[1];continue}
        if($line -match '^#hash:\s*(\S+)$'){$algorithm=$Matches[1];continue}
        if($line.StartsWith('#') -or !$line.Trim()){continue}
        $fields=@($line.Split(',')|ForEach-Object {$_.Trim()})
        if($fields.Count -ne 6 -or $fields[0] -cne '0' -or $fields[-1] -cnotmatch '^[0-9a-f]{64}$'){
            throw 'Invalid generated frame record.'
        }
        $frames.Add(($fields -join ','))
    }
    if($algorithm -cne 'SHA256' -or !$base -or $frames.Count -ne 16){throw 'Incomplete 16-frame reference or clock.'}
    return [pscustomobject]@{timeBase=$base;frames=$frames.ToArray()}
}

function Get-Differences($Actual,$Expected){
    $difference=@()
    if($Actual.timeBase -cne $Expected.timeBase){$difference+='timeBase'}
    for($i=0;$i -lt 16;$i++){if($Actual.frames[$i] -cne $Expected.frames[$i]){$difference+=("frame:"+$i)}}
    return $difference
}

$receiptFile=Get-Phase0LocalItem $StockReferenceReceipt
if($receiptFile.Length -gt 1MB){throw 'Oversized stock comparison.'}
$stock=[IO.File]::ReadAllText($receiptFile.FullName)|ConvertFrom-Json
$validation=Get-Phase0LocalItem $stock.validationRecord
if($validation.Length -gt 1MB -or (Get-FileHash $validation.FullName).Hash -cne $stock.validationSha256){
    throw 'Reference validation identity differs.'
}
$v=[IO.File]::ReadAllText($validation.FullName)|ConvertFrom-Json
$clip=Get-Phase0LocalItem $ClipPath
$sourceHash=(Get-FileHash $clip.FullName).Hash
$reference=Get-Phase0LocalItem $v.reference
if($stock.source -cne 'synthetic' -or $v.source -cne 'synthetic' -or $v.codec -cnotin 'h264','hevc' -or
    $v.expectedFrames -ne 16 -or $v.streamIndex -notin (0..127) -or $v.sourceSha256 -ine $sourceHash -or
    $stock.sourceSha256 -ine $sourceHash -or (Get-FileHash $reference.FullName).Hash -ine $stock.referenceSha256){
    throw 'Expected a source-bound generated AVC/HEVC validation with sixteen pictures.'
}
$expected=Read-FrameRecords $reference.FullName
$dir=New-Phase0Run $PrivateDirectory 'codec-decode-review'
$bin=Get-Phase0LocalItem $CandidateBin -Directory
$exe=Get-Phase0LocalItem (Join-Path $bin.FullName 'ffmpeg.exe')
$manifest=@{}
foreach($file in @($exe)+@(Get-ChildItem -LiteralPath $bin.FullName -File -Filter '*.dll')){
    $manifest[$file.Name]=(Get-FileHash $file.FullName).Hash
}
$output=Join-Path $dir 'decoded.framehash'
$argsFor=@('-hide_banner','-nostdin','-n','-v','verbose','-xerror','-readrate','1','-readrate_initial_burst','0',
    '-hwaccel','none','-threads','2','-c:v',$v.codec,'-protocol_whitelist','file','-f','mov','-i',$clip.FullName,
    '-map',('0:'+$v.streamIndex),'-an','-sn','-dn','-frames:v','17','-fps_mode','passthrough','-enc_time_base:v','demux',
    '-pix_fmt',('+'+$v.sourcePixelFormat),'-c:v','rawvideo','-threads:v','1','-f','framehash','-hash','sha256',$output)
$info=[Diagnostics.ProcessStartInfo]::new()
$info.FileName=$exe.FullName
$info.WorkingDirectory=$bin.FullName
$info.CreateNoWindow=$true
$info.UseShellExecute=$false
$info.RedirectStandardError=$true
$info.EnvironmentVariables.Remove('FFREPORT')
$info.Arguments=@(foreach($arg in $argsFor){
    if($arg.Contains('"') -or $arg.EndsWith('\')){throw 'Invalid diagnostic command argument.'}
    '"'+$arg+'"'
}) -join ' '
$proc=[Diagnostics.Process]::Start($info)
$seen=@{}
$otherImages=@{}
try{
    $stderr=$proc.StandardError.ReadToEndAsync()
    $timer=[Diagnostics.Stopwatch]::StartNew()
    while(!$proc.HasExited -and $timer.ElapsedMilliseconds -lt 15000){
        try{
            $proc.Refresh()
            foreach($module in $proc.Modules){
                if(!$manifest.ContainsKey($module.ModuleName)){$otherImages[$module.FileName]=$true;continue}
                if($module.FileName -ine (Join-Path $bin.FullName $module.ModuleName)){throw 'Candidate loaded a foreign codec module.'}
                $seen[$module.ModuleName]=$module.FileName
            }
        }catch [ComponentModel.Win32Exception]{}
        if($proc.WaitForExit(10)){break}
    }
    if(!$proc.HasExited){throw 'Candidate decode timed out.'}
    $log=$stderr.Result
    $exitCode=$proc.ExitCode
}finally{
    if(!$proc.HasExited){$proc.Kill();[void]$proc.WaitForExit(1000)}
    $proc.Dispose()
}
$logPath=Join-Path $dir 'decode.log'
[IO.File]::WriteAllText($logPath,$log)
if($exitCode -ne 0 -or $log -notmatch '16 frames decoded; 0 decode errors' -or $log -notmatch '16 frames encoded' -or
    $log -notmatch ('Stream #0:'+$v.streamIndex+' -> #0:0 \('+[regex]::Escape($v.codec)+' \(native\) -> ')){
    throw "Candidate software route or frame progression failed; see $logPath"
}
foreach($lib in 'ffmpeg.exe',($manifest.Keys|Where-Object {$_ -like 'avcodec-*.dll'}),($manifest.Keys|Where-Object {$_ -like 'avformat-*.dll'})){
    if(!$lib -or !$seen.ContainsKey($lib)){throw 'Candidate executable, codec and demuxer require loaded-image evidence.'}
}
foreach($image in $seen.GetEnumerator()){
    if((Get-FileHash $image.Value).Hash -cne $manifest[$image.Key]){throw 'Loaded binary identity differs.'}
}
$actual=Read-FrameRecords $output
if(@(Get-Differences $actual $expected).Count){throw "Independent oracle mismatch; see $output"}
foreach($control in 'hash','pts'){
    $copy=[pscustomobject]@{timeBase=$expected.timeBase;frames=$expected.frames.Clone()}
    $fields=$copy.frames[5].Split(',')
    if($control -ceq 'hash'){
        $prefix=if($fields[5][0] -eq '0'){'1'}else{'0'}
        $fields[5]=$prefix+$fields[5].Substring(1)
    }else{$fields[2]=[string]([long]$fields[2]+1)}
    $copy.frames[5]=$fields -join ','
    if((@(Get-Differences $actual $copy) -join ',') -cne 'frame:5'){throw "Missed independent $control control."}
}
$path=Join-Path $dir 'result.json'
Write-Phase0Json $path ([ordered]@{id='LIC-C04';status='PASS';sample=$v.sampleId;source='synthetic';codec=$v.codec;mode='software';
    pixelFormat=$v.sourcePixelFormat;expectedFrames=16;matchedFrames=16;timeBase=$actual.timeBase;exitCode=$exitCode;
    sourceSha256=$sourceHash;expectedSha256=$stock.referenceSha256;actualSha256=(Get-FileHash $output).Hash;
    logSha256=(Get-FileHash $logPath).Hash;candidate=$manifest;loadedCandidates=$seen;otherLoadedImages=@($otherImages.Keys|Sort-Object);
    negativeControls=@('altered hash at picture 5','altered PTS at picture 5');harnessSha256=(Get-FileHash $PSCommandPath).Hash})
$path
