#requires -Version 5.1
[CmdletBinding()]param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$GeneratedFixture,
    [Parameter(Mandatory)][string]$MediaTools,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [switch]$ProbeMenuPreference,
    [switch]$FramesOnly
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'pixel-menus'
$exe=(Get-Phase0LocalItem $Executable).FullName
$profile=Get-Content -Raw (Join-Path (Split-Path $exe) 'resume-observer.profile')|ConvertFrom-Json
if([IO.Path]::GetFileName($exe) -cne 'resume-ui-observer.exe' -or (Get-FileHash $exe).Hash -ne $profile.observer){throw 'Use a matching disposable settings observer.'}
if((Get-FileHash $GeneratedFixture).Hash -cne 'E1ABCCF1D3287D134195B9E6DB97C6D27D2677F6C0479B38507FAECFBA7CD31E'){throw 'Expected independently generated landscape sample.'}
$clip=Join-Path $run 'Generated.mp4'
$tools=Open-Phase0Tools $MediaTools
try{
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-i',$GeneratedFixture,'-f','lavfi','-i','anullsrc=r=48000:cl=stereo','-map','0:v:0','-map','1:a:0','-vf','setparams=range=limited:color_primaries=bt709:color_trc=bt709:colorspace=bt709','-t','45','-c:v','libx264','-preset','ultrafast','-threads','2','-g','8','-bf','0','-x264-params','colorprim=bt709:transfer=bt709:colormatrix=bt709','-c:a','aac','-pix_fmt','yuv420p',$clip))
}finally{foreach($handle in $tools.Values){$handle.Dispose()}}
[IO.File]::WriteAllText((Join-Path $run 'Generated.en.srt'),"1`r`n00:00:00,000 --> 00:00:04,000`r`nGenerated subtitle`r`n")
foreach($type in 'PlayerReviewWindows','PlayerSurfaceWindows','GlassReviewWindows','FolderNavigationMenu','SeekPreviewWindows','SmoothReviewPixels','PixelAuditCorners'){
    Add-Type -Path (Join-Path $PSScriptRoot ($type+'.cs')) -ReferencedAssemblies 'System.Drawing','System.Windows.Forms'
}
[void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
$rows=[ordered]@{}
$report=[ordered]@{utc=[DateTime]::UtcNow.ToString('o');machine='XPS';os=[Environment]::OSVersion.Version.ToString();release=$profile.player;observer=$profile.observer;runtime=(Get-FileHash (Join-Path (Split-Path $exe) 'runtime/mpv.exe')).Hash;contract=(Get-FileHash (Join-Path $PSScriptRoot '../acceptance/UI-LOCAL-PIXEL-AUDIT.md')).Hash;harness=(Get-FileHash $PSCommandPath).Hash;surfaces=$rows;status='NOT_TESTED'}
$report.fixture=(Get-FileHash $clip).Hash
function Await([scriptblock]$probe,[string]$why){$watch=[Diagnostics.Stopwatch]::StartNew();do{if(&$probe){return};Start-Sleep -Milliseconds 35}while($watch.ElapsedMilliseconds -lt 7500);throw $why}
function Key([int]$key){[PlayerReviewWindows]::Key($window,$proc.Id,0,$key);Start-Sleep -Milliseconds 85}
function Popup([int]$id){[PlayerSurfaceWindows]::Popup($proc.Id,$id)}
function MenuFrame([string]$name,[IntPtr]$handle){
    $box=[GlassReviewWindows]::Bounds($handle,$proc.Id)
    $client=[GlassReviewWindows]::Client($window,$proc.Id)
    $client.Inflate(-12,-12)
    $corners=[ordered]@{}
    foreach($corner in 'TL','TR','BL','BR'){
        $left=if($corner[1] -eq 'L'){$box.Left-4}else{$box.Right-24}
        $top=if($corner[0] -eq 'T'){$box.Top-4}else{$box.Bottom-24}
        $bounds=[Drawing.Rectangle]::new($left,$top,28,28)
        if(!$client.Contains($bounds)){continue}
        $b=[PixelAuditCorners]::Capture($window,$proc.Id,$bounds)
        try{
            $png=Join-Path $run ($name+'-'+$corner+'.png')
            $b.Save($png,[Drawing.Imaging.ImageFormat]::Png)
            $x=if($corner[1] -eq 'L'){4}else{23}
            $y=if($corner[0] -eq 'T'){4}else{23}
            $in=$b.GetPixel($x,$y);$out=$b.GetPixel($(if($x -eq 4){0}else{27}),$(if($y -eq 4){0}else{27}))
            $corners[$corner]=[ordered]@{firstPixel=($in.ToArgb() -band 16777215).ToString('X6');outside=($out.ToArgb() -band 16777215).ToString('X6');png=(Get-FileHash $png).Hash}
        }finally{$b.Dispose()}
    }
    $report.menuFrames[$name]=[ordered]@{dwmPreference=[PixelAuditCorners]::CurrentPopupPreference($handle,$proc.Id);corners=$corners}
}
$report.menuFrames=[ordered]@{}
function MenuGroup([string]$tag,[string[]]$groups,[int[]]$ids){
    [FolderNavigationMenu]::Open($window,$proc.Id)
    try {
        Await {(Popup 433) -ne [IntPtr]::Zero} 'Root menu absent.'
        if($tag -eq 'files'){MenuFrame 'main-menu-frame' (Popup 433)}
        foreach($i in 0..($groups.Length-1)){
            $label=$groups[$i];$expected=$ids[$i]
            Await {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$false,$label)} ('Missing menu label '+$label)
            Await {[PlayerSurfaceWindows]::GroupHighlighted((Popup $(if($i -eq 0){433}else{$ids[$i-1]})),$proc.Id,$label) -or (Popup $expected) -ne [IntPtr]::Zero} ('Menu hover did not select '+$label)
            if((Popup $expected) -eq [IntPtr]::Zero){Key 39}
            Await {(Popup $expected) -ne [IntPtr]::Zero} ('Missing submenu '+$label)
        }
        Start-Sleep -Milliseconds 160
        $png=Join-Path $run ($tag+'.png')
        $p=[PlayerSurfaceWindows]::Inspect((Popup $expected),$proc.Id,$png)
        $rows[$tag]=[ordered]@{source='native menu paint';width=$p.Width;height=$p.Height;dark=$p.Dark;png=(Get-FileHash $png).Hash}
        if($tag -in @('audio','output')){MenuFrame ($tag+'-frame') (Popup $expected)}
    } finally {
        [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
        Await {(Popup 0) -eq [IntPtr]::Zero} 'Could not dismiss the menu.'
    }
}
function ScreenShot([string]$name,[IntPtr]$handle){
    $r=[GlassReviewWindows]::Bounds($handle,$proc.Id)
    $client=[GlassReviewWindows]::Client($window,$proc.Id)
    if(!$client.Contains($r)){throw 'Transient bounds leave generated player area.'}
    $b=[PixelAuditCorners]::Capture($window,$proc.Id,$r)
    $png=Join-Path $run ($name+'.png')
    try{$b.Save($png,[Drawing.Imaging.ImageFormat]::Png)}finally{$b.Dispose()}
    $rows[$name]=[ordered]@{source='composed screen';width=$r.Width;height=$r.Height;png=(Get-FileHash $png).Hash}
}
$proc=$null
try{
    $si=[Diagnostics.ProcessStartInfo]::new();$si.FileName=$exe;$si.UseShellExecute=$false;$si.WindowStyle='Normal';$si.WorkingDirectory=Split-Path $exe;$si.Arguments='"'+$clip+'"'
    $proc=[Diagnostics.Process]::Start($si)
    Await {$script:window=[PlayerReviewWindows]::MainWindow($proc.Id);$window -ne [IntPtr]::Zero} 'No player.'
    [PlayerSurfaceWindows]::ShowPlayer($window,$proc.Id)
    Await {[PlayerReviewWindows]::ActivateExpected($window,$proc.Id,$window) -or [FolderNavigationMenu]::ActivateFreshPlayer($window,$proc.Id) -or [PlayerSurfaceWindows]::ActivateAtCanvas($window,$proc.Id)} 'Player did not acquire focus.'
    Await {[PlayerReviewWindows]::ButtonName($window,$proc.Id,109).Contains('H.264')} 'Generated media did not start.'
    Key 32
    [GlassReviewWindows]::Place($window,$proc.Id,1880)
    $report.dpi=[PlayerSurfaceWindows]::GetDpiForWindow($window)
    if($ProbeMenuPreference){
        [PlayerReviewWindows]::MenuCommand($window,$proc.Id,109)
        Await {(Popup 310) -ne [IntPtr]::Zero} 'Decoder popup absent.'
        $menu=Popup 310
        Start-Sleep -Milliseconds 200
        MenuFrame 'original' $menu
        $prior=0
        $hr=[PixelAuditCorners]::TestPopupPreference($menu,$proc.Id,3,[ref]$prior)
        try{
            $report.menuPreference=[ordered]@{requested=3;previous=$prior;hresult=$hr;hex=('{0:X8}' -f $hr)}
            Start-Sleep -Milliseconds 220
            MenuFrame 'roundsmall' $menu
        }finally{
            if($hr -ge 0){$ignored=0;[void][PixelAuditCorners]::TestPopupPreference($menu,$proc.Id,$prior,[ref]$ignored)}
            [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
        }
        $report.status='PASS'
        return
    }
    if($FramesOnly){
        MenuGroup 'audio' @('Audio') @(370)
        MenuGroup 'output' @('Settings','Audio output') @(302,391)
        [PlayerReviewWindows]::MenuCommand($window,$proc.Id,109)
        Await {(Popup 310) -ne [IntPtr]::Zero} 'Decoder popup absent.'
        Start-Sleep -Milliseconds 200
        MenuFrame 'decoder-frame' (Popup 310)
        $report.status='PASS'
        return
    }
    $groups=[ordered]@{files=@('Files in this',401);playback=@('Playback',419);range=@('Review range',410);capture=@('Frame capture',340);audio=@('Audio',370);subtitles=@('Subtitles',362);framing=@('Framing',356);size=@('Window size',434);shortcuts=@('Keyboard shortcuts',380);settings=@('Settings',302)}
    foreach($tag in $groups.Keys){MenuGroup $tag @($groups[$tag][0]) @($groups[$tag][1])}
    foreach($g in @(@('language','Preferred language',1140),@('timing','Timing',363),@('style','Text style',366),@('position','Position',430))){
        MenuGroup $g[0] @('Subtitles',$g[1]) @(362,$g[2])
    }
    MenuGroup 'output' @('Settings','Audio output') @(302,391)
    [PlayerReviewWindows]::MenuCommand($window,$proc.Id,362)
    Await {$script:dialog=[PlayerReviewWindows]::Dialog($window,$proc.Id);$dialog -ne [IntPtr]::Zero} 'Subtitle picker absent.'
    [PlayerReviewWindows]::Submit($window,$proc.Id,$dialog,(Join-Path $run 'Generated.en.srt'))
    Await {[PlayerReviewWindows]::Dialog($window,$proc.Id) -eq [IntPtr]::Zero} 'Generated subtitle did not load.'
    Start-Sleep -Milliseconds 250
    MenuGroup 'track' @('Subtitles','Track') @(362,1000)
    [PlayerReviewWindows]::MenuCommand($window,$proc.Id,109)
    Await {(Popup 310) -ne [IntPtr]::Zero} 'Decoder popup absent.'
    MenuFrame 'decoder-frame' (Popup 310)
    [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
    Await {(Popup 0) -eq [IntPtr]::Zero} 'Decoder popup did not dismiss.'
    Key 0x43
    [void][SeekPreviewWindows]::Hover($window,$proc.Id,.35)
    Await {[SeekPreviewWindows]::Visible($window,$proc.Id)} 'Seek thumbnail absent.'
    Await {
        $value=[SeekPreviewWindows]::Color($window,$proc.Id,$true)
        if($value -notmatch '^[0-9A-F]{6}$'){return $false}
        $red=[Convert]::ToInt32($value.Substring(0,2),16)
        $green=[Convert]::ToInt32($value.Substring(2,2),16)
        return $green -gt 100 -and $green-$red -gt 60
    } 'The thumbnail did not display the decoded generated frame.'
    ScreenShot 'thumbnail' ([GlassReviewWindows]::Child($window,$proc.Id,3990))
    $scene=[GlassReviewWindows]::Client($window,$proc.Id)
    $scene.Inflate(-12,-12)
    $snapshot=[PixelAuditCorners]::Capture($window,$proc.Id,$scene)
    $png=Join-Path $run 'player.png'
    try{$snapshot.Save($png,[Drawing.Imaging.ImageFormat]::Png)}finally{$snapshot.Dispose()}
    $rows.player=[ordered]@{source='composed screen';width=$scene.Width;height=$scene.Height;png=(Get-FileHash $png).Hash}
    [SeekPreviewWindows]::Leave($window,$proc.Id)
    [PlayerReviewWindows]::MenuCommand($window,$proc.Id,350)
    Await {$script:hint=[SeekPreviewWindows]::VisibleHint($window,$proc.Id);$hint -ne [IntPtr]::Zero} 'Zoom feedback absent.'
    Start-Sleep -Milliseconds 220
    ScreenShot 'hint' $hint
    [PlayerReviewWindows]::MenuCommand($window,$proc.Id,331)
    if([PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Play'){Key 32}
    [SeekPreviewWindows]::Leave($window,$proc.Id)
    $badge=[SmoothReviewPixels]::SpeedBadge($window)
    Await {$badge -ne [IntPtr]::Zero -and [SmoothReviewPixels]::IsWindowVisible($badge)} 'Speed badge absent.'
    ScreenShot 'badge' $badge
    $report.status='PASS'
}catch{$report.status='FAIL';$report.error=$_.Exception.GetBaseException().Message;throw}
finally{
    if($proc -and !$proc.HasExited -and $window -ne [IntPtr]::Zero){[PlayerReviewWindows]::DismissMenu($window,$proc.Id);[PlayerReviewWindows]::Close($window,$proc.Id);[void]$proc.WaitForExit(7000)}
    Write-Phase0Json (Join-Path $run 'result.json') $report
    Write-Output $run
}
