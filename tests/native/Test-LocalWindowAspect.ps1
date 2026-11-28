#requires -Version 5.1
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [switch]$Baseline,
    [switch]$PerimeterOnly,
    [switch]$ActualSizeOnly
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'window-aspect'
$tools=Open-Phase0Tools $BinDirectory
$exe=(Get-Phase0LocalItem $Executable).FullName
$process=$null
$window=[IntPtr]::Zero
$cases=[Collections.Generic.List[object]]::new()
$observations=[Collections.Generic.List[object]]::new()
$sources=@{}
$report=[ordered]@{test='LOCAL-WINDOW-ASPECT';utc=[DateTime]::UtcNow.ToString('o');os=[Environment]::OSVersion.Version.ToString();playerSha256=(Get-FileHash -LiteralPath $exe).Hash;runtimeSha256=(Get-FileHash -LiteralPath (Join-Path (Split-Path -Parent $exe) 'runtime/mpv.exe')).Hash;acceptanceSha256=(Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/LOCAL-WINDOW-ASPECT.md')).Hash;baseline=[bool]$Baseline;cases=$cases;observations=$observations;fixtures=$sources}
function Wait-Aspect([scriptblock]$condition,[string]$description,[int]$ms=6500) {
    $watch=[Diagnostics.Stopwatch]::StartNew()
    do {if(& $condition){return}; Start-Sleep -Milliseconds 45}while($watch.ElapsedMilliseconds -lt $ms)
    throw $description
}
function Test-Case([string]$id,[scriptblock]$action) {
    try { & $action; $cases.Add([ordered]@{id=$id;status='PASS'}); Write-Host "$id PASS" }
    catch { $reason=$_.Exception.GetBaseException().Message; $cases.Add([ordered]@{id=$id;status='FAIL';reason=$reason}); Write-Host "$id FAIL $reason" }
}
function Focus-Player {
    Wait-Aspect { [PlayerReviewWindows]::ActivateExpected($window,$process.Id,$window) -or [FolderNavigationMenu]::ActivateFreshPlayer($window,$process.Id) } 'Could not focus the generated player.'
}
function Send-Key([int]$code,[int]$mod=0) {
    Focus-Player
    [PlayerReviewWindows]::Key($window,$process.Id,$mod,$code)
}
function Start-Player([string]$name='') {
    $start=New-Object Diagnostics.ProcessStartInfo
    $start.FileName=$exe; $start.WorkingDirectory=Split-Path -Parent $exe; $start.UseShellExecute=$false
    if($name){$start.Arguments='"'+(Join-Path $run "$name.mp4")+'"'}
    $script:process=[Diagnostics.Process]::Start($start)
    Wait-Aspect {$script:window=[PlayerReviewWindows]::MainWindow($process.Id);$window -ne [IntPtr]::Zero} 'No visible player window.'
    $script:first=[AspectReviewWindows]::Read($window,$process.Id)
    Focus-Player
    if($name){Wait-Aspect {$process.Refresh();$process.MainWindowTitle.Contains("Aspect $name")} 'The command-line movie title did not appear.'}
}
function Stop-Player {
    if($process -and !$process.HasExited){
        [PlayerReviewWindows]::CancelOwnDialog($window,$process.Id)
        [PlayerReviewWindows]::Close($window,$process.Id)
        if(!$process.WaitForExit(5000)){throw 'The generated player did not close.'}
    }
}
function Open-Source([string]$name,[switch]$WithoutTitleWait) {
    $ext=if($name -eq 'audio'){'wav'}else{'mp4'}
    Send-Key 0x4f 1
    Wait-Aspect {[PlayerReviewWindows]::Dialog($window,$process.Id) -ne [IntPtr]::Zero} 'Owned Open file dialog unavailable.'
    $dialog=[PlayerReviewWindows]::Dialog($window,$process.Id)
    Start-Sleep -Milliseconds 150
    [PlayerReviewWindows]::Submit($window,$process.Id,$dialog,(Join-Path $run "$name.$ext"))
    Wait-Aspect {[PlayerReviewWindows]::Dialog($window,$process.Id) -eq [IntPtr]::Zero} 'Owned file dialog remained open.'
    Focus-Player
    if(!$WithoutTitleWait){Wait-Aspect {$process.Refresh();$process.MainWindowTitle.Contains("Aspect $name")} "Did not open generated $name source."}
}
function Read-Geometry { return [AspectReviewWindows]::Read($window,$process.Id) }
function Same-Rect($a,$b,[int]$slop=0) {
    return ([Math]::Abs($a.Left-$b.Left) -le $slop -and [Math]::Abs($a.Right-$b.Right) -le $slop -and [Math]::Abs($a.Top-$b.Top) -le $slop -and [Math]::Abs($a.Bottom-$b.Bottom) -le $slop)
}
function Right-Ratio($geometry,[double]$ratio) {
    $w=$geometry.Client.Width; $h=$geometry.Client.Height
    return ($w -gt 0 -and $h -gt 0 -and [Math]::Min([Math]::Abs($w-$h*$ratio),[Math]::Abs($h-$w/$ratio)) -le 1.00001)
}
function Expect-Ratio([string]$name,[double]$ratio) {
    try {Wait-Aspect {Right-Ratio (Read-Geometry) $ratio} "Restored canvas for $name did not match $ratio." 4500}
    finally {$g=Read-Geometry;$observations.Add([ordered]@{case=$name;expected=$ratio;geometry=$g})}
    return $g
}
function Fixture([string]$name,[string]$coded,[string]$sar,[int]$rotate=0,[string]$baseMovie='wide') {
    $file=Join-Path $run "$name.mp4"
    # Different colors at all four clipped corners, the centers of all four edges, and the center.
    $filter="color=c=0xB05D37:s=${coded}:r=5:d=20,drawbox=x=0:y=0:w=iw/9:h=ih:c=0x20E050:t=fill,drawbox=x=iw*8/9:y=0:w=iw:h=ih:c=0x4030E0:t=fill,drawbox=x=0:y=0:w=iw:h=ih/9:c=0xE8C030:t=fill,drawbox=x=0:y=ih*8/9:w=iw:h=ih:c=0x30C8D8:t=fill,drawbox=x=0:y=0:w=iw/9:h=ih/9:c=0xEE3030:t=fill,drawbox=x=iw*8/9:y=0:w=iw:h=ih/9:c=0xE030BB:t=fill,drawbox=x=0:y=ih*8/9:w=iw/9:h=ih:c=0x95B820:t=fill,drawbox=x=iw*8/9:y=ih*8/9:w=iw:h=ih:c=0x7055A0:t=fill,setsar=$sar"
    if($rotate) {
        [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-display_rotation:v:0',"$rotate",'-i',(Join-Path $run "$baseMovie.mp4"),'-map','0:v:0','-c','copy','-metadata',"title=Aspect $name",$file))
    } else {
        [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i',$filter,'-an','-c:v','libx264','-preset','ultrafast','-threads','2','-pix_fmt','yuv420p','-metadata',"title=Aspect $name",$file))
    }
    $info=Invoke-Phase0Tool $tools['ffprobe.exe'].Name @('-v','error','-select_streams','v:0','-show_entries','stream=width,height,sample_aspect_ratio,display_aspect_ratio:stream_side_data=rotation','-of','json',$file) | ConvertFrom-Json
    $v=$info.streams[0];$bits=$sar.Split('/');$codedWH=$coded.Split('x')
    if($v.width -ne [int]$codedWH[0] -or $v.height -ne [int]$codedWH[1] -or $v.sample_aspect_ratio -ne ($bits -join ':') -or ($rotate -and [math]::Abs($v.side_data_list[0].rotation) -ne 90)){throw "Generated $name has unexpected display metadata."}
    $aspect=[double]$v.width*$bits[0]/($v.height*[int]$bits[1])
    if($rotate){$aspect=1.0/$aspect}
    $rgb=Join-Path $run "$name.rgb"
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-i',$file,'-frames:v','1','-vf','scale=64:64:flags=neighbor','-f','rawvideo','-pix_fmt','rgb24',$rgb))
    $bytes=[IO.File]::ReadAllBytes($rgb)
    if($bytes.Length -ne 3*64*64){throw 'Decoded geometry oracle is incomplete.'}
    $ref=@(foreach($p in @(@(0,32),@(63,32),@(32,0),@(32,63),@(3,3),@(60,3),@(3,60),@(60,60),@(32,32))) {
        $i=3*($p[1]*64+$p[0]); 65536*[int]$bytes[$i]+256*[int]$bytes[$i+1]+[int]$bytes[$i+2]
    })
    if(@($ref|Select-Object -Unique).Count -ne 9){throw "The $name reference lost a corner or edge."}
    $sources[$name]=[ordered]@{sha256=(Get-FileHash $file).Hash;lastWrite=(Get-Item -LiteralPath $file).LastWriteTimeUtc.Ticks;coded=$coded;sar=$v.sample_aspect_ratio;storedDar=$v.display_aspect_ratio;rotation=$rotate;displayAspect=$aspect;referenceRgb=$ref}
}
function Matching-Colors($actual,$expected) {
    if($actual.Count -ne $expected.Count -or !$actual.Count){return $false}
    for($i=0;$i -lt $expected.Count;$i++){foreach($shift in 0,8,16){if([Math]::Abs((($actual[$i] -shr $shift) -band 255)-(($expected[$i] -shr $shift) -band 255)) -gt 38){return $false}}}
    return $true
}
function Check-View([string]$name) {
    $g=Expect-Ratio $name $sources[$name].displayAspect
    if($g.Window.Left -lt $g.Work.Left -or $g.Window.Top -lt $g.Work.Top -or $g.Window.Right -gt $g.Work.Right -or $g.Window.Bottom -gt $g.Work.Bottom){throw 'Automatic placement exceeded the work area.'}
    [SeekPreviewWindows]::Leave($window,$process.Id)
    $sample=@{actual=@()}
    try {Wait-Aspect {$sample.actual=[AspectReviewWindows]::Colors($window,$process.Id); Matching-Colors $sample.actual $sources[$name].referenceRgb} "Visible fitted edge or corner colors differ for $name."}
    finally {$observations.Add([ordered]@{case="$name-pixels";edgeInset=2;actualRgb=$sample.actual})}
    if(!(Same-Rect $g.Window (Read-Geometry).Window)){throw 'Stable geometry changed during overlay hiding.'}
}
function Check-Perimeter([string]$movie,[string]$label) {
    $different=@()
    foreach($inset in 0,1,2){
        $rgb=[AspectReviewWindows]::Perimeter($window,$process.Id,$inset)
        $matchesRef=Matching-Colors $rgb $sources[$movie].referenceRgb[0..3]
        $observations.Add([ordered]@{case="$label-perimeter";inset=$inset;rgb=$rgb;matchesReference=$matchesRef})
        if(!$matchesRef){$different+=@($inset)}
    }
    if($different.Count){throw ("Edge color differs at physical client inset(s) "+($different -join ',')+'.')}
}
function Check-Drags([string]$label,[double]$ratio,[int[]]$hits){
    foreach($hit in $hits){foreach($distance in -38,38) {
        $before=(Read-Geometry).Window
        [AspectReviewWindows]::Drag($window,$process.Id,$hit,$distance)
        Start-Sleep -Milliseconds 120
        $g=Read-Geometry; $after=$g.Window
        $observations.Add([ordered]@{case="$label-drag";hit=$hit;distance=$distance;before=$before;after=$after;client=$g.Client})
        if(!(Right-Ratio $g $ratio)){throw "Drag $hit lost the display aspect."}
        $left=$hit -in 10,13,16; $right=$hit -in 11,14,17; $top=$hit -in 12,13,14; $bottom=$hit -in 15,16,17
        if((($left -or $right) -and ($after.Width-$before.Width)*[Math]::Sign($distance) -lt 3) -or (($top -or $bottom) -and ($after.Height-$before.Height)*[Math]::Sign($distance) -lt 3)){throw "Drag $hit did not resize in the requested direction."}
        if(($left -and $after.Right -ne $before.Right) -or ($right -and $after.Left -ne $before.Left) -or ($top -and $after.Bottom -ne $before.Bottom) -or ($bottom -and $after.Top -ne $before.Top)){throw "Drag $hit moved its opposite anchor."}
    }}
}
try {
    foreach($helper in 'PlayerReviewWindows','SeekPreviewWindows','AspectReviewWindows'){Add-Type -Path (Join-Path $PSScriptRoot "$helper.cs")}
    Add-Type -Path (Join-Path $PSScriptRoot 'FolderNavigationMenu.cs') -ReferencedAssemblies System.Drawing.dll
    [void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
    if($ActualSizeOnly) {
        . (Join-Path $PSScriptRoot 'ActualSizeCases.ps1')
        if(@($cases | Where-Object status -ne 'PASS').Count){throw 'Actual size verification failed. See private result.json.'}
        return
    }
    Fixture wide '384x216' '1/1'
    Fixture standard '320x240' '1/1'
    Fixture tall '216x384' '1/1'
    Fixture anamorphic '360x240' '8/9'
    Fixture rotated '384x216' '1/1' 90
    Fixture rotatedAnamorphic '360x240' '8/9' 90 'anamorphic'
    $movies=@('wide','standard','tall','anamorphic','rotatedAnamorphic','rotated')
    if($PerimeterOnly){
        Fixture large '2560x1920' '1/1'
        $movies+=@('large')
    }
    $audio=Join-Path $run 'audio.wav'
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i','anullsrc=r=48000:cl=mono','-t','5','-metadata','title=Aspect audio',$audio))
    $default=16.0/9.0
    Start-Player
    if(!$PerimeterOnly){
        Test-Case 'ASPECT-DEFAULT empty' { $observations.Add([ordered]@{case='first-visible';geometry=$first}); if(!(Right-Ratio $first $default)){throw 'First visible empty placement was not 16:9.'} }
        Test-Case 'ASPECT-DRAG empty' {Check-Drags empty $default @(11,17)}
    }
    foreach($movie in $movies){
        Test-Case "ASPECT-OPEN/FIT $movie" {if($movie -eq 'tall'){[AspectReviewWindows]::MoveToWorkEdge($window,$process.Id)}; Open-Source $movie; Check-View $movie}
        if($PerimeterOnly){
            Test-Case "ASPECT-PERIMETER $movie" {Check-Perimeter $movie $movie}
        } elseif($movie -eq 'standard' -and !$Baseline){Test-Case 'ASPECT-DRAG all' {Check-Drags standard (4.0/3) @(10,11,12,15,13,14,16,17)}}
    }
    if($PerimeterOnly){
        Test-Case 'ASPECT-DEFAULT rapid open and close' {
            Open-Source tall; Check-View tall
            Open-Source large -WithoutTitleWait
            Send-Key 0x57 3
            Wait-Aspect {$process.Refresh();$process.MainWindowTitle -eq 'Lightweight Player'} 'The replacement source did not close.'
            [void](Expect-Ratio 'rapid-close empty' $default)
            $stable=[Diagnostics.Stopwatch]::StartNew()
            do {
                if(!(Right-Ratio (Read-Geometry) $default)){throw 'A later source update resized the empty window.'}
                Start-Sleep -Milliseconds 35
            } while($stable.ElapsedMilliseconds -lt 900)
        }
        foreach($movie in 'wide','standard','rotatedAnamorphic','large'){
            Test-Case "ASPECT-PERIMETER resized $movie" {
                Open-Source $movie; Check-View $movie
                $before=(Read-Geometry).Window
                [AspectReviewWindows]::Drag($window,$process.Id,11,-37)
                Start-Sleep -Milliseconds 150
                $g=Read-Geometry
                $observations.Add([ordered]@{case="$movie-resized";geometry=$g;before=$before})
                if($g.Window.Width -ge $before.Width-2 -or $g.Window.Left -ne $before.Left){throw 'Physical drag failed to shrink the verified canvas.'}
                Check-View $movie; Check-Perimeter $movie "$movie-resized"
            }
        }
    }
    if(!$Baseline -and !$PerimeterOnly){
        Test-Case 'ASPECT-FIT controls' {
            $before=(Read-Geometry).Window; Send-Key 0xbb 1; Send-Key 0x27 3
            Start-Sleep -Milliseconds 250
            if(!(Same-Rect $before (Read-Geometry).Window)){throw 'Zoom or pan resized the player.'}
            Send-Key 0x30 1; Check-View rotated
            if(!(Same-Rect $before (Read-Geometry).Window)){throw 'Resetting the zoom resized the player.'}
        }
        Test-Case 'ASPECT-SYSTEM maximize' {
            [AspectReviewWindows]::SystemCommand($window,$process.Id,$true)
            Wait-Aspect {$g=Read-Geometry;$g.Maximized -and (Same-Rect $g.Client $g.Work 1)} 'Maximize did not occupy the work area.'
            Open-Source standard
            Wait-Aspect {$g=Read-Geometry;$g.Maximized -and (Same-Rect $g.Client $g.Work 1)} 'New source disturbed maximize.'
            [AspectReviewWindows]::SystemCommand($window,$process.Id,$false); Check-View standard
        }
        Test-Case 'ASPECT-SYSTEM fullscreen' {
            Send-Key 0x7a
            Wait-Aspect {$g=Read-Geometry;Same-Rect $g.Client $g.Monitor 1} 'Fullscreen did not occupy the monitor.'
            Open-Source tall
            Wait-Aspect {$g=Read-Geometry;Same-Rect $g.Client $g.Monitor 1} 'New source disturbed fullscreen.'
            Send-Key 0x1b; Check-View tall
            Send-Key 0x7a; Wait-Aspect {$g=Read-Geometry;Same-Rect $g.Client $g.Monitor 1} 'Fullscreen did not re-enter.'
            Send-Key 0x57 3
            Wait-Aspect {$process.Refresh();$process.MainWindowTitle -eq 'Lightweight Player'} 'Source did not close.'
            Send-Key 0x1b; [void](Expect-Ratio 'closed while fullscreen' $default)
        }
        Test-Case 'ASPECT-DEFAULT audio and close' {
            Open-Source tall; Check-View tall; Open-Source audio; [void](Expect-Ratio 'audio-only' $default)
            Open-Source rotated; Check-View rotated; Send-Key 0x57 3; [void](Expect-Ratio 'close source' $default)
        }
        Test-Case 'ASPECT-SYSTEM snap' {
            Open-Source wide; Check-View wide
            [AspectReviewWindows]::SnapChord($window,$process.Id,$true)
            Wait-Aspect {[AspectReviewWindows]::IsSnapped($window,$process.Id)} 'Windows did not arrange the player.'
            Start-Sleep -Milliseconds 300
            $snapped=Read-Geometry
            $observations.Add([ordered]@{case='Windows snap';geometry=$snapped})
            if($snapped.Maximized -or $snapped.Window.Width -ge $snapped.Work.Width){throw 'Windows did not provide a snapped column.'}
            Open-Source tall
            Start-Sleep -Milliseconds 400
            if(![AspectReviewWindows]::IsSnapped($window,$process.Id) -or !(Same-Rect $snapped.Window (Read-Geometry).Window 1)){throw 'Opening a movie changed the Windows Snap placement.'}
            [AspectReviewWindows]::SnapChord($window,$process.Id,$false)
            Wait-Aspect {![AspectReviewWindows]::IsSnapped($window,$process.Id)} 'Windows did not restore the snapped column.'
            Check-View tall
        }
        Test-Case 'ASPECT-OPEN command line' {Stop-Player;Start-Player rotated;Check-View rotated}
    }
    Test-Case 'source integrity' {
        foreach($name in $sources.Keys){$f=Join-Path $run "$name.mp4";if((Get-FileHash $f).Hash -ne $sources[$name].sha256 -or (Get-Item $f).LastWriteTimeUtc.Ticks -ne $sources[$name].lastWrite){throw "Changed generated $name fixture."}}
    }
} finally {
    try {Stop-Player} finally {
        foreach($h in $tools.Values){$h.Dispose()}
        Write-Phase0Json (Join-Path $run 'result.json') $report
        Write-Output $run
    }
}
if(@($cases | Where-Object status -ne 'PASS').Count){throw 'Window aspect verification failed. See private result.json.'}
