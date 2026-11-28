using System;
using System.Drawing;
using System.Runtime.InteropServices;

// Only move the pointer over the foreground player explicitly launched by this harness.
public static class DockReviewInput {
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(Point point);
    [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr window, uint flag);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out int pid);
    [DllImport("user32.dll")] static extern bool SetCursorPos(int x, int y);
    [StructLayout(LayoutKind.Sequential)] struct Mouse { public int X,Y; public uint Data,Flags,Time; public IntPtr Extra; }
    [StructLayout(LayoutKind.Sequential)] struct Input { public uint Type; public Mouse Mouse; }
    [DllImport("user32.dll")] static extern uint SendInput(uint count, Input[] inputs, int size);
    [DllImport("user32.dll")] static extern short GetAsyncKeyState(int key);
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int L,T,R,B; }
    [DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr window,uint direction);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr window,out Rect rect);
    [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr window,int attribute,out int result,int size);
    [DllImport("dwmapi.dll")] static extern int DwmFlush();
    static void CheckCrop(IntPtr main,int pid,IntPtr popup,Rectangle area) {
        int actual;
        if (GetForegroundWindow()!=main || GetWindowThreadProcessId(main,out actual)==0 || actual!=pid ||
                GetWindowThreadProcessId(popup,out actual)==0 || actual!=pid || !IsWindowVisible(popup))
            throw new InvalidOperationException("Speed menu is not foreground.");
        int count=0;
        for(IntPtr above=GetWindow(main,3);above!=IntPtr.Zero;above=GetWindow(above,3)) {
            if(++count>2048)throw new InvalidOperationException("Unstable desktop order.");
            Rect bounds;int cloaked;
            if(above==popup || !IsWindowVisible(above) || !GetWindowRect(above,out bounds) ||
                    (DwmGetWindowAttribute(above,14,out cloaked,4)==0 && cloaked!=0))continue;
            if(area.IntersectsWith(Rectangle.FromLTRB(bounds.L,bounds.T,bounds.R,bounds.B)) &&
                    (GetWindowThreadProcessId(above,out actual)==0 || actual!=pid))
                throw new InvalidOperationException("Refusing to capture a foreign window overlapping the generated player.");
        }
        for(int x=area.Left;x<area.Right;x+=6)for(int y=area.Top;y<area.Bottom;y+=6) {
            IntPtr owner=GetAncestor(WindowFromPoint(new Point(x,y)),2);
            if(owner!=main && owner!=popup)throw new InvalidOperationException("Non-player content in the speed-menu crop.");
        }
    }
    public static void SaveMenu(IntPtr main,int pid,IntPtr popup,Rectangle client,Rectangle dock,Rectangle menu,string file) {
        Rectangle area=Rectangle.Union(dock,menu);client.Inflate(-4,-4);
        if(!client.Contains(area))throw new InvalidOperationException("Menu outside generated player crop.");
        area.Inflate(12,10);area.Intersect(client);
        DwmFlush();CheckCrop(main,pid,popup,area);
        using(var bitmap=new Bitmap(area.Width,area.Height)) {
            using(var graphics=Graphics.FromImage(bitmap))graphics.CopyFromScreen(area.Location,Point.Empty,area.Size);
            CheckCrop(main,pid,popup,area);
            bitmap.Save(file,System.Drawing.Imaging.ImageFormat.Png);
        }
    }
    public static void RightClick(IntPtr main, int pid, Point point) {
        Aim(main, pid, point.X, point.Y);
        if (GetAsyncKeyState(2) < 0) throw new InvalidOperationException("Right button is already held.");
        var inputs = new[] {new Input{Mouse=new Mouse{Flags=8}}, new Input{Mouse=new Mouse{Flags=16}}};
        if (SendInput(2, inputs, Marshal.SizeOf(typeof(Input))) != 2)
            throw new InvalidOperationException("Could not issue player right click.");
    }
    public static void Aim(IntPtr main, int pid, int x, int y) {
        int actual;
        if (GetWindowThreadProcessId(main, out actual) == 0 || actual != pid ||
                GetForegroundWindow() != main || GetAncestor(WindowFromPoint(new Point(x,y)), 2) != main)
            throw new InvalidOperationException("Generated player's pointer target is not exposed.");
        if (!SetCursorPos(x, y)) throw new InvalidOperationException("Pointer positioning failed.");
    }
}
