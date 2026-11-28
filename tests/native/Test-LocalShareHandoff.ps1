#requires -Version 5.1
# LOCAL-REVIEW-FIXES-1128 SHARE-NEXT on a loopback SMB share. A held oplock keeps the first share
# runtime in a pending network read. The replacement is another share file, which must wait for that
# runtime instead of failing, and play once the read is released.
[CmdletBinding()]param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [int]$HoldMs = 2500
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
# HeldGeneratedRead only accepts files under a selected-share-* run folder.
$run=New-Phase0Run $PrivateDirectory 'selected-share-handoff'
$exe=(Get-Phase0LocalItem $Executable).FullName
$observerProfile=Get-Content -Raw -LiteralPath (Join-Path (Split-Path $exe) 'resume-observer.profile')|ConvertFrom-Json
if([IO.Path]::GetFileName($exe) -cne 'resume-ui-observer.exe' -or (Get-FileHash $exe).Hash -ne $observerProfile.observer){throw 'Use the matching disposable settings observer.'}
foreach($name in 'LoopbackShareFixture','HeldGeneratedRead','PlayerReviewWindows','FolderNavigationMenu','ExplicitPlaylistWindows','SeekPreviewWindows'){
    Add-Type -Path (Join-Path $PSScriptRoot ($name+'.cs')) -ReferencedAssemblies System.Drawing,System.Windows.Forms
}
[void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
$cases=[Collections.Generic.List[object]]::new()
$report=[ordered]@{utc=[DateTime]::UtcNow.ToString('o');windows=[Environment]::OSVersion.Version.ToString();release=$observerProfile.player;observer=$observerProfile.observer;
    runtime=(Get-FileHash (Join-Path (Split-Path $exe) 'runtime/mpv.exe')).Hash;holdMs=$HoldMs;cases=$cases;status='NOT_TESTED'}
$tools=Open-Phase0Tools $BinDirectory
$fixtures=@{};$proc=$null;$hwnd=[IntPtr]::Zero
function Need([bool]$value,[string]$why){if(!$value){throw $why}}
function WaitFor([scriptblock]$probe,[string]$why,[int]$limit=7000){
    $watch=[Diagnostics.Stopwatch]::StartNew()
    do{if(&$probe){return};Start-Sleep -Milliseconds 55}while($watch.ElapsedMilliseconds -lt $limit)
    throw $why
}
function Fixture([string]$id,[string]$name,[string]$rgb){
    $file=Join-Path $run $name
    $title='Synthetic share handoff '+$id
    $null=Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i',('color=c=0x'+$rgb+':size=384x216:rate=12:duration=45'),'-an','-c:v','libx264','-threads','2','-preset','ultrafast','-pix_fmt','yuv420p','-metadata',('title='+$title),$file)
    $fixtures[$id]=[ordered]@{file=$file;unc=[LoopbackShareFixture]::Loopback($file);title=$title;rgb=$rgb}
}
function Focus {WaitFor {[PlayerReviewWindows]::ActivateExpected($hwnd,$proc.Id,$hwnd) -or [FolderNavigationMenu]::ActivateFreshPlayer($hwnd,$proc.Id)} 'The generated player did not acquire focus.'}
function EndPlayer {
    if(!$proc){return}
    try{
        if(!$proc.HasExited){
            [PlayerReviewWindows]::DismissMenu($hwnd,$proc.Id);[PlayerReviewWindows]::Close($hwnd,$proc.Id)
            if(!$proc.WaitForExit(5000)){$proc.Kill();throw 'Player did not finish closing within five seconds.'}
        }
    }finally{$proc.Dispose();$script:proc=$null;$script:hwnd=[IntPtr]::Zero}
}
function Launch([string]$path){
    $si=[Diagnostics.ProcessStartInfo]::new();$si.FileName=$exe;$si.WorkingDirectory=$run;$si.UseShellExecute=$false
    $si.Arguments='"'+$path+'"'
    $script:proc=[Diagnostics.Process]::Start($si)
    WaitFor {$script:hwnd=[PlayerReviewWindows]::MainWindow($proc.Id);$hwnd -ne [IntPtr]::Zero} 'Player window was unavailable.'
    Focus
}
function Shows([string]$id){
    $expected=$fixtures[$id]
    $proc.Refresh()
    if(!$proc.MainWindowTitle.Contains($expected.title)){return $false}
    $rgb=[SeekPreviewWindows]::Color($hwnd,$proc.Id,$false)
    if($rgb -notmatch '^[0-9a-f]{6}$'){return $false}
    foreach($i in 0,2,4){if([Math]::Abs([Convert]::ToInt32($rgb.Substring($i,2),16)-[Convert]::ToInt32($expected.rgb.Substring($i,2),16)) -gt 16){return $false}}
    return $true
}
function Runtimes {return @(Get-CimInstance Win32_Process -Filter ("ParentProcessId="+$proc.Id+" AND Name='mpv.exe'")).Count}
try{
    Fixture 'A' 'Generated handoff A.mp4' 'C84232'
    Fixture 'B' 'Generated handoff B.mp4' '3072A5'
    $held=Join-Path $run 'Generated stalled handoff.mp4'
    [IO.File]::Copy($fixtures.A.file,$held)
    $hold=[HeldGeneratedRead]::new($held)
    $watch=[Diagnostics.Stopwatch]::StartNew()
    $o=[ordered]@{}
    try{
        Need $hold.Requested ('Could not obtain a local test oplock, Windows status '+$hold.Error)
        Launch ([LoopbackShareFixture]::Loopback($held))
        WaitFor {$hold.BreakRequested} 'The player did not reach the held network read.' 3700
        Focus
        Need ([ExplicitPlaylistWindows]::Drop($hwnd,$proc.Id,@($fixtures.B.unc),$false) -eq 1) 'Shell drag-and-drop did not deliver the share path.'
        $dropped=$watch.ElapsedMilliseconds
        # While the first runtime is held, the replacement must not have failed and must not need a retry.
        $early=$false
        $deadline=[Diagnostics.Stopwatch]::StartNew()
        while($deadline.ElapsedMilliseconds -lt $HoldMs){if(Shows 'B'){$early=$true;break};Start-Sleep -Milliseconds 100}
        $o.replacementPlayedWhileHeld=$early
        $o.runtimesWhileHeld=Runtimes
        $o.releasedAtMs=$watch.ElapsedMilliseconds-$dropped
        $hold.Dispose()
        WaitFor {Shows 'B'} 'The replacement share file did not play after the previous runtime exited.' 25000
        $o.playedAfterDropMs=$watch.ElapsedMilliseconds-$dropped
        $start=[PlayerReviewWindows]::Position($hwnd,$proc.Id)
        WaitFor {[PlayerReviewWindows]::Position($hwnd,$proc.Id) -ge $start+2} 'The replacement did not advance.'
        $o.deferredPathExercised=!$early
        $cases.Add([ordered]@{id='SHARE-NEXT';status='PASS';observation=$o})
    }catch{
        $cases.Add([ordered]@{id='SHARE-NEXT';status='FAIL';error=$_.Exception.GetBaseException().Message;observation=$o})
    }finally{$hold.Dispose();EndPlayer}
    $report.status=if(@($cases|Where-Object status -ne 'PASS').Count){'FAIL'}else{'PASS'}
}finally{
    foreach($f in $tools.Values){$f.Dispose()}
    Write-Phase0Json (Join-Path $run 'result.json') $report
    Write-Output $run
}
