# Loaded by Test-LocalWindowAspect.ps1 -ActualSizeOnly. Use the same owned
# process, real inputs, private output and hash-checked fixture tools as the fit checks.
$report.test='LOCAL-ACTUAL-SIZE'
$report.acceptanceSha256=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/LOCAL-ACTUAL-SIZE.md')).Hash
$report.decoderSha256=(Get-FileHash -LiteralPath $tools['ffmpeg.exe'].Name).Hash
Add-Type -Path (Join-Path $PSScriptRoot 'ActualSizeRuler.cs') -ReferencedAssemblies System.Drawing.dll
function New-Ruler([string]$name,[int]$w,[int]$h) {
    $ppm=Join-Path $run "$name.ppm"
    $movie=Join-Path $run "$name.mp4"
    $decoded=Join-Path $run "$name.rgb"
    [ActualSizeRuler]::WritePpm($ppm,$w,$h)
    $ff=$tools['ffmpeg.exe'].Name
    [void](Invoke-Phase0Tool $ff @('-nostdin','-v','error','-n','-loop','1','-framerate','1','-i',$ppm,'-t','30','-an','-c:v','libx264','-pix_fmt','yuv444p','-crf','0','-preset','ultrafast','-threads','2','-metadata',"title=Aspect $name",$movie))
    [void](Invoke-Phase0Tool $ff @('-nostdin','-v','error','-n','-hwaccel','none','-i',$movie,'-frames:v','1','-f','rawvideo','-pix_fmt','rgb24',$decoded))
    $ref=[ActualSizeRuler]::Reference($decoded,$w,$h)
    foreach($axis in $ref){if($axis.Edges.Count -ne 12 -or $axis.First -ne 0 -or $axis.End -ne $axis.Size){throw 'Software decode lost calibration edges.'}}
    $sources[$name]=[ordered]@{sha256=(Get-FileHash $movie).Hash;referenceSha256=(Get-FileHash $decoded).Hash;width=$w;height=$h;horizontal=$ref[0];vertical=$ref[1]}
}
function Pause-Ruler {
    Send-Key 0x4b
    Wait-Aspect {[PlayerReviewWindows]::ButtonName($window,$process.Id,103) -ceq 'Play'} 'Calibration clip did not pause.'
    Start-Sleep -Milliseconds 160
}
function Read-Transport {
    return @([PlayerReviewWindows]::ButtonName($window,$process.Id,103),[PlayerReviewWindows]::Position($window,$process.Id))
}
function Ruler-Menu([bool]$checked,[bool]$enabled,[switch]$Click) {
    Focus-Player
    [FolderNavigationMenu]::Open($window,$process.Id)
    try {
        Wait-Aspect {[FolderNavigationMenu]::PointAt($window,$process.Id,-1,$false,'Framing')} 'The Framing submenu was unavailable.'
        Wait-Aspect {$null -ne [FolderNavigationMenu]::Read($process.Id,356)} 'The Actual size menu entry was unavailable.'
        $row=[FolderNavigationMenu]::Read($process.Id,356)
        $observations.Add([ordered]@{case='menu';label=$row.Text;checked=$row.Checked;enabled=$row.Enabled})
        if(!$row.Text.Contains('1:1') -or $row.Checked -ne $checked -or $row.Enabled -ne $enabled){throw 'The displayed actual-size menu state was incorrect.'}
        if($Click -and ![FolderNavigationMenu]::PointAt($window,$process.Id,356,$true)){throw 'Could not click the actual-size item.'}
    } finally {if(!$Click){[PlayerReviewWindows]::DismissMenu($window,$process.Id)}}
    Focus-Player
}
function Match-Axis($actual,$source,[double]$scale,[double]$shift,[double]$tolerance) {
    $offset=($actual.Size-$source.Size*$scale)/2+$shift
    $first=[Math]::Max(0,$offset)
    $end=[Math]::Min($actual.Size,$offset+$source.Size*$scale)
    if([Math]::Abs($first-$actual.First) -gt $tolerance -or [Math]::Abs($end-$actual.End) -gt $tolerance){return $false}
    $expected=@(foreach($edge in $source.Edges){$p=$offset+$edge*$scale;if($p -gt 0.5 -and $p -lt $actual.Size-0.5){$p}})
    if($actual.Edges.Count -ne $expected.Count -or $expected.Count -lt 2){return $false}
    for($i=0;$i -lt $expected.Count;$i++){if([Math]::Abs($actual.Edges[$i]-$expected[$i]) -gt $tolerance){return $false}}
    return $true
}
function Check-Ruler([string]$name,[string]$label,[string]$mode='fit',[double]$relative=1,[double]$shiftX=0,[double]$shiftY=0) {
    [SeekPreviewWindows]::Leave($window,$process.Id)
    $src=$sources[$name]
    $entry=[ordered]@{case=$label;mode=$mode;horizontal=$null;vertical=$null;geometry=$null;scale=0;shift=@($shiftX,$shiftY)}
    try {
        Wait-Aspect {
            $g=Read-Geometry; $r=$g.Client
            $x=$r.Left+[int][Math]::Floor($r.Width/2);$y=$r.Top+[int][Math]::Floor($r.Height/2)
            $entry.geometry=$g
            $entry.scale=if($mode -eq 'native'){1.0}else{$relative*[Math]::Min($r.Width/$src.width,$r.Height/$src.height)}
            $entry.horizontal=[ActualSizeRuler]::Screen($window,$process.Id,$r.Left,$y,$r.Width,$true)
            $entry.vertical=[ActualSizeRuler]::Screen($window,$process.Id,$x,$r.Top,$r.Height,$false)
            $tolerance=if($mode -eq 'native'){1.0}else{2.0}
            (Match-Axis $entry.horizontal $src.horizontal $entry.scale $shiftX $tolerance) -and (Match-Axis $entry.vertical $src.vertical $entry.scale $shiftY $tolerance)
        } "The composed $label ruler did not match the independently decoded coordinates." 5500
    } finally {$observations.Add($entry)}
}
function Open-Ruler([string]$name) {
    Open-Source $name
    Pause-Ruler
    Check-Ruler $name "$name opening fit"
}
New-Ruler 'ruler-small' 320 180
if($Baseline) {
    Start-Player
    Test-Case 'PIXEL-MAP negative control' {
        Open-Ruler 'ruler-small'
        Send-Key 0x5a
        Check-Ruler 'ruler-small' 'pre-change Z' 'native'
    }
    return
}
New-Ruler 'ruler-large' 2560 1440
Start-Player
Test-Case 'PIXEL-MAP' {
    foreach($name in 'ruler-small','ruler-large') {
        Open-Ruler $name
        $g=Read-Geometry
        $src=$sources[$name]
        if(($name -eq 'ruler-small' -and ($g.Client.Width -le $src.width -or $g.Client.Height -le $src.height)) -or ($name -eq 'ruler-large' -and ($g.Client.Width -ge $src.width -or $g.Client.Height -ge $src.height))){throw 'This window did not establish the required larger/smaller crop.'}
        $before=Read-Transport
        Send-Key 0x5a
        Check-Ruler $name "$name native" 'native'
        if(!(Same-Rect $g.Window (Read-Geometry).Window) -or (Compare-Object $before (Read-Transport))){throw 'A view toggle changed transport or window placement.'}
        Ruler-Menu $true $true
    }
}
Test-Case 'PIXEL-RESIZE' {
    Open-Ruler 'ruler-small'
    Ruler-Menu $false $true -Click
    Check-Ruler 'ruler-small' 'menu actual' 'native'
    $before=(Read-Geometry).Client
    [AspectReviewWindows]::Drag($window,$process.Id,11,-62)
    Wait-Aspect {(Read-Geometry).Client.Width -le $before.Width-8} 'Restored window did not shrink.'
    Check-Ruler 'ruler-small' 'resized actual' 'native'
    Send-Key 0x5a
    Check-Ruler 'ruler-small' 'resized fit'
    Ruler-Menu $false $true
    Send-Key 0x5a
    Send-Key 0x30 1
    Check-Ruler 'ruler-small' 'fit key clears actual'
    Ruler-Menu $false $true
}
Test-Case 'PIXEL-FRAMING' {
    Open-Ruler 'ruler-large'
    $position=Read-Transport
    Send-Key 0xbb 1
    $zoom=[Math]::Pow(2,.25)
    Check-Ruler 'ruler-large' 'ordinary zoom' 'fit' $zoom
    Send-Key 0x27 3
    $width=(Read-Geometry).Client.Width
    Check-Ruler 'ruler-large' 'ordinary pan' 'fit' $zoom ($width*.08)
    Send-Key 0x5a
    Check-Ruler 'ruler-large' 'center actual after pan' 'native'
    Send-Key 0x27 3
    Check-Ruler 'ruler-large' 'native pan' 'native' 1 ($width*.08)
    for($i=0;$i -lt 35;$i++){Send-Key 0x27 3;Start-Sleep -Milliseconds 40}
    $limit=($sources['ruler-large'].width-$width)/2
    Check-Ruler 'ruler-large' 'native pan right limit' 'native' 1 $limit
    Send-Key 0x30 1
    Check-Ruler 'ruler-large' 'fit reset'
    if(Compare-Object $position (Read-Transport)){throw 'Framing changed the paused transport.'}
}
Test-Case 'PIXEL-SOURCE' {
    Open-Ruler 'ruler-small'
    Send-Key 0x5a
    Check-Ruler 'ruler-small' 'before replacement' 'native'
    Open-Ruler 'ruler-large'
    Ruler-Menu $false $true
    Start-Sleep -Milliseconds 300
    Check-Ruler 'ruler-large' 'replacement remains fit'
    Send-Key 0x57 3
    Wait-Aspect {$process.Refresh();$process.MainWindowTitle -eq 'Lightweight Player'} 'The source remained open.'
    Ruler-Menu $false $false
    Open-Ruler 'ruler-small'
}
