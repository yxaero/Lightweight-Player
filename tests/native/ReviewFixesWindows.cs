using System;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Text;

// Read-only observations for LOCAL-REVIEW-FIXES-1128 on a player launched by this harness.
public static class ReviewFixesWindows {
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int L,T,R,B; }
    delegate bool EnumProc(IntPtr w, IntPtr p);
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc f, IntPtr p);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr w, out int pid);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr w, StringBuilder s, int n);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32.dll")] static extern IntPtr SendMessageTimeout(IntPtr w, uint m, IntPtr wp, IntPtr lp, uint f, uint t, out IntPtr r);
    [DllImport("user32.dll")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32.dll")] static extern uint GetMenuState(IntPtr menu, uint item, uint flags);
    [DllImport("user32.dll")] static extern bool GetMenuItemRect(IntPtr w, IntPtr menu, uint item, out Rect r);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr w, out Rect r);
    [DllImport("user32.dll")] static extern IntPtr MonitorFromWindow(IntPtr w, uint flags);
    [StructLayout(LayoutKind.Sequential)] struct MonitorInfo { public int Size; public Rect Monitor, Work; public uint Flags; }
    [DllImport("user32.dll")] static extern bool GetMonitorInfo(IntPtr m, ref MonitorInfo i);
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("dwmapi.dll")] static extern int DwmFlush();

    public static bool Foreground(IntPtr main) { return GetForegroundWindow() == main; }

    public static bool Fullscreen(IntPtr main) {
        Rect w; var info = new MonitorInfo(); info.Size = Marshal.SizeOf(info);
        if (!GetWindowRect(main, out w) || !GetMonitorInfo(MonitorFromWindow(main, 2), ref info)) return false;
        return w.L <= info.Monitor.L && w.T <= info.Monitor.T && w.R >= info.Monitor.R && w.B >= info.Monitor.B;
    }

    // The visible popup menu window (#32768) of this process.
    public static IntPtr MenuWindow(int pid) {
        IntPtr found = IntPtr.Zero;
        EnumWindows((w, p) => {
            int owner; GetWindowThreadProcessId(w, out owner);
            var name = new StringBuilder(64); GetClassName(w, name, 64);
            if (owner == pid && name.ToString() == "#32768" && IsWindowVisible(w)) { found = w; return false; }
            return true;
        }, IntPtr.Zero);
        return found;
    }
    static IntPtr Menu(IntPtr window) {
        IntPtr menu;
        if (window == IntPtr.Zero || SendMessageTimeout(window, 0x01E1, IntPtr.Zero, IntPtr.Zero, 2, 1000, out menu) == IntPtr.Zero)
            return IntPtr.Zero;
        return menu;
    }
    // Index of the highlighted row, and whether it is unavailable. -1 when none is highlighted.
    public static int Highlighted(int pid, out bool grayed) {
        grayed = false;
        var menu = Menu(MenuWindow(pid));
        int count = menu == IntPtr.Zero ? 0 : GetMenuItemCount(menu);
        for (int i = 0; i < count; i++) {
            uint state = GetMenuState(menu, (uint)i, 0x400);
            if ((state & 0x80) != 0) { grayed = (state & 0x3) != 0; return i; }
        }
        return -1;
    }
    public static int GrayedCount(int pid) {
        var menu = Menu(MenuWindow(pid));
        int count = menu == IntPtr.Zero ? 0 : GetMenuItemCount(menu), grayed = 0;
        for (int i = 0; i < count; i++)
            if ((GetMenuState(menu, (uint)i, 0x400) & 0x3) != 0 && (GetMenuState(menu, (uint)i, 0x400) & 0x800) == 0) grayed++;
        return grayed;
    }
    // Pixels of one menu row, for comparing the same row highlighted and not highlighted.
    public static int[] RowPixels(int pid, IntPtr main, int index) {
        var window = MenuWindow(pid);
        var menu = Menu(window);
        Rect r;
        if (menu == IntPtr.Zero || !GetMenuItemRect(main, menu, (uint)index, out r) || r.R <= r.L || r.B <= r.T)
            throw new InvalidOperationException("No menu row rectangle.");
        DwmFlush();
        using (var bitmap = new Bitmap(r.R - r.L, r.B - r.T)) {
            using (var g = Graphics.FromImage(bitmap)) g.CopyFromScreen(r.L, r.T, 0, 0, bitmap.Size);
            var pixels = new int[bitmap.Width * bitmap.Height];
            for (int y = 0; y < bitmap.Height; y++)
                for (int x = 0; x < bitmap.Width; x++) pixels[y * bitmap.Width + x] = bitmap.GetPixel(x, y).ToArgb();
            return pixels;
        }
    }
    public static int Differences(int[] a, int[] b) {
        if (a.Length != b.Length) return int.MaxValue;
        int n = 0;
        for (int i = 0; i < a.Length; i++) if (a[i] != b[i]) n++;
        return n;
    }
}
