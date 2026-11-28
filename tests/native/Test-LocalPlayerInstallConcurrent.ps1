#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string[]]$Builds,
    [Parameter(Mandatory)][string]$MpvPath,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [string]$InstallerPath = (Join-Path $PSScriptRoot '../../scripts/Install-LocalPlayer.ps1')
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$installer = (Get-Phase0LocalItem $InstallerPath).FullName
$runtime = (Get-Phase0LocalItem $MpvPath).FullName
$runtimeHash = (Get-FileHash -LiteralPath $runtime).Hash
$out = New-Phase0Run $PrivateDirectory 'local-player-concurrent'
$root = Join-Path $out 'install'
$shortcut = Join-Path $out 'test.lnk'
$appName = 'Lightweight Player.exe'
$dirs = @($Builds | ForEach-Object { (Get-Phase0LocalItem $_ -Directory).FullName })
$hashes = @($dirs | ForEach-Object { (Get-FileHash -LiteralPath (Join-Path $_ $appName)).Hash })
if ($dirs.Count -ne 3 -or @($hashes | Select-Object -Unique).Count -ne 3) { throw 'Supply three distinct preview builds.' }

function Invoke-Install([string]$Build, [string]$Component) {
    & $installer -BuildDirectory $Build -MpvPath $Component -InstallDirectory $root -ProjectShortcut $shortcut
}
function Assert-Pair([string]$Launcher, [string]$Expected) {
    $component = Join-Path ([IO.Path]::GetDirectoryName($Launcher)) 'runtime/mpv.exe'
    if ((Get-FileHash -LiteralPath $Launcher).Hash -ne $Expected -or
        (Get-FileHash -LiteralPath $component).Hash -ne $runtimeHash) { throw 'The installed pair differs from its input.' }
}
function Assert-Active([string]$Expected) {
    $link = (New-Object -ComObject WScript.Shell).CreateShortcut($shortcut)
    if ($link.WorkingDirectory -ine [IO.Path]::GetDirectoryName($link.TargetPath)) { throw 'Incorrect shortcut working directory.' }
    Assert-Pair $link.TargetPath $Expected
}

$initial = Invoke-Install $dirs[0] $runtime
Assert-Active $hashes[0]
$eventPrefix = 'Local\LightweightPlayer.InstallTest.' + [guid]::NewGuid().ToString('N')
$events = @{}
$jobs = @()
$worker = {
    param($installer, $build, $runtime, $root, $shortcut, $prefix, $first)
    $ErrorActionPreference = 'Stop'
    function Get-CheckpointLine([string]$pattern) {
        $lines = @(Select-String -LiteralPath $installer -Pattern $pattern -SimpleMatch)
        if ($lines.Count -ne 1) { throw "Expected exactly one installer checkpoint: $pattern" }
        $lines[0].LineNumber
    }
    $global:hcWaiting = [Threading.EventWaitHandle]::OpenExisting($prefix + '.waiting')
    $global:hcRelease = [Threading.EventWaitHandle]::OpenExisting($prefix + '.release')
    $global:hcStarted = [Threading.EventWaitHandle]::OpenExisting($prefix + '.started')
    $global:hcEntered = [Threading.EventWaitHandle]::OpenExisting($prefix + '.entered')
    $breakpoints = @()
    try {
        if ($first) {
            # Pause after the first installer read the active link, before its atomic activation.
            $breakpoints += Set-PSBreakpoint -Script $installer -Line (Get-CheckpointLine '$tempLink = Join-Path $shortcutParent') -Action {
                [void]$global:hcWaiting.Set()
                if (-not $global:hcRelease.WaitOne(90000)) { throw 'Timed out waiting for test release.' }
            }
        } else {
            # The second process is inside the ordinary installer and has opened its input files.
            $breakpoints += Set-PSBreakpoint -Script $installer -Line (Get-CheckpointLine '$appHash = (Get-FileHash') -Action {
                [void]$global:hcStarted.Set()
            }
            $breakpoints += Set-PSBreakpoint -Script $installer -Line (Get-CheckpointLine '$destination = Join-Path $versions') -Action {
                [void]$global:hcEntered.Set()
            }
        }
        & $installer -BuildDirectory $build -MpvPath $runtime -InstallDirectory $root -ProjectShortcut $shortcut
    } finally {
        $breakpoints | Remove-PSBreakpoint
        foreach ($event in $global:hcWaiting, $global:hcRelease, $global:hcStarted, $global:hcEntered) { $event.Dispose() }
    }
}
try {
    foreach ($suffix in 'waiting','release','started','entered') {
        $events[$suffix] = [Threading.EventWaitHandle]::new($false, 'ManualReset', ($eventPrefix + '.' + $suffix))
    }
    $jobs += Start-Job -ScriptBlock $worker -ArgumentList $installer,$dirs[1],$runtime,$root,$shortcut,$eventPrefix,$true
    if (-not $events.waiting.WaitOne(60000)) { throw 'First installation failed to reach activation.' }
    $jobs += Start-Job -ScriptBlock $worker -ArgumentList $installer,$dirs[2],$runtime,$root,$shortcut,$eventPrefix,$false
    if (-not $events.started.WaitOne(60000)) { throw 'Second installation failed to reach its input checkpoint.' }
    $interleaved = $events.entered.WaitOne(2500)
    if ($interleaved -and -not (Wait-Job $jobs[1] -Timeout 60)) { throw 'Overlapping install did not finish before release.' }
    [void]$events.release.Set()
    if (@(Wait-Job -Job $jobs -Timeout 75).Count -ne 2) { throw 'Concurrent installs timed out.' }
    $first = Receive-Job $jobs[0] -ErrorAction Stop
    $second = Receive-Job $jobs[1] -ErrorAction Stop
    if ($interleaved) {
        $target = (New-Object -ComObject WScript.Shell).CreateShortcut($shortcut).TargetPath
        throw ('Installations interleaved during activation. Final launcher exists: ' + [IO.File]::Exists($target))
    }
    if (-not $events.entered.WaitOne(0)) { throw 'Second installation did not enter after the first committed.' }
    Assert-Active $hashes[2]
    Assert-Pair $first.Executable $hashes[1]
    Assert-Pair $second.Executable $hashes[2]
    if ([IO.File]::Exists($initial.Executable)) { throw 'Eligible original build survived both activations.' }
    $retained = [IO.Path]::GetDirectoryName($first.Executable)
    $restore = Invoke-Install $retained (Join-Path $retained 'runtime/mpv.exe')
    Assert-Active $hashes[1]
    $next = Invoke-Install $dirs[0] $runtime
    Assert-Active $hashes[0]
    Assert-Pair $restore.Executable $hashes[1]
    if ([IO.File]::Exists($second.Executable) -or $next.RemovedVersions -ne 1) { throw 'Sequential pruning retained the wrong pair.' }
    $receipt = [ordered]@{
        status = 'PASS'; test = 'HC-INSTALL'; windowsBuild = [Environment]::OSVersion.Version.ToString()
        installerSha256 = (Get-FileHash -LiteralPath $installer).Hash
        harnessSha256 = (Get-FileHash -LiteralPath $PSCommandPath).Hash
        runtimeSha256 = $runtimeHash; launcherSha256 = $hashes
        cases = @('Coordinated activations serialized','Both processes completed','Active pair independently rehashed',
            'Last displaced launcher and runtime independently rehashed','Restored directly from retained pair',
            'Next sequential activation pruned only the eligible old pair')
    }
    $path = Join-Path $out 'concurrent-result.json'
    Write-Phase0Json $path $receipt
    [pscustomobject]@{ Cases = $receipt.cases.Count; Result = 'PASS'; Receipt = $path }
} finally {
    if ($events.release) { [void]$events.release.Set() }
    foreach ($job in $jobs) { Remove-Job $job -Force }
    foreach ($event in $events.Values) { $event.Dispose() }
}
