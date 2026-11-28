# Shared by the Windows diagnostic commands. PowerShell 5.1 and .NET Framework.
function Get-Phase0LocalItem([string]$Path, [switch]$Directory) {
    $absolute = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Path)
    if ($absolute -notmatch '^[A-Za-z]:\\[^:]*$' -or [IO.DriveInfo]::new($absolute.Substring(0,1)).DriveType -eq 'Network') {
        throw 'Choose a local filesystem path.'
    }
    $item = Get-Item -LiteralPath $absolute -Force -ErrorAction Stop
    if ($item.PSIsContainer -ne $Directory.IsPresent) { throw 'Unexpected file or directory type.' }
    $node = $item
    while ($null -ne $node) {
        if ($node.Attributes -band [IO.FileAttributes]::ReparsePoint) { throw 'Choose a path without links or junctions.' }
        if ($node -is [IO.FileInfo]) { $node = $node.Directory } else { $node = $node.Parent }
    }
    return $item
}

function New-Phase0Run([string]$PrivateDirectory, [string]$Prefix) {
    $parent = Get-Phase0LocalItem $PrivateDirectory -Directory
    for ($node = $parent; $null -ne $node; $node = $node.Parent) {
        if (Test-Path -LiteralPath (Join-Path $node.FullName 'scripts/Collect-Hw000.ps1')) { throw 'Private output must be outside the project.' }
    }
    $path = Join-Path $parent.FullName ($Prefix + '-' + [guid]::NewGuid().ToString('N'))
    return (New-Item -ItemType Directory -Path $path -ErrorAction Stop).FullName
}

function Write-Phase0Json([string]$Path, $Data) {
    # New unique run directories and atomic publication keep partial JSON from being accepted.
    $tmp = [IO.Path]::Combine([IO.Path]::GetDirectoryName($Path), [guid]::NewGuid().ToString('N') + '.tmp')
    try {
        [IO.File]::WriteAllText($tmp, (ConvertTo-Json -InputObject $Data -Depth 12), [Text.UTF8Encoding]::new($false))
        [IO.File]::Move($tmp, $Path)
    } finally { if ([IO.File]::Exists($tmp)) { [IO.File]::Delete($tmp) } }
}

function Open-Phase0Tools([string]$BinDirectory) {
    $dir = Get-Phase0LocalItem $BinDirectory -Directory
    $lockPath = Join-Path $PSScriptRoot 'phase0-media-tools.json'
    $lock = [IO.File]::ReadAllText($lockPath) | ConvertFrom-Json
    if ((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot $lock.archiveManifest)).Hash -ne $lock.archiveManifestSha256) {
        throw 'Archive manifest differs from its recorded digest.'
    }
    $handles = @{}
    try {
        foreach ($name in 'ffmpeg.exe','ffprobe.exe') {
            $item = Get-Phase0LocalItem (Join-Path $dir.FullName $name)
            $handles[$name] = $item.Open([IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
            if ((Get-FileHash -InputStream $handles[$name]).Hash -ne $lock.$name) { throw "Digest mismatch for $name." }
        }
        return $handles
    } catch { foreach ($h in $handles.Values) { $h.Dispose() }; throw }
}

function Invoke-Phase0Tool([string]$Exe, [string[]]$Arguments, [int]$TimeoutMs = 60000) {
    $info = [Diagnostics.ProcessStartInfo]::new()
    $info.FileName = $Exe
    $info.Arguments = (@(foreach ($arg in $Arguments) {
        if ($arg.Contains('"') -or $arg.EndsWith('\')) { throw 'Invalid diagnostic command argument.' }
        '"' + $arg + '"'
    }) -join ' ')
    $info.UseShellExecute = $false
    $info.CreateNoWindow = $true
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $info.EnvironmentVariables.Remove('FFREPORT')
    $p = [Diagnostics.Process]::Start($info)
    try {
        $out = $p.StandardOutput.ReadToEndAsync()
        $err = $p.StandardError.ReadToEndAsync()
        if (!$p.WaitForExit($TimeoutMs)) { throw 'Diagnostic command timed out.' }
        if ($p.ExitCode) { throw ([IO.Path]::GetFileName($Exe) + " exited $($p.ExitCode). " + $err.Result.Trim()) }
        return $out.Result
    } finally {
        if (!$p.HasExited) { $p.Kill(); $p.WaitForExit() }
        $p.Dispose()
    }
}
