#requires -Version 5.1
param([Parameter(Mandatory)][string]$PrivateDirectory)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Phase0.Common.ps1')
$root=New-Phase0Run $PrivateDirectory 'build-tools'
$manifest=[IO.File]::ReadAllText((Join-Path $PSScriptRoot 'native-build-lock.json')) | ConvertFrom-Json
foreach ($package in $manifest.packages) {
    $dir=[IO.Directory]::CreateDirectory((Join-Path $root $package.id)).FullName
    $archive=Join-Path $dir 'download.archive'
    curl.exe --fail --silent --show-error --location --retry 2 --max-time 1800 --output $archive $package.url
    if ($LASTEXITCODE -or (Get-FileHash -LiteralPath $archive).Hash -ne $package.sha256) { throw "Download or SHA-256 failed for $($package.id)." }
    tar.exe -xf $archive -C $dir
    if ($LASTEXITCODE) { throw "Extraction failed for $($package.id)." }
}
$root
