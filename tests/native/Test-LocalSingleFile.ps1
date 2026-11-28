#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [string]$PlayerVerification = (Join-Path $PSScriptRoot '../../reports/pr/Local-handoff-corrections/report.json')
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'single-file'
$ref=Get-Content -Raw -LiteralPath $PlayerVerification | ConvertFrom-Json
$source=Get-Phase0LocalItem $Executable
$alone=[IO.Directory]::CreateDirectory((Join-Path $run 'only the package')).FullName
$media=[IO.Directory]::CreateDirectory((Join-Path $run 'working directory')).FullName
$cache=[IO.Directory]::CreateDirectory((Join-Path $run 'disposable local app data')).FullName
$package=Join-Path $alone 'Launch the player.exe'
Copy-Item -LiteralPath $source.FullName -Destination $package
$packageHash=(Get-FileHash -LiteralPath $package).Hash
$localPlayer='Lightweight Player.exe'
$localRuntime='runtime\mpv.exe'
$report=[ordered]@{utc=[DateTime]::UtcNow.ToString('o'); windows=[Environment]::OSVersion.Version.ToString(); package=$packageHash; bytes=$source.Length; player=$ref.release; runtime=$ref.runtime; harness=(Get-FileHash -LiteralPath $PSCommandPath).Hash; cases=[ordered]@{}}
$known=[Collections.Generic.List[Diagnostics.Process]]::new()
$starts=[Collections.Generic.List[Diagnostics.Process]]::new()

function Assert([bool]$condition,[string]$reason){if(!$condition){throw $reason}}
function WaitFor([scriptblock]$condition,[string]$reason,[int]$milliseconds=15000){
    $clock=[Diagnostics.Stopwatch]::StartNew()
    do { if(& $condition){return};Start-Sleep -Milliseconds 70 } while($clock.ElapsedMilliseconds -lt $milliseconds)
    throw $reason
}
function Pair([string]$profile) {
    $id=$ref.release.Substring(0,16)+'-'+$ref.runtime.Substring(0,16)
    Join-Path $profile ('LightweightPlayer\SingleFile\'+$id)
}
function Launch([string]$profile,[string[]]$files=@()) {
    $p=[Diagnostics.ProcessStartInfo]::new()
    $p.FileName=$package
    $p.WorkingDirectory=$media
    $p.UseShellExecute=$false
    $p.EnvironmentVariables['LOCALAPPDATA']=$profile
    $p.Arguments=(@(foreach($name in $files){'"'+$name+'"'}) -join ' ')
    $wrapper=[Diagnostics.Process]::Start($p)
    $starts.Add($wrapper)
}
function Instances([string]$profile) {
    $path=Join-Path (Pair $profile) $localPlayer
    @(Get-Process -Name 'Lightweight Player' -ErrorAction SilentlyContinue |
        Where-Object { $_.Path -ieq $path -and [PlayerReviewWindows]::MainWindow($_.Id) -ne [IntPtr]::Zero })
}
function ObserveInstances([string]$profile,[int]$count) {
    $found=@{value=@()}
    WaitFor { $found.value=@(Instances $profile);$found.value.Count -eq $count } 'The expected package-owned player windows did not open.'
    foreach($instance in $found.value){$null=$instance.Handle;$known.Add($instance)}
    $found.value
}
function CloseInstance([Diagnostics.Process]$instance) {
    if(!$instance.HasExited){
        $window=[PlayerReviewWindows]::MainWindow($instance.Id)
        [PlayerReviewWindows]::Close($window,$instance.Id)
        Assert ($instance.WaitForExit(12000)) 'The owned player did not close normally.'
        Assert ($instance.ExitCode -eq 0) 'The owned player returned an error on close.'
    }
}
function VerifyPair([string]$directory) {
    Assert ((Get-FileHash -LiteralPath (Join-Path $directory $localPlayer)).Hash -eq $ref.release) 'Extracted player bytes differ from the approved build.'
    Assert ((Get-FileHash -LiteralPath (Join-Path $directory $localRuntime)).Hash -eq $ref.runtime) 'Extracted runtime differs from the project lock.'
}
function Picture([IntPtr]$window,[Diagnostics.Process]$instance,[string]$color,[string]$title) {
    $observation=@{value=''}
    WaitFor {
        $instance.Refresh()
        if(!$instance.MainWindowTitle.Contains($title)){return $false}
        $observation.value=[SeekPreviewWindows]::Color($window,$instance.Id,$false)
        if($observation.value -notmatch '^[a-fA-F0-9]{6}$'){return $false}
        foreach($at in 0,2,4){
            $actual=[Convert]::ToInt32($observation.value.Substring($at,2),16)
            $expected=[Convert]::ToInt32($color.Substring($at,2),16)
            if([Math]::Abs($actual-$expected) -gt 16){return $false}
        }
        return $true
    } 'Expected generated title and presented color did not match.' 12000
    $observation.value
}
function Focus([IntPtr]$window,[int]$id) {
    WaitFor { [PlayerReviewWindows]::ActivateExpected($window,$id,$window) -or [FolderNavigationMenu]::ActivateFreshPlayer($window,$id) } 'Package-owned test window did not acquire focus.' 4000
}

try {
    Add-Type -Path (Join-Path $PSScriptRoot 'PlayerReviewWindows.cs')
    Add-Type -Path (Join-Path $PSScriptRoot 'SeekPreviewWindows.cs')
    Add-Type -Path (Join-Path $PSScriptRoot 'FolderNavigationMenu.cs') -ReferencedAssemblies 'System.Drawing.dll'
    Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
public static class PackageTokenInfo {
    [DllImport("advapi32.dll", SetLastError=true)] static extern bool OpenProcessToken(IntPtr process, uint access, out IntPtr token);
    [DllImport("advapi32.dll", SetLastError=true)] static extern bool GetTokenInformation(IntPtr token, int kind, out int elevation, int size, out int written);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr handle);
    public static bool Elevated(IntPtr process) {
        IntPtr token;
        if (!OpenProcessToken(process, 8, out token)) throw new Win32Exception();
        try { int elevated, written;
            if (!GetTokenInformation(token, 20, out elevated, sizeof(int), out written) || written != sizeof(int)) throw new Win32Exception();
            return elevated != 0;
        } finally { CloseHandle(token); }
    }
}
'@
    $cold=[Diagnostics.Stopwatch]::StartNew()
    Launch $cache
    Launch $cache
    $coldPlayers=@(ObserveInstances $cache 2)
    $report.coldTwoWindowsMs=$cold.ElapsedMilliseconds
    $report.elevatedToken=[PackageTokenInfo]::Elevated($coldPlayers[0].Handle)
    Assert (!$report.elevatedToken) 'Real launch did not use a non-elevated Windows access token.'
    VerifyPair (Pair $cache)
    # A missing store means the shipped default is off. If present, inspect only the ordinary menu checkbox.
    $history=Join-Path ([Environment]::GetFolderPath('LocalApplicationData')) 'LightweightPlayer\Settings\resume.json'
    if([IO.File]::Exists($history)){
        $one=$coldPlayers[0]
        $hwnd=[PlayerReviewWindows]::MainWindow($one.Id)
        Focus $hwnd $one.Id
        [FolderNavigationMenu]::Open($hwnd,$one.Id)
        WaitFor {[FolderNavigationMenu]::PointAt($hwnd,$one.Id,-1,$false,'Settings')} 'The settings submenu could not be opened.'
        WaitFor {$null -ne [FolderNavigationMenu]::Read($one.Id,422)} 'The remembering preference could not be observed.'
        $row=[FolderNavigationMenu]::Read($one.Id,422)
        [PlayerReviewWindows]::DismissMenu($hwnd,$one.Id)
        Assert ($row.Enabled -and !$row.Checked) 'Remembering is enabled or unavailable; media playback QA requires an isolated profile.'
    }
    $coldPlayers|ForEach-Object {CloseInstance $_}
    $report.cases.concurrentCold='PASS'
    $names=@(('Z '+[char]0x03a9+' first.mp4'),('A '+[char]0x4e8c+' second.mp4'))
    $titles=@('Generated ONE first','Generated ONE second')
    $colors=@('C84232','2BA85B','2F68AD')
    $tools=Open-Phase0Tools $BinDirectory
    try {
        for($i=0;$i -lt 2;$i++){
            $filter=if($i -eq 0){'color=c=0xC84232:s=320x180:r=10:d=40,drawbox=x=0:y=0:w=iw:h=ih:color=0x2BA85B:t=fill:enable=''lt(mod(t,2),1)'''}else{'color=c=0x2F68AD:s=320x180:r=10:d=40'}
            $null=Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-v','error','-nostdin','-f','lavfi','-i',$filter,'-an','-c:v','libx264','-threads','2','-preset','ultrafast','-pix_fmt','yuv420p','-metadata',('title='+$titles[$i]),(Join-Path $media $names[$i]))
        }
    } finally {foreach($handle in $tools.Values){$handle.Dispose()}}
    $digests=@($names|ForEach-Object {(Get-FileHash -LiteralPath (Join-Path $media $_)).Hash})
    Launch $cache $names
    $p=ObserveInstances $cache 1
    $w=[PlayerReviewWindows]::MainWindow($p.Id)
    Focus $w $p.Id
    $first=Picture $w $p $colors[0] $titles[0]
    $second=Picture $w $p $colors[1] $titles[0]
    $childIds=@([SeekPreviewWindows]::PlaybackChildren($w,$p.Id))
    Assert ($childIds.Count -eq 1) 'Expected a single verified playback child.'
    $runtime=[Diagnostics.Process]::GetProcessById($childIds[0])
    $null=$runtime.Handle
    Assert ($runtime.Path -ieq (Join-Path (Pair $cache) $localRuntime)) 'Playing child did not come from the package cache.'
    [PlayerReviewWindows]::Key($w,$p.Id,0,0x22)
    $third=Picture $w $p $colors[2] $titles[1]
    $children=@([SeekPreviewWindows]::PlaybackChildren($w,$p.Id)|ForEach-Object {[Diagnostics.Process]::GetProcessById($_)})
    foreach($c in $children){$null=$c.Handle}
    CloseInstance $p
    foreach($c in (@($runtime)+$children)){Assert ($c.WaitForExit(10000)) 'A test-owned playback child survived close.';$c.Dispose()}
    Assert (($digests -join ',') -ceq (@($names|ForEach-Object {(Get-FileHash -LiteralPath (Join-Path $media $_)).Hash}) -join ',')) 'Generated media changed.'
    $report.cases.playback='PASS'
    $report.presentedRgb=@($first,$second,$third)
    $report.generatedSha256=$digests

    # Seed incomplete and altered pairs inside fresh test-owned directories. No existing cache is removed.
    foreach($fault in 'missing','altered') {
        $disposable=[IO.Directory]::CreateDirectory((Join-Path $run ('local '+$fault))).FullName
        $pair=Pair $disposable
        [void][IO.Directory]::CreateDirectory((Join-Path $pair 'runtime'))
        Copy-Item -LiteralPath (Join-Path (Pair $cache) $localPlayer) -Destination (Join-Path $pair $localPlayer)
        if($fault -eq 'missing'){
            [IO.File]::WriteAllText((Join-Path $pair ($localRuntime+'.partial')),'Interrupted disposable extraction.')
        }else{
            $stream=[IO.File]::Open((Join-Path $pair $localRuntime),'CreateNew','Write','None')
            try {$stream.SetLength((Get-Item -LiteralPath (Join-Path (Pair $cache) $localRuntime)).Length)} finally {$stream.Dispose()}
        }
        Launch $disposable
        $instance=ObserveInstances $disposable 1
        VerifyPair $pair
        Assert (![IO.File]::Exists((Join-Path $pair ($localRuntime+'.partial')))) 'Stale runtime staging file survived recovery.'
        CloseInstance $instance
        $report.cases[$fault]='PASS'
    }
    foreach($wrapper in $starts){Assert ($wrapper.WaitForExit(10000)) 'Package launcher remained after normal player close.'}
    Assert (@([IO.Directory]::GetFileSystemEntries($alone)).Count -eq 1) 'An unexpected sibling appeared beside the single-file package.'
    $report.cachePayloadBytes=(Get-ChildItem -File -Recurse -LiteralPath (Pair $cache)|Measure-Object -Sum Length).Sum
    $report.status='PASS'
} catch {
    $report.status='FAIL'
    $report.error=$_.Exception.Message
    throw
} finally {
    foreach($p in $known){try {CloseInstance $p} catch {};$p.Dispose()}
    foreach($wrapper in $starts){$wrapper.Dispose()}
    Write-Phase0Json (Join-Path $run 'result.json') $report
    Write-Output $run
}
