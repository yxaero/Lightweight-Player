#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$HostPath,
    [Parameter(Mandatory)][string]$StageManifest,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-fA-F]{64}$')][string]$ManifestSha256,
    [Parameter(Mandatory)][string]$FixtureDirectory,
    [Parameter(Mandatory)][ValidatePattern('^[0-9a-f]{8}:[0-9a-f]{8}$')][string]$AdapterLuid,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [ValidateSet('d3d11va','qsv-d3d11-m0')][string]$Interop,
    [ValidateSet('off','on')][string]$ShaderCacheMode,
    [string]$ShaderCacheDirectory,
    [ValidateSet('avc420-long','hevc420-long','avc422-long','avc422-intra','hevc422-long')]
    [string[]]$Samples=@('avc420-long','hevc420-long','avc422-long','avc422-intra','hevc422-long'),
    [ValidateSet('no','d3d11va','d3d11va-copy','qsv','qsv-copy')]
    [string[]]$Modes=@('no','d3d11va','d3d11va-copy','qsv','qsv-copy'),
    [ValidateSet('steady','pixels','close')][string[]]$Intents=@('steady','pixels','close')
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Phase0.Common.ps1')

function Get-StageModules($Paths, $Directory, $Digests) {
    $loaded=@{}
    $outside=@()
    foreach($path in $Paths){
        $name=[IO.Path]::GetFileName($path)
        if($Digests.ContainsKey($name) -and $path -ieq (Join-Path $Directory $name)){
            $loaded[$name]=$true
        }elseif($Digests.ContainsKey($name) -or !$path.StartsWith($env:WINDIR+'\',[StringComparison]::OrdinalIgnoreCase)){
            $outside+=$path
        }
    }
    [pscustomobject]@{count=$loaded.Count;outside=$outside}
}

$exe=Get-Phase0LocalItem $HostPath
$stage=$exe.Directory.FullName
$manifest=Get-Phase0LocalItem $StageManifest
if((Get-FileHash -LiteralPath $manifest.FullName).Hash -ine $ManifestSha256){throw 'Unexpected embedded build manifest.'}
$build=Get-Content -Raw -LiteralPath $manifest.FullName|ConvertFrom-Json
if($build.kind -cne 'embedded-mpv-d3d11' -or $exe.Name -ine 'embedded-probe.exe'){throw 'Wrong probe or manifest.'}
$fixtures=(Get-Phase0LocalItem $FixtureDirectory -Directory).FullName
$indexFile=Get-Phase0LocalItem (Join-Path $fixtures 'fixtures.json')
$index=Get-Content -Raw -LiteralPath $indexFile.FullName|ConvertFrom-Json
$fixtureSpec=Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../tools/testmedia/fixtures.json')
if($index.source -cne 'synthetic' -or $index.specificationSha256 -ine $fixtureSpec.Hash){throw 'Unexpected generated fixture specification.'}
$dir=New-Phase0Run $PrivateDirectory 'embedded-mpv'
if([bool]$ShaderCacheMode -ne [bool]$ShaderCacheDirectory){throw 'Specify both the shader cache mode and its private directory.'}
if($ShaderCacheMode){
    $cache=(Get-Phase0LocalItem $ShaderCacheDirectory -Directory).FullName
    $private=(Get-Phase0LocalItem $PrivateDirectory -Directory).FullName.TrimEnd('\')+'\'
    if(!$cache.StartsWith($private,[StringComparison]::OrdinalIgnoreCase)){throw 'Use a dedicated shader cache beneath the private output directory.'}
    $entries=@(Get-ChildItem -Force -LiteralPath $cache)
    if($entries.Count -gt 64 -or @($entries|Where-Object {$_.PSIsContainer -or ($_.Attributes -band [IO.FileAttributes]::ReparsePoint) -or $_.Name -notmatch '^[0-9a-f]{64}$'}).Count -or ($entries|Measure-Object Length -Sum).Sum -gt 16MB){
        throw 'The shader cache must be empty or contain only the bounded shader artifacts.'
    }
}
$asan=[object]::Equals($build.hostAddressSanitizer,$true)
if($PSVersionTable.PSEdition -eq 'Desktop'){
    $maxCase=2+($Samples|ForEach-Object Length|Measure-Object -Maximum).Maximum+
        ($Modes|ForEach-Object Length|Measure-Object -Maximum).Maximum+($Intents|ForEach-Object Length|Measure-Object -Maximum).Maximum
    $maxLeaf=[Math]::Max(36,$maxCase+'.json.run.json'.Length)
    if($asan){$maxLeaf=[Math]::Max($maxLeaf,('asan-'+'.4294967295').Length+$maxCase)}
    if($dir.Length+1+$maxLeaf -ge 260){
        # Probe this PowerShell/.NET installation, since long-path support varies by host.
        $pathCheck=Join-Path $dir ('x'*($maxLeaf-4)+'.tmp')
        $stream=$null
        try {
            $stream=[IO.FileStream]::new($pathCheck,[IO.FileMode]::CreateNew,[IO.FileAccess]::ReadWrite,[IO.FileShare]::ReadWrite,1,[IO.FileOptions]::DeleteOnClose)
            if(!(Get-ChildItem -LiteralPath $dir -Filter ([IO.Path]::GetFileName($pathCheck)))){throw 'PowerShell could not enumerate the test file.'}
        } catch {
            throw 'This Windows PowerShell session cannot address the generated receipt paths. Use a shorter private output directory.'
        } finally {if($stream){$stream.Dispose()}}
    }
}
$locked=@()
$digests=@{}
try {
    foreach($entry in $build.files){
        $name=$entry.file
        if($name -notmatch '^[\w+.-]+\.(dll|exe)$' -or $digests.ContainsKey($name)){throw 'Invalid or duplicate payload member.'}
        $item=Get-Phase0LocalItem (Join-Path $stage $name)
        $handle=$item.Open('Open','Read','Read')
        $locked+=$handle
        if((Get-FileHash -InputStream $handle).Hash -ine $entry.sha256){throw "Unexpected binary $name"}
        $digests[$name]=$entry.sha256
    }
    $allFiles=@(Get-ChildItem -File -LiteralPath $stage)
    if(!$digests.ContainsKey($exe.Name) -or !$digests.ContainsKey('libmpv-2.dll') -or $allFiles.Count -ne $digests.Count){throw 'Embedded stage membership differs.'}
    $rows=@(foreach($id in $Samples){
        $record=@($index.samples|Where-Object id -ceq $id)
        if($record.Count -ne 1 -or $record[0].source -cne 'synthetic' -or $record[0].file -cne ($id+'.mp4')){throw 'Generated fixture identity required.'}
        $file=Get-Phase0LocalItem (Join-Path $fixtures $record[0].file)
        $inputHandle=$file.Open('Open','Read','Read')
        try {
            $sourceHash=(Get-FileHash -InputStream $inputHandle).Hash
            if($sourceHash -ine $record[0].sha256){throw 'Generated fixture digest differs.'}
            foreach($mode in $Modes){foreach($intent in $Intents){
                $output=Join-Path $dir ($id+'-'+$mode+'-'+$intent+'.json')
                $argv=@($file.FullName,$AdapterLuid,$mode,$intent,$output)
                if($Interop){$argv+=@($Interop)}
                if($ShaderCacheMode){$argv+=@('--shader-cache',$ShaderCacheMode,$cache)}
                $info=[Diagnostics.ProcessStartInfo]::new()
                $info.FileName=$exe.FullName
                $info.WorkingDirectory=$stage
                $info.UseShellExecute=$false
                $info.CreateNoWindow=$true
                $info.Arguments=(@(foreach($arg in $argv){if($arg.Contains('"')){throw 'Invalid path.'};'"'+$arg+'"'}) -join ' ')
                $info.EnvironmentVariables['PATH']=$env:WINDIR+'\System32;'+$env:WINDIR
                $asanPrefix='asan-'+$id+'-'+$mode+'-'+$intent
                if($asan){
                    $info.WorkingDirectory=$dir
                    $info.EnvironmentVariables['ASAN_OPTIONS']='halt_on_error=1:exitcode=86:symbolize=0:log_path='+$asanPrefix
                }
                $started=[DateTime]::UtcNow
                $process=[Diagnostics.Process]::Start($info)
                try {
                    $null=$process.Handle
                    $pidObserved=$process.Id
                    $timedOut=!$process.WaitForExit(35000)
                    if($timedOut){
                        try { $process.Kill() } catch [InvalidOperationException] { if(!$process.HasExited){throw} }
                        if(!$process.WaitForExit(5000)){throw 'The timed-out diagnostic process did not close.'}
                    }
                    $code=$process.ExitCode
                } finally { $process.Dispose() }
                $report=$null;$hash=$null
                if(Test-Path -LiteralPath $output -PathType Leaf){
                    $report=Get-Content -Raw -LiteralPath $output|ConvertFrom-Json
                    $hash=(Get-FileHash -LiteralPath $output).Hash
                }
                $loaded=Get-StageModules $report.loadedModules $stage $digests
                $active=Get-StageModules $report.activeModules $stage $digests
                $outside=@($loaded.outside)+@($active.outside)
                $bound=$null -ne $report -and $report.source -ceq $file.FullName -and $report.expectedAdapterLuid -ceq $AdapterLuid -and $report.mode -ceq $mode -and $report.intent -ceq $intent
                $modulesBound=$loaded.count -eq $digests.Count -and $active.count -eq $digests.Count -and !$outside.Count
                $asanLogs=@(if($asan){Get-ChildItem -File -LiteralPath $dir -Filter ($asanPrefix+'.*')|ForEach-Object{[pscustomobject]@{file=$_.Name;bytes=$_.Length;sha256=(Get-FileHash -LiteralPath $_.FullName).Hash}}})
                $status=if($bound -and !$timedOut -and $code -eq 0 -and $report.status -ceq 'PASS' -and $report.windowReleased -eq $true -and $modulesBound -and !$asanLogs.Count){'PASS'}else{'FAIL'}
                $row=[ordered]@{sample=$id;sourcePath=$file.FullName;sourceSha256=$sourceHash;host=$exe.FullName;hostSha256=$digests[$exe.Name];librarySha256=$digests['libmpv-2.dll'];stageManifestSha256=$ManifestSha256;arguments=$argv;mode=$mode;intent=$intent;startedUtc=$started.ToString('o');pid=$pidObserved;exitCode=$code;timedOut=$timedOut;report=$output;reportSha256=$hash;bound=$bound;loadedStageCount=$loaded.count;activeStageCount=$active.count;externalModules=$outside;hostPlaybackStatus=$status}
                if($asan){$row.hostAddressSanitizer=$true;$row.sanitizerLogs=$asanLogs}
                if($ShaderCacheMode){$row.shaderCacheMode=$ShaderCacheMode;$row.shaderCacheDirectory=$cache}
                Write-Phase0Json ($output+'.run.json') $row
                [pscustomobject]$row
            }}
        } finally { $inputHandle.Dispose() }
    })
    Write-Phase0Json (Join-Path $dir 'matrix.json') ([ordered]@{scope='Generated inputs, public libmpv client and D3D11 render APIs. Host playback is evaluated separately from rendered fidelity, native transfers and power.';stageManifest=$manifest.FullName;stageManifestSha256=$ManifestSha256;machine=$env:COMPUTERNAME;adapterLuid=$AdapterLuid;rows=$rows})
    Join-Path $dir 'matrix.json'
} finally {foreach($handle in $locked){$handle.Dispose()}}

