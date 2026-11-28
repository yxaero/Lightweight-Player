#requires -Version 5.1
# Retention of installed player pairs: the installer keeps the active pair and one rollback pair.
# Uses a fresh private install root, never the user's installation.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string[]]$Builds, # Three directories with distinct 'Lightweight Player.exe' files.
    [Parameter(Mandatory)][string]$MpvPath,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference = 'Stop'
$scripts = Join-Path $PSScriptRoot '../../scripts'
. (Join-Path $scripts 'Phase0.Common.ps1')
$installer = Join-Path $scripts 'Install-LocalPlayer.ps1'
$runtime = (Get-Phase0LocalItem $MpvPath).FullName
$appName = 'Lightweight Player.exe'
$dirs = @($Builds | ForEach-Object { (Get-Phase0LocalItem $_ -Directory).FullName })
$hashes = @($dirs | ForEach-Object { (Get-FileHash -LiteralPath (Join-Path $_ $appName)).Hash })
if ($dirs.Count -ne 3 -or @($hashes | Select-Object -Unique).Count -ne 3) { throw 'Supply three builds with distinct launchers.' }
$out = New-Phase0Run $PrivateDirectory 'local-player-prune'
$root = Join-Path $out 'install'
$shortcut = Join-Path $out 'test.lnk'
$versions = Join-Path $root 'versions'
$shell = New-Object -ComObject WScript.Shell
$cases = [ordered]@{}

function Install-Build([string]$Build, [string]$Component = $runtime) {
    & $installer -BuildDirectory $Build -MpvPath $Component -InstallDirectory $root -ProjectShortcut $shortcut
}
function Get-Pairs { @(Get-ChildItem -LiteralPath $versions -Directory | Where-Object Name -match '^[0-9a-f]{16}-[0-9a-f]{16}$' | ForEach-Object Name | Sort-Object) }
function Get-Id([int]$i) { $hashes[$i].Substring(0, 16).ToLowerInvariant() + '-' + (Get-FileHash -LiteralPath $runtime).Hash.Substring(0, 16).ToLowerInvariant() }
function Assert-Pairs([int[]]$expected, [string]$case) {
    $want = @($expected | ForEach-Object { Get-Id $_ } | Sort-Object)
    $have = Get-Pairs
    if (($want -join ',') -ne ($have -join ',')) { throw "$case kept [$($have -join ', ')], expected [$($want -join ', ')]." }
}
function Assert-Active([int]$i) {
    $target = $shell.CreateShortcut($shortcut).TargetPath
    if ((Get-FileHash -LiteralPath $target).Hash -ne $hashes[$i]) { throw "The shortcut does not open build $i." }
}

$a = Install-Build $dirs[0]; Start-Sleep -Milliseconds 50
$b = Install-Build $dirs[1]; Start-Sleep -Milliseconds 50
Assert-Pairs @(0, 1) 'Two installs'; Assert-Active 1
$c = Install-Build $dirs[2]
Assert-Pairs @(1, 2) 'Third install'; Assert-Active 2
if ($c.RemovedVersions -ne 1) { throw "Third install reported $($c.RemovedVersions) removed versions." }
$cases.thirdInstallRemovesOldest = 'PASS'

# Reinstalling the active build keeps its rollback pair.
$again = Install-Build $dirs[2]
Assert-Pairs @(1, 2) 'Reinstall'; Assert-Active 2
if ($again.RemovedVersions -ne 0) { throw 'Reinstalling the active build removed a version.' }
$cases.reinstallKeepsRollback = 'PASS'

# Roll back from the retained pair itself.
$retained = [IO.Path]::GetDirectoryName($b.Executable)
$back = Install-Build $retained (Join-Path $retained 'runtime/mpv.exe')
Assert-Pairs @(1, 2) 'Rollback'; Assert-Active 1
$cases.rollbackFromRetainedPair = 'PASS'

# A pair whose launcher is open (running) survives and is removed by a later install.
$heldPath = Join-Path ([IO.Path]::GetDirectoryName($c.Executable)) $appName
$held = [IO.File]::Open($heldPath, 'Open', 'Read', 'Read')
try {
    $d = Install-Build $dirs[0]
    Assert-Active 0
    Assert-Pairs @(0, 1, 2) 'Install while a retained launcher is open'
} finally { $held.Dispose() }
# The next activation change removes it.
$e = Install-Build $dirs[1]
Assert-Pairs @(0, 1) 'Install after the launcher closed'; Assert-Active 1
if ($e.RemovedVersions -ne 1) { throw "The follow-up install reported $($e.RemovedVersions) removed versions." }
$cases.openPairSurvivesUntilClosed = 'PASS'

if (@(Get-ChildItem -LiteralPath $versions -Directory -Force | Where-Object Name -match '^\.(install|remove)-').Count) { throw 'Installer residue.' }
$cases.noResidue = 'PASS'

$receipt = [ordered]@{
    scope = 'Local preview installer retention with three launchers and one pinned runtime.'
    windowsBuild = [Environment]::OSVersion.Version.ToString()
    launcherSha256 = $hashes
    runtimeSha256 = (Get-FileHash -LiteralPath $runtime).Hash
    installerSha256 = (Get-FileHash -LiteralPath $installer).Hash
    cases = $cases
}
Write-Phase0Json (Join-Path $out 'prune-result.json') $receipt
[pscustomobject]@{ Cases = $cases.Count; Result = 'PASS'; Receipt = (Join-Path $out 'prune-result.json') }
