using System;
using System.Runtime.InteropServices;
using System.Text;

public static class InspectorWindows {
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int L,T,R,B; }
    [StructLayout(LayoutKind.Sequential)] struct Gui { public int Size, Flags; public IntPtr Active, Focus, Capture, Menu, Move, Caret; public Rect CaretBox; }
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr w,out int pid);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr FindWindowEx(IntPtr w,IntPtr after,string cls,string title);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr w,uint msg,IntPtr wp,StringBuilder value,uint flags,uint timeout,out IntPtr result);
    [DllImport("user32.dll",EntryPoint="SendMessageTimeoutW")] static extern IntPtr SendNumber(IntPtr w,uint msg,IntPtr wp,IntPtr lp,uint flags,uint timeout,out IntPtr result);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr w,out Rect rect);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr w,out Rect rect);
    [DllImport("user32.dll")] static extern IntPtr GetDlgItem(IntPtr w,int id);
    [DllImport("user32.dll")] static extern bool PostMessage(IntPtr w,uint m,IntPtr wp,IntPtr lp);
    [DllImport("user32.dll")] static extern bool GetGUIThreadInfo(uint thread,ref Gui info);
    [DllImport("user32.dll")] static extern int GetDlgCtrlID(IntPtr w);
    [DllImport("user32.dll")] public static extern short GetKeyState(int key);
    static uint Owner(IntPtr main,int wanted) {
        int pid; uint thread=GetWindowThreadProcessId(main,out pid);
        if(thread==0 || pid!=wanted)throw new InvalidOperationException("The generated player has closed.");
        return thread;
    }
    public static string Text(IntPtr main,int pid) {
        Owner(main,pid);
        var panel=FindWindowEx(main,IntPtr.Zero,"LightweightPlayerInspector",null);
        if(panel==IntPtr.Zero || !IsWindowVisible(panel))return "";
        var child=IntPtr.Zero;
        var result=new StringBuilder();
        while((child=FindWindowEx(panel,child,null,null))!=IntPtr.Zero) {
            if(!IsWindowVisible(child))continue;
            var label=new StringBuilder(8192);IntPtr n;
            if(SendMessageTimeout(child,13,(IntPtr)label.Capacity,label,2,400,out n)!=IntPtr.Zero && n.ToInt64()>0)
                result.AppendLine(label.ToString());
        }
        return result.ToString();
    }
    public static int FocusId(IntPtr main,int pid) {
        var info=new Gui();info.Size=Marshal.SizeOf(info);
        if(!GetGUIThreadInfo(Owner(main,pid),ref info))throw new InvalidOperationException("Cannot inspect player focus.");
        return info.Focus==main?0:GetDlgCtrlID(info.Focus);
    }
    public static int SelectionEnd(IntPtr main,int pid) {
        Owner(main,pid);
        var panel=FindWindowEx(main,IntPtr.Zero,"LightweightPlayerInspector",null);
        var edit=FindWindowEx(panel,IntPtr.Zero,"Edit",null);IntPtr result;
        if(edit==IntPtr.Zero || !IsWindowVisible(edit) || SendNumber(edit,0xb0,IntPtr.Zero,IntPtr.Zero,2,400,out result)==IntPtr.Zero)
            throw new InvalidOperationException("Detailed information text is unavailable.");
        return (int)((result.ToInt64()>>16)&65535);
    }
    public static string VideoBounds(IntPtr main,int pid) {
        Owner(main,pid);Rect b;
        if(!GetWindowRect(FindWindowEx(main,IntPtr.Zero,"LightweightPlayerVideo",null),out b))throw new InvalidOperationException("No playback viewport.");
        return b.L+","+b.T+","+b.R+","+b.B;
    }
    public static void ClickVolume(IntPtr main,int pid) {
        Owner(main,pid);
        var dock=FindWindowEx(main,IntPtr.Zero,"LightweightPlayerChrome","Playback controls");
        var slider=GetDlgItem(dock,108);Rect r;
        if(slider==IntPtr.Zero || !GetClientRect(slider,out r))throw new InvalidOperationException("Generated player's volume slider unavailable.");
        var point=(IntPtr)((r.B/2<<16)|r.R/2);
        if(!PostMessage(slider,0x201,(IntPtr)1,point) || !PostMessage(slider,0x202,IntPtr.Zero,point))
            throw new InvalidOperationException("The slider did not receive the pointer input.");
    }
}
