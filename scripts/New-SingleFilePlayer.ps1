#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$ToolRoot,
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$MpvPath,
    [Parameter(Mandatory)][string]$OutputPath,
    [string]$PlayerVerification = (Join-Path $PSScriptRoot '../reports/pr/Local-fullscreen-timeline/report.json')
)
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..')).Path
$llvm = Join-Path (Resolve-Path -LiteralPath $ToolRoot).Path 'llvm/llvm-mingw-20250826-ucrt-x86_64/bin'
$compiler = (Get-Item -LiteralPath (Join-Path $llvm 'clang++.exe')).FullName
$windres = (Get-Item -LiteralPath (Join-Path $llvm 'x86_64-w64-mingw32-windres.exe')).FullName
$player = (Get-Item -LiteralPath (Join-Path $BuildDirectory 'Lightweight Player.exe')).FullName
$runtime = (Get-Item -LiteralPath $MpvPath).FullName
$approved = Get-Content -Raw -Encoding UTF8 -LiteralPath $PlayerVerification | ConvertFrom-Json
$locked = Get-Content -Raw -Encoding UTF8 -LiteralPath (Join-Path $PSScriptRoot 'stock-mpv-lock.json') | ConvertFrom-Json
if ($approved.release -notmatch '^[a-f0-9]{64}$' -or $locked.exeSha256 -notmatch '^[a-f0-9]{64}$' -or $approved.runtime -ine $locked.exeSha256) {
    throw 'The local preview build and codec records must identify the same approved runtime.'
}
$output = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($OutputPath)
if ([IO.Path]::GetExtension($output) -ine '.exe') { throw 'Choose an output filename ending in .exe.' }
$outputParent = [IO.Path]::GetDirectoryName($output)
[void][IO.Directory]::CreateDirectory($outputParent)
if (![Environment]::Is64BitProcess) { throw 'Run this build in 64-bit PowerShell.' }
if (!('LightweightPlayer.Packaging.Payload' -as [type])) {
    Add-Type -Path (Join-Path $PSScriptRoot 'SingleFileCompression.cs')
}

$stage = [IO.Directory]::CreateDirectory((Join-Path ([IO.Path]::GetTempPath()) ('lp-onefile-build-' + [guid]::NewGuid().ToString('N')))).FullName
$outputTemp = $null
$previousPath = $env:PATH
try {
    $playerSize = [LightweightPlayer.Packaging.Payload]::Write($player, $approved.release, (Join-Path $stage 'player.lzms'))
    $runtimeSize = [LightweightPlayer.Packaging.Payload]::Write($runtime, $locked.exeSha256, (Join-Path $stage 'mpv.lzms'))
    $header = @"
#pragma once
namespace lp::single_file {
inline constexpr char playerSha256[] = "$($approved.release)";
inline constexpr char runtimeSha256[] = "$($locked.exeSha256)";
inline constexpr unsigned long long playerSize = ${playerSize}ULL;
inline constexpr unsigned long long runtimeSize = ${runtimeSize}ULL;
}
"@
    [IO.File]::WriteAllText((Join-Path $stage 'single_file_payload.hpp'), $header, [Text.Encoding]::ASCII)
    $manifest = @'
<?xml version="1.0" encoding="UTF-8" standalone="yes"?>
<assembly xmlns="urn:schemas-microsoft-com:asm.v1" manifestVersion="1.0">
  <assemblyIdentity version="1.0.0.0" processorArchitecture="amd64" name="LightweightPlayer.SingleFile" type="win32"/>
  <trustInfo xmlns="urn:schemas-microsoft-com:asm.v3"><security><requestedPrivileges><requestedExecutionLevel level="asInvoker" uiAccess="false"/></requestedPrivileges></security></trustInfo>
</assembly>
'@
    [IO.File]::WriteAllText((Join-Path $stage 'launcher.manifest'), $manifest, [Text.Encoding]::ASCII)
    Copy-Item -LiteralPath (Join-Path $repo 'src/player/player.ico') -Destination (Join-Path $stage 'player.ico')
    Copy-Item -LiteralPath (Join-Path $repo 'src/single_file/main.cpp') -Destination (Join-Path $stage 'main.cpp')
    $sourceHash = (Get-FileHash -LiteralPath (Join-Path $stage 'main.cpp')).Hash
    $rc = @('1 24 "launcher.manifest"', '101 ICON "player.ico"', '101 RCDATA "player.lzms"', '102 RCDATA "mpv.lzms"')
    [IO.File]::WriteAllLines((Join-Path $stage 'payload.rc'), $rc, [Text.Encoding]::ASCII)
    $env:PATH = $llvm + ';' + $previousPath
    Push-Location -LiteralPath $stage
    try {
        & $windres -i payload.rc -o payload.o -O coff
        if ($LASTEXITCODE -ne 0) { throw 'Packaging the Windows resources failed.' }
        $flags = @('-std=c++20', '-Os', '-s', '-static', '-municode', '-mwindows', '-Wall', '-Wextra', '-Wpedantic', '-Werror',
            '-DUNICODE', '-D_UNICODE', '-DWIN32_LEAN_AND_MEAN', '-DNOMINMAX', '-D_WIN32_WINNT=0x0A00', '-I.',
            '-Wl,--no-insert-timestamp', '-Wl,--dependent-load-flag=0x800', 'main.cpp', 'payload.o', '-o', 'package.exe',
            '-lbcrypt', '-lcabinet', '-lshell32', '-lole32', '-luuid')
        & $compiler @flags
        if ($LASTEXITCODE -ne 0) { throw 'Linking the single-file launcher failed.' }
    } finally { Pop-Location }
    $package = Join-Path $stage 'package.exe'
    $sha = (Get-FileHash -LiteralPath $package -Algorithm SHA256).Hash
    if ([IO.File]::Exists($output)) {
        if ((Get-FileHash -LiteralPath $output -Algorithm SHA256).Hash -cne $sha) {
            throw 'A different file already exists at the destination. Choose a new output filename.'
        }
    } else {
        $outputTemp = Join-Path $outputParent ('.onefile-' + [guid]::NewGuid().ToString('N') + '.tmp')
        [IO.File]::Copy($package, $outputTemp, $false)
        [IO.File]::Move($outputTemp, $output)
        $outputTemp = $null
    }
    [pscustomobject]@{ Output = $output; Bytes = (Get-Item -LiteralPath $output).Length; SHA256 = $sha; BootstrapSHA256 = $sourceHash; PlayerBytes = $playerSize; RuntimeBytes = $runtimeSize }
} finally {
    $env:PATH = $previousPath
    if ($outputTemp) { [IO.File]::Delete($outputTemp) }
    foreach ($file in 'single_file_payload.hpp','launcher.manifest','player.ico','main.cpp','payload.rc','player.lzms','mpv.lzms','payload.o','package.exe') {
        [IO.File]::Delete((Join-Path $stage $file))
    }
    [IO.Directory]::Delete($stage, $false)
}
