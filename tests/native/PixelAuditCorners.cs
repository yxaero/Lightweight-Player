using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text;

// Compare actual composed panel pixels over two differently colored generated movies.
public static class PixelAuditCorners {
    [StructLayout(LayoutKind.Sequential)] private struct Bounds { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr w, out int pid);
    [DllImport("user32.dll")] private static extern IntPtr GetWindow(IntPtr w, int direction);
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32.dll")] private static extern bool GetWindowRect(IntPtr w, out Bounds r);
    [DllImport("user32.dll")] private static extern IntPtr WindowFromPoint(Point p);
    [DllImport("dwmapi.dll")] private static extern int DwmGetWindowAttribute(IntPtr w, int attribute, out int value, int size);
    [DllImport("dwmapi.dll")] private static extern int DwmFlush();
    [DllImport("dwmapi.dll")] private static extern int DwmSetWindowAttribute(IntPtr w,int attribute,ref int value,int size);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] private static extern int GetClassName(IntPtr w,StringBuilder name,int size);
    static bool Owned(IntPtr w, int pid) {
        int owner; return w != IntPtr.Zero && GetWindowThreadProcessId(w, out owner) != 0 && owner == pid;
    }
    public static int TestPopupPreference(IntPtr menu, int pid, int preference, out int previous) {
        StringBuilder name=new StringBuilder(24);
        if (!Owned(menu,pid) || GetClassName(menu,name,name.Capacity) == 0 || name.ToString() != "#32768" || !IsWindowVisible(menu))
            throw new InvalidOperationException("Refusing to change a window outside the visible test popup.");
        int read=DwmGetWindowAttribute(menu,33,out previous,sizeof(int));
        if (read < 0) previous=0;
        int changed=DwmSetWindowAttribute(menu,33,ref preference,sizeof(int));
        DwmFlush();
        return changed;
    }
    public static int CurrentPopupPreference(IntPtr menu, int pid) {
        StringBuilder name=new StringBuilder(24);
        if (!Owned(menu,pid) || GetClassName(menu,name,name.Capacity) == 0 || name.ToString() != "#32768")
            throw new InvalidOperationException("Missing player's popup.");
        int preference;
        return DwmGetWindowAttribute(menu,33,out preference,sizeof(int)) >= 0 ? preference : -1;
    }
    static void Guard(IntPtr player, int pid, Rectangle region) {
        if (!Owned(player, pid) || !IsWindowVisible(player)) throw new InvalidOperationException("Missing test player.");
        for (IntPtr w = GetWindow(player, 3); w != IntPtr.Zero; w = GetWindow(w, 3)) {
            int cloaked;
            Bounds r;
            if (Owned(w, pid) || !IsWindowVisible(w) || !GetWindowRect(w, out r)
                || (DwmGetWindowAttribute(w, 14, out cloaked, 4) == 0 && cloaked != 0)) continue;
            if (Rectangle.FromLTRB(r.Left, r.Top, r.Right, r.Bottom).IntersectsWith(region))
                throw new InvalidOperationException("A foreign window obscures the generated player.");
        }
        for (int j = 0; j < 3; ++j) for (int i = 0; i < 3; ++i) {
            Point point = new Point(region.Left + i * (region.Width - 1) / 2, region.Top + j * (region.Height - 1) / 2);
            if (!Owned(WindowFromPoint(point), pid)) throw new InvalidOperationException("Sample area is obscured.");
        }
    }
    public static Bitmap Capture(IntPtr player, int pid, Rectangle region) {
        DwmFlush(); Guard(player, pid, region);
        Bitmap b = new Bitmap(region.Width, region.Height, PixelFormat.Format24bppRgb);
        try {
            using (Graphics g = Graphics.FromImage(b)) g.CopyFromScreen(region.Location, Point.Empty, region.Size);
            Guard(player, pid, region); return b;
        } catch { b.Dispose(); throw; }
    }
    public class Edge {
        public string Corner;
        public int Background, Mixed, Solid, FirstTouchedX, FirstTouchedY;
    }
    public static Edge[] Compare(string first, string second, int side, string path) {
        using (Bitmap a = new Bitmap(first))
        using (Bitmap b = new Bitmap(second))
        using (Bitmap strip = new Bitmap(side * 4, side)) {
            if (Math.Min(Math.Min(a.Width, a.Height), Math.Min(b.Width, b.Height)) < side * 2)
                throw new InvalidOperationException("Panel is too small for independent corner patches.");
            Edge[] result = new Edge[4];
            for (int c = 0; c < 4; ++c) {
                Edge edge = new Edge { Corner = new[] {"TL","TR","BL","BR"}[c], FirstTouchedX = side, FirstTouchedY = side };
                int left = c % 2 == 0 ? 0 : a.Width-1, top = c < 2 ? 0 : a.Height-1;
                int secondLeft = c % 2 == 0 ? 0 : b.Width-1, secondTop = c < 2 ? 0 : b.Height-1;
                Color ra = a.GetPixel(left, top), rb = b.GetPixel(secondLeft, secondTop);
                int dr = ra.R-rb.R, dg = ra.G-rb.G, db = ra.B-rb.B, span = dr*dr + dg*dg + db*db;
                if (span < 5000) throw new InvalidOperationException("Generated source colors were insufficiently separated.");
                for (int y = 0; y < side; ++y) for (int x = 0; x < side; ++x) {
                    int sx = left == 0 ? x : left-x, sy = top == 0 ? y : top-y;
                    Color ca = a.GetPixel(sx, sy), cb = b.GetPixel(secondLeft == 0 ? x : secondLeft-x, secondTop == 0 ? y : secondTop-y);
                    double alpha = 1.0 - ((ca.R-cb.R)*dr + (ca.G-cb.G)*dg + (ca.B-cb.B)*db) / (double)span;
                    if (alpha < .12) ++edge.Background;
                    else if (alpha < .88) ++edge.Mixed;
                    else ++edge.Solid;
                    if (alpha >= .5 && x == 0) edge.FirstTouchedY = Math.Min(edge.FirstTouchedY, y);
                    if (alpha >= .5 && y == 0) edge.FirstTouchedX = Math.Min(edge.FirstTouchedX, x);
                    strip.SetPixel(c*side+x, y, ca);
                }
                result[c] = edge;
            }
            strip.Save(path, ImageFormat.Png);
            return result;
        }
    }
}
