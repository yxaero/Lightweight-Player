#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [string]$GeneratedFixture,
    [switch]$Baseline,
    [switch]$WindowPaintOnly
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'surface-visual'
$exe=(Get-Item -LiteralPath $Executable).FullName
$marker=Get-Content -Raw -LiteralPath (Join-Path (Split-Path $exe) 'resume-observer.profile') | ConvertFrom-Json
if([IO.Path]::GetFileName($exe) -cne 'resume-ui-observer.exe' -or (Get-FileHash -LiteralPath $exe).Hash -cne $marker.observer) {throw 'A matching disposable-settings observer is required.'}
foreach($file in 'PlayerReviewWindows.cs','DirectUrlWindows.cs','FolderNavigationMenu.cs','SeekPreviewWindows.cs','PlayerSurfaceWindows.cs') {
    Add-Type -Path (Join-Path $PSScriptRoot $file) -ReferencedAssemblies 'System.Drawing','System.Windows.Forms'
}
[void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
$report=[ordered]@{mode=if($Baseline){'baseline'}else{'candidate'};utc=[DateTime]::UtcNow.ToString('o');
    os=[Environment]::OSVersion.Version.ToString();shipping=$marker.player;observer=$marker.observer;
    chromeContract=(Get-FileHash (Join-Path $PSScriptRoot '../acceptance/UI-LOCAL-CONSISTENCY.md')).Hash;
    runtime=(Get-FileHash (Join-Path (Split-Path $exe) 'runtime/mpv.exe')).Hash;
    highContrast=[PlayerSurfaceWindows]::HighContrast();surfaces=[ordered]@{};observations=[ordered]@{};status='NOT_TESTED'}
$proc=$null
function WaitFor([scriptblock]$check,[string]$why,[int]$timeoutMs=5700){
    $timer=[Diagnostics.Stopwatch]::StartNew()
    do {if (& $check){return};Start-Sleep -Milliseconds 40} while ($timer.ElapsedMilliseconds -lt $timeoutMs)
    throw $why
}
function Need([bool]$ok,[string]$why){if(!$ok){throw $why}}
function Key([int]$vk,[int]$mod=0){[PlayerReviewWindows]::Key($window,$proc.Id,$mod,$vk);Start-Sleep -Milliseconds 90}
function Command([int]$id){[PlayerReviewWindows]::MenuCommand($window,$proc.Id,$id);Start-Sleep -Milliseconds 100}
function Popup([int]$id){[PlayerSurfaceWindows]::Popup($proc.Id,$id)}
function Panel([string]$cls){[PlayerSurfaceWindows]::Child($window,$proc.Id,$cls)}
function Url{[DirectUrlWindows]::Panel($window,$proc.Id)}
function OpenMenu{[FolderNavigationMenu]::Open($window,$proc.Id);WaitFor { (Popup 433) -ne [IntPtr]::Zero } 'Main menu absent'}
function CloseMenu{[PlayerReviewWindows]::DismissMenu($window,$proc.Id);WaitFor { (Popup 0) -eq [IntPtr]::Zero } 'Menu did not close'}
function Shot([string]$name,[IntPtr]$hwnd,[switch]$PixelsOnly) {
    Start-Sleep -Milliseconds 170
    $file=if(!$PixelsOnly){Join-Path $run ($name+'.png')}else{''}
    $paint=[PlayerSurfaceWindows]::Inspect($hwnd,$proc.Id,$file)
    $entry=[ordered]@{width=$paint.Width;height=$paint.Height;dark=$paint.Dark;pale=$paint.Pale;amber=$paint.Amber}
    if($file){$entry.png=(Get-FileHash -LiteralPath $file).Hash}
    $report.surfaces[$name]=$entry
    if(!$Baseline -and !$report.highContrast){Need ($paint.Dark -gt .6) ($name+' is predominantly brighter than the player controls.')}
}
function Launch([string]$media='') {
    $info=[Diagnostics.ProcessStartInfo]::new();$info.FileName=$exe;$info.UseShellExecute=$false;$info.WindowStyle='Normal'
    $info.WorkingDirectory=Split-Path $exe
    if($media){$info.Arguments='"'+$media+'"'}
    $script:proc=[Diagnostics.Process]::Start($info)
    WaitFor {$script:window=[PlayerReviewWindows]::MainWindow($proc.Id);$window -ne [IntPtr]::Zero} 'Player absent'
    [PlayerSurfaceWindows]::ShowPlayer($window,$proc.Id)
    if($WindowPaintOnly) {
        Start-Sleep -Milliseconds 400
        $report.dpi=[PlayerSurfaceWindows]::GetDpiForWindow($window)
        return
    }
    $shell=New-Object -ComObject WScript.Shell
    Add-Type -AssemblyName UIAutomationClient
    try {[Windows.Automation.AutomationElement]::FromHandle($window).SetFocus()} catch {}
    try {WaitFor {[void]$shell.AppActivate($proc.Id);[PlayerReviewWindows]::ActivateExpected($window,$proc.Id,$window) -or [FolderNavigationMenu]::ActivateFreshPlayer($window,$proc.Id) -or [PlayerSurfaceWindows]::ActivateAtCanvas($window,$proc.Id)} 'Could not activate the test player'}
    catch {throw ('Could not activate the test player. '+[PlayerSurfaceWindows]::StartupState($window,$proc.Id))}
    $report.dpi=[PlayerSurfaceWindows]::GetDpiForWindow($window)
}
function CloseTestWindow{
    if($proc -and !$proc.HasExited) {
        [PlayerReviewWindows]::DismissMenu($window,$proc.Id);[PlayerReviewWindows]::CancelOwnDialog($window,$proc.Id)
        [PlayerReviewWindows]::Close($window,$proc.Id)
        Need ($proc.WaitForExit(7000)) 'Player did not exit within seven seconds'
    }
}
try {
    Launch
    if ($WindowPaintOnly) {
        $report.input='Targeted window/control messages. Foreground keyboard and pointer assertions are separate.'
        Command 433
        $urlClass='#32770'
        WaitFor {(Panel $urlClass) -ne [IntPtr]::Zero} 'URL card absent'
        Shot 'url' (Panel $urlClass)
        Need (![PlayerSurfaceWindows]::Checked((Panel $urlClass),$proc.Id,2405)) 'Early option initially checked'
        [PlayerSurfaceWindows]::FillUrl((Panel $urlClass),$proc.Id,'https://example.invalid/video.mp4')
        Need ([PlayerSurfaceWindows]::Enabled([PlayerSurfaceWindows]::GetDlgItem((Panel $urlClass),1),$proc.Id)) 'Open not enabled for generated address'
        [PlayerSurfaceWindows]::ControlClick((Panel $urlClass),$proc.Id,2405)
        Need ([PlayerSurfaceWindows]::Checked((Panel $urlClass),$proc.Id,2405)) 'Checkbox did not toggle'
        Shot 'url-checked' (Panel $urlClass)
        [PlayerSurfaceWindows]::Resize($window,$proc.Id,480)
        Shot 'url-compact' (Panel $urlClass)
        foreach($id in 2401,2405,1,2403,2){
            Need ([PlayerSurfaceWindows]::ExposedInPlayer($window,(Panel $urlClass),$proc.Id,$id)) ('Canvas or dock occludes URL control after resizing: '+$id)
        }
        $report.observations.resizeWhileOpen='The address, checkbox and all three actions remain the topmost child-panel targets.'
        [PlayerSurfaceWindows]::ControlClick((Panel $urlClass),$proc.Id,2)
        WaitFor {(Panel $urlClass) -eq [IntPtr]::Zero} 'Cancel did not dismiss URL'
        [PlayerSurfaceWindows]::Resize($window,$proc.Id,900)
        [PlayerSurfaceWindows]::OpenContext($window,$proc.Id)
        WaitFor {(Popup 433) -ne [IntPtr]::Zero} 'Main menu absent'
        Shot 'menu' (Popup 433)
        for($i=0;$i -lt 30 -and ![PlayerSurfaceWindows]::GroupHighlighted((Popup 433),$proc.Id,'Settings');$i++) {
            [PlayerSurfaceWindows]::PostKey((Popup 433),$proc.Id,0x28);Start-Sleep -Milliseconds 30
        }
        $report.observations.targetedMenuArrows=[PlayerSurfaceWindows]::GroupHighlighted((Popup 433),$proc.Id,'Settings')
        Need $report.observations.targetedMenuArrows 'Arrow keys did not select Settings'
        [PlayerSurfaceWindows]::PostKey((Popup 433),$proc.Id,0x27)
        WaitFor {(Popup 302) -ne [IntPtr]::Zero} 'Submenu failed to open from the selected group'
        Shot 'settings' (Popup 302)
        [PlayerSurfaceWindows]::PostKey((Popup 302),$proc.Id,0x1b)
        WaitFor {(Popup 302) -eq [IntPtr]::Zero} 'Escape failed to leave Settings'
        CloseMenu;[PlayerSurfaceWindows]::OpenContext($window,$proc.Id)
        WaitFor {(Popup 433) -ne [IntPtr]::Zero} 'Main menu absent after dismissal'
        for($i=0;$i -lt 30 -and ![PlayerSurfaceWindows]::Highlighted((Popup 433),$proc.Id,433);$i++){
            [PlayerSurfaceWindows]::PostKey((Popup 433),$proc.Id,0x28);Start-Sleep -Milliseconds 30
        }
        Need ([PlayerSurfaceWindows]::Highlighted((Popup 433),$proc.Id,433)) 'Arrow keys did not reach the URL option'
        Shot 'menu-selection' (Popup 433)
        [PlayerSurfaceWindows]::PostKey((Popup 433),$proc.Id,0x0d)
        WaitFor {(Panel $urlClass) -ne [IntPtr]::Zero} 'Enter did not dispatch the selected URL option'
        Need (![PlayerSurfaceWindows]::Checked((Panel $urlClass),$proc.Id,2405)) 'Checkbox did not reset for new request'
        [PlayerSurfaceWindows]::ControlClick((Panel $urlClass),$proc.Id,2)
        $report.observations.targetedMenuCommand='Down/Right/Escape/Down/Enter traversed native HMENU and activated Open URL'
        foreach($spec in @(@(109,310,'decoder'),@(302,303,'components'),@(300,0,'camera'))) {
            Command $spec[0]
            WaitFor {(Popup $spec[1]) -ne [IntPtr]::Zero} ('Missing '+$spec[2]+' menu')
            Shot $spec[2] (Popup $spec[1]) -PixelsOnly:($spec[2] -eq 'camera')
            CloseMenu
        }
        foreach($panel in @(@(403,'LightweightPlayerPlaylist','playlist'),@(424,'LightweightPlayerInspector','info'),@(425,'LightweightPlayerInspector','details'),@(426,'LightweightPlayerInspector','captions'))) {
            Command $panel[0]
            WaitFor {(Panel $panel[1]) -ne [IntPtr]::Zero} ('Missing '+$panel[2])
            Shot $panel[2] (Panel $panel[1]);Command $panel[0]
        }
        Command 383
        WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -ne [IntPtr]::Zero} 'Shortcut editor absent'
        $dialog=[PlayerReviewWindows]::Dialog($window,$proc.Id)
        Shot 'shortcuts' $dialog
        [PlayerReviewWindows]::DialogButton($window,$proc.Id,$dialog,2)
        CloseTestWindow
        $report.status='PASS'
        return
    }
    Key 0x55 1;WaitFor {(Url) -ne [IntPtr]::Zero} 'Ctrl+U did not open the URL card'
    Need ([DirectUrlWindows]::EditFocused($window,$proc.Id)) 'Address field lacks initial focus'
    Need (!([DirectUrlWindows]::Enabled($window,$proc.Id,1))) 'Open was enabled with an empty address'
    Need (!([DirectUrlWindows]::Checked($window,$proc.Id,2405))) 'Early playback was enabled on fresh open'
    Shot 'url' (Url)
    [DirectUrlWindows]::Fill($window,$proc.Id,'https://example.invalid/check.mp4')
    WaitFor {[DirectUrlWindows]::Enabled($window,$proc.Id,1)} 'Typing did not enable Open'
    Key 9;Key 0x20
    Need ([DirectUrlWindows]::Checked($window,$proc.Id,2405)) 'Tab/Space did not toggle the checkbox'
    Shot 'url-checked' (Url)
    [DirectUrlWindows]::Click($window,$proc.Id,2403)
    # SendInput queues the real click. A synchronous WM_GETTEXT can arrive before the button-up.
    WaitFor { [DirectUrlWindows]::Text($window,$proc.Id,2401) -eq '' } 'Clear kept address text' 1000
    [DirectUrlWindows]::Click($window,$proc.Id,2)
    WaitFor {(Url) -eq [IntPtr]::Zero} 'Cancel did not close URL'
    $report.observations.urlEntryAndCancel='PASS'
    [PlayerSurfaceWindows]::Resize($window,$proc.Id,480);Key 0x55 1
    WaitFor {[DirectUrlWindows]::Bounded($window,$proc.Id)} 'Compact URL extends outside the player'
    $panelBounds=[PlayerSurfaceWindows]::Bounds((Url),$proc.Id)
    foreach($id in 2401,2402,2405,1,2403,2){
        $r=[PlayerSurfaceWindows]::Bounds([PlayerSurfaceWindows]::GetDlgItem((Url),$id),$proc.Id)
        Need ($r.L -ge $panelBounds.L -and $r.T -ge $panelBounds.T -and $r.R -le $panelBounds.R -and $r.B -le $panelBounds.B) ('Clipped compact URL control '+$id)
    }
    Need (!([DirectUrlWindows]::Checked($window,$proc.Id,2405))) 'Option persisted across a fresh open'
    Shot 'url-compact' (Url);Key 0x1b
    WaitFor {(Url) -eq [IntPtr]::Zero} 'Escape did not dismiss URL'
    [PlayerSurfaceWindows]::Resize($window,$proc.Id,900)
    OpenMenu
    $report.observations.mouseMenuRowDip=[PlayerSurfaceWindows]::MenuRowDip((Popup 433),$proc.Id,433)
    Need (![FolderNavigationMenu]::Read($proc.Id,301).Enabled) 'Close source was enabled with no media'
    Shot 'menu' (Popup 433)
    WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$false,'Settings')} 'Settings group inaccessible to pointer'
    Key 0x27
    WaitFor {(Popup 302) -ne [IntPtr]::Zero} 'Options submenu did not open'
    Shot 'settings' (Popup 302)
    Key 0x1b;WaitFor {(Popup 302) -eq [IntPtr]::Zero} 'Escape failed to leave submenu'
    CloseMenu;OpenMenu
    for($i=0; $i -lt 30 -and ![PlayerSurfaceWindows]::Highlighted((Popup 433),$proc.Id,433); $i++){Key 0x28}
    Need ([PlayerSurfaceWindows]::Highlighted((Popup 433),$proc.Id,433)) 'URL action could not be selected with arrow keys'
    Key 0x0d
    WaitFor {(Url) -ne [IntPtr]::Zero} 'Keyboard navigation failed to dispatch Open URL'
    Key 0x1b
    $report.observations.menuNavigation='PASS'
    Command 109;WaitFor {(Popup 310) -ne [IntPtr]::Zero} 'Decoder menu absent'
    Need ([FolderNavigationMenu]::Read($proc.Id,310).Checked) 'Initial automatic decode option is not checked'
    Shot 'decoder' (Popup 310);CloseMenu
    Command 302;WaitFor {(Popup 303) -ne [IntPtr]::Zero} 'Component menu absent'
    Shot 'components' (Popup 303);CloseMenu
    Command 300;WaitFor {(Popup 0) -ne [IntPtr]::Zero} 'Camera chooser absent'
    Shot 'camera' (Popup 0) -PixelsOnly;CloseMenu
    $report.observations.camera='Opened chooser, measured paint, dismissed without selecting a device'
    foreach($panel in @(@(403,'LightweightPlayerPlaylist','playlist'),@(424,'LightweightPlayerInspector','info'),@(425,'LightweightPlayerInspector','details'),@(426,'LightweightPlayerInspector','captions'))) {
        Command $panel[0]
        WaitFor {(Panel $panel[1]) -ne [IntPtr]::Zero} ('Missing '+$panel[2])
        Shot $panel[2] (Panel $panel[1]);Key 0x1b
        WaitFor {(Panel $panel[1]) -eq [IntPtr]::Zero} ('Escape failed to dismiss '+$panel[2])
    }
    Command 383
    WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -ne [IntPtr]::Zero} 'Shortcut editor absent'
    $dialog=[PlayerReviewWindows]::Dialog($window,$proc.Id)
    Need ([PlayerSurfaceWindows]::DragShortcutList($dialog,$proc.Id)) 'Mouse drag of the shortcut scrollbar did not move its native list'
    $report.observations.dragNativeShortcutThumb='PASS'
    [PlayerReviewWindows]::DialogEdit($window,$proc.Id,$dialog,4101,'seek')
    Shot 'shortcuts' $dialog
    [PlayerReviewWindows]::KeyInDialog($window,$proc.Id,$dialog,0,0x1b)
    WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -eq [IntPtr]::Zero} 'Shortcut dialog did not cancel'
    $report.observations.panelRoutes='PASS'
    CloseTestWindow
    if ($GeneratedFixture) {
        $expected='B4E1EF19167B57974F9615F4DCB84118BCFA5728F779D09CC967B22314749800'
        Need ((Get-FileHash -LiteralPath $GeneratedFixture).Hash -ceq $expected) 'Expected independently generated video'
        $clip=Join-Path $run 'Generated.mp4'
        Copy-Item -LiteralPath $GeneratedFixture -Destination $clip
        Launch $clip
        WaitFor {[PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Pause'} 'Generated video did not start'
        Key 0x20;Command 109
        WaitFor {(Popup 310) -ne [IntPtr]::Zero} 'Generated video decoder popup unavailable'
        $stream=[FolderNavigationMenu]::ReadLabel($proc.Id,'Stream codec ID')
        Need ($stream -and $stream.Text -match 'h264') 'The generated AVC decoder menu did not retain its stream codec ID'
        Shot 'decoder-playing' (Popup 310)
        $report.observations.generatedStreamCodecId='h264'
        CloseMenu;[SeekPreviewWindows]::Leave($window,$proc.Id)
        WaitFor {[SeekPreviewWindows]::RailVisible($window,$proc.Id)} 'Video dock unavailable'
        [void][SeekPreviewWindows]::TouchRail($window,$proc.Id,.4,$true)
        try {Start-Sleep -Milliseconds 100} finally {[SeekPreviewWindows]::EndTouch($window,$proc.Id,$false)}
        Start-Sleep -Milliseconds 220
        Command 102
        WaitFor {(Popup 433) -ne [IntPtr]::Zero} 'Main menu absent after touch contact and menu command'
        $report.observations.touchMenuRowDip=[PlayerSurfaceWindows]::MenuRowDip((Popup 433),$proc.Id,433)
        Need ($report.observations.touchMenuRowDip -ge 40) 'Injected-touch menu rows are too small'
        CloseMenu;CloseTestWindow
        $report.observations.generatedFixture=$expected
    }
    $report.status='PASS'
} catch {
    $report.status='FAIL';$report.error=$_.Exception.GetBaseException().Message;throw
} finally {
    try {CloseTestWindow} finally {Write-Phase0Json (Join-Path $run 'result.json') $report;Write-Output $run}
}
