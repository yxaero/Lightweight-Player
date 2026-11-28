#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$ColdBuildDirectory,
    [Parameter(Mandatory)][string]$MpvSourceArchive,
    [Parameter(Mandatory)][string]$ToolRoot,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [switch]$AddressSanitizer
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Phase0.Common.ps1')

$cold=(Get-Phase0LocalItem $ColdBuildDirectory -Directory).FullName
$tool=(Get-Phase0LocalItem $ToolRoot -Directory).FullName
$archive=Get-Phase0LocalItem $MpvSourceArchive
$sourceSha='A4A79FA6CA728762AC407734B0F93DBCBBA250C3BB3BF97B77A342042BE802E4'
$runtimeSha='F4F6B85E8BB56B376A9776597276863F3C67B272D8471BD11FD3FC1AE2C42A25'
$runtime=Get-Phase0LocalItem (Join-Path $cold 'player-launcher-manifest-first.json')
if((Get-FileHash -LiteralPath $archive.FullName).Hash -ine $sourceSha -or (Get-FileHash -LiteralPath $runtime.FullName).Hash -ine $runtimeSha){
    throw 'This embedded probe requires the qualified, unmodified mpv 0.42 source and the paired offline FFmpeg build.'
}
$root=New-Phase0Run $PrivateDirectory 'embedded-build'
$sources=[IO.Directory]::CreateDirectory((Join-Path $root 'sources')).FullName
$stage=[IO.Directory]::CreateDirectory((Join-Path $root 'stage')).FullName
$tar=Join-Path $env:SystemRoot 'System32/tar.exe'
& $tar -xf $archive.FullName -C $sources
if($LASTEXITCODE){throw 'Cannot extract the pinned mpv source.'}
$cpp=(Get-Item -LiteralPath (Join-Path $PSScriptRoot '../tests/native/EmbeddedMpvD3D11.cpp')).FullName
$include=Join-Path $sources 'mpv-b0841e8c4d156b8403dc1876c4cbd9011eb583f3/include'
$toolsBin=Join-Path $cold 'temp/lp-m0-tools-be7c3f93d93bd8/llvm/llvm-mingw-20250826-ucrt-x86_64/bin'
$bash=Join-Path $cold 'host/msys64/usr/bin/bash.exe'
$shellRecipe=Join-Path $PSScriptRoot 'Build-EmbeddedMpv.sh'
# Windows checkout line endings must not change the shell program passed to MSYS.
[IO.File]::WriteAllText((Join-Path $root 'build-embedded.sh'),[IO.File]::ReadAllText($shellRecipe).Replace([string][char]13,''),[Text.UTF8Encoding]::new($false))
$original=@{}
foreach($key in 'PATH','MSYSTEM','CHERE_INVOKING','LIC_NATIVE_TOOLS','EMBED_COLD_ROOT'){$original[$key]=[Environment]::GetEnvironmentVariable($key)}
Push-Location -LiteralPath $root
try {
    $env:MSYSTEM='MSYS';$env:CHERE_INVOKING='1';$env:LIC_NATIVE_TOOLS=$toolsBin;$env:EMBED_COLD_ROOT=$cold
    $env:Path=(Split-Path $bash)+';'+$env:SystemRoot+'\System32;'+$env:SystemRoot
    & $bash --noprofile --norc ./build-embedded.sh
    if($LASTEXITCODE){throw "libmpv build failed. Inspect $root/configure.log and build.log."}
    $compiler=Join-Path $toolsBin 'clang++.exe'
    $sourceHeaders=(Get-Item -LiteralPath (Join-Path $PSScriptRoot '../src')).FullName
    $hostFlags=if($AddressSanitizer){@('-O0','-g','-fsanitize=address','-fno-omit-frame-pointer')}else{@('-O2','-DNDEBUG')}
    $cppArgs=@('-std=c++20')+$hostFlags+@('-Wall','-Wextra','-Werror','-D_WIN32_WINNT=0x0A00','-DUNICODE','-D_UNICODE','-municode','-static',
        ('-I'+$include),('-I'+(Join-Path $tool 'json/json-3.12.0/include')),('-I'+$sourceHeaders),$cpp,(Join-Path $root 'build/libmpv.dll.a'),
        '-ldxgi','-ld3d11','-lpsapi','-luser32','-Wl,--no-insert-timestamp','-o',(Join-Path $stage 'embedded-probe.exe'))
    & $compiler @cppArgs
    if($LASTEXITCODE){throw 'Embedded diagnostic host build failed.'}
} finally {
    Pop-Location
    foreach($key in $original.Keys){[Environment]::SetEnvironmentVariable($key,$original[$key])}
}
Copy-Item -LiteralPath (Join-Path $root 'build/libmpv-2.dll') -Destination $stage
if($AddressSanitizer){
    $asanName='libclang_rt.asan_dynamic-x86_64.dll'
    $reference=Join-Path $tool ('llvm/llvm-mingw-20250826-ucrt-x86_64/bin/'+$asanName)
    $destination=Join-Path $stage $asanName
    Copy-Item -LiteralPath (Join-Path $toolsBin $asanName) -Destination $destination
    if((Get-FileHash -LiteralPath $destination).Hash -ine (Get-FileHash -LiteralPath $reference).Hash){throw 'AddressSanitizer runtime differs from the provisioned toolchain.'}
}
$baseline=Get-Content -Raw -LiteralPath $runtime.FullName|ConvertFrom-Json
foreach($entry in $baseline.files){
    if($entry.file -ceq 'mpv.exe'){continue}
    $item=Get-Phase0LocalItem (Join-Path (Join-Path $cold 'player-launcher-payload-first') $entry.file)
    $destination=Join-Path $stage $entry.file
    Copy-Item -LiteralPath $item.FullName -Destination $destination
    if((Get-FileHash -LiteralPath $destination).Hash -cne $entry.sha256){throw 'Embedded dependency differs from the locked codec build.'}
}
$files=@(Get-ChildItem -LiteralPath $stage -File | Sort-Object Name | ForEach-Object{[pscustomobject]@{file=$_.Name;bytes=$_.Length;sha256=(Get-FileHash -LiteralPath $_.FullName).Hash}})
$out=Join-Path $root 'stage-manifest.json'
Write-Phase0Json $out ([ordered]@{kind='embedded-mpv-d3d11';sourceArchiveSha256=$sourceSha;dependencyManifestSha256=$runtimeSha;sourceRevision='b0841e8c4d156b8403dc1876c4cbd9011eb583f3';
    shellRecipeSha256=(Get-FileHash -LiteralPath $shellRecipe).Hash;compilerSha256=(Get-FileHash -LiteralPath $compiler).Hash;hostSourceSha256=(Get-FileHash -LiteralPath $cpp).Hash;
    hostAddressSanitizer=$AddressSanitizer.IsPresent;hostCompileArguments=$cppArgs;configurationLog=(Join-Path $root 'configure.log');ninjaLog=(Join-Path $root 'build.log');files=$files})
[pscustomobject]@{HostPath=(Join-Path $stage 'embedded-probe.exe');StageManifest=$out;ManifestSha256=(Get-FileHash -LiteralPath $out).Hash}

