using System;
using System.ComponentModel;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

// Observe only the identified test player's windows. Retain colors, geometry and clocks, never screen images.
public static class SeekPreviewWindows
{
    [StructLayout(LayoutKind.Sequential)] struct Point { public int X, Y; }
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] struct Mouse
    { public int X, Y; public uint Data, Flags, Time; public IntPtr Extra; }
    [StructLayout(LayoutKind.Sequential)] struct Input { public uint Type; public Mouse Mouse; }
    [StructLayout(LayoutKind.Sequential)] struct Pointer {
        public uint Type, Id, Frame, Flags; public IntPtr Device, Target;
        public Point Screen, Himetric, Raw, RawHimetric;
        public uint Time, Count; public int Data; public uint Keys; public ulong Counter; public int Change;
    }
    [StructLayout(LayoutKind.Sequential)] struct Contact {
        public Pointer Pointer; public uint Flags, Mask; public Rect Area, RawArea; public uint Orientation, Pressure;
    }
    [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)] struct ProcessEntry {
        public uint Size, Usage, Id; public UIntPtr Heap; public uint Module,Threads,Parent;
        public int Priority; public uint Flags;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=260)] public string Exe;
    }
    delegate bool Visit(IntPtr w, IntPtr state);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr w, Visit fn, IntPtr arg);
    [DllImport("user32.dll")] static extern bool EnumWindows(Visit fn, IntPtr arg);
    [DllImport("user32.dll")] static extern IntPtr GetWindow(IntPtr w, uint command);
    [DllImport("user32.dll")] static extern int GetDlgCtrlID(IntPtr w);
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr w, out int pid);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr w, StringBuilder s, int n);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr w, StringBuilder s, int n);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr w, out Rect r);
    [DllImport("user32.dll")] static extern uint GetDpiForWindow(IntPtr w);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr w, out Rect r);
    [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr w, ref Point p);
    [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(Point p);
    [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr w, uint flag);
    [DllImport("user32.dll")] static extern int GetSystemMetrics(int index);
    [DllImport("user32.dll",SetLastError=true)] static extern uint SendInput(uint n, Input[] data, int size);
    [DllImport("user32.dll")] static extern short GetAsyncKeyState(int key);
    [DllImport("user32.dll")] static extern IntPtr GetDC(IntPtr w);
    [DllImport("user32.dll")] static extern int ReleaseDC(IntPtr w, IntPtr dc);
    [DllImport("gdi32.dll")] static extern uint GetPixel(IntPtr dc, int x, int y);
    [DllImport("user32.dll",SetLastError=true)] static extern bool InitializeTouchInjection(uint max,uint feedback);
    [DllImport("user32.dll",SetLastError=true)] static extern bool InjectTouchInput(uint n, Contact[] data);
    [DllImport("kernel32.dll",SetLastError=true)] static extern IntPtr CreateToolhelp32Snapshot(uint flags,uint pid);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern bool Process32First(IntPtr snap,ref ProcessEntry p);
    [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)] static extern bool Process32Next(IntPtr snap,ref ProcessEntry p);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
    static bool held;
    static bool touchReady, touchHeld;
    static Rect touchRail;
    static Point touchPoint;

    static string Class(IntPtr w) {
        var s=new StringBuilder(100); GetClassName(w,s,s.Capacity); return s.ToString();
    }
    static void Check(IntPtr main, int pid) {
        int actual;
        if (GetWindowThreadProcessId(main,out actual)==0 || actual!=pid ||
            Class(main)!="LightweightPlayerWindow" || GetForegroundWindow()!=main)
            throw new InvalidOperationException("The generated player's foreground identity changed.");
    }
    static IntPtr Child(IntPtr main, int pid, int id, string cls) {
        Check(main,pid);
        IntPtr result=IntPtr.Zero;
        EnumChildWindows(main,delegate(IntPtr child,IntPtr unused) {
            int actual;
            if (GetDlgCtrlID(child)!=id || GetWindowThreadProcessId(child,out actual)==0 ||
                actual!=pid || !Class(child).Equals(cls,StringComparison.OrdinalIgnoreCase)) return true;
            result=child; return false;
        },IntPtr.Zero);
        return result;
    }
    static Point At(IntPtr w,double x,double y) {
        Rect r;
        if (w==IntPtr.Zero || !GetClientRect(w,out r) || r.Right<2 || r.Bottom<2)
            throw new InvalidOperationException("The identified control has no usable surface.");
        var p=new Point{X=(int)Math.Round((r.Right-1)*x),Y=(int)Math.Round((r.Bottom-1)*y)};
        if (!ClientToScreen(w,ref p)) throw new InvalidOperationException("Cannot map the player's coordinates.");
        return p;
    }
    static void VerifyPoint(IntPtr main,Point p) {
        if (GetAncestor(WindowFromPoint(p),2)!=main)
            throw new InvalidOperationException("The generated player's observation or input point is obscured.");
    }
    static void MoveTo(IntPtr main, Point p) {
        VerifyPoint(main,p);
        int left=GetSystemMetrics(76), top=GetSystemMetrics(77), w=GetSystemMetrics(78), h=GetSystemMetrics(79);
        if (w<=0 || h<=0) throw new InvalidOperationException("The desktop coordinate bounds are unavailable.");
        var data=new[]{new Input{Type=0,Mouse=new Mouse{X=(int)(((long)(p.X-left)*65536+32768)/w),
            Y=(int)(((long)(p.Y-top)*65536+32768)/h),Flags=0xc001}}};
        if (SendInput(1,data,Marshal.SizeOf(typeof(Input)))!=1) throw new Win32Exception();
    }
    public static void Leave(IntPtr main,int pid) {
        Check(main,pid); MoveTo(main,At(main,.29,.25));
    }
    public static double Hover(IntPtr main,int pid,double fraction) {
        return MoveMouseFromRail(main,pid,fraction,0);
    }
    public static double MoveMouseFromRail(IntPtr main,int pid,double fraction,double aboveDip) {
        var rail=Child(main,pid,106,"msctls_trackbar32");
        var p=At(rail,fraction,.5);
        p.Y-=(int)Math.Round(aboveDip*GetDpiForWindow(main)/96.0);
        MoveTo(main,p); Rect b; GetWindowRect(rail,out b);
        return (double)(p.X-b.Left)/(b.Right-b.Left-1);
    }
    // Read only the identified test player's owned hint. No global window titles or display pixels are read.
    public static IntPtr VisibleHint(IntPtr main,int pid) {
        Check(main,pid);
        IntPtr found=IntPtr.Zero;
        EnumWindows(delegate(IntPtr w,IntPtr unused) {
            int actual;
            if(GetWindowThreadProcessId(w,out actual)!=0 && actual==pid && GetWindow(w,4)==main &&
                Class(w)=="LightweightPlayerHint" && IsWindowVisible(w)) {
                found=w; return false;
            }
            return true;
        },IntPtr.Zero);
        return found;
    }
    public static int VisibleHintWidth(IntPtr main,int pid) {
        IntPtr w=VisibleHint(main,pid); Rect r;
        return w!=IntPtr.Zero && GetWindowRect(w,out r) ? r.Right-r.Left : 0;
    }
    public static void Button(IntPtr main,int pid,bool down) {
        Check(main,pid);
        if (down && (held || GetAsyncKeyState(1)<0)) throw new InvalidOperationException("A pointer button is already held.");
        if (!down && !held) return;
        var data=new Input[]{new Input{Type=0,Mouse=new Mouse{Flags=down?2u:4u}}};
        if (SendInput(1,data,Marshal.SizeOf(typeof(Input)))!=1) throw new Win32Exception();
        held=down;
    }
    public static bool Visible(IntPtr main,int pid) {
        var w=Child(main,pid,3990,"Static"); return w!=IntPtr.Zero && IsWindowVisible(w);
    }
    public static bool RailVisible(IntPtr main,int pid) {
        var rail=Child(main,pid,106,"msctls_trackbar32");
        return rail!=IntPtr.Zero && IsWindowVisible(rail);
    }
    static void Inject(uint flags, Point p) {
        var contact=new Contact{Pointer=new Pointer{Type=2,Id=0,Flags=flags,Screen=p},Mask=7,
            Area=new Rect{Left=p.X-2,Right=p.X+2,Top=p.Y-2,Bottom=p.Y+2},Orientation=90,Pressure=512};
        for(int i=0;i<12;i++) {
            if (InjectTouchInput(1,new[]{contact})) return;
            int error=Marshal.GetLastWin32Error();
            if (error!=21) throw new Win32Exception(error,"Synthetic touch failed, flags "+flags+" error "+error);
            System.Threading.Thread.Sleep(2);
        }
        throw new InvalidOperationException("Windows touch injection remained busy.");
    }
    static void EnsureTouchReady() {
        if(touchReady) return;
        if(!InitializeTouchInjection(1,3)) throw new Win32Exception(Marshal.GetLastWin32Error());
        touchReady=true;
    }
    // Tap a visible target in the identified player's foreground window, including a floating control.
    public static void TapAt(IntPtr main,int pid,int x,int y) {
        Check(main,pid);
        var point=new Point{X=x,Y=y};
        VerifyPoint(main,point);
        if(touchHeld)throw new InvalidOperationException("A generated contact is already active.");
        EnsureTouchReady();
        Inject(0x10006u,point); touchHeld=true; touchPoint=point;
        try{System.Threading.Thread.Sleep(70);}finally{EndTouch(main,pid,false);}
    }
    // Keep the original hit bounds across the first contact's transition to the larger touch layout.
    public static double TouchRail(IntPtr main,int pid,double fraction,bool down) {
        return TouchFromRail(main,pid,fraction,down,0);
    }
    public static double TouchFromRail(IntPtr main,int pid,double fraction,bool down,double aboveDip) {
        Check(main,pid);
        if(down) {
            var rail=Child(main,pid,106,"msctls_trackbar32");
            if(touchHeld || !GetWindowRect(rail,out touchRail) || !IsWindowVisible(rail))
                throw new InvalidOperationException("The real seek rail is unavailable for a new contact.");
            EnsureTouchReady();
        } else if(!touchHeld) throw new InvalidOperationException("The generated touch contact is missing.");
        var p=new Point{X=touchRail.Left+(int)Math.Round(fraction*(touchRail.Right-touchRail.Left-1)),
                        Y=(touchRail.Top+touchRail.Bottom)/2};
        p.Y-=(int)Math.Round(aboveDip*GetDpiForWindow(main)/96.0);
        VerifyPoint(main,p);
        Inject((down?0x10000u:0x20000u)|6u,p); touchPoint=p; touchHeld=true;
        return (double)(p.X-touchRail.Left)/(touchRail.Right-touchRail.Left-1);
    }
    public static void EndTouch(IntPtr main,int pid,bool cancel) {
        if(!touchHeld) return;
        Check(main,pid);
        Inject(cancel?0x48000u:0x40000u,touchPoint); touchHeld=false;
    }
    public static string Caption(IntPtr main,int pid) {
        var w=Child(main,pid,3990,"Static"); var s=new StringBuilder(100);
        if (w!=IntPtr.Zero && IsWindowVisible(w)) GetWindowText(w,s,s.Capacity);
        return s.ToString();
    }
    public static double HeightDip(IntPtr main,int pid) {
        var w=Child(main,pid,3990,"Static"); Rect r;
        if (w==IntPtr.Zero || !IsWindowVisible(w) || !GetWindowRect(w,out r)) return 0;
        return 96.0*(r.Bottom-r.Top)/GetDpiForWindow(w);
    }
    public static int[] PlaybackChildren(IntPtr main,int pid) {
        Check(main,pid);
        var snap=CreateToolhelp32Snapshot(2,0);
        if(snap==new IntPtr(-1)) throw new Win32Exception();
        try {
            var ids=new List<int>();
            var entry=new ProcessEntry{Size=(uint)Marshal.SizeOf(typeof(ProcessEntry))};
            if(!Process32First(snap,ref entry)) throw new Win32Exception();
            do {
                if(entry.Parent==(uint)pid && String.Equals(entry.Exe,"mpv.exe",StringComparison.OrdinalIgnoreCase))
                    ids.Add((int)entry.Id);
            } while(Process32Next(snap,ref entry));
            return ids.ToArray();
        } finally {CloseHandle(snap);}
    }
    // The whole card must fit the player, with its lower edge above the seek control.
    public static bool Bounded(IntPtr main,int pid) {
        var w=Child(main,pid,3990,"Static"); var rail=Child(main,pid,106,"msctls_trackbar32");
        Rect r,b,t;
        return IsWindowVisible(w) && GetWindowRect(main,out b) && GetWindowRect(w,out r) && GetWindowRect(rail,out t) &&
            r.Left>=b.Left && r.Right<=b.Right && r.Top>=b.Top && r.Bottom<=t.Top+1 && r.Right>r.Left && r.Bottom>r.Top;
    }
    public static string Color(IntPtr main,int pid,bool preview) {
        Check(main,pid); IntPtr w=preview?Child(main,pid,3990,"Static"):main;
        if (w==IntPtr.Zero || !IsWindowVisible(w)) return "hidden";
        var p=At(w,preview?.5:.23,preview?.4:.24);
        VerifyPoint(main,p);
        var dc=GetDC(IntPtr.Zero);
        if(dc==IntPtr.Zero) throw new InvalidOperationException("Cannot read the owned player's sample.");
        try {
            uint c=GetPixel(dc,p.X,p.Y);
            if(c==0xffffffff) throw new InvalidOperationException("The generated pixel was not readable.");
            int r=(int)(c&255), g=(int)((c>>8)&255), b=(int)((c>>16)&255);
            return r.ToString("X2")+g.ToString("X2")+b.ToString("X2");
        } finally {ReleaseDC(IntPtr.Zero,dc);}
    }
}
