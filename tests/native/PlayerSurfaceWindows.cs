using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text;

// Record only pixels painted by one test-process HWND. Never capture the desktop or include shadows.
public static class PlayerSurfaceWindows
{
    [StructLayout(LayoutKind.Sequential)] public struct Rect { public int L,T,R,B; }
    [StructLayout(LayoutKind.Sequential)] struct Contrast { public uint Size, Flags; public IntPtr Scheme; }
    delegate bool Visit(IntPtr window, IntPtr data);
    [DllImport("user32.dll")] static extern bool EnumWindows(Visit f, IntPtr p);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr w, Visit f, IntPtr p);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32.dll")] static extern bool IsWindowEnabled(IntPtr w);
    [DllImport("user32.dll")] static extern bool IsIconic(IntPtr w);
    [DllImport("user32.dll")] static extern bool ShowWindowAsync(IntPtr w,int mode);
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [StructLayout(LayoutKind.Sequential)] struct Point { public int X,Y; }
    [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(Point p);
    [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr w,uint flags);
    [DllImport("user32.dll")] static extern bool ScreenToClient(IntPtr w,ref Point p);
    [DllImport("user32.dll")] static extern IntPtr ChildWindowFromPointEx(IntPtr parent,Point point,uint flags);
    [DllImport("user32.dll")] static extern short GetAsyncKeyState(int key);
    [DllImport("user32.dll")] static extern bool SetForegroundWindow(IntPtr w);
    [DllImport("user32.dll")] static extern bool SetCursorPos(int x,int y);
    [DllImport("user32.dll")] static extern bool GetCursorPos(out Point point);
    [DllImport("user32.dll")] static extern bool GetClipCursor(out Rect region);
    static string activationNote="";
    [StructLayout(LayoutKind.Sequential)] struct Mouse {public int X,Y;public uint Data,Flags,Time;public IntPtr Extra;}
    [StructLayout(LayoutKind.Sequential)] struct Input {public uint Type;public Mouse Mouse;}
    [DllImport("user32.dll",SetLastError=true)] static extern uint SendInput(uint count,Input[] inputs,int size);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr w, out Rect r);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr w, out int pid);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr w,StringBuilder s,int size);
    [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr w,IntPtr dc,uint flags);
    [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr w,IntPtr after,int x,int y,int width,int height,uint flags);
    [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr w);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern bool SystemParametersInfo(uint action,uint size,ref Contrast data,uint flags);
    [DllImport("user32.dll")] static extern IntPtr SendMessageTimeout(IntPtr w,uint m,IntPtr wp,IntPtr lp,uint flags,uint ms,out IntPtr result);
    [DllImport("user32.dll")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetMenuString(IntPtr menu,uint index,StringBuilder text,int length,uint flags);
    [DllImport("user32.dll")] static extern uint GetMenuItemID(IntPtr menu,int pos);
    [DllImport("user32.dll")] static extern uint GetMenuState(IntPtr menu,uint pos,uint flags);
    [DllImport("user32.dll")] static extern bool GetMenuItemRect(IntPtr w,IntPtr h,uint pos,out Rect r);
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr w,int id);
    [DllImport("user32.dll")] static extern bool PostMessage(IntPtr w,uint m,IntPtr wp,IntPtr lp);
    [DllImport("user32.dll",CharSet=CharSet.Unicode,EntryPoint="SendMessageTimeoutW")] static extern IntPtr SendText(IntPtr w,uint m,IntPtr wp,string text,uint flags,uint ms,out IntPtr result);
    static bool Owned(IntPtr w,int pid) {
        int owner;
        return w != IntPtr.Zero && GetWindowThreadProcessId(w,out owner) != 0 && owner == pid && IsWindowVisible(w);
    }
    static string Class(IntPtr w) {
        var text=new StringBuilder(80); GetClassName(w,text,text.Capacity); return text.ToString();
    }
    public static void ShowPlayer(IntPtr w,int pid) {
        int actual;
        if(GetWindowThreadProcessId(w,out actual)==0 || actual!=pid || Class(w)!="LightweightPlayerWindow")
            throw new InvalidOperationException("Unexpected startup window.");
        ShowWindowAsync(w,5);
    }
    public static bool ActivateAtCanvas(IntPtr w,int pid) {
        activationNote="precondition";
        if(!Owned(w,pid) || Class(w)!="LightweightPlayerWindow" || GetAsyncKeyState(1)<0) return false;
        Rect b=Bounds(w,pid);
        var p=new Point{X=b.L+(b.R-b.L)/2,Y=b.T+(b.B-b.T)/2};
        activationNote="top";
        if(!SetWindowPos(w,(IntPtr)(-1),0,0,0,0,0x13)) return false;
        try {
            SetForegroundWindow(w);
            if(GetForegroundWindow()==w) return true;
            activationNote="hit";
            if(GetAncestor(WindowFromPoint(p),2)!=w) return false;
            activationNote="moving";
            if(!SetCursorPos(p.X,p.Y)) return false;
            Point actual;
            activationNote="cursor";
            if(!GetCursorPos(out actual) || actual.X!=p.X || actual.Y!=p.Y || GetAncestor(WindowFromPoint(actual),2)!=w) return false;
            var pair=new[]{new Input{Mouse=new Mouse{Flags=2}},new Input{Mouse=new Mouse{Flags=4}}};
            activationNote="click";
            if(SendInput(2,pair,Marshal.SizeOf(typeof(Input)))!=2) return false;
            System.Threading.Thread.Sleep(120);
            activationNote="after-click";
            return GetForegroundWindow()==w;
        } finally {SetWindowPos(w,(IntPtr)(-2),0,0,0,0,0x13);}
    }
    public static string StartupState(IntPtr w,int pid) {
        Rect r;
        int actual;
        if(GetWindowThreadProcessId(w,out actual)==0 || actual!=pid || !GetWindowRect(w,out r)) return "closed";
        var hit=WindowFromPoint(new Point{X=r.L+(r.R-r.L)/3,Y=r.T+(int)(18*GetDpiForWindow(w)/96)});
        Point cursor; GetCursorPos(out cursor);Rect clip;GetClipCursor(out clip);
        return String.Format("visible={0},enabled={1},minimized={2},foreground={3},titleExposed={4},leftDown={5},bounds={6}/{7}/{8}/{9},foregroundNull={10},cursorAtPlayerCenter={11},last={12},cursorRangeIncludesCenter={13}",
            IsWindowVisible(w),IsWindowEnabled(w),IsIconic(w),GetForegroundWindow()==w,GetAncestor(hit,2)==w,GetAsyncKeyState(1)<0,r.L,r.T,r.R,r.B,
            GetForegroundWindow()==IntPtr.Zero,cursor.X==r.L+(r.R-r.L)/2 && cursor.Y==r.T+(r.B-r.T)/2,activationNote,
            clip.L<=(r.L+r.R)/2 && clip.R>(r.L+r.R)/2 && clip.T<=(r.T+r.B)/2 && clip.B>(r.B+r.T)/2);
    }
    [StructLayout(LayoutKind.Sequential)] struct ScrollInfo {
        public uint Size;public Rect Bar;public int Line,Start,End,Reserved;
        [MarshalAs(UnmanagedType.ByValArray,SizeConst=6)]public uint[] States;
    }
    [DllImport("user32.dll")] static extern bool GetScrollBarInfo(IntPtr w,int id,ref ScrollInfo s);
    public static bool DragShortcutList(IntPtr dialog,int pid) {
        IntPtr list=GetDlgItem(dialog,4102),before,after;
        if(!Owned(dialog,pid) || !Owned(list,pid) || GetForegroundWindow()!=dialog || GetAsyncKeyState(1)<0) return false;
        if(SendMessageTimeout(list,0x18e,IntPtr.Zero,IntPtr.Zero,2,350,out before)==IntPtr.Zero) return false;
        var bar=new ScrollInfo{Size=(uint)Marshal.SizeOf(typeof(ScrollInfo)),States=new uint[6]};
        if(!GetScrollBarInfo(list,-5,ref bar) || bar.End<=bar.Start) return false;
        var p=new Point{X=(bar.Bar.L+bar.Bar.R)/2,Y=bar.Bar.T+(bar.Start+bar.End)/2};
        if(WindowFromPoint(p)!=list || !SetCursorPos(p.X,p.Y) || GetForegroundWindow()!=dialog || WindowFromPoint(p)!=list) return false;
        var down=new[]{new Input{Mouse=new Mouse{Flags=2}}};
        var up=new[]{new Input{Mouse=new Mouse{Flags=4}}};
        if(SendInput(1,down,Marshal.SizeOf(typeof(Input)))!=1) return false;
        try {
            System.Threading.Thread.Sleep(80);
            p.Y=Math.Min(bar.Bar.B-bar.Line-2,p.Y+(bar.Bar.B-bar.Bar.T)/3);
            if(GetForegroundWindow()!=dialog || WindowFromPoint(p)!=list || !SetCursorPos(p.X,p.Y)) return false;
            System.Threading.Thread.Sleep(150);
        } finally {SendInput(1,up,Marshal.SizeOf(typeof(Input)));}
        return SendMessageTimeout(list,0x18e,IntPtr.Zero,IntPtr.Zero,2,350,out after)!=IntPtr.Zero && after.ToInt64()>before.ToInt64();
    }
    public static IntPtr Child(IntPtr main,int pid,string cls) {
        if (!Owned(main,pid)) throw new InvalidOperationException("Player identity changed.");
        IntPtr found=IntPtr.Zero;
        EnumChildWindows(main,delegate(IntPtr w,IntPtr data) {
            if (!Owned(w,pid) || Class(w)!=cls) return true;
            found=w; return false;
        },IntPtr.Zero);
        return found;
    }
    public static IntPtr Popup(int pid,int command) {
        IntPtr found=IntPtr.Zero;
        EnumWindows(delegate(IntPtr w,IntPtr data) {
            if (!Owned(w,pid) || Class(w)!="#32768") return true;
            if (command==0) { found=w;return false; }
            IntPtr menu;
            if (SendMessageTimeout(w,0x1e1,IntPtr.Zero,IntPtr.Zero,2,350,out menu)==IntPtr.Zero) return true;
            for(int i=0;i<GetMenuItemCount(menu);i++) if(GetMenuItemID(menu,i)==command) {found=w;return false;}
            return true;
        },IntPtr.Zero);
        return found;
    }
    public static double MenuRowDip(IntPtr w,int pid,int command) {
        if(!Owned(w,pid)) throw new InvalidOperationException("Menu is no longer available.");
        IntPtr menu;
        if (SendMessageTimeout(w,0x1e1,IntPtr.Zero,IntPtr.Zero,2,350,out menu)!=IntPtr.Zero)
            for(int i=0;i<GetMenuItemCount(menu);i++) {
                Rect r;
                if(GetMenuItemID(menu,i)==command && GetMenuItemRect(IntPtr.Zero,menu,(uint)i,out r))
                    return (r.B-r.T)*96.0/GetDpiForWindow(w);
            }
        throw new InvalidOperationException("Expected menu item unavailable.");
    }
    public static bool Highlighted(IntPtr w,int pid,int command) {
        if(!Owned(w,pid)) return false;
        IntPtr menu;
        if(SendMessageTimeout(w,0x1e1,IntPtr.Zero,IntPtr.Zero,2,350,out menu)==IntPtr.Zero) return false;
        for(int i=0;i<GetMenuItemCount(menu);i++)
            if(GetMenuItemID(menu,i)==command) return (GetMenuState(menu,(uint)i,0x400)&0x80)!=0;
        return false;
    }
    public static bool GroupHighlighted(IntPtr w,int pid,string label) {
        if(!Owned(w,pid)) return false;
        IntPtr menu;
        if(SendMessageTimeout(w,0x1e1,IntPtr.Zero,IntPtr.Zero,2,350,out menu)==IntPtr.Zero) return false;
        for(int i=0;i<GetMenuItemCount(menu);i++) {
            var text=new StringBuilder(96);
            GetMenuString(menu,(uint)i,text,text.Capacity,0x400);
            if(text.ToString()==label) return (GetMenuState(menu,(uint)i,0x400)&0x80)!=0;
        }
        return false;
    }
    public static void PostKey(IntPtr w,int pid,int key) {
        if(!Owned(w,pid) || !PostMessage(w,0x100,(IntPtr)key,(IntPtr)1) ||
            !PostMessage(w,0x101,(IntPtr)key,(IntPtr)unchecked((int)0xc0000001)))
            throw new InvalidOperationException("Keyboard message failed on test surface.");
    }
    public static void FillUrl(IntPtr panel,int pid,string text) {
        IntPtr edit=GetDlgItem(panel,2401), result;
        if(!Owned(edit,pid) || Class(edit)!="Edit" || SendText(edit,12,IntPtr.Zero,text,2,500,out result)==IntPtr.Zero)
            throw new InvalidOperationException("Test URL edit unavailable.");
    }
    public static bool Enabled(IntPtr w,int pid){return Owned(w,pid)&&IsWindowEnabled(w);}
    public static bool ExposedInPlayer(IntPtr main,IntPtr panel,int pid,int id) {
        var r=Bounds(GetDlgItem(panel,id),pid);
        var point=new Point{X=(r.L+r.R)/2,Y=(r.T+r.B)/2};
        return Owned(main,pid) && Owned(panel,pid) && ScreenToClient(main,ref point) &&
            ChildWindowFromPointEx(main,point,1)==panel;
    }
    public static void ControlClick(IntPtr parent,int pid,int id) {
        IntPtr w=GetDlgItem(parent,id), result;
        if(!Owned(w,pid) || !IsWindowEnabled(w) || Class(w)!="Button" ||
            SendMessageTimeout(w,0xf5,IntPtr.Zero,IntPtr.Zero,2,1200,out result)==IntPtr.Zero)
            throw new InvalidOperationException("Enabled button unavailable.");
    }
    public static bool Checked(IntPtr parent,int pid,int id) {
        IntPtr w=GetDlgItem(parent,id), result;
        if(!Owned(w,pid) || SendMessageTimeout(w,0xf0,IntPtr.Zero,IntPtr.Zero,2,500,out result)==IntPtr.Zero)
            throw new InvalidOperationException("Checkbox unavailable.");
        return result==(IntPtr)1;
    }
    public static void OpenContext(IntPtr w,int pid) {
        if(!Owned(w,pid) || Class(w)!="LightweightPlayerWindow" || !PostMessage(w,0x7b,w,(IntPtr)(-1)))
            throw new InvalidOperationException("Context command unavailable.");
    }
    public static bool HighContrast() {
        var c=new Contrast { Size=(uint)Marshal.SizeOf(typeof(Contrast)) };
        if(!SystemParametersInfo(0x42,c.Size,ref c,0)) throw new InvalidOperationException("System contrast state unavailable.");
        return (c.Flags & 1)!=0;
    }
    public static Rect Bounds(IntPtr w,int pid) {
        Rect box;
        if(!Owned(w,pid) || !GetWindowRect(w,out box)) throw new InvalidOperationException("Missing visible test surface.");
        return box;
    }
    public static void Resize(IntPtr w,int pid,int dipWidth) {
        if(!Owned(w,pid) || Class(w)!="LightweightPlayerWindow") throw new InvalidOperationException("Foreign test target.");
        int width=(int)(dipWidth*GetDpiForWindow(w)/96);
        if(!SetWindowPos(w,IntPtr.Zero,0,0,width,width*9/16,0x16)) throw new InvalidOperationException("Player resize failed.");
    }
    public class Paint { public int Width,Height; public double Dark,Pale,Amber; }
    public static Paint Inspect(IntPtr w,int pid,string file) {
        Rect box=Bounds(w,pid);
        int width=box.R-box.L, height=box.B-box.T;
        if(width<12 || height<8 || width>6000 || height>5000) throw new InvalidOperationException("Unexpected capture extent.");
        using(var bitmap=new Bitmap(width,height,PixelFormat.Format32bppRgb)) {
            using(var g=Graphics.FromImage(bitmap)) {
                g.Clear(Color.Fuchsia);
                IntPtr dc=g.GetHdc();
                try {if(!PrintWindow(w,dc,2)) throw new InvalidOperationException("Window paint unavailable.");}
                finally { g.ReleaseHdc(dc); }
            }
            int dark=0,pale=0,amber=0,all=0,missing=0;
            for(int y=2;y<height-2;y+=3) for(int x=2;x<width-2;x+=3) {
                var c=bitmap.GetPixel(x,y); all++;
                if(c.R==255 && c.G==0 && c.B==255) missing++;
                if(c.R<96 && c.G<96 && c.B<96) dark++;
                if(c.R>170 && c.G>170 && c.B>170) pale++;
                if(c.R>145 && c.G>95 && c.R>c.B+62 && c.G>c.B+28) amber++;
            }
            if(all==0 || missing>all/2 || (double)dark/all>.995) throw new InvalidOperationException("The capture did not contain an identifiable painted surface.");
            if(!String.IsNullOrEmpty(file)) bitmap.Save(file,ImageFormat.Png);
            return new Paint{Width=width,Height=height,Dark=Math.Round((double)dark/all,4),
                Pale=Math.Round((double)pale/all,4),Amber=Math.Round((double)amber/all,4)};
        }
    }
}
