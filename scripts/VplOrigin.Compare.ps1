# The generated fixture uses integer 90 kHz ticks for every comparison.
function Assert-OriginInputs($A,$B,[int]$Count,[long]$Delta) {
    if($Count -lt 2 -or $Count -gt 256 -or !$Delta -or $A.packets.Count -ne $Count -or
        $B.packets.Count -ne $Count -or $A.pictures.Count -ne $Count -or $B.pictures.Count -ne $Count){
        throw 'Incomplete picture or access-unit sequence, or zero planned shift.'
    }
    if(($A.parameters|ConvertTo-Json -Depth 7 -Compress) -cne ($B.parameters|ConvertTo-Json -Depth 7 -Compress)){
        throw 'Codec parameters differ.'
    }
    $ids=[Collections.Generic.HashSet[string]]::new()
    for($i=0;$i -lt $Count;$i++){
        $left=$A.packets[$i]; $right=$B.packets[$i]
        if($left.hash -notmatch '^[a-fA-F0-9]{64}$' -or $left.hash -ine $right.hash -or
            $left.annexHash -notmatch '^[a-fA-F0-9]{64}$' -or $left.annexHash -ine $right.annexHash -or
            $left.size -le 0 -or $left.size -ne $right.size -or $left.annexSize -le 0 -or
            $left.annexSize -ne $right.annexSize -or $left.duration -le 0 -or $left.duration -ne $right.duration){
            throw "Access-unit identity or duration differs at packet $i."
        }
        if(([long]$right.pts-$left.pts) -ne $Delta -or ([long]$right.dts-$left.dts) -ne $Delta){
            throw "Unexpected PTS or DTS shift at packet $i."
        }
        $x=$A.pictures[$i]; $y=$B.pictures[$i]
        if($x.hash -notmatch '^[a-fA-F0-9]{64}$' -or !$ids.Add($x.hash.ToLowerInvariant()) -or
            $x.hash -ine $y.hash -or ([long]$y.pts-$x.pts) -ne $Delta -or
            ($i -gt 0 -and $x.pts -le $A.pictures[$i-1].pts)){
            throw "Independent picture identity, display order or timestamp differs at picture $i."
        }
    }
}

function Assert-OriginSubmission($Source) {
    # Re-read the actual two files passed to vpl_probe against the fixture's per-AU oracle.
    $file=Get-Phase0LocalItem $Source.elementary
    $index=Get-Phase0LocalItem $Source.index
    if($file.Length -gt 32MB -or $index.Length -gt 32KB){throw 'Generated probe input exceeds bound.'}
    $rows=[IO.File]::ReadAllLines($index.FullName)
    if($rows.Count -ne $Source.packets.Count){throw 'Submitted index count differs.'}
    $sha=[Security.Cryptography.SHA256]::Create()
    $reader=[IO.BinaryReader]::new($file.OpenRead())
    try{
        for($i=0;$i -lt $rows.Count;$i++){
            $p=$Source.packets[$i]
            if($rows[$i] -notmatch '^([0-9]+) (-?[0-9]+) (-?[0-9]+)$' -or
                [long]$Matches[1] -ne $p.annexSize -or [long]$Matches[2] -ne $p.pts -or
                [long]$Matches[3] -ne $p.dts -or $p.annexSize -gt 8MB -or $p.annexSize -lt 1){
                throw "Submitted AU extent, PTS or DTS differs at packet $i."
            }
            $bytes=$reader.ReadBytes([int]$p.annexSize)
            if($bytes.Length -ne $p.annexSize -or
                [BitConverter]::ToString($sha.ComputeHash($bytes)).Replace('-','') -ine $p.annexHash){
                throw "Submitted AU bytes differ at packet $i."
            }
        }
        if($reader.BaseStream.Position -ne $file.Length){throw 'Unindexed trailing elementary bytes.'}
    }finally{$reader.Dispose();$sha.Dispose()}
}

function Get-OriginPass($Receipt,$Source,[string]$Mode,[string]$Luid,$Binding,[string]$ReceiptPath) {
    if(!$Binding -or !$ReceiptPath -or $Receipt.sourceSha256 -ine $Source.sha256 -or
        $Receipt.probeSha256 -ine $Binding.probeSha256 -or $Receipt.environmentSha256 -ine $Binding.environmentSha256 -or
        $Receipt.environmentRecord -ine $Binding.environmentPath){
        throw 'Native observation is not bound to the expected source, probe and environment.'
    }
    $expected=@($Luid,'avc',$Source.elementary,$Source.index,[string]$Source.pictures.Count,$Mode)
    if($Receipt.arguments -isnot [array] -or $Receipt.arguments.Count -ne 6){throw 'Wrong native command length.'}
    for($arg=0;$arg -lt 6;$arg++){
        if($Receipt.arguments[$arg] -isnot [string] -or $Receipt.arguments[$arg] -cne $expected[$arg]){
            throw "Wrong native command argument $arg."
        }
    }
    $file=Get-Phase0LocalItem $ReceiptPath
    if($file.Name -ine 'report.json' -or $file.Directory.Name -notmatch '^native-[a-f0-9]{32}$' -or
        $file.Directory.Parent.FullName -ine [IO.Path]::GetDirectoryName($Source.path)){
        throw 'Native receipt is outside the generated run.'
    }
    $rawFile=Get-Phase0LocalItem (Join-Path $file.DirectoryName 'native.json')
    if($rawFile.Length -gt 1MB -or $file.Length -gt 1MB){throw 'Native receipt exceeds bound.'}
    $saved=Get-Content -LiteralPath $file.FullName -Raw -Encoding utf8|ConvertFrom-Json
    $raw=Get-Content -LiteralPath $rawFile.FullName -Raw -Encoding utf8|ConvertFrom-Json
    if(($saved|ConvertTo-Json -Depth 12 -Compress) -cne ($Receipt|ConvertTo-Json -Depth 12 -Compress) -or
        ($raw|ConvertTo-Json -Depth 12 -Compress) -cne ($Receipt.result|ConvertTo-Json -Depth 12 -Compress)){
        throw 'Native data differs from the saved wrapper receipt or process output.'
    }
    $r=$Receipt.result; $count=$Source.pictures.Count
    if(!$r.drained -or $r.decodedFrames -ne $count -or $r.expectedFrames -ne $count -or
        $r.timestamps90k.Count -ne $count -or !$r.strictHardware -or $r.requestedLuid -ine $Luid -or
        $r.surface.adapterLuid -ine $Luid -or $r.implementation.luid -ine $Luid -or
        !$r.implementation.apiVersion -or !$r.negotiated -or !$r.surface.vpl){
        throw "Incomplete or unidentified $Mode decode: $($r.reason)"
    }
    if($Receipt.vplRuntime.status -cne 'PASS' -or $Receipt.vplRuntime.sha256 -notmatch '^[0-9a-fA-F]{64}$'){
        throw "The $Mode child runtime identity could not be observed."
    }
    $deep=$Source.parameters.pix_fmt -ceq 'yuv422p10le'
    $depth=if($deep){10}else{8}
    $chroma=if($deep){2}else{1}
    foreach($layout in $r.negotiated,$r.surface.vpl){
        if($layout.lumaDepth -ne $depth -or $layout.chromaDepth -ne $depth -or $layout.chroma -ne $chroma -or
            (($layout.crop -join ',') -cne '0,0,192,96')){
            throw 'Negotiated layout does not preserve the generated raster, bit depth or chroma.'
        }
    }
    $validation=$Mode -ceq 'hash'
    $expectedMaps=if($validation){$count}else{0}
    if($r.validationReadback -ne $validation -or $r.applicationReadMaps -ne $expectedMaps -or
        $r.applicationUploads -ne 0 -or $r.applicationCopies -ne 0 -or
        ($validation -and $r.frameHashes.Count -ne $count)){
        throw "Wrong $Mode validation mode, transfer counters or hash count."
    }
    $masks=[int[]]::new($count)
    foreach($flag in $r.flaggedFrames){
        if($flag.index -lt 0 -or $flag.index -ge $count -or $flag.flags -le 0 -or
            $flag.flags -gt 65535 -or $masks[$flag.index]){throw 'Invalid corruption flag record.'}
        $masks[$flag.index]=$flag.flags
    }
    if(@($r.flaggedFrames|Where-Object {$_}).Count){
        if(!$r.completedWithCorruptionFlags -or $r.status -cne 'FAIL' -or $Receipt.exitCode -ne 2){
            throw 'Strict status disagrees with observed corruption flags.'
        }
    }elseif($r.status -cne 'PASS' -or $Receipt.exitCode -ne 0){
        throw "Full-source decode failed independently of flags: $($r.reason)"
    }
    for($i=0;$i -lt $count;$i++){
        if([Math]::Abs([long]$r.timestamps90k[$i]-$Source.pictures[$i].pts) -gt 1 -or
            ($validation -and $r.frameHashes[$i] -ine $Source.pictures[$i].hash)){
            throw "Native timestamp or displayed picture identity differs at picture $i."
        }
    }
    $identity=[ordered]@{implementation=$r.implementation;negotiated=$r.negotiated;surface=$r.surface;
        runtime=$Receipt.vplRuntime.path;runtimeSha256=$Receipt.vplRuntime.sha256;probe=$Receipt.probeSha256;
        environment=$Receipt.environmentSha256}
    [pscustomobject]@{identity=($identity|ConvertTo-Json -Compress -Depth 8);strictStatus=$r.status;
        masks=$masks;pts=$r.timestamps90k;runtime=$Receipt.vplRuntime;receiptPath=$file.FullName;
        receiptSha256=(Get-FileHash $file.FullName).Hash;processOutputSha256=(Get-FileHash $rawFile.FullName).Hash}
}

function Compare-OriginFlags($A,$B,$Pictures) {
    if($A.Count -ne $Pictures.Count -or $B.Count -ne $Pictures.Count){throw 'Incomplete flag sequence.'}
    for($i=0;$i -lt $Pictures.Count;$i++){
        if($A[$i] -ne $B[$i]){
            [pscustomobject]@{displayIndex=$i;pictureHash=$Pictures[$i].hash;firstMask=$A[$i];secondMask=$B[$i]}
        }
    }
}
