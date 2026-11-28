#requires -Version 5.1
[CmdletBinding()]param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [switch]$Baseline,
    [switch]$OnlyIdleFocus,
    [switch]$FullscreenTimeline
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'dock-controls'
$exe=(Get-Phase0LocalItem $Executable).FullName
$marker=Get-Content -Raw (Join-Path (Split-Path $exe) 'resume-observer.profile')|ConvertFrom-Json
if([IO.Path]::GetFileName($exe) -cne 'resume-ui-observer.exe' -or (Get-FileHash $exe).Hash -ne $marker.observer -or
   $marker.provider -ne (Get-FileHash (Join-Path $PSScriptRoot 'resume_fixture_directory.cpp')).Hash){throw 'Use the staged disposable settings observer.'}
foreach($s in 'PlayerReviewWindows','PlayerSurfaceWindows','GlassReviewWindows','SeekPreviewWindows','FolderNavigationMenu','AspectReviewWindows','SmoothReviewPixels','DockReviewInput','FullscreenDockWindows'){
    Add-Type -Path (Join-Path $PSScriptRoot ($s+'.cs')) -ReferencedAssemblies 'System.Drawing','System.Windows.Forms'
}
[void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
$cases=[Collections.Generic.List[object]]::new()
$e=[ordered]@{}
$report=[ordered]@{utc=[DateTime]::UtcNow.ToString('o');windows=[Environment]::OSVersion.Version.ToString();release=$marker.player;observer=$marker.observer;runtime=(Get-FileHash (Join-Path (Split-Path $exe) 'runtime/mpv.exe')).Hash;acceptance=(Get-FileHash (Join-Path $PSScriptRoot '../acceptance/UI-LOCAL-DRAG-DOCK-RATE.md')).Hash;harness=(Get-FileHash $PSCommandPath).Hash;inputHelper=(Get-FileHash (Join-Path $PSScriptRoot 'DockReviewInput.cs')).Hash;baseline=[bool]$Baseline;cases=$cases;observations=$e;status='NOT_TESTED'}
$proc=$null
$tools=$null
function Need([bool]$condition,[string]$why){if(!$condition){throw $why}}
function WaitFor([scriptblock]$probe,[string]$why,[int]$limit=5000){
    $clock=[Diagnostics.Stopwatch]::StartNew()
    do{if(&$probe){return};Start-Sleep -Milliseconds 55}while($clock.ElapsedMilliseconds -lt $limit)
    throw $why
}
function Case([string]$name,[scriptblock]$work){
    try{&$work;$cases.Add([ordered]@{id=$name;status='PASS'})}
    catch{$cases.Add([ordered]@{id=$name;status='FAIL';reason=$_.Exception.GetBaseException().Message})}
}
function StartPlayer([string]$file=''){
    $si=[Diagnostics.ProcessStartInfo]::new();$si.FileName=$exe;$si.WorkingDirectory=Split-Path $exe
    $si.UseShellExecute=$false;$si.WindowStyle='Normal'
    if($file){$si.Arguments='"'+$file+'"'}
    $script:proc=[Diagnostics.Process]::Start($si)
    WaitFor {$script:w=[PlayerReviewWindows]::MainWindow($proc.Id);$w -ne [IntPtr]::Zero} 'No player window.'
    [PlayerSurfaceWindows]::ShowPlayer($w,$proc.Id)
    WaitFor {[PlayerReviewWindows]::ActivateExpected($w,$proc.Id,$w) -or [FolderNavigationMenu]::ActivateFreshPlayer($w,$proc.Id)} 'No keyboard focus.'
    if($file){WaitFor {[PlayerReviewWindows]::ButtonName($w,$proc.Id,103) -eq 'Pause' -and [PlayerReviewWindows]::ButtonName($w,$proc.Id,109).Contains('H.264')} 'No generated playback.' 10000}
    $report.dpi=[PlayerSurfaceWindows]::GetDpiForWindow($w)
}
function StopPlayer {
    if(!$proc){return}
    if(!$proc.HasExited){
        [PlayerReviewWindows]::DismissMenu($w,$proc.Id);[PlayerReviewWindows]::CancelOwnDialog($w,$proc.Id)
        [PlayerReviewWindows]::Close($w,$proc.Id)
        Need ($proc.WaitForExit(7000)) 'Observer did not close.'
    }
    $proc.Dispose();$script:proc=$null
}
function Size([int]$width){
    [GlassReviewWindows]::Place($w,$proc.Id,$width);Start-Sleep -Milliseconds 250
    [GlassReviewWindows]::Place($w,$proc.Id,$width);Start-Sleep -Milliseconds 180
}
function Key([int]$key){[PlayerReviewWindows]::Key($w,$proc.Id,0,$key);Start-Sleep -Milliseconds 65}
function Aim([int]$x,[int]$y){[DockReviewInput]::Aim($w,$proc.Id,$x,$y)}
function Click {
    [SeekPreviewWindows]::Button($w,$proc.Id,$true)
    try{Start-Sleep -Milliseconds 50}finally{[SeekPreviewWindows]::Button($w,$proc.Id,$false)}
}
function Canvas {
    $c=[GlassReviewWindows]::Client($w,$proc.Id)
    Aim ($c.Left+$c.Width*.27) ($c.Top+$c.Height*.34)
}
function Bounds {return [GlassReviewWindows]::Bounds($w,$proc.Id)}
function Rate {return [PlayerReviewWindows]::ReadRate($w,$proc.Id,$false)}
function ExpectedRate([string]$v){WaitFor {(Rate) -ceq ('Playback speed '+$v+[char]0xd7)} ("Applied speed did not reach "+$v+", saw "+(Rate))}
function Panel {return [FullscreenDockWindows]::Panel($w,$proc.Id)}
function Pop {
    $p=Panel
    if($p -ne [IntPtr]::Zero){return $p}
    return [FolderNavigationMenu]::Read($proc.Id,331)
}
function PanelAction([int]$id,[bool]$touch=$false) {
    $h=[FullscreenDockWindows]::GetDlgItem((Panel),$id)
    Need ($h -ne [IntPtr]::Zero) 'Visible chooser action is missing.'
    $r=[GlassReviewWindows]::Bounds($h,$proc.Id)
    $x=[int]($r.Left+$r.Width/2);$y=[int]($r.Top+$r.Height/2)
    if($touch){[SeekPreviewWindows]::TapAt($w,$proc.Id,$x,$y)}else{Aim $x $y;Click}
}
function Pick([int]$id){
    if((Panel) -ne [IntPtr]::Zero){
        PanelAction $id
        if((Panel) -ne [IntPtr]::Zero){PanelAction 2}
    }else{Need ([FolderNavigationMenu]::PointAt($w,$proc.Id,$id,$true)) 'Speed command not reachable by pointer.'}
    WaitFor {!((Pop))} 'Speed menu did not close after selecting a command.'
}
function Dock([string]$tag){
    [void][SeekPreviewWindows]::Hover($w,$proc.Id,.4)
    WaitFor {[GlassReviewWindows]::Visible($w,$proc.Id,109)} 'Dock not visible.'
    [GlassReviewWindows]::Hover($w,$proc.Id,109);Start-Sleep -Milliseconds 100
    $decoder=[GlassReviewWindows]::Child($w,$proc.Id,109)
    $box=[GlassReviewWindows]::Bounds([SmoothReviewPixels]::GetParent($decoder),$proc.Id)
    $client=[GlassReviewWindows]::Client($w,$proc.Id)
    $left=$box.Left-$client.Left;$right=$client.Right-$box.Right
    $e[$tag]=[ordered]@{clientWidth=$client.Width;clientHeight=$client.Height;width=$box.Width;height=$box.Height;leftMargin=$left;rightMargin=$right;bottomMargin=$client.Bottom-$box.Bottom}
    Need ([Math]::Abs($left-$right) -le 2 -and $left -gt 0 -and $box.Bottom -le $client.Bottom) 'Dock lost centering or containment.'
    return $box
}
function OpenDock {
    [void](Dock 'directGeometry')
    $btn=[GlassReviewWindows]::Child($w,$proc.Id,114)
    $name=[PlayerReviewWindows]::ButtonName($w,$proc.Id,114)
    Need ($name.StartsWith('Playback speed')) 'Dock control has no accessible speed identity.'
    $b=[GlassReviewWindows]::Bounds($btn,$proc.Id)
    Aim ($b.Left+$b.Width/2) ($b.Top+$b.Height/2);Click
    WaitFor {$null -ne (Pop)} 'Clicking the visible dock speed did not open speed adjustment.'
}
function IdleFocus {
    Case 'DRAG-FOCUS' {
        Canvas;Click;Start-Sleep -Milliseconds 560
        Key 9
        $initial=[GlassReviewWindows]::FocusedId($w,$proc.Id)
        Need ($initial -gt 0) 'Could not focus an empty-player control with Tab.'
        Canvas;Click
        Start-Sleep -Milliseconds 140
        $after=[GlassReviewWindows]::FocusedId($w,$proc.Id)
        $e.idleFocus=[ordered]@{focusedControl=$initial;afterBlankClick=$after}
        Need ($after -eq 0) 'Clicking the empty background left a control focused.'
        Start-Sleep -Milliseconds 550
    }
}
if($OnlyIdleFocus){
    try{StartPlayer;Size 1440;IdleFocus;$report.status=$cases[0].status}
    finally{try{StopPlayer}finally{Write-Phase0Json (Join-Path $run 'result.json') $report;Write-Output $run}}
    return
}
try{
    $tools=Open-Phase0Tools $BinDirectory
    $clip=Join-Path $run 'generated.mp4'
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i','color=c=0x19A868:s=640x360:r=24:d=120','-an','-c:v','libx264','-preset','ultrafast','-threads','2','-pix_fmt','yuv420p',$clip))
    $report.generatedSha256=(Get-FileHash $clip).Hash
    $square=Join-Path $run 'square.mp4'
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i','color=c=0x3A5162:s=352x352:r=12:d=120','-an','-c:v','libx264','-preset','ultrafast','-threads','2','-pix_fmt','yuv420p',$square))
    $report.squareSha256=(Get-FileHash $square).Hash
    if($FullscreenTimeline){
        $report.acceptance=(Get-FileHash (Join-Path $PSScriptRoot '../acceptance/UI-LOCAL-FULLSCREEN-TIMELINE.md')).Hash
        $report.caseModule=(Get-FileHash (Join-Path $PSScriptRoot 'FullscreenTimelineCases.ps1')).Hash
        $report.pixelHelper=(Get-FileHash (Join-Path $PSScriptRoot 'FullscreenDockWindows.cs')).Hash
        . (Join-Path $PSScriptRoot 'FullscreenTimelineCases.ps1')
        $report.status=if(@($cases|Where-Object status -ne 'PASS').Count){'FAIL'}else{'PASS'}
        if(!$Baseline -and $report.status -ne 'PASS'){throw 'A fullscreen or dock case failed.'}
        return
    }
    StartPlayer;Size 1440
    $empty=Dock 'idle'
    IdleFocus
    Case 'DRAG-EMPTY' {
        $before=Bounds
        Canvas
        $point=[Windows.Forms.Cursor]::Position
        [SeekPreviewWindows]::Button($w,$proc.Id,$true)
        try{
            Start-Sleep -Milliseconds 65
            foreach($i in 1..6){Aim ($point.X+11*$i) ($point.Y+7*$i);Start-Sleep -Milliseconds 40}
        }finally{[SeekPreviewWindows]::Button($w,$proc.Id,$false)}
        Start-Sleep -Milliseconds 140
        $after=Bounds;$dx=$after.Left-$before.Left;$dy=$after.Top-$before.Top
        $e.drag=[ordered]@{pointer=@(66,42);window=@($dx,$dy);sizeBefore=@($before.Width,$before.Height);sizeAfter=@($after.Width,$after.Height)}
        Need ([Math]::Abs($dx-66) -le 2 -and [Math]::Abs($dy-42) -le 2 -and $before.Size -eq $after.Size) 'Empty canvas failed native window movement.'
        Canvas;Click;Start-Sleep -Milliseconds 80
        Need ((Bounds) -eq $after) 'Stationary background click moved the window.'
        [GlassReviewWindows]::Hover($w,$proc.Id,101);Click
        WaitFor {[PlayerReviewWindows]::Dialog($w,$proc.Id) -ne [IntPtr]::Zero} 'Open file no longer opened its chooser.'
        [PlayerReviewWindows]::CancelOwnDialog($w,$proc.Id);WaitFor {[PlayerReviewWindows]::Dialog($w,$proc.Id) -eq [IntPtr]::Zero} 'Open file chooser did not dismiss.'
        Need ((Bounds) -eq $after) 'Opening a dialog dragged the main window.'
        [AspectReviewWindows]::Drag($w,$proc.Id,11,32)
        WaitFor {(Bounds).Width -gt $after.Width+20} 'Resize edge did not resize the empty window.'
    }
    Case 'DRAG-EMPTY-GESTURES' {
        Size 1440;Canvas
        [DockReviewInput]::RightClick($w,$proc.Id,[Windows.Forms.Cursor]::Position)
        WaitFor {$null -ne [FolderNavigationMenu]::Read($proc.Id,101)} 'Empty canvas right click did not open the player menu.'
        Key 0x1b;Start-Sleep -Milliseconds 600
        Canvas;Click;Start-Sleep -Milliseconds 60;Click
        WaitFor {$g=[AspectReviewWindows]::Read($w,$proc.Id);$g.Window.Width -eq $g.Monitor.Width -and $g.Window.Height -eq $g.Monitor.Height -and !$g.Maximized} 'Empty double click did not enter player fullscreen.'
        Key 0x7a;WaitFor {(Bounds).Width -lt 2000} 'Fullscreen did not restore.'
    }
    Case 'DRAG-TOUCH-INJECTED' {
        Size 1440;[void](Dock 'preTouch')
        $rb=[GlassReviewWindows]::Bounds([GlassReviewWindows]::Child($w,$proc.Id,106),$proc.Id)
        $before=Bounds
        [void][SeekPreviewWindows]::TouchFromRail($w,$proc.Id,.22,$true,155)
        try{
            foreach($i in 1..8){
                Start-Sleep -Milliseconds 30
                [void][SeekPreviewWindows]::TouchFromRail($w,$proc.Id,(.22+8*$i/($rb.Width-1)),$false,(155-4*$i*96/$report.dpi))
            }
        }finally{[SeekPreviewWindows]::EndTouch($w,$proc.Id,$false)}
        Start-Sleep -Milliseconds 180;$after=Bounds
        $e.touch=[ordered]@{injected=@(64,32);window=@(($after.Left-$before.Left),($after.Top-$before.Top))}
        Need (($after.Left-$before.Left) -gt 20 -and ($after.Top-$before.Top) -gt 8 -and $before.Size -eq $after.Size) 'Injected empty-canvas touch drag did not move the restored window.'
    }
    StopPlayer;StartPlayer $clip;Size 1440
    $play=Dock 'playing'
    Case 'DOCK-WIDTH' {
        StopPlayer;StartPlayer $square;Size 840;$narrow=Dock 'narrow'
        Need ($e.narrow.clientWidth -lt 560*$report.dpi/96) 'The narrow source did not reach a responsive width.'
        Need ($narrow.Width -le 900 -and $narrow.Width -gt 0) 'Dock overflowed the narrow window.'
        $ratio=$play.Width/([double]$report.dpi/96*432);$e.widthRatio=$ratio
        Need ($empty.Size -eq $play.Size -and $e.idle.clientWidth -eq $e.playing.clientWidth -and $e.idle.bottomMargin -eq $e.playing.bottomMargin) 'Idle and playing geometries differ.'
        Need ($ratio -ge 1.27 -and $ratio -le 1.33) 'Dock did not grow by about thirty percent.'
        $ids=103,104,105,106,107,108,109,110,114
        $others=@()
        foreach($id in $ids){
            $child=[GlassReviewWindows]::Child($w,$proc.Id,$id);$box=[GlassReviewWindows]::Bounds($child,$proc.Id)
            Need ([GlassReviewWindows]::Visible($w,$proc.Id,$id) -and $narrow.Contains($box) -and $box.Width -gt 0 -and $box.Height -gt 0) ("Control escaped narrow dock: "+$id)
            foreach($other in $others){Need (!$box.IntersectsWith($other)) ("Control overlaps in narrow dock: "+$id)}
            $others+=$box
        }
    }
    Case 'RATE-STEP' {
        Size 1440;Canvas;Click
        WaitFor {[PlayerReviewWindows]::ButtonName($w,$proc.Id,103) -eq 'Play'} 'Picture click did not pause.'
        $e.keyboardRates=@()
        foreach($x in @(@(0xdd,'1.1'),@(0xdd,'1.2'),@(0xdb,'1.1'),@(0xdb,'1'),@(0xdb,'0.9'),@(0xdc,'1'))){
            Key $x[0];$e.keyboardRates+=,(Rate);ExpectedRate $x[1]
        }
        foreach($n in 9..1){Key 0xdb;ExpectedRate ('0.'+$n)}
        Key 0xdb;ExpectedRate '0.05';Key 0xdb;ExpectedRate '0.05';Key 0xdc;ExpectedRate '1'
        foreach($n in 11..80){Key 0xdd;ExpectedRate (($n/10).ToString('0.#',[Globalization.CultureInfo]::InvariantCulture))}
        Key 0xdd;ExpectedRate '8';Key 0xdc;ExpectedRate '1'
        $e.rateBounds=@('0.05','8')
    }
    Case 'RATE-DIRECT' {
        Size 1440;Key 0xdc
        if([PlayerReviewWindows]::ButtonName($w,$proc.Id,103) -ne 'Play'){Key 0x20}
        WaitFor {[PlayerReviewWindows]::ButtonName($w,$proc.Id,103) -eq 'Play'} 'Could not establish paused playback.'
        $before=Bounds;$pos=[PlayerReviewWindows]::Position($w,$proc.Id)
        if($Baseline){
            $old=Dock 'legacyDirectGeometry'
            Aim ($old.Right-28*$report.dpi/96) ($old.Top+11*$report.dpi/96);Click
            WaitFor {$null -ne (Pop)} 'Clicking the original painted 1x readout opened no speed controls.' 950
        }else{OpenDock}
        $e.menuEntries=@(foreach($id in 330,331,332){
            if((Panel) -ne [IntPtr]::Zero){[FullscreenDockWindows]::Name([FullscreenDockWindows]::GetDlgItem((Panel),$id),$proc.Id)}
            else{$item=[FolderNavigationMenu]::Read($proc.Id,$id);Need ($null -ne $item) 'A speed action was missing.';$item.Text}
        })
        if(!$Baseline){
            $menu=Panel
            if($menu -eq [IntPtr]::Zero){$menu=[PlayerSurfaceWindows]::Popup($proc.Id,331)}
            $parent=[SmoothReviewPixels]::GetParent([GlassReviewWindows]::Child($w,$proc.Id,109))
            $image=Join-Path $run 'speed-control.png'
            try{
                [DockReviewInput]::SaveMenu($w,$proc.Id,$menu,[GlassReviewWindows]::Client($w,$proc.Id),[GlassReviewWindows]::Bounds($parent,$proc.Id),[GlassReviewWindows]::Bounds($menu,$proc.Id),$image)
                $report.menuScreenshot=(Get-FileHash $image).Hash
            }catch{$report.menuScreenshot='SKIPPED';$report.screenshotReason=$_.Exception.GetBaseException().Message}
        }
        Pick 331;ExpectedRate '1.1'
        Need ((Bounds) -eq $before -and [PlayerReviewWindows]::Position($w,$proc.Id) -eq $pos -and [PlayerReviewWindows]::ButtonName($w,$proc.Id,103) -eq 'Play') 'Opening the speed menu changed window, seek or pause.'
        OpenDock;Pick 330;ExpectedRate '1'
        Size 840;OpenDock;Key 0x1b
        WaitFor {!(Pop)} 'Escape did not dismiss the speed menu.'
        $e.afterEscapeFocus=[GlassReviewWindows]::FocusedId($w,$proc.Id)
        Canvas;Click;WaitFor {[PlayerReviewWindows]::ButtonName($w,$proc.Id,103) -eq 'Pause'} 'Loaded picture click failed to resume.'
        foreach($i in 1..24){Key 9;if([GlassReviewWindows]::FocusedId($w,$proc.Id) -eq 114){break}}
        Need ([GlassReviewWindows]::FocusedId($w,$proc.Id) -eq 114) 'Tab did not reach the speed control.'
        Key 13;WaitFor {$null -ne (Pop)} 'Enter did not open speed adjustment.'
        Key 0x1b;WaitFor {!(Pop)} 'Escape did not return from speed adjustment.'
        Need ([GlassReviewWindows]::FocusedId($w,$proc.Id) -eq 114) 'Keyboard focus did not return to speed.'
        Key 0x20;WaitFor {$null -ne (Pop)} 'Space did not activate the speed button.'
        Pick 331;ExpectedRate '1.1'
        Canvas;Click;WaitFor {[PlayerReviewWindows]::ButtonName($w,$proc.Id,103) -eq 'Play'} 'Cannot dismiss dock keyboard focus through video.'
        $badge=[SmoothReviewPixels]::SpeedBadge($w)
        WaitFor {$badge -ne [IntPtr]::Zero -and [SmoothReviewPixels]::IsWindowVisible($badge) -and ![SeekPreviewWindows]::RailVisible($w,$proc.Id)} 'Floating speed is not visible.' 8000
        $area=[GlassReviewWindows]::Bounds($badge,$proc.Id)
        $origin=[Windows.Forms.Cursor]::Position
        $tx=$area.Left+$area.Width/2;$ty=$area.Top+$area.Height/2
        foreach($step in 1..8){
            Aim ($origin.X+($tx-$origin.X)*$step/8) ($origin.Y+($ty-$origin.Y)*$step/8)
            Start-Sleep -Milliseconds 50
        }
        if([SeekPreviewWindows]::RailVisible($w,$proc.Id)){
            $dockSpeed=[GlassReviewWindows]::Bounds([GlassReviewWindows]::Child($w,$proc.Id,114),$proc.Id)
            Need ($dockSpeed.Contains([int]$tx,[int]$ty)) 'Showing the dock moved the speed hit target from under the pointer.'
        }
        Click;WaitFor {$null -ne (Pop)} 'Pointer movement or click on floating speed lost its menu.'
        Pick 332;ExpectedRate '1'
        $e.returnedToNormal=$true
    }
    if(!$Baseline){Case 'RATE-TOUCH-INJECTED' {
        Size 840
        $c=[GlassReviewWindows]::Client($w,$proc.Id)
        [SeekPreviewWindows]::TapAt($w,$proc.Id,($c.Left+$c.Width*.27),($c.Top+$c.Height*.34))
        WaitFor {[SeekPreviewWindows]::RailVisible($w,$proc.Id)} 'Touch did not reveal transport.'
        $rate=[GlassReviewWindows]::Child($w,$proc.Id,114)
        $area=[GlassReviewWindows]::Bounds($rate,$proc.Id)
        $e.firstTouchSpeedPixels=@($area.Width,$area.Height)
        # With an anchored modeless chooser the bar may already be visible in mouse layout.
        # Observe the independent Play button's touch layout before measuring the rate control.
        $play=[GlassReviewWindows]::Child($w,$proc.Id,103)
        WaitFor {[GlassReviewWindows]::Bounds($play,$proc.Id).Height -ge 40*$report.dpi/96} 'The finger tap did not activate the enlarged transport controls.'
        $area=[GlassReviewWindows]::Bounds($rate,$proc.Id)
        Need ($area.Width -ge 40*$report.dpi/96 -and $area.Height -ge 40*$report.dpi/96) 'Visible touch speed target too small.'
        $e.touchControlPixels=@($area.Width,$area.Height)
        [SeekPreviewWindows]::TapAt($w,$proc.Id,($area.Left+$area.Width/2),($area.Top+$area.Height/2))
        WaitFor {$null -ne (Pop)} 'Tapping the visible speed in the touch transport did not open speed controls.'
        Pick 331;ExpectedRate '1.1'
        Canvas;Click
        $badge=[SmoothReviewPixels]::SpeedBadge($w)
        WaitFor {[SmoothReviewPixels]::IsWindowVisible($badge) -and ![SeekPreviewWindows]::RailVisible($w,$proc.Id)} 'Floating speed did not appear before finger contact.' 8000
        $area=[GlassReviewWindows]::Bounds($badge,$proc.Id)
        $beforeTouch=[PlayerReviewWindows]::ButtonName($w,$proc.Id,103)
        [SeekPreviewWindows]::TapAt($w,$proc.Id,($area.Left+$area.Width/2),($area.Top+$area.Height/2))
        WaitFor {$null -ne (Pop)} 'A first finger tap on the floating speed did not open its actions.'
        Pick 332;ExpectedRate '1'
        Need ([PlayerReviewWindows]::ButtonName($w,$proc.Id,103) -eq $beforeTouch) 'Tapping floating speed changed play/pause.'
    }}
    $report.status=if(@($cases|Where-Object status -ne 'PASS').Count){'FAIL'}else{'PASS'}
}finally{
    try{StopPlayer}finally{
        if($tools){foreach($f in $tools.Values){$f.Dispose()}}
        Write-Phase0Json (Join-Path $run 'result.json') $report
        Write-Output $run
    }
}
if(!$Baseline -and $report.status -ne 'PASS'){throw 'A generated dock-controls case failed.'}
