#requires -Version 5.1
param([Parameter(Mandatory)]$Reference,$ActualRecord,[string]$Codec)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/StockSdrReference.ps1')
. (Join-Path $PSScriptRoot '../../scripts/EmbeddedMpvEvidence.ps1')

# A deliberately ideal scored input exercises the decision separately from the actual GPU/host result.
$base=[ordered]@{mode='qsv-copy';intent='pixels';adapterLuid='control-luid';hostTargetSameDevice=$true;hostReadbacks=16;
    hwnd=13;swapChainHwnd=13;renderContextRc=0;options=@{vo='libmpv';hwdec='qsv-copy'};
    target=@{format='B8G8R8A8_UNORM';width=384;height=64};
    status='PASS';fileLoaded=$true;endReason='eof';endError=0;teardownStartUs=550000;teardownEndUs=560000;
    events=@(@{us=1;name='hwdec-current';value='qsv-copy'},@{us=2;name='current-vo';value='libmpv'},@{us=3;name='vo-configured';value='yes'});presented=@(for($n=0;$n -lt 16;$n++){
        $sites=@(foreach($s in $Reference.frames[$n]){ ,(@([int]$s.x,[int]$s.y)+@($s.rgb)) })
        [ordered]@{flags=1;beginUs=1000+$n*33367;presentUs=1500+$n*33367;renderRc=0;presentHr=0;
            presentCount=$n+1;rgbSamples=$sites;videoPts=[double]($Reference.pts90k[$n]/90000);ptsReplyRc=0;ptsReplyUs=1501+$n*33367}
    })}
$json=$base | ConvertTo-Json -Depth 9 -Compress
$checks=[Collections.Generic.List[string]]::new()
function Check([string]$Name,[scriptblock]$Mutate,[scriptblock]$Expect) {
    $record=$json|ConvertFrom-Json
    & $Mutate $record
    $result=Measure-EmbeddedMpvEvidence $record $Reference 'control-luid'
    if (!(& $Expect $result)) { throw "Embedded evidence mutation not detected: $Name" }
    $checks.Add($Name)
}
Check 'software-reference positive' {} {param($r) $r.renderAndPresent -ceq 'PASS' -and $r.decoderSelection -ceq 'PASS' -and $r.renderedSdrSamples -ceq 'PASS' -and $r.presentedFramePts -ceq 'PASS'}
Check 'copy observed under native request' {param($v) $v.mode='qsv'} {param($r) $r.nativeResourceLineage -ceq 'FAIL' -and $r.renderedSdrSamples -ceq 'PASS'}
Check 'software under strict request' {param($v) $v.mode='qsv';$v.events[0].value='no'} {param($r) $r.nativeResourceLineage -ceq 'FAIL' -and $r.observed -ceq 'no'}
Check 'native property alone does not prove decoder texture lineage' {param($v) $v.mode='qsv';$v.events[0].value='qsv'} {param($r) $r.decoderSelection -ceq 'PASS' -and $r.nativeResourceLineage -ceq 'BLOCKED'}
Check 'midstream fallback' {param($v) $v.events+=@{us=150000;name='hwdec-current';value='no'}} {param($r) $r.observed -ceq 'mixed' -and $r.decoderSelection -ceq 'FAIL'}
Check 'missing active mode' {param($v) $v.events=@()} {param($r) $r.observed -ceq 'unknown' -and $r.decoderSelection -ceq 'BLOCKED'}
Check 'wrong host adapter' {param($v) $v.adapterLuid='other'} {param($r) !$r.hostTargetDeviceBound -and $r.renderAndPresent -cne 'PASS'}
Check 'wrong target device' {param($v) $v.hostTargetSameDevice=$false} {param($r) !$r.hostTargetDeviceBound}
Check 'failed render' {param($v) $v.presented[5].renderRc=-1} {param($r) $r.renderAndPresent -ceq 'FAIL'}
Check 'occluded present' {param($v) $v.presented[5].presentHr=0x087A0001} {param($r) $r.renderAndPresent -ceq 'FAIL'}
Check 'nonmonotonic counter' {param($v) $v.presented[5].presentCount=3} {param($r) $r.renderAndPresent -ceq 'FAIL'}
Check 'readback in ordinary playback' {param($v) $v.intent='steady'} {param($r) $r.renderAndPresent -ceq 'FAIL'}
Check 'missing drained frame' {param($v) $v.presented=@($v.presented[0..14])} {param($r) $r.renderedSdrSamples -ceq 'FAIL'}
Check 'redraw is not an extra source frame' {param($v) $v.presented[8].flags=3} {param($r) $r.newFrameSubmissions -eq 15 -and $r.redraws -eq 1}
Check 'substituted frame marker' {param($v) $v.presented[7].rgbSamples=$v.presented[6].rgbSamples} {param($r) $r.referenceScore.markerErrors -gt 0}
Check 'changed frame PTS' {param($v) $v.presented[5].videoPts+=0.01} {param($r) $r.presentedFramePts -ceq 'FAIL' -and $r.renderedSdrSamples -ceq 'PASS'}
Check 'missing frame PTS' {param($v) $v.presented[5].videoPts=$null} {param($r) $r.presentedFramePts -ceq 'BLOCKED'}
Check 'failed property read carrying numeric placeholder' {param($v) $v.presented[5].ptsReplyRc=-8} {param($r) $r.presentedFramePts -ceq 'BLOCKED'}
Check 'late property reply belongs to another frame' {param($v) $v.presented[5].ptsReplyUs=$v.presented[6].beginUs+1} {param($r) $r.presentedFramePts -ceq 'BLOCKED'}
Check 'wrong swap-chain window' {param($v) $v.swapChainHwnd=42} {param($r) $r.renderAndPresent -cne 'PASS'}
Check 'missing configured VO' {param($v) $v.events[2].value='no'} {param($r) $r.renderAndPresent -cne 'PASS'}
Check 'close request ends as unexpected EOF' {param($v) $v.intent='close'} {param($r) $r.endAndTeardown -ceq 'FAIL'}
$flat=@(for($i=0;$i -lt 26;$i++){if($Reference.frames[5][$i].flat){$i}})
if (!$flat.Count) {throw 'Expected an independently qualified flat reference site.'}
Check 'changed flat color' {param($v) $rgb=$v.presented[5].rgbSamples[$flat[0]];$rgb[2]=if($rgb[2] -gt 127){0}else{255}} {param($r) $r.referenceScore.flatErrors -gt 0}
if ($Reference.pixelFormat -ceq 'yuv422p10le') {
    $row=@(for($n=0;$n -lt 16;$n++){if([math]::Abs($Reference.frames[$n][24].rgb[2]-$Reference.frames[$n][25].rgb[2]) -ge 16){$n}})
    if (!$row.Count) {throw 'Expected an independently qualified 4:2:2 row pair.'}
    Check 'collapsed 422 row' {param($v) $r=$v.presented[$row[0]].rgbSamples;$r[25][4]=$r[24][4]} {param($r) $r.referenceScore.vertical422Status -ceq 'FAIL'}
}
$bridgeControlStatus='NOT_TESTED'
if ($ActualRecord -and $ActualRecord.options.'gpu-hwdec-interop' -ceq 'qsv-d3d11-m0') {
    $first=Measure-EmbeddedQsvLineage $ActualRecord $Reference $Codec
    $bridgeControlStatus=if($first.status -ceq 'PASS'){'PASS'}else{'BLOCKED'}
}
if ($bridgeControlStatus -ceq 'PASS') {
    $checks.Add('actual captured native bridge positive')
    foreach ($edit in @(
        @('mapped texture device','texdev=[0-9A-Fa-f]+','texdev=0'),
        @('map surface','qsv=[0-9A-Fa-f]+','qsv=0'),
        @('GPU completion','gpu_event=1','gpu_event=0'),
        @('direct map constraint','direct=READ\|DIRECT','direct=READ'),
        @('subresource slice','slice=\d+','slice=999999'),
        @('map PTS','pts=[0-9.]+','pts=95.0'),
        @('VP output','vpout=[0-9A-Fa-f]+','vpout=0')
    )){
        $copy=$ActualRecord|ConvertTo-Json -Depth 9 -Compress|ConvertFrom-Json
        $hit=$false
        foreach($line in $copy.log){
            if($line[0] -ceq 'libmpv_render/qsv-d3d11-m0' -and $line[1] -clike 'MPQ map i=3 *'){
                $changed=$line[1] -creplace $edit[1],$edit[2]
                $hit=$changed -cne $line[1]
                $line[1]=$changed
                break
            }
        }
        $score=Measure-EmbeddedQsvLineage $copy $Reference $Codec
        if(!$hit -or $score.status -cne 'FAIL'){throw "Undetected native bridge control: $($edit[0])"}
        $checks.Add('altered actual bridge '+$edit[0])
    }
}
[pscustomobject]@{status='PASS';basis='independent generated reference, ideal scorer input';actualNativeBridgeMutations=$bridgeControlStatus;cases=$checks.ToArray()}
