using System;
using System.Drawing;
using System.Runtime.InteropServices;

// Observe and deliver input only to the disposable player instance identified by the harness.
public static class MouseGestureReviewInput {
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(Point point);
    [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr window, uint flag);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out int pid);
    [DllImport("user32.dll")] static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] static extern bool GetCursorPos(out Point point);
    [DllImport("user32.dll")] static extern int GetSystemMetrics(int index);
    [StructLayout(LayoutKind.Sequential)] struct Mouse { public int X,Y; public uint Data,Flags,Time; public IntPtr Extra; }
    [StructLayout(LayoutKind.Sequential)] struct Input { public uint Type; public Mouse Mouse; }
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int L,T,R,B; }
    [DllImport("user32.dll")] static extern uint SendInput(uint count, Input[] inputs, int size);
    [DllImport("user32.dll")] static extern short GetAsyncKeyState(int key);
    static bool rightHeld;
    public static string LastMoveStatus {get;private set;}
    [StructLayout(LayoutKind.Sequential)] struct Gui {
        public uint Size,Flags; public IntPtr Active,Focus,Capture,Menu,Move,Caret; public Rect Bounds;
    }
    [DllImport("user32.dll")] static extern bool GetGUIThreadInfo(uint tid,ref Gui info);
    public static bool HasCapture(IntPtr main,int pid) {
        int actual;uint tid=GetWindowThreadProcessId(main,out actual);
        var g=new Gui{Size=(uint)Marshal.SizeOf(typeof(Gui))};
        if(tid==0 || actual!=pid || !GetGUIThreadInfo(tid,ref g))throw new InvalidOperationException("Cannot read generated player's capture owner.");
        return g.Capture==main;
    }
    static void MouseEvent(uint flags, int delta) {
        var inputs = new[] {new Input{Mouse=new Mouse{Flags=flags,Data=unchecked((uint)delta)}}};
        if (SendInput(1, inputs, Marshal.SizeOf(typeof(Input))) != 1)
            throw new InvalidOperationException("Mouse input was not injected.");
    }
    public static void Wheel(IntPtr main,int pid, Point point, int delta) {
        Aim(main,pid,point.X,point.Y);
        MouseEvent(0x800,delta);
    }
    public static void BeginRight(IntPtr main,int pid,Point point) {
        Aim(main,pid,point.X,point.Y);
        if (rightHeld || GetAsyncKeyState(2) < 0) throw new InvalidOperationException("Right button already held.");
        MouseEvent(8,0);
        rightHeld=true;
    }
    public static void EndRight() {
        if (!rightHeld) return;
        MouseEvent(16,0);
        rightHeld=false;
    }
    [DllImport("user32.dll")] static extern IntPtr SendMessageTimeout(IntPtr window, uint msg, IntPtr wp,
        IntPtr lp, uint flags, uint timeout, out IntPtr result);
    public static void CancelPlayerInput(IntPtr main,int pid) {
        int actual; IntPtr result;
        if(GetWindowThreadProcessId(main,out actual)==0 || actual!=pid || GetForegroundWindow()!=main ||
           SendMessageTimeout(main,0x1f,IntPtr.Zero,IntPtr.Zero,2,1000,out result)==IntPtr.Zero)
            throw new InvalidOperationException("Could not cancel input on the generated player.");
    }
    static bool MoveAbsolute(IntPtr main,Point p) {
        LastMoveStatus="unexposed destination";
        if(GetAncestor(WindowFromPoint(p),2)!=main)return false;
        int w=GetSystemMetrics(78),h=GetSystemMetrics(79);
        if(w<=0 || h<=0)return false;
        var data=new[]{new Input{Mouse=new Mouse{
            X=(int)(((long)(p.X-GetSystemMetrics(76))*65536+32768)/w),
            Y=(int)(((long)(p.Y-GetSystemMetrics(77))*65536+32768)/h),Flags=0xc001}}};
        if(SendInput(1,data,Marshal.SizeOf(typeof(Input)))!=1)return false;
        Point actual=Point.Empty;
        for(int i=0;i<15;++i){
            if(GetCursorPos(out actual) && actual==p && GetAncestor(WindowFromPoint(actual),2)==main){LastMoveStatus="verified move";return true;}
            System.Threading.Thread.Sleep(5);
        }
        LastMoveStatus="absolute move did not reach the identified player point, difference "+(actual.X-p.X)+"/"+(actual.Y-p.Y);
        return false;
    }
    public static bool ActivateGenerated(IntPtr main,int pid,Point p) {
        int actual;
        if(GetWindowThreadProcessId(main,out actual)==0 || actual!=pid || GetAsyncKeyState(1)<0 ||
           !MoveAbsolute(main,p))return false;
        MouseEvent(2,0);MouseEvent(4,0);
        return true;
    }
    public static void Aim(IntPtr main, int pid, int x, int y) {
        int actual;
        if (GetWindowThreadProcessId(main, out actual) == 0 || actual != pid ||
                GetForegroundWindow() != main || GetAncestor(WindowFromPoint(new Point(x,y)), 2) != main)
            throw new InvalidOperationException("Generated player's pointer target is not exposed.");
        if (!SetCursorPos(x, y) && !MoveAbsolute(main,new Point(x,y)))
            throw new InvalidOperationException("Pointer positioning failed.");
    }
}
