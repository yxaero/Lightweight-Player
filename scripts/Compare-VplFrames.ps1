#requires -Version 5.1
param([Parameter(Mandatory)][string]$Reference, [Parameter(Mandatory)][string]$NativeReport,
      [Parameter(Mandatory)][ValidateRange(1,10000)][int]$ExpectedFrames)
$ErrorActionPreference='Stop'
if ((Get-Item -LiteralPath $Reference).Length -gt 4MB -or (Get-Item -LiteralPath $NativeReport).Length -gt 8MB) {throw 'Frame comparison input exceeds bound.'}
$times=[Collections.Generic.List[long]]::new()
$expected=@(foreach($line in [IO.File]::ReadLines($Reference)){
    if($line -match '^#tb 0:\s*(\d+)/(\d+)$'){$tick=90000.0*[long]$Matches[1]/[long]$Matches[2]}
    if($line -match '^\s*0,\s*-?\d+,\s*(-?\d+),.*,\s*([A-Fa-f0-9]{64})$') {
        if(!$tick){throw 'Missing software reference time base.'}
        $times.Add([long][math]::Round([long]$Matches[1]*$tick));$Matches[2].ToLowerInvariant()
    }
})
if ($expected.Count -ne $ExpectedFrames){throw 'Reference frame count mismatch.'}
$native=([IO.File]::ReadAllText($NativeReport) | ConvertFrom-Json).result
$matching=0
$mismatches=@(for($i=0;$i -lt $ExpectedFrames;$i++){
    if($i -lt $native.frameHashes.Count -and $expected[$i] -ceq $native.frameHashes[$i]){$matching++}else{$i}
})
$timed=0
for($i=0;$i -lt [math]::Min($ExpectedFrames,$native.timestamps90k.Count);$i++){
    if([math]::Abs([long]$native.timestamps90k[$i]-$times[$i]) -le 1){$timed++}
}
[pscustomobject]@{matched=$matching; mismatches=$mismatches; observedHashes=$native.frameHashes.Count;
    exact=($native.frameHashes.Count -eq $ExpectedFrames -and $matching -eq $ExpectedFrames);
    matchedTimestamps=$timed; timingPass=($native.timestamps90k.Count -eq $ExpectedFrames -and $timed -eq $ExpectedFrames)}
