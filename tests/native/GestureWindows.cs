using System;
using System.ComponentModel;
using System.Drawing;
using System.Runtime.InteropServices;

// Touch paths, volume readback and taskbar-button routing for UI-LOCAL-GESTURES-TASKBAR. Every call
// checks that the target is the player launched by the harness.
public static class GestureWindows {
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] struct Pointer {
        public uint Type, Id, Frame, Flags; public IntPtr Source, Hwnd; public Point Pixel, Himetric, PixelRaw, HimetricRaw;
        public uint Time, History; public int InputData; public uint KeyStates; public ulong PerformanceCount; public int Change;
    }
    [StructLayout(LayoutKind.Sequential)] struct Contact {
        public Pointer Pointer; public uint TouchFlags, Mask; public Rect Area, Raw; public uint Orientation, Pressure;
    }
    [DllImport("user32.dll", SetLastError = true)] static extern bool InitializeTouchInjection(uint max, uint feedback);
    [DllImport("user32.dll", SetLastError = true)] static extern bool InjectTouchInput(uint n, Contact[] data);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr w, out int pid);
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr w, out Rect r);
    [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr w, ref Point p);
    [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(Point p);
    [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr w, uint flags);
    [DllImport("user32.dll")] static extern IntPtr GetDlgItem(IntPtr w, int id);
    [DllImport("user32.dll")] static extern IntPtr FindWindowEx(IntPtr parent, IntPtr after, string cls, string name);
    [DllImport("user32.dll")] static extern IntPtr SendMessageTimeout(IntPtr w, uint m, IntPtr wp, IntPtr lp, uint f, uint t, out IntPtr r);
    [DllImport("user32.dll")] static extern bool PostMessage(IntPtr w, uint m, IntPtr wp, IntPtr lp);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr parent, EnumProc f, IntPtr p);
    [DllImport("user32.dll")] static extern int GetDlgCtrlID(IntPtr w);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr w, System.Text.StringBuilder s, int n);
    delegate bool EnumProc(IntPtr w, IntPtr p);

    static bool ready, held;
    static Point at;

    static void Check(IntPtr main, int pid) {
        int actual;
        if (main == IntPtr.Zero || GetWindowThreadProcessId(main, out actual) == 0 || actual != pid)
            throw new InvalidOperationException("The gesture target is not the harness player.");
    }
    // A point in the player's client area, as fractions of its width and height, in screen pixels.
    public static Point ClientPoint(IntPtr main, int pid, double fx, double fy) {
        Check(main, pid);
        Rect r; GetClientRect(main, out r);
        var p = new Point((int)Math.Round(r.Right * fx), (int)Math.Round(r.Bottom * fy));
        ClientToScreen(main, ref p);
        return p;
    }
    static void Inject(uint flags, Point p) {
        var c = new Contact { Pointer = new Pointer { Type = 2, Id = 0, Flags = flags, Pixel = p }, Mask = 7,
            Area = new Rect { Left = p.X - 2, Right = p.X + 2, Top = p.Y - 2, Bottom = p.Y + 2 }, Orientation = 90, Pressure = 512 };
        for (int i = 0; i < 12; i++) {
            if (InjectTouchInput(1, new[] { c })) return;
            int error = Marshal.GetLastWin32Error();
            if (error != 21) throw new Win32Exception(error, "Synthetic touch failed, flags " + flags + ", error " + error);
            System.Threading.Thread.Sleep(2);
        }
        throw new InvalidOperationException("Windows touch injection remained busy.");
    }
    public static void Down(IntPtr main, int pid, Point p) {
        Check(main, pid);
        if (held) throw new InvalidOperationException("A generated contact is already active.");
        if (GetForegroundWindow() != main || GetAncestor(WindowFromPoint(p), 2) != main)
            throw new InvalidOperationException("The player is not exposed at the touch point.");
        if (!ready) {
            if (!InitializeTouchInjection(1, 3)) throw new Win32Exception(Marshal.GetLastWin32Error());
            ready = true;
        }
        Inject(0x10006u, p); held = true; at = p;
    }
    public static void Move(IntPtr main, int pid, Point p) {
        Check(main, pid);
        if (!held) throw new InvalidOperationException("The generated contact is missing.");
        Inject(0x20006u, p); at = p;
    }
    public static void Up(IntPtr main, int pid) {
        if (!held) return;
        Check(main, pid);
        held = false;
        Inject(0x40000u, at);
    }
    // Cleanup after a failed case: lift any generated contact without throwing.
    public static void Release() {
        if (!held) return;
        held = false;
        try { Inject(0x40000u, at); } catch (Exception) { }
    }
    // The dock's volume trackbar (control 108) feeds accessibility with the applied level.
    public static int Volume(IntPtr main, int pid) {
        Check(main, pid);
        IntPtr bar = IntPtr.Zero;
        EnumChildWindows(main, (w, unused) => {
            var name = new System.Text.StringBuilder(64); GetClassName(w, name, 64);
            if (GetDlgCtrlID(w) == 108 && name.ToString() == "msctls_trackbar32") { bar = w; return false; }
            return true;
        }, IntPtr.Zero);
        if (bar == IntPtr.Zero) throw new InvalidOperationException("No volume slider.");
        IntPtr result;
        if (SendMessageTimeout(bar, 0x400, IntPtr.Zero, IntPtr.Zero, 2, 1000, out result) == IntPtr.Zero)
            throw new InvalidOperationException("Volume slider did not answer.");
        return (int)result;
    }
    // Explorer reports a thumbnail-button click as WM_COMMAND with THBN_CLICKED in the high word.
    public static void ThumbClick(IntPtr main, int pid, int command) {
        Check(main, pid);
        if (!PostMessage(main, 0x0111, (IntPtr)((0x1800 << 16) | (command & 0xffff)), IntPtr.Zero))
            throw new Win32Exception();
    }
}
