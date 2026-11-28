#requires -Version 5.1
# LOCAL-REVIEW-FIXES-1128: speed-panel focus, Space repeat and unavailable menu rows on generated video.
[CmdletBinding()]param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'review-fixes'
$exe=(Get-Phase0LocalItem $Executable).FullName
$marker=Get-Content -Raw (Join-Path (Split-Path $exe) 'resume-observer.profile')|ConvertFrom-Json
if([IO.Path]::GetFileName($exe) -cne 'resume-ui-observer.exe' -or (Get-FileHash $exe).Hash -ne $marker.observer){throw 'Use the staged disposable settings observer.'}
foreach($s in 'PlayerReviewWindows','PlayerSurfaceWindows','GlassReviewWindows','FolderNavigationMenu','FullscreenDockWindows','ReviewFixesWindows'){
    Add-Type -Path (Join-Path $PSScriptRoot ($s+'.cs')) -ReferencedAssemblies 'System.Drawing','System.Windows.Forms'
}
[void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
$cases=[Collections.Generic.List[object]]::new()
$e=[ordered]@{}
$report=[ordered]@{utc=[DateTime]::UtcNow.ToString('o');windows=[Environment]::OSVersion.Version.ToString();release=$marker.player;observer=$marker.observer;
    runtime=(Get-FileHash (Join-Path (Split-Path $exe) 'runtime/mpv.exe')).Hash;acceptance=(Get-FileHash (Join-Path $PSScriptRoot '../acceptance/LOCAL-REVIEW-FIXES-1128.md')).Hash;cases=$cases;evidence=$e}
$proc=$null;$tools=$null
$panelIds=@(2,330,331,332)
function Need([bool]$condition,[string]$why){if(!$condition){throw $why}}
function WaitFor([scriptblock]$probe,[string]$why,[int]$limit=5000){
    $clock=[Diagnostics.Stopwatch]::StartNew()
    do{if(&$probe){return};Start-Sleep -Milliseconds 55}while($clock.ElapsedMilliseconds -lt $limit)
    throw $why
}
function Case([string]$name,[scriptblock]$work){
    try{&$work;$cases.Add([ordered]@{id=$name;status='PASS'})}
    catch{$cases.Add([ordered]@{id=$name;status='FAIL';reason=$_.Exception.GetBaseException().Message})}
}
function StartPlayer([string]$file){
    $si=[Diagnostics.ProcessStartInfo]::new();$si.FileName=$exe;$si.WorkingDirectory=Split-Path $exe
    $si.UseShellExecute=$false;$si.WindowStyle='Normal';$si.Arguments='"'+$file+'"'
    $script:proc=[Diagnostics.Process]::Start($si)
    WaitFor {$script:w=[PlayerReviewWindows]::MainWindow($proc.Id);$w -ne [IntPtr]::Zero} 'No player window.'
    [PlayerSurfaceWindows]::ShowPlayer($w,$proc.Id)
    WaitFor {[PlayerReviewWindows]::ActivateExpected($w,$proc.Id,$w) -or [FolderNavigationMenu]::ActivateFreshPlayer($w,$proc.Id)} 'No keyboard focus.'
    WaitFor {[PlayerReviewWindows]::ButtonName($w,$proc.Id,103) -eq 'Pause'} 'No generated playback.' 10000
}
function StopPlayer {
    if(!$proc){return}
    if(!$proc.HasExited){
        [PlayerReviewWindows]::DismissMenu($w,$proc.Id);[PlayerReviewWindows]::Close($w,$proc.Id)
        Need ($proc.WaitForExit(7000)) 'Observer did not close.'
    }
    $proc.Dispose();$script:proc=$null
}
function Key([int]$key,[int]$mod=0){[PlayerReviewWindows]::Key($w,$proc.Id,$mod,$key);Start-Sleep -Milliseconds 90}
function Focused {return [GlassReviewWindows]::FocusedId($w,$proc.Id)}
function Rate {return [PlayerReviewWindows]::ReadRate($w,$proc.Id,$false)}
function Panel {return [FullscreenDockWindows]::Panel($w,$proc.Id)}
function OpenPanelByKeyboard {
    foreach($i in 1..24){Key 9;if((Focused) -eq 114){break}}
    Need ((Focused) -eq 114) 'Tab did not reach the speed control.'
    Key 13;WaitFor {(Panel) -ne [IntPtr]::Zero} 'Enter did not open the speed panel.'
    Need ($panelIds -contains (Focused)) 'Opening the panel did not focus a panel button.'
}
try{
    $tools=Open-Phase0Tools $BinDirectory
    $clip=Join-Path $run 'generated.mp4'
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i','color=c=0x19A868:s=640x360:r=24:d=120','-an','-c:v','libx264','-preset','ultrafast','-threads','2','-pix_fmt','yuv420p',$clip))
    $report.generatedSha256=(Get-FileHash $clip).Hash
    StartPlayer $clip
    Case 'SPEED-FOCUS-F11' {
        OpenPanelByKeyboard
        $rate=Rate
        Key 0x7A
        WaitFor {(Panel) -eq [IntPtr]::Zero -and [ReviewFixesWindows]::Fullscreen($w)} 'F11 did not hide the panel and enter fullscreen.'
        $e.focusAfterF11=Focused
        Need ($panelIds -notcontains (Focused)) 'Focus stayed on a hidden speed-panel button.'
        Key 0x20;Start-Sleep -Milliseconds 500
        $e.rateAfterSpace=Rate
        Need ((Rate) -ceq $rate) ('Space after F11 changed the speed to '+(Rate))
        Key 0x1B
        WaitFor {![ReviewFixesWindows]::Fullscreen($w)} 'Escape did not leave fullscreen after the panel closed.'
        if([PlayerReviewWindows]::ButtonName($w,$proc.Id,103) -ne 'Pause'){Key 0x20}
    }
    Case 'SPEED-REPEAT' {
        WaitFor {[PlayerReviewWindows]::ButtonName($w,$proc.Id,103) -eq 'Pause'} 'Playback did not resume.'
        foreach($i in 1..24){Key 9;if((Focused) -eq 114){break}}
        Need ((Focused) -eq 114) 'Tab did not reach the speed control.'
        $rate=Rate
        [PlayerReviewWindows]::Press($w,$proc.Id,0,0x20,12);Start-Sleep -Milliseconds 500
        WaitFor {(Panel) -ne [IntPtr]::Zero} 'Holding Space did not open the panel.'
        $e.rateAfterHeldSpace=Rate
        Need ((Rate) -ceq $rate) ('Holding Space changed the speed to '+(Rate))
        Key 0x20;Start-Sleep -Milliseconds 400
        $e.rateAfterSinglePress=Rate
        Need ((Rate) -cne $rate) 'A single Space press on a focused step button no longer changes the speed.'
        Key 0x1B;WaitFor {(Panel) -eq [IntPtr]::Zero} 'Escape did not close the panel.'
        Need ((Focused) -eq 114) 'Escape did not return focus to the Speed control.'
    }
    Case 'SPEED-FOCUS-CLOSE' {
        OpenPanelByKeyboard
        Key 0x57 3
        WaitFor {(Panel) -eq [IntPtr]::Zero} 'Ctrl+Shift+W did not hide the panel.'
        $e.focusAfterClose=Focused
        Need ($panelIds -notcontains (Focused)) 'Focus stayed on a hidden speed-panel button after closing the source.'
    }
    StopPlayer
    StartPlayer $clip
    Case 'MENU-GREYED' {
        Key 0x5D
        WaitFor {[ReviewFixesWindows]::MenuWindow($proc.Id) -ne [IntPtr]::Zero} 'The context menu did not open.'
        Need ([ReviewFixesWindows]::GrayedCount($proc.Id) -gt 0) 'The context menu has no unavailable rows to check.'
        $index=-1;$grayed=$false
        foreach($i in 1..40){
            Key 0x28
            $at=[ReviewFixesWindows]::Highlighted($proc.Id,[ref]$grayed)
            if($at -ge 0 -and $grayed){$index=$at;break}
        }
        Need ($index -ge 0) 'Arrow keys never landed on an unavailable row.'
        $on=[ReviewFixesWindows]::RowPixels($proc.Id,$w,$index)
        Key 0x28
        $off=[ReviewFixesWindows]::RowPixels($proc.Id,$w,$index)
        $diff=[ReviewFixesWindows]::Differences($on,$off)
        $e.greyedRow=[ordered]@{index=$index;pixels=$on.Length;changedWhenHighlighted=$diff}
        Need ($diff -gt $on.Length/100) 'The highlighted unavailable row looks the same as when it is not highlighted.'
        Key 0x1B;Key 0x1B
    }
    $report.status=if(@($cases|Where-Object status -ne 'PASS').Count){'FAIL'}else{'PASS'}
}finally{
    try{StopPlayer}finally{
        if($tools){foreach($f in $tools.Values){$f.Dispose()}}
        Write-Phase0Json (Join-Path $run 'result.json') $report
        Write-Output $run
    }
}
