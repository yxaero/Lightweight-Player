#requires -Version 5.1
[CmdletBinding()]param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$PrivateDirectory,
    [switch]$Baseline
)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'submenu-indicator'
$exe=(Get-Phase0LocalItem $Executable).FullName
$marker=Get-Content -Raw -LiteralPath (Join-Path (Split-Path $exe) 'resume-observer.profile')|ConvertFrom-Json
if([IO.Path]::GetFileName($exe) -cne 'resume-ui-observer.exe' -or (Get-FileHash $exe).Hash -ne $marker.observer){throw 'A matching disposable settings observer is required.'}
foreach($type in 'PlayerReviewWindows','PlayerSurfaceWindows','GlassReviewWindows','FolderNavigationMenu','PixelAuditCorners'){
    Add-Type -Path (Join-Path $PSScriptRoot ($type+'.cs')) -ReferencedAssemblies 'System.Drawing','System.Windows.Forms'
}
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Text;
public static class MenuIndicatorWindow {
    [StructLayout(LayoutKind.Sequential)] struct Box { public int left,top,right,bottom; }
    [StructLayout(LayoutKind.Sequential)] struct MenuInfo { public uint size; public Box bar; public IntPtr menu,window; public int flags; }
    [DllImport("user32.dll")] static extern bool GetMenuBarInfo(IntPtr window,int obj,int item,ref MenuInfo info);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window,out int pid);
    [DllImport("user32.dll")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetMenuString(IntPtr menu,uint i,StringBuilder s,int n,uint flags);
    [DllImport("user32.dll")] static extern IntPtr GetSubMenu(IntPtr menu,int i);
    [DllImport("user32.dll")] static extern bool GetMenuItemRect(IntPtr w,IntPtr menu,uint i,out Box r);
    public static Rectangle Row(IntPtr window,int pid,string label,bool group) {
        int actual; var bar=new MenuInfo{size=(uint)Marshal.SizeOf(typeof(MenuInfo))};
        if(GetWindowThreadProcessId(window,out actual)==0 || actual!=pid || !GetMenuBarInfo(window,-4,0,ref bar))
            throw new InvalidOperationException("Native test popup not available.");
        for(int i=0;i<GetMenuItemCount(bar.menu);i++){
            var text=new StringBuilder(256); GetMenuString(bar.menu,(uint)i,text,text.Capacity,0x400);
            if(text.ToString().Split('\t')[0]!=label || (GetSubMenu(bar.menu,i)!=IntPtr.Zero)!=group)continue;
            Box row; if(GetMenuItemRect(IntPtr.Zero,bar.menu,(uint)i,out row))
                return Rectangle.FromLTRB(row.left,row.top,row.right,row.bottom);
        }
        throw new InvalidOperationException("Expected native menu row not found: "+label);
    }
}
'@
[void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
function WaitFor([scriptblock]$predicate,[string]$why){
    $watch=[Diagnostics.Stopwatch]::StartNew()
    do{if(&$predicate){return};Start-Sleep -Milliseconds 35}while($watch.ElapsedMilliseconds -lt 6500)
    throw $why
}
function Popup([int]$command){[PlayerSurfaceWindows]::Popup($proc.Id,$command)}
function Key([int]$key){[PlayerReviewWindows]::Key($window,$proc.Id,0,$key)}
function Observe([string]$tag,[IntPtr]$menu,[string]$label,[bool]$group){
    Start-Sleep -Milliseconds 110
    $row=[MenuIndicatorWindow]::Row($menu,$proc.Id,$label,$group)
    $scale=$report.dpi/96
    $left=$row.Right-[int][Math]::Round(20*$scale)
    $right=$row.Right-[int][Math]::Round(3.75*$scale)
    $y=[int][Math]::Floor(($row.Top+$row.Bottom)/2)
    $radius=[int][Math]::Round(7*$scale)
    $box=[Drawing.Rectangle]::FromLTRB($left,$y-$radius,$right,$y+$radius+1)
    $image=[PixelAuditCorners]::Capture($window,$proc.Id,$box)
    try{
        $bright=0;$dark=0;$maxRun=0;$rowCount=0
        $centers=[Collections.Generic.List[double]]::new()
        for($yy=0;$yy -lt $image.Height;$yy++){
            $background=$image.GetPixel(0,$yy)
            $sum=0;$count=0
            for($xx=1;$xx -lt $image.Width;$xx++){
                $c=$image.GetPixel($xx,$yy)
                $delta=($c.R+$c.G+$c.B-$background.R-$background.G-$background.B)/3
                if($delta -lt -12){$dark++}
                if($delta -gt 22){$bright++;$count++;$sum+=$xx}
            }
            if($count){$centers.Add($sum/$count);$maxRun=[Math]::Max($maxRun,$count);$rowCount++}
        }
        $tip=if($rowCount){$centers[[int][Math]::Floor($centers.Count/2)]-($centers[0]+$centers[$centers.Count-1])/2}else{0}
        $image.Save((Join-Path $run ($tag+'.png')),[Drawing.Imaging.ImageFormat]::Png)
        $rows[$tag]=[ordered]@{source='composed pixels inside verified native popup';bright=$bright;darkWedge=$dark;maxBrightRow=$maxRun;rowsOfInk=$rowCount;rightwardTipPixels=$tip}
        $frame=[GlassReviewWindows]::Bounds($menu,$proc.Id)
        $printed=Join-Path $run ($tag+'-print.png')
        [void][PlayerSurfaceWindows]::Inspect($menu,$proc.Id,$printed)
        $print=[Drawing.Bitmap]::new($printed)
        try{
            $different=0
            for($yy=0;$yy -lt $image.Height;$yy++){
                for($xx=0;$xx -lt $image.Width;$xx++){
                    $screen=$image.GetPixel($xx,$yy)
                    $native=$print.GetPixel($box.Left-$frame.Left+$xx,$box.Top-$frame.Top+$yy)
                    if([Math]::Abs($screen.R-$native.R)+[Math]::Abs($screen.G-$native.G)+[Math]::Abs($screen.B-$native.B) -gt 10){$different++}
                }
            }
            $rows[$tag].printedPixelsDifferentFromScreen=$different
        }finally{$print.Dispose()}
        if(!$Baseline -and ($dark -or ($group -and ($rowCount -lt 4 -or $tip -lt 1 -or $maxRun -gt [Math]::Ceiling(4*$scale))) -or (!$group -and $bright))){
            throw ('Unexpected submenu pixels in '+$tag+': '+($rows[$tag]|ConvertTo-Json -Compress))
        }
    }finally{$image.Dispose()}
}
$rows=[ordered]@{}
$report=[ordered]@{utc=[DateTime]::UtcNow.ToString('o');os=[Environment]::OSVersion.Version.ToString();release=$marker.player;observer=$marker.observer;baseline=$Baseline.IsPresent;rows=$rows;contract=(Get-FileHash (Join-Path $PSScriptRoot '../acceptance/PLAY-SELECTED-SHARE.md')).Hash;harness=(Get-FileHash $PSCommandPath).Hash;status='NOT_TESTED'}
$proc=$null;$window=[IntPtr]::Zero
try{
    $si=[Diagnostics.ProcessStartInfo]::new();$si.FileName=$exe;$si.UseShellExecute=$false;$si.WorkingDirectory=Split-Path $exe
    $proc=[Diagnostics.Process]::Start($si)
    WaitFor {$script:window=[PlayerReviewWindows]::MainWindow($proc.Id);$window -ne [IntPtr]::Zero} 'Player did not open.'
    [PlayerSurfaceWindows]::ShowPlayer($window,$proc.Id)
    WaitFor {[PlayerReviewWindows]::ActivateExpected($window,$proc.Id,$window) -or [FolderNavigationMenu]::ActivateFreshPlayer($window,$proc.Id)} 'Could not activate test player.'
    $report.dpi=[PlayerSurfaceWindows]::GetDpiForWindow($window)
    [FolderNavigationMenu]::Open($window,$proc.Id)
    WaitFor {(Popup 433) -ne [IntPtr]::Zero} 'Root menu absent.'
    Observe 'root-rest' (Popup 433) 'Subtitles' $true
    $proc.Refresh();$before=$proc.TotalProcessorTime
    $quiet=[Diagnostics.Stopwatch]::StartNew()
    Start-Sleep -Milliseconds 520
    $proc.Refresh()
    $report.stationaryMenu=[ordered]@{elapsedMs=$quiet.ElapsedMilliseconds;processCpuMs=($proc.TotalProcessorTime-$before).TotalMilliseconds}
    for($i=0;$i -lt 30 -and ![PlayerSurfaceWindows]::GroupHighlighted((Popup 433),$proc.Id,'Subtitles');$i++){
        Key 40;Start-Sleep -Milliseconds 35
    }
    if(![PlayerSurfaceWindows]::GroupHighlighted((Popup 433),$proc.Id,'Subtitles')){throw 'Arrow keys did not reach Subtitles.'}
    Observe 'root-selected' (Popup 433) 'Subtitles' $true
    Key 39
    WaitFor {(Popup 362) -ne [IntPtr]::Zero} 'Right did not open Subtitles.'
    Observe 'nested-rest' (Popup 362) 'Timing' $true
    Observe 'leaf' (Popup 362) 'Show subtitles' $false
    # A preceding run can leave the physical pointer at the target row. Start from a
    # different exposed row so the assertion exercises an actual move into Timing.
    WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$false,'Text style')} 'Could not place pointer on adjacent submenu.'
    Start-Sleep -Milliseconds 110
    WaitFor {[FolderNavigationMenu]::PointAt($window,$proc.Id,-1,$false,'Timing')} 'Pointer missed Timing.'
    WaitFor {[PlayerSurfaceWindows]::GroupHighlighted((Popup 362),$proc.Id,'Timing')} 'Hover did not select Timing.'
    WaitFor {(Popup 363) -ne [IntPtr]::Zero} 'Hover did not open Timing.'
    Key 37
    WaitFor {(Popup 363) -eq [IntPtr]::Zero} 'Left did not return to Subtitles.'
    Key 27
    WaitFor {(Popup 362) -eq [IntPtr]::Zero} 'Escape did not return to the root.'
    $report.status='PASS'
}catch{$report.status='FAIL';$report.reason=$_.Exception.GetBaseException().Message;throw}
finally{
    if($proc -and !$proc.HasExited -and $window -ne [IntPtr]::Zero){[PlayerReviewWindows]::DismissMenu($window,$proc.Id);[PlayerReviewWindows]::Close($window,$proc.Id);[void]$proc.WaitForExit(6500)}
    Write-Phase0Json (Join-Path $run 'result.json') $report
    Write-Output $run
}
