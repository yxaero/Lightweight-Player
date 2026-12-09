#requires -Version 5.1
[CmdletBinding()]param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [switch]$Baseline,
    [switch]$CheckPanelBrightness,
    [switch]$CheckVolumeFallback
)
$ErrorActionPreference='Stop'
if($CheckPanelBrightness -and $CheckVolumeFallback){throw 'Choose the capability case for the display under test.'}
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'mouse-gestures'
$exe=(Get-Phase0LocalItem $Executable).FullName
$dir=Split-Path $exe
$marker=Get-Content -Raw -LiteralPath (Join-Path $dir 'resume-observer.profile')|ConvertFrom-Json
if([IO.Path]::GetFileName($exe) -cne 'resume-ui-observer.exe' -or (Get-FileHash $exe).Hash -ne $marker.observer -or
   $marker.provider -ne (Get-FileHash (Join-Path $PSScriptRoot 'resume_fixture_directory.cpp')).Hash){throw 'Use the matching staged disposable settings observer.'}
foreach($type in 'PlayerReviewWindows','PlayerSurfaceWindows','GlassReviewWindows','FolderNavigationMenu','SeekPreviewWindows','MouseGestureReviewInput','GestureWindows'){
    Add-Type -Path (Join-Path $PSScriptRoot ($type+'.cs')) -ReferencedAssemblies 'System.Drawing','System.Windows.Forms'
}
[void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
$cases=[Collections.Generic.List[object]]::new()
$data=[ordered]@{}
$report=[ordered]@{utc=[DateTime]::UtcNow.ToString('o');windows=[Environment]::OSVersion.Version.ToString();release=$marker.player;
    observer=$marker.observer;runtime=(Get-FileHash (Join-Path $dir 'runtime/mpv.exe')).Hash;baseline=[bool]$Baseline;
    acceptance=(Get-FileHash (Join-Path $PSScriptRoot '../acceptance/UI-LOCAL-MOUSE-GESTURES.md')).Hash;
    harness=(Get-FileHash $PSCommandPath).Hash;input=(Get-FileHash (Join-Path $PSScriptRoot 'MouseGestureReviewInput.cs')).Hash;
    delivery='desktop mouse input';cases=$cases;observations=$data;status='NOT_TESTED'}
$proc=$null;$w=[IntPtr]::Zero;$tools=$null
function Need([bool]$ok,[string]$message){if(!$ok){throw $message}}
function WaitFor([scriptblock]$check,[string]$message,[int]$limit=5000){
    $clock=[Diagnostics.Stopwatch]::StartNew()
    do{if(&$check){return};Start-Sleep -Milliseconds 45}while($clock.ElapsedMilliseconds -lt $limit)
    throw $message
}
function Case([string]$id,[scriptblock]$work){
    try{&$work;$cases.Add([ordered]@{id=$id;status='PASS'})}
    catch{$cases.Add([ordered]@{id=$id;status='FAIL';reason=$_.Exception.GetBaseException().Message})}
    finally{[MouseGestureReviewInput]::EndRight();if($w -ne [IntPtr]::Zero -and !$proc.HasExited){[PlayerReviewWindows]::DismissMenu($w,$proc.Id)}}
}
function At([double]$x,[double]$y){[GestureWindows]::ClientPoint($w,$proc.Id,$x,$y)}
function Aim($p){[MouseGestureReviewInput]::Aim($w,$proc.Id,$p.X,$p.Y)}
function Key([int]$vk){[PlayerReviewWindows]::Key($w,$proc.Id,0,$vk);Start-Sleep -Milliseconds 85}
function Vol {[GestureWindows]::Volume($w,$proc.Id)}
function Pos {[PlayerReviewWindows]::Position($w,$proc.Id)}
function Playing {([PlayerReviewWindows]::ButtonName($w,$proc.Id,103) -ceq 'Pause')}
function Menu {$null -ne [FolderNavigationMenu]::Read($proc.Id,101)}
function Bounds {[GlassReviewWindows]::Bounds($w,$proc.Id)}
function CenterSeek {
    if(Playing){Key 0x20;WaitFor {!(Playing)} 'Player did not pause.'}
    Aim (At .47 .40);Aim (At .48 .40)
    WaitFor {[SeekPreviewWindows]::RailVisible($w,$proc.Id)} 'The dock did not appear.'
    [void][SeekPreviewWindows]::Hover($w,$proc.Id,.5)
    [SeekPreviewWindows]::Button($w,$proc.Id,$true)
    try{Start-Sleep -Milliseconds 110}finally{[SeekPreviewWindows]::Button($w,$proc.Id,$false)}
    WaitFor {[Math]::Abs((Pos)-500) -le 16} 'The generated source did not seek to its midpoint.'
}
function ReadyVolume {
    for($i=0;$i -lt 24 -and (Vol) -gt 55;$i++){Key 0x28}
    for($i=0;$i -lt 24 -and (Vol) -lt 40;$i++){Key 0x26}
    Need ((Vol) -ge 40 -and (Vol) -le 55) 'Keyboard control did not establish headroom for volume changes.'
}
function Drag([double]$x0,[double]$y0,[double]$x1,[double]$y1){
    for($step=1;$step -le 8;$step++){
        Aim (At ($x0+($x1-$x0)*$step/8) ($y0+($y1-$y0)*$step/8))
        Start-Sleep -Milliseconds 25
    }
}
function Shuttle([double]$offset){
    CenterSeek
    $start=Pos
    [MouseGestureReviewInput]::BeginRight($w,$proc.Id,(At .50 .42))
    try{
        Drag .50 .42 (.50+$offset) .42
        $watch=[Diagnostics.Stopwatch]::StartNew();$first=Pos
        Start-Sleep -Milliseconds 1050
        $last=Pos;$ms=$watch.ElapsedMilliseconds
    }finally{[MouseGestureReviewInput]::EndRight()}
    Start-Sleep -Milliseconds 400
    $end=Pos
    Need (!(Menu)) 'A horizontal drag opened the context menu.'
    Start-Sleep -Milliseconds 470
    $stable=Pos
    Need (!(Playing) -and [Math]::Abs($stable-$end) -le 5) 'A released paused shuttle continued moving.'
    [ordered]@{offset=$offset;start=$start;heldStart=$first;heldEnd=$last;released=$end;stable=$stable;heldMs=$ms}
}
try{
    $tools=Open-Phase0Tools $BinDirectory
    $clip=Join-Path $run 'generated-mouse-input.mp4'
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i','color=c=0x314963:s=384x216:r=12:d=120','-an','-c:v','libx264','-preset','ultrafast','-g','12','-threads','2','-pix_fmt','yuv420p',$clip))
    $report.generated=(Get-FileHash $clip).Hash;$mtime=(Get-Item $clip).LastWriteTimeUtc
    $si=[Diagnostics.ProcessStartInfo]::new();$si.FileName=$exe;$si.WorkingDirectory=$dir;$si.UseShellExecute=$false;$si.Arguments='"'+$clip+'"'
    $proc=[Diagnostics.Process]::Start($si)
    WaitFor {$script:w=[PlayerReviewWindows]::MainWindow($proc.Id);$w -ne [IntPtr]::Zero} 'No player window.'
    [PlayerSurfaceWindows]::ShowPlayer($w,$proc.Id)
    [GlassReviewWindows]::Place($w,$proc.Id,1320)
    try{WaitFor {
        if([PlayerReviewWindows]::ActivateExpected($w,$proc.Id,$w) -or [FolderNavigationMenu]::ActivateFreshPlayer($w,$proc.Id)){return $true}
        $b=[GlassReviewWindows]::Client($w,$proc.Id)
        if([MouseGestureReviewInput]::ActivateGenerated($w,$proc.Id,[Drawing.Point]::new($b.Left+[int]($b.Width*.33),$b.Top+12))){
            Start-Sleep -Milliseconds 90
        }
        [PlayerReviewWindows]::ActivateExpected($w,$proc.Id,$w)
    } 'No foreground player.'}
    catch{throw ('No foreground player. '+[PlayerSurfaceWindows]::StartupState($w,$proc.Id)+' '+[MouseGestureReviewInput]::LastMoveStatus)}
    WaitFor {[PlayerReviewWindows]::ButtonName($w,$proc.Id,109).Contains('H.264')} 'No generated video playback.' 12000
    Start-Sleep -Milliseconds 280
    $report.dpi=[PlayerSurfaceWindows]::GetDpiForWindow($w)
    if(Playing){Key 0x20}
    WaitFor {!(Playing)} 'Generated video did not pause.'
    Case 'MOUSE-CONTEXT' {
        $rect=Bounds;$pos=Pos;$vol=Vol
        [MouseGestureReviewInput]::BeginRight($w,$proc.Id,(At .69 .48));[MouseGestureReviewInput]::EndRight()
        WaitFor {Menu} 'Ordinary right click did not open the player menu.'
        [PlayerReviewWindows]::DismissMenu($w,$proc.Id);WaitFor {!(Menu)} 'Menu did not dismiss.'
        Need ((Bounds) -eq $rect -and (Pos) -eq $pos -and (Vol) -eq $vol) 'Right click changed the transport or window.'
        $point=At .61 .44
        [MouseGestureReviewInput]::BeginRight($w,$proc.Id,$point)
        try{[MouseGestureReviewInput]::Aim($w,$proc.Id,$point.X+2,$point.Y+1);Start-Sleep -Milliseconds 80}
        finally{[MouseGestureReviewInput]::EndRight()}
        WaitFor {Menu} 'A sub-threshold right click lost the ordinary context menu.'
    }
    Case 'MOUSE-WHEEL' {
        ReadyVolume
        $start=Vol;$pos=Pos;$point=At .70 .48
        [MouseGestureReviewInput]::Wheel($w,$proc.Id,$point,30);Start-Sleep -Milliseconds 220
        $partial=Vol
        foreach($d in 1..3){[MouseGestureReviewInput]::Wheel($w,$proc.Id,$point,30);Start-Sleep -Milliseconds 45}
        WaitFor {(Vol) -gt $start} 'Four quarter detents did not increase player volume.' 1400
        $up=Vol
        [MouseGestureReviewInput]::Wheel($w,$proc.Id,$point,-120)
        WaitFor {(Vol) -eq $start} 'One reverse detent did not restore the starting volume.'
        $data.wheel=[ordered]@{start=$start;quarter=$partial;detent=$up;restored=(Vol)}
        Need ($partial -eq $start -and (Pos) -eq $pos) 'A partial detent changed volume or wheel sought.'
        foreach($d in 1..23){[MouseGestureReviewInput]::Wheel($w,$proc.Id,$point,120);Start-Sleep -Milliseconds 15}
        WaitFor {(Vol) -eq 100} 'Wheel did not clamp at maximum.'
        foreach($d in 1..23){[MouseGestureReviewInput]::Wheel($w,$proc.Id,$point,-120);Start-Sleep -Milliseconds 15}
        WaitFor {(Vol) -eq 0} 'Wheel did not clamp at minimum.'
        ReadyVolume
    }
    Case 'MOUSE-VERTICAL-VOLUME' {
        ReadyVolume
        $start=Vol;$pos=Pos;$rect=Bounds
        $data.vertical=[ordered]@{start=$start;peak=$null;sideways=$null;end=$null;capture=@();clientHeight=([GlassReviewWindows]::Client($w,$proc.Id)).Height}
        [MouseGestureReviewInput]::BeginRight($w,$proc.Id,(At .70 .57))
        try{
            Drag .70 .57 .70 .32;WaitFor {(Vol) -gt $start} 'Right-half upward drag did not increase player volume.' 1400
            $up=Vol;$data.vertical.peak=$up;$data.vertical.capture+=([MouseGestureReviewInput]::HasCapture($w,$proc.Id))
            Drag .70 .32 .84 .32;Start-Sleep -Milliseconds 150
            $data.vertical.sideways=Vol;$data.vertical.capture+=([MouseGestureReviewInput]::HasCapture($w,$proc.Id))
            Need ([Math]::Abs((Vol)-$up) -le 1) 'Locked vertical gesture changed with horizontal motion.'
            Drag .84 .32 .84 .65;Start-Sleep -Milliseconds 220
            $data.vertical.end=Vol;$data.vertical.capture+=([MouseGestureReviewInput]::HasCapture($w,$proc.Id))
            WaitFor {(Vol) -lt $start} 'Downward reversal did not lower player volume.'
        }finally{[MouseGestureReviewInput]::EndRight()}
        Start-Sleep -Milliseconds 200
        $data.vertical.end=Vol
        Need (!(Menu) -and (Bounds) -eq $rect -and (Pos) -eq $pos -and !(Playing)) 'Vertical gesture changed another player control.'
    }
    if($CheckPanelBrightness){
        Case 'MOUSE-LEFT-PANEL' {
            # Preserve the identified physical panel. Refuse ambiguous multi-display restoration.
            $panels=@(Get-CimInstance -Namespace root/wmi -ClassName WmiMonitorBrightness -Filter 'Active=TRUE')
            Need ($panels.Count -eq 1 -and [Windows.Forms.Screen]::AllScreens.Count -eq 1) 'The single internal panel is not unambiguous.'
            $identity=$panels[0].InstanceName;$old=[int]$panels[0].CurrentBrightness
            $methods=@(Get-CimInstance -Namespace root/wmi -ClassName WmiMonitorBrightnessMethods -Filter 'Active=TRUE'|Where-Object InstanceName -eq $identity)
            Need ($methods.Count -eq 1) 'No unique matching physical panel method.'
            function PanelLevel {
                $selected=@(Get-CimInstance -Namespace root/wmi -ClassName WmiMonitorBrightness -Filter 'Active=TRUE'|Where-Object InstanceName -eq $identity)
                Need ($selected.Count -eq 1) 'Physical panel identity changed.'
                [int]$selected[0].CurrentBrightness
            }
            $before=Vol;$fy=if($old -gt 60){.56}else{.44}
            try{
                [MouseGestureReviewInput]::BeginRight($w,$proc.Id,(At .28 .50))
                try{Drag .28 .50 .28 $fy}finally{[MouseGestureReviewInput]::EndRight()}
                WaitFor {if($fy -lt .50){(PanelLevel) -gt $old}else{(PanelLevel) -lt $old}} 'Physical panel did not change in the requested direction.'
                $level=PanelLevel
                Need ((Vol) -eq $before -and !(Menu)) 'A brightness drag affected player volume or opened the context menu.'
            }finally{
                if((PanelLevel) -ne $old){
                    [void](Invoke-CimMethod -InputObject $methods[0] -MethodName WmiSetBrightness -Arguments @{Timeout=[uint32]0;Brightness=[byte]$old})
                    WaitFor {(PanelLevel) -eq $old} 'The physical brightness did not restore to its original level.'
                }
            }
            $data.panel=[ordered]@{before=$old;after=$level;restored=(PanelLevel);volumeBefore=$before;volumeAfter=(Vol)}
        }
    }
    if($CheckVolumeFallback){
        Case 'MOUSE-LEFT-FALLBACK' {
            ReadyVolume;$before=Vol
            [MouseGestureReviewInput]::BeginRight($w,$proc.Id,(At .28 .55))
            try{Drag .28 .55 .28 .37}finally{[MouseGestureReviewInput]::EndRight()}
            WaitFor {(Vol) -gt $before} 'Fallback display left-side gesture did not raise player volume.'
            $data.fallback=[ordered]@{before=$before;after=(Vol)}
            Need (!(Menu)) 'Fallback volume opened the context menu.'
        }
    }
    Case 'MOUSE-SHUTTLE' {
        $small=Shuttle .07;$large=Shuttle .32;$back=Shuttle -.26
        $data.shuttle=@($small,$large,$back)
        Need ($small.heldEnd -gt $small.heldStart -and ($large.heldEnd-$large.heldStart) -gt ($small.heldEnd-$small.heldStart)+2 -and $back.heldEnd -lt $back.heldStart) 'Held horizontal movement lacked the expected signed, distance-dependent rate.'
    }
    Case 'MOUSE-CANCEL' {
        CenterSeek
        [MouseGestureReviewInput]::BeginRight($w,$proc.Id,(At .50 .42))
        try{
            Drag .50 .42 .65 .42;WaitFor {(Pos) -gt 510} 'Shuttle did not start before cancellation.'
            [MouseGestureReviewInput]::CancelPlayerInput($w,$proc.Id);Start-Sleep -Milliseconds 400;$a=Pos
            Start-Sleep -Milliseconds 550;$b=Pos
        }finally{[MouseGestureReviewInput]::EndRight()}
        Start-Sleep -Milliseconds 180
        Need ([Math]::Abs($a-$b) -le 5 -and !(Menu) -and !(Playing)) 'Cancellation left a running gesture or opened the context menu.'
        $data.cancel=[ordered]@{cancelled=$a;heldAfterCancel=$b}
    }
    Case 'MOUSE-PLAY-RESTORE' {
        CenterSeek;Key 0x20;WaitFor {Playing} 'Resume control failed.'
        [MouseGestureReviewInput]::BeginRight($w,$proc.Id,(At .50 .42))
        try{Drag .50 .42 .67 .42;Start-Sleep -Milliseconds 650}finally{[MouseGestureReviewInput]::EndRight()}
        Start-Sleep -Milliseconds 350;$start=Pos;Start-Sleep -Milliseconds 800;$end=Pos
        $data.resume=[ordered]@{first=$start;last=$end}
        Need ((Playing) -and !(Menu) -and $end-$start -ge 1 -and $end-$start -le 16) 'The released gesture did not resume ordinary playback speed.'
    }
    Case 'MOUSE-SHUTTLE-NEUTRAL' {
        CenterSeek;Key 0x20;WaitFor {Playing} 'Resume control failed.'
        [MouseGestureReviewInput]::BeginRight($w,$proc.Id,(At .5 .42))
        try{
            Drag .50 .42 .67 .42;Start-Sleep -Milliseconds 500
            Drag .67 .42 .50 .42;Start-Sleep -Milliseconds 350
            $neutralStart=Pos;Start-Sleep -Milliseconds 2900;$neutralEnd=Pos
            Drag .50 .42 .55 .42;Start-Sleep -Milliseconds 400
            $after=Pos
        }finally{[MouseGestureReviewInput]::EndRight()}
        $data.neutral=[ordered]@{entered=$neutralStart;lastNeutral=$neutralEnd;afterForward=$after}
        Need ($neutralEnd -ge $neutralStart -and $after -ge $neutralEnd-5) 'Leaving neutral with a forward displacement rewound the playing source.'
        Need (!(Menu) -and (Playing)) 'The completed jog opened a menu or changed playback state.'
    }
    Case 'MOUSE-SHUTTLE-END' {
        # Reaching the end of a local file pauses it. Scanning back and releasing must restore playback.
        CenterSeek;Key 0x20;WaitFor {Playing} 'Resume control failed.'
        [MouseGestureReviewInput]::BeginRight($w,$proc.Id,(At .50 .42))
        try{
            Drag .50 .42 .95 .42
            WaitFor {(Pos) -ge 990} 'A forward scan did not reach the end.' 6000
            Start-Sleep -Milliseconds 400;$atEnd=Pos
            Drag .95 .42 .15 .42;Start-Sleep -Milliseconds 700
        }finally{[MouseGestureReviewInput]::EndRight()}
        Start-Sleep -Milliseconds 500;$first=Pos;Start-Sleep -Milliseconds 1200;$last=Pos
        $data.end=[ordered]@{atEnd=$atEnd;released=$first;later=$last;playing=(Playing)}
        Need ($first -lt 950) 'Scanning back did not leave the end.'
        Need ((Playing) -and $last -gt $first -and !(Menu)) 'A scan that reached the end left playback paused after returning.'
    }
    $report.sourceIntact=((Get-FileHash $clip).Hash -ceq $report.generated -and (Get-Item $clip).LastWriteTimeUtc -eq $mtime)
    $report.status=if($report.sourceIntact -and !($cases|Where-Object status -ne 'PASS')){'PASS'}else{'FAIL'}
}finally{
    [MouseGestureReviewInput]::EndRight()
    if($proc -and !$proc.HasExited -and $w -ne [IntPtr]::Zero){
        [PlayerReviewWindows]::DismissMenu($w,$proc.Id);[PlayerReviewWindows]::Close($w,$proc.Id)
        if(!$proc.WaitForExit(8000)){$proc.Kill()}
    }
    if($tools){foreach($tool in $tools.Values){$tool.Dispose()}}
    Write-Phase0Json (Join-Path $run 'result.json') $report
    Write-Output $run
}
if(!$Baseline -and $report.status -ne 'PASS'){throw 'Mouse playback observations failed. See private receipt.'}
