#requires -Version 5.1
[CmdletBinding()]param([Parameter(Mandatory)][string]$Executable,[Parameter(Mandatory)][string]$PrivateDirectory)
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run=New-Phase0Run $PrivateDirectory 'smooth-drag'
$exe=(Get-Phase0LocalItem $Executable).FullName
$p=Get-Content -Raw (Join-Path (Split-Path $exe) 'resume-observer.profile')|ConvertFrom-Json
if([IO.Path]::GetFileName($exe) -cne 'resume-ui-observer.exe' -or (Get-FileHash $exe).Hash -ne $p.observer){throw 'A matched disposable observer is required.'}
foreach($file in 'PlayerReviewWindows','GlassReviewWindows','PlayerSurfaceWindows','DirectUrlWindows','AspectReviewWindows','FolderNavigationMenu','SmoothReviewPixels'){
    Add-Type -Path (Join-Path $PSScriptRoot ($file+'.cs')) -ReferencedAssemblies 'System.Drawing','System.Windows.Forms'
}
Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Drawing;
using System.Runtime.InteropServices;
public static class SmoothDragInput {
    [StructLayout(LayoutKind.Sequential)] struct Mouse {public int X,Y;public uint Data,Flags,Time;public IntPtr Extra;}
    [StructLayout(LayoutKind.Sequential)] struct Input {public uint Type;public Mouse Mouse;}
    [StructLayout(LayoutKind.Sequential)] struct Info {public int Size,Flags;public IntPtr Active,Focus,Capture,MenuOwner,MoveSize,Caret;public int L,T,R,B;}
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr w,out int pid);
    [DllImport("user32.dll")] static extern bool GetGUIThreadInfo(uint thread,ref Info info);
    [DllImport("user32.dll")] static extern short GetAsyncKeyState(int vk);
    [DllImport("user32.dll")] static extern bool SetCursorPos(int x,int y);
    [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(Point p);
    [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr w,uint kind);
    [DllImport("user32.dll")] static extern IntPtr SendMessageTimeout(IntPtr w,uint msg,IntPtr a,IntPtr b,uint flags,uint timeout,out IntPtr result);
    [DllImport("user32.dll",SetLastError=true)] static extern uint SendInput(uint n,Input[] input,int size);
    public static bool Capturing(IntPtr w,int pid) {
        int owner;uint t=GetWindowThreadProcessId(w,out owner);
        if(t==0 || owner!=pid || GetForegroundWindow()!=w) throw new InvalidOperationException("Original player lost foreground ownership.");
        var info=new Info{Size=Marshal.SizeOf(typeof(Info))};
        return GetGUIThreadInfo(t,ref info) && (info.Flags&2)!=0 && info.MoveSize==w && GetAsyncKeyState(1)<0;
    }
    static void Button(uint flags) {
        if(SendInput(1,new[]{new Input{Mouse=new Mouse{Flags=flags}}},Marshal.SizeOf(typeof(Input)))!=1) throw new Win32Exception();
    }
    public static void Start(IntPtr w,int pid,Point p){
        Capturing(w,pid);IntPtr hit;
        if(GetAsyncKeyState(1)<0 || GetAncestor(WindowFromPoint(p),2)!=w || !SetCursorPos(p.X,p.Y) ||
           SendMessageTimeout(w,0x84,IntPtr.Zero,(IntPtr)((p.X&65535)|((p.Y&65535)<<16)),2,600,out hit)==IntPtr.Zero || hit.ToInt32()!=17)
            throw new InvalidOperationException("The player bottom-right resizing target is unavailable.");
        Capturing(w,pid);
        if(GetAncestor(WindowFromPoint(p),2)!=w) throw new InvalidOperationException("Foreign drag target.");
        Button(2);
    }
    public static void Move(IntPtr w,int pid,Point p){
        if(!Capturing(w,pid) || !SetCursorPos(p.X,p.Y))throw new InvalidOperationException("The initiated player resize is no longer held.");
    }
    public static void Release(){Button(4);}
}
'@ -ReferencedAssemblies 'System.Drawing'
[void][PlayerReviewWindows]::SetThreadDpiAwarenessContext([IntPtr](-4))
$rows=[Collections.Generic.List[object]]::new()
$r=[ordered]@{utc=[DateTime]::UtcNow.ToString('o');machine='XPS';os=[Environment]::OSVersion.Version.ToString();release=$p.player;observer=$p.observer;runtime=(Get-FileHash (Join-Path (Split-Path $exe) 'runtime/mpv.exe')).Hash;harness=(Get-FileHash $PSCommandPath).Hash;status='NOT_TESTED';rows=$rows}
$proc=$null;$held=$false
function WaitFor([scriptblock]$condition,[string]$why){
    $timer=[Diagnostics.Stopwatch]::StartNew()
    do{if(&$condition){return};Start-Sleep -Milliseconds 35}while($timer.Elapsed.TotalSeconds -lt 5)
    throw $why
}
function Sample([string]$label,[bool]$expectHeld){
    $active=[SmoothDragInput]::Capturing($window,$proc.Id)
    if($active -ne $expectHeld){throw 'Resize-loop or mouse state changed before measurement.'}
    $c=[GlassReviewWindows]::Client($window,$proc.Id)
    if([Math]::Abs($c.Width-$c.Height*16/9) -gt 2){throw 'Live client lost the empty-player aspect.'}
    $check=[PlayerSurfaceWindows]::GetDlgItem($panel,2405)
    if(![PlayerSurfaceWindows]::ExposedInPlayer($window,$panel,$proc.Id,2405)){throw 'Checkbox lost its hit target.'}
    $region=[GlassReviewWindows]::Bounds($check,$proc.Id)
    $shot=[GlassReviewWindows]::Capture($window,$proc.Id)
    try{
        $control=[SmoothReviewPixels]::Crop($shot,$c,$region)
        try{$edge=[SmoothReviewPixels]::Checkmark($control,(Join-Path $run ($label+'.png')))}finally{$control.Dispose()}
    }finally{$shot.Dispose()}
    if([SmoothDragInput]::Capturing($window,$proc.Id) -ne $expectHeld -or $edge.IntermediatePixels -lt 6 -or $edge.Levels -lt 4){throw 'Checkbox coverage or resize loop changed during sample.'}
    $rows.Add([ordered]@{sample=$label;activeMouseSizingLoop=$active;client=@($c.Width,$c.Height);checkbox=$edge;sampleSha256=(Get-FileHash (Join-Path $run ($label+'.png'))).Hash})
}
try{
    $proc=Start-Process -FilePath $exe -WorkingDirectory (Split-Path $exe) -WindowStyle Normal -PassThru
    WaitFor {$script:window=[PlayerReviewWindows]::MainWindow($proc.Id);$window -ne [IntPtr]::Zero} 'Empty player unavailable.'
    [PlayerSurfaceWindows]::ShowPlayer($window,$proc.Id)
    WaitFor {[PlayerReviewWindows]::ActivateExpected($window,$proc.Id,$window) -or [FolderNavigationMenu]::ActivateFreshPlayer($window,$proc.Id)} 'Test focus unavailable.'
    [GlassReviewWindows]::Place($window,$proc.Id,1272)
    [PlayerReviewWindows]::Key($window,$proc.Id,1,0x55)
    WaitFor {$script:panel=[DirectUrlWindows]::Panel($window,$proc.Id);$panel -ne [IntPtr]::Zero} 'URL panel unavailable.'
    [DirectUrlWindows]::Click($window,$proc.Id,2405)
    WaitFor {[DirectUrlWindows]::Checked($window,$proc.Id,2405)} 'Checkbox unavailable.'
    $g=[AspectReviewWindows]::Read($window,$proc.Id);$r.dpi=$g.Dpi
    $start=[Drawing.Point]::new($g.Window.Right-3,$g.Window.Bottom-3)
    Sample 'initial' $false
    [SmoothDragInput]::Start($window,$proc.Id,$start);$held=$true
    WaitFor {[SmoothDragInput]::Capturing($window,$proc.Id)} 'Windows did not enter mouse sizing mode.'
    foreach($step in 96,210,60){
        $to=[Drawing.Point]::new($start.X+$step,$start.Y+[int]($step*9/16))
        [SmoothDragInput]::Move($window,$proc.Id,$to)
        WaitFor {$v=[GlassReviewWindows]::Client($window,$proc.Id);[Math]::Abs($v.Width-($g.Window.Width+$step)) -lt 12} 'HWND dimensions did not follow the held drag.'
        Sample ('held-'+$step) $true
    }
    [SmoothDragInput]::Release();$held=$false
    WaitFor {![SmoothDragInput]::Capturing($window,$proc.Id)} 'Windows sizing loop stayed active.'
    Sample 'released' $false
    $r.status='PASS'
}catch{$r.status='FAIL';$r.error=$_.Exception.GetBaseException().Message;throw}
finally{
    if($held){[SmoothDragInput]::Release()}
    if($proc -and !$proc.HasExited -and $window){[PlayerReviewWindows]::Close($window,$proc.Id);[void]$proc.WaitForExit(6000)}
    Write-Phase0Json (Join-Path $run 'result.json') $r
    Write-Output $run
}
