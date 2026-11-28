#requires -Version 5.1
param([Parameter(Mandatory)][string]$PrivateDirectory,
    [ValidateRange(0,300)][int]$StressSeconds=0,
    [int]$Seed=304031)
$ErrorActionPreference='Stop'
$scripts=Join-Path $PSScriptRoot '../../scripts'
. (Join-Path $scripts 'Phase0.Common.ps1')
$root=New-Phase0Run $PrivateDirectory 'synthetic-overlay-receipts'

# Exercise the same route validators used after a normal native invocation. All inputs are generated.
$validators=@{}
foreach($file in 'Test-VplDecode.ps1','Compare-StaticOverlay.ps1'){
    $path=(Get-Phase0LocalItem (Join-Path $scripts $file)).FullName
    $validators[$file]=(Get-FileHash -LiteralPath $path).Hash
    $tokens=$null
    $errors=$null
    $ast=[Management.Automation.Language.Parser]::ParseFile($path,[ref]$tokens,[ref]$errors)
    if($errors.Count){throw "Parse error in $file"}
    foreach($statement in $ast.EndBlock.Statements){
        if($statement -is [Management.Automation.Language.FunctionDefinitionAst] -and $statement.Name -like 'Assert-*'){
            . ([ScriptBlock]::Create($statement.Extent.Text))
        }
    }
}
$count=16
$Pts=@(for($i=0;$i -lt $count;$i++){3003*$i})
$luid='00000000:00000001'
$SourceSha256='A'*64
$RunArguments=@{BinarySha256='B'*64}
$CommonArguments=[string[]]@($luid,'avc','fixture.h264','access-unit-sizes.txt',[string]$count)

function New-GeneratedReceipt([string]$Mode,[bool]$Capture){
    $isOverlay=$Mode -ne 'present'
    $visual=$Mode.StartsWith('visual-')
    $shown=$Mode.EndsWith('-shown')
    $backDraws=if($shown -and !$visual){$count}else{0}
    $staticDraws=[int]($shown -and $visual)
    $cmd=if($isOverlay){"overlay-$Mode"}else{'present'}
    if($Capture){$cmd+='-check'}
    $p=[ordered]@{
        policy='synchronized';swapEffect=$(if($visual){'FLIP_SEQUENTIAL'}else{'FLIP_DISCARD'})
        swapChainType=$(if($visual){'composition'}else{'hwnd'})
        outputAttribution=$(if($visual){'HWND monitor on decode adapter'}else{'swap chain containing output'})
        swapScaling=0;windowExStyle=$(if($visual){0x200000}else{0})
        windowed=$true;windowHwnd=211;syncInterval=1;presentFlags=0;swapChainFlags=0;buffers=2
        acceptedPresents=$count;blits=$count;occludedPresents=0;lastPresentHresult='0x00000000'
        lastBlitHresult='0x00000000';decoderSubresource=0;viewIdentityChecks=$count
        submitQpcTicks=@(for($i=0;$i -lt $count;$i++){913333+33366*$i})
        qpcFrequency=1000000;outputLuid=$luid;outputDevice='generated-panel';outputFormat='B8G8R8A8_UNORM'
        inputColor='YCBCR_STUDIO_G22_LEFT_P709';outputColor='RGB_FULL_G22_NONE_P709';processorInputFormat=108
        size=@(384,64);sourceRect=@(0,0,384,64);destinationRect=@(0,0,384,64)
        displayMode=@{width=2560;height=1600;nominalHz=120}
        ordinaryReadbacks=0;applicationUploads=0;ordinaryResourceCopies=0
        validationMaps=$(if($Capture){$count}else{0});validationCopies=$(if($Capture){$count}else{0})
    }
    if($isOverlay){
        $p.overlay=[ordered]@{
            path=$(if($visual){'separate-visual'}else{'in-frame'});shown=$shown;rect=@(192,16,288,48)
            rgba=@(240,64,192,255);windowHwnd=211;backBufferIdentityChecks=$backDraws
            backBufferDraws=$backDraws;staticSurfaceDraws=$staticDraws;drawCalls=$backDraws+$staticDraws
            sceneCommits=[int]$visual;visualAttached=$visual -and $shown;videoVisualUsesSwapChain=$visual
            staticContentType=$(if($visual -and $shown){'IDCompositionSurface'})
            visualOrder=$(if($visual -and $shown){'child above video root content'})
        }
    }
    $run=[ordered]@{
        status='PASS';renderStatus='PASS';strictHardware=$true;drained=$true
        decodedFrames=$count;expectedFrames=$count;requestedLuid=$luid;timestamps90k=$Pts
        surface=@{adapterLuid=$luid;dxgiFormat=108;arraySize=1;cpuAccess=0;usage=0;textureWidth=384;textureHeight=64}
        presentation=$p;applicationUploads=0;applicationCopies=0;applicationReadMaps=0
    }
    $receipt=@{
        arguments=$CommonArguments+@($cmd);schemaVersion=1;private=$true;result=$run;exitCode=0
        machineAlias='generated-machine';sourceSha256=$SourceSha256;environmentSha256='C'*64
        probeSha256=$RunArguments.BinarySha256
    }
    return ($receipt | ConvertTo-Json -Depth 12 -Compress | ConvertFrom-Json)
}

$cases=@(
    foreach($mode in 'frame-hidden','frame-shown','visual-hidden','visual-shown'){
        foreach($capture in $false,$true){
            @{name="valid $mode capture=$capture";mode=$mode;capture=$capture;accept=$true;change={}}
        }
    }
    @{name='wrong native mode';change={$candidate.arguments[5]='present'}}
    @{name='different source';change={$candidate.sourceSha256='D'*64}}
    @{name='different build';change={$candidate.probeSha256='0'*64}}
    @{name='different input arguments';change={$candidate.arguments[2]='unrelated.h264'}}
    @{name='unbound baseline source';change={$baseline.PSObject.Properties.Remove('sourceSha256')}}
    @{name='wrong baseline argument';change={$baseline.arguments[5]='overlay-frame-hidden'}}
    @{name='wrong baseline build';change={$baseline.probeSha256='D'*64}}
    @{name='missing environment identifiers';change={$candidate.environmentSha256=$null;$baseline.environmentSha256=$null}}
    @{name='missing machine identifiers';change={$candidate.machineAlias=$null;$baseline.machineAlias=$null}}
    @{name='different monitor';change={$p.outputDevice='another-panel'}}
    @{name='different decoder device';change={$candidate.result.surface.adapterLuid='00000000:00000002'}}
    @{name='unexpected hardware fallback';change={$candidate.result.strictHardware=$false}}
    @{name='missing decoder format';change={$candidate.result.surface.dxgiFormat=$null;$baseline.result.surface.dxgiFormat=$null}}
    @{name='wrong decoder subresource';change={$p.decoderSubresource=1}}
    @{name='partial decoder view identity';change={$p.viewIdentityChecks=$count-1}}
    @{name='misrouted visual chain';change={$p.swapChainType='hwnd'}}
    @{name='wrong visual swap effect';change={$p.swapEffect='FLIP_DISCARD'}}
    @{name='mismatched HWND';change={$o.windowHwnd=212}}
    @{name='string HWND';change={$o.windowHwnd='211';$p.windowHwnd='211'}}
    @{name='string patch rectangle';change={$o.rect='192,16,288,48'}}
    @{name='string patch channel';change={$o.rgba[1]='64'}}
    @{name='wrong patch alpha';change={$o.rgba[3]=127}}
    @{name='different video crop';change={$p.sourceRect[2]=382}}
    @{name='unsupported scene claim';change={$o.sceneCommits=0}}
    @{name='missing distinct content';change={$o.staticContentType=$null}}
    @{name='misordered patch';change={$o.visualOrder='behind video'}}
    @{name='unattached visible patch';change={$o.visualAttached=$false}}
    @{name='detached video';change={$o.videoVisualUsesSwapChain=$false}}
    @{name='hidden patch attached';mode='visual-hidden';change={$o.visualAttached=$true}}
    @{name='extra retained draw';change={$o.staticSurfaceDraws=$count}}
    @{name='hidden draws';mode='frame-hidden';change={$o.backBufferDraws=1}}
    @{name='missing buffer draw identity';mode='frame-shown';change={$o.backBufferIdentityChecks=$count-1}}
    @{name='missing final present';change={$p.acceptedPresents=$count-1}}
    @{name='occluded frame';change={$p.occludedPresents=1}}
    @{name='unmatched PTS';change={$candidate.result.timestamps90k[5]++}}
    @{name='per-frame application copy';change={$candidate.result.applicationCopies=$count}}
    @{name='ordinary readbacks';change={$p.validationMaps=1}}
    @{name='missing validation readback';capture=$true;change={$p.validationCopies=$count-1}}
)
$results=@(foreach($case in $cases){
    $mode=if($case.mode){$case.mode}else{'visual-shown'}
    $capture=[bool]$case.capture
    $nativeMode="overlay-$mode"
    if($capture){$nativeMode+='-check'}
    $baseline=New-GeneratedReceipt 'present' $false
    $candidate=New-GeneratedReceipt $mode $capture
    $p=$candidate.result.presentation
    $o=$p.overlay
    . $case.change
    $reason=$null
    try{Assert-OverlayRouting $candidate $mode $capture}
    catch{$reason=$_.Exception.Message}
    $accepted=$null -eq $reason
    [ordered]@{name=$case.name;expected=[bool]$case.accept;accepted=$accepted;reason=$reason
        status=$(if($accepted -eq [bool]$case.accept){'PASS'}else{'FAIL'})}
})
$report=[ordered]@{source='Generated receipts';testSha256=(Get-FileHash $PSCommandPath).Hash
    validators=$validators;cases=$results}
if($StressSeconds){
    # The oracle classifies the generated change before calling the actual validator.
    # A trustworthy measurement contradicting the condition is FAIL. Missing, ill-typed
    # or unbound evidence is BLOCKED. Individual valid variations continue to be PASS.
    $mutations=@(
        @{name='matching variant';expect='PASS';change={}}
        @{name='compatible integer widths';expect='PASS';change={$o.drawCalls=[long]$o.drawCalls}}
        @{name='different per-process windows';expect='PASS';change={$baseline.result.presentation.windowHwnd=$o.windowHwnd+1}}
        @{name='wrong path';expect='FAIL';change={$o.path='other-path'}}
        @{name='moved patch corner';expect='FAIL';change={$o.rect[$rng.Next(4)]+=$rng.Next(1,40)}}
        @{name='wrong patch color';expect='FAIL';change={$i=$rng.Next(4);$o.rgba[$i]=($o.rgba[$i]+$rng.Next(1,255))%256}}
        @{name='wrong source PTS';expect='FAIL';change={$candidate.result.timestamps90k[$rng.Next($count)]++}}
        @{name='wrong submitted draw count';expect='FAIL';change={$o.drawCalls+=$rng.Next(1,19)}}
        @{name='wrong monitor window identity';expect='FAIL';change={$o.windowHwnd+=$rng.Next(1,100)}}
        @{name='wrong scene attachment';expect='FAIL';change={$o.visualAttached=!$o.visualAttached}}
        @{name='extra CPU transfers';expect='FAIL';change={$p.ordinaryReadbacks=$rng.Next(1,25)}}
        @{name='probe or source digest as array';expect='BLOCKED';change={$k=@('probeSha256','sourceSha256')[$rng.Next(2)];$candidate.$k=@($candidate.$k)}}
        @{name='environment digest as array';expect='BLOCKED';change={$candidate.environmentSha256=@($candidate.environmentSha256)}}
        @{name='decoder adapter as array';expect='BLOCKED';change={$candidate.result.surface.adapterLuid=@($luid)}}
        @{name='native input argument as array';expect='BLOCKED';change={$i=$rng.Next(6);$candidate.arguments[$i]=@($candidate.arguments[$i])}}
        @{name='unbound source';expect='BLOCKED';change={$candidate.sourceSha256=$null}}
        @{name='missing baseline measurement';expect='BLOCKED';change={$baseline.result.presentation.PSObject.Properties.Remove('acceptedPresents')}}
        @{name='geometry as scalar';expect='BLOCKED';change={$o.rect=$o.rect -join ','}}
        @{name='invalid integer type';expect='BLOCKED';change={$o.drawCalls=[double]$o.drawCalls}}
        @{name='missing channel';expect='BLOCKED';change={$o.rgba=@($o.rgba[0..2])}}
        @{name='string visibility';expect='BLOCKED';change={$o.shown=$o.shown.ToString()}}
        @{name='missing submission clock';expect='BLOCKED';change={$p.submitQpcTicks=@()}}
    )
    $stats=[ordered]@{
        seed=$Seed;requestedSeconds=$StressSeconds;iterations=0;mismatches=0
        expected=[ordered]@{PASS=0;FAIL=0;BLOCKED=0}
        observed=[ordered]@{PASS=0;FAIL=0;BLOCKED=0}
        coverage=[ordered]@{};conditions=[ordered]@{};firstMismatchByMutation=[ordered]@{}
        framesPerReceipt=$count;maxSavedFailures=$mutations.Count
    }
    $rng=[Random]::new($Seed)
    $modes=@('frame-hidden','frame-shown','visual-hidden','visual-shown')
    $timer=[Diagnostics.Stopwatch]::StartNew()
    while($timer.Elapsed.TotalSeconds -lt $StressSeconds){
        $mutation=$mutations[$rng.Next($mutations.Count)]
        $mode=$modes[$rng.Next(4)]
        $capture=$rng.Next(2) -eq 1
        $nativeMode="overlay-$mode"
        if($capture){$nativeMode+='-check'}
        $first=$rng.Next(-90000,90000)
        $cadence=$rng.Next(500,4500)
        $Pts=@(for($frame=0;$frame -lt $count;$frame++){$first+$frame*$cadence})
        $baseline=New-GeneratedReceipt 'present' $false
        $candidate=New-GeneratedReceipt $mode $capture
        $p=$candidate.result.presentation
        $o=$p.overlay
        $p.windowHwnd=$rng.Next(1,100000)
        $o.windowHwnd=$p.windowHwnd
        . $mutation.change
        $verdict='PASS'
        $reason=$null
        try{Assert-OverlayRouting $candidate $mode $capture}
        catch [IO.InvalidDataException]{$verdict='FAIL';$reason=$_.Exception.Message}
        catch{$verdict='BLOCKED';$reason=$_.Exception.Message}
        $stats.iterations++
        $stats.expected[$mutation.expect]++
        $stats.observed[$verdict]++
        $stats.coverage[$mutation.name]=1+[int]$stats.coverage[$mutation.name]
        $stats.conditions[$nativeMode]=1+[int]$stats.conditions[$nativeMode]
        if($verdict -ne $mutation.expect){
            $stats.mismatches++
            if(!$stats.firstMismatchByMutation.Contains($mutation.name)){
                $stats.firstMismatchByMutation[$mutation.name]=@{iteration=$stats.iterations;mode=$nativeMode;
                    expected=$mutation.expect;observed=$verdict;reason=$reason}
            }
        }
        # Interleave small batches with idle time on the machine used for physical tests.
        Start-Sleep -Milliseconds 30
    }
    $stats.elapsedMs=$timer.ElapsedMilliseconds
    $stats.peakProcessWorkingSetBytes=[Diagnostics.Process]::GetCurrentProcess().PeakWorkingSet64
    $stats.status=if($stats.mismatches){'FAIL'}else{'PASS'}
    $report.stress=$stats
}
$out=Join-Path $root 'controls.json'
Write-Phase0Json $out $report
$out
$failed=@($results | Where-Object {$_.status -ne 'PASS'})
if($failed.Count){throw ('Unexpected receipt results: '+(($failed | ForEach-Object {$_.name}) -join ', '))}
if($StressSeconds -and $stats.mismatches){throw "Stress run observed $($stats.mismatches) verdict mismatches."}
