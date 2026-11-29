#requires -Version 5.1
# UI-LOCAL-GESTURES-TASKBAR: picture drag, touch brightness and volume swipes, and taskbar buttons.
# The brightness case changes the real display brightness and restores the original level afterwards.
[CmdletBinding()]param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    # test_player_taskbar_buttons.exe from the same build. Without it TASKBAR-BUTTONS is NOT_TESTED.
    [string]$TaskbarCheck
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'gestures'
$exe=(Get-Phase0LocalItem $Executable).FullName
$observerProfile=Get-Content -Raw (Join-Path (Split-Path $exe) 'resume-observer.profile')|ConvertFrom-Json
if([IO.Path]::GetFileName($exe) -cne 'resume-ui-observer.exe' -or (Get-FileHash $exe).Hash -ne $observerProfile.observer){throw 'Use the staged disposable settings observer.'}
foreach($s in 'PlayerReviewWindows','PlayerSurfaceWindows','GlassReviewWindows','FolderNavigationMenu','SeekPreviewWindows','DockReviewInput','ReviewFixesWindows','GestureWindows'){
    Add-Type -Path (Join-Path $PSScriptRoot ($s+'.cs')) -ReferencedAssemblies 'System.Drawing','System.Windows.Forms'
}
[void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
# Programs started by this harness inherit this error mode: a missing DLL or crash fails the case
# instead of leaving a Windows error box on the desktop.
Add-Type -Namespace Harness -Name ErrorMode -MemberDefinition '[System.Runtime.InteropServices.DllImport("kernel32.dll")] public static extern uint SetErrorMode(uint mode);'
[void][Harness.ErrorMode]::SetErrorMode(0x0003)
$cases=[Collections.Generic.List[object]]::new()
$e=[ordered]@{}
$report=[ordered]@{utc=[DateTime]::UtcNow.ToString('o');windows=[Environment]::OSVersion.Version.ToString();release=$observerProfile.player;observer=$observerProfile.observer;
    runtime=(Get-FileHash (Join-Path (Split-Path $exe) 'runtime/mpv.exe')).Hash;acceptance=(Get-FileHash (Join-Path $PSScriptRoot '../acceptance/UI-LOCAL-GESTURES-TASKBAR.md')).Hash;cases=$cases;evidence=$e}
$proc=$null;$tools=$null;$originalBrightness=$null
function Need([bool]$condition,[string]$why){if(!$condition){throw $why}}
function WaitFor([scriptblock]$probe,[string]$why,[int]$limit=5000){
    $clock=[Diagnostics.Stopwatch]::StartNew()
    do{if(&$probe){return};Start-Sleep -Milliseconds 50}while($clock.ElapsedMilliseconds -lt $limit)
    throw $why
}
function Case([string]$name,[scriptblock]$work){
    try{&$work;$cases.Add([ordered]@{id=$name;status='PASS'})}
    catch{$cases.Add([ordered]@{id=$name;status='FAIL';reason=$_.Exception.GetBaseException().Message})}
    finally{[GestureWindows]::Release();try{[SeekPreviewWindows]::Button($w,$proc.Id,$false)}catch{}}
}
function StartPlayer([string]$file){
    $si=[Diagnostics.ProcessStartInfo]::new();$si.FileName=$exe;$si.WorkingDirectory=Split-Path $exe
    $si.UseShellExecute=$false;$si.Arguments='"'+$file+'"'
    $script:proc=[Diagnostics.Process]::Start($si)
    WaitFor {$script:w=[PlayerReviewWindows]::MainWindow($proc.Id);$w -ne [IntPtr]::Zero} 'No player window.'
    [PlayerSurfaceWindows]::ShowPlayer($w,$proc.Id)
    WaitFor {[PlayerReviewWindows]::ActivateExpected($w,$proc.Id,$w) -or [FolderNavigationMenu]::ActivateFreshPlayer($w,$proc.Id)} 'No keyboard focus.'
    WaitFor {(PlayState) -eq 'Pause'} 'No generated playback.' 10000
    $report.dpi=[PlayerSurfaceWindows]::GetDpiForWindow($w)
}
function StopPlayer {
    if(!$proc){return}
    if(!$proc.HasExited){
        [PlayerReviewWindows]::DismissMenu($w,$proc.Id);[PlayerReviewWindows]::Close($w,$proc.Id)
        Need ($proc.WaitForExit(7000)) 'Observer did not close.'
    }
    $proc.Dispose();$script:proc=$null
}
function PlayState {return [PlayerReviewWindows]::ButtonName($w,$proc.Id,103)}
function Bounds {return [GlassReviewWindows]::Bounds($w,$proc.Id)}
function Key([int]$key){[PlayerReviewWindows]::Key($w,$proc.Id,0,$key);Start-Sleep -Milliseconds 90}
function Aim([int]$x,[int]$y){[DockReviewInput]::Aim($w,$proc.Id,$x,$y)}
function Picture([double]$fx,[double]$fy){return [GestureWindows]::ClientPoint($w,$proc.Id,$fx,$fy)}
function Fullscreen {return [ReviewFixesWindows]::Fullscreen($w)}
function Brightness {return [int](Get-CimInstance -Namespace root/wmi -ClassName WmiMonitorBrightness -Filter 'Active=TRUE' | Select-Object -First 1).CurrentBrightness}
function SetBrightness([int]$level){Get-CimInstance -Namespace root/wmi -ClassName WmiMonitorBrightnessMethods -Filter 'Active=TRUE' | Invoke-CimMethod -MethodName WmiSetBrightness -Arguments @{Timeout=[uint32]0;Brightness=[byte]$level} | Out-Null}
# Drag one finger from (fx, fy0) to (fx + dx, fy1) in steps. Returns observations taken while held.
function Swipe([double]$fx0,[double]$fy0,[double]$fx1,[double]$fy1,[int]$steps=12){
    $o=[ordered]@{hint=$false;responsive=$true}
    [GestureWindows]::Down($w,$proc.Id,(Picture $fx0 $fy0))
    try{
        foreach($i in 1..$steps){
            Start-Sleep -Milliseconds 30
            [GestureWindows]::Move($w,$proc.Id,(Picture ($fx0+($fx1-$fx0)*$i/$steps) ($fy0+($fy1-$fy0)*$i/$steps)))
            if([PlayerReviewWindows]::RespondsDuringClose($w,$proc.Id) -ne $true){$o.responsive=$false}
        }
        $clock=[Diagnostics.Stopwatch]::StartNew()
        $last=Picture $fx1 $fy1
        # Keep reporting the resting finger: Windows cancels an injected contact that stops updating.
        while($clock.ElapsedMilliseconds -lt 700 -and !$o.hint){if([SeekPreviewWindows]::VisibleHint($w,$proc.Id) -ne [IntPtr]::Zero){$o.hint=$true};Start-Sleep -Milliseconds 40;[GestureWindows]::Move($w,$proc.Id,$last)}
    }finally{[GestureWindows]::Up($w,$proc.Id)}
    $o.menu=[ReviewFixesWindows]::MenuWindow($proc.Id) -ne [IntPtr]::Zero
    return $o
}
try{
    $tools=Open-Phase0Tools $BinDirectory
    $clip=Join-Path $run 'generated.mp4'
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i','testsrc2=s=1280x720:r=30:d=120','-an','-c:v','libx264','-preset','ultrafast','-threads','2','-pix_fmt','yuv420p',$clip))
    $report.generatedSha256=(Get-FileHash $clip).Hash
    StartPlayer $clip
    [GlassReviewWindows]::Place($w,$proc.Id,1200);Start-Sleep -Milliseconds 400

    Case 'MOUSE-DRAG-PICTURE' {
        $before=Bounds;$state=PlayState
        $p=Picture .45 .4;Aim $p.X $p.Y
        [SeekPreviewWindows]::Button($w,$proc.Id,$true)
        try{
            Start-Sleep -Milliseconds 60
            foreach($i in 1..8){Aim ($p.X+10*$i) ($p.Y+6*$i);Start-Sleep -Milliseconds 40}
        }finally{[SeekPreviewWindows]::Button($w,$proc.Id,$false)}
        Start-Sleep -Milliseconds 300
        $after=Bounds;$dx=$after.Left-$before.Left;$dy=$after.Top-$before.Top
        $e.mouseDrag=[ordered]@{pointer=@(80,48);window=@($dx,$dy);sizeKept=($before.Size -eq $after.Size);playState=@($state,(PlayState))}
        Need ([Math]::Abs($dx-80) -le 3 -and [Math]::Abs($dy-48) -le 3) ('Window moved by '+$dx+','+$dy+' for an 80,48 drag.')
        Need ($before.Size -eq $after.Size) 'The drag resized the window.'
        Need ((PlayState) -eq $state) 'Dragging the picture toggled playback.'
    }
    Case 'MOUSE-CLICK-KEPT' {
        $p=Picture .45 .4;Aim $p.X $p.Y
        [SeekPreviewWindows]::Button($w,$proc.Id,$true);Start-Sleep -Milliseconds 50;[SeekPreviewWindows]::Button($w,$proc.Id,$false)
        WaitFor {(PlayState) -eq 'Play'} 'A click on the picture no longer paused.'
        Start-Sleep -Milliseconds 700
        [SeekPreviewWindows]::Button($w,$proc.Id,$true);Start-Sleep -Milliseconds 50;[SeekPreviewWindows]::Button($w,$proc.Id,$false)
        WaitFor {(PlayState) -eq 'Pause'} 'A second click did not resume.'
        Start-Sleep -Milliseconds 700
        $before=Bounds
        foreach($i in 1,2){[SeekPreviewWindows]::Button($w,$proc.Id,$true);Start-Sleep -Milliseconds 40;[SeekPreviewWindows]::Button($w,$proc.Id,$false);Start-Sleep -Milliseconds 60}
        WaitFor {Fullscreen} 'Double-click no longer entered fullscreen.'
        Start-Sleep -Milliseconds 500
        $e.doubleClickPlayState=PlayState
        Need ((PlayState) -eq 'Pause') 'Double-click did not restore the original playing state.'
    }
    Case 'MOUSE-DRAG-FULLSCREEN' {
        Need (Fullscreen) 'Fullscreen precondition missing.'
        $before=Bounds;$state=PlayState
        $p=Picture .45 .4;Aim $p.X $p.Y
        [SeekPreviewWindows]::Button($w,$proc.Id,$true)
        try{Start-Sleep -Milliseconds 60;foreach($i in 1..8){Aim ($p.X+10*$i) ($p.Y+6*$i);Start-Sleep -Milliseconds 40}}
        finally{[SeekPreviewWindows]::Button($w,$proc.Id,$false)}
        Start-Sleep -Milliseconds 300
        Need ((Bounds) -eq $before -and (Fullscreen)) 'A fullscreen drag moved or resized the window.'
        Need ((PlayState) -eq $state) 'A fullscreen drag toggled playback.'
        Key 0x7A;WaitFor {!(Fullscreen)} 'Fullscreen did not restore.'
        Start-Sleep -Milliseconds 500
    }
    Case 'TOUCH-VOLUME' {
        if((PlayState) -ne 'Pause'){Key 0x20;WaitFor {(PlayState) -eq 'Pause'} 'Playback did not resume.'}
        $v0=[GestureWindows]::Volume($w,$proc.Id)
        $down=Swipe .75 .3 .755 .62
        Start-Sleep -Milliseconds 600
        $v1=[GestureWindows]::Volume($w,$proc.Id)
        $up=Swipe .75 .62 .745 .45
        Start-Sleep -Milliseconds 600
        $v2=[GestureWindows]::Volume($w,$proc.Id)
        $e.volume=[ordered]@{start=$v0;afterDown=$v1;afterUp=$v2;hint=@($down.hint,$up.hint)}
        Need ($v1 -le $v0-20) ('Swiping down on the right lowered volume only from '+$v0+' to '+$v1+'.')
        Need ($v2 -ge $v1+10) ('Swiping up on the right raised volume only from '+$v1+' to '+$v2+'.')
        Need ($down.hint -and $up.hint) 'No hint was visible during the volume swipe.'
        Need (!$down.menu -and !$up.menu -and (PlayState) -eq 'Pause') 'A volume swipe opened the menu or toggled playback.'
    }
    Case 'TOUCH-BRIGHTNESS' {
        try{$script:originalBrightness=Brightness}catch{throw 'This machine reports no WMI display brightness.'}
        $b0=$originalBrightness
        $direction=if($b0 -ge 40){1}else{-1} # Down from a bright screen, up from a dim one.
        $o=Swipe .25 (.45-.12*$direction) .255 (.45+.12*$direction)
        $clock=[Diagnostics.Stopwatch]::StartNew();$b1=$b0
        while($clock.ElapsedMilliseconds -lt 3000){$b1=Brightness;if([Math]::Abs($b1-$b0) -ge 10){break};Start-Sleep -Milliseconds 150}
        $e.brightness=[ordered]@{start=$b0;after=$b1;direction=$(if($direction -gt 0){'down'}else{'up'});hint=$o.hint;responsive=$o.responsive}
        Need ((($b0-$b1)*$direction) -ge 10) ('Swiping on the left changed display brightness only from '+$b0+' to '+$b1+'.')
        Need $o.hint 'No hint was visible during the brightness swipe.'
        Need $o.responsive 'The player stopped answering during the brightness swipe.'
        Need (!$o.menu -and (PlayState) -eq 'Pause') 'A brightness swipe opened the menu or toggled playback.'
    }
    Case 'TOUCH-GESTURES-KEPT' {
        # Let the previous case's brightness settle: two equal readings half a second apart.
        $settle=[Diagnostics.Stopwatch]::StartNew();$last=Brightness
        do{Start-Sleep -Milliseconds 500;$now=Brightness;$stable=($now -eq $last);$last=$now}while(!$stable -and $settle.ElapsedMilliseconds -lt 4000)
        $v0=[GestureWindows]::Volume($w,$proc.Id);$b0=Brightness
        $o=Swipe .62 .5 .9 .53
        Start-Sleep -Milliseconds 600
        $o2=Swipe .4 .5 .12 .52
        Start-Sleep -Milliseconds 600
        $e.horizontal=[ordered]@{volume=@($v0,[GestureWindows]::Volume($w,$proc.Id));brightness=@($b0,(Brightness));playState=PlayState}
        Need ([GestureWindows]::Volume($w,$proc.Id) -eq $v0) 'A horizontal swipe changed the volume.'
        Need ([Math]::Abs((Brightness)-$b0) -le 1) 'A horizontal swipe changed the brightness.'
        Need (!$o.menu -and !$o2.menu -and (PlayState) -eq 'Pause') 'A horizontal swipe opened the menu or toggled playback.'
    }
    Case 'TASKBAR-ROUTING' {
        [GestureWindows]::ThumbClick($w,$proc.Id,103)
        WaitFor {(PlayState) -eq 'Play'} 'The Play/Pause thumbnail command did not pause.'
        [GestureWindows]::ThumbClick($w,$proc.Id,103)
        WaitFor {(PlayState) -eq 'Pause'} 'The Play/Pause thumbnail command did not resume.'
        # Next file is unavailable for a single file. The registry must refuse it without side effects.
        [GestureWindows]::ThumbClick($w,$proc.Id,402);Start-Sleep -Milliseconds 400
        Need ((PlayState) -eq 'Pause' -and !$proc.HasExited) 'An unavailable thumbnail command changed playback.'
    }
    if($TaskbarCheck){
        Case 'TASKBAR-BUTTONS' {
            # Runs the player's taskbar code in its own window: Explorer must accept the five buttons and an
            # update, and every glyph must render. The thumbnail popup itself needs a person to hover it.
            $check=(Get-Phase0LocalItem $TaskbarCheck).FullName
            $sheet=Join-Path $run 'taskbar-glyphs.png'
            $p=Start-Process -FilePath $check -ArgumentList ('"'+$sheet+'"') -PassThru -Wait -WindowStyle Normal
            $e.taskbarCheck=[ordered]@{exit=$p.ExitCode;glyphSheet=$(if(Test-Path $sheet){(Get-FileHash $sheet).Hash}else{$null})}
            Need ($p.ExitCode -eq 0) ('The taskbar check failed with exit code '+$p.ExitCode+'.')
        }
    }else{$cases.Add([ordered]@{id='TASKBAR-BUTTONS';status='NOT_TESTED';reason='No taskbar check executable was given.'})}
    $report.status=if(@($cases|Where-Object status -ne 'PASS').Count){'FAIL'}else{'PASS'}
}finally{
    try{StopPlayer}finally{
        if($null -ne $originalBrightness){try{SetBrightness $originalBrightness;$report.brightnessRestored=$originalBrightness}catch{$report.brightnessRestored='FAILED'}}
        if($tools){foreach($f in $tools.Values){$f.Dispose()}}
        Write-Phase0Json (Join-Path $run 'result.json') $report
        Write-Output $run
    }
}
