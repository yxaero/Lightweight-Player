#requires -Version 5.1
# Load Phase0.Common.ps1 before calling the reference reader. The caller owns the pinned tool handles.
function Read-StockSdrReference([IO.FileInfo]$Clip, $Row, $Tools, [string]$PrivateDirectory) {
    $Clip = Get-Phase0LocalItem $Clip.FullName
    if ($Row.source -cne 'synthetic' -or $Row.id -cnotmatch '^[A-Za-z0-9_-]+$' -or
        $Clip.Name -cne $Row.file -or $Row.file -cne ($Row.id+'.mp4') -or
        $Row.sha256 -notmatch '^[0-9a-f]{64}$' -or $Row.codec -cnotin 'h264','hevc' -or
        $Row.pixelFormat -cnotin 'yuv420p','yuv420p10le','yuv422p10le' -or $Clip.Length -gt 16MB) {
        throw 'Expected a bounded synthetic MP4 entry from the fixture manifest.'
    }
    $private = Get-Phase0LocalItem $PrivateDirectory -Directory
    for ($dir=$private; $null -ne $dir; $dir=$dir.Parent) {
        if (Test-Path -LiteralPath (Join-Path $dir.FullName 'scripts/Collect-Hw000.ps1')) {
            throw 'Reference planes must be decoded outside the project.'
        }
    }
    $raw = Join-Path $private.FullName ('stock-sdr-'+[guid]::NewGuid().ToString('N')+'.yuv')
    $sourceLock = $Clip.OpenRead()
    try {
        if ((Get-FileHash -InputStream $sourceLock).Hash -ine $Row.sha256) { throw 'Fixture digest mismatch.' }
        $inputArgs = @('-protocol_whitelist','file','-f','mov','-i',$Clip.FullName)
        $entries = 'stream=index,codec_name,pix_fmt,width,height,field_order,time_base,color_range,color_space,color_transfer,color_primaries:stream_disposition=attached_pic:frame=stream_index,pts,pix_fmt,width,height,interlaced_frame,color_range,color_space,color_transfer,color_primaries:frame_side_data='
        $probeArgs = @('-v','error','-select_streams','v','-read_intervals','%+#17','-show_entries',$entries,'-of','json')+$inputArgs
        $probe = Invoke-Phase0Tool $Tools['ffprobe.exe'].Name $probeArgs | ConvertFrom-Json
        if ($probe.streams.Count -ne 1 -or $probe.frames.Count -ne 16) { throw 'Expected one video stream and 16 frames.' }
        $stream = $probe.streams[0]
        if ($null -eq $stream.index -or $stream.disposition.attached_pic -ne 0 -or
            $stream.field_order -cne 'progressive' -or $stream.codec_name -cne $Row.codec -or
            $stream.pix_fmt -cne $Row.pixelFormat -or $stream.width -ne 384 -or $stream.height -ne 64) {
            throw 'Video stream differs from the generated progressive SDR fixture.'
        }
        if ($stream.time_base -cnotmatch '^([1-9][0-9]{0,8})/([1-9][0-9]{0,8})$') { throw 'Invalid stream time base.' }
        $timeNum=[decimal]$Matches[1]; $timeDen=[decimal]$Matches[2]
        $pts90k=[decimal[]]::new(16); $pts=[long[]]::new(16)
        $tags = @{color_range='tv';color_space='bt709';color_transfer='bt709';color_primaries='bt709'}
        foreach ($tag in $tags.Keys) {
            if ($stream.$tag -and $stream.$tag -cnotin 'unknown','unspecified','N/A' -and $stream.$tag -cne $tags[$tag]) {
                throw "Conflicting stream color field $tag."
            }
        }
        for ($n=0;$n -lt 16;$n++) {
            $frame=$probe.frames[$n]
            if ($null -eq $frame.stream_index -or $frame.stream_index -ne $stream.index -or $frame.interlaced_frame -ne 0 -or
                $frame.width -ne 384 -or $frame.height -ne 64 -or $frame.pix_fmt -cne $stream.pix_fmt) {
                throw 'Decoded frame layout or track changed.'
            }
            foreach ($tag in $tags.Keys) {
                if ($frame.$tag -cne $tags[$tag]) { throw "Missing or conflicting decoded frame color field $tag." }
            }
            if ($frame.pts -isnot [int] -and $frame.pts -isnot [long]) { throw 'Frame lacks an integer source PTS.' }
            $pts[$n]=$frame.pts
            if ($n -gt 0 -and $pts[$n] -le $pts[$n-1]) { throw 'Non-increasing source PTS.' }
            $pts90k[$n]=[decimal]$pts[$n]*$timeNum*90000/$timeDen
        }
        $verticalDivisor=if ($stream.pix_fmt -ceq 'yuv422p10le') {1} else {2}
        $sampleBytes=if ($stream.pix_fmt -ceq 'yuv420p') {1} else {2}
        $codeScale=if ($sampleBytes -eq 1) {1} else {4}
        $lumaSamples=384*64
        $chromaSamples=[int]($lumaSamples/(2*$verticalDivisor))
        $frameSamples=$lumaSamples+2*$chromaSamples
        $decodeArgs=@('-nostdin','-n','-v','error','-xerror','-hwaccel','none','-threads','1','-c:v',$Row.codec)+
            $inputArgs+@('-map',"0:$($stream.index)",'-an','-sn','-dn','-fps_mode','passthrough','-frames:v','17',
                '-c:v','rawvideo','-threads:v','1','-pix_fmt',('+'+$stream.pix_fmt),'-f','rawvideo',$raw)
        [void](Invoke-Phase0Tool $Tools['ffmpeg.exe'].Name $decodeArgs)
        if ((Get-Item -LiteralPath $raw).Length -ne 16*$sampleBytes*$frameSamples) { throw 'Unexpected decoded plane length.' }
        $pixels=[IO.File]::ReadAllBytes($raw)
    } finally {
        $sourceLock.Dispose()
        if ([IO.File]::Exists($raw)) { [IO.File]::Delete($raw) }
    }

    function Read-Code([int]$Position) {
        if ($sampleBytes -eq 1) { return [int]$pixels[$Position] }
        $offset=2*$Position
        return [int]$pixels[$offset]+256*[int]$pixels[$offset+1]
    }
    function Get-SiteRgb([int]$Frame, [int]$X, [int]$Y) {
        $start=$Frame*$frameSamples
        $uv=[int][math]::Floor($Y/$verticalDivisor)*192+[int][math]::Floor($X/2)
        $yNorm=((Read-Code ($start+$Y*384+$X))/$codeScale-16.0)/219.0
        $cb=((Read-Code ($start+$lumaSamples+$uv))/$codeScale-128.0)/224.0
        $cr=((Read-Code ($start+$lumaSamples+$chromaSamples+$uv))/$codeScale-128.0)/224.0
        $red=$yNorm+2*(1-0.2126)*$cr
        $blue=$yNorm+2*(1-0.0722)*$cb
        $green=($yNorm-0.2126*$red-0.0722*$blue)/0.7152
        foreach ($channel in $red,$green,$blue) {
            [int][math]::Round(255*[math]::Min(1.0,[math]::Max(0.0,$channel)),[MidpointRounding]::AwayFromZero)
        }
    }
    function Test-FlatSite([int]$Frame, [int]$X, [int]$Y, [int[]]$Center) {
        foreach ($dy in -1,0,1) {
            foreach ($dx in -1,0,1) {
                if ($dy -eq 0 -and $dx -eq 0) { continue }
                $neighbor=Get-SiteRgb $Frame ($X+$dx) ($Y+$dy)
                for ($c=0;$c -lt 3;$c++) {
                    if ([math]::Abs($neighbor[$c]-$Center[$c]) -gt 2) { return $false }
                }
            }
        }
        return $true
    }
    $frames=[object[]]::new(16)
    for ($n=0;$n -lt 16;$n++) {
        $sites=[object[]]::new(26)
        for ($i=0;$i -lt 26;$i++) {
            $x=if ($i -lt 24) {8+16*$i} else {160}
            $y=if ($i -lt 24) {8} else {32+$i-24}
            $rgb=Get-SiteRgb $n $x $y
            $sites[$i]=[pscustomobject]@{x=$x;y=$y;rgb=$rgb;flat=(Test-FlatSite $n $x $y $rgb)}
        }
        $frames[$n]=$sites
    }
    [pscustomobject]@{frames=$frames;pts=$pts;pts90k=$pts90k;timeBase=$stream.time_base;streamIndex=$stream.index;pixelFormat=$stream.pix_fmt}
}

function Measure-StockSdrSamples($Points, $Reference, [string]$PixelFormat) {
    if ($PixelFormat -cnotin 'yuv420p','yuv420p10le','yuv422p10le' -or $PixelFormat -cne $Reference.pixelFormat -or
        $Points.Count -ne 16 -or $Reference.frames.Count -ne 16) { throw 'Incomplete sample sequence or source format mismatch.' }
    $flatCount=0; $badFlat=0; $maxFlat=$null; $badMarkers=0; $badPairs=0
    $dark=$false; $bright=$false; $chromatic=$false
    $rowPairs=@()
    for ($n=0;$n -lt 16;$n++) {
        $frame=$Points[$n]; $sites=$Reference.frames[$n]; $bits=0
        if ($frame.Count -ne 26 -or $sites.Count -ne 26) { throw 'Sample count mismatch.' }
        for ($i=0;$i -lt 26;$i++) {
            $point=$frame[$i]; $site=$sites[$i]
            if ($point.Count -ne 5) { throw 'Invalid sample tuple.' }
            foreach ($v in $point) {
                if ($null -eq $v -or $v -isnot [ValueType] -or $v -is [bool] -or [double]$v -ne [math]::Truncate([double]$v)) {
                    throw 'Captured coordinates and channel codes must be integral numbers.'
                }
            }
            if ($point[0] -ne $site.x -or $point[1] -ne $site.y) { throw 'Sample coordinate mismatch.' }
            for ($c=2;$c -lt 5;$c++) {
                if ($point[$c] -lt 0 -or $point[$c] -gt 255) { throw 'Captured channel is outside eight-bit RGB.' }
            }
            $rgb=$site.rgb
            if ($site.flat) {
                $flatCount++
                $luma=0.2126*$rgb[0]+0.7152*$rgb[1]+0.0722*$rgb[2]
                $dark=$dark -or $luma -le 64; $bright=$bright -or $luma -ge 191
                $span=$rgb | Measure-Object -Minimum -Maximum
                $chromatic=$chromatic -or ($span.Maximum-$span.Minimum -ge 16)
                $errorCodes=0
                for ($c=0;$c -lt 3;$c++) {
                    $errorCodes=[math]::Max($errorCodes,[math]::Abs([int]$point[2+$c]-$rgb[$c]))
                }
                if ($null -eq $maxFlat -or $errorCodes -gt $maxFlat) { $maxFlat=$errorCodes }
                if ($errorCodes -gt 3) { $badFlat++ }
            }
            if ($i -lt 24 -and 0.2126*$point[2]+0.7152*$point[3]+0.0722*$point[4] -gt 127.5) {
                $bits=$bits -bor (1 -shl $i)
            }
        }
        $index=$bits -band 0xfffff
        $parity=($index -bxor ($index -shr 4) -bxor ($index -shr 8) -bxor ($index -shr 12) -bxor ($index -shr 16)) -band 15
        if ($index -ne $n -or ($bits -shr 20) -ne $parity) { $badMarkers++ }
        $delta=$sites[24].rgb[2]-$sites[25].rgb[2]
        if ($PixelFormat -ceq 'yuv422p10le' -and [math]::Abs($delta) -ge 16) {
            $actual=$frame[24][4]-$frame[25][4]
            if ([math]::Sign($actual) -ne [math]::Sign($delta) -or 2*[math]::Abs($actual) -lt [math]::Abs($delta)) {
                $badPairs++
            }
            $rowPairs+=@([pscustomobject]@{frame=$n;expectedBlueDelta=$delta;observedBlueDelta=$actual})
        }
    }
    $flatStatus=if ($badFlat) {'FAIL'} elseif ($dark -and $bright -and $chromatic) {'PASS'} else {'BLOCKED'}
    $pairStatus=if ($PixelFormat -cne 'yuv422p10le') {'SKIPPED'} elseif ($badPairs) {'FAIL'} elseif ($rowPairs.Count) {'PASS'} else {'BLOCKED'}
    $status=if ($badMarkers -or $flatStatus -ceq 'FAIL' -or $pairStatus -ceq 'FAIL') {'FAIL'}
        elseif ($flatStatus -ceq 'BLOCKED' -or $pairStatus -ceq 'BLOCKED') {'BLOCKED'} else {'PASS'}
    [pscustomobject]@{status=$status;markerErrors=$badMarkers;flatStatus=$flatStatus;flatPoints=$flatCount;flatErrors=$badFlat;
        maxFlatError=$maxFlat;coverage=[pscustomobject]@{dark=$dark;bright=$bright;chromatic=$chromatic};
        vertical422Status=$pairStatus;rowPairErrors=$badPairs;rowPairs=$rowPairs}
}
