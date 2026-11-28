#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$HostReceipt,
    [Parameter(Mandatory)][ValidateSet('avc422-long','avc422-intra','hevc422-long','avc420-long','hevc420-long')][string]$SampleId,
    [Parameter(Mandatory)][string]$FixtureDirectory,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$ExpectedLuid,
    [Parameter(Mandatory)][string]$HostExecutable,
    [Parameter(Mandatory)][string]$RuntimeLibrary,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [string]$RunReceipt,
    [string]$StageManifest,
    [switch]$MutationControls
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Phase0.Common.ps1')
. (Join-Path $PSScriptRoot 'StockSdrReference.ps1')
. (Join-Path $PSScriptRoot 'EmbeddedMpvEvidence.ps1')

$run=New-Phase0Run $PrivateDirectory 'embedded-mpv-review'
$sourceRoot=Get-Phase0LocalItem $FixtureDirectory -Directory
$manifestFile=Get-Phase0LocalItem (Join-Path $sourceRoot.FullName 'fixtures.json')
$receiptFile=Get-Phase0LocalItem $HostReceipt
$exe=Get-Phase0LocalItem $HostExecutable
$dll=Get-Phase0LocalItem $RuntimeLibrary
if ($receiptFile.Length -gt 8MB -or $manifestFile.Length -gt 128KB) { throw 'Oversized host or source manifest.' }
$guards=[Collections.Generic.List[IO.Stream]]::new()
$tools=@{}
try {
    foreach ($f in $receiptFile,$manifestFile,$exe,$dll) { $guards.Add($f.OpenRead()) }
    $manifest=[IO.File]::ReadAllText($manifestFile.FullName)|ConvertFrom-Json
    $record=[IO.File]::ReadAllText($receiptFile.FullName)|ConvertFrom-Json
    $spec=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../tools/testmedia/fixtures.json')).Hash
    $choices=@($manifest.samples | Where-Object id -ceq $SampleId)
    if ($manifest.source -cne 'synthetic' -or $manifest.specificationSha256 -ine $spec -or
        $choices.Count -ne 1 -or $choices[0].file -cne ($SampleId+'.mp4')) { throw 'Unbound generated fixture.' }
    $sample=$choices[0]
    $clip=Get-Phase0LocalItem (Join-Path $sourceRoot.FullName $sample.file)
    $guards.Add($clip.OpenRead())
    $tools=Open-Phase0Tools $BinDirectory
    $ref=Read-StockSdrReference $clip $sample $tools $run
    $score=Measure-EmbeddedMpvEvidence $record $ref $ExpectedLuid $sample.codec
    $opened=@(foreach($e in $record.log){
        if($e -is [array] -and $e.Count -eq 2 -and $e[0] -ceq 'cplayer' -and $e[1] -cmatch '^Opening done: (.+?)\s*$'){$Matches[1]}
    })
    $sourceBound=$opened.Count -eq 1 -and $opened[0] -ieq $clip.FullName -and
        (!$record.sourcePath -or $record.sourcePath -ieq $clip.FullName) -and
        (!$record.source -or $record.source -ieq $clip.FullName)
    $modulePaths=@(foreach($image in $record.loadedModules){if($image -is [string]){$image}else{$image.path}})
    $libraryBound=$modulePaths -icontains $dll.FullName
    $hostBound=$modulePaths -icontains $exe.FullName
    $apiKnown=(Test-EmbeddedInteger $record.apiVersion) -and $record.apiVersion -gt 0
    $invocationHash=$null; $stageHash=$null; $stageModules=$null; $processExit=$null
    if ($RunReceipt -or $StageManifest) {
        if (!$RunReceipt -or !$StageManifest) {throw 'Specify both the external process receipt and stage manifest.'}
        $external=Get-Phase0LocalItem $RunReceipt
        $stageFile=Get-Phase0LocalItem $StageManifest
        foreach ($item in $external,$stageFile) {
            if ($item.Length -gt 512KB) {throw 'Oversized binding document.'}
            $guards.Add($item.OpenRead())
        }
        $invocationHash=(Get-FileHash $external.FullName).Hash
        $stageHash=(Get-FileHash $stageFile.FullName).Hash
        $inv=[IO.File]::ReadAllText($external.FullName)|ConvertFrom-Json
        $stage=[IO.File]::ReadAllText($stageFile.FullName)|ConvertFrom-Json
        $expectedArgs=@($clip.FullName,$ExpectedLuid,$record.mode,$record.intent,$receiptFile.FullName)
        if ($record.options.'gpu-hwdec-interop' -cin 'd3d11va','qsv-d3d11-m0') {
            $expectedArgs+=@($record.options.'gpu-hwdec-interop')
        }
        if ($record.cacheExperiment -or $inv.shaderCacheMode) {
            if ($inv.shaderCacheMode -cnotin 'off','on' -or $record.cacheExperiment.mode -cne $inv.shaderCacheMode -or
                ![IO.Path]::IsPathRooted($inv.shaderCacheDirectory) -or
                !(Test-EmbeddedInteger $record.optionResults.'gpu-shader-cache') -or $record.optionResults.'gpu-shader-cache' -ne 0 -or
                !(Test-EmbeddedInteger $record.optionResults.'gpu-shader-cache-dir') -or $record.optionResults.'gpu-shader-cache-dir' -ne 0 -or
                $record.cacheExperiment.directory -ine $inv.shaderCacheDirectory -or
                $record.options.'gpu-shader-cache-dir' -ine $inv.shaderCacheDirectory -or
                $record.options.'gpu-shader-cache' -cne @{'off'='no';'on'='yes'}[$inv.shaderCacheMode]) { throw 'Shader cache selection differs.' }
            $expectedArgs+=@('--shader-cache',$inv.shaderCacheMode,$inv.shaderCacheDirectory)
        }
        if ($inv.sample -cne $SampleId -or $inv.mode -cne $record.mode -or $inv.intent -cne $record.intent -or
            $inv.report -ine $receiptFile.FullName -or $inv.reportSha256 -ine (Get-FileHash $receiptFile.FullName).Hash -or
            $inv.sourcePath -ine $clip.FullName -or $inv.sourceSha256 -ine $sample.sha256 -or
            $inv.stageManifestSha256 -ine $stageHash -or $inv.host -ine $exe.FullName -or
            $inv.hostSha256 -ine (Get-FileHash $exe.FullName).Hash -or $inv.librarySha256 -ine (Get-FileHash $dll.FullName).Hash -or
            !(Test-EmbeddedInteger $inv.pid) -or $inv.pid -lt 1 -or $inv.arguments.Count -ne $expectedArgs.Count) {
            throw 'External input, process, runtime or receipt identity differs.'
        }
        for ($i=0;$i -lt $expectedArgs.Count;$i++) {
            if ($inv.arguments[$i] -ine $expectedArgs[$i]) {throw 'Process command differs from the observed case.'}
        }
        $seen=[Collections.Generic.HashSet[string]]::new([StringComparer]::OrdinalIgnoreCase)
        foreach ($f in $stage.files) {
            if ($f.file -cne [IO.Path]::GetFileName($f.file) -or !$seen.Add($f.file)) {throw 'Invalid stage member.'}
            $item=Get-Phase0LocalItem (Join-Path $exe.DirectoryName $f.file)
            if ($modulePaths -inotcontains $item.FullName -or $item.Length -ne $f.bytes -or
                (Get-FileHash $item.FullName).Hash -ine $f.sha256) {throw 'Loaded stage module identity differs.'}
        }
        $stageModules=$seen.Count
        if ($record.PSObject.Properties['activeModules'] -and
            ($record.status -ceq 'PASS' -or $record.activeModules.Count -gt 0)) {
            if (!(Test-EmbeddedInteger $record.activeModulesAtPresent) -or $record.activeModulesAtPresent -lt 1 -or
                $record.activeModulesAtPresent -gt $record.presented.Count) {throw 'Invalid active module observation boundary.'}
            foreach($f in $stage.files) {
                if($record.activeModules -inotcontains (Join-Path $exe.DirectoryName $f.file)) {throw 'Stage module missing during active presentation.'}
            }
        }
        if ($record.PSObject.Properties['windowReleased'] -and ![object]::Equals($record.windowReleased,$true)) {
            throw 'Original host window did not close.'
        }
        if (!$seen.Contains($exe.Name) -or !$seen.Contains($dll.Name) -or $stageModules -ne $inv.loadedStageCount -or
            @($inv.externalModules).Count -ne 0 -or ![object]::Equals($inv.bound,$true)) {throw 'Incomplete stage module coverage.'}
        $processExit=if ([object]::Equals($inv.timedOut,$false) -and (Test-EmbeddedInteger $inv.exitCode) -and
            $inv.exitCode -eq 0) {'PASS'} else {'FAIL'}
    }
    $binding=if ($sourceBound -and $libraryBound -and $hostBound -and $apiKnown) {'PASS'} else {'BLOCKED'}
    $bridgeRequested=$record.options.'gpu-hwdec-interop' -ceq 'qsv-d3d11-m0'
    $verdict=if (($bridgeRequested -and $score.nativeResourceLineage -ceq 'FAIL') -or
        $processExit -ceq 'FAIL' -or $record.status -ceq 'FAIL' -or $score.evidenceErrors.Count -or
        'FAIL' -cin @($score.renderAndPresent,$score.sourceFrameCoverage,$score.endAndTeardown,$score.decoderSelection,$score.renderedSdrSamples,$score.presentedFramePts)) {'FAIL'}
        elseif ($binding -cne 'PASS' -or $score.renderAndPresent -cne 'PASS' -or $score.decoderSelection -cne 'PASS' -or
            ($bridgeRequested -and $score.nativeResourceLineage -cne 'PASS') -or
            ($record.mode -cne 'no' -and !$score.strictHardwareRequested) -or
            $record.status -cne 'PASS' -or $score.endAndTeardown -cne 'PASS' -or
            ($record.intent -ceq 'pixels' -and ($score.renderedSdrSamples -cne 'PASS' -or $score.presentedFramePts -cne 'PASS'))) {'BLOCKED'}
        else {'PASS'}
    $controls=$null
    if ($MutationControls) {
        $controls=& (Join-Path $PSScriptRoot '../tests/native/Test-EmbeddedMpvControls.ps1') -Reference $ref -ActualRecord $record -Codec $sample.codec
    }
    $output=Join-Path $run 'verification.json'
    Write-Phase0Json $output ([ordered]@{
        test='EMB-01/02 rendered frame/route evidence'; status=$verdict; scope='Host submission, observed decoder and separate generated pixel/PTS checks'
        sample=$SampleId; sourceSha256=$sample.sha256; fixtureManifestSha256=(Get-FileHash $manifestFile.FullName).Hash
        hostReceipt=$receiptFile.FullName; receiptSha256=(Get-FileHash $receiptFile.FullName).Hash
        hostSha256=(Get-FileHash $exe.FullName).Hash; librarySha256=(Get-FileHash $dll.FullName).Hash
        binding=$binding; sourceBound=$sourceBound; libraryBound=$libraryBound; hostBound=$hostBound; apiKnown=$apiKnown
        externalProcessReceiptSha256=$invocationHash; stageManifestSha256=$stageHash; verifiedLoadedStageModules=$stageModules; processExit=$processExit
        hostStatus=$record.status; hostEndReason=$record.endReason; hostEndError=$record.endError; score=$score
        mutationControls=$controls; compareSha256=(Get-FileHash $PSCommandPath).Hash
        classifierSha256=(Get-FileHash (Join-Path $PSScriptRoot 'EmbeddedMpvEvidence.ps1')).Hash
        referenceSha256=(Get-FileHash (Join-Path $PSScriptRoot 'StockSdrReference.ps1')).Hash
    })
    $output
} finally {
    foreach ($h in $tools.Values) {$h.Dispose()}
    foreach ($h in $guards) {$h.Dispose()}
}
