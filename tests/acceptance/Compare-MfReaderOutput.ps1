#requires -Version 5.1
param(
    [Parameter(Mandatory)][string]$NativeReport,
    [Parameter(Mandatory)][string]$Reference,
    [Parameter(Mandatory)][string]$ClipPath,
    [Parameter(Mandatory)][string]$SampleId,
    [Parameter(Mandatory)][string]$SourceSha256,
    [Parameter(Mandatory)][string]$SourcePixelFormat,
    [Parameter(Mandatory)][ValidateSet('NV12','P010','Y210','Y216')][string]$RequestedFormat,
    [Parameter(Mandatory)][string]$BinarySha256,
    [string]$ReferenceSha256,
    [string]$ExpectedDecoderClsid
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')

# A well-formed contradictory observation fails. Missing/malformed evidence blocks the affected check.
function Require-Evidence([bool]$Available,[string]$Reason){if(!$Available){throw $Reason}}
function Compare-Evidence([bool]$MatchesExpected,[string]$Reason){
    if(!$MatchesExpected){throw [IO.InvalidDataException]::new($Reason)}
}
function Check-Integer($Value,[long]$Expected,[string]$Name){
    Require-Evidence ($Value -is [int] -or $Value -is [long]) "Missing or malformed $Name."
    Compare-Evidence ($Value -eq $Expected) "$Name was $Value, expected $Expected."
}
function Check-String($Value,[string]$Expected,[string]$Name){
    Require-Evidence ($Value -is [string] -and ![string]::IsNullOrWhiteSpace($Value)) "Missing or malformed $Name."
    Compare-Evidence ($Value -ieq $Expected) "Unexpected $Name."
}
function Check-Bool($Value,[bool]$Expected,[string]$Name){
    Require-Evidence ($Value -is [bool]) "Missing or malformed $Name."
    Compare-Evidence ($Value -eq $Expected) "Unexpected $Name."
}
function Check-Array($Value,[int]$Size,[string]$Name){
    Require-Evidence ($Value -is [array]) "Missing or malformed $Name."
    Compare-Evidence ($Value.Count -eq $Size) "$Name had $($Value.Count) entries, expected $Size."
}
function Test-Digest($Value){return $Value -is [string] -and $Value -cmatch '\A[0-9A-Fa-f]{64}\z'}
function Check-OutputType($Type){
    Check-Integer $Type.width 384 'decoded width'
    Check-Integer $Type.height 64 'decoded height'
    Check-String $Type.format $RequestedFormat 'negotiated output'
    $fourcc=[bitconverter]::ToUInt32([Text.Encoding]::ASCII.GetBytes($RequestedFormat),0).ToString('X8')
    Check-String $Type.subtype ("{"+$fourcc+"-0000-0010-8000-00AA00389B71}") 'output subtype GUID'
    Check-Array $Type.crop 4 'visible rectangle'
    $bounds=@(0,0,384,64)
    for($j=0;$j -lt 4;$j++){Check-Integer $Type.crop[$j] $bounds[$j] 'visible rectangle coordinate'}
}
function Measure-Check([string]$Field,[scriptblock]$Work){
    try{& $Work; $answer[$Field]='PASS'}
    catch [IO.InvalidDataException]{$answer[$Field]='FAIL';$answer.reasons[$Field]=$_.Exception.Message}
    catch{$answer[$Field]='BLOCKED';$answer.reasons[$Field]=$_.Exception.Message}
}

function Read-Reference([string]$Path){
    $file=Get-Phase0LocalItem $Path
    Require-Evidence ($file.Length -lt 1MB) 'Software reference exceeds one MiB.'
    $digest=(Get-FileHash -LiteralPath $file.FullName).Hash
    if($ReferenceSha256){Check-String $digest $ReferenceSha256 'frozen reference digest'}
    $answer.referenceSha256=$digest
    $rows=[Collections.Generic.List[object]]::new()
    $scale=$null
    $lines=[IO.File]::ReadAllLines($file.FullName)
    foreach($header in '#format: frame checksums','#hash: SHA256','#dimensions 0: 384x64','#media_type 0: video','#codec_id 0: rawvideo'){
        Require-Evidence (@($lines|Where-Object {$_ -ceq $header}).Count -eq 1) "Missing or duplicate reference header $header."
    }
    foreach($line in $lines){
        if($line -cmatch '^#tb 0:\s*(\d{1,9})/(\d{1,9})$'){
            Require-Evidence ($null -eq $scale -and [long]$Matches[1] -gt 0 -and [long]$Matches[2] -gt 0) 'Invalid reference time base.'
            $scale=@([decimal]$Matches[1],[decimal]$Matches[2])
        }elseif($line -and !$line.StartsWith('#')){
            Require-Evidence ($null -ne $scale -and $line -cmatch '^\s*0,\s*-?\d{1,15},\s*(-?\d{1,15}),\s*\d{1,15},\s*(\d{1,10}),\s*([0-9a-fA-F]{64})$') 'Malformed software frame row.'
            $pts=[decimal]$Matches[1];$size=[long]$Matches[2];$hash=$Matches[3]
            Compare-Evidence ($size -eq $sourceBytes) 'Reference sample size differs from the declared source precision.'
            $index=$rows.Count
            Compare-Evidence ($index -lt 16 -and $pts*$scale[0]*30000 -eq [decimal]($index*1001)*$scale[1]) 'Software reference PTS differs from the generated timeline.'
            $rows.Add([pscustomobject]@{hash=$hash;pts=$pts})
        }
    }
    Require-Evidence ($rows.Count -eq 16) 'The software reference needs all 16 frames.'
    return [pscustomobject]@{rows=$rows;num=$scale[0];den=$scale[1]}
}

$answer=[ordered]@{test='HW-002b-WINDOWS-OUTPUT';sampleId=$SampleId;requestedFormat=$RequestedFormat;
    status='BLOCKED';receiptStatus='BLOCKED';decodeStatus='NOT_TESTED';storageStatus='NOT_TESTED';
    decoderAttributionStatus='NOT_TESTED';sourceFidelityStatus='NOT_TESTED';timingStatus='NOT_TESTED';
    accelerationStatus='NOT_TESTED';relativeTimingStatus='NOT_TESTED';firstOffset100ns=$null;matchedRelativeTimestamps=0;
    timingTolerance100ns=$null;matchedWithin100ns=0;
    matchedFrames=0;matchedTimestamps=0;decodedFrames=$null;decoderClsid=$null;observedDecoderModule=$null;
    nativeStatus=$null;nativeStage=$null;nativeHresult=$null;outcome='unverified';samplesReturned=$null;initialFormat=$null;lastObservedFormat=$null;
    referenceSha256=$null;reason=$null;reasons=[ordered]@{}}
try{
    $spec=[IO.File]::ReadAllText((Get-Phase0LocalItem (Join-Path $PSScriptRoot '../../tools/testmedia/fixtures.json')).FullName)|ConvertFrom-Json
    $fixture=@($spec.samples|Where-Object id -ceq $SampleId)
    Require-Evidence ($fixture.Count -eq 1) 'Unknown generated fixture.'
    $fixture=$fixture[0]
    Check-String $SourcePixelFormat $fixture.pixelFormat 'generated source pixel format'
    $sourceBytes=switch($SourcePixelFormat){'yuv420p'{36864};'yuv420p10le'{73728};'yuv422p10le'{98304};default{throw 'Unknown source precision.'}}
    $matchingFormats=switch($SourcePixelFormat){'yuv420p'{'NV12'};'yuv420p10le'{'P010'};'yuv422p10le'{'Y210';'Y216'}}
    $stride=switch($RequestedFormat){'NV12'{384};'P010'{768};default{1536}}
    $packedBytes=if($stride -eq 1536){98304}else{96*$stride}
    $clip=Get-Phase0LocalItem $ClipPath
    Require-Evidence ($clip.Length -gt 0 -and $clip.Length -le 16MB -and $clip.Name -ceq ($SampleId+'.mp4')) 'Invalid generated input.'
    Require-Evidence ((Test-Digest $BinarySha256) -and (Test-Digest $SourceSha256)) 'Expected build and source SHA-256 are required.'
    Check-String (Get-FileHash -LiteralPath $clip.FullName).Hash $SourceSha256 'locked source digest'
    $ref=Read-Reference $Reference
    $file=Get-Phase0LocalItem $NativeReport
    Require-Evidence ($file.Length -lt 4MB) 'Native envelope exceeds four MiB.'
    $rec=[IO.File]::ReadAllText($file.FullName)|ConvertFrom-Json
    Check-String $rec.probeSha256 $BinarySha256 'native executable digest'
    Check-String $rec.sourceSha256 $SourceSha256 'native source digest'
    Require-Evidence ((Test-Digest $rec.environmentSha256) -and $rec.machineAlias -is [string] -and ![string]::IsNullOrWhiteSpace($rec.machineAlias)) 'Missing native run provenance.'
    Check-Array $rec.arguments 4 'arguments'
    Check-String $rec.arguments[0] $clip.FullName 'command input file'
    Check-String $rec.arguments[1] $fixture.codec 'command codec'
    Check-String $rec.arguments[2] $RequestedFormat 'command output format'
    Check-String $rec.arguments[3] '16' 'command frame count'
    $r=$rec.result
    Require-Evidence ($r.status -is [string] -and $r.status -cin 'PASS','FAIL','BLOCKED','SKIPPED') 'Missing native verdict.'
    Check-String $r.requestedFormat $RequestedFormat 'native requested output format'
    Require-Evidence ($rec.exitCode -is [int] -or $rec.exitCode -is [long]) 'Missing native exit code.'
    $answer.nativeStatus=$r.status
    $answer.nativeStage=$r.stage
    $answer.nativeHresult=$r.hresult
    if($r.decodedFrames -is [int] -or $r.decodedFrames -is [long]){$answer.decodedFrames=$r.decodedFrames}
    if($r.samplesReturned -is [int] -or $r.samplesReturned -is [long]){$answer.samplesReturned=$r.samplesReturned}
    if($r.initialOutput.format -is [string]){$answer.initialFormat=$r.initialOutput.format}
    if($r.output.format -is [string]){$answer.lastObservedFormat=$r.output.format}
    $answer.receiptStatus='PASS'
    if($r.status -cne 'PASS'){
        Require-Evidence ($r.stage -is [string] -and $r.stage -and $r.reason -is [string] -and $r.reason) 'Failure lacks stage or reason.'
        Compare-Evidence ($rec.exitCode -ne 0) 'Native failure conflicts with the exit code.'
        if($r.stage -ceq 'SetCurrentMediaType'){
            Check-Integer $r.decodedFrames 0 'decoded count at media-type rejection'
            Check-Array $r.frames 0 'sample history at media-type rejection'
            Check-Array $r.reads 0 'read history at media-type rejection'
            if($null -ne $answer.samplesReturned){Check-Integer $r.samplesReturned 0 'returned samples at media-type rejection'}
            Check-Bool $r.drained $false 'EOS at media-type rejection'
            Check-String $r.input.codec $fixture.codec 'rejected stream codec'
            Check-Integer $r.input.streamIndex 0 'rejected stream index'
            Require-Evidence ($r.hresult -is [string] -and $r.hresult -imatch '^0x[89a-f][0-9a-f]{7}$') 'Missing failed HRESULT for SetCurrentMediaType.'
        }
        $answer.decodeStatus=$r.status;$answer.status=$r.status;$answer.reason=$r.reason
        $answer.outcome=if($r.stage -ceq 'SetCurrentMediaType' -and $r.hresult -ieq '0xc00d36b4'){'format_rejected'}
            elseif($r.stage -ceq 'SetCurrentMediaType' -and $r.hresult -ieq '0xc00d5212'){'codec_not_found'}
            elseif($answer.decodedFrames -is [int] -and $answer.decodedFrames -lt 16 -and $r.stage -ceq 'ReadSample'){'incomplete_decode'}else{'native_failure'}
        return [pscustomobject]$answer
    }
    Check-Integer $rec.exitCode 0 'successful process exit'
    foreach($key in 'hardwareTransforms','d3dManagerSupplied','videoProcessing','advancedVideoProcessing'){Check-Bool $r.settings.$key $false $key}
    foreach($key in 'dxvaDisabledRequested','convertersDisabled'){Check-Bool $r.settings.$key $true $key}
    Check-String $r.input.codec $fixture.codec 'native compressed input'
    Check-Integer $r.input.streamIndex 0 'selected video stream'
    Check-Integer $r.input.width 384 'native input width'
    Check-Integer $r.input.height 64 'native input height'
    $inputCode=if($fixture.codec -ceq 'h264'){'34363248'}else{'43564548'}
    Check-String $r.input.subtype ("{"+$inputCode+"-0000-0010-8000-00AA00389B71}") 'compressed subtype GUID'
    Measure-Check 'decodeStatus' {
        Check-Integer $r.decodedFrames 16 'decoded frame count'
        Check-Array $r.frames 16 'decoded sample records'
        if($null -ne $r.PSObject.Properties['initialOutput']){Check-OutputType $r.initialOutput}
        if($null -ne $r.PSObject.Properties['samplesReturned']){Check-Integer $r.samplesReturned 16 'number of nonempty samples returned'}
        Check-Bool $r.drained $true 'EOS drain'
        Check-String $r.stage 'complete' 'successful final stage'
        Require-Evidence ($r.reads -is [array] -and $r.reads.Count -gt 0 -and $r.reads.Count -le 128) 'Missing or unbounded read history.'
        $returned=0
        for($i=0;$i -lt $r.reads.Count;$i++){
            $read=$r.reads[$i]
            Check-Integer $read.stream 0 'returned stream'
            Require-Evidence (($read.flags -is [int] -or $read.flags -is [long]) -and $read.sample -is [bool]) 'Missing read flags or sample observation.'
            Compare-Evidence (($read.flags -band (-bnot 290)) -eq 0) 'Unexpected error or unhandled stream change.'
            Compare-Evidence (([bool]($read.flags -band 2)) -eq ($i -eq $r.reads.Count-1)) 'Premature or missing EOS in read history.'
            if($read.flags -band 32){
                Require-Evidence ($null -ne $read.currentOutput) 'Current media type changed without a new output-type observation.'
                Check-OutputType $read.currentOutput
            }
            if($read.sample){
                Compare-Evidence ($returned -lt 16) 'More than 16 samples were returned.'
                Require-Evidence ($read.pts100ns -is [int] -or $read.pts100ns -is [long]) 'Missing read timestamp.'
                Check-Integer $r.frames[$returned].pts100ns $read.pts100ns 'read/sample timestamp agreement'
                $returned++
            }
        }
        Check-Integer $returned 16 'read sample count'
        Check-OutputType $r.output
    }
    Measure-Check 'storageStatus' {
        Check-Array $r.frames 16 'sample backing observations'
        $locks=0
        foreach($frame in $r.frames){
            Check-String $frame.bufferType 'system-memory' 'actual sample backing'
            Check-String $frame.dxgiBufferHresult '0x80004002' 'DXGI buffer interface query'
            Require-Evidence ($frame.d3d9ServiceHresult -is [string]) 'Missing D3D9 buffer service query.'
            Compare-Evidence ($frame.d3d9ServiceHresult -iin '0x80004002','0xc00d36ba','0x80004001') 'D3D9 backing evidence is inconsistent with system memory.'
            Require-Evidence ($frame.layoutMethod -is [string]) 'Missing actual image layout method.'
            Compare-Evidence ($frame.layoutMethod -cin 'IMF2DBuffer::ContiguousCopyTo','IMFMediaBuffer::Lock packed rows') 'Unknown image layout.'
            if($frame.layoutMethod -ceq 'IMFMediaBuffer::Lock packed rows'){
                $locks++
                if($null -ne $r.output.defaultStride){Check-Integer $r.output.defaultStride $stride 'packed linear buffer pitch'}
            }
            Check-Integer $frame.packedStride $stride 'packed visible stride'
            Check-Integer $frame.bytes $packedBytes 'visible packed byte count'
        }
        Check-Integer $r.validationCopies 16 'explicit validation copies'
        Check-Integer $r.validationLocks $locks 'explicit linear locks'
    }
    Measure-Check 'decoderAttributionStatus' {
        Require-Evidence ($r.chainComplete -is [bool] -and $r.chainComplete) 'Full transform chain is required for attribution.'
        Require-Evidence ($r.transforms -is [array] -and $r.transforms.Count -gt 0) 'Missing intermediate transform evidence.'
        Compare-Evidence ($r.transforms.Count -eq 1) 'Extra transforms on the unconverted decode route.'
        $decoder=$r.transforms[0]
        Check-String $r.chainInterfaceHresult '0x00000000' 'extended reader interface query'
        Check-String $r.chainHresult '0xc00d36bf' 'end of transform chain'
        Check-Integer $decoder.index 0 'decoder chain index'
        Check-String $decoder.category '{D6C02D4B-6833-45B4-971A-05A4B04BAB91}' 'active transform category'
        if($decoder.interfaceTableModule -is [string] -and [IO.Path]::IsPathRooted($decoder.interfaceTableModule)){
            $answer.observedDecoderModule=[IO.Path]::GetFileName($decoder.interfaceTableModule)
        }
        Require-Evidence ($r.identityComplete -is [bool] -and $r.identityComplete) 'Decoder class identity unavailable.'
        Require-Evidence ($decoder.clsid -is [string] -and $decoder.clsid -match '^\{[0-9a-f]{8}(-[0-9a-f]{4}){3}-[0-9a-f]{12}\}$' -and [guid]$decoder.clsid -ne [guid]::Empty) 'Missing active decoder CLSID.'
        Require-Evidence ($decoder.identitySource -is [string]) 'Missing observed identity source.'
        switch -CaseSensitive ($decoder.identitySource){
            'MFT_TRANSFORM_CLSID_Attribute'{
                Check-String $decoder.attributesHresult '0x00000000' 'MFT attribute store'
                Check-String $decoder.clsidAttributeHresult '0x00000000' 'CLSID attribute lookup'
            }
            'IPersist::GetClassID'{Check-String $decoder.persistClassIdHresult '0x00000000' 'IPersist class identity'}
            default{throw 'Unknown class identity source.'}
        }
        if($ExpectedDecoderClsid){Check-String $decoder.clsid $ExpectedDecoderClsid 'independent decoder CLSID'}
        $answer.decoderClsid=$decoder.clsid
    }
    Measure-Check 'timingStatus' {
        Check-Array $r.frames 16 'frame time observations'
        Check-Array $r.timestamps100ns 16 'timestamps'
        $tolerance=[math]::Max([decimal]$ref.den, [decimal]$ref.num*10000000)
        $answer.timingTolerance100ns=$tolerance/$ref.den
        for($i=0;$i -lt 16;$i++){
            $ts=$r.timestamps100ns[$i]
            Require-Evidence ($ts -is [int] -or $ts -is [long]) 'Missing integer 100 ns timestamp.'
            Check-Integer $r.frames[$i].pts100ns $ts 'sample timestamp'
            Check-Integer $r.frames[$i].sampleTime100ns $ts 'IMFSample timestamp'
            $error=[decimal]$ts*$ref.den-$ref.rows[$i].pts*$ref.num*10000000
            if([math]::Abs($error) -le $ref.den){$answer.matchedWithin100ns++}
            if([math]::Abs($error) -le $tolerance){$answer.matchedTimestamps++}
            if($i -eq 0){$origin=$error;$answer.firstOffset100ns=$error/$ref.den}
            if([math]::Abs($error-$origin) -le $tolerance){$answer.matchedRelativeTimestamps++}
        }
        $answer.relativeTimingStatus=if($answer.matchedRelativeTimestamps -eq 16){'PASS'}else{'FAIL'}
        Compare-Evidence ($answer.matchedTimestamps -eq 16) 'A timestamp exceeds one tick of the coarser clock from the rational source time.'
    }
    Measure-Check 'sourceFidelityStatus' {
        Require-Evidence ($r.output.format -is [string] -and $r.output.format) 'Missing negotiated format.'
        Compare-Evidence ($r.output.format -cin $matchingFormats) 'Output chroma or precision differs from the original source.'
        Compare-Evidence ($answer.decodeStatus -ne 'FAIL') 'Complete decoded output and geometry required for image fidelity.'
        Require-Evidence ($answer.decodeStatus -eq 'PASS') 'Decoded output and geometry are unverified.'
        Compare-Evidence ($answer.storageStatus -ne 'FAIL') 'Pixel buffer or visible layout contradicts the declared validation path.'
        Require-Evidence ($answer.storageStatus -eq 'PASS') 'Pixel backing, layout or validation transfers unverified.'
        Check-Array $r.frameHashes 16 'full frame hashes'
        for($i=0;$i -lt 16;$i++){
            $frame=$r.frames[$i]
            Require-Evidence ((Test-Digest $r.frameHashes[$i]) -and (Test-Digest $frame.sha256)) 'Missing complete planar frame digest.'
            Check-String $frame.sha256 $r.frameHashes[$i] 'sample and sequence digest agreement'
            if($r.frameHashes[$i] -ieq $ref.rows[$i].hash){$answer.matchedFrames++}
        }
        Compare-Evidence ($answer.matchedFrames -eq 16) 'At least one actual visible planar frame differs from the independent software reference.'
    }
    $checks=@('decodeStatus','storageStatus','decoderAttributionStatus','timingStatus','sourceFidelityStatus')
    $states=@($checks|ForEach-Object {$answer[$_]})
    $answer.status=if($states -ccontains 'FAIL'){'FAIL'}elseif($states -ccontains 'BLOCKED'){'BLOCKED'}else{'PASS'}
    $answer.outcome=if($answer.decodeStatus -cne 'PASS'){'incomplete_decode'}elseif($r.output.format -cnotin $matchingFormats){'reduced_output'}else{'decoded_output'}
    $answer.reason=($answer.reasons.Values -join ' ')
}catch [IO.InvalidDataException]{
    $answer.status='FAIL';$answer.receiptStatus='FAIL';$answer.reason=$_.Exception.Message
}catch{
    $answer.status='BLOCKED';$answer.receiptStatus='BLOCKED';$answer.reason=$_.Exception.Message
}
[pscustomobject]$answer
