# Focused cases for Test-LocalDockControls.ps1 -FullscreenTimeline.
function CheckFullscreen([string]$tag){
    $before=Bounds
    $policy=[FullscreenDockWindows]::Corners($w,$proc.Id)
    Key 0x7a
    try{
        WaitFor {$g=[AspectReviewWindows]::Read($w,$proc.Id);$g.Window.Width -eq $g.Monitor.Width -and $g.Window.Height -eq $g.Monitor.Height} 'Fullscreen did not cover the monitor bounds.'
        $g=[AspectReviewWindows]::Read($w,$proc.Id)
        $monitor=[Drawing.Rectangle]::FromLTRB($g.Monitor.Left,$g.Monitor.Top,$g.Monitor.Right,$g.Monitor.Bottom)
        $client=[GlassReviewWindows]::Client($w,$proc.Id)
        $current=[FullscreenDockWindows]::Corners($w,$proc.Id)
        $corners=[FullscreenDockWindows]::ExposedCorners($w,$proc.Id,$monitor)
        $owned=[FullscreenDockWindows]::PlayerCorners($w,$proc.Id,$monitor)
        $e[$tag]=[ordered]@{monitor=@($monitor.Width,$monitor.Height);client=@($client.Width,$client.Height);aligned=$client.Equals($monitor);windowedCornerPreference=$policy;fullscreenCornerPreference=$current;underlayVisibleAtCorners=@($corners);actualCornerHitBelongsToPlayer=@($owned)}
    }finally{Key 0x1b}
    WaitFor {(Bounds).Equals($before)} 'Leaving fullscreen did not restore original bounds.'
    $after=[FullscreenDockWindows]::Corners($w,$proc.Id);$e[$tag].restoredCornerPreference=$after
    Need ($client.Equals($monitor) -and $current -eq 1 -and $policy -eq $after -and !@($corners|Where-Object {$_ -ne 0}).Count -and !($owned -contains $false)) 'Fullscreen corner compositor preference, coverage or restore was incorrect.'
}
function TouchMode {
    $c=[GlassReviewWindows]::Client($w,$proc.Id)
    [SeekPreviewWindows]::TapAt($w,$proc.Id,($c.Left+$c.Width*.3),($c.Top+$c.Height*.38))
    WaitFor {[SeekPreviewWindows]::RailVisible($w,$proc.Id)} 'Could not reveal touch controls.'
    Start-Sleep -Milliseconds 170
}
function RailMeasure([string]$tag,[bool]$touch){
    if(!$touch){[void](Dock ($tag+'Dock'))}
    $rail=[GlassReviewWindows]::Child($w,$proc.Id,106)
    $hit=[GlassReviewWindows]::Bounds($rail,$proc.Id)
    $dock=[GlassReviewWindows]::Bounds([SmoothReviewPixels]::GetParent($rail),$proc.Id)
    $s=$report.dpi/96.0
    $edge=@(($hit.Left-$dock.Left),($dock.Right-$hit.Right))
    $file=Join-Path $run ($tag+'.png')
    $paint=[FullscreenDockWindows]::Rail($w,$proc.Id,$dock,$hit,$report.dpi,$file)
    $e[$tag]=[ordered]@{dock=@($dock.Width,$dock.Height);hitMarginsPx=$edge;paintedMarginsPx=@($paint);hitHeight=$hit.Height;railBottom=$hit.Bottom-$dock.Top;image=($tag+'.png')}
    Need (($edge|Measure-Object -Maximum).Maximum -le 24*$s+1 -and ($edge|Measure-Object -Minimum).Minimum -ge 0) 'Seek hit region does not span the dock between ordinary side paddings.'
    Need (($paint|Measure-Object -Maximum).Maximum -le 32*$s+1) 'Observed track ink does not reach both side paddings.'
    if($touch){Need ($hit.Height -ge 44*$s-1) 'Touch rail lost its full hit height.'}
}
function ButtonTap($child){
    $r=[GlassReviewWindows]::Bounds($child,$proc.Id)
    [SeekPreviewWindows]::TapAt($w,$proc.Id,($r.Left+$r.Width/2),($r.Top+$r.Height/2))
}
function OpenTouchSpeed{
    ButtonTap ([GlassReviewWindows]::Child($w,$proc.Id,114))
    WaitFor {$null -ne (Pop)} 'Speed touch did not open a visible control.'
}
function CloseSurface{if((Pop)){Key 0x1b;WaitFor {!(Pop)} 'Chooser would not dismiss.'}}
function PausedPlayback{
    Key 0x4b
    WaitFor {[PlayerReviewWindows]::ButtonName($w,$proc.Id,103) -eq 'Play'} 'Playback did not pause.'
}
StartPlayer;Size 1440
Case 'FS-EMPTY' {CheckFullscreen 'fullscreenEmpty'}
Case 'SEEK-EMPTY-MOUSE' {RailMeasure 'emptyMouse' $false}
StopPlayer;StartPlayer $square;Size 1440
Case 'FS-PLAYING' {CheckFullscreen 'fullscreenPlaying'}
Case 'SEEK-WIDE-MOUSE' {RailMeasure 'wideMouse' $false}
Case 'SEEK-WIDE-TOUCH' {TouchMode;RailMeasure 'wideTouch' $true}
Case 'SEEK-NARROW-MOUSE' {
    Size 840
    RailMeasure 'narrowMouse' $false
    PausedPlayback
    [void](Dock 'seekRoute')
    $positions=@(foreach($ratio in .025,.965){
        [void][SeekPreviewWindows]::Hover($w,$proc.Id,$ratio);Click
        WaitFor {$q=[PlayerReviewWindows]::Position($w,$proc.Id);[Math]::Abs($q-$ratio*1000) -lt 20} 'The seek result did not reach the selected end.'
        [PlayerReviewWindows]::Position($w,$proc.Id)
    })
    $e.endPositionsPermille=$positions
    RailMeasure 'narrowSeekEnd' $false
    $clockPixels=[FullscreenDockWindows]::Clocks((Join-Path $run 'narrowMouse.png'),(Join-Path $run 'narrowSeekEnd.png'),$e.narrowMouse.railBottom,$report.dpi)
    $e.clockPixelsBelowRail=@{elapsedInk=$clockPixels[0];durationInk=$clockPixels[1];elapsedChanged=$clockPixels[2];durationChanged=$clockPixels[3]}
    Need ($clockPixels[0] -gt 45 -and $clockPixels[1] -gt 45 -and $clockPixels[2] -gt 20 -and $clockPixels[3] -lt 12) 'The two clock regions below the rail did not show elapsed-time movement beside a stable duration.'
}
Case 'SEEK-NARROW-TOUCH' {
    Size 840;TouchMode
    RailMeasure 'narrowTouch' $true
    PausedPlayback
    $rail=[GlassReviewWindows]::Bounds([GlassReviewWindows]::Child($w,$proc.Id,106),$proc.Id)
    foreach($ratio in .035,.95){
        [SeekPreviewWindows]::TapAt($w,$proc.Id,($rail.Left+$rail.Width*$ratio),($rail.Top+$rail.Height/2))
        WaitFor {[Math]::Abs([PlayerReviewWindows]::Position($w,$proc.Id)-1000*$ratio) -lt 22} 'Touch did not seek at the selected end.'
    }
}
Case 'SPEED-TOUCH' {
    PausedPlayback;Key 0xdc
    TouchMode
    # Tapping video when controls were visible can change play/pause. Reestablish the
    # paused precondition via K without a mouse move, retaining touch layout.
    PausedPlayback
    $pos=[PlayerReviewWindows]::Position($w,$proc.Id)
    OpenTouchSpeed
    $panel=Panel
    if($panel -eq [IntPtr]::Zero){
        $native=[FolderNavigationMenu]::Read($proc.Id,331)
        $e.legacyMenuObserved=($null -ne $native)
        throw 'The dock still exposes the former transient menu.'
    }
    $pbox=[GlassReviewWindows]::Bounds($panel,$proc.Id)
    $client=[GlassReviewWindows]::Client($w,$proc.Id)
    Need ($client.Contains($pbox)) 'Chooser extends beyond the window.'
    $sizes=@(foreach($k in 330,331,332,2){
        $child=[FullscreenDockWindows]::GetDlgItem($panel,$k);$b=[GlassReviewWindows]::Bounds($child,$proc.Id)
        Need ($b.Width -ge 44*$report.dpi/96-1 -and $b.Height -ge 44*$report.dpi/96-1 -and $pbox.Contains($b)) 'Touch action is below 44 logical pixels or extends beyond the chooser.'
        [ordered]@{command=$k;caption=[FullscreenDockWindows]::Name($child,$proc.Id);px=@($b.Width,$b.Height)}
    });$e.touchActions=$sizes
    $e.chooser=@($pbox.Width,$pbox.Height)
    $p=[SmoothReviewPixels]::GetParent([GlassReviewWindows]::Child($w,$proc.Id,106))
    $e.hintOverChooser=[SeekPreviewWindows]::VisibleHint($w,$proc.Id) -ne [IntPtr]::Zero
    [DockReviewInput]::SaveMenu($w,$proc.Id,$panel,$client,[GlassReviewWindows]::Bounds($p,$proc.Id),$pbox,(Join-Path $run 'speed-sheet.png'))
    Need (!$e.hintOverChooser) 'The seek hint remains over the visible speed chooser.'
    foreach($pair in @(@(331,'1.1'),@(331,'1.2'),@(330,'1.1'),@(332,'1'))){
        if((Panel) -eq [IntPtr]::Zero){OpenTouchSpeed}
        PanelAction $pair[0] $true;ExpectedRate $pair[1]
        if((Panel) -ne [IntPtr]::Zero){
            WaitFor {[FullscreenDockWindows]::Name([FullscreenDockWindows]::GetDlgItem((Panel),1),$proc.Id).Contains($pair[1]+[char]0xd7)} 'Chooser readout did not follow the applied speed.'
        }
    }
    if((Panel) -ne [IntPtr]::Zero){PanelAction 2 $true}
    Need ([PlayerReviewWindows]::ButtonName($w,$proc.Id,103) -eq 'Play' -and [Math]::Abs([PlayerReviewWindows]::Position($w,$proc.Id)-$pos) -le 1) 'Speed adjustment changed pause or position.'
    OpenTouchSpeed
    $blank=[GlassReviewWindows]::Client($w,$proc.Id)
    $pbox=[GlassReviewWindows]::Bounds((Panel),$proc.Id)
    $dock=[GlassReviewWindows]::Bounds([SmoothReviewPixels]::GetParent([GlassReviewWindows]::Child($w,$proc.Id,106)),$proc.Id)
    $outside=@(foreach($fx in .82,.12,.52){foreach($fy in .25,.38,.52){
        $point=[Drawing.Point]::new([int]($blank.Left+$blank.Width*$fx),[int]($blank.Top+$blank.Height*$fy))
        if(!$pbox.Contains($point) -and !$dock.Contains($point)){$point}
    }})[0]
    Need ($null -ne $outside) 'No exposed picture beside the speed panel.'
    $e.outsideTouch=[ordered]@{panel=[string]$pbox;point=@($outside.X,$outside.Y);insidePanel=$pbox.Contains($outside);insideDock=$dock.Contains($outside)}
    [SeekPreviewWindows]::TapAt($w,$proc.Id,$outside.X,$outside.Y)
    WaitFor {!(Pop)} 'Outside touch did not dismiss the speed chooser.'
    Start-Sleep -Milliseconds 450
    Need ([PlayerReviewWindows]::ButtonName($w,$proc.Id,103) -eq 'Play' -and [Math]::Abs([PlayerReviewWindows]::Position($w,$proc.Id)-$pos) -le 1) 'The touch that dismissed the chooser also changed play or seek.'
    $e.outsideTouchDismissPreservedPlayback=$true
}
CloseSurface
Case 'SPEED-PORTRAIT' {
    StopPlayer
    $portrait=Join-Path $run 'generated-portrait.mp4'
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i','color=c=0x325468:s=124x640:r=12:d=45','-an','-c:v','libx264','-preset','ultrafast','-threads','2','-pix_fmt','yuv420p',$portrait))
    $report.portraitSha256=(Get-FileHash $portrait).Hash
    StartPlayer $portrait
    WaitFor {$c=[GlassReviewWindows]::Client($w,$proc.Id);$c.Width -lt $c.Height} 'Player did not adopt generated portrait source dimensions.' 9000
    Key 0x35
    WaitFor {$c=[GlassReviewWindows]::Client($w,$proc.Id);$c.Width -le 220*$report.dpi/96 -and $c.Height -gt 600} 'Generated tall portrait did not reach a small client.'
    $client=[GlassReviewWindows]::Client($w,$proc.Id)
    $e.portrait=[ordered]@{client=@($client.Width,$client.Height);dpi=$report.dpi}
    Need ($client.Width -le 220*$report.dpi/96) 'Generated tall portrait did not reach a small client.'
    TouchMode
    RailMeasure 'portraitTouch' $true
    $rate=[GlassReviewWindows]::Child($w,$proc.Id,114);$b=[GlassReviewWindows]::Bounds($rate,$proc.Id)
    $dock=[GlassReviewWindows]::Bounds([SmoothReviewPixels]::GetParent($rate),$proc.Id)
    $volume=[GlassReviewWindows]::Child($w,$proc.Id,108)
    Need ([FullscreenDockWindows]::SliderValue($volume,$proc.Id) -eq 100) 'The portrait control must show maximum volume for this edge check.'
    $thumb=[FullscreenDockWindows]::Thumb((Join-Path $run 'portraitTouch.png'),$dock,[GlassReviewWindows]::Bounds($volume,$proc.Id))
    $e.portrait.volumeThumb=[ordered]@{width=$thumb[0];height=$thumb[1];rightClearPixels=$thumb[2]}
    Need ([Math]::Abs($thumb[0]-$thumb[1]) -le 3 -and $thumb[2] -gt 2) 'The 100% volume thumb lost its round outer end on the portrait dock.'
    $e.portrait.rateVisible=$dock.Contains($b)
    $e.portrait.rate=@(($b.Left-$dock.Left),($b.Top-$dock.Top),$b.Width,$b.Height)
    Need ($dock.Contains($b) -and $b.Width -ge 44*$report.dpi/96-1 -and $b.Height -ge 44*$report.dpi/96-1) 'Portrait touch speed target falls outside the visible dock.'
    OpenTouchSpeed
    $panel=Panel
    Need ($panel -ne [IntPtr]::Zero) 'Portrait rate did not open the touch chooser.'
    $surface=[GlassReviewWindows]::Bounds($panel,$proc.Id)
    $e.portrait.sheet=@($surface.Width,$surface.Height)
    Need ($client.Contains($surface)) 'Portrait speed controls exceed the window.'
    $e.portrait.actions=@(foreach($id in 330,331,332,2){
        $b=[GlassReviewWindows]::Bounds([FullscreenDockWindows]::GetDlgItem($panel,$id),$proc.Id)
        Need ($surface.Contains($b) -and $b.Width -ge 44*$report.dpi/96-1 -and $b.Height -ge 44*$report.dpi/96-1) 'A portrait speed action is clipped or below the required touch size.'
        [ordered]@{id=$id;width=$b.Width;height=$b.Height}
    })
    PanelAction 331 $true;ExpectedRate '1.1';PanelAction 332 $true;ExpectedRate '1';PanelAction 2 $true
}
Case 'SPEED-KEYBOARD' {
    StopPlayer;StartPlayer $square;Size 840
    Key 0xdc;Canvas;Click
    foreach($i in 1..24){Key 9;if([GlassReviewWindows]::FocusedId($w,$proc.Id) -eq 114){break}}
    Need ([GlassReviewWindows]::FocusedId($w,$proc.Id) -eq 114) 'Keyboard could not focus dock speed.'
    Key 13;WaitFor {(Panel) -ne [IntPtr]::Zero} 'Keyboard did not open the speed sheet.'
    foreach($i in 1..9){if([GlassReviewWindows]::FocusedId($w,$proc.Id) -eq 331){break};Key 9}
    Need ([GlassReviewWindows]::FocusedId($w,$proc.Id) -eq 331) 'Tab could not reach faster.'
    Key 0x20;ExpectedRate '1.1'
    CloseSurface
    Need ([GlassReviewWindows]::FocusedId($w,$proc.Id) -eq 114) 'Escape did not restore dock speed focus.'
    OpenDock;Canvas;Click;WaitFor {!(Pop)} 'Outside pointer press did not dismiss.'
    ExpectedRate '1.1';Key 0xdb;ExpectedRate '1';Key 0xdd;ExpectedRate '1.1';Key 0xdc;ExpectedRate '1'
}
CloseSurface
