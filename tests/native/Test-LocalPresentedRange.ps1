#requires -Version 5.1
[CmdletBinding()]
param(
    [string]$Executable,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [switch]$PrepareOnly,
    [switch]$BaselinePixels,
    [string]$Only,
    [switch]$SoftwareControl,
    [switch]$VideoOnlyControl,
    [ValidateRange(1,100)][int]$Cycles=100,
    [ValidateRange(1,25)][int]$TransitionTrials=1,
    [ValidateRange(0,45)][int]$ObserveStallSeconds=0
)
$ErrorActionPreference='Stop'
if($SoftwareControl -and $Only -cne 'ORACLE-BASELINE'){throw 'Software comparison applies only to the focused ordinary frame-step baseline.'}
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'presented-range'
$tools=Open-Phase0Tools $BinDirectory
$clip=Join-Path $run 'individually-colored-vfr.mp4'
$controlMovie=Join-Path $run 'same-pictures-without-audio.mp4'
$second=Join-Path $run 'second-source.wav'
$tail=Join-Path $run 'longer-audio.mp4'
$fractional=Join-Path $run 'fractional-out-point.mp4'
$unindexed=Join-Path $run 'unindexed-vfr.mkv'
$hevc=Join-Path $run 'hevc-vfr.mp4'
$cases=[Collections.Generic.List[object]]::new()
$samples=[Collections.Generic.List[object]]::new()
$report=[ordered]@{test='local-presented-range';utc=[DateTime]::UtcNow.ToString('o');windows=[Environment]::OSVersion.Version.ToString();caseFilter=$Only;cases=$cases;samples=$samples}
$report.primarySourceMode=if($VideoOnlyControl){'matched video-only diagnostic'}else{'ordinary video with AAC'}
$report.windowExits=[Collections.Generic.List[object]]::new()
$report.observers=[ordered]@{}
foreach($file in 'Test-LocalPresentedRange.ps1','RangeReviewWindows.cs','PlayerReviewWindows.cs','SeekPreviewWindows.cs','FolderNavigationMenu.cs') {
    $report.observers[$file]=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $file)).Hash
}
$proc=$null
$window=[IntPtr]::Zero
$clockFormat=[Globalization.CultureInfo]::InvariantCulture
function Fixtures {
    $filter='color=c=black:s=384x216:r=25:d=0.96'
    for ($n=0;$n -lt 24;$n++) {
        # Each frame has a unique RGB cube point. Permutation makes neighbors easy to distinguish.
        $id=(11*$n+5)%27
        $r=35+($id%3)*91
        $g=35+([Math]::Floor($id/3)%3)*91
        $b=35+[Math]::Floor($id/9)*91
        $color='{0:X2}{1:X2}{2:X2}' -f [int]$r,[int]$g,[int]$b
        $filter+=",drawbox=w=iw:h=ih:color=0x${color}:t=fill:enable='eq(n,$n)'"
    }
    $filter+=",setpts='9*N+3*floor(N/2)+2*floor(N/3)'"
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i',$filter,'-f','lavfi','-i','anullsrc=r=48000:cl=mono:d=10.08','-map','0:v','-map','1:a','-fps_mode:v','passthrough','-c:v','libx264','-threads','2','-x264-params','bframes=2:b-adapt=0:scenecut=0:keyint=12','-pix_fmt','yuv420p','-colorspace','bt470bg','-color_primaries','bt709','-color_trc','bt709','-color_range','tv','-c:a','aac','-metadata','title=Generated frame identity control',$clip))
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i','anullsrc=r=48000:cl=mono','-t','12','-c:a','pcm_s16le',$second))
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-i',$clip,'-f','lavfi','-i','anullsrc=r=48000:cl=mono:d=18','-map','0:v','-map','1:a','-c:v','copy','-c:a','aac','-metadata','title=Generated audio tail',$tail))
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-i',$clip,'-map','0:v','-map','0:a','-c','copy','-metadata','title=Generated unindexed Matroska',$unindexed))
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-i',$clip,'-map','0:v','-map','0:a','-c:a','copy','-c:v','libx265','-threads','2','-x265-params','pools=1:frame-threads=1:bframes=2:b-adapt=0:scenecut=0:keyint=12:open-gop=0:log-level=error','-preset','ultrafast','-pix_fmt','yuv420p','-enc_time_base:v','demux','-fps_mode:v','passthrough','-tag:v','hvc1','-colorspace','bt470bg','-color_primaries','bt709','-color_trc','bt709','-color_range','tv','-metadata','title=Generated HEVC timing',$hevc))
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-i',$clip,'-map','0:v','-vf','settb=1/30000,setpts=N*10010','-an','-c:v','libx264','-threads','2','-x264-params','bframes=2:b-adapt=0:scenecut=0:keyint=12','-pix_fmt','yuv420p','-enc_time_base:v','1:30000','-video_track_timescale','30000','-fps_mode:v','passthrough','-colorspace','bt470bg','-color_primaries','bt709','-color_trc','bt709','-color_range','tv','-metadata','title=Generated fractional frame identity',$fractional))
    $info=Invoke-Phase0Tool $tools['ffprobe.exe'].Name @('-v','error','-select_streams','v:0','-show_frames','-show_streams','-show_format','-show_entries','frame=pts,pts_time,pict_type:stream=time_base,start_time,nb_frames:format=duration','-of','json',$clip) | ConvertFrom-Json
    $script:frames=@($info.frames)
    if ($frames.Count -ne 24 -or $info.streams[0].start_time -ne '0.000000' -or @($frames | Where-Object pict_type -eq 'B').Count -eq 0) {throw 'Generated video did not preserve the intended reordered timeline.'}
    $deltas=@(for($i=1;$i -lt $frames.Count;$i++) {[int]$frames[$i].pts-[int]$frames[$i-1].pts})
    if (@($deltas|Sort-Object -Unique).Count -lt 3 -or ($deltas|Measure-Object -Minimum).Minimum -le 0){throw 'Variable frame intervals were not preserved.'}
    $palettePath=Join-Path $run 'reference.rgb'
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-i',$clip,'-map','0:v','-vf','scale=1:1:flags=area:in_color_matrix=bt601','-fps_mode','passthrough','-pix_fmt','rgb24','-f','rawvideo',$palettePath))
    $script:palette=[IO.File]::ReadAllBytes($palettePath)
    if ($palette.Length -ne 3*$frames.Count) {throw 'Independent decoder output length differed from the frame timestamps.'}
    for ($i=0;$i -lt $frames.Count;$i++) {
        $rgb=[BitConverter]::ToString($palette,3*$i,3).Replace('-','')
        if ([RangeReviewWindows]::Identify($rgb,$palette) -ne $i) {throw 'The generated reference contains indistinct pictures.'}
    }
    $report.fixture=[ordered]@{sha256=(Get-FileHash -LiteralPath $clip).Hash;lastWrite=(Get-Item -LiteralPath $clip).LastWriteTimeUtc.Ticks;referenceSha256=(Get-FileHash -LiteralPath $palettePath).Hash;timeBase=$info.streams[0].time_base;frames=$frames;duration=$info.format.duration;audioControlSha256=(Get-FileHash -LiteralPath $second).Hash;audioControlLastWrite=(Get-Item -LiteralPath $second).LastWriteTimeUtc.Ticks}
    if($VideoOnlyControl){
        [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-i',$clip,'-map','0:v:0','-c:v','copy','-an','-metadata','title=Generated frame identity control',$controlMovie))
        $controlInfo=Invoke-Phase0Tool $tools['ffprobe.exe'].Name @('-v','error','-show_streams','-show_frames','-show_entries','frame=pts_time:stream=codec_type,time_base','-of','json',$controlMovie)|ConvertFrom-Json
        if($controlInfo.streams.Count -ne 1 -or $controlInfo.streams[0].codec_type -cne 'video' -or $controlInfo.streams[0].time_base -ne $info.streams[0].time_base -or ($controlInfo.frames.pts_time -join ',') -ne ($frames.pts_time -join ',')){throw 'Removing audio changed the reference video timeline.'}
        $packetHashes=@(foreach($movie in $clip,$controlMovie){(Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-i',$movie,'-map','0:v:0','-c:v','copy','-f','hash','-hash','sha256','-')).Trim()})
        if($packetHashes[0] -cne $packetHashes[1] -or $packetHashes[0] -notmatch '^SHA256=[0-9a-f]{64}$'){throw 'The matched control has different elementary video packets.'}
        $report.videoOnly=[ordered]@{sha256=(Get-FileHash -LiteralPath $controlMovie).Hash;lastWrite=(Get-Item -LiteralPath $controlMovie).LastWriteTimeUtc.Ticks;sharedCompressedVideoSha256=$packetHashes[0].Substring(7);matchingPts=$frames.Count;audioTracks=0}
    }
    $tailInfo=Invoke-Phase0Tool $tools['ffprobe.exe'].Name @('-v','error','-show_streams','-show_entries','stream=codec_type,duration','-of','json',$tail) | ConvertFrom-Json
    $videoDuration=[double]::Parse(($tailInfo.streams|Where-Object codec_type -eq 'video').duration,$clockFormat)
    $audioDuration=[double]::Parse(($tailInfo.streams|Where-Object codec_type -eq 'audio').duration,$clockFormat)
    if($audioDuration-$videoDuration -lt 6){throw 'The generated control lacks a sufficient audio tail.'}
    $report.audioTail=[ordered]@{sha256=(Get-FileHash -LiteralPath $tail).Hash;lastWrite=(Get-Item -LiteralPath $tail).LastWriteTimeUtc.Ticks;videoSeconds=$videoDuration;audioSeconds=$audioDuration}
    $report.matroska=[ordered]@{sha256=(Get-FileHash -LiteralPath $unindexed).Hash;lastWrite=(Get-Item -LiteralPath $unindexed).LastWriteTimeUtc.Ticks}
    $hevcInfo=Invoke-Phase0Tool $tools['ffprobe.exe'].Name @('-v','error','-select_streams','v:0','-show_frames','-show_streams','-show_entries','frame=pts,pts_time,pict_type:stream=time_base,codec_name,codec_tag_string','-of','json',$hevc) | ConvertFrom-Json
    $script:hevcFrames=@($hevcInfo.frames)
    if($hevcInfo.streams[0].codec_name -cne 'hevc' -or $hevcInfo.streams[0].codec_tag_string -cne 'hvc1' -or $hevcFrames.Count -ne $frames.Count){throw 'Generated HEVC control codec or frame count changed.'}
    $hevcColors=Join-Path $run 'hevc-reference.rgb'
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-i',$hevc,'-map','0:v','-vf','scale=1:1:flags=area:in_color_matrix=bt601','-fps_mode','passthrough','-pix_fmt','rgb24','-f','rawvideo',$hevcColors))
    $script:hevcPalette=[IO.File]::ReadAllBytes($hevcColors)
    if($hevcPalette.Length -ne 3*$hevcFrames.Count){throw 'Unexpected HEVC RGB reference byte count.'}
    $report.hevc=[ordered]@{sha256=(Get-FileHash -LiteralPath $hevc).Hash;lastWrite=(Get-Item -LiteralPath $hevc).LastWriteTimeUtc.Ticks;referenceSha256=(Get-FileHash -LiteralPath $hevcColors).Hash;timeBase=$hevcInfo.streams[0].time_base;tag=$hevcInfo.streams[0].codec_tag_string}
    $fracInfo=Invoke-Phase0Tool $tools['ffprobe.exe'].Name @('-v','error','-select_streams','v:0','-show_frames','-show_streams','-show_entries','frame=pts,pts_time,pict_type:stream=time_base','-of','json',$fractional) | ConvertFrom-Json
    $script:fracFrames=@($fracInfo.frames)
    if($fracInfo.streams[0].time_base -ne '1/30000' -or $fracFrames.Count -ne 24){throw 'Fractional fixture has unexpected time base or frame count.'}
    for($i=0;$i -lt $fracFrames.Count;$i++){if([int]$fracFrames[$i].pts -ne 10010*$i){throw 'Fractional fixture has unexpected frame timing.'}}
    $fracColors=Join-Path $run 'fractional-reference.rgb'
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-i',$fractional,'-map','0:v','-vf','scale=1:1:flags=area:in_color_matrix=bt601','-fps_mode','passthrough','-pix_fmt','rgb24','-f','rawvideo',$fracColors))
    $script:fracPalette=[IO.File]::ReadAllBytes($fracColors)
    if($fracPalette.Length -ne 3*$fracFrames.Count){throw 'Unexpected fractional RGB reference length.'}
    $report.fractional=[ordered]@{sha256=(Get-FileHash -LiteralPath $fractional).Hash;lastWrite=(Get-Item -LiteralPath $fractional).LastWriteTimeUtc.Ticks;referenceSha256=(Get-FileHash -LiteralPath $fracColors).Hash;timeBase='1/30000';outPtsTicks=[int]$fracFrames[4].pts}
    $report.ffmpegSha256=(Get-FileHash -LiteralPath $tools['ffmpeg.exe'].Name).Hash
    $report.ffprobeSha256=(Get-FileHash -LiteralPath $tools['ffprobe.exe'].Name).Hash
}
function WaitFor([scriptblock]$check,[string]$message,[int]$timeout=7000) {
    $timer=[Diagnostics.Stopwatch]::StartNew(); $detail=''
    do {
        try { if (& $check) {return} } catch {$detail=$_.Exception.GetBaseException().Message}
        Start-Sleep -Milliseconds 25
    } while($timer.ElapsedMilliseconds -lt $timeout)
    throw ($message+' '+$detail)
}
function Focus {
    try {WaitFor { [PlayerReviewWindows]::ActivateExpected($window,$proc.Id,$window) } 'The generated player could not take focus.' 5000}
    catch {
        $dialog=[PlayerReviewWindows]::Dialog($window,$proc.Id)
        $title=if($dialog -ne [IntPtr]::Zero){[PlayerReviewWindows]::OwnedDialogTitle($window,$proc.Id,$dialog)}else{'none'}
        throw ('Focus unavailable. '+[RangeReviewWindows]::FocusState($window,$proc.Id)+' owned dialog='+$title)
    }
}
function Key([int]$key,[int]$modifiers=0) {
    Focus
    [PlayerReviewWindows]::Key($window,$proc.Id,$modifiers,$key)
}
function Picture {
    return [RangeReviewWindows]::Identify([SeekPreviewWindows]::Color($window,$proc.Id,$false),$palette)
}
function Label {return [RangeReviewWindows]::RangeLabel($window,$proc.Id)}
function MarkTime([int]$id) {
    $ms=[Math]::Round(1000*[double]::Parse($frames[$id].pts_time,$clockFormat))
    return [TimeSpan]::FromMilliseconds($ms).ToString('mm\:ss\.fff',$clockFormat)
}
function RangeText([int]$a,[int]$b,[bool]$enabled) {
    if($a -lt 0 -and $b -lt 0) {return 'Seek'}
    $inPoint=if($a -lt 0){'Unset'}else{MarkTime $a}
    $outPoint=if($b -lt 0){'Unset'}else{MarkTime $b}
    $switch=if($enabled){'on'}else{'off'}
    return "Seek, In $inPoint, Out $outPoint, Loop $switch"
}
function ExpectRange([int]$a,[int]$b,[bool]$enabled) {
    $expected=RangeText $a $b $enabled
    WaitFor { (Label) -ceq $expected } ("Expected range '$expected'; previously observed '"+(Label)+"'.") 4000
}
function ExpectPicture([int]$id) {
    WaitFor {(Picture) -eq $id} ('Expected visible frame '+$id)
    # The player may already show the requested picture when Home or Go to In starts a seek.
    Start-Sleep -Milliseconds 140
    if((Picture) -ne $id){throw "Paused frame $id did not stay visible."}
}
function PressStep([int]$from,[int]$sign=1) {
    $keycode=if($sign -gt 0){0xbe}else{0xbc}
    Key $keycode
    ExpectPicture ($from+$sign)
}
function StableStart {
    $button=[PlayerReviewWindows]::ButtonName($window,$proc.Id,103)
    if ($button -eq 'Replay'){Key 0x24; WaitFor {[PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -ne 'Replay'} 'Home did not leave end-of-file.'}
    if ([PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Pause') {Key 0x20}
    WaitFor { [PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Play' } 'Pause did not settle.'
    Key 0x24
    ExpectPicture 0
}
function SeekBetween([double]$fraction) {
    [SeekPreviewWindows]::Leave($window,$proc.Id)
    WaitFor { [SeekPreviewWindows]::RailVisible($window,$proc.Id) } 'Seek rail unavailable.'
    $actual=[SeekPreviewWindows]::Hover($window,$proc.Id,$fraction)
    [SeekPreviewWindows]::Button($window,$proc.Id,$true)
    [SeekPreviewWindows]::Button($window,$proc.Id,$false)
    [SeekPreviewWindows]::Leave($window,$proc.Id)
    return $actual
}
function Launch([switch]$ObserveOpening) {
    $start=[Diagnostics.ProcessStartInfo]::new()
    $start.FileName=$exe
    $start.WorkingDirectory=Split-Path -Parent $exe
    $launchPath=if($VideoOnlyControl){$controlMovie}else{$clip}
    $start.Arguments='"'+$launchPath+'"'
    $start.UseShellExecute=$false
    if($script:recoveryTemp){
        $start.EnvironmentVariables['TEMP']=$script:recoveryTemp
        $start.EnvironmentVariables['TMP']=$script:recoveryTemp
    }
    $script:proc=[Diagnostics.Process]::Start($start)
    WaitFor {$script:window=[PlayerReviewWindows]::MainWindow($proc.Id);$window -ne [IntPtr]::Zero} 'The player did not open.'
    if(![PlayerReviewWindows]::ActivateExpected($window,$proc.Id,$window)) {
        WaitFor { [PlayerReviewWindows]::ActivateExpected($window,$proc.Id,$window) -or [FolderNavigationMenu]::ActivateFreshPlayer($window,$proc.Id) } 'The fresh test player could not acquire the foreground.' 5000
    }
    WaitFor {$proc.Refresh();$proc.MainWindowTitle.Contains('Generated frame identity control')} 'Generated source identity unavailable.'
    if(!$ObserveOpening){StableStart}
}
function CloseOwned {
    if ($proc -and !$proc.HasExited) {
        [PlayerReviewWindows]::CancelOwnDialog($window,$proc.Id)
        $clock=[Diagnostics.Stopwatch]::StartNew()
        [PlayerReviewWindows]::Close($window,$proc.Id)
        $inTime=$proc.WaitForExit(7000)
        $outcome=[ordered]@{posted=$true;exitedWithin7s=$inTime;elapsedMs=$clock.ElapsedMilliseconds;windowAtCheck=[PlayerReviewWindows]::HasMainWindow($window,$proc.Id)}
        if(!$inTime){
            $outcome.windowRespondedToNull=[PlayerReviewWindows]::RespondsDuringClose($window,$proc.Id)
            $outcome.exitedByFollowup=$proc.WaitForExit([Math]::Max(0,14000-[int]$clock.ElapsedMilliseconds))
            $outcome.followupElapsedMs=$clock.ElapsedMilliseconds
        }
        if($proc.HasExited){$outcome.exitCode=$proc.ExitCode}
        $report.windowExits.Add($outcome)
        if(!$inTime){throw 'The generated player did not exit within seven seconds after its close command was posted.'}
    }
}
function OpenFile([string]$path,[string]$identity) {
    Key 0x4f 1
    WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -ne [IntPtr]::Zero} 'File chooser did not open.'
    $dlg=[PlayerReviewWindows]::Dialog($window,$proc.Id)
    Start-Sleep -Milliseconds 180
    [PlayerReviewWindows]::Submit($window,$proc.Id,$dlg,$path)
    WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -eq [IntPtr]::Zero} 'File chooser remained open.'
    Focus
    WaitFor {$proc.Refresh();$proc.MainWindowTitle.Contains($identity)} 'The generated replacement source did not open.'
}
function CodecMenu {
    Focus
    [PlayerReviewWindows]::MenuCommand($window,$proc.Id,109)
    WaitFor { $null -ne [FolderNavigationMenu]::Read($proc.Id,310) } 'The ordinary decoder menu did not open.'
}
function VerifyDecodeChoice([int]$id) {
    CodecMenu
    try {
        $row=[FolderNavigationMenu]::Read($proc.Id,$id)
        if(!$row -or !$row.Checked){throw 'The expected decode preference is not checked.'}
    } finally {
        [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
        WaitFor { $null -eq [FolderNavigationMenu]::Read($proc.Id,310) } 'The ordinary decoder menu did not dismiss.'
    }
}
function SelectDecodeChoice([int]$id) {
    CodecMenu
    WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,$id,$true)} 'The staged decoder choice could not be activated.'
    WaitFor { $null -eq [FolderNavigationMenu]::Read($proc.Id,310) } 'The decoder choice did not finish.'
}
function RunCase([string]$id,[scriptblock]$act) {
    if($Only -and $id -ne 'SOURCE-INTEGRITY' -and $id -cnotin $Only.Split(',')){return}
    try {
        if($id -ne 'SOURCE-INTEGRITY'){CloseOwned; Launch}
        if($id -eq 'ORACLE-BASELINE') {
            $report.initialDecoder=[PlayerReviewWindows]::ButtonName($window,$proc.Id,109)
            if($SoftwareControl){
                VerifyDecodeChoice 310
                $report.softwareControl=[ordered]@{automaticBefore=$true;activeSoftware=$false;restored=$false}
                SelectDecodeChoice 312
                WaitFor { [PlayerReviewWindows]::ButtonName($window,$proc.Id,109) -match 'S/W' } 'The actual decoder did not become software.'
                VerifyDecodeChoice 312
                $report.softwareControl.activeSoftware=$true
                StableStart
            }
        }
        & $act
        $cases.Add([ordered]@{id=$id;status='PASS'}); Write-Host "$id PASS"
    }
    catch {
        $why=$_.Exception.GetBaseException().Message
        $caption=''; $frame=-1; $transport=''; $stack=@([regex]::Matches($_.ScriptStackTrace,'line (\d+)')|ForEach-Object {$_.Groups[1].Value})
        try {$caption=Label; $frame=Picture; $transport=[PlayerReviewWindows]::ButtonName($window,$proc.Id,103)} catch {}
        $record=[ordered]@{id=$id;status='FAIL';error=$why;line=$_.InvocationInfo.ScriptLineNumber;stack=$stack;transport=$transport;lastFrame=$frame;range=$caption}
        $cases.Add($record)
        Write-Host "$id FAIL $why"
        if($ObserveStallSeconds -gt 0 -and $id -ne 'SOURCE-INTEGRITY') {
            $watch=[Diagnostics.Stopwatch]::StartNew(); $previous=''; $changes=[Collections.Generic.List[object]]::new()
            $record.noInputObservation=[ordered]@{seconds=$ObserveStallSeconds;changes=$changes;actualMs=0}
            do {
                try {
                    $button=[PlayerReviewWindows]::ButtonName($window,$proc.Id,103)
                    $rail=[PlayerReviewWindows]::Position($window,$proc.Id)
                    $rgb=[SeekPreviewWindows]::Color($window,$proc.Id,$false)
                    $key="$button $rail $rgb"
                    if($key -cne $previous){$changes.Add([ordered]@{ms=$watch.ElapsedMilliseconds;transport=$button;railPermille=$rail;visibleFrame=[RangeReviewWindows]::Identify($rgb,$palette)});$previous=$key}
                } catch {$changes.Add([ordered]@{ms=$watch.ElapsedMilliseconds;error=$_.Exception.GetBaseException().Message});break}
                Start-Sleep -Milliseconds 150
            } while($watch.Elapsed.TotalSeconds -lt $ObserveStallSeconds)
            $record.noInputObservation.actualMs=$watch.ElapsedMilliseconds
        }
        if($proc -and !$proc.HasExited){try{[PlayerReviewWindows]::DismissMenu($window,$proc.Id)}catch{}}
    } finally {
        if($id -eq 'ORACLE-BASELINE' -and $SoftwareControl -and $report.Contains('softwareControl')){
            try {
                SelectDecodeChoice 310; VerifyDecodeChoice 310
                WaitFor { [PlayerReviewWindows]::ButtonName($window,$proc.Id,109) -match 'H/W|S/W' } 'Restored preference has no active decoder.'
                $report.softwareControl.restored=$true
                $report.softwareControl.restoredBadge=[PlayerReviewWindows]::ButtonName($window,$proc.Id,109)
            } catch {$cases.Add([ordered]@{id='RESTORE-DECODE-PREFERENCE';status='FAIL';error=$_.Exception.GetBaseException().Message})}
        }
    }
}
function OpenRangeMenu {
    Focus
    [FolderNavigationMenu]::Open($window,$proc.Id)
    WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$true,'Review range')} 'Review range submenu did not open.'
    WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,418)} 'The range menu did not expose its commands.'
}
function Sample([string]$action,[int]$id) {
    $samples.Add([ordered]@{action=$action;frame=$id;referencePTS=$frames[$id].pts_time;observedRGB=[SeekPreviewWindows]::Color($window,$proc.Id,$false);range=(Label)})
}
function ObserveFinalInterval([int]$deadline) {
    $watch=[Diagnostics.Stopwatch]::StartNew(); $last=0; $previous=22; $counts=@(0,0); $maxGap=0
    $events=[Collections.Generic.List[object]]::new()
    $wraps=0
    while($wraps -lt 2 -and $watch.ElapsedMilliseconds -lt $deadline) {
        $id=Picture; $now=$watch.ElapsedMilliseconds
        if($id -ne 22 -and $id -ne 23){throw "End-of-file loop showed unexpected frame $id."}
        $maxGap=[Math]::Max([long]$maxGap,([long]$now-$last)); $last=$now
        $counts[$id-22]++
        if($previous -ne $id) {
            $events.Add([ordered]@{id=$id;ms=$now})
            if($previous -eq 23){$wraps++}
        }
        $previous=$id
    }
    return [ordered]@{observedWrapsIncludingLastPicture=$wraps;picture22Samples=$counts[0];picture23Samples=$counts[1];maxPollGapMs=$maxGap;elapsedMs=$watch.ElapsedMilliseconds;transitions=$events}
}
try {
    Add-Type -Path (Join-Path $PSScriptRoot 'RangeReviewWindows.cs')
    Fixtures
    if($PrepareOnly){Write-Phase0Json (Join-Path $run 'fixtures.json') $report; return $run}
    Add-Type -Path (Join-Path $PSScriptRoot 'PlayerReviewWindows.cs')
    Add-Type -Path (Join-Path $PSScriptRoot 'SeekPreviewWindows.cs')
    Add-Type -Path (Join-Path $PSScriptRoot 'FolderNavigationMenu.cs') -ReferencedAssemblies 'System.Drawing.dll'
    Add-Type -AssemblyName UIAutomationTypes,UIAutomationClient
    [void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
    $exe=(Get-Phase0LocalItem $Executable).FullName
    $report.playerSha256=(Get-FileHash -LiteralPath $exe).Hash
    $report.runtimeSha256=(Get-FileHash -LiteralPath (Join-Path (Split-Path -Parent $exe) 'runtime/mpv.exe')).Hash
    RunCase 'ORACLE-BASELINE' {
        for($i=0;$i -lt 4;$i++){ExpectPicture $i; Sample 'step oracle' $i; PressStep $i}
        PressStep 4 -1
        Sample 'backstep oracle' 3
        if((Label) -ne 'Seek'){throw 'The new-source seek control has an unexpected accessible label.'}
    }
    if(!$BaselinePixels) {
        if($Only -and @($Only.Split(',') | Where-Object {$_ -in 'CAPTION-POINTER','CAPTION-KEYBOARD','CAPTION-RESERVED'}).Count){
            $guideCases=Join-Path $PSScriptRoot 'SystemCaptionGuidanceCases.ps1'
            $report.observers['SystemCaptionGuidanceCases.ps1']=(Get-FileHash -LiteralPath $guideCases).Hash
            $report.observers['CaptionGuidanceWindows.cs']=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'CaptionGuidanceWindows.cs')).Hash
            $report.captionContract=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/LOCAL-SYSTEM-CAPTIONS.md')).Hash
            . $guideCases
        }
        if($Only -and @($Only.Split(',') | Where-Object {$_ -in 'TEXT-PICK','TEXT-VTT','TEXT-STYLES','TEXT-SOURCE','TEXT-INPUT'}).Count){
            $textCases=Join-Path $PSScriptRoot 'ManualTextSubtitleCases.ps1'
            $report.observers['ManualTextSubtitleCases.ps1']=(Get-FileHash -LiteralPath $textCases).Hash
            $report.observers['TextSubtitlePixels.cs']=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'TextSubtitlePixels.cs')).Hash
            $report.textContract=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/LOCAL-MANUAL-TEXT-SUBTITLES.md')).Hash
            . $textCases
        }
        if($Only -and @($Only.Split(',') | Where-Object {$_ -in 'POS-MENU','POS-SRT','POS-ASS','POS-BOUNDS'}).Count){
            $positionCases=Join-Path $PSScriptRoot 'SubtitlePositionCases.ps1'
            foreach($observer in 'SubtitlePositionCases.ps1','TextSubtitlePixels.cs','AspectReviewWindows.cs','CaptionGuidanceWindows.cs','InspectorWindows.cs'){
                $report.observers[$observer]=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $observer)).Hash
            }
            $report.positionContract=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/LOCAL-SUBTITLE-POSITION.md')).Hash
            . $positionCases
        }
        $recoveryCases=@('RECOVER-PLAY','RECOVER-REJECT','RECOVER-LIFETIME','RECOVER-TIME')
        $runRecovery=$Only -and @($Only.Split(',') | Where-Object {$_ -in $recoveryCases}).Count -gt 0
        $runProgress=$Only -and @($Only.Split(',') | Where-Object {$_ -like 'PROGRESS-*'}).Count -gt 0
        if($runRecovery -or $runProgress -or ($Only -and @($Only.Split(',') | Where-Object {$_ -in 'DIRECT-ENTRY','DIRECT-HTTP','DIRECT-REJECT','DIRECT-REDIRECT','DIRECT-BOUNDS','DIRECT-CANCEL','DIRECT-PRIVACY'}).Count)){
            foreach($observer in 'DirectUrlCases.ps1','DirectUrlLoopback.cs','DirectUrlWindows.cs','CaptionGuidanceWindows.cs','InspectorWindows.cs'){
                $report.observers[$observer]=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $observer)).Hash
            }
            $report.urlContract=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/LOCAL-DIRECT-URL.md')).Hash
            . (Join-Path $PSScriptRoot 'DirectUrlCases.ps1')
            if($runRecovery){
                foreach($observer in 'DirectUrlRecoveryCases.ps1','DirectUrlRecoveryLoopback.cs'){
                    $report.observers[$observer]=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $observer)).Hash
                }
                $report.recoveryContract=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/LOCAL-DIRECT-URL-RECOVERY.md')).Hash
                . (Join-Path $PSScriptRoot 'DirectUrlRecoveryCases.ps1')
            }
            if($runProgress){
                foreach($observer in 'DirectUrlProgressiveCases.ps1','DirectUrlRecoveryLoopback.cs'){
                    $report.observers[$observer]=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $observer)).Hash
                }
                $report.progressiveContract=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/LOCAL-DIRECT-URL-PROGRESSIVE.md')).Hash
                . (Join-Path $PSScriptRoot 'DirectUrlProgressiveCases.ps1')
            }
        }
        if($Only -and @($Only.Split(',') | Where-Object {$_ -in 'INFO-KEYS','INFO-MEDIA','INFO-PRESETS'}).Count){
            $infoCases=Join-Path $PSScriptRoot 'InspectorCases.ps1'
            $report.observers['InspectorCases.ps1']=(Get-FileHash $infoCases).Hash
            $report.observers['InspectorWindows.cs']=(Get-FileHash (Join-Path $PSScriptRoot 'InspectorWindows.cs')).Hash
            $report.infoContract=(Get-FileHash (Join-Path $PSScriptRoot '../acceptance/LOCAL-INSPECTOR.md')).Hash
            $report.capsContract=(Get-FileHash (Join-Path $PSScriptRoot '../acceptance/LOCAL-INSPECTOR-CAPS-LOCK.md')).Hash
            . $infoCases
        }
        if($Only -and 'RESUME-SETTINGS' -cin $Only.Split(',')){
            $resumeCases=Join-Path $PSScriptRoot 'ResumeSettingsCases.ps1'
            $report.observers['ResumeSettingsCases.ps1']=(Get-FileHash -LiteralPath $resumeCases).Hash
            $report.resumeContract=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/LOCAL-RESUME.md')).Hash
            . $resumeCases
        }
        if($Only -and @($Only.Split(',') | Where-Object {$_ -in 'AUDIO-REFERENCE','AUDIO-TRACK','AUDIO-DELAY','AUDIO-SOURCE'}).Count) {
            $audioCases=Join-Path $PSScriptRoot 'AudioTrackCases.ps1'
            $report.observers['AudioTrackCases.ps1']=(Get-FileHash -LiteralPath $audioCases).Hash
            $report.audioContract=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/LOCAL-AUDIO-TRACKS.md')).Hash
            . $audioCases
        }
        if($Only -and @($Only.Split(',') | Where-Object {$_ -in 'SIDECAR-REFERENCE','SIDECAR-MATCH','SIDECAR-PRECEDENCE','SIDECAR-SOURCE','SIDECAR-INPUT','SIDECAR-RELOAD'}).Count) {
            $sidecarCases=Join-Path $PSScriptRoot 'SrtSidecarCases.ps1'
            $report.observers['SrtSidecarCases.ps1']=(Get-FileHash -LiteralPath $sidecarCases).Hash
            $report.sidecarContract=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/LOCAL-SRT-SIDECAR.md')).Hash
            . $sidecarCases
        }
        if($Only -and @($Only.Split(',') | Where-Object {$_ -in 'HISTORY-KEYS','HISTORY-BRANCH','HISTORY-SCRUB','HISTORY-SOURCE'}).Count) {
            $historyCases=Join-Path $PSScriptRoot 'SeekHistoryCases.ps1'
            $report.observers['SeekHistoryCases.ps1']=(Get-FileHash -LiteralPath $historyCases).Hash
            $report.seekHistoryContract=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/LOCAL-SEEK-HISTORY.md')).Hash
            . $historyCases
        }
        if($Only -and @($Only.Split(',') | Where-Object {$_ -in 'STEP-SLOW','STEP-MARK','STEP-CANCEL'}).Count) {
            $reviewSteps=Join-Path $PSScriptRoot 'ReviewStepCases.ps1'
            $report.observers['ReviewStepCases.ps1']=(Get-FileHash -LiteralPath $reviewSteps).Hash
            $report.reviewStepContract=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/LOCAL-REVIEW-STEP.md')).Hash
            . $reviewSteps
        }
        RunCase 'PTS-PICTURE' {
            StableStart
            Key 0x41; ExpectRange 0 -1 $false; Sample 'A at start' 0
            $prior=0
            foreach($fraction in .394,.732) {
                $ratio=SeekBetween $fraction
                $requested=$ratio*[double]::Parse($report.fixture.duration,$clockFormat)
                $nearest=($frames | ForEach-Object {[Math]::Abs([double]::Parse($_.pts_time,$clockFormat)-$requested)} | Measure-Object -Minimum).Minimum
                if ($nearest -le .012){throw 'The generated seek target did not fall sufficiently far between frame boundaries.'}
                WaitFor { $seen=Picture; $seen -ge 0 -and $seen -ne $prior } 'The seek did not present a different identifiable picture.'
                $id=Picture
                ExpectPicture $id
                Key 0x49; ExpectRange $id -1 $false; Sample ("I after seek to "+$requested.ToString('0.0000',$clockFormat)+' s') $id
                PressStep $id; Key 0x4f; ExpectRange $id ($id+1) $false; Sample 'O after forward step' ($id+1)
                PressStep ($id+1) -1; Key 0x41; ExpectRange $id ($id+1) $false; Sample 'A after backward step' $id
                Key 0x4c 1; ExpectRange -1 -1 $false; $prior=$id
            }
        }
        RunCase 'PTS-TRANSITION' {
            $errorsSeen=[Collections.Generic.List[object]]::new()
            $rapid=[ordered]@{requestedProcesses=$TransitionTrials;freshStarts=0;keyPairs=0;refused=0;samePictureBrackets=0;errors=$errorsSeen}
            $report.rapidTransition=$rapid
            for($trial=1;$trial -le $TransitionTrials;$trial++) {
                try {
                    if($trial -gt 1){CloseOwned; Launch}
                    $rapid.freshStarts++
                    Key 0x4c 1; StableStart
                    for($i=0;$i -lt 4;$i++) {
                        Key 0x4c 1; ExpectRange -1 -1 $false
                        $watch=[Diagnostics.Stopwatch]::StartNew()
                        Key 0xbe
                        $color1=[SeekPreviewWindows]::Color($window,$proc.Id,$false)
                        $before=[RangeReviewWindows]::Identify($color1,$palette)
                        $beforeMs=$watch.Elapsed.TotalMilliseconds
                        Key 0x49
                        $sentMs=$watch.Elapsed.TotalMilliseconds
                        $color2=[SeekPreviewWindows]::Color($window,$proc.Id,$false)
                        $after=[RangeReviewWindows]::Identify($color2,$palette)
                        $afterMs=$watch.Elapsed.TotalMilliseconds
                        $rapid.keyPairs++
                        $observation=[ordered]@{action='I immediately after pending step';trial=$trial;from=$i;before=$before;after=$after;rgbBefore=$color1;rgbAfter=$color2;beforeMs=[Math]::Round($beforeMs,2);inputSentMs=[Math]::Round($sentMs,2);afterMs=[Math]::Round($afterMs,2);range='';status='FAIL'}
                        $samples.Add($observation)
                        if($before -lt 0 -or $after -lt 0){throw 'One of the visible frame colors could not be identified.'}
                        if($before -eq $after){$rapid.samePictureBrackets++}
                        ExpectPicture ($i+1)
                        Start-Sleep -Milliseconds 200
                        $label=Label; $observation.range=$label
                        $allowed=@('Seek',(RangeText $before -1 $false),(RangeText $after -1 $false))
                        if($label -cnotin $allowed){throw "Step and marker disagreed with the observable pictures $before / $after (label $label)."}
                        if($label -ceq 'Seek'){$rapid.refused++}
                        $observation.status='PASS'
                    }
                } catch {
                    $why=$_.Exception.GetBaseException().Message
                    $failure=[ordered]@{trial=$trial;error=$why;stack=@([regex]::Matches($_.ScriptStackTrace,'line (\d+)')|ForEach-Object {$_.Groups[1].Value})}
                    try {
                        $failure.focus=[RangeReviewWindows]::FocusState($window,$proc.Id)
                        $failure.transport=[PlayerReviewWindows]::ButtonName($window,$proc.Id,103)
                        $failure.railPermille=[PlayerReviewWindows]::Position($window,$proc.Id)
                        $failure.range=Label
                        $failure.pixel=[SeekPreviewWindows]::Color($window,$proc.Id,$false)
                        $failure.visibleFrame=[RangeReviewWindows]::Identify($failure.pixel,$palette)
                    } catch {}
                    $errorsSeen.Add($failure)
                    Write-Host "PTS-TRANSITION trial $trial FAIL $why"
                }
            }
            if($errorsSeen.Count -or $rapid.keyPairs -ne 4*$TransitionTrials){throw "Rapid marker trials failed ($($rapid.keyPairs) presses on $($rapid.freshStarts) launches)."}
        }
        RunCase 'RANGE-MOVING-GUARD' {
            Key 0x4c 1; StableStart
            Key 0x49; ExpectRange 0 -1 $false
            Key 0x20
            $last=-1
            foreach($keyCode in 0x41,0x42,0x49,0x4f) {
                $seen=@{id=-1}
                WaitFor { $seen.id=Picture; $seen.id -ge 1 -and $seen.id -gt $last } 'No distinct moving picture was visible.'
                $id=$seen.id
                if((Picture) -ne $id){throw 'Moving source frame was ambiguous before key-down.'}
                Key $keyCode
                $after=Picture
                if($after -ne $id){throw 'The observer could not bracket key-down within one visible frame.'}
                ExpectRange 0 -1 $false
                $samples.Add([ordered]@{action=([char]$keyCode).ToString()+' during playback';before=$id;after=$after;referencePTS=$frames[$id].pts_time;range=(Label)})
                $last=$id
            }
            WaitFor {(Picture) -gt $last} 'Playback did not continue past the rejected commands.'
            OpenRangeMenu
            $explanation=[FolderNavigationMenu]::ReadLabel($proc.Id,'Pause to set a frame marker.')
            if(!$explanation -or $explanation.Text -cne 'Pause to set a frame marker.'){throw 'The visible range menu did not explain how to set a frame marker.'}
            foreach($command in 410,411,414,415){if(([FolderNavigationMenu]::Read($proc.Id,$command)).Enabled){throw 'A frame-marking command was still enabled while playing.'}}
            $report.movingFrameMarking=[ordered]@{status='BLOCKED';reason='Pinned player offers frame marking while paused. Four ordinary marker keys left the stored range intact while the visible video advanced.';visibleReason=$explanation.Text}
            [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
            WaitFor { $null -eq [FolderNavigationMenu]::Read($proc.Id,418) } 'The observed range popup did not dismiss.'
            Key 0x4b
        }
        RunCase 'RANGE-EDIT' {
            Key 0x4c 1; StableStart; PressStep 0
            Key 0x42; ExpectRange -1 1 $false
            Key 0x41; ExpectRange 1 1 $false
            PressStep 1; Key 0x42; ExpectRange 1 2 $true
            Key 0x42 2; ExpectRange 1 2 $false
            Key 0x4f 2; ExpectPicture 2
            PressStep 2; Key 0x4f; ExpectRange 1 3 $false
            Key 0x49 2; ExpectPicture 1
            Key 0x4f 2; ExpectPicture 3
            Key 0x49 2; ExpectPicture 1
            Key 0x42 2; ExpectRange 1 3 $true
            PressStep 1; Key 0x49; ExpectRange 2 3 $true
            Sample 'I after stepping an enabled range' 2
            Key 0x4f; ExpectRange 2 2 $false
            Sample 'O suspends equal range' 2
            Key 0x24; ExpectPicture 0; Key 0x4f; ExpectRange 2 0 $false
            Key 0x4c 1; ExpectRange -1 -1 $false
        }
        RunCase 'RANGE-LOOP' {
            Key 0x4c 1; StableStart; PressStep 0; Key 0x49; ExpectRange 1 -1 $false
            PressStep 1; PressStep 2; Key 0x42; ExpectRange 1 3 $true
            Key 0x49 2; ExpectPicture 1
            Key 0x20
            $watch=[Diagnostics.Stopwatch]::StartNew()
            $n=0; $prev=1; $last=0; $largestGap=0; $observed=0
            $deadline=4000+$Cycles*2000
            try {
                while($n -lt $Cycles -and $watch.ElapsedMilliseconds -lt $deadline) {
                    $id=Picture
                    $now=$watch.ElapsedMilliseconds
                    $largestGap=[Math]::Max([long]$largestGap,([long]$now-$last))
                    $last=$now
                    if($id -ne 1 -and $id -ne 2){throw "Observed frame $id outside [1,3) on cycle $n."}
                    if($prev -eq 2 -and $id -eq 1){$n++}
                    $prev=$id; $observed++
                    Start-Sleep -Milliseconds 12
                }
            } finally {
                $report.loop=[ordered]@{completed=$n;requested=$Cycles;observations=$observed;maxPollGapMs=$largestGap;elapsedMs=$watch.ElapsedMilliseconds;permittedFrames=@(1,2);outFrame=3}
            }
            if($n -ne $Cycles -or $largestGap -ge 180){throw 'Loop count or sampling coverage was insufficient.'}
            Key 0x42 2; ExpectRange 1 3 $false
            WaitFor {(Picture) -ge 3} 'Disabling did not release playback beyond the out-point.'
            Key 0x4b
        }
        RunCase 'PTS-FINAL-PICTURE' {
            Key 0x4c 1; StableStart; PressStep 0; Key 0x49; ExpectRange 1 -1 $false
            [void](SeekBetween .985)
            WaitFor {(Picture) -ge 22} 'The near-end seek did not reach an identifiable picture.'
            if((Picture) -eq 22) {PressStep 22}
            ExpectPicture 23
            Key 0x4f; Start-Sleep -Milliseconds 450
            $lastLabel=Label; $cue=[PlayerReviewWindows]::ButtonName($window,$proc.Id,103)
            $report.lastOrdinaryPicture=[ordered]@{visibleFrame=23;referencePts=$frames[23].pts_time;transport=$cue;range=$lastLabel}
            if($lastLabel -ceq (RangeText 1 23 $false)){$report.lastOrdinaryPicture.status='PASS'}
            elseif($cue -eq 'Replay' -and $lastLabel -ceq (RangeText 1 -1 $false)){$report.lastOrdinaryPicture.status='BLOCKED';$report.lastOrdinaryPicture.reason='Backend reported end of file while retaining the last picture.'}
            else{throw 'An ordinary last-picture marker neither matched the actual frame nor received a verifiable EOF guard.'}
        }
        RunCase 'RANGE-MENU-EOS' {
            StableStart; PressStep 0; Key 0x49; ExpectRange 1 -1 $false
            [void](SeekBetween .94)
            WaitFor {(Picture) -ge 21} 'The near-end seek did not reach an identifiable picture.'
            if((Picture) -eq 21){PressStep 21}
            ExpectPicture 22
            Key 0x4f; ExpectRange 1 22 $false
            $rail=[Windows.Automation.AutomationElement]::FromHandle([RangeReviewWindows]::SeekRail($window,$proc.Id))
            if($rail.Current.Name -cne (RangeText 1 22 $false) -or $rail.Current.ControlType -ne [Windows.Automation.ControlType]::Slider){throw 'The system UI Automation slider did not expose the observed range.'}
            $report.seekAutomationName=$rail.Current.Name
            OpenRangeMenu
            $a=[FolderNavigationMenu]::ReadLabel($proc.Id,'In   ')
            $b=[FolderNavigationMenu]::ReadLabel($proc.Id,'Out   ')
            $duration=[FolderNavigationMenu]::ReadLabel($proc.Id,'Duration   ')
            $toggle=[FolderNavigationMenu]::Read($proc.Id,412)
            if($a.Text -cne 'In   00:00.360' -or $b.Text -cne 'Out   00:09.800' -or $duration.Text -cne 'Duration   00:09.440' -or $toggle.Checked){throw 'Visible range labels or toggle state did not match the independently observed frames.'}
            WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,418,$true)} 'The visible end-of-video command did not activate.'
            $end=[TimeSpan]::FromSeconds([double]::Parse($report.fixture.duration,$clockFormat)).ToString('mm\:ss\.fff',$clockFormat)
            $expected='Seek, In 00:00.360, Out '+$end+' (end of file), Loop off'
            WaitFor {(Label) -ceq $expected} ('The chosen end of file did not match the container duration '+$end)
            if($end -eq (MarkTime 23)){throw 'This fixture cannot distinguish last-frame PTS from end-of-media.'}
            $samples.Add([ordered]@{action='Menu selects exclusive end of media';lastFrame=23;lastFramePts=$frames[23].pts_time;containerEnd=$report.fixture.duration;range=(Label)})
            ExpectPicture 22
            Key 0x49
            $lastSpan='Seek, In '+(MarkTime 22)+', Out '+$end+' (end of file), Loop '
            WaitFor {(Label) -ceq ($lastSpan+'off')} 'Could not set the last two pictures as an end-of-file range.'
            Key 0x42 2; WaitFor {(Label) -ceq ($lastSpan+'on')} 'The last-frame range could not be enabled.'
            Key 0x20
            $report.finalFrameLoop=[ordered]@{normal=(ObserveFinalInterval 7500)}
            for($speedStep=0;$speedStep -lt 8;$speedStep++){Key 0xdb; Start-Sleep -Milliseconds 75}
            $dock=$false
            WaitFor {([PlayerReviewWindows]::VisibleRate($window,$proc.Id,[ref]$dock)) -ceq ('Playback speed 0.2'+[char]0xd7)} 'Unable to verify slow playback.'
            $report.finalFrameLoop.slow=ObserveFinalInterval 14000
            if($report.finalFrameLoop.normal.observedWrapsIncludingLastPicture -lt 2 -or $report.finalFrameLoop.slow.observedWrapsIncludingLastPicture -lt 2){throw 'The explicit end-of-file interval did not visibly include the last picture and wrap twice at both tested speeds.'}
            Key 0x4b
        }
        RunCase 'PTS-AUDIO-TAIL' {
            OpenFile $tail 'Generated audio tail'
            StableStart; ExpectRange -1 -1 $false
            Key 0x49; ExpectRange 0 -1 $false
            $ratio=SeekBetween .82
            WaitFor { [PlayerReviewWindows]::Position($window,$proc.Id) -gt 750 } 'The paused seek did not reach the independently measured audio tail.'
            Start-Sleep -Milliseconds 300
            $picture=Picture
            Key 0x49; Start-Sleep -Milliseconds 350
            $afterIn=Label
            if($afterIn -ceq (RangeText 23 -1 $false) -and $picture -eq 23){$inPoint=23}
            elseif($afterIn -ceq (RangeText 0 -1 $false)){$inPoint=0}
            else{throw "A paused audio tail became an unproved In marker: $afterIn"}
            Key 0x4f; Start-Sleep -Milliseconds 350
            $afterOut=Label
            if($afterOut -cne (RangeText $inPoint -1 $false) -and !($picture -eq 23 -and $afterOut -ceq (RangeText $inPoint 23 $false))){throw "A paused audio tail became an unproved Out marker: $afterOut"}
            $report.audioTail.observation=[ordered]@{requestedFraction=$ratio;railPermille=[PlayerReviewWindows]::Position($window,$proc.Id);visibleFrame=$picture;lastPresentation=$frames[23].pts_time;afterIn=$afterIn;afterOut=$afterOut}
        }
        RunCase 'RANGE-SOURCE' {
            StableStart; Key 0x4c 1; PressStep 0; Key 0x49; ExpectRange 1 -1 $false
            OpenFile $second 'second-source'
            ExpectRange -1 -1 $false; Key 0x41; Start-Sleep -Milliseconds 200; ExpectRange -1 -1 $false
            Key 0x57 3; ExpectRange -1 -1 $false
            Key 0x42; Start-Sleep -Milliseconds 100; ExpectRange -1 -1 $false
        }
        RunCase 'RANGE-FRACTIONAL' {
            OpenFile $fractional 'Generated fractional frame identity'
            $basePalette=$script:palette; $baseFrames=$script:frames
            $script:palette=$fracPalette; $script:frames=$fracFrames
            try {
                StableStart; PressStep 0; Key 0x49; ExpectRange 1 -1 $false
                PressStep 1; PressStep 2; PressStep 3
                Key 0x42; ExpectRange 1 4 $true
                Key 0x49 2; ExpectPicture 1; Key 0x20
                $watch=[Diagnostics.Stopwatch]::StartNew()
                $n=0; $prev=1; $observed=0; $maxGap=0; $last=0
                try {
                    while($n -lt 6 -and $watch.ElapsedMilliseconds -lt 14000) {
                        $id=Picture; $now=$watch.ElapsedMilliseconds
                        $maxGap=[Math]::Max([long]$maxGap,([long]$now-$last)); $last=$now; $observed++
                        if($id -lt 1 -or $id -gt 3){throw "Fractional exclusive out leaked frame $id at cycle $n."}
                        if($id -ne $prev) {
                            if(($prev -eq 3 -and $id -ne 1) -or ($prev -lt 3 -and $id -ne $prev+1)){throw 'Fractional loop skipped an expected interior picture.'}
                            if($prev -eq 3){$n++}
                        }
                        $prev=$id; Start-Sleep -Milliseconds 12
                    }
                } finally {$report.fractional.observation=[ordered]@{cycles=$n;expectedSequence=@(1,2,3);excludedFrame=4;samples=$observed;maxPollGapMs=$maxGap;elapsedMs=$watch.ElapsedMilliseconds}}
                if($n -lt 6 -or $maxGap -ge 166){throw 'Fractional exclusive range lacked sufficient complete visual cycles.'}
                Key 0x4b
            } finally {$script:palette=$basePalette; $script:frames=$baseFrames}
        }
        RunCase 'PTS-UNINDEXED-MOVIE' {
            OpenFile $unindexed 'Generated unindexed Matroska'
            StableStart; PressStep 0
            Key 0x49; Start-Sleep -Milliseconds 450; ExpectRange -1 -1 $false
            [void](SeekBetween .65)
            WaitFor {(Picture) -gt 8} 'The unindexed movie could not seek to a distinct visible picture.'
            $seen=Picture; ExpectPicture $seen; Key 0x4f; Start-Sleep -Milliseconds 450; ExpectRange -1 -1 $false
            OpenRangeMenu
            $reason=[FolderNavigationMenu]::ReadLabel($proc.Id,'Frame marking needs a supported local MP4 video timing table.')
            if(!$reason){throw 'The menu did not explain the unsupported timing source.'}
            foreach($command in 410,411,414,415){if(([FolderNavigationMenu]::Read($proc.Id,$command)).Enabled){throw 'A frame mark remained enabled on this unsupported movie.'}}
            $report.matroska.qualifiedControls=[ordered]@{inRejected=$true;outRejected=$true;visibleFrameAfterSeek=$seen;visibleReason=$reason.Text}
            [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
            WaitFor { $null -eq [FolderNavigationMenu]::Read($proc.Id,418) } 'The unsupported source popup did not dismiss.'
            Key 0x20
            WaitFor {(Picture) -gt $seen} 'Playback did not progress on the unindexed source after rejected markers.'
        }
        RunCase 'PTS-HEVC' {
            OpenFile $hevc 'Generated HEVC timing'
            $basePalette=$script:palette; $baseFrames=$script:frames
            $script:palette=$hevcPalette; $script:frames=$hevcFrames
            try {
                StableStart; PressStep 0; Key 0x49; ExpectRange 1 -1 $false
                Sample 'I on generated hvc1' 1
                [void](SeekBetween .47)
                WaitFor {(Picture) -gt 4} 'HEVC did not present a different identifiable region.'
                $index=Picture; ExpectPicture $index; Key 0x4f; ExpectRange 1 $index $false
                Sample 'O after HEVC seek' $index
                $report.hevc.observation=[ordered]@{inTicks=$hevcFrames[1].pts;outTicks=$hevcFrames[$index].pts;inPicture=1;outPicture=$index;nativeRange=(Label)}
            } finally {$script:palette=$basePalette; $script:frames=$baseFrames}
        }
    }
    RunCase 'SOURCE-INTEGRITY' {
        if($VideoOnlyControl -and ((Get-FileHash -LiteralPath $controlMovie).Hash -ne $report.videoOnly.sha256 -or (Get-Item -LiteralPath $controlMovie).LastWriteTimeUtc.Ticks -ne $report.videoOnly.lastWrite)){throw 'The matched video-only source changed.'}
        if((Get-FileHash -LiteralPath $clip).Hash -ne $report.fixture.sha256 -or (Get-Item -LiteralPath $clip).LastWriteTimeUtc.Ticks -ne $report.fixture.lastWrite -or (Get-FileHash -LiteralPath $second).Hash -ne $report.fixture.audioControlSha256 -or (Get-Item -LiteralPath $second).LastWriteTimeUtc.Ticks -ne $report.fixture.audioControlLastWrite){throw 'Generated source bytes or last-write times changed.'}
        if((Get-FileHash -LiteralPath $tail).Hash -ne $report.audioTail.sha256 -or (Get-Item -LiteralPath $tail).LastWriteTimeUtc.Ticks -ne $report.audioTail.lastWrite){throw 'The generated audio-tail source changed.'}
        if((Get-FileHash -LiteralPath $fractional).Hash -ne $report.fractional.sha256 -or (Get-Item -LiteralPath $fractional).LastWriteTimeUtc.Ticks -ne $report.fractional.lastWrite){throw 'The generated fractional-time source changed.'}
        if((Get-FileHash -LiteralPath $unindexed).Hash -ne $report.matroska.sha256 -or (Get-Item -LiteralPath $unindexed).LastWriteTimeUtc.Ticks -ne $report.matroska.lastWrite){throw 'The generated Matroska source changed.'}
        if((Get-FileHash -LiteralPath $hevc).Hash -ne $report.hevc.sha256 -or (Get-Item -LiteralPath $hevc).LastWriteTimeUtc.Ticks -ne $report.hevc.lastWrite){throw 'The generated HEVC source changed.'}
    }
} finally {
    try {CloseOwned} finally {
        foreach($handle in $tools.Values){$handle.Dispose()}
        if(!$PrepareOnly){Write-Phase0Json (Join-Path $run 'result.json') $report; Write-Output $run}
    }
}
if(@($cases|Where-Object status -ne 'PASS').Count){throw 'Generated range observations failed. See the private result.json.'}
if($Only){foreach($requested in $Only.Split(',')){if($requested -cnotin $cases.id){throw ('The requested case was not executed: '+$requested)}}}
