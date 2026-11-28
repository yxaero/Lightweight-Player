#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$FrameHiddenJson,
    [Parameter(Mandatory)][string]$FrameShownJson,
    [Parameter(Mandatory)][string]$FixtureDirectory,
    [Parameter(Mandatory)][string]$SampleId,
    [Parameter(Mandatory)][string]$BinDirectory
)
$ErrorActionPreference='Stop'
$checker=Join-Path $PSScriptRoot '../acceptance/Compare-Hw004Overlay.ps1'
$common=@{FixtureDirectory=$FixtureDirectory;SampleId=$SampleId;BinDirectory=$BinDirectory}
$hidden=& $checker @common -CaptureJson $FrameHiddenJson -Mode frame-hidden | ConvertFrom-Json
$shown=& $checker @common -CaptureJson $FrameShownJson -Mode frame-shown -ReferenceCaptureJson $FrameHiddenJson | ConvertFrom-Json
if ($hidden.status -cne 'PASS' -or $shown.status -cne 'PASS') {
    throw "A passing generated hidden/shown pair is required. Hidden: $($hidden.reason) Shown: $($shown.reason)"
}

$sourceHidden=[IO.File]::ReadAllText((Resolve-Path -LiteralPath $FrameHiddenJson).Path)
$sourceShown=[IO.File]::ReadAllText((Resolve-Path -LiteralPath $FrameShownJson).Path)
$realHidden=ConvertFrom-Json -InputObject $sourceHidden
$tmp=Join-Path ([IO.Path]::GetTempPath()) ('hw004-overlay-mutation-'+[guid]::NewGuid().ToString('N')+'.json')
$refTmp=Join-Path ([IO.Path]::GetTempPath()) ('hw004-overlay-ref-mutation-'+[guid]::NewGuid().ToString('N')+'.json')
$results=@()
try {
    foreach ($name in 'missing-patch','moved-patch','patch-in-hidden','damaged-outside','forged-coordinate','wrong-source','bad-marker',
            'wrong-output-format','missing-output-format','wrong-stage','two-frozen-timelines','invalid-reference-markers') {
        $mode=if ($name -ceq 'patch-in-hidden') {'frame-hidden'} else {'frame-shown'}
        $mutated=if ($mode -ceq 'frame-hidden') {ConvertFrom-Json -InputObject $sourceHidden} else {ConvertFrom-Json -InputObject $sourceShown}
        $points=$mutated.result.presentation.overlay.rgbSamples[0]
        $expectedReason='Captured RGB differs'
        $expectedStatus='FAIL'
        $referencePath=$FrameHiddenJson
        $refCopy=$null
        switch ($name) {
            'missing-patch' {
                for ($i=0; $i -lt 3; $i++) {
                    for ($c=2; $c -le 4; $c++) { $points[$i][$c]=$realHidden.result.presentation.overlay.rgbSamples[0][$i][$c] }
                }
            }
            'moved-patch' {
                for ($c=2; $c -le 4; $c++) { $points[3][$c]=$points[0][$c]; $points[0][$c]=$realHidden.result.presentation.overlay.rgbSamples[0][0][$c] }
            }
            'patch-in-hidden' { $points[1][2]=240; $points[1][3]=64; $points[1][4]=192 }
            'damaged-outside' { $points[5][2]=255; $points[5][3]=0; $points[5][4]=255 }
            'forged-coordinate' { $points[2][0]++; $expectedReason='overlay coordinates' }
            'wrong-source' { $mutated.sourceSha256='0'*64; $expectedReason='source digest' }
            'bad-marker' {
                $marker=$mutated.result.presentation.rgbSamples[0][0]
                $marker[2]=255; $marker[3]=255; $marker[4]=255
                $expectedReason='26-point marker'
            }
            'wrong-output-format' { $mutated.result.presentation.outputFormat='R10G10B10A2_UNORM'; $expectedReason='Observed outputFormat differs' }
            'missing-output-format' {
                $mutated.result.presentation.PSObject.Properties.Remove('outputFormat')
                $expectedReason='Missing observed outputFormat'; $expectedStatus='BLOCKED'
            }
            'wrong-stage' { $mutated.arguments[5]='overlay-visual-hidden-check'; $expectedReason='Native capture arguments' }
            'two-frozen-timelines' {
                $refCopy=ConvertFrom-Json -InputObject $sourceHidden
                for ($f=0; $f -lt 16; $f++) { $mutated.result.timestamps90k[$f]=0; $refCopy.result.timestamps90k[$f]=0 }
                $expectedReason='canonical source timestamps'
            }
            'invalid-reference-markers' {
                $refCopy=ConvertFrom-Json -InputObject $sourceHidden
                for ($f=0; $f -lt 16; $f++) {
                    for ($b=0; $b -lt 24; $b++) {
                        $mark=$refCopy.result.presentation.rgbSamples[$f][$b]
                        $mark[2]=0; $mark[3]=0; $mark[4]=0
                    }
                }
                $expectedReason='Frame-hidden reference did not pass independent verification.*26-point marker'
            }
        }
        if ($refCopy) {
            [IO.File]::WriteAllText($refTmp,($refCopy | ConvertTo-Json -Depth 20 -Compress),[Text.UTF8Encoding]::new($false))
            $referencePath=$refTmp
        }
        [IO.File]::WriteAllText($tmp,($mutated | ConvertTo-Json -Depth 20 -Compress),[Text.UTF8Encoding]::new($false))
        $observed=& $checker @common -CaptureJson $tmp -Mode $mode -ReferenceCaptureJson $referencePath | ConvertFrom-Json
        if ($observed.status -cne $expectedStatus -or $observed.reason -notmatch $expectedReason) {
            throw "Mutation $name returned $($observed.status) ($($observed.reason)); expected $expectedStatus matching '$expectedReason'."
        }
        $results+=[ordered]@{mutation=$name;observed=$observed.status;reason=$observed.reason;pixelErrors=$observed.pixelErrors}
    }
} finally {
    if ([IO.File]::Exists($tmp)) { [IO.File]::Delete($tmp) }
    if ([IO.File]::Exists($refTmp)) { [IO.File]::Delete($refTmp) }
}
[ordered]@{test='HW-004-OVERLAY-BUFFER-NEGATIVES';status='PASS';sampleId=$SampleId;positiveControls=2;negativeControls=$results} | ConvertTo-Json -Depth 5
