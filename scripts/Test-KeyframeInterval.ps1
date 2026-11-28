#requires -Version 5.1
param([Parameter(Mandatory)][string]$FullValidation,[Parameter(Mandatory)][string]$ClipPath,
    [Parameter(Mandatory)][string]$Binary,[Parameter(Mandatory)][string]$BinarySha256,
    [Parameter(Mandatory)][string]$BinDirectory,[Parameter(Mandatory)][string]$EnvironmentRecord,
    [Parameter(Mandatory)][string]$PrivateDirectory)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Phase0.Common.ps1')
function Read-IntervalRecord([string]$Path) {
    $f=Get-Phase0LocalItem $Path
    if($f.Length -gt 8MB){throw 'Oversized evidence record.'}
    [IO.File]::ReadAllText($f.FullName)|ConvertFrom-Json
}
function Get-Masks($Report,[int]$Count) {
    $a=[int[]]::new($Count)
    foreach($flag in $Report.flaggedFrames){
        if($flag.index -lt 0 -or $flag.index -ge $Count -or $flag.flags -le 0 -or $a[$flag.index]){throw 'Malformed corruption index.'}
        $a[$flag.index]=[int]$flag.flags
    }
    return ,$a
}
$old=Read-IntervalRecord $FullValidation
$clip=Get-Phase0LocalItem $ClipPath
if($old.source -ne 'real_owner_clip' -or $old.status -ne 'FAIL' -or !$old.pixelComparison.exact -or !$old.pixelComparison.timingPass){throw 'A preserved full-source failing report with a complete matching reference is required.'}
$count=[int]$old.expectedFrames
if($count -lt 1 -or $count -gt 10000 -or $clip.Length -gt 8GB){throw 'Input exceeds diagnostic bounds.'}
$dir=New-Phase0Run $PrivateDirectory 'interval'
$tools=Open-Phase0Tools $BinDirectory
try {
    $lock=$clip.Open([IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
    try {
        $sourceHash=(Get-FileHash -InputStream $lock).Hash
        if($sourceHash -ne $old.sourceSha256){throw 'Source identity differs from the full run.'}
        $fp=$tools['ffprobe.exe'].Name
        $inputArgs=@('-v','error','-protocol_whitelist','file','-format_whitelist','mov,matroska,webm,mxf,mpegts,avi','-select_streams',[string]$old.streamIndex)
        $f=(Invoke-Phase0Tool $fp ($inputArgs+@('-read_intervals','%+#10001','-show_frames','-show_entries','stream=time_base:frame=pts,key_frame:frame_side_data=','-of','json','-i',$clip.FullName)) 180000)|ConvertFrom-Json
        $p=(Invoke-Phase0Tool $fp ($inputArgs+@('-read_intervals','%+#10001','-show_packets','-show_entries','packet=pts,dts,flags','-of','json','-i',$clip.FullName)) 180000)|ConvertFrom-Json
        if($f.frames.Count -ne $count -or $p.packets.Count -gt 10000 -or $f.streams.Count -ne 1){throw 'Unexpected independent timeline size.'}
        $tb=$f.streams[0].time_base
        if($tb -notmatch '^([1-9]\d*)/([1-9]\d*)$'){throw 'Missing source time base.'}
        $num=[decimal]$Matches[1];$den=[decimal]$Matches[2]
        $packetIndex=-1
        for($i=0;$i -lt $p.packets.Count;$i++){if($p.packets[$i].flags -match 'K'){$packetIndex=$i;break}}
        $prefix=-1
        $times=@(for($i=0;$i -lt $count;$i++){
            $frame=$f.frames[$i]
            if($null -eq $frame.pts -or ($i -and [long]$frame.pts -le [long]$f.frames[$i-1].pts)){throw 'Missing, tied or unordered source frame time.'}
            if($prefix -lt 0 -and $frame.key_frame -eq 1){$prefix=$i}
            [long][decimal]::Round(([decimal]$frame.pts*90000*$num/$den),0)
        })
        if($packetIndex -lt 0 -or $prefix -lt 0 -or $null -eq $p.packets[$packetIndex].pts -or
            [long]$p.packets[$packetIndex].pts -ne [long]$f.frames[$prefix].pts){throw 'First packet and decoded keyframe boundaries disagree.'}
        $priorHash=(Get-FileHash -LiteralPath $FullValidation).Hash
        $refHash=(Get-FileHash -LiteralPath $old.reference).Hash
        $freeze=[ordered]@{sourceSha256=$sourceHash;stream=$old.streamIndex;sourceTimeBase=$tb;keyPacketIndex=$packetIndex;keyPacketPts=$p.packets[$packetIndex].pts;
            keyPacketDts=$p.packets[$packetIndex].dts;firstKeyFrameIndex=$prefix;keyFramePts=$f.frames[$prefix].pts;lastPts=$f.frames[-1].pts;total=$count;prefix=$prefix;
            intervalFrames=$count-$prefix;pts90k=$times;fullSourceReport=$FullValidation;fullReportSha256=$priorHash;reference=$old.reference;referenceSha256=$refHash;
            binarySha256=$BinarySha256;ffprobeSha256=(Get-FileHash -LiteralPath $fp).Hash;adapterLuid=$old.requestedLuid}
        Write-Phase0Json (Join-Path $dir 'boundary.json') $freeze
        $report=[ordered]@{status='FAIL';preflight='FAIL';renderSubmissions='NOT_TESTED';realOutputFidelity='NOT_TESTED';fullSourceStatus=$old.status;boundary='boundary.json'}
        $elementary=$null
        try {
            $ctx=@{Binary=$Binary;BinarySha256=$BinarySha256;PrivateDirectory=$PrivateDirectory;EnvironmentRecord=$EnvironmentRecord}
            $freshPath=& (Join-Path $PSScriptRoot 'Test-VplDecode.ps1') @ctx -ClipPath $clip.FullName -SampleId $old.sampleId -Codec $old.codec -PixelFormat $old.sourcePixelFormat -ExpectedFrames $count -StreamIndex $old.streamIndex -BinDirectory $BinDirectory -AdapterLuid $old.requestedLuid
            $report.freshFullSource=$freshPath
            $v=Read-IntervalRecord $freshPath
            $ordinary=(Read-IntervalRecord $v.ordinaryAndValidation.observe).result
            $hash=(Read-IntervalRecord $v.ordinaryAndValidation.hash).result
            if($v.status -ne $old.status -or !$v.pixelComparison.exact -or !$v.pixelComparison.timingPass -or $v.elementarySha256 -ne $old.elementarySha256 -or
                (Get-FileHash -LiteralPath $v.reference).Hash -ne $refHash -or !$ordinary.completedWithCorruptionFlags -or !$hash.completedWithCorruptionFlags -or
                !$ordinary.drained -or !$hash.drained -or $ordinary.decodedFrames -ne $count -or $hash.decodedFrames -ne $count -or
                $ordinary.timestamps90k.Count -ne $count -or $hash.timestamps90k.Count -ne $count -or $ordinary.applicationReadMaps -ne 0 -or $hash.applicationReadMaps -ne $count -or
                $ordinary.surface.adapterLuid -ne $old.requestedLuid -or !(($ordinary.surface|ConvertTo-Json -Depth 6 -Compress) -ceq ($hash.surface|ConvertTo-Json -Depth 6 -Compress))){throw 'Full-source preflight differs from the baseline or reference.'}
            $a=Get-Masks $ordinary $count;$b=Get-Masks $hash $count
            $frames=@(for($i=0;$i -lt $count;$i++){
                if($a[$i] -ne $b[$i] -or ($i -ge $prefix -and $a[$i]) -or [math]::Abs($times[$i]-[long]$ordinary.timestamps90k[$i]) -gt 1 -or
                    [long]$ordinary.timestamps90k[$i] -ne [long]$hash.timestamps90k[$i]){throw "Run masks or timestamps disagree at frame $i."}
                ,@([long]$ordinary.timestamps90k[$i],$a[$i])
            })
            $expect=Join-Path $dir 'expected-frames.json'
            Write-Phase0Json $expect ([ordered]@{prefix=$prefix;surface=$ordinary.surface;frames=$frames})
            $elementary=Join-Path $dir ('input.'+$old.codec)
            $ff=$tools['ffmpeg.exe'].Name
            [void](Invoke-Phase0Tool $ff @('-nostdin','-v','error','-xerror','-protocol_whitelist','file','-format_whitelist','mov,matroska,webm,mxf,mpegts,avi','-i',$clip.FullName,'-map',('0:'+$old.streamIndex),'-an','-sn','-dn','-c:v','copy','-bsf:v',($old.codec+'_mp4toannexb'),'-f',$old.codec,$elementary) 180000)
            $index=Join-Path (Split-Path $freshPath) 'access-unit-sizes.txt'
            if((Get-FileHash -LiteralPath $elementary).Hash -ne $v.elementarySha256 -or (Get-FileHash -LiteralPath $index).Hash -ne (Get-FileHash -LiteralPath (Join-Path (Split-Path $FullValidation) 'access-unit-sizes.txt')).Hash){throw 'Render input differs from the source-locked decode.'}
            $report.preflight='PASS'
            $codec=if($old.codec -eq 'h264'){'avc'}else{'hevc'}
            $path=& (Join-Path $PSScriptRoot 'Invoke-NativeProbe.ps1') @ctx -ProbeArguments @($old.requestedLuid,$codec,$elementary,$index,[string]$count,'present-interval',$expect)
            $report.native=$path
            $r=(Read-IntervalRecord $path).result
            $ok=$r.drained -and $r.status -eq 'FAIL' -and $r.completedWithCorruptionFlags -and $r.interval.status -eq 'PASS' -and $r.interval.skippedPreroll -eq $prefix -and $r.presentation.acceptedPresents -eq $count-$prefix
            $report.renderSubmissions=if($ok){'PASS'}else{'FAIL'}
            $report.status=$report.renderSubmissions
            if(!$ok){$report.reason=$r.reason}
        }catch{$report.reason=$_.Exception.Message}
        finally{if($elementary -and [IO.File]::Exists($elementary)){[IO.File]::Delete($elementary)}}
        $out=Join-Path $dir 'interval-report.json'
        Write-Phase0Json $out $report
        $out
    }finally{$lock.Dispose()}
}finally{foreach($tool in $tools.Values){$tool.Dispose()}}
