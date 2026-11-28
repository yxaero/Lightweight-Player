#requires -Version 5.1
[CmdletBinding()]param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$MediaTools,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [switch]$Baseline
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'pixel-audit'
$exe=(Get-Phase0LocalItem $Executable).FullName
$profile=Get-Content -Raw (Join-Path (Split-Path $exe) 'resume-observer.profile') | ConvertFrom-Json
if([IO.Path]::GetFileName($exe) -cne 'resume-ui-observer.exe' -or (Get-FileHash $exe).Hash -ne $profile.observer){throw 'A matching disposable observer is required.'}
foreach($type in 'PlayerReviewWindows','PlayerSurfaceWindows','GlassReviewWindows','FolderNavigationMenu','DirectUrlWindows','SeekPreviewWindows','PixelAuditCorners'){
    Add-Type -Path (Join-Path $PSScriptRoot ($type+'.cs')) -ReferencedAssemblies 'System.Drawing','System.Windows.Forms'
}
[void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
$measured=[ordered]@{}
$report=[ordered]@{utc=[DateTime]::UtcNow.ToString('o');machine='XPS';os=[Environment]::OSVersion.Version.ToString();release=$profile.player;observer=$profile.observer;runtime=(Get-FileHash (Join-Path (Split-Path $exe) 'runtime/mpv.exe')).Hash;generated=[ordered]@{};contract=(Get-FileHash (Join-Path $PSScriptRoot '../acceptance/UI-LOCAL-PIXEL-AUDIT.md')).Hash;harness=(Get-FileHash $PSCommandPath).Hash;reader=(Get-FileHash (Join-Path $PSScriptRoot 'PixelAuditCorners.cs')).Hash;baseline=[bool]$Baseline;panels=$measured;status='NOT_TESTED'}
function WaitFor([scriptblock]$probe,[string]$reason){
    $timer=[Diagnostics.Stopwatch]::StartNew()
    do{if(&$probe){return};Start-Sleep -Milliseconds 60}while($timer.ElapsedMilliseconds -lt 11000)
    throw $reason
}
function Command([int]$id){[PlayerReviewWindows]::MenuCommand($window,$proc.Id,$id);Start-Sleep -Milliseconds 140}
function Key([int]$id){[PlayerReviewWindows]::Key($window,$proc.Id,0,$id);Start-Sleep -Milliseconds 120}
function ObservePanel([string]$name,[int]$command,[string]$cls){
    $client=[GlassReviewWindows]::Client($window,$proc.Id)
    $client.Inflate(-12,-12)
    Command $command
    WaitFor {$script:panel=if($cls -eq 'modal'){[PlayerReviewWindows]::Dialog($window,$proc.Id)}else{[PlayerSurfaceWindows]::Child($window,$proc.Id,$cls)};$panel -ne [IntPtr]::Zero} ('Could not open '+$name)
    Start-Sleep -Milliseconds 320
    $rect=[GlassReviewWindows]::Bounds($panel,$proc.Id)
    if(!$client.Contains($rect)){throw 'Panel extends beyond the exposed player client.'}
    $sample=[PixelAuditCorners]::Capture($window,$proc.Id,$rect)
    $png=Join-Path $run ($color+'-'+$name+'.png')
    try{$sample.Save($png,[Drawing.Imaging.ImageFormat]::Png)}finally{$sample.Dispose()}
    if($color -eq 'blue'){
        $side=[Math]::Ceiling(18*$report.dpi/96)
        $corners=[PixelAuditCorners]::Compare((Join-Path $run ('red-'+$name+'.png')),$png,$side,(Join-Path $run ($name+'-corners.png')))
        $measured[$name]=[ordered]@{width=$rect.Width;height=$rect.Height;patch=$side;corners=@($corners|Select-Object Corner,Background,Mixed,Solid,FirstTouchedX,FirstTouchedY);red=(Get-FileHash (Join-Path $run ('red-'+$name+'.png'))).Hash;blue=(Get-FileHash $png).Hash}
    }
    if(!$Baseline -and $name -eq 'url-width-920' -and $color -eq 'blue'){
        $times=@()
        foreach($trial in 1..10){
            [DirectUrlWindows]::Fill($window,$proc.Id,'https://example.invalid/generated.mp4')
            WaitFor {[DirectUrlWindows]::Enabled($window,$proc.Id,2403)} 'Clear did not enable after text entry.'
            $timer=[Diagnostics.Stopwatch]::StartNew()
            [DirectUrlWindows]::Click($window,$proc.Id,2403)
            $immediate=[DirectUrlWindows]::Text($window,$proc.Id,2401) -eq ''
            while(!$immediate -and $timer.ElapsedMilliseconds -lt 1000 -and [DirectUrlWindows]::Text($window,$proc.Id,2401) -ne ''){Start-Sleep -Milliseconds 5}
            if([DirectUrlWindows]::Text($window,$proc.Id,2401) -ne ''){throw 'Clicking Clear did not empty the URL field.'}
            $times+=@([ordered]@{trial=$trial;clearedOnFirstRead=$immediate;observedMs=$timer.ElapsedMilliseconds})
        }
        $report.urlClear=$times
    }
    if($cls -eq 'modal'){
        [PlayerReviewWindows]::KeyInDialog($window,$proc.Id,$panel,0,27)
        WaitFor {[PlayerReviewWindows]::Dialog($window,$proc.Id) -eq [IntPtr]::Zero} ('Could not dismiss '+$name)
    }else{
        Key 27
        WaitFor {[PlayerSurfaceWindows]::Child($window,$proc.Id,$cls) -eq [IntPtr]::Zero} ('Could not dismiss '+$name)
    }
    Start-Sleep -Milliseconds 300
}
function ClosePlayer{
    if($proc -and !$proc.HasExited -and $window -ne [IntPtr]::Zero){
        [PlayerReviewWindows]::DismissMenu($window,$proc.Id)
        [PlayerReviewWindows]::CancelOwnDialog($window,$proc.Id)
        [PlayerReviewWindows]::Close($window,$proc.Id)
        if(!$proc.WaitForExit(7000)){throw 'Test player did not exit.'}
    }
}
$proc=$null
$tools=Open-Phase0Tools $MediaTools
try{
  foreach($color in 'red','blue'){
    $dir=Join-Path $run $color
    [void][IO.Directory]::CreateDirectory($dir)
    $clip=Join-Path $dir 'Generated.mp4'
    $rgb=if($color -eq 'red'){'0xCE4532'}else{'0x347FD3'}
    [void](Invoke-Phase0Tool $tools['ffmpeg.exe'].Name @('-nostdin','-v','error','-n','-f','lavfi','-i',("color=c="+$rgb+":s=1152x648:r=8:d=45"),'-an','-c:v','libx264','-preset','ultrafast','-threads','2','-pix_fmt','yuv420p',$clip))
    $report.generated[$color]=(Get-FileHash $clip).Hash
    $start=[Diagnostics.ProcessStartInfo]::new()
    $start.FileName=$exe;$start.WorkingDirectory=Split-Path $exe;$start.UseShellExecute=$false;$start.WindowStyle='Normal';$start.Arguments='"'+$clip+'"'
    $proc=[Diagnostics.Process]::Start($start)
    WaitFor {$script:window=[PlayerReviewWindows]::MainWindow($proc.Id);$window -ne [IntPtr]::Zero} 'No player window.'
    [PlayerSurfaceWindows]::ShowPlayer($window,$proc.Id)
    WaitFor {[PlayerReviewWindows]::ActivateExpected($window,$proc.Id,$window) -or [FolderNavigationMenu]::ActivateFreshPlayer($window,$proc.Id) -or [PlayerSurfaceWindows]::ActivateAtCanvas($window,$proc.Id)} 'Playback did not acquire focus.'
    WaitFor {[PlayerReviewWindows]::ButtonName($window,$proc.Id,103) -eq 'Pause' -and [PlayerReviewWindows]::ButtonName($window,$proc.Id,109).Contains('H.264')} 'Generated media did not reach playback.'
    Key 32
    [GlassReviewWindows]::Place($window,$proc.Id,1930)
    [SeekPreviewWindows]::Leave($window,$proc.Id)
    Start-Sleep -Milliseconds 2600
    $report.dpi=[PlayerSurfaceWindows]::GetDpiForWindow($window)
    $report.highContrast=[PlayerSurfaceWindows]::HighContrast()
    foreach($row in @(@('url',433,'#32770'),@('playlist',403,'LightweightPlayerPlaylist'),@('info',424,'LightweightPlayerInspector'),@('details',425,'LightweightPlayerInspector'),@('captions',426,'LightweightPlayerInspector'),@('shortcuts',383,'modal'))){
        ObservePanel $row[0] $row[1] $row[2]
    }
    if(!$Baseline){
        foreach($size in 920,1930){
            [GlassReviewWindows]::Place($window,$proc.Id,$size)
            Start-Sleep -Milliseconds 450
            ObservePanel ('url-width-'+$size) 433 '#32770'
        }
    }
    ClosePlayer
  }
  $fail=@($measured.Values|ForEach-Object {$_.corners}|Where-Object {$_.Mixed -lt 8 -or $_.Background -lt 12 -or $_.Solid -lt 100})
  $report.edgeGate=if($fail.Count){'FAIL'}else{'PASS'}
  if(!$Baseline -and $fail.Count){throw ('Missing antialiasing on '+$fail.Count+' panel corners.')}
  if(!$Baseline){
      foreach($surface in $measured.Values){
          $distances=@($surface.corners.FirstTouchedX)+@($surface.corners.FirstTouchedY)
          $range=$distances|Measure-Object -Minimum -Maximum
          if($range.Maximum-$range.Minimum -gt 1){throw 'The four half-coverage contours have inconsistent insets.'}
      }
  }
  $report.status='PASS'
}catch{$report.status='FAIL';$report.error=$_.Exception.GetBaseException().Message;throw}
finally{
    ClosePlayer
    foreach($handle in $tools.Values){$handle.Dispose()}
    Write-Phase0Json (Join-Path $run 'result.json') $report
    Write-Output $run
}
