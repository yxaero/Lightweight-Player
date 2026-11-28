#requires -Version 5.1
[CmdletBinding()]param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$MediaTools,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [switch]$Baseline
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'smooth-size'
$exe=(Get-Phase0LocalItem $Executable).FullName
$profile=Get-Content -Raw (Join-Path (Split-Path $exe) 'resume-observer.profile') | ConvertFrom-Json
if([IO.Path]::GetFileName($exe) -cne 'resume-ui-observer.exe' -or (Get-FileHash $exe).Hash -ne $profile.observer){throw 'Use the matching disposable settings observer.'}
foreach($source in 'PlayerReviewWindows','GlassReviewWindows','PlayerSurfaceWindows','DirectUrlWindows','AspectReviewWindows','FolderNavigationMenu','SeekPreviewWindows','SmoothReviewPixels'){
    Add-Type -Path (Join-Path $PSScriptRoot ($source+'.cs')) -ReferencedAssemblies 'System.Drawing','System.Windows.Forms'
}
[void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
$rows=[Collections.Generic.List[object]]::new()
$cases=[ordered]@{}
$report=[ordered]@{utc=[DateTime]::UtcNow.ToString('o');machine='XPS';os=[Environment]::OSVersion.Version.ToString();
    release=$profile.player;observer=$profile.observer;runtime=(Get-FileHash (Join-Path (Split-Path $exe) 'runtime/mpv.exe')).Hash;
    baseline=[bool]$Baseline;status='NOT_TESTED';cases=$cases;measurements=$rows;
    acceptance=(Get-FileHash (Join-Path $PSScriptRoot '../acceptance/UI-LOCAL-SMOOTH-SIZE.md')).Hash;
    harness=(Get-FileHash $PSCommandPath).Hash;pixels=(Get-FileHash (Join-Path $PSScriptRoot 'SmoothReviewPixels.cs')).Hash;
    fixtures=[ordered]@{};images=[ordered]@{}}
$proc=$null
$tools=$null
function Need([bool]$ok,[string]$why){if(!$ok){throw $why}}
function WaitFor([scriptblock]$probe,[string]$why,[int]$ms=6500){
    $timer=[Diagnostics.Stopwatch]::StartNew()
    do{if(&$probe){return};Start-Sleep -Milliseconds 55}while($timer.ElapsedMilliseconds -lt $ms)
    throw $why
}
function FocusPlayer {
    WaitFor { [PlayerReviewWindows]::ActivateExpected($window,$proc.Id,$window) -or [FolderNavigationMenu]::ActivateFreshPlayer($window,$proc.Id) } 'Playback window could not acquire focus.'
}
function StartPlayer([string]$media='') {
    $si=[Diagnostics.ProcessStartInfo]::new()
    $si.FileName=$exe;$si.WorkingDirectory=Split-Path $exe;$si.UseShellExecute=$false;$si.WindowStyle='Normal'
    if($media){$si.Arguments='"'+$media+'"'}
    $script:proc=[Diagnostics.Process]::Start($si)
    WaitFor {$script:window=[PlayerReviewWindows]::MainWindow($proc.Id);$window -ne [IntPtr]::Zero} 'No player window.'
    [PlayerSurfaceWindows]::ShowPlayer($window,$proc.Id);FocusPlayer
    if($media){
        WaitFor {[PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Pause' -and
            [PlayerReviewWindows]::ButtonName($window,$proc.Id,109).Contains('H.264')} 'Generated movie did not reach classified playback.' 12000
        $ratio=if([IO.Path]::GetFileNameWithoutExtension($media) -eq 'Tall'){1280/1440}else{16/9}
        WaitFor {$c=(Geometry).Client;[Math]::Abs($c.Width-$ratio*$c.Height) -le 2} 'Source display geometry did not settle before sending its first size key.' 10000
    }
    $report.dpi=[PlayerSurfaceWindows]::GetDpiForWindow($window)
}
function StopPlayer {
    if(!$proc){return}
    if(!$proc.HasExited){
        [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
        [PlayerReviewWindows]::Close($window,$proc.Id)
        if(!$proc.WaitForExit(7000)){throw 'Test player failed to close.'}
    }
    $proc.Dispose();$script:proc=$null
}
function Key([int]$code,[int]$mods=0){[PlayerReviewWindows]::Key($window,$proc.Id,$mods,$code);Start-Sleep -Milliseconds 110}
function Position([int]$width){
    [GlassReviewWindows]::Place($window,$proc.Id,$width);Start-Sleep -Milliseconds 320
    if([Math]::Abs((Geometry).Client.Width-$width) -gt 1){
        [GlassReviewWindows]::Place($window,$proc.Id,$width);Start-Sleep -Milliseconds 180
    }
}
function Geometry{return [AspectReviewWindows]::Read($window,$proc.Id)}
function RememberImage([string]$name){$report.images[$name]=(Get-FileHash (Join-Path $run ($name+'.png'))).Hash}
function ShapeFilm([string]$name,[int]$width,[int]$height){
    $file=Join-Path $run ($name+'.mp4')
    $filter="color=c=0x0DD98C:s=${width}x${height}:r=8:d=90"
    foreach($box in 'x=0:y=0:c=red','x=iw*7/8:y=0:c=blue','x=0:y=ih*7/8:c=yellow','x=iw*7/8:y=ih*7/8:c=magenta'){
        $filter+=',drawbox='+$box+':w=iw/8:h=ih/8:t=fill'
    }
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i',$filter,'-an','-c:v','libx264','-preset','ultrafast','-threads','2','-pix_fmt','yuv420p',$file))
    $report.fixtures[$name]=(Get-FileHash $file).Hash
    return $file
}
function CheckUrl([string]$tag){
    $panel=[DirectUrlWindows]::Panel($window,$proc.Id)
    $check=[PlayerSurfaceWindows]::GetDlgItem($panel,2405)
    Need ([DirectUrlWindows]::Checked($window,$proc.Id,2405)) 'URL checkmark lost selection during resizing.'
    Need ([PlayerSurfaceWindows]::ExposedInPlayer($window,$panel,$proc.Id,2405)) 'Checkbox hit target fell behind playback.'
    $client=[GlassReviewWindows]::Client($window,$proc.Id)
    $capture=[GlassReviewWindows]::Capture($window,$proc.Id)
    try{
        $region=[GlassReviewWindows]::Bounds($check,$proc.Id)
        $button=[SmoothReviewPixels]::Crop($capture,$client,$region)
        try{$edge=[SmoothReviewPixels]::Checkmark($button,(Join-Path $run ($tag+'.png')))}finally{$button.Dispose()}
        if($tag -eq 'check-wide'){$capture.Save((Join-Path $run 'url.png'));RememberImage 'url'}
    }finally{$capture.Dispose()}
    RememberImage $tag
    $rows.Add([ordered]@{sample=$tag;client=@($client.Width,$client.Height);checkmark=$edge})
    return $edge
}
function TestArtwork {
    StartPlayer
    Position 1200
    Key 0x55 1; WaitFor {[DirectUrlWindows]::Panel($window,$proc.Id) -ne [IntPtr]::Zero} 'Open URL unavailable.'
    Need ([DirectUrlWindows]::EditFocused($window,$proc.Id)) 'Address not focused.'
    $start=(Geometry).Client
    foreach($n in 1..5){Key (48+$n)}
    Need ([DirectUrlWindows]::Text($window,$proc.Id,2401) -eq '12345') 'URL field did not receive all five digits.'
    $end=(Geometry).Client
    Need ($start.Width -eq $end.Width -and $start.Height -eq $end.Height) 'URL typing changed the window size.'
    [DirectUrlWindows]::Click($window,$proc.Id,2405);Start-Sleep -Milliseconds 140
    $first=CheckUrl 'check-normal'
    Position 1512;$second=CheckUrl 'check-wide'
    Position 1200;$third=CheckUrl 'check-restored'
    Need ($first.Width -eq $third.Width -and $first.Height -eq $third.Height) 'Checkmark dimensions changed on the round trip.'
    if(!$Baseline){foreach($e in $first,$second,$third){Need ($e.IntermediatePixels -ge 6 -and $e.Levels -ge 4) 'Checkbox diagonal has insufficient intermediate coverage.'}}
    $cases.editableDigits='PASS'
    $cases.checkmark=if($Baseline){'NOT_TESTED'}else{'PASS'}
    Key 0x1b
    if(!$Baseline){
        $w=[int](960*$report.dpi/96);$h=[int](540*$report.dpi/96)
        foreach($n in 1,2,5,1){SizeKey $n $w $h 'empty'}
        $cases.empty='PASS'
    }
    StopPlayer
}
function Dock([string]$tag){
    [void][SeekPreviewWindows]::Hover($window,$proc.Id,.4)
    WaitFor {[GlassReviewWindows]::Visible($window,$proc.Id,109)} 'Transport did not appear.'
    [GlassReviewWindows]::Hover($window,$proc.Id,109);Start-Sleep -Milliseconds 220
    $client=[GlassReviewWindows]::Client($window,$proc.Id)
    $dec=[GlassReviewWindows]::Child($window,$proc.Id,109)
    $dock=[GlassReviewWindows]::Bounds([SmoothReviewPixels]::GetParent($dec),$proc.Id)
    $capture=[GlassReviewWindows]::Capture($window,$proc.Id)
    try{
        $edge=[SmoothReviewPixels]::Dock($capture,$client,$dock,$report.dpi,(Join-Path $run ($tag+'.png')))
        if($tag -eq 'dock-wide'){$capture.Save((Join-Path $run 'playback.png'));RememberImage 'playback'}
    }finally{$capture.Dispose()}
    RememberImage $tag
    $rows.Add([ordered]@{sample=$tag;client=@($client.Width,$client.Height);dock=@($dock.Width,$dock.Height);curve=$edge})
    return $edge
}
function CornerColors {
    [SeekPreviewWindows]::Leave($window,$proc.Id)
    WaitFor {![SeekPreviewWindows]::RailVisible($window,$proc.Id)} 'Transport failed to hide.'
    $expected=@(0xff0000,0x0000ff,0xffff00,0xff00ff)
    $last=@{pixels=@()}
    try{
        WaitFor {
            $last.pixels=[AspectReviewWindows]::Colors($window,$proc.Id)
            for($i=0;$i -lt 4;$i++){foreach($bits in 0,8,16){
                $observed=($last.pixels[$i+4] -shr $bits) -band 255
                # Distinct corner identification on the displayed source, including the display color transform.
                # This geometry check uses the dominant-channel signature, with separate fidelity tests elsewhere.
                if([Math]::Abs($observed-(($expected[$i] -shr $bits) -band 255)) -gt 64){return $false}
            }}
            return $true
        } 'A fitted source corner disappeared.'
    }finally{
        $rows.Add([ordered]@{sample='fitted corners';actual=@($last.pixels[4..7]);expected=$expected})
    }
    return @($last.pixels[4..7])
}
function RateBadge {
    $badge=[SmoothReviewPixels]::SpeedBadge($window)
    Need ($badge -ne [IntPtr]::Zero) 'The speed badge HWND is missing.'
    Key 0xdd
    [SeekPreviewWindows]::Leave($window,$proc.Id)
    WaitFor {[SmoothReviewPixels]::IsWindowVisible($badge) -and ![SeekPreviewWindows]::RailVisible($window,$proc.Id)} 'The passive speed indicator did not appear.'
    Start-Sleep -Milliseconds 160
    $b=[GlassReviewWindows]::Capture($window,$proc.Id)
    try{
        $bounds=[GlassReviewWindows]::Bounds($badge,$proc.Id)
        $client=[GlassReviewWindows]::Client($window,$proc.Id)
        $edge=[SmoothReviewPixels]::Dock($b,$client,$bounds,$report.dpi,(Join-Path $run 'rate-corner.png'))
        $rows.Add([ordered]@{sample='passive speed';client=@($client.Width,$client.Height);badge=@($bounds.Width,$bounds.Height);curve=$edge})
        RememberImage 'rate-corner'
        if(!$Baseline){Need ($edge.IntermediatePixels -ge 4 -and $edge.Levels -ge 3) 'Passive speed badge has insufficient composited corner coverage.'}
    }finally{$b.Dispose()}
    Key 0xdc
    WaitFor {![SmoothReviewPixels]::IsWindowVisible($badge)} 'The speed badge did not dismiss at normal speed.'
    if(!$Baseline){$cases.passiveSpeed='PASS'}
}
function TestMenu {
    [FolderNavigationMenu]::Open($window,$proc.Id)
    WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$false,'Window size')} 'Window size submenu missing.'
    Key 0x27
    WaitFor {[PlayerSurfaceWindows]::Popup($proc.Id,434) -ne [IntPtr]::Zero} 'Window size menu did not open.'
    $entries=@(foreach($id in 434..438){
        $item=[FolderNavigationMenu]::Read($proc.Id,$id)
        Need ($item -and $item.Enabled -and $item.Text -match '\s[1-5]$') 'A sizing command or its shortcut is missing.'
        $item.Text
    })
    $report.menuEntries=$entries
    Need ([FolderNavigationMenu]::PointAt($window,$proc.Id,436,$true)) '150% menu selection failed.'
    WaitFor {[Math]::Abs((Geometry).Client.Width-1728) -le 1} 'Menu and 150% key gave different window sizes.'
    $cases.menu='PASS'
    Key 0x5a
    SizeKey 1 1152 648 'existing native content framing'
    [FolderNavigationMenu]::Open($window,$proc.Id)
    WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$false,'Framing')} 'Framing submenu missing.'
    Key 0x27
    WaitFor {$a=[FolderNavigationMenu]::Read($proc.Id,356);$a -and $a.Checked} 'Sizing lost the independent native-size framing state.'
    [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
    Key 0x5a
    $cases.independentFraming='PASS'
}
function SizeKey([int]$num,[int]$w,[int]$h,[string]$state){
    $g=Geometry;$factor=@(0,1,.5,1.5,2,0)[$num]
    $fit=[Math]::Min($g.Work.Width/[double]$w,$g.Work.Height/[double]$h)
    $minWidth=[Math]::Round(360*$g.Dpi/96)
    $minHeight=[Math]::Round(355*$g.Dpi/96)
    $floor=[Math]::Max($minWidth/$w,$minHeight/$h)
    $s=if($num -eq 5){$fit}else{[Math]::Min([Math]::Max($factor,$floor),$fit)}
    $width=[Math]::Round($w*$s);$height=[Math]::Round($h*$s)
    Key (48+$num)
    if(!$Baseline){WaitFor {$c=(Geometry).Client;[Math]::Abs($c.Width-$width) -le 1 -and [Math]::Abs($c.Height-$height) -le 1} ("Key "+$num+" expected "+$width+"x"+$height+", got "+(Geometry).Client.Width+"x"+(Geometry).Client.Height)}
    $g=Geometry
    $rows.Add([ordered]@{sample=$state;key=$num;expected=@($width,$height);client=@($g.Client.Width,$g.Client.Height);work=@($g.Work.Width,$g.Work.Height);maximized=$g.Maximized})
    if(!$Baseline){
        Need (!$g.Maximized -and $g.Window.Left -ge $g.Work.Left -and $g.Window.Right -le $g.Work.Right -and $g.Window.Top -ge $g.Work.Top -and $g.Window.Bottom -le $g.Work.Bottom) 'Preset escaped its restored monitor work area.'
    }
}
try{
    $tools=Open-Phase0Tools $MediaTools
    $land=ShapeFilm 'Land' 1152 648
    $tall=ShapeFilm 'Tall' 1280 1440
    TestArtwork
    StartPlayer $land
    Position 1280;$small=Dock 'dock-normal';Position 1600;$wide=Dock 'dock-wide';Position 1280;$restored=Dock 'dock-restored'
    if(!$Baseline){
        foreach($edge in $small,$wide,$restored){Need ($edge.IntermediatePixels -ge 6 -and $edge.Levels -ge 4) 'Composited dock corner has insufficient edge coverage.'}
        $cases.dockEdge='PASS'
    }
    RateBadge
    foreach($n in 1,2,3,4,5,1){SizeKey $n 1152 648 'landscape'}
    $report.landscapeCornerRgb=@(CornerColors)
    if(!$Baseline){
        TestMenu
        [AspectReviewWindows]::SystemCommand($window,$proc.Id,$true)
        WaitFor {(Geometry).Maximized} 'Player failed to maximize.'
        SizeKey 1 1152 648 'restore from maximized'
        Key 0x7a
        WaitFor {$g=Geometry;$g.Window.Width -eq $g.Monitor.Width -and $g.Window.Height -eq $g.Monitor.Height} 'Fullscreen unavailable.'
        SizeKey 3 1152 648 'restore from fullscreen'
        $cases.systemModes='PASS'
    }
    StopPlayer
    StartPlayer $tall
    foreach($n in 1,2,3,5,1){SizeKey $n 1280 1440 'portrait'}
    $report.portraitCornerRgb=@(CornerColors)
    $cases.sizing=if($Baseline){'NOT_TESTED'}else{'PASS'}
    $report.status='PASS'
}catch{$report.status='FAIL';$report.error=$_.Exception.GetBaseException().Message;throw}
finally{
    try{StopPlayer}finally{
        if($tools){foreach($h in $tools.Values){$h.Dispose()}}
        Write-Phase0Json (Join-Path $run 'result.json') $report
        Write-Output $run
    }
}
