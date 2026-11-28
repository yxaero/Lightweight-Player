#requires -Version 5.1
# Draft UI-LOCAL-TOUCH-SEEK checks (TS-01..TS-07) through Windows touch injection (InjectTouchInput).
# Run in an unlocked interactive session. Executable is a local-settings observer from New-LocalSettingsObserver.ps1
# so the player does not touch the user's saved positions.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Executable,
    [Parameter(Mandatory)][string]$BinDirectory,
    [Parameter(Mandatory)][string]$PrivateDirectory
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '../../scripts/Phase0.Common.ps1')
$run = New-Phase0Run $PrivateDirectory 'touch-seek'
$tools = Open-Phase0Tools $BinDirectory
$exe = (Get-Phase0LocalItem $Executable).FullName
$duration = 60
$media = Join-Path $run 'touch-seek.mp4'
try {
    Invoke-Phase0Tool (Join-Path (Get-Phase0LocalItem $BinDirectory -Directory).FullName 'ffmpeg.exe') @(
        '-hide_banner', '-loglevel', 'error', '-f', 'lavfi', '-i', "testsrc2=size=1280x720:rate=30:duration=$duration",
        '-c:v', 'libx264', '-preset', 'veryfast', '-g', '30', '-pix_fmt', 'yuv420p', $media) 120000 | Out-Null
} finally { foreach ($h in $tools.Values) { $h.Dispose() } }

Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
public static class TouchSeekInput {
    [StructLayout(LayoutKind.Sequential)] public struct Pt { public int X, Y; }
    [StructLayout(LayoutKind.Sequential)] public struct Rc { public int Left, Top, Right, Bottom; }
    // POINTER_INFO and POINTER_TOUCH_INFO from WinUser.h.
    [StructLayout(LayoutKind.Sequential)] struct Pointer {
        public uint Type, Id, Frame, Flags; public IntPtr Source, Hwnd; public Pt Pixel, Hi, PixelRaw, HiRaw;
        public uint Time, History; public int InputData; public uint KeyStates; public ulong Performance; public uint ButtonChange;
    }
    [StructLayout(LayoutKind.Sequential)] struct Contact {
        public Pointer Pointer; public uint Flags, Mask; public Rc Area, AreaRaw; public uint Orientation, Pressure;
    }
    [StructLayout(LayoutKind.Sequential)] struct MonitorInfo { public int Size; public Rc Monitor, Work; public uint Flags; }
    [DllImport("user32.dll", SetLastError = true)] static extern bool InitializeTouchInjection(uint max, uint feedback);
    [DllImport("user32.dll", SetLastError = true)] static extern bool InjectTouchInput(uint n, Contact[] data);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr w, out Rc r);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr w, out Rc r);
    [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr w, ref Pt p);
    [DllImport("user32.dll")] static extern IntPtr SendMessageW(IntPtr w, uint m, IntPtr wp, IntPtr lp);
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr w);
    [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr v);
    [DllImport("user32.dll")] static extern int GetDlgCtrlID(IntPtr w);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32.dll")] static extern IntPtr GetParent(IntPtr w);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowTextW(IntPtr w, StringBuilder s, int n);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassNameW(IntPtr w, StringBuilder s, int n);
    [DllImport("user32.dll")] static extern IntPtr MonitorFromWindow(IntPtr w, uint flags);
    [DllImport("user32.dll")] static extern bool GetMonitorInfoW(IntPtr m, ref MonitorInfo info);
    delegate bool Visit(IntPtr w, IntPtr arg);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr w, Visit fn, IntPtr arg);

    static bool ready;
    static void Inject(uint flags, Pt p) {
        if (!ready) { if (!InitializeTouchInjection(1, 1)) throw new Win32Exception(Marshal.GetLastWin32Error()); ready = true; }
        var c = new Contact { Pointer = new Pointer { Type = 2, Id = 0, Flags = flags, Pixel = p }, Mask = 7,
            Area = new Rc { Left = p.X - 2, Right = p.X + 2, Top = p.Y - 2, Bottom = p.Y + 2 }, Orientation = 90, Pressure = 512 };
        for (int i = 0; i < 20; i++) {
            if (InjectTouchInput(1, new[] { c })) return;
            int e = Marshal.GetLastWin32Error();
            if (e != 21) throw new Win32Exception(e, "InjectTouchInput error " + e);
            Thread.Sleep(2);
        }
        throw new InvalidOperationException("touch injection busy");
    }
    const uint Down = 0x10000 | 6, Update = 0x20000 | 6, Up = 0x40000;
    public static Pt Client(IntPtr w, double fx, double fy) {
        Rc r; GetClientRect(w, out r);
        var p = new Pt { X = (int)(r.Right * fx), Y = (int)(r.Bottom * fy) }; ClientToScreen(w, ref p); return p;
    }
    public static Pt ClientPx(IntPtr w, int x, int y) { var p = new Pt { X = x, Y = y }; ClientToScreen(w, ref p); return p; }
    public static int ClientWidth(IntPtr w) { Rc r; GetClientRect(w, out r); return r.Right; }
    public static int HitTest(IntPtr w, Pt p) {
        return SendMessageW(w, 0x84, IntPtr.Zero, (IntPtr)((p.X & 0xffff) | ((p.Y & 0xffff) << 16))).ToInt32();
    }
    public static void Tap(Pt p) { Inject(Down, p); Thread.Sleep(40); Inject(Up, p); }
    public static void Taps(Pt p, int count) { for (int i = 0; i < count; i++) { if (i > 0) Thread.Sleep(110); Tap(p); } }
    public static void Drag(Pt from, int dx, int dy) {
        const int steps = 14;
        Inject(Down, from); Thread.Sleep(60);
        for (int i = 1; i <= steps; i++) { Inject(Update, new Pt { X = from.X + dx * i / steps, Y = from.Y + dy * i / steps }); Thread.Sleep(16); }
        Thread.Sleep(60);
        Inject(Up, new Pt { X = from.X + dx, Y = from.Y + dy });
    }
    static IntPtr Child(IntPtr main, int id) {
        IntPtr found = IntPtr.Zero;
        EnumChildWindows(main, (c, a) => { if (GetDlgCtrlID(c) == id) { found = c; return false; } return true; }, IntPtr.Zero);
        return found;
    }
    public static string Text(IntPtr main, int id) { var sb = new StringBuilder(64); GetWindowTextW(Child(main, id), sb, 64); return sb.ToString(); }
    public static double Rail(IntPtr main) {
        var rail = Child(main, 106); if (rail == IntPtr.Zero) return double.NaN;
        int pos = SendMessageW(rail, 0x400, IntPtr.Zero, IntPtr.Zero).ToInt32();
        int min = SendMessageW(rail, 0x401, IntPtr.Zero, IntPtr.Zero).ToInt32();
        int max = SendMessageW(rail, 0x402, IntPtr.Zero, IntPtr.Zero).ToInt32();
        return max > min ? (double)(pos - min) / (max - min) : double.NaN;
    }
    // Visibility of the player's direct overlay plane with this window text.
    public static bool Plane(IntPtr main, string text) {
        bool visible = false;
        EnumChildWindows(main, (c, a) => {
            if (GetParent(c) != main) return true;
            var cls = new StringBuilder(64); GetClassNameW(c, cls, 64);
            var t = new StringBuilder(64); GetWindowTextW(c, t, 64);
            if (cls.ToString() == "LightweightPlayerChrome" && t.ToString() == text) { visible = IsWindowVisible(c); return false; }
            return true;
        }, IntPtr.Zero);
        return visible;
    }
    public static Rc MonitorRect(IntPtr w) {
        var info = new MonitorInfo { Size = Marshal.SizeOf(typeof(MonitorInfo)) };
        GetMonitorInfoW(MonitorFromWindow(w, 2), ref info); return info.Monitor;
    }
}
'@
[void][TouchSeekInput]::SetProcessDpiAwarenessContext([IntPtr](-4))

$cases = [Collections.Generic.List[object]]::new()
$report = [ordered]@{ test = 'UI-LOCAL-TOUCH-SEEK (draft)'; layer = 'L2'; input = 'InjectTouchInput'; utc = [DateTime]::UtcNow.ToString('o')
    os = [Environment]::OSVersion.Version.ToString(); playerSha256 = (Get-FileHash -LiteralPath $exe).Hash
    runtimeSha256 = (Get-FileHash -LiteralPath (Join-Path (Split-Path -Parent $exe) 'runtime/mpv.exe')).Hash
    acceptanceSha256 = (Get-FileHash -LiteralPath (Join-Path $PSScriptRoot '../acceptance/UI-LOCAL-TOUCH-SEEK.md')).Hash
    cases = $cases }
function Test-Case([string]$id, [scriptblock]$action) {
    try { $note = & $action; $cases.Add([ordered]@{ id = $id; status = 'PASS'; observed = "$note" }); Write-Host "$id PASS $note" }
    catch { $reason = $_.Exception.GetBaseException().Message; $cases.Add([ordered]@{ id = $id; status = 'FAIL'; reason = $reason }); Write-Host "$id FAIL $reason" }
}
function Assert-True([bool]$condition, [string]$message) { if (-not $condition) { throw $message } }
function Get-Seconds { [TouchSeekInput]::Rail($window) * $duration }
function Get-Playing { [TouchSeekInput]::Text($window, 103) -eq 'Pause' }
function Get-Bars { [ordered]@{ title = [TouchSeekInput]::Plane($window, 'Title bar'); dock = [TouchSeekInput]::Plane($window, 'Playback controls') } }
function Get-Size($r) { "$($r.Right - $r.Left)x$($r.Bottom - $r.Top)" }
# Position change of a gesture, without the playback time that passed during it. Playback after the
# gesture decides: a tap that pauses stops the clock at once, and one that resumes runs it for the wait.
function Measure-Jump([scriptblock]$gesture) {
    $playing = Get-Playing; $before = Get-Seconds; $watch = [Diagnostics.Stopwatch]::StartNew()
    & $gesture; Start-Sleep -Milliseconds 900
    $after = Get-Seconds; $playingAfter = Get-Playing
    [pscustomobject]@{ Jump = $after - $before - $(if ($playingAfter) { $watch.Elapsed.TotalSeconds } else { 0 }); After = $after
        PlayingBefore = $playing; PlayingAfter = $playingAfter }
}
function Wait-Hidden { Start-Sleep -Seconds 4; $b = Get-Bars; Assert-True (-not $b.title -and -not $b.dock) 'Controls did not hide.' }

$process = Start-Process -FilePath $exe -ArgumentList "`"$media`"" -WorkingDirectory (Split-Path -Parent $exe) -PassThru
$window = [IntPtr]::Zero
try {
    $watch = [Diagnostics.Stopwatch]::StartNew()
    while ($watch.ElapsedMilliseconds -lt 10000 -and $window -eq [IntPtr]::Zero) { $process.Refresh(); $window = $process.MainWindowHandle; Start-Sleep -Milliseconds 50 }
    if ($window -eq [IntPtr]::Zero) { throw 'The player window did not appear.' }
    Start-Sleep -Milliseconds 3500
    [void][TouchSeekInput]::SetForegroundWindow($window)
    [TouchSeekInput]::Tap([TouchSeekInput]::Client($window, 0.5, 0.45)) # Enter the touch layout.
    Start-Sleep -Milliseconds 900

    Test-Case 'TS-01' {
        $notes = foreach ($fx in 0.5, 0.85) {
            Wait-Hidden; $playing = Get-Playing
            [TouchSeekInput]::Tap([TouchSeekInput]::Client($window, $fx, 0.45)); Start-Sleep -Milliseconds 900
            $b = Get-Bars
            Assert-True ($b.title -and $b.dock) "Tap at x=$fx showed title=$($b.title) dock=$($b.dock)."
            Assert-True ((Get-Playing) -eq $playing) "Tap at x=$fx changed playback."
            "x=$fx title+dock shown, playback unchanged"
        }
        $notes -join '; '
    }
    Test-Case 'TS-02' {
        $width = [TouchSeekInput]::ClientWidth($window); $caption = $null
        foreach ($y in (1..40 | ForEach-Object { $_ * 4 })) {
            foreach ($xi in 2..40) {
                $p = [TouchSeekInput]::ClientPx($window, [int]($width * $xi / 100), $y)
                if ([TouchSeekInput]::HitTest($window, $p) -eq 2) { $caption = $p; break }
            }
            if ($caption) { break }
        }
        Assert-True ($null -ne $caption) 'No title point hit-tests as caption.'
        $before = New-Object TouchSeekInput+Rc; [void][TouchSeekInput]::GetWindowRect($window, [ref]$before)
        [TouchSeekInput]::Drag($caption, 160, 90); Start-Sleep -Milliseconds 500
        $after = New-Object TouchSeekInput+Rc; [void][TouchSeekInput]::GetWindowRect($window, [ref]$after)
        $dx = $after.Left - $before.Left; $dy = $after.Top - $before.Top
        Assert-True ([Math]::Abs($dx - 160) -le 2 -and [Math]::Abs($dy - 90) -le 2) "Window moved by $dx,$dy."
        Assert-True ((Get-Size $before) -eq (Get-Size $after)) "Size changed $(Get-Size $before) -> $(Get-Size $after)."
        "moved $dx,$dy, size $(Get-Size $after)"
    }
    Start-Sleep -Milliseconds 900
    $streaks = @(
        @{ id = 'TS-03'; fx = 0.85; taps = 2; expect = 5 }, @{ id = 'TS-04'; fx = 0.85; taps = 3; expect = 10 },
        @{ id = 'TS-03'; fx = 0.15; taps = 2; expect = -5 }, @{ id = 'TS-04'; fx = 0.15; taps = 4; expect = -15 })
    foreach ($s in $streaks) {
        Test-Case $s.id {
            $m = Measure-Jump { [TouchSeekInput]::Taps([TouchSeekInput]::Client($window, $s.fx, 0.5), $s.taps) }
            $clamped = $s.expect -lt 0 -and $m.After -le 0.2
            Assert-True ($clamped -or [Math]::Abs($m.Jump - $s.expect) -le 0.6) ('{0} taps at x={1}: jump {2:N2} s, expected {3}.' -f $s.taps, $s.fx, $m.Jump, $s.expect)
            Assert-True ($m.PlayingBefore -eq $m.PlayingAfter) 'Playback state changed.'
            '{0} taps x={1}: jump {2:N2} s{3}' -f $s.taps, $s.fx, $m.Jump, $(if ($clamped) { ' (stopped at start)' } else { '' })
        }
        Start-Sleep -Milliseconds 700
    }
    Test-Case 'TS-05' {
        $r0 = New-Object TouchSeekInput+Rc; [void][TouchSeekInput]::GetWindowRect($window, [ref]$r0); $playing = Get-Playing
        $centre = [TouchSeekInput]::Client($window, 0.5, 0.5)
        [TouchSeekInput]::Taps($centre, 2); Start-Sleep -Milliseconds 900
        $r1 = New-Object TouchSeekInput+Rc; [void][TouchSeekInput]::GetWindowRect($window, [ref]$r1)
        $monitor = [TouchSeekInput]::MonitorRect($window)
        Assert-True ((Get-Size $r1) -eq (Get-Size $monitor)) "Fullscreen size $(Get-Size $r1), monitor $(Get-Size $monitor)."
        [TouchSeekInput]::Taps([TouchSeekInput]::Client($window, 0.5, 0.5), 2); Start-Sleep -Milliseconds 900
        $r2 = New-Object TouchSeekInput+Rc; [void][TouchSeekInput]::GetWindowRect($window, [ref]$r2)
        Assert-True ((Get-Size $r2) -eq (Get-Size $r0) -and $r2.Left -eq $r0.Left -and $r2.Top -eq $r0.Top) "Restored $(Get-Size $r2), was $(Get-Size $r0)."
        Assert-True ((Get-Playing) -eq $playing) 'Playback state changed.'
        "$(Get-Size $r0) -> $(Get-Size $r1) -> $(Get-Size $r2), playback unchanged"
    }
    Test-Case 'TS-06' {
        $p = [TouchSeekInput]::Client($window, 0.85, 0.5)
        [TouchSeekInput]::Taps($p, 2); Start-Sleep -Milliseconds 1500
        $m = Measure-Jump { [TouchSeekInput]::Tap($p) }
        Assert-True ($m.PlayingBefore -ne $m.PlayingAfter) 'A single tap after the streak did not toggle playback.'
        Assert-True ([Math]::Abs($m.Jump) -lt 1.0) ('Position jumped {0:N2} s.' -f $m.Jump)
        'toggled once, jump {0:N2} s' -f $m.Jump
    }
    Test-Case 'TS-07' {
        Wait-Hidden
        $m = Measure-Jump { [TouchSeekInput]::Taps([TouchSeekInput]::Client($window, 0.85, 0.5), 2) }
        Assert-True ([Math]::Abs($m.Jump - 5) -le 0.6) ('Jump {0:N2} s, expected 5.' -f $m.Jump)
        Assert-True ($m.PlayingBefore -eq $m.PlayingAfter) 'Playback state changed.'
        'jump {0:N2} s, playback unchanged' -f $m.Jump
    }
    $cases.Add([ordered]@{ id = 'TS-08'; status = 'NOT_TESTED'; reason = 'Needs a camera or live source.' })
} finally {
    if (-not $process.HasExited) { [void]$process.CloseMainWindow(); if (-not $process.WaitForExit(8000)) { $process.Kill() } }
    Write-Phase0Json (Join-Path $run 'report.json') $report
    Write-Host "Report: $(Join-Path $run 'report.json')"
}
if (@($cases | Where-Object { $_.status -eq 'FAIL' }).Count) { exit 1 }
