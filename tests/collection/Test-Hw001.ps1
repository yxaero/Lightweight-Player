#requires -Version 5.1
param([Parameter(Mandatory)][string]$BinDirectory)
$ErrorActionPreference='Stop'
$repo=(Get-Item -LiteralPath (Join-Path $PSScriptRoot '../..')).FullName
$temp=[IO.Directory]::CreateDirectory((Join-Path ([IO.Path]::GetTempPath()) ('hw001-control-'+[guid]::NewGuid().ToString('N')))).FullName
$collect=Join-Path $repo 'scripts/Collect-Hw001.ps1'
$validate=Join-Path $repo 'tools/testmedia/Test-Phase0Fixtures.ps1'
function Expect-Error([scriptblock]$Command,[string]$Pattern) {
    $message=''
    try { & $Command | Out-Null } catch { $message=$_.Exception.Message }
    if ($message -notmatch $Pattern) { throw "Expected $Pattern. Observed $message" }
}
try {
    $dir=& (Join-Path $repo 'tools/testmedia/New-Phase0Fixtures.ps1') -BinDirectory $BinDirectory -PrivateDirectory $temp
    $verified=& $validate -FixtureDirectory $dir -BinDirectory $BinDirectory
    $results=[IO.File]::ReadAllText($verified)|ConvertFrom-Json
    if ($results.samples.Count -ne 5 -or @($results.samples | Where-Object { $_.validatedFrames -ne 16 -or $_.status -ne 'PASS' }).Count) { throw 'Fixture suite incomplete.' }
    'PASS HW-001-FIXTURES 5 files, 80 frame indices, checksums, GOPs, hashes and stream fields'
    $clip=Join-Path $dir 'avc422-long.mp4'
    $before=(Get-FileHash -LiteralPath $clip).Hash
    $fp=Join-Path $BinDirectory 'ffprobe.exe'
    $manifest=& (Join-Path $repo 'scripts/Collect-Hw000.ps1') -ClipPath $clip -PrivateDirectory $temp -FfprobePath $fp -FfprobeSha256 (Get-FileHash -LiteralPath $fp).Hash -Synthetic
    $original=(Get-FileHash -LiteralPath $manifest).Hash
    $os=Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion'
    try {
        $drivers=@(Get-CimInstance Win32_VideoController -ErrorAction Stop | ForEach-Object DriverVersion | Sort-Object)
    } catch {
        $key='HKLM:\SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}'
        $drivers=@(Get-ChildItem -LiteralPath $key -ErrorAction SilentlyContinue | Where-Object PSChildName -match '^\d{4}$' |
            ForEach-Object { (Get-ItemProperty -LiteralPath $_.PSPath).DriverVersion } | Sort-Object)
    }
    $argsForRun=@{ManifestPath=$manifest; MachineAlias='synthetic-runner'; BinDirectory=$BinDirectory; PrivateDirectory=$temp}
    $path=& $collect @argsForRun
    $r=[IO.File]::ReadAllText($path)|ConvertFrom-Json
    if ($r.machine.osBuild -ne ($os.CurrentBuild+'.'+$os.UBR) -or $r.inventory.manifestSha256 -ne $original -or
        $r.inventory.samples[0].sha256 -ne $before -or $r.inventory.samples[0].source -ne 'synthetic' -or
        $r.inventory.samples[0].codec -ne 'h264' -or $r.inventory.samples[0].id -ne 'sample-001' -or
        $r.inventory.classificationStatus -ne 'NOT_TESTED' -or $r.tools.ffprobeSha256 -ne (Get-FileHash -LiteralPath $fp).Hash -or
        $r.tools.ffmpegSha256 -ne (Get-FileHash -LiteralPath (Join-Path $BinDirectory 'ffmpeg.exe')).Hash -or
        $r.build.sha256.'Collect-Hw001.ps1' -ne (Get-FileHash -LiteralPath $collect).Hash -or
        ($drivers -join '/') -ne (@($r.machine.adapters | ForEach-Object DriverVersion | Sort-Object) -join '/')) { throw 'Provenance differed from independent observations.' }
    'PASS HW-001-PROVENANCE manifest, source, script, tool, OS and driver identities'
    $first=(Get-FileHash -LiteralPath $path).Hash
    $again=& $collect @argsForRun
    if ($again -eq $path -or (Get-FileHash -LiteralPath $path).Hash -ne $first -or (Get-FileHash -LiteralPath $clip).Hash -ne $before -or
        (Get-FileHash -LiteralPath $manifest).Hash -ne $original -or $r.machine.adapterLuid -or !$r.machine.reason -or $r.decodeStatus -ne 'NOT_TESTED') { throw 'Repeat run, integrity or optional-field status failed.' }
    $count=@(Get-ChildItem -LiteralPath $temp -Directory -Filter 'hw001-*').Count
    $argsForRun.ManifestPath=Join-Path $temp 'absent.json'
    Expect-Error { & $collect @argsForRun } 'absent.json'
    $argsForRun.ManifestPath=Join-Path $temp 'malformed.json'
    [IO.File]::WriteAllText($argsForRun.ManifestPath,'{}')
    Expect-Error { & $collect @argsForRun } 'manifest'
    if (@(Get-ChildItem -LiteralPath $temp -Directory -Filter 'hw001-*').Count -ne $count) { throw 'Invalid input generated a provenance record.' }
    $fixtureSpec=Join-Path $dir 'fixtures.json'
    $originalSpec=[IO.File]::ReadAllText($fixtureSpec)
    $wrongSpec=$originalSpec | ConvertFrom-Json
    $wrongSpec.samples[0].gop='intra'
    [IO.File]::WriteAllText($fixtureSpec,($wrongSpec | ConvertTo-Json -Depth 10))
    Expect-Error { & $validate -BinDirectory $BinDirectory -FixtureDirectory $dir } 'metadata mismatch'
    [IO.File]::WriteAllText($fixtureSpec,$originalSpec)
    [IO.File]::Copy((Join-Path $dir 'avc420-long.mp4'),$clip,$true)
    Expect-Error { & $validate -BinDirectory $BinDirectory -FixtureDirectory $dir } 'digest mismatch'
    'PASS HW-001-INTEGRITY repeat, missing and malformed manifests, unavailable fields, altered fixture'
} finally {
    $absolute=[IO.Path]::GetFullPath($temp)
    if ([IO.Path]::GetDirectoryName($absolute) -ne [IO.Path]::GetTempPath().TrimEnd('\') -or
        [IO.Path]::GetFileName($absolute) -notmatch '^hw001-control-[a-f0-9]{32}$') { throw 'Unexpected test scratch location.' }
    Remove-Item -LiteralPath $absolute -Recurse -Force
}
