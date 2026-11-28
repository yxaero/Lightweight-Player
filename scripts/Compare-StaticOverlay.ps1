#requires -Version 5.1
# Called by Test-VplDecode after it has locked and verified the generated source.
param([bool]$Eligible,[hashtable]$RunArguments,[string[]]$CommonArguments,[string]$BaselinePath,
    [string]$SourceSha256,$Pts,[string]$FixtureDirectory,[string]$SampleId,[string]$BinDirectory)
$ErrorActionPreference='Stop'
$trial=[ordered]@{baseline=$BaselinePath;conditions=[ordered]@{};composedWindowStatus='NOT_TESTED';powerStatus='NOT_TESTED'}
$referenceCapture=$null
$count=[int]$CommonArguments[4]

function Assert-IntegerField($Record,[string]$Name,[long]$Expected){
    $value=$Record.$Name
    if($value -isnot [int] -and $value -isnot [long]){throw "Missing or malformed $Name."}
    if($value -ne $Expected){throw [IO.InvalidDataException]::new("Observed $Name=$value, expected $Expected.")}
}
function Assert-OverlayValue($Actual,$Expected,[string]$Name){
    if($null -eq $Actual -or $Actual.GetType() -ne $Expected.GetType()){throw "Missing or malformed $Name."}
    if($Actual -cne $Expected){throw [IO.InvalidDataException]::new("Observed $Name=$Actual, expected $Expected.")}
}
function Assert-IntegerArray($Actual,[int[]]$Expected){
    if($Actual -isnot [array] -or $Actual.Count -ne $Expected.Count){throw 'Invalid array length or type.'}
    for($i=0;$i -lt $Expected.Count;$i++){
        if($Actual[$i] -isnot [int] -and $Actual[$i] -isnot [long]){throw 'Invalid coordinate or color type.'}
        if($Actual[$i] -ne $Expected[$i]){throw [IO.InvalidDataException]::new('Measured coordinate or color differs from the frozen value.')}
    }
}
function Assert-OverlaySource($Receipt,[string]$ArgumentMode){
    $run=$Receipt.result;$p=$run.presentation
    if($Receipt.probeSha256 -isnot [string] -or $Receipt.probeSha256 -ine $RunArguments.BinarySha256 -or
       $Receipt.sourceSha256 -isnot [string] -or $Receipt.sourceSha256 -ine $SourceSha256 -or
       $Receipt.arguments -isnot [array] -or $Receipt.arguments.Count -ne 6 -or
       $Receipt.arguments[-1] -isnot [string] -or $Receipt.arguments[-1] -cne $ArgumentMode -or
       $Receipt.machineAlias -isnot [string] -or [string]::IsNullOrWhiteSpace($Receipt.machineAlias) -or
       $Receipt.environmentSha256 -isnot [string] -or $Receipt.environmentSha256 -notmatch '^[0-9a-f]{64}$' -or
       $run.surface.adapterLuid -isnot [string] -or $run.surface.adapterLuid -ne $CommonArguments[0] -or
       $p.outputLuid -ne $CommonArguments[0] -or $run.surface.dxgiFormat -notin 103,104,108,109 -or
       ($p.windowHwnd -isnot [int] -and $p.windowHwnd -isnot [long]) -or $p.windowHwnd -le 0){throw 'Invalid source, build, machine or decoder receipt.'}
    for($i=0;$i -lt 5;$i++){
        if($Receipt.arguments[$i] -isnot [string] -or $Receipt.arguments[$i] -cne $CommonArguments[$i]){throw 'Probe argument mismatch.'}
    }
    Assert-OverlayValue $run.strictHardware $true strictHardware
    Assert-OverlayValue $run.drained $true drained
    Assert-IntegerField $run.surface dxgiFormat $p.processorInputFormat
    Assert-IntegerField $p decoderSubresource 0
    Assert-IntegerField $p viewIdentityChecks $count
    Assert-IntegerField $run decodedFrames $count
    foreach($name in 'applicationUploads','applicationCopies','applicationReadMaps'){Assert-IntegerField $run $name 0}
    foreach($name in 'ordinaryReadbacks','ordinaryResourceCopies','applicationUploads'){Assert-IntegerField $p $name 0}
}
function Assert-OverlayRouting($Receipt,[string]$Mode,[bool]$Capture){
    $visual=$Mode.StartsWith('visual-')
    $shown=$Mode.EndsWith('-shown')
    $run=$Receipt.result
    $p=$run.presentation
    $o=$p.overlay
    $expectedPath=if($visual){'separate-visual'}else{'in-frame'}
    $chain=if($visual){'composition'}else{'hwnd'}
    $effect=if($visual){'FLIP_SEQUENTIAL'}else{$baseline.result.presentation.swapEffect}
    try{
        Assert-OverlaySource $baseline 'present'
        Assert-PresentationSubmission $baseline $count 'synchronized' $Pts
        if($baseline.result.presentation.overlay -or $baseline.result.presentation.swapChainType -cne 'hwnd'){throw 'Ordinary baseline path mismatch.'}
        foreach($name in 'validationMaps','validationCopies'){Assert-IntegerField $baseline.result.presentation $name 0}
    }catch{throw ('Unusable baseline: '+$_.Exception.Message)}
    Assert-OverlaySource $Receipt $nativeMode
    if($Receipt.environmentSha256 -ne $baseline.environmentSha256 -or $Receipt.machineAlias -cne $baseline.machineAlias -or
       $run.surface.dxgiFormat -ne $baseline.result.surface.dxgiFormat){
        throw 'Machine, environment or source format differs between paired receipts.'
    }
    Assert-OverlayValue $p.swapChainType $chain swapChainType
    Assert-OverlayValue $p.swapEffect $effect swapEffect
    Assert-OverlayValue $o.path $expectedPath path
    Assert-OverlayValue $o.shown $shown shown
    Assert-OverlayValue $o.visualAttached ($visual -and $shown) visualAttached
    Assert-OverlayValue $o.videoVisualUsesSwapChain $visual videoVisualUsesSwapChain
    if($visual -and $shown){
        Assert-OverlayValue $o.staticContentType 'IDCompositionSurface' staticContentType
        Assert-OverlayValue $o.visualOrder 'child above video root content' visualOrder
    }
    foreach($name in 'acceptedPresents','blits'){Assert-IntegerField $p $name $count}
    Assert-IntegerField $p occludedPresents 0
    Assert-IntegerField $p syncInterval 1
    Assert-IntegerField $p presentFlags 0
    Assert-IntegerArray $run.timestamps90k $Pts
    Assert-IntegerField $o windowHwnd $p.windowHwnd
    Assert-IntegerArray $o.rect @(192,16,288,48)
    Assert-IntegerArray $o.rgba @(240,64,192,255)
    Assert-MatchedSubmissionTiming $baseline $Receipt $count $Pts 'synchronized' -CompositionChain:$visual
    $transfers=if($Capture){$count}else{0}
    foreach($name in 'validationMaps','validationCopies'){Assert-IntegerField $p $name $transfers}
    $backDraws=if(!$visual -and $shown){$count}else{0}
    $staticDraws=[int]($visual -and $shown)
    Assert-IntegerField $o sceneCommits ([int]$visual)
    Assert-IntegerField $o backBufferIdentityChecks $backDraws
    Assert-IntegerField $o backBufferDraws $backDraws
    Assert-IntegerField $o staticSurfaceDraws $staticDraws
    Assert-IntegerField $o drawCalls ($backDraws+$staticDraws)
}
foreach($mode in 'frame-hidden','frame-shown','visual-hidden','visual-shown'){
    $condition=[ordered]@{submissionStatus='BLOCKED';renderPixelsStatus='NOT_TESTED';ordinary=$null;capture=$null;pixels=$null;reason=$null}
    $trial.conditions[$mode]=$condition
    if(!$Eligible){$condition.reason='Requires exact decoder hashes and source timing, a synchronized presentation and a passing 384x64 generated SDR control.';continue}
    $baseline=[IO.File]::ReadAllText($BaselinePath)|ConvertFrom-Json
    foreach($capture in $false,$true){
        $field=if($capture){'renderPixelsStatus'}else{'submissionStatus'}
        $key=if($capture){'capture'}else{'ordinary'}
        $nativeMode="overlay-$mode"
        if($capture){$nativeMode+='-check'}
        try{
            $path=& (Join-Path $PSScriptRoot 'Invoke-NativeProbe.ps1') @RunArguments -ProbeArguments ($CommonArguments+@($nativeMode))
            $condition[$key]=$path
            $receipt=[IO.File]::ReadAllText($path)|ConvertFrom-Json
            if($receipt.result.renderStatus -cin 'SKIPPED','BLOCKED','FAIL'){
                $condition[$field]=$receipt.result.renderStatus
                $condition.reason=$receipt.result.reason
                break
            }
            Assert-OverlayRouting $receipt $mode $capture
            if(!$capture){$condition.submissionStatus='PASS';continue}
            $checker=Join-Path $PSScriptRoot '../tests/acceptance/Compare-Hw004Overlay.ps1'
            $argsForOracle=@{CaptureJson=$path;FixtureDirectory=$FixtureDirectory;SampleId=$SampleId;BinDirectory=$BinDirectory;Mode=$mode}
            if($referenceCapture){$argsForOracle.ReferenceCaptureJson=$referenceCapture}
            $verdict=& $checker @argsForOracle | ConvertFrom-Json
            if($verdict.status -cnotin 'PASS','FAIL','BLOCKED'){throw 'Missing pixel verdict.'}
            $condition.pixels=Join-Path $RunArguments.PrivateDirectory ("pixels-$mode.json")
            Write-Phase0Json $condition.pixels $verdict
            $condition.renderPixelsStatus=$verdict.status
            if($verdict.status -cne 'PASS'){$condition.reason=$verdict.reason}
            elseif($mode -ceq 'frame-hidden'){$referenceCapture=$path}
        }catch [IO.InvalidDataException]{$condition[$field]='FAIL';$condition.reason=$_.Exception.Message;break}
        catch{$condition[$field]='BLOCKED';$condition.reason=$_.Exception.Message;break}
    }
}
return $trial
