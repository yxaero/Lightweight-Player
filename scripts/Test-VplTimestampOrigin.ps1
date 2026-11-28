#requires -Version 5.1
param([Parameter(Mandatory)][ValidatePattern('^[a-fA-F0-9]{8}:[a-fA-F0-9]{8}$')][string]$AdapterLuid,
      [Parameter(Mandatory)][string]$Binary,
      [Parameter(Mandatory)][ValidatePattern('^[A-Fa-f0-9]{64}$')][string]$BinarySha256,
      [Parameter(Mandatory)][string]$BinDirectory,[Parameter(Mandatory)][string]$EnvironmentRecord,
      [Parameter(Mandatory)][string]$PrivateDirectory,
      [ValidateSet('yuv420p','yuv422p10le')][string]$PixelFormat='yuv420p')
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot 'Phase0.Common.ps1')
. (Join-Path $PSScriptRoot 'VplOrigin.Fixtures.ps1')
. (Join-Path $PSScriptRoot 'VplOrigin.Compare.ps1')
$dir=New-Phase0Run $PrivateDirectory 'vpl-origin'
$locks=[Collections.Generic.List[IO.FileStream]]::new()
$tools=Open-Phase0Tools $BinDirectory
$summary=[ordered]@{test='HW-002-TIMESTAMP-ORIGIN';source='generated';pixelFormat=$PixelFormat;private=$true;osBuild=[Environment]::OSVersion.Version.ToString();
    buildSha256=$BinarySha256;adapterLuid=$AdapterLuid;driver=$null;fixturePair=$null;passes=[ordered]@{};
    pairedObservation=$null;controls=$null;checks=[ordered]@{'OR-01'='NOT_TESTED';'OR-02'='NOT_TESTED';'OR-03'='NOT_TESTED';'OR-04'='NOT_TESTED'};
    status='BLOCKED';reason=$null;render='NOT_TESTED';power='NOT_TESTED'}
$reportPath=Join-Path $dir 'verification.json'
function Get-OriginDriver([string]$ModulePath){
    $directory=[IO.Path]::GetDirectoryName($ModulePath)
    $class='HKLM:\SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}'
    $driver=@(Get-ChildItem -LiteralPath $class -ErrorAction SilentlyContinue | Where-Object PSChildName -match '^\d{4}$' |
        ForEach-Object {
            $props=Get-ItemProperty -LiteralPath $_.PSPath
            if($props.DriverStorePathForVPL -ieq $directory -and $props.DriverVersion){[string]$props.DriverVersion}
        } | Sort-Object -Unique)
    if($driver.Count -ne 1){throw 'Could not bind the observed VPL module to one display driver version.'}
    $driver[0]
}
try{
    $envFile=Get-Phase0LocalItem $EnvironmentRecord
    $image=Get-Phase0LocalItem $Binary
    $locks.Add($envFile.OpenRead()); $locks.Add($image.OpenRead())
    if((Get-FileHash $image.FullName).Hash -ine $BinarySha256){throw 'VPL executable identity differs.'}
    $binding=[ordered]@{adapterLuid=$AdapterLuid;probeSha256=$BinarySha256;environmentPath=$envFile.FullName;
        environmentSha256=(Get-FileHash $envFile.FullName).Hash}
    $toolRecord=[ordered]@{}
    foreach($entry in $tools.GetEnumerator()){$toolRecord[$entry.Key]=(Get-FileHash -LiteralPath $entry.Value.Name).Hash}
    $summary.toolSha256=$toolRecord
    $pair=New-OriginFixturePair $dir $tools['ffmpeg.exe'].Name $tools['ffprobe.exe'].Name $PixelFormat
    $summary.checks['OR-01']='PASS'
    foreach($source in $pair.A,$pair.B){
        foreach($path in $source.path,$source.elementary,$source.index){$locks.Add((Get-Phase0LocalItem $path).OpenRead())}
        if((Get-FileHash $source.path).Hash -ine $source.sha256){throw 'Generated container identity changed.'}
        Assert-OriginSubmission $source
    }
    Assert-OriginInputs $pair.A $pair.B $pair.count $pair.delta
    $pairPath=Join-Path $dir 'fixture-pair.json'
    Write-Phase0Json $pairPath $pair
    $summary.fixturePair=$pairPath; $summary.checks['OR-02']='PASS'
    $observed=[ordered]@{status='BLOCKED';pairSha256=(Get-FileHash $pairPath).Hash;binding=$binding;
        A=[ordered]@{};B=[ordered]@{};differences=$null}
    $baselineIdentity=$null
    $failures=[Collections.Generic.List[string]]::new()
    foreach($label in 'A','B'){
        $source=$pair.$label
        foreach($mode in 'observe','hash'){
            $key="$label-$mode"
            $pass=[ordered]@{receipt=$null;strictStatus='NOT_TESTED';evidenceStatus='BLOCKED';reason=$null}
            $summary.passes[$key]=$pass
            try{
                $argsForProbe=@($AdapterLuid,'avc',$source.elementary,$source.index,[string]$pair.count,$mode)
                $path=& (Join-Path $PSScriptRoot 'Invoke-NativeProbe.ps1') -Binary $Binary -BinarySha256 $BinarySha256 -ProbeArguments $argsForProbe -EnvironmentRecord $EnvironmentRecord -PrivateDirectory $dir -SourceSha256 $source.sha256 -ObserveVplRuntime
                $pass.receipt=$path
                $receipt=Get-Content -Raw -LiteralPath $path -Encoding utf8|ConvertFrom-Json
                $pass.strictStatus=$receipt.result.status
                $result=Get-OriginPass $receipt $source $mode $AdapterLuid $binding $path
                $driver=Get-OriginDriver $result.runtime.path
                if(!$baselineIdentity){
                    $baselineIdentity=$result.identity; $summary.driver=$driver
                    $locks.Add((Get-Item -LiteralPath $result.runtime.path).OpenRead())
                    if((Get-FileHash -LiteralPath $result.runtime.path).Hash -ine $result.runtime.sha256){throw 'Runtime digest changed.'}
                }
                if($result.identity -cne $baselineIdentity -or $driver -cne $summary.driver){
                    throw 'Implementation, adapter, negotiated surface, driver or module changed between passes.'
                }
                $observed[$label][$mode]=$result
                $pass.evidenceStatus='PASS'
            }catch{$pass.reason=$_.Exception.Message; $failures.Add("$key $($pass.reason)")}
        }
        if($observed[$label].Count -eq 2){
            $ordinary=$observed[$label].observe; $validation=$observed[$label].hash
            if(@(Compare-OriginFlags $ordinary.masks $validation.masks $source.pictures).Count -or
                ($ordinary.pts -join ',') -cne ($validation.pts -join ',')){
                $failures.Add("$label ordinary and validation observations differ.")
            }
        }
    }
    $controlsArgs=@{FixturePairPath=$pairPath;PrivateDirectory=$dir}
    if(!$failures.Count){
        $observed.status='PASS'
        $observed.differences=@(Compare-OriginFlags $observed.A.observe.masks $observed.B.observe.masks $pair.A.pictures)
        $summary.checks['OR-03']='PASS'
    }else{$summary.checks['OR-03']='BLOCKED';$summary.reason=($failures -join ' / ')}
    $observationPath=Join-Path $dir 'native-comparison.json'
    Write-Phase0Json $observationPath $observed
    $summary.pairedObservation=$observationPath
    if($observed.status -ceq 'PASS'){$controlsArgs.NativeObservation=$observationPath}
    $summary.controls=& (Join-Path $PSScriptRoot '../tests/native/Test-VplOriginControls.ps1') @controlsArgs
    $controls=Get-Content -Raw -LiteralPath $summary.controls -Encoding utf8|ConvertFrom-Json
    $summary.checks['OR-04']=$controls.status
    if(!@($summary.checks.Values|Where-Object {$_ -cne 'PASS'}).Count){$summary.status='PASS'}
}catch{
    $summary.reason=$_.Exception.Message
    $summary.status='FAIL'
    foreach($id in 'OR-01','OR-02','OR-03','OR-04'){
        if($summary.checks[$id] -ceq 'NOT_TESTED'){$summary.checks[$id]='FAIL';break}
    }
}finally{
    foreach($h in $locks){$h.Dispose()}
    foreach($h in $tools.Values){$h.Dispose()}
    Write-Phase0Json $reportPath $summary
}
$reportPath
if($summary.status -cne 'PASS'){throw "Timestamp-origin experiment $($summary.status). $($summary.reason)"}
