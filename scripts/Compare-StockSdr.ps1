#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$NativeValidation,
    [Parameter(Mandatory)][string]$StockResults,
    [Parameter(Mandatory)][string]$FixtureDirectory,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Phase0.Common.ps1')
. (Join-Path $PSScriptRoot 'StockSdrReference.ps1')

function Read-SdrJson([IO.FileInfo]$File) {
    if($File.Length -gt 4MB){throw 'Oversized SDR evidence.'}
    [IO.File]::ReadAllText($File.FullName) | ConvertFrom-Json
}
function Read-Timestamp($Value) {
    if($Value -isnot [int] -and $Value -isnot [long] -and $Value -isnot [double] -and $Value -isnot [decimal]){
        throw 'Missing or nonnumeric presentation timestamp.'
    }
    return [decimal]$Value
}
function Test-SdrInteger($Value,[long]$Expected) {
    ($Value -is [int] -or $Value -is [long]) -and $Value -eq $Expected
}
function Test-SdrLayout($Value,[int[]]$Expected) {
    if($Value -isnot [array] -or $Value.Count -ne $Expected.Count){return $false}
    for($i=0;$i -lt $Expected.Count;$i++){
        if(!(Test-SdrInteger $Value[$i] $Expected[$i])){return $false}
    }
    return $true
}
function Get-SdrChild([IO.DirectoryInfo]$Directory,[string]$RecordedPath) {
    $file=Get-Phase0LocalItem $RecordedPath
    if(!$file.FullName.StartsWith(($Directory.FullName+'\'),[StringComparison]::OrdinalIgnoreCase)){
        throw 'Evidence file is outside its run directory.'
    }
    return $file
}

function Compare-StockMode($Row) {
    $requested=$Row.requested
    if($requested -cnotin 'no','d3d11va','d3d11va-copy','qsv','qsv-copy' -or $Row.sourceSha256 -ine $sourceHash -or
       ![object]::Equals($Row.timedOut,$false) -or !(Test-SdrInteger $Row.exitCode 0) -or $Row.frames.Count -ne 16){
        throw 'Stock run did not finish with sixteen frames on the selected source.'
    }
    $dir=Get-Phase0LocalItem (Join-Path $stockFile.DirectoryName ($id+'_'+$requested)) -Directory
    $logFile=Get-SdrChild $dir $Row.log
    if($logFile.Name -cne 'mpv.log' -or $logFile.Length -gt 4MB){throw 'Invalid stock log.'}
    $optionNames=@($Row.arguments | Where-Object {$_ -like '--*'} | ForEach-Object {($_ -split '=',2)[0]})
    if($optionNames.Count -ne @($optionNames|Select-Object -Unique).Count){throw 'Conflicting stock options.'}
    foreach($option in '--no-config','--load-scripts=no','--vo=gpu-next','--gpu-api=d3d11','--gpu-context=d3d11',
            '--geometry=384x64','--video-unscaled=yes','--hidpi-window-scale=no','--osd-level=0','--sub=no',
            '--dither-depth=no',('--hwdec='+$requested),('--script='+$observer.FullName),('--log-file='+$logFile.FullName)){
        if($Row.arguments -cnotcontains $option){throw "Stock evidence is missing option $option"}
    }
    if($Row.arguments[-2] -cne '--' -or $Row.arguments[-1] -ine $clip.FullName){throw 'Stock source argument differs.'}
    $logGuard=$logFile.OpenRead()
    try{
        $logHash=(Get-FileHash -InputStream $logGuard).Hash
        $lines=[IO.File]::ReadAllLines($logFile.FullName)
        $argvText="'"+($Row.arguments -join "' '")+"'"
        $argvLines=@($lines -cmatch '\[v\]\[cplayer\] Command line options: ')
        $versionPattern='\[v\]\[cplayer\] mpv '+[regex]::Escape($pin.version)+' Copyright'
        if(!($lines -cmatch $versionPattern) -or $argvLines.Count -ne 1 -or
           !$argvLines[0].EndsWith($argvText,[StringComparison]::Ordinal)){throw 'Stock runtime version or recorded command line differs from its log.'}
        if(!($lines -cmatch "\[vo/gpu-next/d3d11\] Initializing GPU context 'd3d11'") -or
           !($lines -cmatch '\[vo/gpu-next\] Window size: 384x64 \(Borders: l=0 t=0 r=0 b=0\)')){
            throw 'Live D3D11 context and source-sized viewport not established.'
        }
        $events=@(foreach($line in $lines){
            if($line -cmatch '^\[[^\]]+\]\[i\]\[window_check\] RGB_CHECK (\{.*\})$'){ $Matches[1]|ConvertFrom-Json }
        })
        $g22=[bool]($lines -cmatch '\[vo/gpu-next/d3d11\] Swapchain successfully configured to color space RGB_FULL_G22_NONE_P709')
    }finally{$logGuard.Dispose()}
    if($events.Count -ne 16){throw 'Expected exactly sixteen stock observer events.'}

    $points=[object[]]::new(16)
    $timeErrors=0
    $maxDifference=0
    $differentSites=0
    $differentFlatSites=0
    $imageHashes=@()
    $sha=[Security.Cryptography.SHA256]::Create()
    try{
        for($f=0;$f -lt 16;$f++){
            $event=$events[$f]
            $saved=$Row.frames[$f]
            $marker=$f -bor ($f -shl 20) # frames 0..15 have a single low index nibble
            if(!(Test-SdrInteger $event.index $f) -or !(Test-SdrInteger $saved.i $f) -or
               $event.mode -cne $requested -or $saved.mode -cne $event.mode -or $event.vo -cne 'gpu-next' -or
               $saved.vo -cne $event.vo -or !(Test-SdrInteger $saved.size 73728) -or !(Test-SdrInteger $event.size 73728) -or
               !(Test-SdrInteger $event.marker $marker) -or !(Test-SdrInteger $saved.marker $marker)){
                throw 'Stock frame identity, layout or decoder evidence disagrees.'
            }
            $seconds=Read-Timestamp $event.pts
            if($seconds -ne (Read-Timestamp $saved.pts)){throw 'Stock receipt and log timestamps disagree.'}
            if([Math]::Abs($seconds*90000-$reference.pts90k[$f]) -gt 1){$timeErrors++}
            $image=Get-Phase0LocalItem (Join-Path $dir.FullName ('frame-{0:d2}.bgr' -f $f))
            if($image.Length -ne 73728){throw 'Stock packed BGR raster has an invalid length.'}
            $bytes=[IO.File]::ReadAllBytes($image.FullName)
            $hash=[BitConverter]::ToString($sha.ComputeHash($bytes)).Replace('-','')
            if($hash -ine $saved.sha256 -or $bytes.Length -ne 73728){throw 'Stock packed BGR raster digest or size differs.'}
            $imageHashes+=$hash
            $samples=[object[]]::new(26)
            for($site=0;$site -lt 26;$site++){
                $ref=$reference.frames[$f][$site]
                $offset=3*(384*$ref.y+$ref.x)
                $rgb=@($ref.x,$ref.y,$bytes[$offset+2],$bytes[$offset+1],$bytes[$offset])
                $samples[$site]=$rgb
                $diff=0
                for($c=2;$c -le 4;$c++){
                    $diff=[Math]::Max($diff,[Math]::Abs([int]$rgb[$c]-[int]$present.rgbSamples[$f][$site][$c]))
                }
                $maxDifference=[Math]::Max($maxDifference,$diff)
                if($diff -gt 0){$differentSites++;if($ref.flat){$differentFlatSites++}}
            }
            $points[$f]=$samples
        }
    }finally{$sha.Dispose()}
    $score=Measure-StockSdrSamples $points $reference $fixture.pixelFormat
    return [ordered]@{
        requested=$requested;observed=$events[0].mode;status=$(if($timeErrors){'FAIL'}else{$score.status})
        capture='mpv screenshot-raw window bgr0, observer packed BGR24';storedStride=1152
        captureStride='Observer checked at least 1536 bytes and stripped source padding; exact stride not retained'
        viewport=@(384,64);vo='gpu-next';gpuContext='d3d11';swapchainReportedG22P709=$g22
        screenshotTransfer='unknown';ordinaryFrameTransfers='unknown';logSha256=$logHash;frameSha256=$imageHashes
        ptsErrors=$timeErrors;referenceScore=$score
        stockToNative=@{sites=416;differentSites=$differentSites;differentFlatSites=$differentFlatSites;maxChannelDifference=$maxDifference}
    }
}

$nativeFile=Get-Phase0LocalItem $NativeValidation
$stockFile=Get-Phase0LocalItem $StockResults
$fixtureRoot=Get-Phase0LocalItem $FixtureDirectory -Directory
$manifestFile=Get-Phase0LocalItem (Join-Path $fixtureRoot.FullName 'fixtures.json')
$locks=[Collections.Generic.List[IO.FileStream]]::new()
$tools=@{}
try{
    foreach($file in $nativeFile,$stockFile,$manifestFile){$locks.Add($file.OpenRead())}
    $native=Read-SdrJson $nativeFile
    $stock=Read-SdrJson $stockFile
    $manifest=Read-SdrJson $manifestFile
    $id=$native.sampleId
    if($native.source -cne 'synthetic' -or $native.renderPixelsStatus -cne 'PASS' -or
       $native.status -cne 'PASS' -or !(Test-SdrInteger $native.streamIndex 0) -or
       $id -cnotin 'avc422-long','avc422-intra','hevc422-long','avc420-long','hevc420-long' -or
       $manifest.source -cne 'synthetic' -or $stock.fixtureManifest -ine $manifestFile.FullName){
        throw 'Expected accepted native SDR evidence and the matching generated fixture manifest.'
    }
    $choices=@($manifest.samples|Where-Object id -ceq $id)
    if($choices.Count -ne 1 -or $choices[0].file -cne ($id+'.mp4') -or $choices[0].source -cne 'synthetic'){throw 'Ambiguous generated fixture.'}
    $fixture=$choices[0]
    $clip=Get-Phase0LocalItem (Join-Path $fixtureRoot.FullName $fixture.file)
    if($clip.Length -gt 16MB){throw 'Oversized generated source.'}
    $clipGuard=$clip.OpenRead()
    $locks.Add($clipGuard)
    $sourceHash=(Get-FileHash -InputStream $clipGuard).Hash
    if($sourceHash -ine $native.sourceSha256 -or $sourceHash -ine $fixture.sha256){throw 'Generated source binding differs.'}
    $pin=Get-Content -Raw -LiteralPath (Join-Path $PSScriptRoot 'stock-mpv-lock.json')|ConvertFrom-Json
    $observer=Get-Phase0LocalItem (Join-Path $stockFile.DirectoryName 'window-check.lua')
    $observerGuard=$observer.OpenRead()
    $locks.Add($observerGuard)
    # This observer wrote source-sized RGB_CHECK records and removed BGR0 padding row by row.
    if($stock.mpvSha256 -ine $pin.exeSha256 -or $stock.observerSha256 -ine 'B1B5AABE05F45DF50FA1DAAD754236A1E8338ECA2B1ED7E27E3AD4CFE6490C73' -or
       (Get-FileHash -InputStream $observerGuard).Hash -ine $stock.observerSha256){throw 'Stock binary or observer binding differs.'}

    $captureFile=Get-SdrChild $nativeFile.Directory $native.ordinaryAndValidation.'present-check'
    $locks.Add($captureFile.OpenRead())
    $record=Read-SdrJson $captureFile
    $hashFile=Get-SdrChild $nativeFile.Directory $native.ordinaryAndValidation.hash
    $locks.Add($hashFile.OpenRead())
    $decodeRecord=Read-SdrJson $hashFile
    $result=$record.result
    $present=$result.presentation
    $nativeCodec=if($fixture.codec -ceq 'h264'){'avc'}else{'hevc'}
    if($record.probeSha256 -notmatch '^[0-9a-fA-F]{64}$' -or $decodeRecord.probeSha256 -ine $record.probeSha256 -or
       $record.environmentSha256 -notmatch '^[0-9a-fA-F]{64}$' -or $decodeRecord.environmentSha256 -ine $record.environmentSha256 -or
       $decodeRecord.arguments[5] -cne 'hash' -or $decodeRecord.result.status -cne 'PASS' -or
       (($decodeRecord.arguments[0..4] -join '|') -cne ($record.arguments[0..4] -join '|')) -or
       !(Test-SdrInteger $record.exitCode 0) -or $record.arguments[1] -cne $nativeCodec -or
       $record.arguments.Count -ne 6 -or $record.arguments[5] -cne 'present-check' -or $record.arguments[4] -cne '16' -or
       $result.status -cne 'PASS' -or ![object]::Equals($result.strictHardware,$true) -or ![object]::Equals($result.drained,$true) -or
       !(Test-SdrInteger $result.decodedFrames 16) -or
       !(Test-SdrLayout $present.size @(384,64)) -or !(Test-SdrLayout $present.sourceRect @(0,0,384,64)) -or
       !(Test-SdrLayout $present.destinationRect @(0,0,384,64)) -or $present.outputFormat -cne 'B8G8R8A8_UNORM' -or
       $present.inputColor -cne 'YCBCR_STUDIO_G22_LEFT_P709' -or $present.outputColor -cne 'RGB_FULL_G22_NONE_P709' -or
       !(Test-SdrInteger $present.validationCopies 16) -or !(Test-SdrInteger $present.validationMaps 16) -or
       !(Test-SdrInteger $present.blits 16) -or !(Test-SdrInteger $present.acceptedPresents 16) -or
       $result.timestamps90k.Count -ne 16){throw 'Incomplete native present-check.'}
    # The producer removes its transient elementary stream and packet index after the run.
    if($record.arguments[2] -ine (Join-Path $nativeFile.DirectoryName ('input.'+$fixture.codec)) -or
       $record.arguments[3] -ine (Join-Path $nativeFile.DirectoryName 'access-unit-sizes.txt')){
        throw 'Native receipt references an unexpected stream or packet index.'
    }
    $tools=Open-Phase0Tools $BinDirectory
    $run=New-Phase0Run $PrivateDirectory 'stock-native-sdr'
    # Independently bind the Annex B bytes named by the native process to this exact MP4.
    $annex=Join-Path $run 'source.annexb'
    try{
        $codec=$fixture.codec
        if($codec -cnotin 'h264','hevc'){throw 'Unsupported synthetic video codec.'}
        [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-v','error','-xerror','-nostdin','-protocol_whitelist','file',
            '-f','mov','-i',$clip.FullName,'-map','0:v:0','-an','-sn','-dn','-c:v','copy','-bsf:v',($codec+'_mp4toannexb'),'-f',$codec,$annex))
        if((Get-FileHash -LiteralPath $annex).Hash -ine $native.elementarySha256){throw 'Native input differs from a fresh conversion of the selected track.'}
    }finally{if([IO.File]::Exists($annex)){[IO.File]::Delete($annex)}}
    $reference=Read-StockSdrReference $clip $fixture $tools $run
    $nativeScore=Measure-StockSdrSamples $present.rgbSamples $reference $fixture.pixelFormat
    $nativePtsErrors=0
    for($f=0;$f -lt 16;$f++){
        if([Math]::Abs((Read-Timestamp $result.timestamps90k[$f])-$reference.pts90k[$f]) -gt 1){$nativePtsErrors++}
    }
    $rows=@($stock.results|Where-Object id -ceq $id)
    if(!$rows.Count -or $rows.Count -gt 5 -or @($rows.requested|Select-Object -Unique).Count -ne $rows.Count){throw 'Ambiguous stock mode list.'}
    # Capture groups retained by this version of the observer on the original diagnostic runner.
    $expectedModes=@('no','qsv-copy')
    if($fixture.pixelFormat -cne 'yuv422p10le'){$expectedModes+=@('d3d11va','d3d11va-copy')}
    $comparisons=@(foreach($row in $rows){
        try{Compare-StockMode $row}
        catch{[ordered]@{requested=$row.requested;status='BLOCKED';reason=$_.Exception.Message}}
    }
    foreach($mode in $expectedModes){
        if($mode -cnotin $rows.requested){[ordered]@{requested=$mode;status='BLOCKED';reason='Expected capture group is missing from the stock window results.'}}
    })
    $status=if($nativeScore.status -eq 'FAIL' -or $nativePtsErrors -or @($comparisons|Where-Object {$_['status'] -eq 'FAIL'}).Count){'FAIL'}
            elseif($nativeScore.status -ne 'PASS' -or @($comparisons|Where-Object {$_['status'] -ne 'PASS'}).Count){'BLOCKED'}else{'PASS'}
    $out=Join-Path $run 'comparison.json'
    Write-Phase0Json $out ([ordered]@{
        test='HW-004-STOCK-SDR-COMPARISON';private=$true;status=$status;sampleId=$id;sourceSha256=$sourceHash
        trackIndex=$reference.streamIndex;timeBase=$reference.timeBase;referencePts90k=$reference.pts90k
        native=@{capture='D3D11 video processor back buffer before compositor';score=$nativeScore;ptsErrors=$nativePtsErrors;
            probeSha256=$record.probeSha256;captureSha256=(Get-FileHash $captureFile.FullName).Hash;decodeHashReceiptSha256=(Get-FileHash $hashFile.FullName).Hash;
            validationSha256=(Get-FileHash $nativeFile.FullName).Hash}
        stock=@{mpvSha256=$stock.mpvSha256;observerSha256=$stock.observerSha256;resultsSha256=(Get-FileHash $stockFile.FullName).Hash;modes=$comparisons}
        harnessSha256=(Get-FileHash $PSCommandPath).Hash;oracleSha256=(Get-FileHash (Join-Path $PSScriptRoot 'StockSdrReference.ps1')).Hash
    })
    $out
}finally{
    foreach($handle in $tools.Values){$handle.Dispose()}
    foreach($handle in $locks){$handle.Dispose()}
}
