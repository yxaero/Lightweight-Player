using System;
using System.ComponentModel;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

// All observations and input are scoped to the window created by the test.
public static class PlayerReviewWindows
{
    private delegate bool Visit(IntPtr window, IntPtr data);
    [StructLayout(LayoutKind.Sequential)] private struct Point { public int X, Y; }
    [StructLayout(LayoutKind.Sequential)] private struct Rect { public int Left, Top, Right, Bottom; }
    [StructLayout(LayoutKind.Sequential)] private struct BitmapInfo {
        public uint HeaderSize; public int Width,Height; public ushort Planes,Depth;
        public uint Compression,ImageSize; public int XPixels,YPixels; public uint Colors,Important,FirstColor;
    }
    [StructLayout(LayoutKind.Sequential)] private struct Mouse { public int X, Y; public uint Data, Flags, Time; public IntPtr Extra; }
    [StructLayout(LayoutKind.Sequential)] private struct Keyboard { public ushort Key, Scan; public uint Flags, Time; public IntPtr Extra; }
    [StructLayout(LayoutKind.Explicit)] private struct Payload { [FieldOffset(0)] public Mouse Mouse; [FieldOffset(0)] public Keyboard Key; }
    [StructLayout(LayoutKind.Sequential)] private struct Input { public uint Type; public Payload Payload; }
    [DllImport("user32.dll")] private static extern bool EnumWindows(Visit visit, IntPtr state);
    [DllImport("user32.dll")] private static extern bool EnumChildWindows(IntPtr parent, Visit visit, IntPtr state);
    [DllImport("user32.dll")] private static extern IntPtr GetParent(IntPtr child);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] private static extern int GetClassName(IntPtr w, StringBuilder name, int length);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr w, out int pid);
    [DllImport("user32.dll")] private static extern IntPtr GetWindow(IntPtr w, uint command);
    [DllImport("user32.dll")] private static extern IntPtr GetAncestor(IntPtr w, uint flag);
    [DllImport("user32.dll")] private static extern int GetDlgCtrlID(IntPtr w);
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32.dll")] private static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr w);
    [DllImport("user32.dll", SetLastError=true)] private static extern uint SendInput(uint count, Input[] inputs, int size);
    [DllImport("user32.dll")] private static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] private static extern int GetMenuString(IntPtr menu,uint item,StringBuilder text,int max,uint flags);
    [DllImport("user32.dll")] private static extern short GetAsyncKeyState(int key);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] private static extern IntPtr SendMessageTimeout(IntPtr w, uint msg, IntPtr wp, IntPtr lp, uint flags, uint timeout, out IntPtr result);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] private static extern IntPtr SendMessageTimeout(IntPtr w, uint msg, IntPtr wp, string value, uint flags, uint timeout, out IntPtr result);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] private static extern IntPtr SendMessageTimeout(IntPtr w, uint msg, IntPtr wp, StringBuilder value, uint flags, uint timeout, out IntPtr result);
    [DllImport("user32.dll")] private static extern bool PostMessage(IntPtr w, uint msg, IntPtr wp, IntPtr lp);
    [DllImport("user32.dll")] private static extern bool GetClientRect(IntPtr w, out Rect r);
    [DllImport("user32.dll")] private static extern bool ClientToScreen(IntPtr w, ref Point p);
    [DllImport("user32.dll")] private static extern IntPtr WindowFromPoint(Point p);
    [DllImport("user32.dll")] private static extern IntPtr GetDC(IntPtr w);
    [DllImport("user32.dll")] private static extern int ReleaseDC(IntPtr w, IntPtr dc);
    [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("gdi32.dll")] private static extern IntPtr CreateCompatibleDC(IntPtr dc);
    [DllImport("gdi32.dll")] private static extern IntPtr CreateDIBSection(IntPtr dc, ref BitmapInfo info,uint usage,out IntPtr bits,IntPtr section,uint offset);
    [DllImport("gdi32.dll")] private static extern IntPtr SelectObject(IntPtr dc,IntPtr image);
    [DllImport("gdi32.dll")] private static extern bool BitBlt(IntPtr dest,int x,int y,int width,int height,IntPtr source,int sx,int sy,uint rop);
    [DllImport("gdi32.dll")] private static extern bool DeleteDC(IntPtr dc);
    [DllImport("gdi32.dll")] private static extern bool DeleteObject(IntPtr image);

    private static string Class(IntPtr w) {
        var s = new StringBuilder(160); GetClassName(w, s, s.Capacity); return s.ToString();
    }
    private static bool Owner(IntPtr w, int pid) {
        int found; return GetWindowThreadProcessId(w, out found) != 0 && found == pid;
    }
    public static IntPtr MainWindow(int pid) {
        IntPtr result = IntPtr.Zero;
        EnumWindows(delegate(IntPtr w, IntPtr data) {
            if (!Owner(w,pid) || Class(w) != "LightweightPlayerWindow") return true;
            result = w; return false;
        }, IntPtr.Zero); return result;
    }
    public static IntPtr Dialog(IntPtr main, int pid) {
        IntPtr result = IntPtr.Zero;
        EnumWindows(delegate(IntPtr w, IntPtr data) {
            if (!Owner(w,pid) || !IsWindowVisible(w) || Class(w) != "#32770") return true;
            if (GetAncestor(w,3) != main) return true;
            result = w; return false;
        }, IntPtr.Zero); return result;
    }
    private static IntPtr Control(IntPtr main, int id, string cls) {
        IntPtr result = IntPtr.Zero;
        EnumChildWindows(main, delegate(IntPtr w, IntPtr data) {
            if ((id >= 0 && GetDlgCtrlID(w) != id) || Class(w) != cls) return true;
            result = w; return false;
        }, IntPtr.Zero); return result;
    }
    private static void CheckMain(IntPtr main, int pid) {
        if (!Owner(main,pid) || Class(main) != "LightweightPlayerWindow")
            throw new InvalidOperationException("The review player window is no longer the original target.");
    }
    public static void MenuCommand(IntPtr main, int pid, int id) {
        CheckMain(main,pid);
        if (!PostMessage(main,0x111,(IntPtr)id,IntPtr.Zero)) throw new Win32Exception();
    }
    public static string[] MenuRows(IntPtr main,int pid) {
        CheckMain(main,pid); var rows=new List<string>();
        EnumWindows(delegate(IntPtr w,IntPtr data) {
            if(!Owner(w,pid) || !IsWindowVisible(w) || Class(w)!="#32768") return true;
            IntPtr menu;
            if(SendMessageTimeout(w,0x1e1,IntPtr.Zero,IntPtr.Zero,2,800,out menu)==IntPtr.Zero || menu==IntPtr.Zero) return true;
            for(int i=0;i<GetMenuItemCount(menu);i++) {
                var item=new StringBuilder(256);
                if(GetMenuString(menu,(uint)i,item,item.Capacity,0x400)>0) rows.Add(item.ToString());
            }
            return false;
        },IntPtr.Zero);
        return rows.ToArray();
    }
    public static void DismissMenu(IntPtr main,int pid) {CheckMain(main,pid); PostMessage(main,0x1f,IntPtr.Zero,IntPtr.Zero);}
    public static void Close(IntPtr main, int pid) {
        CheckMain(main,pid);
        if(!PostMessage(main,0x10,IntPtr.Zero,IntPtr.Zero))
            throw new Win32Exception("Could not post the close command to the generated player.");
    }
    public static bool HasMainWindow(IntPtr main,int pid) { return Owner(main,pid) && Class(main)=="LightweightPlayerWindow"; }
    public static bool? RespondsDuringClose(IntPtr main,int pid) {
        if (!HasMainWindow(main,pid)) return null;
        IntPtr ignored;
        bool responded=SendMessageTimeout(main,0,IntPtr.Zero,IntPtr.Zero,0x23,150,out ignored)!=IntPtr.Zero;
        return HasMainWindow(main,pid) ? (bool?)responded : null;
    }
    private static IntPtr DialogField(IntPtr dialog,int id,string cls) {
        IntPtr edit=Control(dialog,id,cls);
        if (edit==IntPtr.Zero && id==0x480 && cls=="Edit") {
            var combo=Control(dialog,0x47c,"ComboBox");
            if (combo!=IntPtr.Zero) edit=Control(combo,-1,"Edit");
        }
        return edit;
    }
    public static void Submit(IntPtr main, int pid, IntPtr dialog, string path) {
        CheckMain(main,pid);
        if (dialog == IntPtr.Zero || Dialog(main,pid) != dialog) throw new InvalidOperationException("The file dialog has changed.");
        IntPtr edit=DialogField(dialog,0x480,"Edit");
        if (edit==IntPtr.Zero || !Owner(edit,pid)) throw new InvalidOperationException("Cannot identify the file-name edit control.");
        IntPtr result;
        if (SendMessageTimeout(edit,0x0c,IntPtr.Zero,path,2,1000,out result)==IntPtr.Zero || result==IntPtr.Zero)
            throw new InvalidOperationException("The file-name edit did not accept the generated path.");
        DialogButton(main,pid,dialog,1);
    }
    public static void DialogButton(IntPtr main,int pid,IntPtr dialog,int id) {
        CheckMain(main,pid);
        if (dialog==IntPtr.Zero || Dialog(main,pid)!=dialog) throw new InvalidOperationException("The review chooser has changed.");
        var button=Control(dialog,id,"Button");
        if (button!=IntPtr.Zero && Owner(button,pid) && PostMessage(button,0xf5,IntPtr.Zero,IntPtr.Zero)) return;
        // TaskDialog-backed message boxes can expose their standard action without a child Button HWND.
        if ((id!=1 && id!=2) || !PostMessage(dialog,0x111,(IntPtr)id,IntPtr.Zero))
            throw new InvalidOperationException("The standard dialog action "+id+" was unavailable.");
    }
    public static void DialogEdit(IntPtr main,int pid,IntPtr dialog,int id,string text) {
        CheckMain(main,pid);
        var edit=Control(dialog,id,"Edit"); IntPtr result;
        if(Dialog(main,pid)!=dialog || edit==IntPtr.Zero ||
           SendMessageTimeout(edit,0x0c,IntPtr.Zero,text,2,1500,out result)==IntPtr.Zero || result==IntPtr.Zero)
            throw new InvalidOperationException("The owned editor field was unavailable.");
    }
    public static string DialogText(IntPtr main,int pid,IntPtr dialog,int id,string cls) {
        CheckMain(main,pid);
        var control=DialogField(dialog,id,cls); var value=new StringBuilder(512); IntPtr count;
        if(Dialog(main,pid)!=dialog || control==IntPtr.Zero ||
           SendMessageTimeout(control,0xd,(IntPtr)value.Capacity,value,2,1500,out count)==IntPtr.Zero)
            throw new InvalidOperationException("The owned dialog field was unavailable.");
        return value.ToString();
    }
    public static string ButtonName(IntPtr main,int pid,int id) {
        CheckMain(main,pid);
        var button=Control(main,id,"Button"); var value=new StringBuilder(256); IntPtr count;
        if (button==IntPtr.Zero || SendMessageTimeout(button,0xd,(IntPtr)value.Capacity,value,2,1000,out count)==IntPtr.Zero)
            throw new InvalidOperationException("The ordinary player button was unavailable.");
        return value.ToString();
    }
    public static string VisibleRate(IntPtr main,int pid,out bool dock) {
        CheckMain(main,pid); dock=IsWindowVisible(Control(main,106,"msctls_trackbar32"));
        return ReadRate(main,pid,true);
    }
    public static string ReadRate(IntPtr main,int pid,bool visibleOnly) {
        CheckMain(main,pid);
        string rate="";
        EnumChildWindows(main,delegate(IntPtr w,IntPtr state) {
            if(GetParent(w)!=main || (visibleOnly && !IsWindowVisible(w))) return true;
            string cls=Class(w);
            if(!String.Equals(cls,"Static",StringComparison.OrdinalIgnoreCase) && !String.Equals(cls,"Button",StringComparison.OrdinalIgnoreCase)) return true;
            IntPtr count; var caption=new StringBuilder(80);
            if(SendMessageTimeout(w,0xd,(IntPtr)80,caption,2,500,out count)!=IntPtr.Zero &&
               caption.ToString().StartsWith("Playback speed ",StringComparison.Ordinal)) {
                rate=caption.ToString();return false;
            }
            return true;
        },IntPtr.Zero); return rate;
    }
    public static void CancelOwnDialog(IntPtr main,int pid) {
        var dialog=Dialog(main,pid);
        if(dialog!=IntPtr.Zero) DialogButton(main,pid,dialog,2);
    }
    public static string FontWarning(IntPtr main,int pid,IntPtr fontDialog) {
        CheckMain(main,pid);
        var active=GetForegroundWindow();
        if(active==fontDialog) return "the font chooser stayed open";
        if (!Owner(active,pid) || Class(active)!="#32770" || GetWindow(active,4)!=fontDialog)
            return "no owned font alert was identified";
        var text=new StringBuilder();
        EnumChildWindows(active,delegate(IntPtr w, IntPtr data) {
            if(Class(w)=="Static") {
                IntPtr length; var message=new StringBuilder(200);
                SendMessageTimeout(w,0xd,(IntPtr)200,message,2,500,out length);
                if(length.ToInt64()>0) text.Append(message).Append(" ");
            }
            return true;
        },IntPtr.Zero);
        return text.ToString().Trim();
    }
    public static int Position(IntPtr main, int pid) {
        CheckMain(main,pid);
        var track = Control(main,106,"msctls_trackbar32"); IntPtr result;
        if (track == IntPtr.Zero || SendMessageTimeout(track,0x400,IntPtr.Zero,IntPtr.Zero,2,1000,out result)==IntPtr.Zero)
            throw new InvalidOperationException("Cannot observe the seek slider.");
        return result.ToInt32();
    }
    public static void ChooseFont(IntPtr main, int pid, IntPtr dialog, string family) {
        CheckMain(main,pid);
        if (dialog==IntPtr.Zero || Dialog(main,pid)!=dialog) throw new InvalidOperationException("The font dialog has changed.");
        var combo=Control(dialog,0x470,"ComboBox"); IntPtr result;
        if (combo==IntPtr.Zero || SendMessageTimeout(combo,0x158,(IntPtr)(-1),family,2,1000,out result)==IntPtr.Zero || result.ToInt32()<0)
            throw new InvalidOperationException("The generated review font was unavailable in the native chooser.");
        int index=result.ToInt32();
        if (SendMessageTimeout(combo,0x14e,(IntPtr)index,IntPtr.Zero,2,1000,out result)==IntPtr.Zero || result.ToInt32()!=index)
            throw new InvalidOperationException("The native font picker did not select the requested font.");
        SendMessageTimeout(dialog,0x111,(IntPtr)(0x10000+0x470),combo,2,1000,out result);
        DialogButton(main,pid,dialog,1);
    }
    public static void Key(IntPtr main, int pid, int modifiers, ushort key) {
        Press(main,pid,modifiers,key,1);
    }
    public static void KeyInDialog(IntPtr main,int pid,IntPtr dialog,int modifiers,ushort key) {
        CheckMain(main,pid);
        if(dialog==IntPtr.Zero || Dialog(main,pid)!=dialog || GetForegroundWindow()!=dialog)
            throw new InvalidOperationException("The generated player's owned dialog lost focus.");
        SendChord(modifiers,key,1);
    }
    public static bool FocusDialogEdit(IntPtr main,int pid,IntPtr dialog,int id) {
        CheckMain(main,pid);
        var edit=DialogField(dialog,id,"Edit");
        return dialog!=IntPtr.Zero && Dialog(main,pid)==dialog && GetForegroundWindow()==dialog &&
               edit!=IntPtr.Zero && IsWindowVisible(edit) && PostMessage(dialog,0x28,edit,(IntPtr)1);
    }
    public static void Press(IntPtr main, int pid, int modifiers, ushort key, int downs) {
        CheckMain(main,pid);
        if (GetForegroundWindow()!=main) {
            var active=GetForegroundWindow();
            throw new InvalidOperationException("The review player does not have keyboard focus ("+
                (Owner(active,pid) ? "owned "+Class(active) : "different process") +").");
        }
        SendChord(modifiers,key,downs);
    }
    public static void ConfirmNotice(IntPtr main,int pid) {
        CheckMain(main,pid); var active=GetForegroundWindow();
        if(!Owner(active,pid) || Class(active)!="#32770" || GetAncestor(active,3)!=main)
            throw new InvalidOperationException("The expected owned message box is not in the foreground.");
        SendChord(0,13,1);
    }
    public static bool ActivateExpected(IntPtr main,int pid,IntPtr target) {
        CheckMain(main,pid);
        var dialog=Dialog(main,pid);
        if (target==IntPtr.Zero || (target==main ? dialog!=IntPtr.Zero : dialog!=target)) return false;
        if (!Owner(target,pid) || (target!=main && (Class(target)!="#32770" || GetAncestor(target,3)!=main))) return false;
        if (GetForegroundWindow()!=target) SetForegroundWindow(target);
        return GetForegroundWindow()==target;
    }
    public static string OwnedDialogTitle(IntPtr main,int pid,IntPtr target) {
        CheckMain(main,pid);
        if (target==IntPtr.Zero || Dialog(main,pid)!=target) return "";
        var title=new StringBuilder(100); IntPtr count;
        if (SendMessageTimeout(target,0xd,(IntPtr)title.Capacity,title,2,500,out count)==IntPtr.Zero) return "";
        return title.ToString();
    }
    private static void SendChord(int modifiers,ushort key,int downs) {
        foreach(int modifier in new int[]{16,17,18,91,92}) if (GetAsyncKeyState(modifier)<0)
            throw new InvalidOperationException("A physical modifier is already held.");
        ushort[] down = modifiers==3 ? new ushort[]{17,16,key} : modifiers==1 ? new ushort[]{17,key} :
            modifiers==2 ? new ushort[]{16,key} : new ushort[]{key};
        if(downs<1 || downs>16) throw new ArgumentOutOfRangeException("downs");
        var sequence = new Input[2*down.Length+downs-1];
        for(int i=0;i<sequence.Length;i++) {
            sequence[i].Type=1;
            bool pressed=i<down.Length+downs-1;
            sequence[i].Payload.Key.Key=i<down.Length ? down[i] : pressed ? key : down[sequence.Length-1-i];
            sequence[i].Payload.Key.Flags=(uint)(pressed ? 0 : 2);
        }
        if(SendInput((uint)sequence.Length,sequence,Marshal.SizeOf(typeof(Input)))!=sequence.Length)
            throw new Win32Exception(Marshal.GetLastWin32Error());
    }
    // Read only the verified player's center scan line; retain the marker coordinate, never desktop pixels.
    public static double Marker(IntPtr main, int pid) {
        CheckMain(main,pid);
        if (GetForegroundWindow()!=main) throw new InvalidOperationException("Review foreground changed.");
        Rect r; GetClientRect(main,out r); Point origin=new Point(); ClientToScreen(main,ref origin);
        int width=r.Right-r.Left, y=origin.Y+(r.Bottom-r.Top)/2, sum=0,count=0, maxRed=0, maxBlue=0;
        for(int x=8;x<width-8;x++) {
            var p=new Point{X=origin.X+x,Y=y};
            if(GetAncestor(WindowFromPoint(p),2)!=main) throw new InvalidOperationException("Review scan line is obscured.");
        }
        var dc=GetDC(IntPtr.Zero); var copy=CreateCompatibleDC(dc);
        var info=new BitmapInfo{HeaderSize=40,Width=width-16,Height=-1,Planes=1,Depth=32};
        IntPtr bits; var image=CreateDIBSection(dc,ref info,0,out bits,IntPtr.Zero,0);
        var original=SelectObject(copy,image);
        try {
            if(image==IntPtr.Zero || !BitBlt(copy,0,0,width-16,1,dc,origin.X+8,y,0x40cc0020))
                throw new InvalidOperationException("The owned review scan line was not readable.");
            int[] row=new int[width-16]; Marshal.Copy(bits,row,0,row.Length);
            for(int i=0;i<row.Length;i++) {
                int c=row[i], blue=c&255, red=(c>>16)&255, green=(c>>8)&255;
                maxRed=Math.Max(maxRed,red); maxBlue=Math.Max(maxBlue,blue);
                if(red>190 && green<75 && blue>185) {sum+=i+8; count++;}
            }
        } finally {SelectObject(copy,original);DeleteObject(image);DeleteDC(copy);ReleaseDC(IntPtr.Zero,dc);}
        if (count<4) throw new InvalidOperationException(String.Format("The generated magenta marker was unavailable on the owned scan line (width {0}, peak red {1}, peak blue {2}).",width,maxRed,maxBlue));
        return (double)sum/(count*width);
    }
}
