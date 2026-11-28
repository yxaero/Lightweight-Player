#requires -Version 5.1
[CmdletBinding()]
param(
    [string]$Executable,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [string]$NativeControl,
    [switch]$AudioClockControl,
    [ValidateSet('REPEAT-CONTROL','REPEAT-EOF','REPEAT-RANGE','REPEAT-SOURCE','REPEAT-AUDIO','REPEAT-FAILURE')]
    [string[]]$Only
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'local-file-repeat'
$tools=Open-Phase0Tools $BinDirectory
$video=Join-Path $run 'repeat-colors.mp4'
$audio=Join-Path $run 'repeat-silence.wav'
$paletteFile=Join-Path $run 'colors.rgb'
$cases=[Collections.Generic.List[object]]::new()
$report=[ordered]@{test='local-file-repeat';utc=[DateTime]::UtcNow.ToString('o');windows=[Environment]::OSVersion.Version.ToString();cases=$cases}
$report.observers=[ordered]@{}
foreach($file in 'Test-LocalFileRepeat.ps1','RangeReviewWindows.cs','PlayerReviewWindows.cs','SeekPreviewWindows.cs','FolderNavigationMenu.cs','RepeatTimeoutControl.cs'){
    $report.observers[$file]=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $file)).Hash
}
$proc=$null
$window=[IntPtr]::Zero
function Generate {
    $colors='c62443','329136','334cba','e6c723','26a2be','a440a0'
    $filter='color=c=black:s=384x216:r=2:d=3'
    for($i=0;$i -lt $colors.Count;$i++) {
        $filter+=",drawbox=w=iw:h=ih:color=0x$($colors[$i]):t=fill:enable='eq(n,$i)'"
    }
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i',$filter,'-an','-c:v','libx264','-threads','2','-x264-params','bframes=0:keyint=1','-pix_fmt','yuv420p','-colorspace','bt470bg','-color_primaries','bt709','-color_trc','bt709','-color_range','tv','-metadata','title=Generated repeat colors',$video))
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i','anullsrc=r=48000:cl=mono:d=3','-c:a','pcm_s16le',$audio))
    $timeline=Invoke-Phase0Tool $tools['ffprobe.exe'].Name @('-v','error','-select_streams','v:0','-show_entries','frame=best_effort_timestamp_time','-of','json',$video) | ConvertFrom-Json
    if(($timeline.frames.best_effort_timestamp_time -join ',') -cne '0.000000,0.500000,1.000000,1.500000,2.000000,2.500000'){throw 'Unexpected generated presentation times.'}
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-i',$video,'-vf','scale=1:1:flags=area:in_color_matrix=bt601','-fps_mode','passthrough','-pix_fmt','rgb24','-f','rawvideo',$paletteFile))
    $script:palette=[IO.File]::ReadAllBytes($paletteFile)
    if($palette.Length -ne 18){throw 'Independent software decoder did not return six RGB references.'}
    for($i=0;$i -lt 6;$i++){
        if([RangeReviewWindows]::Identify([BitConverter]::ToString($palette,3*$i,3).Replace('-',''),$palette) -ne $i){throw 'Ambiguous color reference.'}
    }
    $report.paletteSha256=(Get-FileHash -LiteralPath $paletteFile).Hash
    $report.frameSeconds=$timeline.frames.best_effort_timestamp_time
    $report.inputs=SourceInventory
}
function SourceInventory {
    $files=[ordered]@{}
    foreach($path in $video,$audio) {
        $item=Get-Item -LiteralPath $path
        $files[$item.Name]=[ordered]@{sha256=(Get-FileHash -LiteralPath $path).Hash;lastWriteUtcTicks=$item.LastWriteTimeUtc.Ticks}
    }
    return $files
}
function ObserveNative {
    $item=Get-Phase0LocalItem $NativeControl
    $lock=Get-Content -LiteralPath (Join-Path $PSScriptRoot '../../scripts/stock-mpv-lock.json') -Raw | ConvertFrom-Json
    $handle=$item.Open('Open','Read','Read')
    try {
        $report.runtimeSha256=(Get-FileHash -InputStream $handle).Hash
        if($report.runtimeSha256 -cne $lock.exeSha256){throw 'Unexpected native control runtime.'}
        if($AudioClockControl){
            $observer=Join-Path $run 'generatedaudioclock.lua'
            $lua=@'
local clock, high, wraps, disabled, min, max = mp.get_time(), false, 0, false, nil, nil
mp.add_periodic_timer(0.03, function()
    local pts = mp.get_property_number("time-pos")
    if pts then
        min = math.min(min or pts, pts)
        max = math.max(max or pts, pts)
        if pts > 2.1 then high = true end
        if high and pts < 0.81 then high = false; wraps = wraps + 1 end
    end
    if wraps == 2 and not disabled then
        mp.set_property("loop-file","no")
        disabled = true
    end
    local eof = mp.get_property_native("eof-reached")
    if eof or mp.get_time() - clock > 12.5 then
        mp.msg.info(string.format("AUDIO_CLOCK %s %d %s %.4f %.4f",mp.get_property("current-ao","unavailable"),
                                   wraps,tostring(eof),min or -1,max or -1))
        mp.commandv("quit",0)
    end
end)
'@
            [IO.File]::WriteAllText($observer,$lua,[Text.UTF8Encoding]::new($false))
            $report.audioClock=[ordered]@{}
            foreach($driver in 'default','null'){
                $opts=@('--no-config','--ytdl=no','--load-scripts=no',('--script='+$observer),'--no-video','--audio-display=no','--keep-open=yes','--loop-file=inf','--terminal=yes','--input-terminal=no')
                if($driver -eq 'null'){$opts+='--ao=null'}
                $result=Invoke-Phase0Tool $handle.Name ($opts+@($audio)) 22000
                $match=[regex]::Match($result,'AUDIO_CLOCK (\S+) (\d+) (\S+) ([-\d.]+) ([-\d.]+)')
                if(!$match.Success){throw ('Missing native audio-clock observation for '+$driver)}
                $report.audioClock[$driver]=[ordered]@{driver=$match.Groups[1].Value;wraps=[int]$match.Groups[2].Value;eof=$match.Groups[3].Value;min=$match.Groups[4].Value;max=$match.Groups[5].Value}
            }
            if($report.audioClock['null'].wraps -ne 2 -or $report.audioClock['null'].eof -ne 'true'){throw 'The independent null-audio clock did not wrap twice and reach EOF.'}
            return
        }
        $pipeName='lp-repeat-control-'+[guid]::NewGuid().ToString('N')
        $start=[Diagnostics.ProcessStartInfo]::new()
        $start.FileName=$handle.Name
        $start.UseShellExecute=$false
        $start.CreateNoWindow=$true
        $start.Arguments='--no-config --load-scripts=no --ytdl=no --vo=null --ao=null --no-audio --keep-open=yes --pause --speed=2 --input-ipc-server=\\.\pipe\'+$pipeName+' "'+$video+'"'
        $child=[Diagnostics.Process]::Start($start)
        $pipe=[IO.Pipes.NamedPipeClientStream]::new('.',$pipeName,[IO.Pipes.PipeDirection]::InOut,[IO.Pipes.PipeOptions]::Asynchronous)
        try {
            $pipe.Connect(4000)
            $encoding=[Text.UTF8Encoding]::new($false)
            $reader=[IO.StreamReader]::new($pipe,$encoding,$false,4096,$true)
            $writer=[IO.StreamWriter]::new($pipe,$encoding,4096,$true)
            $writer.NewLine=[char]10
            $writer.AutoFlush=$true
            $sequence=@{id=0}
            function CallNative([object[]]$command){
                $sequence.id++
                $writer.WriteLine((ConvertTo-Json -Compress @{request_id=$sequence.id;command=$command}))
                $watch=[Diagnostics.Stopwatch]::StartNew()
                do {
                    $pending=$reader.ReadLineAsync()
                    if(!$pending.Wait(1500) -or $null -eq $pending.Result){throw 'The native command lost its finite response.'}
                    $obj=$pending.Result | ConvertFrom-Json
                    if($obj.request_id -eq $sequence.id){
                        if($obj.error -ne 'success'){throw ('Native command error: '+$obj.error)}
                        return $obj.data
                    }
                }while($watch.ElapsedMilliseconds -lt 2000)
                throw 'The native request ID was not returned before the deadline.'
            }
            $report.nativeReplies=[ordered]@{}
            $report.nativeReplies.initial=CallNative @('get_property','loop-file')
            [void](CallNative @('set_property','loop-file','inf'))
            $report.nativeReplies.enabled=CallNative @('get_property','loop-file')
            [void](CallNative @('set_property','pause',$false))
            $report.nativeRounds=[ordered]@{}
            foreach($phase in 'whole','range','wholeAfterRange'){
                $lower=0; $upper=2.5
                if($phase -ceq 'range'){
                    $lower=0.5; $upper=1.5
                    [void](CallNative @('set_property','ab-loop-a',0.5))
                    [void](CallNative @('set_property','ab-loop-b',1.9999995))
                    [void](CallNative @('seek',0.5,'absolute+exact'))
                }elseif($phase -ceq 'wholeAfterRange'){
                    [void](CallNative @('set_property','ab-loop-a','no'))
                    [void](CallNative @('set_property','ab-loop-b','no'))
                }
                $seen=[Collections.Generic.List[double]]::new()
                $report.nativeRounds[$phase]=$seen
                $watch=[Diagnostics.Stopwatch]::StartNew()
                $previous=-1; $wraps=0; $started=$false
                do {
                    $pts=CallNative @('get_property','time-pos')
                    if($null -ne $pts){
                        if($pts -eq $lower){$started=$true}
                        if($started -and $pts -ne $previous){
                            $seen.Add($pts)
                            if($pts -lt $lower -or $pts -gt $upper){throw ('Native loop showed an excluded position during '+$phase)}
                            if($previous -eq $upper -and $pts -eq $lower){$wraps++}
                            $previous=$pts
                        }
                    }
                    Start-Sleep -Milliseconds 15
                } while($wraps -lt 2 -and $watch.ElapsedMilliseconds -lt 9500)
                if($wraps -ne 2){throw ('Native two-wrap deadline expired during '+$phase)}
            }
            [void](CallNative @('set_property','loop-file','no'))
            $report.nativeReplies.disabled=CallNative @('get_property','loop-file')
            $watch=[Diagnostics.Stopwatch]::StartNew()
            do {
                $atEof=CallNative @('get_property','eof-reached')
                if(!$atEof){Start-Sleep -Milliseconds 35}
            }while(!$atEof -and $watch.ElapsedMilliseconds -lt 3500)
            if(!$atEof){throw 'Native control did not reach EOF after disabling repeat.'}
            $report.nativeReplies.eofReached=$atEof
            $report.nativeReplies.terminalPosition=CallNative @('get_property','time-pos')
        } finally {
            if($writer){$writer.Dispose()}
            if($reader){$reader.Dispose()}
            $pipe.Dispose()
            if(!$child.HasExited){$child.Kill(); [void]$child.WaitForExit(2000)}
            $child.Dispose()
        }
    } finally {$handle.Dispose()}
}
function WaitFor([scriptblock]$check,[string]$message,[int]$timeout=4500){
    $clock=[Diagnostics.Stopwatch]::StartNew(); $detail=''
    do {
        try {if(& $check){return}} catch {$detail=$_.Exception.GetBaseException().Message}
        Start-Sleep -Milliseconds 25
    } while($clock.ElapsedMilliseconds -lt $timeout)
    throw ($message+' '+$detail)
}
function Focus {
    WaitFor {[PlayerReviewWindows]::ActivateExpected($window,$proc.Id,$window)} 'Test player could not take focus.'
}
function Key([int]$code,[int]$mods=0,[int]$downs=1){
    Focus
    [PlayerReviewWindows]::Press($window,$proc.Id,$mods,$code,$downs)
}
function Transport {return [PlayerReviewWindows]::ButtonName($window,$proc.Id,103)}
function Picture {return [RangeReviewWindows]::Identify([SeekPreviewWindows]::Color($window,$proc.Id,$false),$palette)}
function Rail {return [PlayerReviewWindows]::Position($window,$proc.Id)}
function RangeLabel {return [RangeReviewWindows]::RangeLabel($window,$proc.Id)}
function WaitTitle([string]$fragment){
    WaitFor {$proc.Refresh();$proc.MainWindowTitle.Contains($fragment)} ('Expected generated title '+$fragment)
    if($fragment -eq 'repeat-silence'){
        WaitFor {[PlayerReviewWindows]::ButtonName($window,$proc.Id,109).EndsWith('No video')} 'Generated audio did not finish opening.'
    }
}
function Launch([string]$path){
    $start=[Diagnostics.ProcessStartInfo]::new()
    $start.FileName=$exe; $start.WorkingDirectory=Split-Path -Parent $exe
    $start.UseShellExecute=$false
    $start.Arguments='"'+$path+'"'
    $script:proc=[Diagnostics.Process]::Start($start)
    WaitFor {$script:window=[PlayerReviewWindows]::MainWindow($proc.Id);$window -ne [IntPtr]::Zero} 'Test player window did not open.'
    WaitFor {[PlayerReviewWindows]::ActivateExpected($window,$proc.Id,$window) -or [FolderNavigationMenu]::ActivateFreshPlayer($window,$proc.Id)} 'Fresh test player did not take focus.'
    if($path -eq $video){WaitTitle 'Generated repeat colors'} else {WaitTitle 'repeat-silence'}
    WaitFor {(Transport) -in 'Play','Pause','Replay'} 'Test transport did not appear.'
}
function CloseOwned {
    if(!$proc){return}
    try {
        if(!$proc.HasExited){
            [PlayerReviewWindows]::CancelOwnDialog($window,$proc.Id)
            [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
            $helpers=@(foreach($id in [SeekPreviewWindows]::PlaybackChildren($window,$proc.Id)){Get-Process -Id $id -ErrorAction SilentlyContinue})
            [PlayerReviewWindows]::Close($window,$proc.Id)
            if(!$proc.WaitForExit(7000)){throw 'The test player did not exit.'}
            foreach($child in $helpers){try {if(!$child.WaitForExit(3000)){throw 'The owned playback helper did not exit.'}} finally {$child.Dispose()}}
        }
    } finally {$proc.Dispose();$script:proc=$null;$script:window=[IntPtr]::Zero}
}
function OpenFile([string]$path,[string]$title){
    Key 0x4f 1
    WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -ne [IntPtr]::Zero} 'No owned file chooser appeared.'
    $dialog=[PlayerReviewWindows]::Dialog($window,$proc.Id)
    Start-Sleep -Milliseconds 180
    [PlayerReviewWindows]::Submit($window,$proc.Id,$dialog,$path)
    WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -eq [IntPtr]::Zero} 'Owned file chooser remained open.'
    Focus; WaitTitle $title
}
function PauseAtStart([bool]$hasPictures){
    if((Transport) -eq 'Replay'){Key 0x24; WaitFor {(Transport) -ne 'Replay'} 'Home did not leave EOF.'}
    if((Transport) -eq 'Pause'){Key 0x20}
    WaitFor {(Transport) -eq 'Play'} 'Pause did not settle.'
    Key 0x24
    if($hasPictures){WaitFor {(Picture) -eq 0} 'First picture did not appear.'}
    WaitFor {(Rail) -lt 30} 'Home did not seek to the beginning.'
    Start-Sleep -Milliseconds 175
}
function OpenRepeatMenu {
    Focus
    [FolderNavigationMenu]::Open($window,$proc.Id)
    WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,400)} 'Player menu was unavailable.'
    if(!$([FolderNavigationMenu]::Read($proc.Id,326))){
        WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$false,'Playback')} 'Playback submenu was unavailable.'
        try {WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,326)} 'Hover has not opened Playback.' 850}
        catch {
            WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$true,'Playback')} 'Playback submenu could not be clicked.'
            WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,326)} 'Playback submenu did not open.'
        }
    }
    $row=[FolderNavigationMenu]::Read($proc.Id,419)
    if(!$row){throw 'Repeat current file was missing.'}
    if(!$row.Text.StartsWith('Repeat current file')){throw 'Unexpected label for repeat command.'}
    return $row
}
function Dismiss {
    [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
    WaitFor {$null -eq [FolderNavigationMenu]::Read($proc.Id,400)} 'The player context menu stayed open.'
}
function CheckRepeat([bool]$checked,[bool]$enabled=$true){
    $row=OpenRepeatMenu
    try {if($row.Checked -ne $checked -or $row.Enabled -ne $enabled){throw ('Repeat state was enabled='+$row.Enabled+' checked='+$row.Checked)}} finally {Dismiss}
}
function ToggleMenu {
    $row=OpenRepeatMenu
    if(!$row.Enabled){throw 'Repeat is unavailable for this generated source.'}
    WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,419,$true)} 'Clicking the repeat item failed.'
    WaitFor {$null -eq [FolderNavigationMenu]::Read($proc.Id,400)} 'The clicked menu stayed open.'
    Start-Sleep -Milliseconds 220
}
function PictureWraps([string]$tag,[int]$first,[int]$last,[bool]$exclusive){
    $clock=[Diagnostics.Stopwatch]::StartNew()
    $events=[Collections.Generic.List[object]]::new()
    $evidence[$tag]=$events
    $wraps=0; $previous=-1; $started=$false
    do {
        $id=Picture
        if($id -eq $first){$started=$true}
        if($id -ne $previous -and $started){
            $events.Add([ordered]@{ms=$clock.ElapsedMilliseconds;picture=$id})
            if($exclusive -and ($id -lt $first -or $id -gt $last)){throw ('Observed an excluded or unreadable picture: '+$id)}
            if($id -eq $first -and $previous -eq $last){$wraps++}
            $previous=$id
        }
        Start-Sleep -Milliseconds 22
    }while($wraps -lt 2 -and $clock.ElapsedMilliseconds -lt 12500)
    if($wraps -lt 2){throw ("Observed $wraps wraps for "+$tag)}
    for($i=$first;$i -le $last;$i++){if($i -notin $events.picture){throw ('Missing visible picture '+$i)}}
}
function HeldEof([bool]$pictures){
    WaitFor {(Transport) -eq 'Replay'} 'Playback did not reach EOF within six seconds.' 6000
    $clock=[Diagnostics.Stopwatch]::StartNew()
    do {
        if((Transport) -ne 'Replay' -or ($pictures -and (Picture) -ne 5)){throw 'Terminal EOF or its picture was lost during the hold.'}
        Start-Sleep -Milliseconds 30
    }while($clock.ElapsedMilliseconds -lt 1050)
    $evidence.terminalHoldMs=$clock.ElapsedMilliseconds
}
function Case([string]$id,[string]$path,[scriptblock]$action){
    if($Only -and $id -notin $Only){return}
    $clock=[Diagnostics.Stopwatch]::StartNew()
    $evidence=[ordered]@{}
    $record=[ordered]@{id=$id;status='NOT_TESTED';evidence=$evidence}
    $cases.Add($record)
    try {
        Launch $path
        & $action
        CloseOwned
        $record.status='PASS'
    }catch{
        $record.status='FAIL';$record.error=$_.Exception.GetBaseException().Message
        $record.lines=@([regex]::Matches($_.ScriptStackTrace,'line (\d+)') | ForEach-Object {$_.Groups[1].Value})
        try {CloseOwned} catch {$record.cleanup=$_.Exception.GetBaseException().Message}
    }finally{
        $record.elapsedMs=$clock.ElapsedMilliseconds
        Write-Host ($id+' '+$record.status+' '+$record.error)
    }
}
try {
    Add-Type -Path (Join-Path $PSScriptRoot 'RangeReviewWindows.cs')
    Generate
    if($NativeControl){
        ObserveNative
        $nativeCase=if($AudioClockControl){'PINNED-AUDIO-COMPARISON'}else{'PINNED-VIDEO-PRIORITY'}
        $cases.Add([ordered]@{id=$nativeCase;status='PASS'})
    }else{
        $exe=(Get-Phase0LocalItem $Executable).FullName
        $report.playerSha256=(Get-FileHash -LiteralPath $exe).Hash
        $report.runtimeSha256=(Get-FileHash -LiteralPath (Join-Path (Split-Path -Parent $exe) 'runtime/mpv.exe')).Hash
        Add-Type -Path (Join-Path $PSScriptRoot 'PlayerReviewWindows.cs')
        Add-Type -Path @((Join-Path $PSScriptRoot 'SeekPreviewWindows.cs'),(Join-Path $PSScriptRoot 'RepeatTimeoutControl.cs')) -ReferencedAssemblies 'System.Drawing.dll'
        Add-Type -Path (Join-Path $PSScriptRoot 'FolderNavigationMenu.cs') -ReferencedAssemblies 'System.Drawing.dll'
        [void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
        Case 'REPEAT-CONTROL' $video {
            PauseAtStart $true
            CheckRepeat $false
            Key 0x52 0 6
            Start-Sleep -Milliseconds 220
            CheckRepeat $true
            if((Picture) -ne 0 -or (Transport) -ne 'Play'){throw 'Held R changed frame or pause.'}
            ToggleMenu; CheckRepeat $false
            if((Picture) -ne 0 -or (Transport) -ne 'Play'){throw 'Menu toggle changed frame or pause.'}
        }
        Case 'REPEAT-EOF' $video {
            PauseAtStart $true
            ToggleMenu; CheckRepeat $true
            Key 0x20
            PictureWraps 'whole' 0 5 $false
            Key 0x52
            HeldEof $true
            CheckRepeat $false
        }
        Case 'REPEAT-RANGE' $video {
            PauseAtStart $true
            ToggleMenu
            Key 0xbe; WaitFor {(Picture) -eq 1} 'Interior In picture was unavailable.'
            Key 0x49; WaitFor {(RangeLabel) -like '*In 00:00.500*'} 'In marker did not settle.'
            foreach($n in 2..4){Key 0xbe; WaitFor {(Picture) -eq $n} ('Missing marker preparation picture '+$n); Start-Sleep -Milliseconds 140}
            Key 0x4f; WaitFor {(RangeLabel) -like '*Out 00:02.000*'} 'Out marker did not settle.'
            Key 0x42 2; WaitFor {(RangeLabel) -like '*Loop on'} 'Range did not enable.'
            CheckRepeat $true
            Key 0x20; PictureWraps 'range' 1 3 $true
            Key 0x42 2; WaitFor {(RangeLabel) -like '*Loop off'} 'Range did not disable.'
            PictureWraps 'wholeAfterRange' 0 5 $false
            CheckRepeat $true
        }
        Case 'REPEAT-SOURCE' $video {
            PauseAtStart $true
            Key 0x52; Start-Sleep -Milliseconds 230; CheckRepeat $true
            OpenFile $audio 'repeat-silence'
            CheckRepeat $false; Start-Sleep -Milliseconds 450; CheckRepeat $false
            Key 0x52; OpenFile $video 'Generated repeat colors'
            PauseAtStart $true; CheckRepeat $false
            Key 0x52; Key 0x57 3
            WaitFor {@([SeekPreviewWindows]::PlaybackChildren($window,$proc.Id)).Count -eq 0} 'Close media did not release the owned helper.'
            CheckRepeat $false $false
            OpenFile $video 'Generated repeat colors'
            PauseAtStart $true; CheckRepeat $false
        }
        Case 'REPEAT-AUDIO' $audio {
            PauseAtStart $false
            CheckRepeat $false; ToggleMenu; CheckRepeat $true
            $positions=[Collections.Generic.List[object]]::new()
            $evidence.rail=$positions
            $watch=[Diagnostics.Stopwatch]::StartNew(); $wraps=0; $high=$false; $previous=-1
            Key 0x20
            WaitFor {(Transport) -eq 'Pause'} 'Audio play did not settle.'
            do {
                $position=Rail
                if($position -ne $previous){$positions.Add([ordered]@{ms=$watch.ElapsedMilliseconds;permille=$position}); $previous=$position}
                if($position -ge 700){$high=$true}
                if($high -and $position -le 270){$wraps++;$high=$false}
                Start-Sleep -Milliseconds 35
            } while($wraps -lt 2 -and $watch.ElapsedMilliseconds -lt 13500)
            if($wraps -lt 2){throw "Audio transport produced $wraps complete wraps."}
            Key 0x52
            HeldEof $false
            CheckRepeat $false
        }
        Case 'REPEAT-FAILURE' $video {
            PauseAtStart $true; CheckRepeat $false
            $ids=@([SeekPreviewWindows]::PlaybackChildren($window,$proc.Id))
            if($ids.Count -ne 1){throw 'The generated test player does not have exactly one playback child.'}
            $helper=[Diagnostics.Process]::GetProcessById($ids[0])
            $frozen=$null
            try {
                if($helper.MainModule.FileName -ine (Join-Path (Split-Path -Parent $exe) 'runtime\mpv.exe')){throw 'The generated player child image differs from the staged runtime.'}
                $frozen=[RepeatTimeoutControl]::PauseChild($window,$proc,$helper)
                $watch=[Diagnostics.Stopwatch]::StartNew()
                Key 0x52
                WaitFor {$helper.HasExited} 'The player retained an unresponsive repeat helper.' 8500
                $evidence.helperExitedAfterMs=$watch.ElapsedMilliseconds
                if($watch.ElapsedMilliseconds -lt 3600){throw 'The helper failed before the repeat-response deadline.'}
            }finally{
                if($frozen){$frozen.Dispose()}
                $helper.Dispose()
            }
            WaitFor {[PlayerReviewWindows]::ButtonName($window,$proc.Id,109).EndsWith(', Decoder')} 'The repeat timeout did not publish the closed-source state.'
            CheckRepeat $false $false
            $png=Join-Path $run 'generated-timeout-message.png'
            [RepeatTimeoutControl]::CaptureFailureMessage($window,$proc,$png)
            $evidence.failureImageSha256=(Get-FileHash -LiteralPath $png).Hash
            OpenFile $video 'Generated repeat colors'
            PauseAtStart $true; CheckRepeat $false
            ToggleMenu; CheckRepeat $true
        }
    }
    if((ConvertTo-Json -Compress (SourceInventory)) -cne (ConvertTo-Json -Compress $report.inputs)){throw 'Generated source content or last-write time changed.'}
    $cases.Add([ordered]@{id='SOURCE-INTEGRITY';status='PASS'})
}catch{
    $cases.Add([ordered]@{id='OBSERVER';status='FAIL';error=$_.Exception.GetBaseException().Message})
    throw
}finally{
    try {CloseOwned} finally {
        foreach($h in $tools.Values){$h.Dispose()}
        Write-Phase0Json (Join-Path $run 'result.json') $report
        Write-Output $run
    }
}
if(@($cases | Where-Object status -ne 'PASS').Count){throw 'One or more generated repeat checks failed.'}
