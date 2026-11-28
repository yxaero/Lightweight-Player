[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$MpvPath,
    [string]$InstallDirectory = (Join-Path $env:LOCALAPPDATA 'Programs\Lightweight Player Preview'),
    [string]$ProjectShortcut
)

$ErrorActionPreference = 'Stop'
if (-not $ProjectShortcut) { $ProjectShortcut = Join-Path (Split-Path -Parent $PSScriptRoot) 'Lightweight Player.lnk' }
$pin = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'stock-mpv-lock.json') -Raw | ConvertFrom-Json
if ($pin.exeSha256 -notmatch '^[0-9a-fA-F]{64}$') { throw 'The local runtime lock is invalid.' }

$appName = 'Lightweight Player.exe'
$sourceApp = (Get-Item -LiteralPath (Join-Path $BuildDirectory $appName)).FullName
$sourceRuntime = (Get-Item -LiteralPath $MpvPath).FullName
$root = [IO.Path]::GetFullPath($InstallDirectory)
$shortcutPath = [IO.Path]::GetFullPath($ProjectShortcut)
if ([IO.Path]::GetExtension($shortcutPath) -ine '.lnk') { throw 'The project shortcut must end in .lnk.' }
$shortcutParent = [IO.Path]::GetDirectoryName($shortcutPath)
if (-not [IO.Directory]::Exists($shortcutParent)) { throw 'The shortcut directory does not exist.' }

function Copy-OpenFile([IO.FileStream]$Source, [string]$Destination) {
    $Source.Position = 0
    $outputFile = [IO.File]::Open($Destination, 'CreateNew', 'Write', 'None')
    try {
        $Source.CopyTo($outputFile)
        $outputFile.Flush($true)
    } finally { $outputFile.Dispose() }
}

function Test-InstalledCopy([string]$Directory, [string]$AppHash, [string]$MpvHash) {
    $exe = Join-Path $Directory $appName
    $mpv = Join-Path $Directory 'runtime\mpv.exe'
    return ((Test-Path -LiteralPath $exe -PathType Leaf) -and
        (Test-Path -LiteralPath $mpv -PathType Leaf) -and
        (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash -eq $AppHash -and
        (Get-FileHash -LiteralPath $mpv -Algorithm SHA256).Hash -eq $MpvHash)
}

$appStream = $null
$runtimeStream = $null
$stage = $null
$tempLink = $null
$installMutex = $null
$ownsInstallMutex = $false
try {
    # Hash and copy the same open handles so a replaced or changing source cannot be activated.
    $runtimeStream = [IO.File]::Open($sourceRuntime, 'Open', 'Read', 'Read')
    $runtimeHash = (Get-FileHash -InputStream $runtimeStream -Algorithm SHA256).Hash
    if ($runtimeHash -ne $pin.exeSha256) { throw 'The selected playback component differs from the approved SHA-256.' }
    $appStream = [IO.File]::Open($sourceApp, 'Open', 'Read', 'Read')
    $appHash = (Get-FileHash -InputStream $appStream -Algorithm SHA256).Hash
    # Staging, reading the previous shortcut, activating and pruning are one transaction.
    # A per-user mutex also covers alternate spellings of a directory and shared shortcuts.
    $sid = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
    $installMutex = [Threading.Mutex]::new($false, ('Global\LightweightPlayer.PreviewInstall.' + $sid))
    try {
        $ownsInstallMutex = $installMutex.WaitOne([TimeSpan]::FromMinutes(2))
    } catch [Threading.AbandonedMutexException] {
        # Windows transfers ownership to this waiter if the previous installer exited.
        $ownsInstallMutex = $true
    }
    if (-not $ownsInstallMutex) { throw 'Another player installation is still in progress. Try again after it finishes.' }
    $versions = Join-Path $root 'versions'
    [IO.Directory]::CreateDirectory($versions) | Out-Null
    $buildId = $appHash.Substring(0,16).ToLowerInvariant() + '-' + $runtimeHash.Substring(0,16).ToLowerInvariant()
    $destination = Join-Path $versions $buildId
    if (-not [IO.Directory]::Exists($destination)) {
        $stage = Join-Path $versions ('.install-' + [Guid]::NewGuid().ToString('N'))
        [IO.Directory]::CreateDirectory((Join-Path $stage 'runtime')) | Out-Null
        Copy-OpenFile $appStream (Join-Path $stage $appName)
        Copy-OpenFile $runtimeStream (Join-Path $stage 'runtime\mpv.exe')
        if (-not (Test-InstalledCopy $stage $appHash $runtimeHash)) { throw 'Staged player verification failed.' }
        [IO.Directory]::Move($stage, $destination)
        $stage = $null
    }
    if (-not (Test-InstalledCopy $destination $appHash $runtimeHash)) { throw 'The installed build failed verification.' }
    $target = Join-Path $destination $appName
    $shell = New-Object -ComObject WScript.Shell
    # The pair the shortcut opened before this activation stays installed for rollback.
    $previous = $null
    if ([IO.File]::Exists($shortcutPath)) {
        $previousTarget = $shell.CreateShortcut($shortcutPath).TargetPath
        if ($previousTarget) { $previous = [IO.Path]::GetDirectoryName([IO.Path]::GetFullPath($previousTarget)) }
    }
    $tempLink = Join-Path $shortcutParent ('.player-' + [Guid]::NewGuid().ToString('N') + '.lnk')
    $link = $shell.CreateShortcut($tempLink)
    $link.TargetPath = $target
    $link.WorkingDirectory = $destination
    $link.IconLocation = "$target,0"
    $link.Description = 'Open Lightweight Player'
    $link.Save()
    if ($shell.CreateShortcut($tempLink).TargetPath -ine $target) { throw 'Shortcut target verification failed.' }
    if ([IO.File]::Exists($shortcutPath)) {
        # Move-Item -Force could briefly remove the existing entry. Replace the link in one filesystem operation.
        $backupLink = Join-Path $shortcutParent ('.previous-player-' + [Guid]::NewGuid().ToString('N') + '.lnk')
        [IO.File]::Replace($tempLink, $shortcutPath, $backupLink)
        [IO.File]::Delete($backupLink)
    } else {
        [IO.File]::Move($tempLink, $shortcutPath)
    }
    $tempLink = $null
    # Each pair holds a full runtime copy, so keep only the active pair and one rollback pair (the one
    # the shortcut opened before). Remove only pairs this installer created (build-ID names, no reparse
    # points). A pair that is still running cannot be renamed and is left for the next install.
    $active = [IO.Path]::GetFullPath($destination).TrimEnd('\')
    $prior = if ($previous) { [IO.Path]::GetFullPath($previous).TrimEnd('\') } else { $null }
    $entries = [IO.DirectoryInfo]::new($versions).GetDirectories() |
        Where-Object { -not ($_.Attributes -band [IO.FileAttributes]::ReparsePoint) }
    $pairs = @($entries | Where-Object { $_.Name -match '^[0-9a-f]{16}-[0-9a-f]{16}$' })
    # Finish removals that an earlier install renamed but could not delete.
    foreach ($left in @($entries | Where-Object { $_.Name -match '^\.remove-[0-9a-f]{32}$' })) {
        try { [IO.Directory]::Delete($left.FullName, $true) } catch { Write-Warning "An old player version could not be removed: $($left.FullName)" }
    }
    # Reinstalling the active build changes nothing, so it keeps every pair, including its rollback pair.
    $keep = @($active)
    if ($prior -ieq $active) {
        $keep = @($pairs | ForEach-Object { $_.FullName.TrimEnd('\') })
    } elseif ($prior -and @($pairs | Where-Object { $_.FullName.TrimEnd('\') -ieq $prior }).Count) {
        $keep += $prior
    } else {
        # The shortcut opened nothing or a build outside this installation: keep the newest other pair.
        $fallback = $pairs | Where-Object { $_.FullName.TrimEnd('\') -ine $active } |
            Sort-Object CreationTimeUtc -Descending | Select-Object -First 1
        if ($fallback) { $keep += $fallback.FullName.TrimEnd('\') }
    }
    $removed = 0
    foreach ($old in $pairs) {
        if ($keep -icontains $old.FullName.TrimEnd('\')) { continue }
        $files = @($old.GetFiles('*', 'AllDirectories'))
        $dirs = @($old.GetDirectories('*', 'AllDirectories'))
        if (@($dirs + $files | Where-Object { $_.Attributes -band [IO.FileAttributes]::ReparsePoint }).Count) { continue }
        try {
            # Rename first: a running copy keeps its executable open and the rename fails as a whole.
            $doomed = Join-Path $versions ('.remove-' + [Guid]::NewGuid().ToString('N'))
            [IO.Directory]::Move($old.FullName, $doomed)
        } catch [IO.IOException] { continue } catch [UnauthorizedAccessException] { continue }
        try { [IO.Directory]::Delete($doomed, $true); $removed++ }
        catch { Write-Warning "An old player version could not be removed: $doomed" }
    }
    [pscustomobject]@{ Executable=$target; Shortcut=$shortcutPath; PlayerSha256=$appHash; RuntimeSha256=$runtimeHash; RemovedVersions=$removed }
} finally {
    # Remaining cleanup touches only this invocation's unique temporary paths.
    if ($ownsInstallMutex) { $installMutex.ReleaseMutex() }
    if ($installMutex) { $installMutex.Dispose() }
    if ($appStream) { $appStream.Dispose() }
    if ($runtimeStream) { $runtimeStream.Dispose() }
    if ($tempLink) { [IO.File]::Delete($tempLink) }
    if ($stage -and [IO.Directory]::Exists($stage)) {
        # Remove only files created in our unique staging directory.
        [IO.File]::Delete((Join-Path $stage $appName))
        [IO.File]::Delete((Join-Path $stage 'runtime\mpv.exe'))
        $runtimeDirectory = Join-Path $stage 'runtime'
        if ([IO.Directory]::Exists($runtimeDirectory)) { [IO.Directory]::Delete($runtimeDirectory) }
        [IO.Directory]::Delete($stage)
    }
}
