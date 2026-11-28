#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$FirstBuild,
    [Parameter(Mandatory)][string]$SecondBuild,
    [Parameter(Mandatory)][string]$MpvPath,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference = 'Stop'
$scripts = Join-Path $PSScriptRoot '../../scripts'
. (Join-Path $scripts 'Phase0.Common.ps1')
$installer = Join-Path $scripts 'Install-LocalPlayer.ps1'
$runtime = (Get-Phase0LocalItem $MpvPath).FullName
$expected = (Get-Content -LiteralPath (Join-Path $scripts 'stock-mpv-lock.json') -Raw | ConvertFrom-Json).exeSha256
$first = (Get-Phase0LocalItem $FirstBuild -Directory).FullName
$second = (Get-Phase0LocalItem $SecondBuild -Directory).FullName
$appName = 'Lightweight Player.exe'
$firstHash = (Get-FileHash -LiteralPath (Join-Path $first $appName)).Hash
$secondHash = (Get-FileHash -LiteralPath (Join-Path $second $appName)).Hash
if ($firstHash -eq $secondHash -or (Get-FileHash -LiteralPath $runtime).Hash -ne $expected) {
    throw 'Supply two distinct locally built preview launchers and their approved stock runtime.'
}
$out = New-Phase0Run $PrivateDirectory 'local-player-install'
$root = Join-Path $out 'install'
$shortcut = Join-Path $out 'test.lnk'
$versions = Join-Path $root 'versions'
$shell = New-Object -ComObject WScript.Shell
$cases = [ordered]@{}

function Install-Build([string]$Build, [string]$Component) {
    & $installer -BuildDirectory $Build -MpvPath $Component -InstallDirectory $root -ProjectShortcut $shortcut
}
function Assert-Active([string]$Path, [string]$Digest) {
    $link = $shell.CreateShortcut($shortcut)
    $directory = [IO.Path]::GetDirectoryName($Path)
    if ($link.TargetPath -ine $Path -or $link.WorkingDirectory -ine $directory -or
        (Get-FileHash -LiteralPath $link.TargetPath).Hash -ne $Digest -or
        (Get-FileHash -LiteralPath (Join-Path $directory 'runtime/mpv.exe')).Hash -ne $expected) {
        throw 'The active shortcut, launcher or component differed from the expected verified pair.'
    }
}
function Assert-Rejected([scriptblock]$Attempt, [string]$Reason) {
    try { & $Attempt | Out-Null }
    catch {
        if ($Reason -and $_.Exception.Message -notmatch $Reason) { throw }
        return
    }
    throw 'An install expected to fail reported success.'
}

$initial = Install-Build $first $runtime
Assert-Active $initial.Executable $firstHash
$cases.cleanInstall = 'PASS'
$again = Install-Build $first $runtime
Assert-Active $again.Executable $firstHash
if ($again.Executable -ine $initial.Executable -or @(Get-ChildItem $versions -Directory).Count -ne 1) {
    throw 'Installing an identical build created a second installation.'
}
$cases.repeatInstall = 'PASS'

$bad = Join-Path $out 'deliberately-invalid-component.bin'
[IO.File]::WriteAllBytes($bad, [byte[]](0,1,2,3))
Assert-Rejected {Install-Build $second $bad} 'approved SHA-256'
Assert-Active $initial.Executable $firstHash
if (@(Get-ChildItem $versions -Directory).Count -ne 1) { throw 'Failed verification staged a version.' }
$cases.corruptInputRemovedFromActivation = 'PASS'

# Deny deletion of the shortcut during activation. The complete previous pair must
# stay accessible. The verified, staged second pair may be retained for retry.
$heldLink = [IO.File]::Open($shortcut, 'Open', 'Read', 'Read')
try { Assert-Rejected {Install-Build $second $runtime} 'Replace' }
finally { $heldLink.Dispose() }
Assert-Active $initial.Executable $firstHash
$cases.failedShortcutActivationPreservedFirst = 'PASS'
$upgrade = Install-Build $second $runtime
Assert-Active $upgrade.Executable $secondHash
if (@(Get-ChildItem $versions -Directory).Count -ne 2) { throw 'Expected exactly two retained complete pairs.' }
$cases.retryActivatedSecond = 'PASS'

# Restore from the retained first pair itself, without referring to the original
# build directory or the source runtime package.
$retained = [IO.Path]::GetDirectoryName($initial.Executable)
$restored = Install-Build $retained (Join-Path $retained 'runtime/mpv.exe')
Assert-Active $restored.Executable $firstHash
$cases.restoreRetainedFirst = 'PASS'

# Damage only the inactive disposable copy. Its source, the live first pair and
# the user's normal installation are separate from this fresh private directory.
$inactive = Join-Path ([IO.Path]::GetDirectoryName($upgrade.Executable)) 'runtime/mpv.exe'
[IO.File]::WriteAllBytes($inactive, [byte[]](9,8,7))
Assert-Rejected {Install-Build $second $runtime} 'installed build failed verification'
Assert-Active $initial.Executable $firstHash
$cases.damagedRetainedSecondRejected = 'PASS'
if (@(Get-ChildItem $versions -Directory -Filter '.install-*').Count -or
    @(Get-ChildItem $out -File -Filter '.player-*.lnk').Count -or
    @(Get-ChildItem $out -File -Filter '.previous-player-*.lnk').Count) { throw 'Installer staging residue.' }
$cases.stagingCleanup = 'PASS'

$receipt = [ordered]@{
    scope = 'Local preview installer, two launchers with one pinned runtime; no network trace or release update.'
    windowsBuild = [Environment]::OSVersion.Version.ToString()
    firstLauncherSha256 = $firstHash
    secondLauncherSha256 = $secondHash
    runtimeSha256 = $expected
    installerSha256 = (Get-FileHash -LiteralPath $installer).Hash
    cases = $cases
}
Write-Phase0Json (Join-Path $out 'install-result.json') $receipt
[pscustomobject]@{ Cases=$cases.Count; Result='PASS'; Receipt=(Join-Path $out 'install-result.json') }
