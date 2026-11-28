#requires -Version 5.1
[CmdletBinding()]param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [Parameter(Mandatory)][string]$NativeCompiler
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'pixel-notices'
$exe=(Get-Phase0LocalItem $Executable).FullName
$profile=Get-Content -Raw (Join-Path (Split-Path $exe) 'resume-observer.profile') | ConvertFrom-Json
if([IO.Path]::GetFileName($exe) -cne 'resume-ui-observer.exe' -or (Get-FileHash $exe).Hash -ne $profile.observer){throw 'Use a matching disposable observer.'}
foreach($type in 'PlayerReviewWindows','PlayerSurfaceWindows','GlassReviewWindows','FolderNavigationMenu','PixelAuditCorners'){
    Add-Type -Path (Join-Path $PSScriptRoot ($type+'.cs')) -ReferencedAssemblies 'System.Drawing','System.Windows.Forms'
}
$uia=Join-Path $run 'pixel-accessibility.exe'
$compiler=(Get-Phase0LocalItem $NativeCompiler).FullName
if((Get-FileHash $compiler).Hash -cne '539645F7B9C9135F9CAEA0FA72763418E44EB4220B8A332DD77AC1BE0506B210' -or
   (Get-FileHash (Join-Path (Split-Path $compiler) 'clang-21.exe')).Hash -cne '3A2CC884B1FC7C06BF130514F648752F86173F6E94F6B7D8CCC09E7E7A6B7650'){throw 'Use the recorded native test compiler.'}
& $compiler -std=c++20 -municode -static -O2 -Wall -Wextra -Wpedantic -Werror (Join-Path $PSScriptRoot 'pixel_audit_accessibility.cpp') -lole32 -loleaut32 -luuid -o $uia
if($LASTEXITCODE -ne 0){throw 'Failed to build the independent accessibility client.'}
function Accessibility([IntPtr]$hwnd,[string]$kind,[string]$expected){
    $json=& $uia ($proc.Id.ToString()) ($hwnd.ToInt64().ToString()) $kind $expected
    if($LASTEXITCODE -ne 0){throw 'The accessibility client rejected the target or failed.'}
    return ($json|ConvertFrom-Json)
}
Add-Type -TypeDefinition 'using System; using System.Runtime.InteropServices; public static class NoticeFocus { [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow(); }'
[void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
$rows=[ordered]@{}
$problems=[Collections.Generic.List[string]]::new()
$report=[ordered]@{utc=[DateTime]::UtcNow.ToString('o');machine='XPS';release=$profile.player;observer=$profile.observer;runtime=(Get-FileHash (Join-Path (Split-Path $exe) 'runtime/mpv.exe')).Hash;contract=(Get-FileHash (Join-Path $PSScriptRoot '../acceptance/UI-LOCAL-PIXEL-AUDIT.md')).Hash;harness=(Get-FileHash $PSCommandPath).Hash;surfaces=$rows;status='NOT_TESTED'}
$report.accessibilitySource=(Get-FileHash (Join-Path $PSScriptRoot 'pixel_audit_accessibility.cpp')).Hash
$report.accessibilityClient=(Get-FileHash $uia).Hash
function Await([scriptblock]$check,[string]$reason){
    $watch=[Diagnostics.Stopwatch]::StartNew()
    do{if(&$check){return};Start-Sleep -Milliseconds 35}while($watch.ElapsedMilliseconds -lt 7500)
    throw $reason
}
function Notice([string]$name,[int]$id,[string]$title,[string]$file,[string]$expected,[string]$action){
    [PlayerReviewWindows]::MenuCommand($window,$proc.Id,$id)
    Await {$script:picker=[PlayerReviewWindows]::Dialog($window,$proc.Id);$picker -ne [IntPtr]::Zero} 'File picker did not open.'
    $stock=Accessibility $picker 'stock' '-'
    $report.stockButton=$stock
    if(!$stock.valid){throw ('The accessibility client failed its stock Windows button control ('+$stock.role+').')}
    [PlayerReviewWindows]::Submit($window,$proc.Id,$picker,$file)
    Await {
        $script:dialog=[PlayerReviewWindows]::Dialog($window,$proc.Id)
        $dialog -ne [IntPtr]::Zero -and [PlayerReviewWindows]::OwnedDialogTitle($window,$proc.Id,$dialog) -ceq $title -and
        [NoticeFocus]::GetForegroundWindow() -eq $dialog
    } ('Owned foreground message did not open for '+$name)
    if([PlayerSurfaceWindows]::Enabled($window,$proc.Id)){throw 'The notice did not disable the player owner.'}
    $body=[PlayerReviewWindows]::DialogText($window,$proc.Id,$dialog,4202,'Edit')
    if($body -cne $expected){throw ('Complete expected message absent for '+$name)}
    $button=[PlayerSurfaceWindows]::GetDlgItem($dialog,1)
    $ok=Accessibility $button 'button' '-'
    if(!$ok.valid){$problems.Add('Accessible standard OK button missing in '+$name)}
    $field=Accessibility ([PlayerSurfaceWindows]::GetDlgItem($dialog,4202)) 'body' $expected
    if(!$field.valid){$problems.Add('Complete read-only notice text unavailable in '+$name)}
    $box=[GlassReviewWindows]::Bounds($dialog,$proc.Id)
    $work=[Windows.Forms.Screen]::FromHandle($dialog).WorkingArea
    if(!$work.Contains($box)){throw 'The notification extends beyond the screen work area.'}
    foreach($control in 4201,4202,1){
        $r=[GlassReviewWindows]::Bounds([PlayerSurfaceWindows]::GetDlgItem($dialog,$control),$proc.Id)
        if(!$box.Contains($r)){throw 'A notice action or label is clipped.'}
    }
    $client=[GlassReviewWindows]::Client($window,$proc.Id)
    if(!$client.Contains($box)){throw 'Notice leaves the exposed generated player area.'}
    Start-Sleep -Milliseconds 120
    $png=Join-Path $run ($name+'.png')
    $bmp=[PixelAuditCorners]::Capture($window,$proc.Id,$box)
    try{$bmp.Save($png,[Drawing.Imaging.ImageFormat]::Png)}finally{$bmp.Dispose()}
    switch($action){
        'Enter' {[PlayerReviewWindows]::ConfirmNotice($window,$proc.Id)}
        'Escape'{[PlayerReviewWindows]::KeyInDialog($window,$proc.Id,$dialog,0,27)}
        'OK'    {[PlayerReviewWindows]::DialogButton($window,$proc.Id,$dialog,1)}
        'Invoke'{$invoked=Accessibility $button 'invoke' '-';if(!$invoked.valid){throw 'UI Automation Invoke failed.'}}
    }
    Await {[PlayerReviewWindows]::Dialog($window,$proc.Id) -eq [IntPtr]::Zero -and [NoticeFocus]::GetForegroundWindow() -eq $window -and [PlayerSurfaceWindows]::Enabled($window,$proc.Id)} 'Focus did not return to the enabled owner.'
    $rows[$name]=[ordered]@{title=$title;text=$body;width=$box.Width;height=$box.Height;okId=1;buttonAccessibility=$ok;bodyAccessibility=$field;dismissed=$action;restoredForeground=$true;png=(Get-FileHash $png).Hash}
}
$proc=$null
try{
    $badProfile=Join-Path $run 'Generated-shortcut-profile.json'
    [IO.File]::WriteAllText($badProfile,'{')
    $invalidComponent=Join-Path $run 'Generated-invalid.exe'
    [IO.File]::WriteAllText($invalidComponent,'Generated plain text for validation.')
    $before=(Get-FileHash (Join-Path (Split-Path $exe) 'runtime/mpv.exe')).Hash
    $si=[Diagnostics.ProcessStartInfo]::new();$si.FileName=$exe;$si.UseShellExecute=$false;$si.WindowStyle='Normal';$si.WorkingDirectory=Split-Path $exe
    $proc=[Diagnostics.Process]::Start($si)
    Await {$script:window=[PlayerReviewWindows]::MainWindow($proc.Id);$window -ne [IntPtr]::Zero} 'No player.'
    [PlayerSurfaceWindows]::ShowPlayer($window,$proc.Id)
    Await {[PlayerReviewWindows]::ActivateExpected($window,$proc.Id,$window) -or [FolderNavigationMenu]::ActivateFreshPlayer($window,$proc.Id) -or [PlayerSurfaceWindows]::ActivateAtCanvas($window,$proc.Id)} 'Player did not acquire focus.'
    [GlassReviewWindows]::Place($window,$proc.Id,1440)
    $report.dpi=[PlayerSurfaceWindows]::GetDpiForWindow($window)
    $keys='Invalid shortcut JSON, duplicate key or excess nesting.'
    $codec='This file does not match the approved build. The installed component is unchanged.'
    Notice 'shortcut-error' 382 'Keyboard shortcuts' $badProfile $keys 'Enter'
    Notice 'codec-result' 303 'Update codecs' $invalidComponent $codec 'Escape'
    Notice 'shortcut-ok' 382 'Keyboard shortcuts' $badProfile $keys 'OK'
    Notice 'codec-invoke' 303 'Update codecs' $invalidComponent $codec 'Invoke'
    if((Get-FileHash (Join-Path (Split-Path $exe) 'runtime/mpv.exe')).Hash -ne $before){throw 'The invalid component altered the runtime.'}
    if($problems.Count){throw ($problems -join '. ')}
    $report.status='PASS'
}catch{$report.status='FAIL';$report.error=$_.Exception.GetBaseException().Message;throw}
finally{
    if($proc -and !$proc.HasExited -and $window -ne [IntPtr]::Zero){[PlayerReviewWindows]::CancelOwnDialog($window,$proc.Id);[PlayerReviewWindows]::Close($window,$proc.Id);[void]$proc.WaitForExit(7000)}
    Write-Phase0Json (Join-Path $run 'result.json') $report
    Write-Output $run
}
