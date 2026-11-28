#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$HostManifest,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{64}$')][string]$HostManifestSha256,
    [Parameter(Mandatory)][string]$LibraryManifest,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{64}$')][string]$LibraryManifestSha256,
    [Parameter(Mandatory)][string]$LibraryDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Phase0.Common.ps1')

function Read-PinnedManifest($Path, $Digest) {
    $item=Get-Phase0LocalItem $Path
    $guard=$item.Open('Open','Read','Read')
    try {
        if((Get-FileHash -InputStream $guard).Hash -ine $Digest){throw 'Unexpected build manifest.'}
        Get-Content -Raw -LiteralPath $item.FullName | ConvertFrom-Json
    } finally { $guard.Dispose() }
}

$base=Read-PinnedManifest $HostManifest $HostManifestSha256
$variant=Read-PinnedManifest $LibraryManifest $LibraryManifestSha256
if($base.kind -cne 'embedded-mpv-d3d11'){throw 'Expected a qualified embedded host build.'}
$hostDirectory=Join-Path (Split-Path -Parent (Get-Phase0LocalItem $HostManifest).FullName) 'stage'
$libraryRoot=(Get-Phase0LocalItem $LibraryDirectory -Directory).FullName
$expected=@{}
foreach($entry in $base.files){
    if($entry.file -notmatch '^[\w+.-]+\.(exe|dll)$' -or $expected.ContainsKey($entry.file)){throw 'Invalid host manifest member.'}
    $expected[$entry.file]=$entry
}
if(!$expected.ContainsKey('embedded-probe.exe') -or !$expected.ContainsKey('libmpv-2.dll')){throw 'Incomplete embedded host.'}
$selected=@{'embedded-probe.exe'=$expected['embedded-probe.exe']}
$hostFiles=@('embedded-probe.exe')
if([object]::Equals($base.hostAddressSanitizer,$true)){
    $asan='libclang_rt.asan_dynamic-x86_64.dll'
    if(!$expected.ContainsKey($asan)){throw 'Missing host sanitizer runtime.'}
    $selected[$asan]=$expected[$asan]
    $hostFiles+=$asan
}
foreach($entry in $variant.files){
    $name=$entry.file
    if($name -notmatch '^[\w+.-]+\.dll$' -or !$expected.ContainsKey($name) -or $selected.ContainsKey($name)){throw 'Unexpected or duplicate library member.'}
    if($name -ine 'libmpv-2.dll' -and $expected[$name].sha256 -ine $entry.sha256){throw "Codec dependency changed: $name"}
    $selected[$name]=$entry
}
if($selected.Count -ne $expected.Count){throw 'Library manifest omitted an embedded dependency.'}

$root=New-Phase0Run $PrivateDirectory 'embedded-stage'
$stage=[IO.Directory]::CreateDirectory((Join-Path $root 'stage')).FullName
$files=@(foreach($name in ($selected.Keys | Sort-Object)){
    $entry=$selected[$name]
    $directory=if($name -iin $hostFiles){$hostDirectory}else{$libraryRoot}
    $item=Get-Phase0LocalItem (Join-Path $directory $name)
    $destination=Join-Path $stage $name
    Copy-Item -LiteralPath $item.FullName -Destination $destination
    $digest=(Get-FileHash -LiteralPath $destination).Hash
    $bytes=(Get-Item -LiteralPath $destination).Length
    if($digest -ine $entry.sha256 -or $bytes -ne $entry.bytes){throw "Staged binary differs: $name"}
    [pscustomobject]@{file=$name;sha256=$digest;bytes=$bytes}
})
$out=Join-Path $root 'stage-manifest.json'
Write-Phase0Json $out ([ordered]@{kind='embedded-mpv-d3d11';hostSourceSha256=$base.hostSourceSha256;
    hostAddressSanitizer=[object]::Equals($base.hostAddressSanitizer,$true);hostManifestSha256=$HostManifestSha256;libraryManifestSha256=$LibraryManifestSha256;files=$files})
[pscustomobject]@{HostPath=(Join-Path $stage 'embedded-probe.exe');StageManifest=$out;ManifestSha256=(Get-FileHash -LiteralPath $out).Hash}
