#requires -Version 5.1
[CmdletBinding()]param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [Parameter(Mandatory)][string]$MediaTools,
    [switch]$Baseline
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'glass'
$exe=(Get-Phase0LocalItem $Executable).FullName
$marker=Get-Content -Raw -LiteralPath (Join-Path (Split-Path $exe) 'resume-observer.profile') | ConvertFrom-Json
if([IO.Path]::GetFileName($exe) -cne 'resume-ui-observer.exe' -or (Get-FileHash $exe).Hash -cne $marker.observer){throw 'Disposable observer required.'}
foreach($file in 'PlayerReviewWindows.cs','PlayerSurfaceWindows.cs','GlassReviewWindows.cs'){
    Add-Type -Path (Join-Path $PSScriptRoot $file) -ReferencedAssemblies 'System.Drawing','System.Windows.Forms'
}
[void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
$report=[ordered]@{mode=if($Baseline){'baseline'}else{'candidate'};utc=[DateTime]::UtcNow.ToString('o');
    os=[Environment]::OSVersion.Version.ToString();shipping=$marker.player;observer=$marker.observer;
    runtime=(Get-FileHash (Join-Path (Split-Path $exe) 'runtime/mpv.exe')).Hash;
    highContrast=[PlayerSurfaceWindows]::HighContrast();controlPaint=[ordered]@{};display=[ordered]@{};
    cropInsetPhysicalPixels=12;status='NOT_TESTED'}
$proc=$null
function WaitFor([scriptblock]$condition,[string]$why){
    $clock=[Diagnostics.Stopwatch]::StartNew()
    do {if(&$condition){return};Start-Sleep -Milliseconds 60}while($clock.Elapsed.TotalSeconds -lt 10)
    throw $why
}
function OpenTest([string]$media=''){
    $start=[Diagnostics.ProcessStartInfo]::new()
    $start.FileName=$exe;$start.WorkingDirectory=Split-Path $exe
    $start.UseShellExecute=$false;$start.WindowStyle='Normal'
    if($media){$start.Arguments='"'+$media+'"'}
    $script:proc=[Diagnostics.Process]::Start($start)
    WaitFor {
        if($proc.HasExited){throw ('Player exited during startup with code '+$proc.ExitCode)}
        $script:window=[PlayerReviewWindows]::MainWindow($proc.Id);$window -ne [IntPtr]::Zero
    } 'Player absent.'
    [PlayerSurfaceWindows]::ShowPlayer($window,$proc.Id)
    if($media){WaitFor {[PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Pause'} 'Generated video did not start.'}
    [GlassReviewWindows]::Place($window,$proc.Id,1440)
    $shell=New-Object -ComObject WScript.Shell
    [void]$shell.AppActivate($proc.Id)
    [void][PlayerReviewWindows]::ActivateExpected($window,$proc.Id,$window)
    Start-Sleep -Milliseconds 400
    $report.dpi=[PlayerSurfaceWindows]::GetDpiForWindow($window)
}
function CloseTest{
    if($proc -and !$proc.HasExited){
        [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
        [PlayerReviewWindows]::Close($window,$proc.Id)
        if(!$proc.WaitForExit(8000)){throw 'Test player failed to exit.'}
    }
    if($proc){$proc.Dispose();$script:proc=$null}
}
function PrintControl([string]$name,[int]$id,[bool]$pressed=$false){
    $r=[GlassReviewWindows]::ControlPaint($window,$proc.Id,$id,$pressed)
    $report.controlPaint[$name]=[ordered]@{name=$r.Name;colors=$r.Colors;sha256=$r.Hash;untouched=[math]::Round($r.Sentinel,4);
        pale=[math]::Round($r.Light,4);dark=[math]::Round($r.Dark,4)}
}
function ClipShot([string]$name){
    $bmp=[GlassReviewWindows]::Capture($window,$proc.Id)
    try{
        $png=Join-Path $run ($name+'.png')
        $bmp.Save($png,[Drawing.Imaging.ImageFormat]::Png)
        $report.display[$name]=[ordered]@{width=$bmp.Width;height=$bmp.Height;sha256=(Get-FileHash $png).Hash}
    }finally{$bmp.Dispose()}
}
function TestColors{
    $c=[GlassReviewWindows]::Client($window,$proc.Id)
    $d=[GlassReviewWindows]::Bounds([GlassReviewWindows]::Child($window,$proc.Id,109),$proc.Id)
    $x=[int]($d.Left+$d.Width/2-$c.Left-12)
    $y=[int]($d.Bottom+3*$report.dpi/96-$c.Top-12)
    $phases=@{}
    $clock=[Diagnostics.Stopwatch]::StartNew()
    while($clock.Elapsed.TotalSeconds -lt 6 -and $phases.Count -lt 2){
        $b=[GlassReviewWindows]::Capture($window,$proc.Id)
        try{
            $adj=$b.GetPixel($x,$y-140)
            $inside=$b.GetPixel($x,$y)
            $phase=if($adj.R -gt $adj.B+75){'red'}elseif($adj.B -gt $adj.R+75){'blue'}else{'unknown'}
            if($phase -ne 'unknown'){
                $phases[$phase]=[ordered]@{clear=@($adj.R,$adj.G,$adj.B);dock=@($inside.R,$inside.G,$inside.B)}
            }
        }finally{$b.Dispose()}
        Start-Sleep -Milliseconds 110
    }
    $report.display.transfer=$phases
    if($phases.Count -ne 2){throw 'Animated fixture did not expose both source patches.'}
    $report.display.redTransmission=[math]::Round(($phases.red.dock[0]-$phases.blue.dock[0])/($phases.red.clear[0]-$phases.blue.clear[0]),3)
    $report.display.blueTransmission=[math]::Round(($phases.blue.dock[2]-$phases.red.dock[2])/($phases.blue.clear[2]-$phases.red.clear[2]),3)
    [GlassReviewWindows]::Hover($window,$proc.Id,0)
    WaitFor { ![GlassReviewWindows]::Visible($window,$proc.Id,109) } 'Dock did not auto-hide away from controls.'
    $b=[GlassReviewWindows]::Capture($window,$proc.Id)
    try{
        $a=$b.GetPixel($x,$y);$outside=$b.GetPixel($x,$y-140)
        $report.display.hiddenDock=@($a.R,$a.G,$a.B)
        $report.display.hiddenSource=@($outside.R,$outside.G,$outside.B)
        # The displayed uniform source has spatial dithering. Derive its exact observed color set
        # from an adjacent clear patch in this same frame instead of assuming a single RGB triplet.
        $reference=[Collections.Generic.HashSet[int]]::new()
        foreach($dx in 0..63){foreach($dy in 0..63){[void]$reference.Add($b.GetPixel($x+$dx,$y-180+$dy).ToArgb())}}
        $unknown=0
        foreach($dx in 0..7){foreach($dy in 0..7){if(!$reference.Contains($b.GetPixel($x+$dx,$y+$dy).ToArgb())){$unknown++}}}
        $report.display.hiddenPixelsOutsideSourcePalette=$unknown
        $report.display.clearPatchColorCount=$reference.Count
        if($unknown){throw 'Hidden controls altered the uniform source.'}
    }finally{$b.Dispose()}
}
$handles=$null
try{
    $handles=Open-Phase0Tools $MediaTools
    $scene=Join-Path $run 'Dawn at the lake.mp4';$png=Join-Path $run 'fixture.png';$colors=Join-Path $run 'Alternating.mp4'
    [GlassReviewWindows]::Scene($png)
    $ff=Join-Path $MediaTools ffmpeg.exe
    $null=Invoke-Phase0Tool $ff @('-nostdin','-v','error','-loop','1','-framerate','8','-i',$png,'-t','30','-pix_fmt','yuv420p','-c:v','libx264','-preset','ultrafast','-threads','2',$scene)
    $null=Invoke-Phase0Tool $ff @('-nostdin','-v','error','-f','lavfi','-i',"color=c=0xCC4134:s=960x540:r=12:d=30,drawbox=x=0:y=0:w=iw:h=ih:color=0x3287CC:t=fill:enable='lt(mod(t,4),2)'",'-pix_fmt','yuv420p','-c:v','libx264','-preset','ultrafast','-threads','2',$colors)
    $report.generated=@((Get-FileHash $scene).Hash,(Get-FileHash $colors).Hash)
    OpenTest
    # Reset the real pointer before collecting the resting state. The previous foreground
    # application may have left it over the future title button.
    [GlassReviewWindows]::Hover($window,$proc.Id,0);Start-Sleep -Milliseconds 360
    PrintControl 'openRest' 101
    PrintControl 'menuRest' 102
    PrintControl 'disabledSeek' 106
    [GlassReviewWindows]::Hover($window,$proc.Id,102);Start-Sleep -Milliseconds 240
    PrintControl 'menuHover' 102
    if(!$Baseline){
        WaitFor {
            [GlassReviewWindows]::Hover($window,$proc.Id,102)
            PrintControl 'menuHover' 102
            $report.controlPaint.menuHover.sha256 -ne $report.controlPaint.menuRest.sha256
        } 'The Menu hover state did not appear over the visible target.'
    }
    PrintControl 'menuPressed' 102 $true
    [GlassReviewWindows]::Hover($window,$proc.Id,0);Start-Sleep -Milliseconds 180
    ClipShot 'empty'
    $frame=[GlassReviewWindows]::Frame($window,$proc.Id)
    $report.display.frame=[ordered]@{clientInsets=$frame[0..3];brightStraightEdgeSamples=$frame[4];samples=$frame[5];dwmQuery=$frame[6];dwmBorderColor=$frame[7]}
    for($i=0;$i -lt 18 -and [GlassReviewWindows]::FocusedId($window,$proc.Id) -ne 102;$i++){
        [PlayerReviewWindows]::Key($window,$proc.Id,0,9);Start-Sleep -Milliseconds 80
    }
    if([GlassReviewWindows]::FocusedId($window,$proc.Id) -ne 102){throw 'Keyboard could not focus the visible Menu.'}
    PrintControl 'menuKeyboardFocus' 102
    [PlayerReviewWindows]::Key($window,$proc.Id,1,0x55)
    WaitFor {$script:urlPanel=[PlayerSurfaceWindows]::Child($window,$proc.Id,'#32770');$urlPanel -ne [IntPtr]::Zero} 'URL panel was not opened by keyboard.'
    PrintControl 'urlCancel' 2
    PrintControl 'urlCancelPressed' 2 $true
    PrintControl 'urlOpenDisabled' 1
    ClipShot 'url'
    [PlayerSurfaceWindows]::ControlClick($urlPanel,$proc.Id,2)
    WaitFor {[PlayerSurfaceWindows]::Child($window,$proc.Id,'#32770') -eq [IntPtr]::Zero} 'URL panel stayed open after Cancel.'
    CloseTest
    OpenTest $scene
    [GlassReviewWindows]::Hover($window,$proc.Id,109);Start-Sleep -Milliseconds 320
    PrintControl 'decoderHover' 109
    PrintControl 'decoderPressed' 109 $true
    ClipShot 'playback'
    $geometry=[GlassReviewWindows]::Client($window,$proc.Id)
    $report.display.aspect=[math]::Round($geometry.Width/$geometry.Height,4)
    CloseTest
    OpenTest $colors
    [GlassReviewWindows]::Hover($window,$proc.Id,109);Start-Sleep -Milliseconds 300
    TestColors
    if(!$Baseline -and !$report.highContrast){
        foreach($name in $report.controlPaint.Keys){
            $paint=$report.controlPaint[$name]
            if($paint.untouched -gt .85 -or $paint.pale -gt .65 -or $paint.colors -lt 3){throw ('Missing independently themed control: '+$name)}
        }
        if((@('menuRest','menuHover','menuPressed','menuKeyboardFocus') | ForEach-Object {$report.controlPaint[$_].sha256} | Sort-Object -Unique).Count -lt 4){throw 'Rest, hover, press and focus did not produce distinct Menu states.'}
        if($report.controlPaint.urlCancel.sha256 -eq $report.controlPaint.urlCancelPressed.sha256){throw 'URL action did not show its pressed state.'}
        if($report.display.redTransmission -le .02 -or $report.display.blueTransmission -le .02){throw 'No measurable picture transmission through the dock.'}
    }
    $report.status='PASS'
}catch{
    $report.error=$_.Exception.GetBaseException().Message;$report.status='FAIL';throw
}finally{
    try{CloseTest}finally{
        if($handles){foreach($h in $handles.Values){$h.Dispose()}}
        Write-Phase0Json (Join-Path $run 'result.json') $report
        Write-Output $run
    }
}
