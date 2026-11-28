using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;

// Operate only the identified player's visible in-canvas child. Never use the desktop clipboard.
public static class DirectUrlWindows
{
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int L,T,R,B; }
    [StructLayout(LayoutKind.Sequential)] struct Point { public int X,Y; }
    [StructLayout(LayoutKind.Sequential)] struct Gui { public int Size,Flags; public IntPtr Active,Focus,Capture,Menu,Move,Caret; public Rect CaretRect; }
    [StructLayout(LayoutKind.Sequential)] struct Mouse { public int X,Y; public uint Data,Flags,Time; public IntPtr Extra; }
    [StructLayout(LayoutKind.Sequential)] struct Input { public uint Type; public Mouse Mouse; }
    delegate bool Visit(IntPtr child,IntPtr data);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr w,out int pid);
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr parent,Visit cb,IntPtr arg);
    [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr w,uint flags);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32.dll")] static extern IntPtr GetDlgItem(IntPtr w,int id);
    [DllImport("user32.dll")] static extern bool IsWindowEnabled(IntPtr w);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr w,out Rect rect);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr w,StringBuilder s,int n);
    [DllImport("user32.dll")] static extern bool GetGUIThreadInfo(uint id,ref Gui g);
    [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(Point p);
    [DllImport("user32.dll")] static extern bool SetCursorPos(int x,int y);
    [DllImport("user32.dll")] static extern short GetAsyncKeyState(int code);
    [DllImport("user32.dll",SetLastError=true)] static extern uint SendInput(uint n,Input[] s,int size);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr w,uint msg,IntPtr wp,StringBuilder s,uint flags,uint ms,out IntPtr result);
    [DllImport("user32.dll",CharSet=CharSet.Unicode,EntryPoint="SendMessageTimeoutW")] static extern IntPtr SetText(IntPtr w,uint msg,IntPtr wp,string s,uint flags,uint ms,out IntPtr result);
    static string Class(IntPtr w) { var s=new StringBuilder(100); GetClassName(w,s,s.Capacity); return s.ToString(); }
    static string Caption(IntPtr w)
    {
        var s=new StringBuilder(4096); IntPtr result;
        if(SendMessageTimeout(w,13,(IntPtr)s.Capacity,s,2,350,out result)==IntPtr.Zero) throw new InvalidOperationException("The generated player stopped responding.");
        return s.ToString();
    }
    static uint Verify(IntPtr main,int pid)
    {
        int owner; uint tid=GetWindowThreadProcessId(main,out owner);
        if(tid==0 || owner!=pid || GetForegroundWindow()!=main || Class(main)!="LightweightPlayerWindow")
            throw new InvalidOperationException("The expected generated player lost foreground ownership.");
        return tid;
    }
    public static IntPtr Panel(IntPtr main,int pid)
    {
        Verify(main,pid); IntPtr found=IntPtr.Zero;
        EnumChildWindows(main,delegate(IntPtr w,IntPtr ignored){
            if(Class(w)=="#32770" && IsWindowVisible(w) && Caption(w)=="Open URL" && GetAncestor(w,2)==main) { found=w;return false; }
            return true;
        },IntPtr.Zero);
        return found;
    }
    static IntPtr Control(IntPtr main,int pid,int id)
    {
        IntPtr panel=Panel(main,pid);
        if(panel==IntPtr.Zero) throw new InvalidOperationException("The in-canvas URL panel is unavailable.");
        var control=GetDlgItem(panel,id);
        if(control==IntPtr.Zero || !IsWindowVisible(control)) throw new InvalidOperationException("The expected visible URL control is missing.");
        return control;
    }
    public static bool Bounded(IntPtr main,int pid)
    {
        Rect p,r; var panel=Panel(main,pid);
        return panel!=IntPtr.Zero && GetWindowRect(main,out r) && GetWindowRect(panel,out p) &&
            p.R>p.L && p.B>p.T && p.L>=r.L && p.R<=r.R && p.T>=r.T && p.B<=r.B;
    }
    public static bool EditFocused(IntPtr main,int pid)
    {
        uint tid=Verify(main,pid); var g=new Gui{Size=Marshal.SizeOf(typeof(Gui))};
        return GetGUIThreadInfo(tid,ref g) && Control(main,pid,2401)==g.Focus;
    }
    public static string Text(IntPtr main,int pid,int id){return Caption(Control(main,pid,id));}
    public static bool Enabled(IntPtr main,int pid,int id){return IsWindowEnabled(Control(main,pid,id));}
    public static bool Checked(IntPtr main,int pid,int id){
        var box=Control(main,pid,id);
        IntPtr state;
        if(Class(box)!="Button" || SendMessageTimeout(box,0xf0,IntPtr.Zero,null,2,350,out state)==IntPtr.Zero)
            throw new InvalidOperationException("The expected URL option is unavailable.");
        return state.ToInt64()==1;
    }
    public static string VisibleLabels(IntPtr main,int pid){
        Verify(main,pid);
        var words=new StringBuilder();
        EnumChildWindows(main,delegate(IntPtr w,IntPtr ignored){
            if(IsWindowVisible(w) && (Class(w)=="Static" || Class(w)=="msctls_trackbar32"))
                words.AppendLine(Caption(w));
            return true;
        },IntPtr.Zero);
        return words.ToString();
    }
    public static string PanelCopy(IntPtr main,int pid)
    {
        var panel=Panel(main,pid);var words=new StringBuilder();
        if(panel==IntPtr.Zero) throw new InvalidOperationException("The in-canvas URL panel is unavailable.");
        EnumChildWindows(panel,delegate(IntPtr w,IntPtr ignored){
            if(IsWindowVisible(w) && Class(w)=="Static") words.AppendLine(Caption(w));
            return true;
        },IntPtr.Zero);
        return words.ToString();
    }
    public static void Fill(IntPtr main,int pid,string value)
    {
        var edit=Control(main,pid,2401); IntPtr result;
        if(Class(edit)!="Edit" || !IsWindowEnabled(edit) || SetText(edit,12,IntPtr.Zero,value,2,450,out result)==IntPtr.Zero || result==IntPtr.Zero || Caption(edit)!=value)
            throw new InvalidOperationException("The owned URL editor did not accept the generated input.");
    }
    public static void Click(IntPtr main,int pid,int id)
    {
        var control=Control(main,pid,id); Rect r;
        if(!IsWindowEnabled(control) || !GetWindowRect(control,out r) || GetAsyncKeyState(1)<0)
            throw new InvalidOperationException("The expected URL action is unavailable.");
        var p=new Point{X=r.L+(r.R-r.L)/2,Y=r.T+(r.B-r.T)/2};
        if(WindowFromPoint(p)!=control || !SetCursorPos(p.X,p.Y) || WindowFromPoint(p)!=control || GetForegroundWindow()!=main)
            throw new InvalidOperationException("The URL control is obscured.");
        var inputs=new[]{new Input{Mouse=new Mouse{Flags=2}},new Input{Mouse=new Mouse{Flags=4}}};
        if(SendInput(2,inputs,Marshal.SizeOf(typeof(Input)))!=2) throw new Win32Exception();
    }
}
