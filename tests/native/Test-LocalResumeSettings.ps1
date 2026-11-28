#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$BuildDirectory,
    [Parameter(Mandatory)][string]$Runtime,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference='Stop'
$exe=& (Join-Path $PSScriptRoot 'New-LocalSettingsObserver.ps1') -BuildDirectory $BuildDirectory -Runtime $Runtime -PrivateDirectory $PrivateDirectory
& (Join-Path $PSScriptRoot 'Test-LocalPresentedRange.ps1') -Executable $exe -BinDirectory $BinDirectory -PrivateDirectory $PrivateDirectory -Only RESUME-SETTINGS -VideoOnlyControl
