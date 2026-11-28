#requires -Version 5.1
param([Parameter(Mandatory)][string]$PrivateDirectory)
$ErrorActionPreference = 'Stop'
$scripts = Join-Path $PSScriptRoot '../../scripts'
. (Join-Path $scripts 'Phase0.Common.ps1')
$wrapper = Get-Phase0LocalItem (Join-Path $scripts 'Test-VplDecode.ps1')
$wrapperHash = (Get-FileHash -LiteralPath $wrapper.FullName).Hash
$root = New-Phase0Run $PrivateDirectory 'synthetic-vrr-controls'

# Load the real receipt checks without running the wrapper's native presentation entry point.
$tokens = $null
$errors = $null
$ast = [Management.Automation.Language.Parser]::ParseFile($wrapper.FullName, [ref]$tokens, [ref]$errors)
if ($errors.Count) { throw 'The checked-in wrapper failed PowerShell parsing.' }
foreach ($name in 'Assert-PresentationSubmission','Assert-MatchedSubmissionTiming') {
    $definition = @($ast.EndBlock.Statements | Where-Object {
        $_ -is [Management.Automation.Language.FunctionDefinitionAst] -and $_.Name -ceq $name
    })
    if ($definition.Count -ne 1) { throw "Expected a single definition of $name in the checked-in wrapper." }
    . ([ScriptBlock]::Create($definition[0].Extent.Text))
}

# Nonuniform PTS include a negative stream start. Actual submit timestamps use the QPC time basis.
$validReceipt = @'
{
  "exitCode": 0,
  "result": {
    "status": "PASS",
    "renderStatus": "PASS",
    "timestamps90k": [-900, 600, 3600],
    "presentation": {
      "policy": "allow-tearing",
      "swapEffect": "FLIP_DISCARD",
      "windowed": true,
      "tearingFeatureSupported": true,
      "presentFlags": 512,
      "syncInterval": 0,
      "swapChainFlags": 2048,
      "acceptedPresents": 3,
      "blits": 3,
      "lastPresentHresult": "0x00000000",
      "occludedPresents": 0,
      "outputDevice": "generated-panel-a",
      "outputLuid": "00000000:00000001",
      "submitQpcTicks": [100000,116667,150000],
      "qpcFrequency": 1000000,
      "outputFormat": "B8G8R8A8_UNORM",
      "inputColor": "YCBCR_STUDIO_G22_LEFT_P709",
      "outputColor": "RGB_FULL_G22_NONE_P709",
      "size": [384,64],
      "sourceRect": [0,0,384,64],
      "destinationRect": [0,0,384,64],
      "processorInputFormat": 108,
      "displayMode": {"width":2560, "height":1600, "nominalHz":120}
    }
  }
}
'@

$cases = @(
    @{name='matched plausible receipts'; submission=$true; comparison=$true; change={}}
    @{name='matched 64-bit number'; submission=$true; comparison=$true; change={$candidate.exitCode=[long]0; $candidatePresentation.size[0]=[long]384}}
    @{name='synchronized alternate clock origin'; submission=$true; comparison=$true; change={$baselinePresentation.submitQpcTicks=@(1200,2300,6000)}}
    @{name='matched alternate flip effect'; submission=$true; comparison=$true; change={$baselinePresentation.swapEffect='FLIP_SEQUENTIAL'; $candidatePresentation.swapEffect='FLIP_SEQUENTIAL'}}
    @{name='wrong native exit'; submission=$false; comparison=$false; change={$candidate.exitCode=2}}
    @{name='wrong policy'; submission=$false; comparison=$false; change={$candidatePresentation.policy='synchronized'}}
    @{name='wrong swap effect'; submission=$false; comparison=$false; change={$candidatePresentation.swapEffect='DISCARD'}}
    @{name='wrong interval'; submission=$false; comparison=$false; change={$candidatePresentation.syncInterval=1}}
    @{name='wrong present flag'; submission=$false; comparison=$false; change={$candidatePresentation.presentFlags=0}}
    @{name='missing flag'; submission=$false; comparison=$false; change={$candidatePresentation.PSObject.Properties.Remove('presentFlags')}}
    @{name='ineligible negotiated flags'; submission=$false; comparison=$false; change={$candidatePresentation.swapChainFlags=0}}
    @{name='string flag'; submission=$false; comparison=$false; change={$candidatePresentation.presentFlags='512'}}
    @{name='absent driver support'; submission=$false; comparison=$false; change={$candidatePresentation.tearingFeatureSupported=$false}}
    @{name='malformed windowed'; submission=$false; comparison=$false; change={$candidatePresentation.windowed='True'}}
    @{name='null tuple'; submission=$false; comparison=$false; change={$candidate.result.presentation=$null}}
    @{name='array policy'; submission=$false; comparison=$false; change={$candidatePresentation.policy=@('allow-tearing')}}
    @{name='array result status'; submission=$false; comparison=$false; change={$candidate.result.status=@('PASS')}}
    @{name='partial present count'; submission=$false; comparison=$false; change={$candidatePresentation.acceptedPresents=2}}
    @{name='partial blits'; submission=$false; comparison=$false; change={$candidatePresentation.blits=2}}
    @{name='string blits'; submission=$false; comparison=$false; change={$candidatePresentation.blits='3'}}
    @{name='occlusion'; submission=$false; comparison=$false; change={$candidatePresentation.occludedPresents=1}}
    @{name='absent occlusion evidence'; submission=$false; comparison=$false; change={$candidatePresentation.PSObject.Properties.Remove('occludedPresents')}}
    @{name='nonzero presentation code'; submission=$false; comparison=$false; change={$candidatePresentation.lastPresentHresult='0x087A0001'}}
    @{name='missing presentation code'; submission=$false; comparison=$false; change={$candidatePresentation.lastPresentHresult=$null}}
    @{name='empty output device'; submission=$false; comparison=$false; change={$candidatePresentation.outputDevice=' '}}
    @{name='missing output device'; submission=$false; comparison=$false; change={$candidatePresentation.PSObject.Properties.Remove('outputDevice')}}
    @{name='unknown output adapter'; submission=$false; comparison=$false; change={$candidatePresentation.outputLuid='Unknown'}}
    @{name='no qpc frequency'; submission=$false; comparison=$false; change={$candidatePresentation.qpcFrequency=$null}}
    @{name='zero qpc frequency'; submission=$false; comparison=$false; change={$candidatePresentation.qpcFrequency=0}}
    @{name='invalid qpc frequency'; submission=$false; comparison=$false; change={$candidatePresentation.qpcFrequency='1000000'}}
    @{name='missing qpc array'; submission=$false; comparison=$false; change={$candidatePresentation.submitQpcTicks=$null}}
    @{name='truncated qpc array'; submission=$false; comparison=$false; change={$candidatePresentation.submitQpcTicks=@(100000,116667)}}
    @{name='repeated qpc'; submission=$false; comparison=$false; change={$candidatePresentation.submitQpcTicks[2]=$candidatePresentation.submitQpcTicks[1]}}
    @{name='reversed qpc'; submission=$false; comparison=$false; change={$candidatePresentation.submitQpcTicks[1]=2}}
    @{name='string qpc'; submission=$false; comparison=$false; change={$candidatePresentation.submitQpcTicks[1]='116667'}}
    @{name='double qpc'; submission=$false; comparison=$false; change={$candidatePresentation.submitQpcTicks[1]=[double]116667}}
    @{name='missing pts'; submission=$false; comparison=$false; change={$candidate.result.PSObject.Properties.Remove('timestamps90k')}}
    @{name='incomplete timestamps'; submission=$false; comparison=$false; change={$candidate.result.timestamps90k=@(-900,3600)}}
    @{name='string timestamps'; submission=$false; comparison=$false; change={$candidate.result.timestamps90k[1]='600'}}
    @{name='same endpoints different middle pts'; submission=$false; comparison=$false; change={$candidate.result.timestamps90k[1]=750}}
    @{name='shared reversed pts'; submission=$false; comparison=$false; change={$baseline.result.timestamps90k[1]=-1600; $candidate.result.timestamps90k[1]=-1600; $sourcePts[1]=-1600}}
    @{name='shared repeated pts'; submission=$false; comparison=$false; change={$baseline.result.timestamps90k[1]=-900; $candidate.result.timestamps90k[1]=-900; $sourcePts[1]=-900}}
    @{name='failed synchronized run'; submission=$true; comparison=$false; change={$baseline.result.renderStatus='FAIL'}}
    @{name='missing synchronized receipt'; submission=$true; comparison=$false; change={$baseline=$null}}
    @{name='reversed synchronized qpc'; submission=$true; comparison=$false; change={$baselinePresentation.submitQpcTicks[2]=$baselinePresentation.submitQpcTicks[1]-9}}
    @{name='disagreeing baseline pts'; submission=$true; comparison=$false; change={$baseline.result.timestamps90k[1]=750}}
    @{name='different output'; submission=$true; comparison=$false; change={$baselinePresentation.outputDevice='generated-panel-b'}}
    @{name='different output LUID'; submission=$true; comparison=$false; change={$baselinePresentation.outputLuid='00000000:00000002'}}
    @{name='different source rect'; submission=$true; comparison=$false; change={$candidatePresentation.sourceRect[2]=382}}
    @{name='different destination rect'; submission=$true; comparison=$false; change={$candidatePresentation.destinationRect[2]=382}}
    @{name='different dimensions'; submission=$true; comparison=$false; change={$candidatePresentation.size[1]=60}}
    @{name='string geometry'; submission=$true; comparison=$false; change={$candidatePresentation.size[1]='64'}}
    @{name='empty matching rectangles'; submission=$true; comparison=$false; change={$baselinePresentation.sourceRect[2]=0; $candidatePresentation.sourceRect[2]=0}}
    @{name='missing matching display mode'; submission=$true; comparison=$false; change={$baselinePresentation.displayMode=$null; $candidatePresentation.displayMode=$null}}
    @{name='mismatched desktop refresh'; submission=$true; comparison=$false; change={$baselinePresentation.displayMode.nominalHz=60}}
    @{name='different processor format'; submission=$true; comparison=$false; change={$baselinePresentation.processorInputFormat=103}}
    @{name='missing processor format'; submission=$true; comparison=$false; change={$baselinePresentation.processorInputFormat=$null}}
    @{name='different output format'; submission=$true; comparison=$false; change={$baselinePresentation.outputFormat='OTHER'}}
    @{name='different input color'; submission=$true; comparison=$false; change={$baselinePresentation.inputColor='OTHER'}}
    @{name='different output color'; submission=$true; comparison=$false; change={$baselinePresentation.outputColor='OTHER'}}
    @{name='different QPC frequencies'; submission=$true; comparison=$false; change={$baselinePresentation.qpcFrequency=10000}}
)

$results = @(foreach ($case in $cases) {
    $sourcePts = @(-900,600,3600)
    $candidate = $validReceipt | ConvertFrom-Json
    $baseline = $validReceipt | ConvertFrom-Json
    $candidatePresentation = $candidate.result.presentation
    $baselinePresentation = $baseline.result.presentation
    $baselinePresentation.policy = 'synchronized'
    $baselinePresentation.syncInterval = 1
    $baselinePresentation.presentFlags = 0
    $baselinePresentation.swapChainFlags = 0
    $baselinePresentation.tearingFeatureSupported = $null
    . $case.change

    $evidence = [ordered]@{baseline=$baseline; candidate=$candidate; sourcePts=$sourcePts}
    $sourcePath = Join-Path $root ($case.name.Replace(' ','-')+'.json')
    Write-Phase0Json $sourcePath $evidence
    $sourceHash = (Get-FileHash -LiteralPath $sourcePath).Hash
    $original = ConvertTo-Json -InputObject $evidence -Depth 10 -Compress
    $submissionReason = $null
    $comparisonReason = $null
    try { Assert-PresentationSubmission $candidate 3 'allow-tearing' $sourcePts }
    catch { $submissionReason = $_.Exception.Message }
    try { Assert-MatchedSubmissionTiming $baseline $candidate 3 $sourcePts }
    catch { $comparisonReason = $_.Exception.Message }
    $sourceIntact = (Get-FileHash -LiteralPath $sourcePath).Hash -ceq $sourceHash -and
        (ConvertTo-Json -InputObject $evidence -Depth 10 -Compress) -ceq $original
    $submission = $null -eq $submissionReason
    $comparison = $null -eq $comparisonReason
    $ok = $sourceIntact -and $submission -eq $case.submission -and $comparison -eq $case.comparison
    [ordered]@{
        test=$case.name; status=$(if ($ok) { 'PASS' } else { 'FAIL' })
        expectedSubmission=$case.submission; submissionAccepted=$submission; submissionReason=$submissionReason
        expectedComparison=$case.comparison; timingsComparable=$comparison; comparisonReason=$comparisonReason
        inputFile=[IO.Path]::GetFileName($sourcePath); inputSha256=$sourceHash; sourceUnchanged=$sourceIntact
    }
})
$wrapperIntact = (Get-FileHash -LiteralPath $wrapper.FullName).Hash -ceq $wrapperHash
$out = Join-Path $root 'controls.json'
Write-Phase0Json $out ([ordered]@{
    inputs='Generated presentation receipts and timestamp arrays.'
    psVersion=$PSVersionTable.PSVersion.ToString(); wrapperSha256=$wrapperHash; wrapperUnchanged=$wrapperIntact
    testSha256=(Get-FileHash -LiteralPath $PSCommandPath).Hash; cases=$results
})
$out
if (!$wrapperIntact -or @($results | Where-Object status -ne 'PASS').Count) { throw 'VRR receipt controls failed.' }
