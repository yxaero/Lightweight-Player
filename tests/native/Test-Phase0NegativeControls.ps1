#requires -Version 5.1
param([Parameter(Mandatory)][string]$ValidationJson,[Parameter(Mandatory)][string]$Binary,
    [Parameter(Mandatory)][string]$FixtureDirectory,[Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory)
$ErrorActionPreference='Stop'
$scripts=Join-Path $PSScriptRoot '../../scripts'
. (Join-Path $scripts 'Phase0.Common.ps1')
$v=[IO.File]::ReadAllText((Get-Phase0LocalItem $ValidationJson).FullName)|ConvertFrom-Json
if($v.source -cne 'synthetic' -or $v.sampleId -cne 'avc422-long' -or $v.expectedFrames -ne 16 -or $v.status -ne 'PASS'){
    throw 'Select a completed synthetic avc422-long decode report.'
}
$output=New-Phase0Run $PrivateDirectory 'negative'
$original=[IO.File]::ReadAllText($v.ordinaryAndValidation.hash)
$base=$original|ConvertFrom-Json
$run=@{Binary=$Binary;BinarySha256=$base.probeSha256;EnvironmentRecord=$base.environmentRecord;PrivateDirectory=$output}
$tools=Open-Phase0Tools $BinDirectory
try{
    $inputFile=Get-Phase0LocalItem (Join-Path $FixtureDirectory 'avc422-long.mp4')
    $guard=$inputFile.Open([IO.FileMode]::Open,[IO.FileAccess]::Read,[IO.FileShare]::Read)
    try{
        if((Get-FileHash -InputStream $guard).Hash -ne $v.sourceSha256){throw 'Synthetic fixture digest mismatch.'}
        $bitstream=Join-Path $output 'fixture.h264'
        [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-v','error','-nostdin','-protocol_whitelist','file','-f','mov','-i',$inputFile.FullName,'-map','0:v:0','-c:v','copy','-bsf:v','h264_mp4toannexb','-f','h264',$bitstream))
    } finally {$guard.Dispose()}
}finally{foreach($t in $tools.Values){$t.Dispose()}}
if((Get-FileHash -LiteralPath $bitstream).Hash -ne $v.elementarySha256){throw 'Access units do not match this build of the fixture.'}
$index=Join-Path (Split-Path -Parent $ValidationJson) 'access-unit-sizes.txt'
$empty=Join-Path $output 'empty.h264'
[IO.File]::WriteAllBytes($empty,[byte[]]::new(0))
$rows=@(foreach($case in 'wrong-luid','empty','truncated','empty-index','missing-tail','altered-pixel','offset-pts'){
    $reason=$null
    $evidence=$null
    if($case -in 'missing-tail','altered-pixel','offset-pts'){
        $changed=$original|ConvertFrom-Json
        switch($case){
            'missing-tail' {$changed.result.frameHashes=@($changed.result.frameHashes[0..14])}
            'altered-pixel' {$changed.result.frameHashes[5]=('0'*64)}
            'offset-pts' {$changed.result.timestamps90k[4]+=3003}
        }
        $evidence=Join-Path $output ($case+'.json')
        Write-Phase0Json $evidence $changed
        $diff=& (Join-Path $scripts 'Compare-VplFrames.ps1') -Reference $v.reference -NativeReport $evidence -ExpectedFrames 16
        $correct=if($case -eq 'offset-pts'){!$diff.timingPass -and $diff.exact}else{!$diff.exact -and $diff.timingPass}
    }else{
        $luid=$v.requestedLuid
        $data=$bitstream
        $lengths=$index
        switch($case){
            'wrong-luid' {$luid='ffffffff:ffffffff'}
            'empty' {$data=$empty;$lengths=$empty}
            'empty-index' {$lengths=$empty}
            'truncated' {
                $data=Join-Path $output 'prefix.h264'
                $lengths=Join-Path $output 'prefix.txt'
                $head=([IO.File]::ReadLines($index)|Select-Object -First 1)
                [IO.File]::WriteAllText($lengths,$head)
                $n=[int]($head.Split(' ')[0])
                [IO.File]::WriteAllBytes($data,[byte[]]([IO.File]::ReadAllBytes($bitstream)[0..($n-1)]))
            }
        }
        $evidence=& (Join-Path $scripts 'Invoke-NativeProbe.ps1') @run -ProbeArguments @($luid,'avc',$data,$lengths,'16','observe')
        $actual=[IO.File]::ReadAllText($evidence)|ConvertFrom-Json
        $reason=$actual.result.reason
        $correct=$actual.result.status -eq 'FAIL' -and $actual.exitCode -eq 2 -and $actual.result.decodedFrames -lt 16 -and $reason
    }
    [ordered]@{case=$case;status=$(if($correct){'PASS'}else{'FAIL'});reason=$reason;evidence=$evidence}
})
$out=Join-Path $output 'controls.json'
Write-Phase0Json $out ([ordered]@{source='synthetic';test='HW-002-VPL-ORACLE and strict rejection';cases=$rows;binarySha256=$base.probeSha256})
$out
if(@($rows|Where-Object status -ne 'PASS').Count){throw 'A negative control was accepted.'}
