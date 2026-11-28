#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [string]$PackageVerification,
    [switch]$Baseline,
    [switch]$StallOnly
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'selected-share'
$exe=(Get-Phase0LocalItem $Executable).FullName
$cases=[Collections.Generic.List[object]]::new()
$report=[ordered]@{utc=[DateTime]::UtcNow.ToString('o');windows=[Environment]::OSVersion.Version.ToString();launcher=(Get-FileHash -LiteralPath $exe).Hash;harness=(Get-FileHash -LiteralPath $PSCommandPath).Hash;acceptance=(Get-FileHash (Join-Path $PSScriptRoot '../acceptance/PLAY-SELECTED-SHARE.md')).Hash;cases=$cases;status='NOT_TESTED'}
$report.mappingHelper=(Get-FileHash (Join-Path $PSScriptRoot 'LoopbackShareFixture.cs')).Hash
$report.stallHelper=(Get-FileHash (Join-Path $PSScriptRoot 'HeldGeneratedRead.cs')).Hash
if($PackageVerification){
    $receipt=Get-Content -Raw -LiteralPath $PackageVerification|ConvertFrom-Json
    if($receipt.release -notmatch '^[a-f0-9]{64}$' -or $receipt.runtime -notmatch '^[a-f0-9]{64}$'){throw 'A player and runtime verification receipt is required.'}
    $report.release=$receipt.release
    $report.runtime=$receipt.runtime
    $cache=[IO.Directory]::CreateDirectory((Join-Path $run 'cache')).FullName
    $pair=Join-Path $cache ('LightweightPlayer\SingleFile\'+$receipt.release.Substring(0,16)+'-'+$receipt.runtime.Substring(0,16))
}else{
    $profile=Get-Content -Raw -LiteralPath (Join-Path (Split-Path $exe) 'resume-observer.profile')|ConvertFrom-Json
    if([IO.Path]::GetFileName($exe) -cne 'resume-ui-observer.exe' -or $report.launcher -ne $profile.observer){throw 'Use the matching disposable settings observer.'}
    $report.release=$profile.player
    $report.runtime=(Get-FileHash -LiteralPath (Join-Path (Split-Path $exe) 'runtime/mpv.exe')).Hash
}
foreach($name in 'LoopbackShareFixture','HeldGeneratedRead','PlayerReviewWindows','FolderNavigationMenu','ExplicitPlaylistWindows','SeekPreviewWindows','GlassReviewWindows'){
    Add-Type -Path (Join-Path $PSScriptRoot ($name+'.cs')) -ReferencedAssemblies System.Drawing,System.Windows.Forms
}
[void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
$mapping=$null
$proc=$null
$hwnd=[IntPtr]::Zero
$tools=Open-Phase0Tools $BinDirectory
$fixtures=@{}
function Need([bool]$value,[string]$why){if(!$value){throw $why}}
function WaitFor([scriptblock]$probe,[string]$why,[int]$limit=7000){
    $watch=[Diagnostics.Stopwatch]::StartNew()
    do{if(&$probe){return};Start-Sleep -Milliseconds 55}while($watch.ElapsedMilliseconds -lt $limit)
    throw $why
}
function Fixture([string]$id,[string]$name,[string]$rgb){
    $file=Join-Path $run $name
    $title='Synthetic share playback '+$id
    $argsList=@('-nostdin','-v','error','-n','-f','lavfi','-i',('color=c=0x'+$rgb+':size=384x216:rate=12:duration=45'),'-an','-c:v','libx264','-threads','2','-preset','ultrafast','-pix_fmt','yuv420p','-metadata',('title='+$title),$file)
    $null=Invoke-Phase0Tool $tools['ffmpeg.exe'].Name $argsList
    $fixtures[$id]=[ordered]@{file=$file;unc=[LoopbackShareFixture]::Loopback($file);leaf=$name;title=$title;rgb=$rgb;hash=(Get-FileHash -LiteralPath $file).Hash;modified=[IO.File]::GetLastWriteTimeUtc($file).Ticks}
}
function Focus {
    WaitFor { [PlayerReviewWindows]::ActivateExpected($hwnd,$proc.Id,$hwnd) -or [FolderNavigationMenu]::ActivateFreshPlayer($hwnd,$proc.Id) } 'The generated player did not acquire focus.'
}
function EndPlayer {
    if(!$proc){return}
    try{
        if(!$proc.HasExited){
            if($hwnd -ne [IntPtr]::Zero){
                [PlayerReviewWindows]::CancelOwnDialog($hwnd,$proc.Id)
                [PlayerReviewWindows]::DismissMenu($hwnd,$proc.Id)
                [PlayerReviewWindows]::Close($hwnd,$proc.Id)
            }
            if(!$proc.WaitForExit(5000)){$proc.Kill();throw 'Player did not finish closing within five seconds.'}
        }
    }finally{$proc.Dispose();$script:proc=$null;$script:hwnd=[IntPtr]::Zero}
}
function Launch([string]$path='') {
    EndPlayer
    $si=[Diagnostics.ProcessStartInfo]::new()
    $si.FileName=$exe;$si.WorkingDirectory=$run;$si.UseShellExecute=$false
    if($path){$si.Arguments='"'+$path+'"'}
    if($PackageVerification){
        $si.EnvironmentVariables['LOCALAPPDATA']=$cache
        $wrapper=[Diagnostics.Process]::Start($si)
        $child=Join-Path $pair 'Lightweight Player.exe'
        try{
            WaitFor {$script:proc=Get-Process -Name 'Lightweight Player' -ErrorAction SilentlyContinue|Where-Object {$_.Path -ieq $child}|Select-Object -First 1;$null -ne $proc} 'No player started in the unique package cache.' 25000
            Need ((Get-FileHash -LiteralPath $child).Hash -eq $receipt.release) 'Extracted player hash mismatch.'
            Need ((Get-FileHash -LiteralPath (Join-Path $pair 'runtime/mpv.exe')).Hash -eq $receipt.runtime) 'Extracted runtime hash mismatch.'
        }finally{$wrapper.Dispose()}
    }else{$script:proc=[Diagnostics.Process]::Start($si)}
    WaitFor {$script:hwnd=[PlayerReviewWindows]::MainWindow($proc.Id);$hwnd -ne [IntPtr]::Zero} 'Player window was unavailable.'
    Focus
}
function Picture([string]$id){
    $expected=$fixtures[$id]
    $sample=@{rgb=''}
    WaitFor {
        $proc.Refresh()
        if(!$proc.MainWindowTitle.Contains($expected.title)){return $false}
        $sample.rgb=[SeekPreviewWindows]::Color($hwnd,$proc.Id,$false)
        if($sample.rgb -notmatch '^[0-9a-f]{6}$'){return $false}
        foreach($i in 0,2,4){
            if([Math]::Abs([Convert]::ToInt32($sample.rgb.Substring($i,2),16)-[Convert]::ToInt32($expected.rgb.Substring($i,2),16)) -gt 16){return $false}
        }
        return $true
    } 'Expected generated title and presented picture were absent.' 8500
    $start=[PlayerReviewWindows]::Position($hwnd,$proc.Id)
    WaitFor { [PlayerReviewWindows]::Position($hwnd,$proc.Id) -ge $start+3 } 'The presented file did not advance.'
    [ordered]@{fixture=$id;expectedRgb=$expected.rgb;actualRgb=$sample.rgb;clockAdvanced=$true}
}
function Drop([string[]]$paths){
    Focus
    Need ([ExplicitPlaylistWindows]::Drop($hwnd,$proc.Id,$paths,$false) -eq 1) 'Shell drag-and-drop did not deliver the selected paths.'
}
function Picker([string]$path){
    [PlayerReviewWindows]::Key($hwnd,$proc.Id,1,0x4f)
    WaitFor {$script:dialog=[PlayerReviewWindows]::Dialog($hwnd,$proc.Id);$dialog -ne [IntPtr]::Zero -and [PlayerReviewWindows]::OwnedDialogTitle($hwnd,$proc.Id,$dialog) -ceq 'Open media'} 'Open media did not appear.'
    WaitFor {[PlayerReviewWindows]::FocusDialogEdit($hwnd,$proc.Id,$dialog,0x480)} 'The file-name field did not become available.'
    [PlayerReviewWindows]::Submit($hwnd,$proc.Id,$dialog,$path)
    WaitFor {[PlayerReviewWindows]::Dialog($hwnd,$proc.Id) -ne $dialog} 'Open media did not return the selected file.'
}
function Case([string]$name,[scriptblock]$action){
    $script:trial=[Collections.Generic.List[object]]::new()
    $script:watch=[Diagnostics.Stopwatch]::StartNew()
    try{$observation=&$action;$cases.Add([ordered]@{id=$name;status='PASS';observation=$observation;steps=$trial})}
    catch{$cases.Add([ordered]@{id=$name;status='FAIL';error=$_.Exception.GetBaseException().Message;line=$_.InvocationInfo.ScriptLineNumber;steps=$trial})}
    finally{EndPlayer}
    Write-Host ($name+' '+$cases[$cases.Count-1].status)
}
function Step([string]$name){
    $trial.Add([ordered]@{step=$name;ms=$watch.ElapsedMilliseconds})
}
function StalledSelection([bool]$close){
    $suffix=if($close){'close'}else{'replace'}
    $local=Join-Path $run ('Generated stalled '+$suffix+'.mp4')
    [IO.File]::Copy($fixtures.A.file,$local)
    $separate=[IO.Directory]::CreateDirectory((Join-Path $run ('Local '+$suffix))).FullName
    $replacementPath=Join-Path $separate $fixtures.B.leaf
    [IO.File]::Copy($fixtures.B.file,$replacementPath)
    $hold=[HeldGeneratedRead]::new($local)
    try{
        Need $hold.Requested ('Could not obtain a local test oplock, Windows status '+$hold.Error)
        Step 'oplock-granted'
        Launch ([LoopbackShareFixture]::Loopback($local))
        WaitFor {$hold.BreakRequested} 'The player did not reach the held network read.' 3700
        Step 'read-pending'
        Need ([PlayerReviewWindows]::RespondsDuringClose($hwnd,$proc.Id) -eq $true) 'The interface stopped responding during the pending SMB read.'
        Step 'responded'
        if($close){
            $closing=[Diagnostics.Stopwatch]::StartNew()
            [PlayerReviewWindows]::Close($hwnd,$proc.Id)
            Step 'close-posted'
            Need ($proc.WaitForExit(5000)) 'Process did not close inside five seconds while the read was pending.'
            Need (!$hold.TimedOut) 'Player shutdown depended on releasing the held file.'
            return [ordered]@{confirmedOplockBreak=$true;respondedWithinMs=150;closedWhileHeld=$true;closeMs=$closing.ElapsedMilliseconds}
        }
        Drop @($replacementPath)
        Step 'local-drop-delivered'
        $replacement=Picture B
        Step 'local-picture'
        Need (!$hold.TimedOut) 'Replacement playback depended on releasing the held file.'
        $hold.Dispose()
        Start-Sleep -Milliseconds 800
        $after=Picture B
        return [ordered]@{confirmedOplockBreak=$true;respondedWithinMs=150;replacementWhileHeld=$replacement;afterRelease=$after}
    }finally{$hold.Dispose()}
}
try{
    Fixture 'A' ('Generated '+[char]0x96EA+' A.mp4') 'C84232'
    Fixture 'B' 'Generated B clip.mp4' '3072A5'
    $report.generatedSha256=@($fixtures.A.hash,$fixtures.B.hash)
    try{$smbDigest=(Get-FileHash -LiteralPath $fixtures.A.unc -ErrorAction Stop).Hash}catch{$smbDigest=''}
    if($smbDigest -ne $fixtures.A.hash){
        $report.status='BLOCKED'
        $cases.Add([ordered]@{id='SMB-TRANSPORT';status='BLOCKED';reason='Local loopback SMB could not read the generated fixture.'})
        throw 'The generated file could not be read on the local loopback SMB share.'
    }
    $report.loopbackReadVerified=$true
    if($PackageVerification){
        Case 'PACKAGE-QUOTED-UNC' { Launch $fixtures.A.unc; Picture A }
    }else{
        if(!$StallOnly){
            Case 'LOCAL-CONTROL' { Launch $fixtures.A.file; Picture A }
            Case 'UNC-COMMAND-LINE' { Launch $fixtures.A.unc; Picture A }
        }
        if(!$Baseline -and !$StallOnly){
            Case 'UNC-PICKER' { Launch; Picker $fixtures.B.unc; Picture B }
            Case 'UNC-ORDERED-DROP' {
                Launch
                Drop @($fixtures.B.unc,$fixtures.A.unc)
                $first=Picture B
                [PlayerReviewWindows]::Key($hwnd,$proc.Id,1,0x50)
                WaitFor {[ExplicitPlaylistWindows]::Visible($hwnd,$proc.Id)} 'Playlist did not appear.'
                $rows=@([ExplicitPlaylistWindows]::Rows($hwnd,$proc.Id))
                Need ($rows.Count -eq 2 -and $rows[0].Contains($fixtures.B.leaf) -and $rows[1].Contains($fixtures.A.leaf)) 'Explicit share order changed.'
                [PlayerReviewWindows]::Key($hwnd,$proc.Id,0,0x1b)
                [PlayerReviewWindows]::Key($hwnd,$proc.Id,0,0x22)
                $second=Picture A
                [ordered]@{pictures=@($first,$second);selectedOrderPreserved=$true;rows=2}
            }
            $mapping=[LoopbackShareFixture]::new($run)
            if($mapping.IsNetworkDrive){
                Case 'MAPPED-DRIVE' { Launch ($mapping.Local+'\'+$fixtures.B.leaf); Picture B }
            }else{$cases.Add([ordered]@{id='MAPPED-DRIVE';status='BLOCKED';reason='Temporary mapping unavailable';win32=$mapping.Error})}
            Case 'MISSING-SHARE-RECOVER' {
                Launch
                $missing=[LoopbackShareFixture]::Loopback((Join-Path $run 'Generated nonexistent.mp4'))
                Drop @($missing)
                $ping=[PlayerReviewWindows]::RespondsDuringClose($hwnd,$proc.Id)
                Need ($ping -eq $true) 'Player did not answer a bounded native message.'
                Start-Sleep -Milliseconds 220
                $evidence=Join-Path $run 'missing-file-feedback.png'
                $image=[GlassReviewWindows]::Capture($hwnd,$proc.Id)
                try{$image.Save($evidence,[Drawing.Imaging.ImageFormat]::Png)}finally{$image.Dispose()}
                Drop @($fixtures.A.file)
                $played=Picture A
                Start-Sleep -Milliseconds 650
                $again=Picture A
                [ordered]@{respondedWithinMs=150;feedbackImage=(Get-FileHash $evidence).Hash;localRecovery=$played;stable=$again}
            }
        }
        if(!$Baseline){
            Case 'STALLED-SMB-REPLACE' { StalledSelection $false }
            Case 'STALLED-SMB-CLOSE' { StalledSelection $true }
        }
    }
    $report.sourceIntact=$true
    foreach($f in $fixtures.Values){
        if((Get-FileHash -LiteralPath $f.file).Hash -ne $f.hash -or [IO.File]::GetLastWriteTimeUtc($f.file).Ticks -ne $f.modified){$report.sourceIntact=$false}
    }
    Need $report.sourceIntact 'Generated source changed.'
    $report.status=if(@($cases|Where-Object status -eq 'FAIL').Count){'FAIL'}elseif(@($cases|Where-Object status -eq 'BLOCKED').Count){'BLOCKED'}else{'PASS'}
}finally{
    try{EndPlayer;if($mapping){$mapping.Dispose();$report.mappingReleased=$true}}
    finally{foreach($h in $tools.Values){$h.Dispose()};Write-Phase0Json (Join-Path $run 'result.json') $report;Write-Output $run}
}
if(@($cases|Where-Object {$_.status -ne 'PASS'}).Count){exit 1}
