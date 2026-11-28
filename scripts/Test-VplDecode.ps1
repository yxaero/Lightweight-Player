#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$ClipPath,
    [Parameter(Mandatory)][ValidatePattern('^[A-Za-z0-9_-]{1,64}$')][string]$SampleId,
    [Parameter(Mandatory)][ValidateSet('h264','hevc')][string]$Codec,
    [Parameter(Mandatory)][ValidateSet('yuv420p','yuv420p10le','yuv422p10le')][string]$PixelFormat,
    [Parameter(Mandatory)][ValidateRange(1,10000)][int]$ExpectedFrames,
    [ValidateRange(0,127)][int]$StreamIndex=0,
    [Parameter(Mandatory)][string]$AdapterLuid,
    [Parameter(Mandatory)][string]$Binary,
    [Parameter(Mandatory)][string]$BinarySha256,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$EnvironmentRecord,
    [string]$FixtureManifest,
    [switch]$Present,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [switch]$CompareVariableRefresh,
    [switch]$CompareStaticOverlay
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Phase0.Common.ps1')

function Write-SdrPixelVerdict([string]$CapturePath,[string]$ReportPath,[string]$FixtureDirectory){
    $checker=Join-Path $PSScriptRoot '../tests/acceptance/Compare-Hw004Sdr.ps1'
    $rgb=(& $checker -CaptureJson $CapturePath -FixtureDirectory $FixtureDirectory -SampleId $SampleId -BinDirectory $BinDirectory) | ConvertFrom-Json
    if($rgb.status -cnotin 'PASS','FAIL','BLOCKED'){throw 'The RGB checker did not produce a verdict.'}
    Write-Phase0Json $ReportPath $rgb
    return $rgb.status
}

function Assert-PresentationSubmission($Receipt,[int]$Count,[string]$Policy,$ReferencePts){
    $run=$Receipt.result
    $p=$run.presentation
    if($Receipt -is [array] -or $run -is [array] -or $p -is [array] -or
       $run.status -isnot [string] -or $run.renderStatus -isnot [string] -or
       $p.policy -isnot [string] -or $p.swapEffect -isnot [string]){throw 'Malformed submission receipt.'}
    foreach($key in 'syncInterval','presentFlags','swapChainFlags','acceptedPresents','blits','occludedPresents','qpcFrequency'){
        if($p.$key -isnot [int] -and $p.$key -isnot [long]){throw "Missing or invalid presentation field: $key"}
    }
    if(($Receipt.exitCode -isnot [int] -and $Receipt.exitCode -isnot [long]) -or $Receipt.exitCode -ne 0 -or
       $run.status -cne 'PASS' -or $run.renderStatus -cne 'PASS' -or $p.policy -cne $Policy -or
       $p.swapEffect -cnotin 'FLIP_DISCARD','FLIP_SEQUENTIAL' -or $p.windowed -isnot [bool] -or !$p.windowed -or
       $p.lastPresentHresult -isnot [string] -or $p.lastPresentHresult -cne '0x00000000' -or $p.occludedPresents -ne 0 -or
       $p.blits -ne $Count -or $p.acceptedPresents -ne $Count -or $p.swapChainFlags -lt 0){
        throw 'The receipt does not establish successful, unoccluded windowed submissions for all expected frames.'
    }
    if($p.outputDevice -isnot [string] -or [string]::IsNullOrWhiteSpace($p.outputDevice) -or $p.outputDevice -in 'unknown','unavailable' -or
       $p.outputLuid -isnot [string] -or $p.outputLuid -notmatch '^[0-9a-f]{8}:[0-9a-f]{8}$' -or $p.outputLuid -eq '00000000:00000000'){
        throw 'The submitted output device or adapter identity is missing.'
    }
    if($Policy -ceq 'allow-tearing'){
        if($p.tearingFeatureSupported -isnot [bool] -or !$p.tearingFeatureSupported -or $p.syncInterval -ne 0 -or
           $p.presentFlags -ne 512 -or !($p.swapChainFlags -band 2048)){throw 'The tearing configuration is missing or inconsistent.'}
    }elseif($Policy -cne 'synchronized' -or $p.syncInterval -ne 1 -or $p.presentFlags -ne 0){
        throw 'The baseline did not establish synchronized presentation.'
    }
    if($run.timestamps90k -isnot [array] -or $p.submitQpcTicks -isnot [array] -or $ReferencePts -isnot [array] -or
       $run.timestamps90k.Count -ne $Count -or $p.submitQpcTicks.Count -ne $Count -or $ReferencePts.Count -ne $Count -or $p.qpcFrequency -le 0){
        throw 'A complete submission clock and source timeline are required.'
    }
    for($i=0;$i -lt $Count;$i++){
        $pts=$run.timestamps90k[$i];$qpc=$p.submitQpcTicks[$i];$ref=$ReferencePts[$i]
        if(($pts -isnot [long] -and $pts -isnot [int]) -or ($qpc -isnot [long] -and $qpc -isnot [int]) -or
           ($ref -isnot [long] -and $ref -isnot [int]) -or $pts -ne $ref -or $qpc -lt 0 -or
           ($i -gt 0 -and ($pts -le $run.timestamps90k[$i-1] -or $qpc -le $p.submitQpcTicks[$i-1]))){
            throw "Invalid source or submission timestamp at frame $i."
        }
    }
}

function Assert-MatchedSubmissionTiming($Baseline,$Candidate,[int]$Count,$ReferencePts,[string]$CandidatePolicy='allow-tearing',[switch]$CompositionChain){
    Assert-PresentationSubmission $Baseline $Count 'synchronized' $ReferencePts
    Assert-PresentationSubmission $Candidate $Count $CandidatePolicy $ReferencePts
    $a=$Baseline.result.presentation;$b=$Candidate.result.presentation
    $matchedFields=@('outputDevice','outputLuid','outputFormat','inputColor','outputColor')
    if(!$CompositionChain){$matchedFields+='swapEffect'}
    foreach($key in $matchedFields){
        if($a.$key -isnot [string] -or $b.$key -isnot [string] -or [string]::IsNullOrWhiteSpace($a.$key) -or
           $a.$key -in 'unknown','unavailable' -or $a.$key -cne $b.$key){throw "Unmatched presentation field: $key"}
    }
    if(($a.processorInputFormat -isnot [int] -and $a.processorInputFormat -isnot [long]) -or
       ($b.processorInputFormat -isnot [int] -and $b.processorInputFormat -isnot [long]) -or
       $a.processorInputFormat -le 0 -or $a.processorInputFormat -ne $b.processorInputFormat -or $a.qpcFrequency -ne $b.qpcFrequency){
        throw 'The processor input formats or clock frequencies are missing or different.'
    }
    foreach($key in 'size','sourceRect','destinationRect'){
        $length=if($key -eq 'size'){2}else{4}
        if($a.$key -isnot [array] -or $b.$key -isnot [array] -or $a.$key.Count -ne $length -or $b.$key.Count -ne $length){
            throw "Missing presentation geometry: $key"
        }
        for($i=0;$i -lt $length;$i++){
            $left=$a.$key[$i];$right=$b.$key[$i]
            if(($left -isnot [int] -and $left -isnot [long]) -or ($right -isnot [int] -and $right -isnot [long]) -or
               $left -lt 0 -or $left -ne $right){throw "Unmatched presentation geometry: $key"}
        }
        if(($length -eq 2 -and ($a.$key[0] -le 0 -or $a.$key[1] -le 0)) -or
           ($length -eq 4 -and ($a.$key[2] -le $a.$key[0] -or $a.$key[3] -le $a.$key[1]))){throw "Empty presentation geometry: $key"}
    }
    foreach($key in 'width','height','nominalHz'){
        $left=$a.displayMode.$key;$right=$b.displayMode.$key
        if(($left -isnot [int] -and $left -isnot [long]) -or ($right -isnot [int] -and $right -isnot [long]) -or
           $left -le 0 -or $left -ne $right){throw "Unmatched output display mode: $key"}
    }
}
$clip=Get-Phase0LocalItem $ClipPath
if($CompareStaticOverlay -and !$FixtureManifest){throw 'The static overlay diagnostic requires a generated fixture manifest.'}
if ($clip.Length -gt 8GB) {throw 'Choose a diagnostic clip of eight GiB or less.'}
$tools=Open-Phase0Tools $BinDirectory
try {
    $lock=$clip.Open([IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
    $elementary=$null
    try {
        $sourceHash=(Get-FileHash -InputStream $lock).Hash
        if($FixtureManifest) {
            $fm=Get-Phase0LocalItem $FixtureManifest
            if($fm.Length -gt 1MB){throw 'Fixture manifest too large.'}
            $fixtureRecord=[IO.File]::ReadAllText($fm.FullName)|ConvertFrom-Json
            $identities=$fixtureRecord.samples
            $sourceKind='synthetic'
        }else{
            $envFile=Get-Phase0LocalItem $EnvironmentRecord
            if($envFile.Length -gt 4MB){throw 'Environment record too large.'}
            $identities=([IO.File]::ReadAllText($envFile.FullName)|ConvertFrom-Json).inventory.samples
            $sourceKind='real_owner_clip'
        }
        $identity=@($identities | Where-Object { $_.id -ceq $SampleId -and $_.sha256 -eq $sourceHash -and $_.source -ceq $sourceKind })
        if($identity.Count -ne 1){throw 'Selected sample ID and source digest do not match the inventory.'}
        if($CompareStaticOverlay){
            $spec=Get-Phase0LocalItem (Join-Path $PSScriptRoot '../tools/testmedia/fixtures.json')
            $generator=Join-Path $PSScriptRoot '../tools/testmedia/New-Phase0Fixtures.ps1'
            $entry=@(([IO.File]::ReadAllText($spec.FullName)|ConvertFrom-Json).samples|Where-Object id -ceq $SampleId)
            if($entry.Count -ne 1 -or $fixtureRecord.source -cne 'synthetic' -or $ExpectedFrames -ne 16 -or
               $fixtureRecord.specificationSha256 -ne (Get-FileHash $spec.FullName).Hash -or
               $fixtureRecord.generatorSha256 -ne (Get-FileHash $generator).Hash -or
               $identity[0].file -cne ($SampleId+'.mp4') -or $clip.Name -cne $identity[0].file -or
               $clip.DirectoryName -ine $fm.DirectoryName -or $identity[0].gop -cne $entry[0].gop -or
               $Codec -cne $entry[0].codec -or $PixelFormat -cne $entry[0].pixelFormat){throw 'Static overlays require a canonical generated 16-frame fixture.'}
        }
        $dir=New-Phase0Run $PrivateDirectory 'vpl'
        $elementary=Join-Path $dir ('input.'+$Codec)
        $reference=Join-Path $dir 'software.framehash'
        $inputArgs=@('-protocol_whitelist','file','-format_whitelist','mov,matroska,webm,mxf,mpegts,avi','-i',$clip.FullName,'-map',('0:'+$StreamIndex),'-an','-sn','-dn')
        $ff=$tools['ffmpeg.exe'].Name
        $listing=Invoke-Phase0Tool $tools['ffprobe.exe'].Name @('-v','error','-protocol_whitelist','file','-format_whitelist','mov,matroska,webm,mxf,mpegts,avi',
            '-max_streams','128','-select_streams',[string]$StreamIndex,'-show_entries','stream=index,codec_type,codec_name,pix_fmt,width,height,color_range,color_space,color_transfer,color_primaries,field_order','-of','json','-i',$clip.FullName) | ConvertFrom-Json
        $video=$listing.streams[0]
        if($CompareStaticOverlay -and ($video.width -ne 384 -or $video.height -ne 64)){throw 'Static overlay controls require a 384x64 generated video.'}
        if($listing.streams.Count -ne 1 -or $video.index -ne $StreamIndex -or $video.codec_type -cne 'video' -or
            $video.codec_name -cne $Codec -or $video.pix_fmt -cne $PixelFormat){throw 'Declared video format differs from the observed input stream.'}
        # Fix the reference and method before examining results. The hardware pass receives no reference pixels.
        $software=@('-v','error','-nostdin','-xerror','-hwaccel','none','-threads','2','-c:v',$Codec)+$inputArgs+
            @('-frames:v',[string]($ExpectedFrames+1),'-fps_mode','passthrough','-enc_time_base:v','demux','-pix_fmt',$PixelFormat,'-c:v','rawvideo','-threads:v','1','-f','framehash','-hash','sha256',$reference)
        [void](Invoke-Phase0Tool $ff $software 180000)
        $hashes=@(foreach($line in [IO.File]::ReadLines($reference)) {
            if($line -match '^\s*0,.*,\s*([a-fA-F0-9]{64})$') {$Matches[1].ToLowerInvariant()}
        })
        if($hashes.Count -ne $ExpectedFrames){throw 'Software reference frame count differs from specified expectation.'}
        $extract=@('-v','error','-xerror','-nostdin')+$inputArgs+@('-c:v','copy','-bsf:v',($Codec+'_mp4toannexb'),'-f',$Codec,$elementary)
        [void](Invoke-Phase0Tool $ff $extract 180000)
        $packetList=Join-Path $dir 'packets.framehash'
        $packetSizes=Join-Path $dir 'access-unit-sizes.txt'
        $indexArgs=@('-v','error','-xerror','-nostdin')+$inputArgs+@('-c:v','copy','-bsf:v',($Codec+'_mp4toannexb'),'-f','framehash',$packetList)
        [void](Invoke-Phase0Tool $ff $indexArgs 180000)
        $sizes=@(foreach($line in [IO.File]::ReadLines($packetList)){
            if($line -match '^#tb 0:\s*(\d+)/(\d+)$'){$tick=90000.0*[long]$Matches[1]/[long]$Matches[2]}
            if($line -match '^\s*0,\s*(-?\d+),\s*(-?\d+),\s*\d+,\s*(\d+),'){
                if(!$tick -or [long]$Matches[3] -gt 8MB){throw 'Invalid packet clock or access unit.'}
                $dts=[long][math]::Round([long]$Matches[1]*$tick);$pts=[long][math]::Round([long]$Matches[2]*$tick)
                "$($Matches[3]) $pts $dts"
            }
        })
        if(!$sizes.Count -or $sizes.Count -gt 10000){throw 'Invalid compressed packet count.'}
        [IO.File]::WriteAllLines($packetSizes,[string[]]$sizes)
        $bitstreamHash=(Get-FileHash -LiteralPath $elementary).Hash
        $shortCodec=if($Codec -eq 'h264'){'avc'}else{'hevc'}
        $argsForRun=@{Binary=$Binary;BinarySha256=$BinarySha256;EnvironmentRecord=$EnvironmentRecord;PrivateDirectory=$dir}
        if($CompareStaticOverlay){$argsForRun.SourceSha256=$sourceHash}
        $observations=[ordered]@{}
        foreach($mode in 'observe','hash') {
            $argsForProbe=@($AdapterLuid,$shortCodec,$elementary,$packetSizes,[string]$ExpectedFrames,$mode)
            $path=& (Join-Path $PSScriptRoot 'Invoke-NativeProbe.ps1') @argsForRun -ProbeArguments $argsForProbe
            $observations[$mode]=$path
            $actual=([IO.File]::ReadAllText($path)|ConvertFrom-Json).result
            if($actual.status -ne 'PASS' -and !$actual.completedWithCorruptionFlags){break}
        }
        $matchCount=0
        $comparison=$null
        if ($observations.hash) {
            $comparison=& (Join-Path $PSScriptRoot 'Compare-VplFrames.ps1') -Reference $reference -NativeReport $observations.hash -ExpectedFrames $ExpectedFrames
            $matchCount=$comparison.matched
        }
        $expectedDxgi=switch($PixelFormat){'yuv422p10le'{108;109} 'yuv420p10le'{104} 'yuv420p'{103}}
        $observed=([IO.File]::ReadAllText($observations.observe)|ConvertFrom-Json).result
        $consistent=$observed.status -eq 'PASS' -and $observed.decodedFrames -eq $ExpectedFrames -and $observed.drained -and
            $observed.applicationReadMaps -eq 0 -and $observed.surface.adapterLuid -eq $AdapterLuid -and
            $observed.surface.vpl.crop[2] -eq $video.width -and $observed.surface.vpl.crop[3] -eq $video.height -and
            $observed.surface.dxgiFormat -in $expectedDxgi -and $actual.surface.dxgiFormat -eq $observed.surface.dxgiFormat -and
            $actual.surface.adapterLuid -eq $AdapterLuid -and $actual.applicationReadMaps -eq $ExpectedFrames
        $ok=$consistent -and $actual.status -eq 'PASS' -and $comparison.exact -and $comparison.timingPass
        $reason=$actual.reason
        $outcome=if($ok){'hw_decode_only'}elseif($observed.status -eq 'PASS'){'unknown'}
            elseif(!$observed.implementation){'not_exposed'}elseif($null -eq $observed.stages.header){'init_failed'}
            elseif($null -eq $observed.stages.init){'query_rejected'}elseif($observed.stages.init -ne 0){'init_failed'}else{'decode_failed'}
        if(!$ok -and !$reason){$reason="Frame or surface comparison failed. $matchCount of $ExpectedFrames frame hashes matched."}
        $renderStatus='NOT_TESTED'
        $renderReason=$null
        $renderPixelsStatus='NOT_TESTED'
        $rgbReport=$null
        if($Present -or $CompareVariableRefresh -or $CompareStaticOverlay){
            $renderStatus='BLOCKED'
            $renderReason='Strict source decode and complete progressive SDR input are required.'
            $knownConflict=$video.color_range -ne 'tv' -or $video.color_space -ne 'bt709' -or $video.field_order -ne 'progressive' -or
                ($video.color_primaries -and $video.color_primaries -notin 'unknown','bt709') -or
                ($video.color_transfer -and $video.color_transfer -notin 'unknown','bt709')
            $pixelControl=$sourceKind -eq 'synthetic' -and $ExpectedFrames -eq 16 -and $video.width -eq 384 -and $video.height -eq 64
            if($ok -and !$knownConflict){
                $modes=@('present')
                if($pixelControl){$modes+=@('present-repeat','present-check')}
                foreach($key in $modes){
                    $mode=if($key -eq 'present-repeat'){'present'}else{$key}
                    $argsForProbe=@($AdapterLuid,$shortCodec,$elementary,$packetSizes,[string]$ExpectedFrames,$mode)
                    $path=& (Join-Path $PSScriptRoot 'Invoke-NativeProbe.ps1') @argsForRun -ProbeArguments $argsForProbe
                    $observations[$key]=$path
                    $run=([IO.File]::ReadAllText($path)|ConvertFrom-Json).result
                    $renderStatus=$run.renderStatus
                    $renderReason=$run.reason
                    if($renderStatus -ne 'PASS'){break}
                }
                if($renderStatus -eq 'PASS' -and $observations['present-check']){
                    try{
                        $destination=Join-Path $dir 'sdr-pixels.json'
                        $renderPixelsStatus=Write-SdrPixelVerdict $observations['present-check'] $destination $fm.DirectoryName
                        $rgbReport=$destination
                    }catch{
                        $renderPixelsStatus='BLOCKED'
                        $renderReason='Independent RGB check could not finish: '+$_.Exception.Message
                    }
                }
            }
        }
        if($CompareVariableRefresh){
            $trial=[ordered]@{submissionStatus='BLOCKED';renderPixelsStatus='NOT_TESTED';reason=$null;activePanelVrr=$null;
                comparableSubmissionTimingStatus='BLOCKED';comparableSubmissionTimingReason='Both independently verified ordinary runs are required.';
                baselineEvidence=$observations['present'];evidence=[ordered]@{};renderPixelsEvidence=$null}
            if(!$ok -or $knownConflict){
                $trial.reason='Strict source decode and complete progressive SDR input are required.'
            }else{
                $modes=@('present-vrr')
                if($pixelControl){$modes+='present-vrr-check'}
                foreach($mode in $modes){
                    $isCapture=$mode -eq 'present-vrr-check'
                    $statusField=if($isCapture){'renderPixelsStatus'}else{'submissionStatus'}
                    try{
                        $argsForProbe=@($AdapterLuid,$shortCodec,$elementary,$packetSizes,[string]$ExpectedFrames,$mode)
                        $path=& (Join-Path $PSScriptRoot 'Invoke-NativeProbe.ps1') @argsForRun -ProbeArguments $argsForProbe
                        $trial.evidence[$mode]=$path
                        $receipt=[IO.File]::ReadAllText($path)|ConvertFrom-Json
                        if($receipt.result.renderStatus -cin 'SKIPPED','BLOCKED','FAIL'){
                            $trial[$statusField]=$receipt.result.renderStatus
                            $trial.reason=if($receipt.result.reason){$receipt.result.reason}else{"Native $mode returned $($trial[$statusField])."}
                            break
                        }
                        Assert-PresentationSubmission $receipt $ExpectedFrames 'allow-tearing' $actual.timestamps90k
                        if(!$isCapture){
                            $trial.submissionStatus='PASS'
                            try{
                                if(!$trial.baselineEvidence){throw 'Missing synchronized baseline receipt.'}
                                $baseline=[IO.File]::ReadAllText($trial.baselineEvidence)|ConvertFrom-Json
                                Assert-MatchedSubmissionTiming $baseline $receipt $ExpectedFrames $actual.timestamps90k
                                $trial.comparableSubmissionTimingStatus='PASS'
                                $trial.comparableSubmissionTimingReason=$null
                            }catch{$trial.comparableSubmissionTimingReason=$_.Exception.Message}
                            continue
                        }
                        $destination=Join-Path $dir 'sdr-pixels-vrr.json'
                        $trial.renderPixelsStatus=Write-SdrPixelVerdict $path $destination $fm.DirectoryName
                        $trial.renderPixelsEvidence=$destination
                        if($trial.renderPixelsStatus -ne 'PASS'){$trial.reason='See the independent RGB verdict.'}
                    }catch{
                        $trial[$statusField]='BLOCKED'
                        $trial.reason=$_.Exception.Message
                        break
                    }
                }
            }
        }
        $report=[ordered]@{schemaVersion=1;private=$true;sampleId=$SampleId;source=$sourceKind;sourceSha256=$sourceHash;streamIndex=$StreamIndex;observedStream=$video;
            sourcePixelFormat=$PixelFormat;codec=$Codec;elementarySha256=$bitstreamHash;packetConversion='Stream copy to Annex B with packet boundaries and demuxed presentation/decode timestamps rescaled to 90 kHz';
            reference=$reference;referenceRule='Exact SHA-256 of every visible planar frame in order';expectedFrames=$ExpectedFrames;
            matchedFrames=$matchCount; pixelComparison=$comparison; ordinaryAndValidation=$observations;requestedLuid=$AdapterLuid;
            clockOrigin='FFmpeg demux presentation timeline in both passes, tolerance one 90 kHz tick';
            outcome=$outcome;status=$(if($ok){'PASS'}else{'FAIL'}); reason=$reason;
            sourcePtsStatus=$(if(!$observations.hash){'NOT_TESTED'}elseif($comparison.timingPass){'PASS'}else{'FAIL'});renderStatus=$renderStatus;renderReason=$renderReason;renderPixelsStatus=$renderPixelsStatus;renderPixelsEvidence=$rgbReport;powerStatus='NOT_TESTED'}
        if($CompareVariableRefresh){$report.variableRefreshTrial=$trial}
        if($CompareStaticOverlay){
            $eligible=$ok -and !$knownConflict -and $pixelControl -and $renderStatus -ceq 'PASS' -and $renderPixelsStatus -ceq 'PASS'
            $report.staticOverlayTrial=& (Join-Path $PSScriptRoot 'Compare-StaticOverlay.ps1') -Eligible $eligible `
                -RunArguments $argsForRun -CommonArguments @($AdapterLuid,$shortCodec,$elementary,$packetSizes,[string]$ExpectedFrames) `
                -BaselinePath $observations['present'] -SourceSha256 $sourceHash -Pts $observed.timestamps90k `
                -FixtureDirectory $fm.DirectoryName -SampleId $SampleId -BinDirectory $BinDirectory
        }
        $out=Join-Path $dir 'validation.json'
        Write-Phase0Json $out $report
        $out
    } finally {
        if($elementary -and [IO.File]::Exists($elementary)) { [IO.File]::Delete($elementary) }
        $lock.Dispose()
    }
} finally {foreach($h in $tools.Values){$h.Dispose()}}
