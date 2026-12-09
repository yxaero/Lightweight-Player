#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$Runtime,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'rtmp-ui'
$lock=Get-Content -LiteralPath (Join-Path $PSScriptRoot '../../scripts/stock-mpv-lock.json') -Raw | ConvertFrom-Json
if((Get-FileHash -LiteralPath $Runtime).Hash -cne $lock.exeSha256){throw 'Unexpected playback runtime.'}
$player=Get-Phase0LocalItem (Join-Path $BuildDirectory 'Lightweight Player.exe')
$observer=Get-Phase0LocalItem (Join-Path $BuildDirectory 'rtmp-paste-observer.exe')
$rtDir=[IO.Directory]::CreateDirectory((Join-Path $run 'runtime'))
Copy-Item -LiteralPath $Runtime -Destination (Join-Path $rtDir.FullName 'mpv.exe')
Copy-Item -LiteralPath $player.FullName -Destination $run
Copy-Item -LiteralPath $observer.FullName -Destination $run
foreach($helper in 'PlayerReviewWindows','FolderNavigationMenu','DirectUrlWindows','SeekPreviewWindows'){
    Add-Type -Path (Join-Path $PSScriptRoot ($helper+'.cs')) -ReferencedAssemblies 'System.Drawing','System.Windows.Forms'
}
[void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
$cases=[Collections.Generic.List[object]]::new()
$observations=[ordered]@{}
$report=[ordered]@{
    utc=[DateTime]::UtcNow.ToString('o'); windows=[Environment]::OSVersion.Version.ToString(); status='NOT_TESTED'
    release=(Get-FileHash -LiteralPath $player.FullName).Hash;observer=(Get-FileHash -LiteralPath $observer.FullName).Hash
    runtime=$lock.exeSha256;harness=(Get-FileHash -LiteralPath $PSCommandPath).Hash
    fixture=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'rtmp_fixture_clipboard.cpp')).Hash
    origin=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'Start-RtmpTestStream.ps1')).Hash
    acceptance=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/LOCAL-RTMP-PASTE.md')).Hash
    cases=$cases;observations=$observations
}
$proc=$null
$w=[IntPtr]::Zero
$servers=[Collections.Generic.List[object]]::new()
$http=$null
$net=[Net.NetworkInformation.IPGlobalProperties]::GetIPGlobalProperties()
function Need([bool]$value,[string]$why){if(!$value){throw $why}}
function WaitFor([scriptblock]$condition,[string]$why,[int]$timeout=12000){
    $timer=[Diagnostics.Stopwatch]::StartNew()
    do{if(&$condition){return};Start-Sleep -Milliseconds 65}while($timer.ElapsedMilliseconds -lt $timeout)
    throw $why
}
function Start-GeneratedOrigin {
    $item=& (Join-Path $PSScriptRoot 'Start-RtmpTestStream.ps1') -BinDirectory $BinDirectory -Marker ('check'+[guid]::NewGuid().ToString('N'))
    $servers.Add($item)
    return $item
}
function Connected($server){
    return [bool]($net.GetActiveTcpConnections() | Where-Object {$_.State -eq 'Established' -and $_.LocalEndPoint.Port -eq $server.Port -and $_.LocalEndPoint.Address.Equals([Net.IPAddress]::Loopback)} | Select-Object -First 1)
}
function StillListening($server){
    return !$server.Process.HasExited -and [bool]($net.GetActiveTcpListeners()|Where-Object {$_.Port -eq $server.Port -and $_.Address.Equals([Net.IPAddress]::Loopback)}|Select-Object -First 1)
}
function OpenPlayer([string]$name){
    $start=[Diagnostics.ProcessStartInfo]::new()
    $start.FileName=Join-Path $run $name;$start.WorkingDirectory=$run;$start.UseShellExecute=$false
    $script:proc=[Diagnostics.Process]::Start($start)
    WaitFor {$script:w=[PlayerReviewWindows]::MainWindow($proc.Id);$w -ne [IntPtr]::Zero} 'The generated player window did not appear.'
    WaitFor {[PlayerReviewWindows]::ActivateExpected($w,$proc.Id,$w) -or [FolderNavigationMenu]::ActivateFreshPlayer($w,$proc.Id)} 'Could not acquire the generated player window.' 5500
}
function StopPlayer {
    if(!$proc){return}
    try{
        if(!$proc.HasExited -and $w -ne [IntPtr]::Zero){[PlayerReviewWindows]::Close($w,$proc.Id)}
        if(!$proc.WaitForExit(7000)){$proc.Kill();throw 'Player did not close within the deadline.'}
    }finally{$proc.Dispose();$script:proc=$null;$script:w=[IntPtr]::Zero}
}
function Key([int]$mods,[int]$vk){[PlayerReviewWindows]::Key($w,$proc.Id,$mods,$vk)}
function SetFixture([string]$text){[IO.File]::WriteAllText((Join-Path $run 'rtmp-clipboard.fixture'),$text,[Text.Encoding]::ASCII)}
function PaintedColors($server){
    $seen=[Collections.Generic.HashSet[string]]::new()
    WaitFor {
        Need (!$server.Process.HasExited) 'Publisher ended before presentation.'
        $rgb=[SeekPreviewWindows]::Color($w,$proc.Id,$false)
        if($rgb -match '^[a-fA-F0-9]{6}$'){
            $r=[Convert]::ToInt32($rgb.Substring(0,2),16);$g=[Convert]::ToInt32($rgb.Substring(2,2),16);$b=[Convert]::ToInt32($rgb.Substring(4,2),16)
            if($r -gt 160 -and $g -lt 75 -and $b -lt 75){[void]$seen.Add('red')}
            if($b -gt 160 -and $g -lt 75 -and $r -lt 75){[void]$seen.Add('blue')}
        }
        $seen.Count -eq 2
    } 'Two generated colors were not presented during live publication.' 15000
    Need (Connected $server) 'Both colors must come from a still-connected publisher.'
    return @($seen)
}
function CheckPrivacy($server){
    $proc.Refresh()
    $token=$server.Url.Substring($server.Url.LastIndexOf('/')+1)
    Need (!$proc.MainWindowTitle.Contains($token) -and !$proc.MainWindowTitle.Contains('rtmp://')) 'Playback address appeared in the window title.'
    $children=@(Get-CimInstance -ClassName Win32_Process -Filter ('ParentProcessId='+$proc.Id) | Where-Object Name -ieq 'mpv.exe')
    Need ($children.Count -eq 1 -and $children[0].CommandLine) 'The running codec child command line could not be observed.'
    Need (!$children[0].CommandLine.Contains($token) -and !$children[0].CommandLine.Contains('rtmp://')) 'Playback address appeared on the codec child command line.'
}
function Passed([string]$id){$cases.Add([ordered]@{id=$id;status='PASS'})}
try{
    $case='RTMP-PANEL-LIVE'
    $first=Start-GeneratedOrigin
    OpenPlayer $player.Name
    Key 1 0x55
    WaitFor {[DirectUrlWindows]::Panel($w,$proc.Id) -ne [IntPtr]::Zero} 'Ctrl+U did not show URL entry.'
    [DirectUrlWindows]::Fill($w,$proc.Id,$first.Url)
    Start-Sleep -Milliseconds 400
    Need (StillListening $first) 'Editing the URL field initiated a connection before submission.'
    Key 0 0x0d
    $observations.panelColors=@(PaintedColors $first)
    CheckPrivacy $first
    Passed $case
    $case='RTMP-CLOSE'
    Key 3 0x57
    WaitFor {!(Connected $first)} 'Close source did not release the live connection.'
    StopPlayer
    Passed $case
    $case='RTMP-KEY-OPEN'
    $a=Start-GeneratedOrigin
    SetFixture $a.Url
    OpenPlayer $observer.Name
    Start-Sleep -Milliseconds 500
    Need (StillListening $a) 'Fresh player contacted the generated clipboard source before explicit paste.'
    Key 1 0x56
    $observations.pasteColors=@(PaintedColors $a)
    Need ([DirectUrlWindows]::Panel($w,$proc.Id) -eq [IntPtr]::Zero) 'Pasting required a confirmation panel.'
    CheckPrivacy $a
    Passed $case
    $case='RTMP-INVALID-KEEPS-PLAYBACK'
    SetFixture 'generated-invalid-text'
    Key 1 0x56
    $observations.afterInvalid=@(PaintedColors $a)
    Passed $case
    $case='RTMP-KEY-REPLACE'
    $b=Start-GeneratedOrigin
    SetFixture $b.Url
    Start-Sleep -Milliseconds 400
    Need (StillListening $b) 'Clipboard replacement alone started playback.'
    Key 1 0x56
    WaitFor {(Connected $b) -and !(Connected $a)} 'Repeated Ctrl+V did not switch live publishers.'
    $observations.replacementColors=@(PaintedColors $b)
    CheckPrivacy $b
    Passed $case
    $case='RTMP-TO-DIRECT-MP4'
    $file=Join-Path $run 'generated-lime.mp4'
    $tools=Open-Phase0Tools $BinDirectory
    try {
        [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i','color=c=lime:size=320x180:rate=12','-t','8','-threads','2','-c:v','libx264','-pix_fmt','yuv420p','-movflags','+faststart',$file))
    } finally {foreach($tool in $tools.Values){$tool.Dispose()}}
    Add-Type -Path (Join-Path $PSScriptRoot 'DirectUrlLoopback.cs')
    $http=[DirectUrlLoopback]::new($file,$file)
    SetFixture ('http://127.0.0.1:'+$http.Port+'/generated/first.mp4')
    Key 1 0x56
    WaitFor {
        $rgb=[SeekPreviewWindows]::Color($w,$proc.Id,$false)
        $rgb -match '^[a-fA-F0-9]{6}$' -and [Convert]::ToInt32($rgb.Substring(0,2),16) -lt 80 -and
        [Convert]::ToInt32($rgb.Substring(2,2),16) -gt 170 -and [Convert]::ToInt32($rgb.Substring(4,2),16) -lt 80
    } 'Pasted direct MP4 did not show the independently generated green picture.'
    $entry=$http.Get('first.mp4')
    Need ($entry.Requests -eq 1 -and $entry.Finished -eq 1 -and !(Connected $b)) 'HTTP paste did not finish the direct download and release the old RTMP source.'
    $observations.directMp4=[ordered]@{requests=$entry.Requests;bytes=$entry.Sent;picture='lime'}
    Passed $case
    StopPlayer
    $report.status='PASS'
}catch{
    $report.status='FAIL';$cases.Add([ordered]@{id=$case;status='FAIL';reason=$_.Exception.GetBaseException().Message})
}finally{
    try{StopPlayer}finally{
        if($http){$http.Dispose()}
        foreach($s in $servers){try{if(!$s.Process.HasExited){$s.Process.Kill()}}finally{$s.Process.Dispose()}}
        Write-Phase0Json (Join-Path $run 'result.json') $report
        Write-Output $run
    }
}
if($report.status -ne 'PASS'){throw 'The RTMP player observation did not pass. See its private receipt.'}
