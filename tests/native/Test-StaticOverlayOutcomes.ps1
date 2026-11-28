#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$ValidationJson,
    [Parameter(Mandatory)][string]$FixtureDirectory,
    [Parameter(Mandatory)][string]$BinDirectory,
    [string]$PrivateDirectory=[IO.Path]::GetTempPath()
)
$ErrorActionPreference='Stop'
$scripts=Join-Path $PSScriptRoot '../../scripts'
. (Join-Path $scripts 'Phase0.Common.ps1')
$validation=[IO.File]::ReadAllText((Get-Phase0LocalItem $ValidationJson).FullName) | ConvertFrom-Json
if ($validation.source -cne 'synthetic' -or $validation.expectedFrames -ne 16 -or $validation.status -cne 'PASS') {
    throw 'A passing generated sixteen-frame validation report is required.'
}
$baselinePath=(Get-Phase0LocalItem $validation.staticOverlayTrial.baseline).FullName
$baseline=[IO.File]::ReadAllText($baselinePath) | ConvertFrom-Json
$artifacts=New-Phase0Run $PrivateDirectory 'synthetic-overlay-outcomes'
$wrapper=Join-Path $scripts 'Compare-StaticOverlay.ps1'
$wrapperCopy=Join-Path $artifacts 'Compare-StaticOverlay.ps1'
[IO.File]::Copy((Resolve-Path $wrapper).Path,$wrapperCopy)
$wrapperHash=(Get-FileHash -LiteralPath $wrapper).Hash
if ((Get-FileHash -LiteralPath $wrapperCopy).Hash -cne $wrapperHash) { throw 'Wrapper copy differs from the production script.' }
# Load the same timing checks that Test-VplDecode defines in the calling scope.
$parseErrors=$null
$ast=[Management.Automation.Language.Parser]::ParseFile((Resolve-Path (Join-Path $scripts 'Test-VplDecode.ps1')).Path,[ref]$null,[ref]$parseErrors)
if ($parseErrors.Count) { throw 'Cannot read presentation validators.' }
foreach ($name in 'Assert-PresentationSubmission','Assert-MatchedSubmissionTiming') {
    $func=@($ast.EndBlock.Statements | Where-Object {$_ -is [Management.Automation.Language.FunctionDefinitionAst] -and $_.Name -ceq $name})
    if ($func.Count -ne 1) { throw "Missing validator $name." }
    . ([scriptblock]::Create($func[0].Extent.Text))
}
# Substitute only the executable launcher. The copied wrapper runs its unmodified
# condition loop, route validators and status handlers. No test windows are opened.
$launcher=@'
param([string[]]$ProbeArguments,[string]$BinarySha256,[string]$PrivateDirectory)
$command=$ProbeArguments[-1]
if ($command -notmatch '^overlay-(frame|visual)-(hidden|shown)(-check)?$') { throw 'Unexpected test probe command.' }
if ($command.EndsWith('-check')) { return (Join-Path $PSScriptRoot 'unavailable-capture.json') }
Join-Path $PSScriptRoot ($command+'.json')
'@
[IO.File]::WriteAllText((Join-Path $artifacts 'Invoke-NativeProbe.ps1'),$launcher,[Text.UTF8Encoding]::new($false))
Write-Phase0Json (Join-Path $artifacts 'unavailable-capture.json') @{result=@{renderStatus='SKIPPED';reason='No validation capture in this wrapper control.'}}
$cases=@(
    @{mode='frame-hidden';expected='PASS';reason=$null}
    @{mode='frame-shown';expected='FAIL';reason='acceptedPresents'}
    @{mode='visual-hidden';expected='BLOCKED';reason='Missing or malformed sceneCommits'}
    @{mode='visual-shown';expected='FAIL';reason='visualAttached'}
)
foreach ($case in $cases) {
    $original=$validation.staticOverlayTrial.conditions.($case.mode)
    if ($original.submissionStatus -cne 'PASS') { throw 'Positive source receipt did not pass.' }
    $actual=[IO.File]::ReadAllText((Get-Phase0LocalItem $original.ordinary).FullName) | ConvertFrom-Json
    $p=$actual.result.presentation
    switch ($case.mode) {
        'frame-shown' { $p.acceptedPresents=15 }
        'visual-hidden' { $p.overlay.PSObject.Properties.Remove('sceneCommits') }
        'visual-shown' { $p.overlay.visualAttached=$false }
    }
    Write-Phase0Json (Join-Path $artifacts ('overlay-'+$case.mode+'.json')) $actual
}
$runArgs=@{BinarySha256=$baseline.probeSha256;PrivateDirectory=$artifacts}
$trial=& $wrapperCopy -Eligible $true -RunArguments $runArgs -CommonArguments ($baseline.arguments[0..4]) -BaselinePath $baselinePath `
    -SourceSha256 $validation.sourceSha256 -Pts $baseline.result.timestamps90k -FixtureDirectory $FixtureDirectory -SampleId $validation.sampleId -BinDirectory $BinDirectory
$checks=@(foreach ($case in $cases) {
    $observed=$trial.conditions[$case.mode]
    if ($observed.submissionStatus -cne $case.expected -or ($case.reason -and $observed.reason -notmatch $case.reason)) {
        throw "Wrong wrapper outcome for $($case.mode): $($observed.submissionStatus) $($observed.reason)"
    }
    [ordered]@{mode=$case.mode;expected=$case.expected;observed=$observed.submissionStatus;reason=$observed.reason}
})
# This is the real source preflight. An absent probe binary additionally guarantees
# that failure of the preflight cannot result in any native presentation.
$badFrames=@{
    ClipPath=Join-Path $FixtureDirectory ($validation.sampleId+'.mp4')
    SampleId=$validation.sampleId; Codec=$validation.codec; PixelFormat=$validation.sourcePixelFormat
    ExpectedFrames=15; AdapterLuid=$validation.requestedLuid; Binary=Join-Path $artifacts 'no-native-binary.exe'
    BinarySha256=$baseline.probeSha256; BinDirectory=$BinDirectory; EnvironmentRecord=$baseline.environmentRecord
    FixtureManifest=Join-Path $FixtureDirectory 'fixtures.json'; PrivateDirectory=$artifacts; CompareStaticOverlay=$true
}
$preflightReason=$null
try { [void](& (Join-Path $scripts 'Test-VplDecode.ps1') @badFrames) } catch { $preflightReason=$_.Exception.Message }
if ($preflightReason -notmatch 'canonical generated 16-frame fixture') { throw "Unexpected source preflight outcome: $preflightReason" }
$report=Join-Path $artifacts 'outcomes.json'
Write-Phase0Json $report ([ordered]@{test='HW-004-OVERLAY-OUTCOME-ROUTING';status='PASS';source='altered generated-control receipts';
    checkerSha256=(Get-FileHash -LiteralPath $PSCommandPath).Hash; wrapperSha256=$wrapperHash; validationSha256=(Get-FileHash -LiteralPath $ValidationJson).Hash;
    wrapperCases=$checks;preflightReason=$preflightReason})
$report
