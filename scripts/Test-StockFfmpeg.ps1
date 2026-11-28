#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$ClipPath,
    [Parameter(Mandatory)][string]$ValidationJson,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [Parameter(Mandatory)][ValidateRange(0,31)][int]$AdapterIndex,
    [Parameter(Mandatory)][ValidatePattern('^[a-fA-F0-9]{4}:[a-fA-F0-9]{4}$')][string]$ExpectedPciId,
    [switch]$IncludeD3D12,
    [switch]$IncludeQsvD3D11Map
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Phase0.Common.ps1')
. (Join-Path $PSScriptRoot 'StockD3D12.Common.ps1')
. (Join-Path $PSScriptRoot 'StockQsvMap.Common.ps1')

function Read-EvidenceText([string]$Path){
    $item=Get-Phase0LocalItem $Path
    $handle=$item.Open([IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
    try{
        if($handle.Length -gt 4MB){throw 'Evidence file exceeds diagnostic limit.'}
        $digest=(Get-FileHash -InputStream $handle).Hash
        $handle.Position=0
        $reader=[IO.StreamReader]::new($handle)
        try{[pscustomobject]@{text=$reader.ReadToEnd();sha256=$digest}}finally{$reader.Dispose()}
    }finally{$handle.Dispose()}
}

function Read-FrameSeries([string]$Path,[int]$Limit){
    $snapshot=Read-EvidenceText $Path
    $frames=[Collections.Generic.List[string]]::new()
    $timeBase=$null
    $algorithm=$null
    foreach($line in ($snapshot.text -split '\r?\n')){
        if($line -match '^#hash:\s*(\S+)$'){$algorithm=$Matches[1];continue}
        if($line -match '^#tb 0:\s*(\d+/[1-9]\d*)$'){$timeBase=$Matches[1];continue}
        if($line.StartsWith('#') -or !$line.Trim()){continue}
        if($line -notmatch '^\s*0,\s*(-?\d+),\s*(-?\d+),\s*(\d+),\s*(\d+),\s*([0-9a-fA-F]{64})\s*$'){throw 'Malformed frame record.'}
        $frames.Add((@($Matches[1],$Matches[2],$Matches[3],$Matches[4],$Matches[5].ToLowerInvariant()) -join ','))
        if($frames.Count -gt $Limit){throw 'Frame count exceeds the independent reference.'}
    }
    if(!$timeBase -or $algorithm -cne 'SHA256'){throw 'Missing reference clock or SHA-256 declaration.'}
    [pscustomobject]@{timeBase=$timeBase;frames=$frames;sha256=$snapshot.sha256}
}

function Read-DecoderLog([Diagnostics.Process]$Process, [int]$TimeoutMs, [int]$MaxChars) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $chunk = [char[]]::new(8192)
    $log = [Text.StringBuilder]::new()
    $timedOut = $false
    $truncated = $false
    try {
        while ($true) {
            $remaining = [int][math]::Max(0, $TimeoutMs - $clock.ElapsedMilliseconds)
            $read = $Process.StandardError.ReadAsync($chunk, 0, $chunk.Length)
            if (!$remaining -or !$read.Wait($remaining)) { $timedOut = $true; break }
            $count = $read.Result
            if (!$count) { break }
            $keep = [math]::Min($count, $MaxChars - $log.Length)
            [void]$log.Append($chunk, 0, $keep)
            if ($keep -ne $count) { $truncated = $true; break }
        }
        if (!$timedOut -and !$truncated) {
            $remaining = [int][math]::Max(0, $TimeoutMs - $clock.ElapsedMilliseconds)
            $timedOut = !$Process.WaitForExit($remaining)
        }
    } finally {
        if (!$Process.HasExited) {
            try { $Process.Kill() }
            catch [InvalidOperationException], [ComponentModel.Win32Exception] {
                # Windows can deny termination while a process is already exiting.
                if (!$Process.WaitForExit(1000)) { throw }
            }
            if (!$Process.WaitForExit(1000)) { throw 'FFmpeg did not exit during the termination grace period.' }
        }
    }
    [pscustomobject]@{text=$log.ToString(); timedOut=$timedOut; truncated=$truncated}
}

$record=Get-Phase0LocalItem $ValidationJson
$identity=Read-EvidenceText $record.FullName
$v=$identity.text|ConvertFrom-Json
$count=[int]$v.expectedFrames
if($IncludeQsvD3D11Map -and ($v.source -cne 'synthetic' -or $count -ne 16 -or $v.status -cne 'PASS' -or
    ![object]::Equals($v.streamIndex,0) -or ![object]::Equals($v.observedStream.index,0) -or
    ![object]::Equals($v.observedStream.width,384) -or ![object]::Equals($v.observedStream.height,64) -or
    $v.observedStream.codec_name -cne $v.codec -or $v.observedStream.pix_fmt -cne $v.sourcePixelFormat -or
    $v.sampleId -cnotin 'avc420-long','hevc420-long','avc422-long','avc422-intra','hevc422-long')){
    throw 'The QSV/D3D11 mapping diagnostic requires a completed 384x64 generated control on stream zero.'
}
if(!$v.private -or $v.codec -notin 'h264','hevc' -or $count -lt 1 -or $count -gt 10000 -or
    $null -eq $v.streamIndex -or [int]$v.streamIndex -notin (0..127)){throw 'Invalid input identity or stream in validation report.'}
$surface=switch($v.sourcePixelFormat){'yuv420p'{'nv12'} 'yuv420p10le'{'p010le'} 'yuv422p10le'{'y210le'} default{throw 'No validated download format for this source.'}}
$reference=Read-FrameSeries $v.reference $count
if($reference.frames.Count -ne $count){throw 'Incomplete independent reference.'}
$src=Get-Phase0LocalItem $ClipPath
if($src.Length -gt 8GB){throw 'Input exceeds the diagnostic clip limit.'}
$tools=Open-Phase0Tools $BinDirectory
try{
    $guard=$src.Open([IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
    try{
        if((Get-FileHash -InputStream $guard).Hash -ne $v.sourceSha256){throw 'Source digest differs from the validated input.'}
        $dir=New-Phase0Run $PrivateDirectory 'ffpaths'
        $ff=$tools['ffmpeg.exe'].Name
        $modes=@('software','d3d11-native','d3d11-download','qsv-native','qsv-download')
        if($IncludeD3D12){
            $accelerators=Invoke-Phase0Tool $ff @('-hide_banner','-hwaccels')
            $devices=Invoke-Phase0Tool $ff @('-hide_banner','-init_hw_device','list')
            $formats=Invoke-Phase0Tool $ff @('-hide_banner','-pix_fmts')
            $hasD3D12=$accelerators -cmatch '(?m)^d3d12va\s*$' -and $devices -cmatch '(?m)^d3d12va\s*$' -and
                $formats -cmatch '(?m)^\s*[.A-Z]{5}\s+d3d12\s'
            $modes+=@('d3d12-native','d3d12-download')
        }
        if($IncludeQsvD3D11Map){$modes+=@('qsv-map-native','qsv-map-download')}
        $rows=@(foreach($mode in $modes){
            $native=$mode.EndsWith('-native')
            $qsv=$mode.StartsWith('qsv-')
            $mapToD3D11=$mode.StartsWith('qsv-map-')
            $d3d12=$mode.StartsWith('d3d12-')
            if($d3d12 -and !$hasD3D12){
                [ordered]@{requested=$mode;status='BLOCKED';reason='Pinned FFmpeg does not advertise all required D3D12VA interfaces.'}
                continue
            }
            $hardware=$mode -ne 'software'
            $format=if($d3d12){'d3d12'}elseif($qsv){'qsv'}else{'d3d11'}
            $decoder=if($qsv){$v.codec+'_qsv'}else{$v.codec}
            $logLevel=if($mapToD3D11){'debug'}else{'verbose'}
            $options=@('-nostdin','-hide_banner','-loglevel',$logLevel,'-nostats','-xerror')
            if($native -or $mapToD3D11){$options+='-noauto_conversion_filters'}
            if($mapToD3D11){
                $options+=@('-init_hw_device',"d3d11va=dx:$AdapterIndex",'-init_hw_device','qsv=qs@dx','-filter_hw_device','dx',
                    '-hwaccel','qsv','-hwaccel_device','qs','-hwaccel_output_format','qsv')
            }elseif($qsv){$options+=@('-init_hw_device',"qsv=qs:hw,child_device=$AdapterIndex,child_device_type=d3d11va",'-hwaccel','qsv','-hwaccel_device','qs','-hwaccel_output_format','qsv')}
            elseif($d3d12){$options+=@('-init_hw_device',"d3d12va=dx12:$AdapterIndex",'-hwaccel','d3d12va','-hwaccel_device','dx12','-hwaccel_output_format','d3d12')}
            elseif($hardware){$options+=@('-init_hw_device',"d3d11va=dx:$AdapterIndex",'-hwaccel','d3d11va','-hwaccel_device','dx','-hwaccel_output_format','d3d11')}
            else{$options+=@('-hwaccel','none','-threads','2')}
            $options+=@('-c:v',$decoder,'-protocol_whitelist','file','-format_whitelist','mov,matroska,webm,mxf,mpegts,avi','-i',$src.FullName,'-map',('0:'+$v.streamIndex),'-an','-sn','-dn','-frames:v',[string]($count+1),'-fps_mode','passthrough')
            $output=$null
            $sinkFormat=if($mapToD3D11){'d3d11'}else{$format}
            if($mapToD3D11){$options+=@('-vf',(Get-StockQsvMapFilter $native $surface $v.sourcePixelFormat))}
            if($native){$options+=@('-c:v','wrapped_avframe','-pix_fmt',('+'+$sinkFormat),'-f','null','-')}
            else{
                if($hardware -and !$mapToD3D11){$options+=@('-vf',("hwdownload,format=$surface,format="+$v.sourcePixelFormat))}
                $output=Join-Path $dir ($mode+'.framehash')
                $options+=@('-enc_time_base:v','demux','-pix_fmt',$v.sourcePixelFormat,'-c:v','rawvideo','-threads:v','1','-f','framehash','-hash','sha256',$output)
            }
            $info=[Diagnostics.ProcessStartInfo]::new()
            $info.FileName=$ff;$info.UseShellExecute=$false;$info.CreateNoWindow=$true
            $info.WorkingDirectory=$dir;$info.RedirectStandardError=$true
            $info.EnvironmentVariables.Remove('FFREPORT')
            $info.Arguments=(@(foreach($arg in $options){if($arg.Contains('"') -or $arg.EndsWith('\')){throw 'Unsupported diagnostic argument.'};'"'+$arg+'"'}) -join ' ')
            $proc=[Diagnostics.Process]::Start($info)
            try{
                $capture=Read-DecoderLog $proc 180000 4194304
                $timedOut=$capture.timedOut;$exitCode=$proc.ExitCode;$stderr=$capture.text
            }finally{$proc.Dispose()}
            $log=Join-Path $dir ($mode+'.log')
            [IO.File]::WriteAllText($log,$stderr,[Text.UTF8Encoding]::new($false))
            $decoded=$null;$errors=$null;$encoded=$null
            $selected=[regex]::Escape([string]$v.streamIndex)
            if($stderr -match "(?m)Input stream #0:$selected \(video\):[^\r\n]*?;\s*(\d+) frames decoded;\s*(\d+) decode errors"){
                $decoded=[int]$Matches[1];$errors=[int]$Matches[2]
            }
            if($stderr -match '(?m)Output stream #0:0 \(video\):\s*(\d+) frames encoded;'){$encoded=[int]$Matches[1]}
            $devicePattern=if($d3d12){'(?im)^\[D3D12VA @ [^\]\r\n]+\]\s+Using device ([0-9a-f]{4}:[0-9a-f]{4})\b'}else{'(?im)\bUsing device ([0-9a-f]{4}:[0-9a-f]{4})\b'}
            $deviceIds=@([regex]::Matches($stderr,$devicePattern)|% {$_.Groups[1].Value.ToLowerInvariant()}|Sort-Object -Unique)
            $deviceOK=!$hardware -or ($deviceIds.Count -eq 1 -and $deviceIds[0] -eq $ExpectedPciId)
            $backend=if($qsv){$decoder}else{'native'}
            $mappingOK=$stderr -match ("(?m)Stream #0:"+$selected+' -> #0:0 \('+[regex]::Escape($v.codec)+' \('+[regex]::Escape($backend)+'\) -> ')
            $graphPattern='(?m)^\[graph [^\]\r\n]+ input from stream 0:'+$selected+' @ [^\]\r\n]+\][^\r\n]*?\bpixfmt:([^\s]+)'
            $graphFormats=@([regex]::Matches($stderr,$graphPattern)|ForEach-Object {$_.Groups[1].Value}|Sort-Object -Unique)
            $requestedFormat=if($hardware){$format}else{$v.sourcePixelFormat}
            $graphOK=$graphFormats.Count -eq 1 -and $graphFormats[0] -ceq $requestedFormat
            $observed=if(!$graphFormats.Count){'unavailable'}elseif($graphFormats.Count -gt 1){'mixed'}
                elseif($graphFormats[0] -cin 'd3d11','qsv' -or ($d3d12 -and $graphFormats[0] -ceq 'd3d12')){$graphFormats[0]}
                elseif($graphFormats[0] -cin 'yuv420p','yuv420p10le','yuv422p10le'){'software'}else{'unknown'}
            $sinkOK=if($native){$stderr -match ("(?m)Video: wrapped_avframe,[^\r\n]*?\b"+$sinkFormat+'(?:\(|,)')}else{$true}
            if($d3d12 -and $native){
                $sinkOK=$stderr -cmatch '(?m)^\s*Stream #0:0(?:\([^\r\n)]*\))?: Video: wrapped_avframe,[^\r\n]*?\bd3d12(?:\(|,)'
            }
            $qsvMemory=@()
            if($qsv){
                $pattern='(?m)^\['+[regex]::Escape($decoder)+' @ [^\]\r\n]+\]\s+Decoder:\s*([^\r\n]+)'
                $qsvMemory=@([regex]::Matches($stderr,$pattern)|ForEach-Object {$_.Groups[1].Value.Trim()}|Sort-Object -Unique)
            }
            $qsvSurfaceOK=!$qsv -or ($qsvMemory.Count -eq 1 -and $qsvMemory[0] -ceq 'output is video memory surface')
            $matching=$null;$clockOK=$null;$compareError=$null
            if(!$native -and $exitCode -eq 0 -and !$timedOut -and !$capture.truncated){
                try{
                    $series=Read-FrameSeries $output $count
                    $clockOK=$series.timeBase -ceq $reference.timeBase
                    $matching=0
                    for($i=0;$i -lt $series.frames.Count;$i++){if($series.frames[$i] -ceq $reference.frames[$i]){$matching++}}
                }catch{$compareError=$_.Exception.Message}
            }
            $pass=!$timedOut -and !$capture.truncated -and $exitCode -eq 0 -and $decoded -eq $count -and $encoded -eq $count -and $null -ne $errors -and $errors -eq 0 -and
                $deviceOK -and $mappingOK -and $graphOK -and $sinkOK -and $qsvSurfaceOK -and ($native -or ($clockOK -and $matching -eq $count))
            $row=[ordered]@{requested=$mode;status=$(if($pass){'PASS'}else{'FAIL'});exitCode=$exitCode;timedOut=$timedOut;logTruncated=$capture.truncated;decodedFrames=$decoded;
                outputFrames=$encoded;decoderErrors=$errors;mappingMatched=$mappingOK;graphInputFormats=$graphFormats;observedDecoderOutput=$observed;
                observedDevicePciIds=$deviceIds;nativeSinkMatched=$(if($native){$sinkOK});
                qsvMemoryObservations=$qsvMemory;qsvVideoMemoryObserved=$(if($qsv){$qsvMemory -ccontains 'output is video memory surface'});downloadLayout=$(if($mode.EndsWith('-download')){$surface});expectedFrames=$count;
                matchedOrderedRecords=$matching;referenceClockMatched=$clockOK;comparisonError=$compareError;arguments=$options;log=$log;framehash=$output}
            if($d3d12){
                $row.d3d12=Measure-StockD3D12Row $row $ExpectedPciId
                $row.status=$row.d3d12.status
                if(!$native){
                    $row.d3d12.requestedDownloadLayout=$surface
                    $row.d3d12.loggedConversionInputLayouts=@([regex]::Matches($stderr,
                        '(?m)^\[auto_scale_\d+ @ [^\]\r\n]+\] w:\d+ h:\d+ fmt:(\w+) [^\r\n]* -> w:\d+ h:\d+ fmt:') |
                        ForEach-Object {$_.Groups[1].Value}|Sort-Object -Unique)
                }
                $row.d3d12.classifierSha256=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'StockD3D12.Common.ps1')).Hash
            }
            if($mapToD3D11){
                $row.qsvMap=Measure-StockQsvMap $row $stderr $AdapterIndex $ExpectedPciId $v.sourcePixelFormat $reference $v.codec
                $row.status=$row.qsvMap.status
                $row.qsvMap.classifierSha256=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'StockQsvMap.Common.ps1')).Hash
            }
            $row
        })
        $path=Join-Path $dir 'comparison.json'
        Write-Phase0Json $path ([ordered]@{private=$true;sampleId=$v.sampleId;source=$v.source;sourceSha256=$v.sourceSha256;reference=$v.reference;
            referenceSha256=$reference.sha256;validationRecord=$record.FullName;validationSha256=$identity.sha256;
            ffmpegSha256=(Get-FileHash -LiteralPath $ff).Hash;runnerSha256=(Get-FileHash -LiteralPath $PSCommandPath).Hash;
            adapterIndex=$AdapterIndex;expectedPciId=$ExpectedPciId;adapterLuid=$null;pixelRule='Exact ordered DTS, PTS, duration, byte count and SHA-256 at the same time base';
            results=$rows;renderStatus='NOT_TESTED';powerStatus='NOT_TESTED'})
        $path
    }finally{$guard.Dispose()}
}finally{foreach($h in $tools.Values){$h.Dispose()}}
