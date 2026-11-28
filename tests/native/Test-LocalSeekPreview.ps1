#requires -Version 5.1
[CmdletBinding()]
param(
    [string]$Executable,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [switch]$PrepareOnly,
    [switch]$StartupOnly
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'seek-preview'
$toolFiles=Open-Phase0Tools $BinDirectory
$clips=@{}
$cases=[Collections.Generic.List[object]]::new()
$samples=[Collections.Generic.List[object]]::new()
$proc=$null
$window=[IntPtr]::Zero
$report=[ordered]@{test='local-seek-preview';utc=[DateTime]::UtcNow.ToString('o');windows=[Environment]::OSVersion.Version.ToString();cases=$cases;samples=$samples}
$normal=@('FF0000','00FF00','0000FF','FFFF00')
$alternate=@('00FFFF','FF00FF','FF8000','00A0FF')
function Big32([int]$value) {
    $bytes=[BitConverter]::GetBytes($value)
    [Array]::Reverse($bytes)
    return ,$bytes
}
function Box([string]$name,[byte[]]$body) {
    return ,([byte[]]((Big32 ($body.Length+8))+[Text.Encoding]::ASCII.GetBytes($name)+$body))
}
function AddIdentity([string]$path,[string]$umid) {
    # All inputs to this helper are new, bounded, synthetic MP4s produced by GenerateVideo.
    [byte[]]$bytes=[IO.File]::ReadAllBytes($path)
    if($bytes.Length -gt 2000000){throw 'Unexpected size for generated color clip.'}
    $at=0; $last=0; $tag=''
    while ($at -lt $bytes.Length) {
        if ($at+8 -gt $bytes.Length) {throw 'Truncated generated box.'}
        $n=[int]$bytes[$at]*16777216+[int]$bytes[$at+1]*65536+[int]$bytes[$at+2]*256+[int]$bytes[$at+3]
        if ($n -lt 8 -or $n -gt $bytes.Length-$at) {throw 'Unexpected generated MP4 box.'}
        $tag=[Text.Encoding]::ASCII.GetString($bytes,$at+4,4); $last=$at; $at+=$n
    }
    if ($tag -cne 'moov') {throw 'Generated fixture needs a trailing moov.'}
    $xml='<NonRealTimeMeta xmlns="urn:schemas-professionalDisc:nonRealTimeMeta:ver.2.00"><TargetMaterial umidRef="'+$umid+'"/></NonRealTimeMeta>'
    $handler=Box 'hdlr' ([byte[]]([byte[]]::new(8)+[Text.Encoding]::ASCII.GetBytes('nrtm')+[byte[]]::new(12)+[Text.Encoding]::ASCII.GetBytes('NonRealTimeMeta')+[byte]0))
    $xmlBox=Box 'xml ' ([byte[]]([byte[]]::new(4)+[Text.Encoding]::UTF8.GetBytes($xml)))
    $meco=Box 'meco' (Box 'meta' ([byte[]]([byte[]]::new(4)+$handler+$xmlBox)))
    [Array]::Copy((Big32 ($bytes.Length-$last+$meco.Length)),0,$bytes,$last,4)
    [IO.File]::WriteAllBytes($path,([byte[]]($bytes+$meco)))
}
function GenerateVideo([string]$id,[string]$path,[string[]]$colors,[string]$size='384x216',[string]$transfer='bt709') {
    [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($path))
    $filter="color=c=0x$($colors[0]):size=${size}:rate=12:duration=16"
    for($i=1;$i -lt 4;$i++) {
        $filter+=",drawbox=x=0:y=0:w=iw:h=ih:color=0x$($colors[$i]):t=fill:enable='gte(t,$(4*$i))'"
    }
    $filter+=",setparams=range=limited:color_primaries=bt709:color_trc=${transfer}:colorspace=bt709"
    $title='Generated preview '+$id
    [void](Invoke-Phase0Tool $toolFiles['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i',$filter,'-an','-c:v','libx264','-threads','2','-preset','ultrafast','-g','12','-bf','0','-pix_fmt','yuv420p','-x264-params',('colorprim=bt709:transfer='+$transfer+':colormatrix=bt709'),'-movflags','+write_colr','-colorspace','bt709','-color_primaries','bt709','-color_trc',$transfer,'-color_range','tv','-use_editlist','0','-metadata',('title='+$title),$path))
    $coded=(Invoke-Phase0Tool $toolFiles['ffprobe.exe'].Name @('-v','error','-select_streams','v:0','-show_entries','stream=width,height,color_space,color_primaries,color_transfer,r_frame_rate,nb_frames,start_time','-of','json',$path) | ConvertFrom-Json).streams[0]
    if ($coded.color_space -cne 'bt709' -or $coded.color_primaries -cne 'bt709' -or $coded.color_transfer -cne $transfer -or $coded.r_frame_rate -ne '12/1' -or $coded.nb_frames -ne 192 -or [double]$coded.start_time -ne 0) {throw 'Generated clip failed independent coded metadata checks.'}
    $clips[$id]=@{path=$path;title=$title}
}
function CreateFixtures {
    GenerateVideo A (Join-Path $run 'regular/01.mp4') $normal
    GenerateVideo B (Join-Path $run 'regular/02.mp4') $alternate
    GenerateVideo PQ (Join-Path $run 'color/PQ.mp4') $alternate '384x216' 'smpte2084'
    $identity='060A2B340101010501010D4313000000E6307195617405CCFCDBB3FFFE513305'
    foreach($card in 'match','mismatch') {
        $m4=Join-Path $run ($card+'/PRIVATE/M4ROOT')
        GenerateVideo $card (Join-Path $m4 'CLIP/C0001.MP4') $normal
        GenerateVideo ($card+'-proxy') (Join-Path $m4 'SUB/C0001S03.MP4') $alternate '192x108'
        AddIdentity $clips[$card].path $identity
        $proxyId=if($card -eq 'match'){$identity}else{$identity.Substring(0,63)+'6'}
        AddIdentity $clips[$card+'-proxy'].path $proxyId
    }
    $logClip=Join-Path $run 'log/PRIVATE/M4ROOT/CLIP/C0001.MP4'
    GenerateVideo 'log' $logClip $alternate
    AddIdentity $logClip $identity
    $sidecar=Join-Path ([IO.Path]::GetDirectoryName($logClip)) 'C0001M01.XML'
    $xml='<NonRealTimeMeta xmlns="urn:schemas-professionalDisc:nonRealTimeMeta:ver.2.00"><TargetMaterial umidRef="'+$identity+'"/><Group><Item name="CaptureGammaEquation" value="s-log3"/></Group></NonRealTimeMeta>'
    [IO.File]::WriteAllText($sidecar,$xml,[Text.UTF8Encoding]::new($false))
    $clips['log-metadata']=@{path=$sidecar}
    $audio=Join-Path $run 'audio.wav'
    [void](Invoke-Phase0Tool $toolFiles['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i','anullsrc=r=48000:cl=mono','-t','16','-c:a','pcm_s16le',$audio))
    $clips['audio']=@{path=$audio;title='audio.wav'}
}
function Inventory {
    $out=[ordered]@{}
    foreach($id in ($clips.Keys | Sort-Object)) {
        $f=Get-Item -LiteralPath $clips[$id].path
        $out[$id]=[ordered]@{sha256=(Get-FileHash -LiteralPath $f.FullName).Hash;lastWrite=$f.LastWriteTimeUtc.Ticks}
    }
    return $out
}
function Await([scriptblock]$predicate,[string]$description,[int]$timeout=8000,[int]$pause=35) {
    $timer=[Diagnostics.Stopwatch]::StartNew()
    $why=''
    do {
        try {if (& $predicate) {return}} catch {$why=$_.Exception.GetBaseException().Message}
        Start-Sleep -Milliseconds $pause
    } while($timer.ElapsedMilliseconds -lt $timeout)
    throw ($description+' '+$why)
}
function Focus {Await { [PlayerReviewWindows]::ActivateExpected($window,$proc.Id,$window) } 'Foreground ownership changed.' 3500}
function Key([int]$code,[int]$mods=0) {Focus; [PlayerReviewWindows]::Key($window,$proc.Id,$mods,$code)}
function Title([string]$id) {
    Await {$proc.Refresh(); $proc.MainWindowTitle.Contains($clips[$id].title)} ('Generated source identity missing for '+$id)
}
function LaunchA {
    $start=[Diagnostics.ProcessStartInfo]::new()
    $start.FileName=$exe
    $start.WorkingDirectory=Split-Path -Parent $exe
    $start.Arguments='"'+$clips['A'].path+'"'
    $start.UseShellExecute=$false
    $script:proc=[Diagnostics.Process]::Start($start)
    Await { $script:window=[PlayerReviewWindows]::MainWindow($proc.Id); $window -ne [IntPtr]::Zero } 'The staged player did not open.'
    Focus
    Title A
}
function CloseOwned {
    if ($proc -and !$proc.HasExited) {
        [PlayerReviewWindows]::CancelOwnDialog($window,$proc.Id)
        [PlayerReviewWindows]::Close($window,$proc.Id)
        if (!$proc.WaitForExit(7000)) {throw 'The launched player did not exit.'}
    }
}
function OpenClip([string]$id) {
    Key 0x4f 1
    Await { [PlayerReviewWindows]::Dialog($window,$proc.Id) -ne [IntPtr]::Zero } 'The native file chooser did not open.'
    $dlg=[PlayerReviewWindows]::Dialog($window,$proc.Id)
    Start-Sleep -Milliseconds 160
    [PlayerReviewWindows]::Submit($window,$proc.Id,$dlg,$clips[$id].path)
    Await { [PlayerReviewWindows]::Dialog($window,$proc.Id) -eq [IntPtr]::Zero } 'Generated file chooser did not close.'
    Focus
    Title $id
}
function PauseAtStart {
    Await { [PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -in 'Pause','Play' } 'Transport unavailable.'
    if ([PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Pause') {Key 0x20}
    Await { [PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Play' } 'Pause was not observed.'
    Key 0x24
    Await { [PlayerReviewWindows]::Position($window,$proc.Id) -lt 15 } 'Start position was not observed.'
}
function ColorMatches([string]$rgb,[string]$ref) {
    if ($rgb -notmatch '^[0-9a-fA-F]{6}$') {return $false}
    for($k=0;$k -lt 6;$k+=2) {
        if([Math]::Abs([Convert]::ToInt32($rgb.Substring($k,2),16)-[Convert]::ToInt32($ref.Substring($k,2),16)) -gt 65){return $false}
    }
    return $true
}
function MainColor([string]$ref) {
    Await {ColorMatches ([SeekPreviewWindows]::Color($window,$proc.Id,$false)) $ref} ('Main picture did not match '+$ref)
}
function MoveRail([double]$x) {return [SeekPreviewWindows]::Hover($window,$proc.Id,$x)}
function ExpectThumbnail([double]$fraction,[string]$color,[string]$label,[bool]$touch=$false) {
    $timer=[Diagnostics.Stopwatch]::StartNew()
    $x=if($touch){[SeekPreviewWindows]::TouchRail($window,$proc.Id,$fraction,$false)}else{MoveRail $fraction}
    $ob=@{caption='';rgb='';ms=-1}
    Await {
        if($touch){[void][SeekPreviewWindows]::TouchRail($window,$proc.Id,$fraction,$false)}
        $ob.caption=[SeekPreviewWindows]::Caption($window,$proc.Id)
        $ob.rgb=[SeekPreviewWindows]::Color($window,$proc.Id,$true)
        if ($ob.caption -notmatch '(\d+):(\d{2})\.(\d{3})') {return $false}
        $ob.ms=[int]$Matches[1]*60000+[int]$Matches[2]*1000+[int]$Matches[3]
        return ((ColorMatches $ob.rgb $color) -and [Math]::Abs($ob.ms-$x*16000) -le 65)
    } ('Preview target '+$label+' failed.') 8500 10
    if(![SeekPreviewWindows]::Bounded($window,$proc.Id)){throw 'Preview extended outside the player or below its rail.'}
    $samples.Add([ordered]@{sample=$label;targetMs=[int]($x*16000);observedMs=$ob.ms;expectedColor=$color;observedColor=$ob.rgb;pointerToObservedMs=$timer.ElapsedMilliseconds})
}
function Leave {
    [SeekPreviewWindows]::Leave($window,$proc.Id)
    Await {![SeekPreviewWindows]::Visible($window,$proc.Id)} 'Leaving the rail kept the preview visible.' 1800
}
function RevealDock {
    Leave
    Await { [SeekPreviewWindows]::RailVisible($window,$proc.Id) } 'The ordinary playback dock did not appear before the stationary hover.'
}
function CaptureOriginal {
    $destination=[IO.Directory]::CreateDirectory((Join-Path $run 'frame')).FullName
    $settingsPath='Software\LightweightPlayer\Preview'
    [PlayerReviewWindows]::MenuCommand($window,$proc.Id,344)
    Await { [PlayerReviewWindows]::Dialog($window,$proc.Id) -ne [IntPtr]::Zero } 'Capture folder chooser missing.'
    $dlg=[PlayerReviewWindows]::Dialog($window,$proc.Id)
    Start-Sleep -Milliseconds 160
    if([PlayerReviewWindows]::OwnedDialogTitle($window,$proc.Id,$dlg) -ne 'Choose capture folder'){throw 'Unexpected capture chooser.'}
    $previous=$null
    $key=[Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($settingsPath,$false)
    if($key) {
        try {
            $previous=$key.GetValue('CaptureFolder',$null,[Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
            if($null -ne $previous){$kind=$key.GetValueKind('CaptureFolder')}
        } finally {$key.Dispose()}
    }
    try {
        [PlayerReviewWindows]::Submit($window,$proc.Id,$dlg,$destination)
        Await { [Microsoft.Win32.Registry]::GetValue(('HKEY_CURRENT_USER\'+$settingsPath),'CaptureFolder',$null) -ceq $destination } 'Private capture destination was not selected.'
    } finally {
        # Restore this one setting as soon as the launched player has copied its destination.
        $key=[Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($settingsPath,$true)
        if($key) {
            try {
                if($key.GetValue('CaptureFolder',$null) -ceq $destination) {
                    if($null -eq $previous){$key.DeleteValue('CaptureFolder',$false)}
                    else {$key.SetValue('CaptureFolder',$previous,$kind)}
                }
            } finally {$key.Dispose()}
        }
    }
    Key 0x53 1
    Await {@([IO.Directory]::GetFiles($destination,'*.png')).Count -eq 1} 'Original-frame PNG was not written to the private directory.'
    Add-Type -AssemblyName System.Drawing
    $png=[IO.Directory]::GetFiles($destination,'*.png')[0]
    $bmp=[Drawing.Bitmap]::new($png)
    try {
        $rgb=$bmp.GetPixel([int]($bmp.Width/2),[int]($bmp.Height/2))
        $color=$rgb.R.ToString('X2')+$rgb.G.ToString('X2')+$rgb.B.ToString('X2')
        if($bmp.Width -ne 384 -or $bmp.Height -ne 216 -or !(ColorMatches $color $normal[1])){throw 'Capture did not match the full-size original.'}
        $report.originalCapture=[ordered]@{width=$bmp.Width;height=$bmp.Height;observedColor=$color;expectedColor=$normal[1];sha256=(Get-FileHash $png).Hash}
    } finally {$bmp.Dispose()}
}
function Case([string]$id,[scriptblock]$action) {
    try {& $action; $cases.Add([ordered]@{id=$id;status='PASS'})}
    catch {
        $err=$_.Exception.GetBaseException().Message
        $line=$_.InvocationInfo.ScriptLineNumber
        $stack=@([regex]::Matches($_.ScriptStackTrace,'line (\d+)') | ForEach-Object {$_.Groups[1].Value})
        $detail=@{}
        try {$detail=@{clock=[PlayerReviewWindows]::Position($window,$proc.Id);caption=[SeekPreviewWindows]::Caption($window,$proc.Id);cardHeightDIP=[SeekPreviewWindows]::HeightDip($window,$proc.Id);thumbnail=[SeekPreviewWindows]::Color($window,$proc.Id,$true);main=[SeekPreviewWindows]::Color($window,$proc.Id,$false)}} catch {}
        $cases.Add([ordered]@{id=$id;status='FAIL';error=$err;line=$line;stack=$stack;last=$detail})
        if ($proc -and !$proc.HasExited) {
            try {[SeekPreviewWindows]::Button($window,$proc.Id,$false); [SeekPreviewWindows]::EndTouch($window,$proc.Id,$true); [PlayerReviewWindows]::CancelOwnDialog($window,$proc.Id)} catch {}
        }
    }
}
try {
    CreateFixtures
    $before=Inventory
    $report.fixtures=$before
    $report.ffmpegSha256=(Get-FileHash -LiteralPath $toolFiles['ffmpeg.exe'].Name).Hash
    Add-Type -Path (Join-Path $PSScriptRoot 'PlayerReviewWindows.cs')
    Add-Type -Path (Join-Path $PSScriptRoot 'SeekPreviewWindows.cs')
    if($PrepareOnly){Write-Phase0Json (Join-Path $run 'fixtures.json') $report;return $run}
    [void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
    $exe=(Get-Phase0LocalItem $Executable).FullName
    $report.playerSha256=(Get-FileHash -LiteralPath $exe).Hash
    $report.runtimeSha256=(Get-FileHash -LiteralPath (Join-Path (Split-Path -Parent $exe) 'runtime/mpv.exe')).Hash
    if($StartupOnly) {
        foreach($i in 1..6) {
            Case ('THUMB-STARTUP-'+$i) {
                LaunchA
                PauseAtStart
                MainColor $normal[0]
                RevealDock
                ExpectThumbnail .02 $normal[0] ('stationary-first-'+$i)
                Leave
            }
            CloseOwned
            if($proc){$proc.Dispose();$proc=$null}
        }
    } else {
    LaunchA
    Case 'THUMB-HOVER' {
        PauseAtStart
        MainColor $normal[0]
        RevealDock
        $clock=[PlayerReviewWindows]::Position($window,$proc.Id)
        foreach($x in .02,.37,.63,.98) {ExpectThumbnail $x $normal[[int][Math]::Floor(4*$x)] ('first-'+$x)}
        foreach($x in .37,.63,.37) {ExpectThumbnail $x $normal[[int][Math]::Floor(4*$x)] ('repeat-'+$x)}
        MainColor $normal[0]
        if([Math]::Abs([PlayerReviewWindows]::Position($window,$proc.Id)-$clock) -gt 2){throw 'Hover changed the paused playback position.'}
        Leave
    }
    Case 'THUMB-SCRUB' {
        PauseAtStart
        [void](MoveRail .16); [SeekPreviewWindows]::Button($window,$proc.Id,$true)
        foreach($x in .4,.87,.2,.86,.61){[void](MoveRail $x);Start-Sleep -Milliseconds 24}
        ExpectThumbnail .61 $normal[2] 'latest-drag'
        MainColor $normal[0]
        [SeekPreviewWindows]::Button($window,$proc.Id,$false)
        MainColor $normal[2]
        Await {[Math]::Abs([PlayerReviewWindows]::Position($window,$proc.Id)-610) -le 15} 'Release did not commit the target.'
        Key 0x20
        Await { [PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Pause' } 'Playback did not resume.'
        $clock=[PlayerReviewWindows]::Position($window,$proc.Id)
        ExpectThumbnail .37 $normal[1] 'hover-while-playing'
        Await {[PlayerReviewWindows]::Position($window,$proc.Id) -gt $clock+15} 'Main playback failed to advance while hovering.'
        Leave
    }
    Case 'THUMB-TOUCH' {
        PauseAtStart
        MainColor $normal[0]
        [void](MoveRail .13)
        Await { [SeekPreviewWindows]::Visible($window,$proc.Id) } 'Real timeline did not become available.'
        [void][SeekPreviewWindows]::TouchRail($window,$proc.Id,.13,$true)
        Start-Sleep -Milliseconds 28
        ExpectThumbnail .64 $normal[2] 'touch-held' $true
        MainColor $normal[0]
        [SeekPreviewWindows]::EndTouch($window,$proc.Id,$true)
        Await {![SeekPreviewWindows]::Visible($window,$proc.Id)} 'Canceled touch left a preview visible.'
        MainColor $normal[0]
        if([PlayerReviewWindows]::Position($window,$proc.Id) -gt 15){throw 'Canceled touch committed a seek.'}
        [void][SeekPreviewWindows]::TouchRail($window,$proc.Id,.18,$true)
        Start-Sleep -Milliseconds 28
        ExpectThumbnail .86 $normal[3] 'touch-release' $true
        [SeekPreviewWindows]::EndTouch($window,$proc.Id,$false)
        MainColor $normal[3]
        Await { [Math]::Abs([PlayerReviewWindows]::Position($window,$proc.Id)-860) -le 15 } 'Touch release did not seek.'
        Await {![SeekPreviewWindows]::Visible($window,$proc.Id)} 'Released touch left a preview visible.'
        [SeekPreviewWindows]::Leave($window,$proc.Id)
        Start-Sleep -Milliseconds 200
    }
    Case 'THUMB-LIFETIME' {
        [void](MoveRail .48)
        Key 0x22
        Title B
        PauseAtStart
        MainColor $alternate[0]
        ExpectThumbnail .63 $alternate[2] 'new-source'
        [void](MoveRail .18); Leave
        Start-Sleep -Milliseconds 550
        if ([SeekPreviewWindows]::Visible($window,$proc.Id)){throw 'A stale result appeared after leaving.'}
        [void](MoveRail .84); Key 0x57 3
        Await {$proc.Refresh();$proc.MainWindowTitle -eq 'Lightweight Player'} 'The source did not close.'
        Start-Sleep -Milliseconds 400
        if ([SeekPreviewWindows]::Visible($window,$proc.Id)){throw 'Closed-source card remained visible.'}
        OpenClip audio
        [void](MoveRail .47); Start-Sleep -Milliseconds 750
        if ([SeekPreviewWindows]::Visible($window,$proc.Id)){throw 'Audio-only playback displayed a video preview.'}
    }
    foreach($kind in 'PQ','log') {
        Case ('THUMB-COLOR-'+$kind) {
            OpenClip $kind
            [void](MoveRail .38)
            Await { [SeekPreviewWindows]::Caption($window,$proc.Id) -match '\d:\d{2}\.\d{3}' } 'Color-limited preview did not identify the target time.'
            Await { $height=[SeekPreviewWindows]::HeightDip($window,$proc.Id);$height -ge 25 -and $height -le 85 } ('Expected a time-only card for '+$kind) 3500
            Start-Sleep -Milliseconds 300
            $obs=[SeekPreviewWindows]::Color($window,$proc.Id,$true)
            $height=[SeekPreviewWindows]::HeightDip($window,$proc.Id)
            if ($height -lt 25 -or $height -gt 85 -or $obs -notmatch '^[0-9A-F]{6}$' -or (ColorMatches $obs $alternate[1])) {throw 'Expected a compact time-only/unavailable card.'}
            $samples.Add([ordered]@{sample=($kind+'-time-only');observedColor=$obs;cardHeightDIP=$height;caption=[SeekPreviewWindows]::Caption($window,$proc.Id)})
            Leave
        }
    }
    foreach($card in 'match','mismatch') {
        Case ('THUMB-PROXY-'+$card) {
            OpenClip $card
            PauseAtStart
            MainColor $normal[0]
            $expected=if($card -eq 'match'){$alternate[1]}else{$normal[1]}
            ExpectThumbnail .37 $expected ('proxy-'+$card)
            [SeekPreviewWindows]::Button($window,$proc.Id,$true)
            [SeekPreviewWindows]::Button($window,$proc.Id,$false)
            MainColor $normal[1]
            Leave
            if($card -eq 'match'){CaptureOriginal}
        }
    }
    Case 'THUMB-CLOSE' {
        $runtime=Join-Path (Split-Path -Parent $exe) 'runtime/mpv.exe'
        $beforeClose=[SeekPreviewWindows]::PlaybackChildren($window,$proc.Id)
        if($beforeClose.Count -ne 1){throw 'Expected one active playback child before requesting another preview.'}
        $owners=@()
        try {
            $primary=[Diagnostics.Process]::GetProcessById($beforeClose[0])
            $owners+=@($primary)
            [void]$primary.Handle
            if($primary.MainModule.FileName -ine $runtime){throw 'Playback runtime identity mismatch.'}
            [void](MoveRail .82)
            $probe=@{handle=$null;maximum=0}
            Await {
                $ids=[SeekPreviewWindows]::PlaybackChildren($window,$proc.Id)
                $probe.maximum=[Math]::Max($ids.Count,$probe.maximum)
                foreach($childID in $ids){
                    if($childID -eq $primary.Id){continue}
                    $p=[Diagnostics.Process]::GetProcessById($childID)
                    try {
                        [void]$p.Handle
                        if($p.MainModule.FileName -ine $runtime){throw 'Preview helper runtime identity mismatch.'}
                        $probe.handle=$p; $p=$null; return $true
                    } finally {if($p){$p.Dispose()}}
                }
                return $false
            } 'Could not hold the real thumbnail helper while the new request was pending.' 3500 3
            $owners+=@($probe.handle)
            [PlayerReviewWindows]::Close($window,$proc.Id)
            if(!$proc.WaitForExit(7000) -or $proc.ExitCode -ne 0) {throw 'Ordinary shutdown failed.'}
            foreach($p in $owners){if(!$p.WaitForExit(4000)){throw 'An observed child survived shutdown.'}}
            $report.observedChildrenExited=$owners.Count
            $report.maxSimultaneousChildrenObserved=$probe.maximum
            if ($probe.maximum -gt 2){throw 'More than one preview helper was observed beside the playback process.'}
        } finally {foreach($p in $owners){$p.Dispose()}}
    }
    Case 'THUMB-SOURCE-INTEGRITY' {
        $after=Inventory
        foreach($id in $before.Keys){if($before[$id].sha256 -ne $after[$id].sha256 -or $before[$id].lastWrite -ne $after[$id].lastWrite){throw 'A generated source or proxy changed.'}}
    }
    }
} finally {
    try {
        CloseOwned
    } finally {
        if($proc){$proc.Dispose()}
        foreach($file in $toolFiles.Values){$file.Dispose()}
        if(!$PrepareOnly){Write-Phase0Json (Join-Path $run 'result.json') $report; Write-Output $run}
    }
}
if (@($cases | Where-Object status -ne 'PASS').Count){throw 'Generated preview verification failed. See the private result.json.'}
