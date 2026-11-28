using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Text;

// Inspect the real Windows popup belonging to the launched player. Never target another process.
public static class FolderNavigationMenu
{
    [StructLayout(LayoutKind.Sequential)] private struct Point { public int X, Y; }
    [StructLayout(LayoutKind.Sequential)] private struct Rect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] private struct MouseInput
    {
        public int X, Y;
        public uint Data, Flags, Time;
        public IntPtr ExtraInfo;
    }
    [StructLayout(LayoutKind.Sequential)] private struct KeyInput
    {
        public ushort Key, Scan;
        public uint Flags, Time;
        public IntPtr ExtraInfo;
    }
    [StructLayout(LayoutKind.Explicit)] private struct Payload
    {
        [FieldOffset(0)] public MouseInput Mouse;
        [FieldOffset(0)] public KeyInput Key;
    }
    [StructLayout(LayoutKind.Sequential)] private struct Input { public uint Type; public Payload Data; }
    private delegate bool EnumProc(IntPtr w, IntPtr data);
    [DllImport("user32.dll")] private static extern bool EnumWindows(EnumProc callback, IntPtr data);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr w, out int pid);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int GetClassName(IntPtr w, StringBuilder name, int size);
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32.dll")] private static extern bool IsWindowEnabled(IntPtr w);
    [DllImport("user32.dll")] private static extern bool IsIconic(IntPtr w);
    [DllImport("user32.dll")] private static extern bool SetWindowPos(IntPtr w,IntPtr after,int x,int y,int width,int height,uint flags);
    [DllImport("user32.dll")] private static extern short GetAsyncKeyState(int key);
    [DllImport("user32.dll")] private static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] private static extern IntPtr GetAncestor(IntPtr w, uint flag);
    [DllImport("user32.dll")] private static extern bool PostMessage(IntPtr w, uint msg, IntPtr wp, IntPtr lp);
    [DllImport("user32.dll")] private static extern IntPtr SendMessageTimeout(IntPtr w, uint msg, IntPtr wp, IntPtr lp, uint flags, uint timeout, out IntPtr result);
    [DllImport("user32.dll")] private static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32.dll")] private static extern uint GetMenuItemID(IntPtr menu, int pos);
    [DllImport("user32.dll")] private static extern uint GetMenuState(IntPtr menu, uint pos, uint flags);
    [DllImport("user32.dll")] private static extern IntPtr GetSubMenu(IntPtr menu, int pos);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int GetMenuString(IntPtr menu, uint pos, StringBuilder text, int n, uint flags);
    [DllImport("user32.dll")] private static extern bool GetMenuItemRect(IntPtr w, IntPtr menu, uint pos, out Rect rect);
    [DllImport("user32.dll")] private static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] private static extern IntPtr WindowFromPoint(Point p);
    [DllImport("user32.dll", SetLastError = true)] private static extern uint SendInput(uint n, Input[] inputs, int size);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern IntPtr FindWindowEx(IntPtr parent, IntPtr after, string cls, string name);
    [DllImport("user32.dll")] private static extern bool GetWindowRect(IntPtr w, out Rect r);
    [DllImport("user32.dll")] private static extern uint GetDpiForWindow(IntPtr w);

    public class Row { public string Text; public bool Enabled, Checked; }
    private class Item { public IntPtr Window, Menu; public int Index; public string Text; }
    private static bool Owned(IntPtr w, int pid, string cls)
    {
        int actual;
        var name = new StringBuilder(100);
        return w != IntPtr.Zero && GetWindowThreadProcessId(w, out actual) != 0 && actual == pid &&
            GetClassName(w, name, name.Capacity) > 0 && name.ToString() == cls;
    }
    // Focus a fresh generated player by clicking its title area. Both hit tests must
    // resolve to that player's top-level HWND. Do not use this during an input assertion.
    public static bool ActivateFreshPlayer(IntPtr main,int pid)
    {
        if (!Owned(main,pid,"LightweightPlayerWindow") || !IsWindowVisible(main) ||
            !IsWindowEnabled(main) || IsIconic(main) || GetAsyncKeyState(1)<0) return false;
        if (GetForegroundWindow()==main) return true;
        Rect bounds;
        if (!GetWindowRect(main,out bounds) || bounds.Right-bounds.Left<200 || bounds.Bottom-bounds.Top<120) return false;
        var point=new Point { X=bounds.Left+(bounds.Right-bounds.Left)/3, Y=bounds.Top+(int)(18*GetDpiForWindow(main)/96) };
        const uint flags=0x13; // Keep size and position, leave activation to the real click.
        if (!SetWindowPos(main,new IntPtr(-1),0,0,0,0,flags)) return false;
        try {
            if(GetAncestor(WindowFromPoint(point),2)!=main || !SetCursorPos(point.X,point.Y) ||
               GetAncestor(WindowFromPoint(point),2)!=main || GetAsyncKeyState(1)<0) return false;
            var inputs=new Input[] {
                new Input {Data=new Payload {Mouse=new MouseInput {Flags=2}}},
                new Input {Data=new Payload {Mouse=new MouseInput {Flags=4}}}
            };
            if(SendInput(2,inputs,Marshal.SizeOf(typeof(Input)))!=2) throw new Win32Exception();
            for(int i=0;i<30 && GetForegroundWindow()!=main;i++) System.Threading.Thread.Sleep(10);
            return GetForegroundWindow()==main;
        } finally { SetWindowPos(main,new IntPtr(-2),0,0,0,0,flags); }
    }
    public static void Open(IntPtr main, int pid)
    {
        if (!Owned(main, pid, "LightweightPlayerWindow") || GetForegroundWindow() != main ||
            !PostMessage(main, 0x7b, main, new IntPtr(-1)))
            throw new InvalidOperationException("The test player's context menu could not be opened.");
    }
    public static void PageDownInDialog(IntPtr main, int pid, IntPtr dialog)
    {
        if (!Owned(main, pid, "LightweightPlayerWindow") || !Owned(dialog, pid, "#32770") ||
            GetAncestor(dialog, 3) != main || GetForegroundWindow() != dialog)
            throw new InvalidOperationException("The expected modal chooser lost foreground focus.");
        var sequence = new Input[] {
            new Input { Type = 1, Data = new Payload { Key = new KeyInput { Key = 0x22, Flags = 1 } } },
            new Input { Type = 1, Data = new Payload { Key = new KeyInput { Key = 0x22, Flags = 3 } } }
        };
        if (SendInput(2, sequence, Marshal.SizeOf(typeof(Input))) != 2) throw new Win32Exception();
    }
    private static List<Item> VisibleItems(int pid)
    {
        var items = new List<Item>();
        EnumWindows(delegate(IntPtr w, IntPtr ignored) {
            if (!Owned(w, pid, "#32768") || !IsWindowVisible(w)) return true;
            IntPtr menu;
            if (SendMessageTimeout(w, 0x1e1, IntPtr.Zero, IntPtr.Zero, 2, 250, out menu) == IntPtr.Zero ||
                menu == IntPtr.Zero) return true;
            for (int i = 0; i < GetMenuItemCount(menu); ++i)
            {
                var t = new StringBuilder(512);
                GetMenuString(menu, (uint)i, t, t.Capacity, 0x400);
                items.Add(new Item { Window = w, Menu = menu, Index = i, Text = t.ToString() });
            }
            return true;
        }, IntPtr.Zero);
        return items;
    }
    public static Row Read(int pid, int id)
    {
        foreach (var item in VisibleItems(pid))
            if (GetMenuItemID(item.Menu, item.Index) == id)
                return Describe(item);
        return null;
    }
    static Row Describe(Item item)
    {
        uint flags=GetMenuState(item.Menu, (uint)item.Index, 0x400);
        return new Row { Text=item.Text, Enabled=(flags & 3)==0, Checked=(flags & 8)!=0 };
    }
    public static Row ReadLabel(int pid, string prefix)
    {
        foreach (var item in VisibleItems(pid))
            if (item.Text.StartsWith(prefix, StringComparison.Ordinal))
                return Describe(item);
        return null;
    }
    // Read the verified player's caption only. Keep a thresholded glyph hash, never an image.
    public static string CaptionMask(IntPtr main, int pid)
    {
        if (!Owned(main, pid, "LightweightPlayerWindow")) throw new InvalidOperationException("Player identity changed.");
        var title = FindWindowEx(main, IntPtr.Zero, "LightweightPlayerChrome", "Title bar");
        Rect r;
        if (!Owned(title, pid, "LightweightPlayerChrome") || !GetWindowRect(title, out r) ||
            r.Right <= r.Left || r.Bottom <= r.Top || r.Bottom-r.Top > 500)
            throw new InvalidOperationException("The generated player's title surface was unavailable.");
        double scale = GetDpiForWindow(title) / 96.0;
        int x0 = r.Left + (int)(47 * scale), x1 = Math.Min(r.Right, r.Left + (int)(205 * scale));
        int y0 = r.Top, y1 = r.Bottom;
        var hover = new Point { X=x0+1, Y=y0+(y1-y0)/2 };
        if (GetForegroundWindow() != main || GetAncestor(WindowFromPoint(hover), 2) != main)
            throw new InvalidOperationException("The generated player's caption area is obscured.");
        SetCursorPos(hover.X, hover.Y);
        for (int i=0; i<15 && !IsWindowVisible(title); ++i) System.Threading.Thread.Sleep(40);
        if (!IsWindowVisible(title)) throw new InvalidOperationException("The generated title is not visible.");
        // The first caption pixels can belong to the player canvas outside its rounded title region.
        for (int y = y0; y < y1; y += 2)
            for (int x = x0; x < x1; x += 2)
                if (GetAncestor(WindowFromPoint(new Point{X=x,Y=y}),2) != main)
                    throw new InvalidOperationException("A different window covers part of the generated caption.");
        int count = 0;
        uint mask = 2166136261;
        using (var bitmap = new Bitmap(x1-x0, y1-y0))
        {
            using (var g = Graphics.FromImage(bitmap))
                g.CopyFromScreen(x0,y0,0,0,bitmap.Size,CopyPixelOperation.SourceCopy);
            for (int y = 0; y < bitmap.Height; ++y)
                for (int x = 0; x < bitmap.Width; ++x)
                {
                    var pixel = bitmap.GetPixel(x, y);
                    uint ink = (pixel.R > 150 && pixel.G > 150 && pixel.B > 150) ? 1u : 0u;
                    if (ink != 0) ++count;
                    mask = unchecked((mask ^ ink) * 16777619);
                }
        }
        if (count < 20) throw new InvalidOperationException("The generated title contained no readable glyphs.");
        return mask.ToString("X8");
    }
    public static bool PointAt(IntPtr main, int pid, int id, bool click)
    {
        return PointAt(main,pid,id,click,"Files in this folder");
    }
    // The generated source colors are below white. Count a glyph-only band above the dock.
    // No screenshots are stored; every sampled pixel must belong to this test's window.
    public static int SubtitleInk(IntPtr main,int pid) {
        Rect r;
        if (!Owned(main,pid,"LightweightPlayerWindow") || GetForegroundWindow()!=main || !GetWindowRect(main,out r))
            throw new InvalidOperationException("The generated player is unavailable for cue observation.");
        int width=r.Right-r.Left, height=r.Bottom-r.Top;
        int left=r.Left+width/5, top=r.Top+(int)(height*.64);
        int w=width*3/5,h=(int)(height*.19),count=0;
        if(w<10 || h<10 || w>5000 || h>2000) throw new InvalidOperationException("Unexpected cue crop.");
        using(var bmp=new System.Drawing.Bitmap(w,h)) {
            using(var g=System.Drawing.Graphics.FromImage(bmp))
                g.CopyFromScreen(left,top,0,0,bmp.Size);
            for(int y=0;y<h;y+=3) for(int x=0;x<w;x+=3) {
                if(GetAncestor(WindowFromPoint(new Point{X=left+x,Y=top+y}),2)!=main)
                    throw new InvalidOperationException("The generated cue region is obscured.");
                var c=bmp.GetPixel(x,y);
                if(c.R>=235 && c.G>=235 && c.B>=235) ++count;
            }
        }
        return count;
    }
    public static bool PointAt(IntPtr main, int pid, int id, bool click, string submenu)
    {
        if (!Owned(main, pid, "LightweightPlayerWindow") || GetForegroundWindow() != main) return false;
        foreach (var i in VisibleItems(pid))
        {
            bool match = id == -1 ? i.Text.StartsWith(submenu, StringComparison.OrdinalIgnoreCase) &&
                GetSubMenu(i.Menu, i.Index) != IntPtr.Zero : GetMenuItemID(i.Menu, i.Index) == id;
            if (!match || (GetMenuState(i.Menu, (uint)i.Index, 0x400) & 3) != 0) continue;
            Rect r;
            if (!GetMenuItemRect(IntPtr.Zero, i.Menu, (uint)i.Index, out r)) continue;
            var point = new Point { X = (r.Left + r.Right) / 2, Y = (r.Top + r.Bottom) / 2 };
            if (WindowFromPoint(point) != i.Window || !SetCursorPos(point.X, point.Y)) continue;
            if (!click) return true;
            if (GetForegroundWindow() != main || WindowFromPoint(point) != i.Window) return false;
            var pair = new Input[] { new Input { Data = new Payload { Mouse = new MouseInput { Flags = 2 } } },
                                     new Input { Data = new Payload { Mouse = new MouseInput { Flags = 4 } } } };
            if (SendInput(2, pair, Marshal.SizeOf(typeof(Input))) != 2) throw new Win32Exception();
            return true;
        }
        return false;
    }
}
