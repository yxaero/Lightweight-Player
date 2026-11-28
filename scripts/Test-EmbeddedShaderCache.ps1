#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$HostPath,
    [Parameter(Mandatory)][string]$StageManifest,
    [Parameter(Mandatory)][string]$HostBuildManifest,
    [Parameter(Mandatory)][ValidatePattern('^[a-fA-F0-9]{64}$')][string]$ManifestSha256,
    [Parameter(Mandatory)][ValidateSet('Debug','Release')][string]$Configuration,
    [Parameter(Mandatory)][string]$FixtureDirectory,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-f]{8}:[0-9a-f]{8}$')][string]$AdapterLuid,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Phase0.Common.ps1')

function Get-CacheInventory([string]$Directory) {
    $root=Get-Phase0LocalItem $Directory -Directory
    $dirs=[Collections.Generic.Queue[IO.DirectoryInfo]]::new()
    $dirs.Enqueue($root)
    $count=0
    [long]$bytes=0
    $records=@(while($dirs.Count){
        $dir=$dirs.Dequeue()
        foreach($entry in $dir.EnumerateFileSystemInfos()){
            $count++
            if($count -gt 128 -or $entry.Attributes -band [IO.FileAttributes]::ReparsePoint){
                throw 'Shader cache exceeds its entry bound or contains a link.'
            }
            if($entry -is [IO.DirectoryInfo]){$dirs.Enqueue($entry); continue}
            $bytes+=$entry.Length
            if($bytes -gt 8MB){throw 'Shader cache exceeds 8 MiB.'}
            [pscustomobject]@{name=$entry.FullName.Substring($root.FullName.Length+1).Replace('\','/');
                bytes=$entry.Length;sha256=(Get-FileHash -LiteralPath $entry.FullName).Hash}
        }
    })
    @($records|Sort-Object name)
}

$stage=Get-Phase0LocalItem $StageManifest
if((Get-FileHash -LiteralPath $stage.FullName).Hash -ine $ManifestSha256){throw 'Unexpected stage digest.'}
$build=[IO.File]::ReadAllText($stage.FullName)|ConvertFrom-Json
$baseFile=Get-Phase0LocalItem $HostBuildManifest
if((Get-FileHash -LiteralPath $baseFile.FullName).Hash -ine $build.hostManifestSha256){throw 'Base build does not match stage.'}
$base=[IO.File]::ReadAllText($baseFile.FullName)|ConvertFrom-Json
if([object]::Equals($base.hostAddressSanitizer,$true) -ne ($Configuration -ceq 'Debug') -or
   $base.hostSourceSha256 -cne $build.hostSourceSha256 -or $base.compilerSha256 -notmatch '^[a-fA-F0-9]{64}$'){
    throw 'Build configuration or compiler identity differs.'
}
$fixtureRoot=Get-Phase0LocalItem $FixtureDirectory -Directory
$index=Get-Content -Raw -LiteralPath (Get-Phase0LocalItem (Join-Path $fixtureRoot.FullName 'fixtures.json')).FullName|ConvertFrom-Json
$expectedSpec=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../tools/testmedia/fixtures.json')).Hash
$sample=@($index.samples|Where-Object id -ceq 'avc422-long')
if($index.source -cne 'synthetic' -or $index.specificationSha256 -ine $expectedSpec -or $sample.Count -ne 1 -or
   $sample[0].source -cne 'synthetic' -or $sample[0].file -cne 'avc422-long.mp4'){throw 'Expected the canonical generated shader-cache fixture.'}
$fixture=Get-Phase0LocalItem (Join-Path $fixtureRoot.FullName $sample[0].file)
$root=New-Phase0Run $PrivateDirectory 'sc'
$sourceHash=(Get-FileHash -LiteralPath $fixture.FullName).Hash
if($sourceHash -ine $sample[0].sha256){throw 'Generated shader-cache fixture digest differs.'}
$gpu=@(Get-CimInstance Win32_VideoController | Where-Object PNPDeviceID -like 'PCI\VEN_8086*' |
    Select-Object Name,DriverVersion,PNPDeviceID)
if($gpu.Count -ne 1){throw 'A unique Intel PCI adapter is required for the shader-cache comparison.'}
$driver=Join-Path $PSScriptRoot 'Test-EmbeddedMpvD3D11.ps1'
$plan=@('seed','off','empty','warm','empty','warm','off','warm','off','empty')
$schedule=[ordered]@{test='SC-01/04';configuration=$Configuration;arms=$plan;sample='avc422-long';
    mode='qsv';interop='qsv-d3d11-m0';intent='steady';adapterLuid=$AdapterLuid;driver=$gpu[0];
    bound=@{processes=10;processTimeoutSeconds=35;killWaitSeconds=5;cacheBytesPerDirectory=8MB;cacheEntriesPerDirectory=128};
    stageManifest=$stage.FullName;stageManifestSha256=$ManifestSha256;host=$HostPath;sourceSha256=$sourceHash;
    hostBuildManifest=$baseFile.FullName;hostBuildManifestSha256=$build.hostManifestSha256;compilerSha256=$base.compilerSha256;
    hostSourceSha256=$base.hostSourceSha256;libraryManifestSha256=$build.libraryManifestSha256;
    seededCacheScope='Application-managed cache only; OS and driver caches uncontrolled';driverSha256=(Get-FileHash -LiteralPath $driver).Hash}
Write-Phase0Json (Join-Path $root 'schedule.json') $schedule
$rows=[Collections.Generic.List[object]]::new()
$seed=$null
for($i=0;$i -lt $plan.Count;$i++){
    $arm=$plan[$i]
    $case=Join-Path $root ('{0:d2}-{1}' -f $i,$arm)
    $cache=Join-Path $case 'cache'
    [void][IO.Directory]::CreateDirectory($cache)
    if($arm -ceq 'warm'){
        if(!$seed.after.Count){
            $rows.Add([pscustomobject]@{ordinal=$i;arm=$arm;status='BLOCKED';reason='Seed produced no cache files'})
            continue
        }
        foreach($item in $seed.after){
            $source=Get-Phase0LocalItem (Join-Path $seed.cache $item.name)
            if((Get-FileHash -LiteralPath $source.FullName).Hash -cne $item.sha256){throw 'Sealed seed changed.'}
            $copy=Join-Path $cache $item.name
            [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($copy))
            [IO.File]::Copy($source.FullName,$copy,$false)
        }
    }
    $before=@(Get-CacheInventory $cache)
    if($arm -ceq 'warm'){
        if((ConvertTo-Json -InputObject $before -Compress) -cne (ConvertTo-Json -InputObject $seed.after -Compress)){
            throw 'Warm cache differs before launch.'
        }
    }elseif($before.Count){throw 'Expected a new empty cache directory.'}
    $cacheMode=if($arm -ceq 'off'){'off'}else{'on'}
    $record=& $driver -HostPath $HostPath -StageManifest $StageManifest -ManifestSha256 $ManifestSha256 -FixtureDirectory $FixtureDirectory -AdapterLuid $AdapterLuid -PrivateDirectory $case -Interop qsv-d3d11-m0 -Samples avc422-long -Modes qsv -Intents steady -ShaderCacheMode $cacheMode -ShaderCacheDirectory $cache
    $matrix=Get-Phase0LocalItem $record
    $raw=[IO.File]::ReadAllText($matrix.FullName)|ConvertFrom-Json
    if($raw.rows.Count -ne 1){throw 'Expected one new embedded process.'}
    $inv=$raw.rows[0]
    $after=@(Get-CacheInventory $cache)
    $row=[ordered]@{ordinal=$i;round=$(if($i){1+[int][Math]::Floor(($i-1)/3)}else{0});arm=$arm;cacheMode=$cacheMode;
        cache=$cache;before=$before;after=$after;pid=$inv.pid;matrix=$matrix.FullName;matrixSha256=(Get-FileHash -LiteralPath $matrix.FullName).Hash;
        external=$inv.report+'.run.json';externalSha256=(Get-FileHash -LiteralPath ($inv.report+'.run.json')).Hash;
        report=$inv.report;reportSha256=$inv.reportSha256;status=$inv.hostPlaybackStatus}
    Write-Phase0Json (Join-Path $case 'case.json') $row
    $rows.Add([pscustomobject]$row)
    if($i -eq 0){$seed=[pscustomobject]$row}
}
$output=Join-Path $root 'experiment.json'
Write-Phase0Json $output ([ordered]@{scheduleSha256=(Get-FileHash -LiteralPath (Join-Path $root 'schedule.json')).Hash;
    runnerSha256=(Get-FileHash -LiteralPath $PSCommandPath).Hash;cases=$rows.ToArray()})
$output
