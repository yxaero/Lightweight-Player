#requires -Version 5.1
param([Parameter(Mandatory)][string]$PrivateDirectory,[int]$Seed=260421,
      [ValidateRange(1,300)][int]$DurationSeconds=300)
$ErrorActionPreference='Stop'
$repo=(Get-Item -LiteralPath (Join-Path $PSScriptRoot '../..')).FullName
. (Join-Path $repo 'scripts/Phase0.Common.ps1')
$common=Get-Phase0LocalItem (Join-Path $repo 'scripts/MfEditTiming.Common.ps1')
. $common.FullName
$generator=Get-Phase0LocalItem (Join-Path $PSScriptRoot 'Test-MfEditTiming.ps1')
# Reuse the independent test's box constructor without executing its receipt tests.
$tokens=$null; $errors=$null
$ast=[Management.Automation.Language.Parser]::ParseFile($generator.FullName,[ref]$tokens,[ref]$errors)
if($errors.Count){throw 'Independent box constructor did not parse.'}
foreach($name in 'Set-Be32','New-TestBox','New-TestMovie'){
    $matches=@($ast.EndBlock.Statements|Where-Object {$_ -is [Management.Automation.Language.FunctionDefinitionAst] -and $_.Name -ceq $name})
    if($matches.Count -ne 1){throw "Expected one constructor definition for $name."}
    . ([scriptblock]::Create($matches[0].Extent.Text))
}
$families=@('valid','zero-start','sibling-box','wrong-track','truncated','trailing-fragment','invalid-size',
    'zero-movie-scale','zero-media-scale','negative-edit','zero-duration','nonunit-rate','fractional-rate',
    'version','empty-edit','multiple-edits','duplicate-edit','duplicate-track','audio-track')
$seen=[ordered]@{};$firstError=[ordered]@{}
$random=[Random]::new($Seed)
$accepted=0; $rejected=0; $errorsFound=0; $iterations=0; $maxBytes=0
$root=New-Phase0Run $PrivateDirectory 'mf-parser-stress'
$clock=[Diagnostics.Stopwatch]::StartNew()
while($clock.Elapsed.TotalSeconds -lt $DurationSeconds){
    $family=if($iterations -lt $families.Count){$families[$iterations]}else{$families[$random.Next($families.Count)]}
    $seen[$family]=1+[int]$seen[$family]
    $movieRate=$random.Next(1,100001);$mediaRate=$random.Next(1,200001)
    $start=$random.Next(0,15001);$duration=$random.Next(1,16017);$trackId=7
    if($family -ceq 'zero-start'){$start=0}
    $o=@{movieScale=$movieRate;mediaScale=$mediaRate;editStart=$start;duration=$duration}
    switch($family){
        'wrong-track' {$trackId=$random.Next(8,1000)}
        'zero-movie-scale' {$o.movieScale=0}
        'zero-media-scale' {$o.mediaScale=0}
        'negative-edit' {$o.editStart=-1*$random.Next(1,100000)}
        'zero-duration' {$o.duration=0}
        'nonunit-rate' {$o.rate=$random.Next(2,256)}
        'fractional-rate' {$o.fraction=$random.Next(1,256)}
        'version' {$o.version=$random.Next(1,256)}
        'empty-edit' {$o.entries=0}
        'multiple-edits' {$o.entries=$random.Next(2,7)}
        'duplicate-edit' {$o.duplicateElst=$true}
        'duplicate-track' {$o.duplicateTrack=$true}
        'audio-track' {$o.handler='soun'}
    }
    $bytes=New-TestMovie $o
    switch($family){
        'sibling-box' {$payload=[byte[]]::new($random.Next(1,129));$random.NextBytes($payload);$bytes=[byte[]]((New-TestBox 'free' $payload)+$bytes)}
        'truncated' {$bytes=[byte[]]$bytes[0..($random.Next(1,$bytes.Length)-1)]}
        'trailing-fragment' {$bytes=[byte[]]($bytes+[byte[]]::new($random.Next(1,8)))}
        'invalid-size' {Set-Be32 $bytes 0 ($bytes.Length+$random.Next(1,1025))}
    }
    $maxBytes=[Math]::Max($maxBytes,$bytes.Length)
    if($bytes.Length -gt 2048){throw 'Generated parser stress input exceeded two KiB.'}
    $shouldPass=$family -cin 'valid','zero-start','sibling-box'
    $detail=$null; $observed=$null
    try{$observed=Read-Mp4Edit $bytes $trackId}catch{$detail=$_.Exception.Message}
    if($observed){
        $accepted++
        $ok=$shouldPass -and $observed.trackId -eq $trackId -and $observed.mediaTimescale -eq $mediaRate -and
            $observed.movieTimescale -eq $movieRate -and $observed.mediaStart -eq $start -and $observed.duration -eq $duration -and
            $observed.rateInteger -eq 1 -and $observed.rateFraction -eq 0
    }else{$rejected++;$ok=!$shouldPass}
    if(!$ok){
        $errorsFound++
        if(!$firstError.Contains($family)){$firstError[$family]=[ordered]@{iteration=$iterations;options=$o;message=$detail;observed=$observed}}
    }
    $iterations++
    Start-Sleep -Milliseconds 10
}
$clock.Stop()
$out=Join-Path $root 'stress.json'
Write-Phase0Json $out ([ordered]@{test='HW-002b generated MP4 edit parser stress';status=$(if($errorsFound){'FAIL'}else{'PASS'});
    seed=$Seed;durationMs=$clock.ElapsedMilliseconds;requestedSeconds=$DurationSeconds;iterations=$iterations;accepted=$accepted;
    rejected=$rejected;mismatches=$errorsFound;coverage=$seen;maxInputBytes=$maxBytes;maxSavedExamples=$families.Count;
    peakWorkingSetBytes=[Diagnostics.Process]::GetCurrentProcess().PeakWorkingSet64;examples=$firstError;
    harnessSha256=(Get-FileHash $PSCommandPath).Hash;generatorSha256=(Get-FileHash $generator.FullName).Hash;parserSha256=(Get-FileHash $common.FullName).Hash})
$out
if($errorsFound){throw 'Parser stress verdict or decoded fields differed from the generated expectation.'}
