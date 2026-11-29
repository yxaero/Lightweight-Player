#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$Runtime,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$stage=New-Phase0Run $PrivateDirectory 'resume-ui'
$observer=Get-Phase0LocalItem (Join-Path $BuildDirectory 'resume-ui-observer.exe')
$player=Get-Phase0LocalItem (Join-Path $BuildDirectory 'Lightweight Player.exe')
$lock=Get-Content -LiteralPath (Join-Path $PSScriptRoot '../../scripts/stock-mpv-lock.json') -Raw | ConvertFrom-Json
if((Get-FileHash -LiteralPath $Runtime).Hash -ne $lock.exeSha256){throw 'The staged runtime must match the player lock.'}
$exe=Join-Path $stage $observer.Name
Copy-Item -LiteralPath $observer.FullName -Destination $exe
$runtimeDirectory=New-Item -ItemType Directory -Path (Join-Path $stage 'runtime')
Copy-Item -LiteralPath $Runtime -Destination (Join-Path $runtimeDirectory.FullName 'mpv.exe')
# Sanitizer and libc++ builds load these from the build directory. Without them Windows shows a
# "DLL not found" box instead of starting the observer.
foreach($dll in 'libc++.dll','libunwind.dll','libclang_rt.asan_dynamic-x86_64.dll'){
    $found=Join-Path $BuildDirectory $dll
    if(Test-Path -LiteralPath $found){Copy-Item -LiteralPath $found -Destination $stage}
}
Write-Phase0Json (Join-Path $stage 'resume-observer.profile') ([ordered]@{
    player=(Get-FileHash -LiteralPath $player.FullName).Hash
    observer=(Get-FileHash -LiteralPath $exe).Hash
    provider=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'resume_fixture_directory.cpp')).Hash
})
Write-Output $exe
