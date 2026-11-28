using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

// Measurements use physical pixels from the identified ordinary player window.
public static class AspectReviewWindows
{
    [StructLayout(LayoutKind.Sequential)] public struct Rect {
        public int Left, Top, Right, Bottom;
        public int Width { get { return Right-Left; } }
        public int Height { get { return Bottom-Top; } }
    }
    [StructLayout(LayoutKind.Sequential)] struct Point { public int X, Y; }
    [StructLayout(LayoutKind.Sequential)] struct MonitorInfo { public int Size; public Rect Monitor, Work; public uint Flags; }
    [StructLayout(LayoutKind.Sequential)] struct Mouse { public int X,Y; public uint Data,Flags,Time; public IntPtr Extra; }
    [StructLayout(LayoutKind.Sequential)] struct Input { public uint Type; public Mouse Mouse; }
    [StructLayout(LayoutKind.Sequential)] struct Key { public ushort Code, Scan; public uint Flags,Time; public IntPtr Extra; }
    [StructLayout(LayoutKind.Explicit)] struct Data { [FieldOffset(0)] public Mouse Mouse; [FieldOffset(0)] public Key Key; }
    [StructLayout(LayoutKind.Sequential)] struct KeyInput { public uint Type; public Data Data; }
    public sealed class Geometry { public Rect Window, Client, Work, Monitor; public uint Dpi; public bool Maximized; }
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr w,out int pid);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr w,StringBuilder s,int n);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr w,out Rect r);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr w,out Rect r);
    [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr w,ref Point p);
    [DllImport("user32.dll")] static extern uint GetDpiForWindow(IntPtr w);
    [DllImport("user32.dll")] static extern bool IsZoomed(IntPtr w);
    [DllImport("user32.dll")] static extern bool IsWindowArranged(IntPtr w);
    [DllImport("user32.dll")] static extern IntPtr MonitorFromWindow(IntPtr w,uint flags);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern bool GetMonitorInfo(IntPtr monitor,ref MonitorInfo info);
    [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(Point p);
    [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr w,uint flags);
    [DllImport("user32.dll")] static extern bool SetCursorPos(int x,int y);
    [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr w,IntPtr z,int x,int y,int cx,int cy,uint flags);
    [DllImport("user32.dll")] static extern bool PostMessage(IntPtr w,uint msg,IntPtr a,IntPtr b);
    [DllImport("user32.dll")] static extern IntPtr SendMessageTimeout(IntPtr w,uint msg,IntPtr a,IntPtr b,uint flags,uint timeout,out IntPtr answer);
    [DllImport("user32.dll")] static extern short GetAsyncKeyState(int key);
    [DllImport("user32.dll",SetLastError=true)] static extern uint SendInput(uint n,Input[] input,int size);
    [DllImport("user32.dll",EntryPoint="SendInput",SetLastError=true)] static extern uint SendKeys(uint n,KeyInput[] input,int size);
    [DllImport("user32.dll")] static extern IntPtr GetDC(IntPtr w);
    [DllImport("user32.dll")] static extern int ReleaseDC(IntPtr w,IntPtr dc);
    [DllImport("gdi32.dll")] static extern uint GetPixel(IntPtr dc,int x,int y);

    static void Owned(IntPtr w,int pid,bool foreground) {
        int id; var cls=new StringBuilder(96);
        if(GetWindowThreadProcessId(w,out id)==0 || id!=pid || GetClassName(w,cls,cls.Capacity)==0 ||
           cls.ToString()!="LightweightPlayerWindow" || (foreground && GetForegroundWindow()!=w))
            throw new InvalidOperationException("The original player window is unavailable.");
    }
    public static Geometry Read(IntPtr w,int pid) {
        Owned(w,pid,false);
        Rect r,c; var p=new Point(); var monitor=new MonitorInfo{Size=Marshal.SizeOf(typeof(MonitorInfo))};
        if(!GetWindowRect(w,out r) || !GetClientRect(w,out c) || !ClientToScreen(w,ref p) ||
           !GetMonitorInfo(MonitorFromWindow(w,2),ref monitor)) throw new Win32Exception();
        c.Right+=p.X; c.Bottom+=p.Y; c.Left+=p.X; c.Top+=p.Y;
        return new Geometry{Window=r,Client=c,Work=monitor.Work,Monitor=monitor.Monitor,Dpi=GetDpiForWindow(w),Maximized=IsZoomed(w)};
    }
    public static void MoveToWorkEdge(IntPtr w,int pid) {
        Owned(w,pid,true); var g=Read(w,pid);
        if(!SetWindowPos(w,IntPtr.Zero,g.Work.Right-g.Window.Width-5,g.Work.Bottom-g.Window.Height-5,0,0,0x15))
            throw new Win32Exception();
    }
    public static void SystemCommand(IntPtr w,int pid,bool maximize) {
        Owned(w,pid,true);
        if(!PostMessage(w,0x112,(IntPtr)(maximize?0xf030:0xf120),IntPtr.Zero)) throw new Win32Exception();
    }
    public static bool IsSnapped(IntPtr w,int pid) { Owned(w,pid,false); return IsWindowArranged(w); }
    public static void SnapChord(IntPtr w,int pid,bool left) {
        Owned(w,pid,true);
        foreach(int k in new int[]{16,17,18,91,92,37,39})
            if(GetAsyncKeyState(k)<0) throw new InvalidOperationException("A physical key is held.");
        ushort arrow=(ushort)(left?37:39);
        var sequence=new KeyInput[4];
        for(int i=0;i<4;i++){
            sequence[i].Type=1;
            sequence[i].Data.Key=new Key{Code=i==0||i==3?(ushort)91:arrow,Flags=i>=2?3u:1u};
        }
        if(SendKeys(4,sequence,Marshal.SizeOf(typeof(KeyInput)))!=4) throw new Win32Exception();
    }
    static void AtOwned(IntPtr w,Point p) {
        if(GetAncestor(WindowFromPoint(p),2)!=w) throw new InvalidOperationException("Another surface covers a test point.");
    }
    static void MouseButton(uint flags) {
        if(SendInput(1,new[]{new Input{Mouse=new Mouse{Flags=flags}}},Marshal.SizeOf(typeof(Input)))!=1)
            throw new Win32Exception();
    }
    public static void Drag(IntPtr w,int pid,int hit,int delta) {
        Owned(w,pid,true); var r=Read(w,pid).Window;
        int dx=hit==10||hit==13||hit==16?-1:hit==11||hit==14||hit==17?1:0;
        int dy=hit==12||hit==13||hit==14?-1:hit==15||hit==16||hit==17?1:0;
        if((dx==0&&dy==0) || Math.Abs(delta)>140) throw new ArgumentOutOfRangeException();
        var p=new Point{X=dx<0?r.Left+2:dx>0?r.Right-3:r.Left+r.Width/2,Y=dy<0?r.Top+2:dy>0?r.Bottom-3:r.Top+r.Height/2};
        IntPtr actual;
        if(SendMessageTimeout(w,0x84,IntPtr.Zero,(IntPtr)((p.X&0xffff)|((p.Y&0xffff)<<16)),2,1000,out actual)==IntPtr.Zero || actual.ToInt32()!=hit)
            throw new InvalidOperationException("The requested border is unavailable for resizing.");
        AtOwned(w,p);
        if(GetAsyncKeyState(1)<0 || !SetCursorPos(p.X,p.Y)) throw new InvalidOperationException("Pointer is busy.");
        Thread.Sleep(45); Owned(w,pid,true); AtOwned(w,p);
        MouseButton(2);
        try {
            Thread.Sleep(55);
            for(int i=1;i<=6;i++) {
                Owned(w,pid,true);
                if(!SetCursorPos(p.X+dx*delta*i/6,p.Y+dy*delta*i/6)) throw new Win32Exception();
                Thread.Sleep(25);
            }
        } finally { MouseButton(4); }
    }
    public static int[] Colors(IntPtr w,int pid) {
        Owned(w,pid,true); var c=Read(w,pid).Client;
        int[] xs={2,c.Width-3,c.Width/2,c.Width/2,2,c.Width-3,2,c.Width-3,c.Width/2};
        int[] ys={c.Height/2,c.Height/2,2,c.Height-3,2,2,c.Height-3,c.Height-3,c.Height/2};
        // Rounded DWM corners are outside the rectangular picture on Windows 11.
        for(int i=4;i<8;i++){
            xs[i]=xs[i]<c.Width/2?c.Width/20:c.Width-1-c.Width/20;
            ys[i]=ys[i]<c.Height/2?c.Height/20:c.Height-1-c.Height/20;
        }
        return Sample(w,c,xs,ys);
    }
    public static int[] Perimeter(IntPtr w,int pid,int inset) {
        Owned(w,pid,true); var c=Read(w,pid).Client;
        if(inset<0||inset>2) throw new ArgumentOutOfRangeException("inset");
        int[] xs={inset,c.Width-1-inset,c.Width/2,c.Width/2};
        int[] ys={c.Height/2,c.Height/2,inset,c.Height-1-inset};
        return Sample(w,c,xs,ys);
    }
    static int[] Sample(IntPtr w,Rect c,int[] xs,int[] ys) {
        var rgb=new int[xs.Length]; var dc=GetDC(IntPtr.Zero);
        if(dc==IntPtr.Zero) throw new Win32Exception();
        try {
            for(int i=0;i<xs.Length;i++){
                var p=new Point{X=c.Left+xs[i],Y=c.Top+ys[i]}; AtOwned(w,p);
                uint v=GetPixel(dc,p.X,p.Y); if(v==0xffffffff) throw new Win32Exception();
                rgb[i]=(int)(((v&255)<<16)|(v&0xff00)|((v>>16)&255));
            }
        } finally { ReleaseDC(IntPtr.Zero,dc); }
        return rgb;
    }
}
