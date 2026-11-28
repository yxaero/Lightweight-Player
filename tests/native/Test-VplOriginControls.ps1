#requires -Version 5.1
param([Parameter(Mandatory)][string]$FixturePairPath,[string]$NativeObservation,
      [Parameter(Mandatory)][string]$PrivateDirectory)
$ErrorActionPreference='Stop'
$root=(Get-Item (Join-Path $PSScriptRoot '../..')).FullName
. (Join-Path $root 'scripts/Phase0.Common.ps1')
. (Join-Path $root 'scripts/VplOrigin.Compare.ps1')
$source=Get-Phase0LocalItem $FixturePairPath
if($source.Length -gt 4MB){throw 'Generated pair receipt exceeds bound.'}
$original=[IO.File]::ReadAllText($source.FullName)
$pair=$original|ConvertFrom-Json
Assert-OriginInputs $pair.A $pair.B $pair.count $pair.delta
$expectedIndex=[int][Math]::Floor($pair.count/2)
$rows=@(foreach($case in 'payload','PTS','DTS','remove-picture','reorder-pictures','lost-origin'){
    $copy=$original|ConvertFrom-Json
    $picture=$copy.B.pictures[$expectedIndex]
    $packet=$copy.B.packets[$expectedIndex]
    switch($case){
        'payload' {$packet.hash='0'*64}
        'PTS' {$packet.pts+=1}
        'DTS' {$packet.dts-=1}
        'remove-picture' {$copy.B.pictures=@($copy.B.pictures|Select-Object -Skip 1)}
        'reorder-pictures' {$copy.B.pictures[$expectedIndex]=$copy.B.pictures[$expectedIndex-1];$copy.B.pictures[$expectedIndex-1]=$picture}
        'lost-origin' {
            foreach($p in $copy.B.packets){$p.pts-=$copy.delta;$p.dts-=$copy.delta}
            foreach($f in $copy.B.pictures){$f.pts-=$copy.delta}
        }
    }
    $errorMessage=$null
    try{Assert-OriginInputs $copy.A $copy.B $copy.count $copy.delta}catch{$errorMessage=$_.Exception.Message}
    $expected= switch($case){
        'payload' {"Access-unit identity or duration differs at packet $expectedIndex."}
        'PTS' {"Unexpected PTS or DTS shift at packet $expectedIndex."}
        'DTS' {"Unexpected PTS or DTS shift at packet $expectedIndex."}
        'remove-picture' {'Incomplete picture or access-unit sequence, or zero planned shift.'}
        'reorder-pictures' {"Independent picture identity, display order or timestamp differs at picture $($expectedIndex-1)."}
        'lost-origin' {'Unexpected PTS or DTS shift at packet 0.'}
    }
    [pscustomobject]@{id=$case;status=if($errorMessage -ceq $expected){'PASS'}else{'FAIL'};observed=$errorMessage}
})
$maskStatus='NOT_TESTED'
if($NativeObservation){
    $observation=Get-Phase0LocalItem $NativeObservation
    if($observation.Length -gt 4MB){throw 'Generated native observation exceeds bound.'}
    $actual=Get-Content -LiteralPath $observation.FullName -Encoding utf8 -Raw|ConvertFrom-Json
    if($actual.pairSha256 -ine (Get-FileHash $source.FullName).Hash -or $actual.status -cne 'PASS'){
        throw 'Mask control requires a completed comparison bound to this generated pair.'
    }
    $real=$actual.A.observe
    $realJson=Get-Content -LiteralPath $real.receiptPath -Raw -Encoding utf8
    if((Get-FileHash -LiteralPath $real.receiptPath).Hash -ine $real.receiptSha256){throw 'Native receipt digest changed.'}
    $null=Get-OriginPass ($realJson|ConvertFrom-Json) $pair.A 'observe' $actual.binding.adapterLuid $actual.binding $real.receiptPath
    foreach($case in 'different-source-sha','swapped-fixture','different-annex-path','different-index-path','wrong-count','wrong-mode','swapped-receipt-path'){
        $copy=$realJson|ConvertFrom-Json
        $expectedSource=$pair.A; $receiptPath=$real.receiptPath
        $expectedReason=switch($case){
            'different-source-sha' {$copy.sourceSha256='0'*64;'Native observation is not bound to the expected source, probe and environment.'}
            'swapped-fixture' {$expectedSource=$pair.B;'Native observation is not bound to the expected source, probe and environment.'}
            'different-annex-path' {$copy.arguments[2]=$pair.B.elementary;'Wrong native command argument 2.'}
            'different-index-path' {$copy.arguments[3]=$pair.B.index;'Wrong native command argument 3.'}
            'wrong-count' {$copy.arguments[4]=[string]($pair.count-1);'Wrong native command argument 4.'}
            'wrong-mode' {$copy.arguments[5]='hash';'Wrong native command argument 5.'}
            'swapped-receipt-path' {$receiptPath=$actual.B.observe.receiptPath;'Native data differs from the saved wrapper receipt or process output.'}
        }
        $message=$null
        try{$null=Get-OriginPass $copy $expectedSource 'observe' $actual.binding.adapterLuid $actual.binding $receiptPath}
        catch{$message=$_.Exception.Message}
        $rows+=@([pscustomobject]@{id=$case;status=if($message -ceq $expectedReason){'PASS'}else{'FAIL'};observed=$message})
    }
    $masks=[int[]]$actual.A.observe.masks
    $changed=$masks.Clone()
    $changed[$expectedIndex]=$changed[$expectedIndex] -bxor 1
    $difference=@(Compare-OriginFlags $masks $changed $pair.A.pictures)
    $maskStatus=if($difference.Count -eq 1 -and $difference[0].displayIndex -eq $expectedIndex -and
        $difference[0].firstMask -eq $masks[$expectedIndex] -and $difference[0].secondMask -eq $changed[$expectedIndex] -and
        $difference[0].pictureHash -ceq $pair.A.pictures[$expectedIndex].hash){'PASS'}else{'FAIL'}
    $rows+=@([pscustomobject]@{id='one-native-picture-mask';status=$maskStatus;observed=$difference})
}
$status=if(@($rows|Where-Object status -ceq 'FAIL').Count){'FAIL'}elseif($maskStatus -ne 'PASS'){'BLOCKED'}else{'PASS'}
$dir=New-Phase0Run $PrivateDirectory 'origin-controls'
$out=Join-Path $dir 'controls.json'
Write-Phase0Json $out ([ordered]@{test='OR-04';status=$status;fixturePairSha256=(Get-FileHash $source.FullName).Hash;
    nativeObservation=$NativeObservation;nativeMaskControl=$maskStatus;cases=$rows;scriptSha256=(Get-FileHash $PSCommandPath).Hash})
$out
if($status -eq 'FAIL'){throw 'Origin negative control differed from its expected rejection or mask index.'}
