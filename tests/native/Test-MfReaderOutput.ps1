#requires -Version 5.1
param([string]$PrivateDirectory=[IO.Path]::GetTempPath(),[ValidateRange(0,300)][int]$StressSeconds=0,[int]$Seed=260213)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$folder=New-Phase0Run $PrivateDirectory 'mf-receipt-controls'
$checker=Get-Phase0LocalItem (Join-Path $PSScriptRoot '../acceptance/Compare-MfReaderOutput.ps1')
$sampleId='avc420-long'
# This harness exercises receipt interpretation only. The generated token below is never passed to a media API.
$inputFile=Join-Path $folder ($sampleId+'.mp4')
[IO.File]::WriteAllText($inputFile,'Generated receipt-control input identity')
$reference=Join-Path $folder 'software.framehash'
$binaryHash='BABEFACE'*8
$sourceHash=(Get-FileHash -LiteralPath $inputFile).Hash
$decoderClsid='{62CE7E72-4C71-4D20-B15D-452831A87D9D}'
$lines=@('#format: frame checksums','#hash: SHA256','#tb 0: 1/30000','#dimensions 0: 384x64','#media_type 0: video','#codec_id 0: rawvideo')
$frames=@();$reads=@();$hashes=@();$times=@()
for($n=0;$n -lt 16;$n++){
    $hash=($n.ToString('X2')*32)
    $pts=[long][math]::Round([decimal]($n*1001)*10000000/30000)
    $hashes+=$hash;$times+=$pts
    $lines+=("0, {0}, {0}, 1001, 36864, {1}" -f ($n*1001),$hash)
    $reads+=@{stream=0;flags=0;sample=$true;pts100ns=$pts}
    $frames+=@{sha256=$hash;pts100ns=$pts;sampleTime100ns=$pts;bufferType='system-memory';dxgiBufferHresult='0x80004002';
        d3d9ServiceHresult='0xC00D36BA';bytes=36864;packedStride=384;layoutMethod='IMF2DBuffer::ContiguousCopyTo'}
}
$reads[-1].flags=2
[IO.File]::WriteAllLines($reference,$lines,[Text.UTF8Encoding]::new($false))
$native=[ordered]@{status='PASS';stage='complete';hresult=$null;requestedFormat='NV12';
    settings=@{hardwareTransforms=$false;dxvaDisabledRequested=$true;d3dManagerSupplied=$false;convertersDisabled=$true;videoProcessing=$false;advancedVideoProcessing=$false};
    input=@{codec='h264';subtype='{34363248-0000-0010-8000-00AA00389B71}';streamIndex=0;width=384;height=64};
    output=@{format='NV12';subtype='{3231564E-0000-0010-8000-00AA00389B71}';width=384;height=64;crop=@(0,0,384,64);defaultStride=448};
    decodedFrames=16;drained=$true;reads=$reads;frames=$frames;frameHashes=$hashes;timestamps100ns=$times;validationCopies=16;validationLocks=0;
    chainComplete=$true;identityComplete=$true;chainInterfaceHresult='0x00000000';chainHresult='0xc00d36bf';
    transforms=@(@{index=0;category='{D6C02D4B-6833-45B4-971A-05A4B04BAB91}';clsid=$decoderClsid;identitySource='IPersist::GetClassID';persistClassIdHresult='0x00000000'})}
$base=[ordered]@{arguments=@($inputFile,'h264','NV12','16');sourceSha256=$sourceHash;probeSha256=$binaryHash;
    machineAlias='generated-control';environmentSha256='A'*64;exitCode=0;result=$native}
$serialized=$base|ConvertTo-Json -Depth 12
$argsForOracle=@{ClipPath=$inputFile;Reference=$reference;SampleId=$sampleId;BinarySha256=$binaryHash;SourceSha256=$sourceHash;
    SourcePixelFormat='yuv420p';RequestedFormat='NV12';ReferenceSha256=(Get-FileHash $reference).Hash;ExpectedDecoderClsid=$decoderClsid}
function New-Case([string]$Name,[string]$Status,[string]$Field,[string]$Verdict,[scriptblock]$Alter){
    [pscustomobject]@{name=$Name;status=$Status;field=$Field;verdict=$Verdict;alter=$Alter}
}
$cases=@(
    New-Case 'padded-2D-contiguous-copy-and-final-sample-with-EOS' PASS sourceFidelityStatus PASS {}
    New-Case 'supported-linear-layout' PASS storageStatus PASS {$r.output.defaultStride=384;foreach($f in $r.frames){$f.layoutMethod='IMFMediaBuffer::Lock packed rows'};$r.validationLocks=16}
    New-Case 'changed-chroma-byte-equivalent-digest' FAIL sourceFidelityStatus FAIL {$r.frameHashes[7]='F'*64;$r.frames[7].sha256='F'*64}
    New-Case 'two-native-ticks-inside-source-clock-quantization' PASS matchedWithin100ns 15 {$r.timestamps100ns[0]=2;$r.reads[0].pts100ns=2;$r.frames[0].pts100ns=2;$r.frames[0].sampleTime100ns=2}
    New-Case 'last-native-tick-within-coarser-bound' PASS timingStatus PASS {$r.timestamps100ns[0]=333;$r.reads[0].pts100ns=333;$r.frames[0].pts100ns=333;$r.frames[0].sampleTime100ns=333}
    New-Case 'first-native-tick-beyond-coarser-bound' FAIL timingStatus FAIL {$r.timestamps100ns[0]=334;$r.reads[0].pts100ns=334;$r.frames[0].pts100ns=334;$r.frames[0].sampleTime100ns=334}
    New-Case 'one-tick-source-boundary' PASS timingStatus PASS {$r.timestamps100ns[0]=1;$r.reads[0].pts100ns=1;$r.frames[0].pts100ns=1;$r.frames[0].sampleTime100ns=1}
    New-Case 'no-eos' FAIL decodeStatus FAIL {$r.reads[-1].flags=0}
    New-Case 'early-eos' FAIL decodeStatus FAIL {$r.reads[8].flags=2}
    New-Case 'short-decoded-sequence' FAIL decodeStatus FAIL {$r.decodedFrames=15;$r.frames=@($r.frames[0..14])}
    New-Case 'incorrect-reported-samples-returned' FAIL decodeStatus FAIL {$r|Add-Member NoteProperty samplesReturned 15}
    New-Case 'incorrect-initial-negotiated-type' FAIL decodeStatus FAIL {$t=($r.output|ConvertTo-Json|ConvertFrom-Json);$t.format='Y210';$r|Add-Member NoteProperty initialOutput $t}
    New-Case 'unhandled-native-stream-change' FAIL decodeStatus FAIL {$r.reads[4].flags=16}
    New-Case 'unobserved-output-type-change' BLOCKED decodeStatus BLOCKED {$r.reads[4].flags=32}
    New-Case 'confirmed-output-type-change' PASS decodeStatus PASS {$r.reads[4].flags=32;$r.reads[4]|Add-Member NoteProperty currentOutput $r.output}
    New-Case 'output-type-change-contradicts-final-size' FAIL decodeStatus FAIL {$r.reads[4].flags=32;$t=($r.output|ConvertTo-Json|ConvertFrom-Json);$t.width=192;$r.reads[4]|Add-Member NoteProperty currentOutput $t}
    New-Case 'wrong-output-subtype' FAIL decodeStatus FAIL {$r.output.subtype='{30313050-0000-0010-8000-00AA00389B71}'}
    New-Case 'crop-mismatch' FAIL sourceFidelityStatus FAIL {$r.output.crop=@(0,0,368,64)}
    New-Case 'wrong-visible-row-length' FAIL storageStatus FAIL {$r.frames[1].bytes=24576}
    New-Case 'wrong-packed-pitch' FAIL storageStatus FAIL {$r.frames[1].packedStride=448}
    New-Case 'ambiguous-linear-buffer-padding' FAIL storageStatus FAIL {$r.frames[0].layoutMethod='IMFMediaBuffer::Lock packed rows';$r.validationLocks=1}
    New-Case 'DXGI-buffer-observed' FAIL storageStatus FAIL {$r.frames[1].bufferType='DXGI';$r.frames[1].dxgiBufferHresult='0x00000000'}
    New-Case 'D3D9-service-contradiction' FAIL storageStatus FAIL {$r.frames[1].d3d9ServiceHresult='0x00000000'}
    New-Case 'missing-identity' BLOCKED decoderAttributionStatus BLOCKED {$r.identityComplete=$false;$r.transforms[0].clsid=$null}
    New-Case 'different-decoder-identity' FAIL decoderAttributionStatus FAIL {$r.transforms[0].clsid='{00000001-0000-0000-0000-000000000001}'}
    New-Case 'extra-transform' FAIL decoderAttributionStatus FAIL {$r.transforms+=@($r.transforms[0])}
    New-Case 'broken-chain-terminator' FAIL decoderAttributionStatus FAIL {$r.chainHresult='0x80004005'}
    New-Case 'lost-reference-provenance' FAIL receiptStatus FAIL {$run.sourceSha256='F'*64}
    New-Case 'malformed-binary-digest' BLOCKED receiptStatus BLOCKED {$run.probeSha256=@($run.probeSha256)}
    New-Case 'substituted-binary' FAIL receiptStatus FAIL {$run.probeSha256='F'*64}
    New-Case 'wrong-source-file' FAIL receiptStatus FAIL {$run.arguments[0]=$run.arguments[0]+'.bak'}
    New-Case 'missing-clock' BLOCKED timingStatus BLOCKED {$r.timestamps100ns=$null}
    New-Case 'explicit-format-rejection' FAIL outcome format_rejected {$r.status='FAIL';$r.stage='SetCurrentMediaType';$r.hresult='0xc00d36b4';$r|Add-Member NoteProperty reason 'SetCurrentMediaType';$run.exitCode=2;$r.decodedFrames=0;$r.frames=@();$r.frameHashes=@();$r.timestamps100ns=@();$r.reads=@();$r.drained=$false}
    New-Case 'no-installed-decoder' FAIL outcome codec_not_found {$r.status='FAIL';$r.stage='SetCurrentMediaType';$r.hresult='0xc00d5212';$r|Add-Member NoteProperty reason 'SetCurrentMediaType';$run.exitCode=2;$r.decodedFrames=0;$r.frames=@();$r.frameHashes=@();$r.timestamps100ns=@();$r.reads=@();$r.drained=$false}
)
$results=@(foreach($case in $cases){
    $run=$serialized|ConvertFrom-Json;$r=$run.result
    . $case.alter
    $path=Join-Path $folder ($case.name+'.json')
    Write-Phase0Json $path $run
    $observed=& $checker.FullName @argsForOracle -NativeReport $path
    $field=$case.field
    [pscustomobject]@{name=$case.name;status=$observed.status;field=$field;observed=$observed.$field;expected=$case.verdict;
        matched=($observed.status -ceq $case.status -and $observed.$field -ceq $case.verdict);reason=$observed.reason}
})
# Vary the generated source and requested representation independently; source frame bytes in the
# reference always describe the original precision, including the deliberately reduced-output case.
foreach($variant in @(
    @{name='P010';id='hevc420-long';source='yuv420p10le';output='P010';codec='hevc';sourceBytes=73728;got='PASS'},
    @{name='Y210';id='avc422-intra';source='yuv422p10le';output='Y210';codec='h264';sourceBytes=98304;got='PASS'},
    @{name='Y216';id='hevc422-long';source='yuv422p10le';output='Y216';codec='hevc';sourceBytes=98304;got='PASS'},
    @{name='lost-vertical-chroma';id='avc422-long';source='yuv422p10le';output='P010';codec='h264';sourceBytes=98304;got='FAIL'}
)){
    $run=$serialized|ConvertFrom-Json;$r=$run.result
    $clip=Join-Path $folder ($variant.id+'.mp4')
    [IO.File]::WriteAllText($clip,'Generated unit identity '+$variant.id)
    $refFile=Join-Path $folder ($variant.id+'.framehash')
    [IO.File]::WriteAllLines($refFile,[string[]]@($lines|ForEach-Object {$_.Replace(', 36864,',(', '+$variant.sourceBytes+','))}),[Text.UTF8Encoding]::new($false))
    $run.sourceSha256=(Get-FileHash $clip).Hash
    $run.arguments=@($clip,$variant.codec,$variant.output,'16')
    $r.requestedFormat=$variant.output
    $r.input.codec=$variant.codec
    if($r.input.codec -ceq 'hevc'){$r.input.subtype='{43564548-0000-0010-8000-00AA00389B71}'}
    $r.output.format=$variant.output
    $fourcc=[bitconverter]::ToUInt32([Text.Encoding]::ASCII.GetBytes($variant.output),0).ToString('X8')
    $r.output.subtype='{'+$fourcc+'-0000-0010-8000-00AA00389B71}'
    $stride=if($variant.output -ceq 'P010'){768}else{1536}
    $r.output.defaultStride=$stride
    foreach($f in $r.frames){$f.packedStride=$stride;$f.bytes=if($stride -eq 768){73728}else{98304}}
    $vpath=Join-Path $folder ($variant.name+'-receipt.json')
    Write-Phase0Json $vpath $run
    $varArgs=@{}+$argsForOracle
    $varArgs.ClipPath=$clip;$varArgs.Reference=$refFile;$varArgs.ReferenceSha256=(Get-FileHash $refFile).Hash
    $varArgs.SourceSha256=$run.sourceSha256;$varArgs.SampleId=$variant.id;$varArgs.RequestedFormat=$variant.output;$varArgs.SourcePixelFormat=$variant.source
    $observed=& $checker.FullName @varArgs -NativeReport $vpath
    $results+=[pscustomobject]@{name=$variant.name;status=$observed.status;field='sourceFidelityStatus';observed=$observed.sourceFidelityStatus;expected=$variant.got;
        matched=($observed.status -ceq $variant.got -and $observed.sourceFidelityStatus -ceq $variant.got -and $observed.decodeStatus -ceq 'PASS' -and $observed.timingStatus -ceq 'PASS');reason=$observed.reason}
}
$failed=@($results|Where-Object {!$_.matched})
$stress=$null
if($StressSeconds){
    $rng=[Random]::new($Seed)
    $timer=[Diagnostics.Stopwatch]::StartNew()
    $temp=Join-Path $folder 'current-stress-receipt.json'
    $stats=@{iterations=0;mismatches=0;expected=@{PASS=0;FAIL=0;BLOCKED=0}}
    $example=$null
    while($timer.Elapsed.TotalSeconds -lt $StressSeconds){
        $run=$serialized|ConvertFrom-Json;$r=$run.result
        $index=$rng.Next(0,16);$type=$rng.Next(0,12)
        $want='FAIL'
        switch($type){
            0 {$want='PASS'}
            1 {$r.frameHashes[$index]=$rng.Next(32,255).ToString('X2')*32;$r.frames[$index].sha256=$r.frameHashes[$index]}
            2 {$r.reads[$index].flags=1}
            3 {$r.frames[$index].bytes-=$rng.Next(1,250)}
            4 {$r.frames[$index].dxgiBufferHresult='0x00000000'}
            5 {$r.frames[$index].sampleTime100ns+=$rng.Next(2,50000)}
            6 {$r.frames[$index].pts100ns=@($index);$want='BLOCKED'}
            7 {$r.transforms[0].category='{0000000A-0000-0000-0000-000000000001}'}
            8 {$r.transforms[0].clsid=$null;$want='BLOCKED'}
            9 {$run.arguments[0]=$null;$want='BLOCKED'}
            10 {$r.reads[$index].flags=$r.reads[$index].flags -bor 32;$r.reads[$index]|Add-Member NoteProperty currentOutput $r.output;$want='PASS'}
            11 {$r.output.crop[$rng.Next(0,4)]+=$rng.Next(1,64)}
        }
        $stats.expected[$want]++
        [IO.File]::WriteAllText($temp,($run|ConvertTo-Json -Depth 12 -Compress),[Text.UTF8Encoding]::new($false))
        $verdict=& $checker.FullName @argsForOracle -NativeReport $temp
        if($verdict.status -cne $want){
            $stats.mismatches++
            if(!$example){$example=@{iteration=$stats.iterations;kind=$type;index=$index;expected=$want;observed=$verdict.status;reason=$verdict.reason}}
        }
        $stats.iterations++
    }
    $stress=[ordered]@{seed=$Seed;requestedSeconds=$StressSeconds;elapsedMs=$timer.ElapsedMilliseconds;iterations=$stats.iterations;mismatches=$stats.mismatches;
        expected=$stats.expected;firstMismatch=$example}
}
$report=Join-Path $folder 'controls.json'
Write-Phase0Json $report ([ordered]@{test='HW-002b-WINDOWS-OUTPUT receipt controls';source='generated unit evidence';status=$(if($failed.Count -or $stress.mismatches){'FAIL'}else{'PASS'});
    checkerSha256=(Get-FileHash $checker.FullName).Hash;testSha256=(Get-FileHash $PSCommandPath).Hash;cases=$results;stress=$stress})
$report
if($failed.Count){throw ('Unexpected controls: '+(($failed|ForEach-Object {"$($_.name) [$($_.reason)]"}) -join ', '))}
if($stress.mismatches){throw 'Unexpected stress verdicts.'}
