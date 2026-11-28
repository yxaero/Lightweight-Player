using System;
using System.ComponentModel;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

// Inspect and operate controls owned by the generated player only.
public static class CaptionGuidanceWindows {
    [StructLayout(LayoutKind.Sequential)] struct Pt {public int X,Y;}
    [StructLayout(LayoutKind.Sequential)] struct Rect {public int L,T,R,B;}
    [StructLayout(LayoutKind.Sequential)] struct Gui {public int Size,Flags;public IntPtr Active,Focus,Capture,Menu,Move,Caret;public Rect CaretBox;}
    [StructLayout(LayoutKind.Sequential)] struct Mouse {public int X,Y;public uint Data,Flags,Time;public IntPtr Extra;}
    [StructLayout(LayoutKind.Sequential)] struct Key {public ushort Vk,Scan;public uint Flags,Time;public IntPtr Extra;}
    [StructLayout(LayoutKind.Explicit)] struct Events {[FieldOffset(0)]public Mouse Mouse;[FieldOffset(0)]public Key Key;}
    [StructLayout(LayoutKind.Sequential)] struct Input {public uint Kind;public Events Data;}
    delegate bool Visit(IntPtr w,IntPtr data);
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr w,out int pid);
    [DllImport("user32.dll")] static extern bool GetGUIThreadInfo(uint thread,ref Gui gui);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr FindWindowEx(IntPtr w,IntPtr after,string cls,string name);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr w,StringBuilder name,int size);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr w,out Rect rect);
    [DllImport("user32.dll")] static extern bool EnumWindows(Visit fn,IntPtr data);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr w,Visit fn,IntPtr data);
    [DllImport("user32.dll")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32.dll")] static extern uint GetMenuItemID(IntPtr menu,int pos);
    [DllImport("user32.dll")] static extern uint GetMenuState(IntPtr menu,uint item,uint flags);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetMenuString(IntPtr menu,uint item,StringBuilder label,int size,uint flags);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr w,uint msg,IntPtr wp,IntPtr lp,uint flags,uint timeout,out IntPtr result);
    [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr w,uint flag);
    [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(Pt pt);
    [DllImport("user32.dll")] static extern bool SetCursorPos(int x,int y);
    [DllImport("user32.dll")] static extern short GetAsyncKeyState(int key);
    [DllImport("user32.dll")] static extern uint SendInput(uint count,Input[] input,int size);
    [DllImport("user32.dll")] static extern int GetWindowLong(IntPtr w,int index);
    [DllImport("user32.dll")] static extern uint GetDpiForWindow(IntPtr w);
    [DllImport("user32.dll")] static extern int GetDlgCtrlID(IntPtr w);
    [DllImport("user32.dll")] static extern IntPtr GetDC(IntPtr w);
    [DllImport("user32.dll")] static extern int ReleaseDC(IntPtr w,IntPtr dc);
    [DllImport("gdi32.dll")] static extern uint GetPixel(IntPtr dc,int x,int y);
    static string Class(IntPtr w){var s=new StringBuilder(100);GetClassName(w,s,s.Capacity);return s.ToString();}
    static uint Verify(IntPtr main,int pid){
        int actual;uint thread=GetWindowThreadProcessId(main,out actual);
        if(thread==0 || actual!=pid || Class(main)!="LightweightPlayerWindow" || GetForegroundWindow()!=main)throw new InvalidOperationException("The generated player lost foreground ownership.");
        return thread;
    }
    static IntPtr Guide(IntPtr main){return FindWindowEx(main,IntPtr.Zero,"LightweightPlayerInspector","Windows Live Captions");}
    static IntPtr Button(IntPtr main,bool menu){
        var parent=menu?FindWindowEx(main,IntPtr.Zero,"LightweightPlayerChrome","Title bar"):Guide(main);
        return parent==IntPtr.Zero?IntPtr.Zero:FindWindowEx(parent,IntPtr.Zero,"Button",menu?"Player menu":"Close guidance");
    }
    static IntPtr Focus(IntPtr main,int pid){var g=new Gui{Size=Marshal.SizeOf(typeof(Gui))};if(!GetGUIThreadInfo(Verify(main,pid),ref g))throw new Win32Exception();return g.Focus;}
    public static string Focused(IntPtr main,int pid){
        var focus=Focus(main,pid);if(focus==IntPtr.Zero)return "none";if(focus==main)return "surface";
        if(focus==Button(main,true) && IsWindowVisible(focus))return "menu";
        if(focus==Button(main,false) && IsWindowVisible(focus))return "close";
        var w=Guide(main);if(w!=IntPtr.Zero && focus==FindWindowEx(w,IntPtr.Zero,"Edit",null) && IsWindowVisible(focus))return "guide";
        return "other";
    }
    public static bool Bounded(IntPtr main,int pid){
        Verify(main,pid);var w=Guide(main);Rect box,p;var edit=w==IntPtr.Zero?IntPtr.Zero:FindWindowEx(w,IntPtr.Zero,"Edit",null);
        return w!=IntPtr.Zero && edit!=IntPtr.Zero && (GetWindowLong(edit,-16)&0x800)!=0 && IsWindowVisible(w) &&
            IsWindowVisible(edit) && IsWindowVisible(Button(main,false)) && GetWindowRect(w,out box) && GetWindowRect(main,out p) &&
            box.L>=p.L && box.T>=p.T && box.R<=p.R && box.B<=p.B && box.R>box.L && box.B>box.T;
    }
    public static int Highlight(IntPtr main,int pid,string prefix){
        Verify(main,pid);int answer=0;
        EnumWindows(delegate(IntPtr w,IntPtr ignored){
            int actual;GetWindowThreadProcessId(w,out actual);if(actual!=pid || !IsWindowVisible(w) || Class(w)!="#32768")return true;
            IntPtr menu;if(SendMessageTimeout(w,0x1e1,IntPtr.Zero,IntPtr.Zero,2,400,out menu)==IntPtr.Zero)return true;
            for(int i=0;i<GetMenuItemCount(menu);i++){
                var s=new StringBuilder(256);GetMenuString(menu,(uint)i,s,s.Capacity,0x400);
                if(s.ToString().StartsWith(prefix,StringComparison.OrdinalIgnoreCase))answer=Math.Max(answer,(GetMenuState(menu,(uint)i,0x400)&128)!=0?2:1);
            }
            return true;
        },IntPtr.Zero);return answer;
    }
    public static void Click(IntPtr main,int pid,bool menu){
        Verify(main,pid);if(GetAsyncKeyState(1)<0)throw new InvalidOperationException("A pointer button is already held.");
        var button=Button(main,menu);Rect r,player;
        if(button==IntPtr.Zero || !GetWindowRect(main,out player))throw new InvalidOperationException("The requested native player button is missing.");
        if(menu && !IsWindowVisible(button)){
            var edge=new Pt{X=player.L+(player.R-player.L)/4,Y=player.T+6};
            if(GetAncestor(WindowFromPoint(edge),2)!=main || !SetCursorPos(edge.X,edge.Y))throw new InvalidOperationException("The player's title area is obscured.");
            for(int i=0;i<30 && !IsWindowVisible(button);i++)Thread.Sleep(30);
        }
        if(!IsWindowVisible(button) || !GetWindowRect(button,out r))throw new InvalidOperationException("The requested native player button is hidden.");
        var pt=new Pt{X=(r.L+r.R)/2,Y=(r.T+r.B)/2};
        if(WindowFromPoint(pt)!=button || !SetCursorPos(pt.X,pt.Y) || WindowFromPoint(pt)!=button)throw new InvalidOperationException("The native player button is obscured.");
        var input=new[]{new Input{Data=new Events{Mouse=new Mouse{Flags=2}}},new Input{Data=new Events{Mouse=new Mouse{Flags=4}}}};
        if(SendInput(2,input,Marshal.SizeOf(typeof(Input)))!=2)throw new Win32Exception();
    }
    public static string FocusPixels(IntPtr main,int pid){
        Verify(main,pid);var button=Button(main,false);Rect r;
        if(button==IntPtr.Zero || !GetWindowRect(button,out r) || !IsWindowVisible(button))throw new InvalidOperationException("The native Close guidance control is unavailable.");
        int w=r.R-r.L,h=r.B-r.T;uint hash=2166136261;
        using(var image=new Bitmap(w,h)){
            for(int y=2;y<h-2;y+=3)for(int x=2;x<w-2;x+=3)if(WindowFromPoint(new Pt{X=r.L+x,Y=r.T+y})!=button)throw new InvalidOperationException("The focus readback surface is obscured.");
            using(var g=Graphics.FromImage(image))g.CopyFromScreen(r.L,r.T,0,0,image.Size);
            for(int y=2;y<h-2;y++)for(int x=2;x<w-2;x++)hash=unchecked((hash^(uint)image.GetPixel(x,y).ToArgb())*16777619);
        }return hash.ToString("X8");
    }
    public static string PictureRGB(IntPtr main,int pid){
        Verify(main,pid);Rect r;if(!GetWindowRect(main,out r))throw new Win32Exception();
        var pt=new Pt{X=r.L+(int)((r.R-r.L)*.85),Y=r.T+(int)((r.B-r.T)*.49)};
        var guide=Guide(main);Rect g;
        if(guide!=IntPtr.Zero && IsWindowVisible(guide) && GetWindowRect(guide,out g) && pt.X>=g.L && pt.X<g.R && pt.Y>=g.T && pt.Y<g.B)
            throw new InvalidOperationException("The guide covers the generated marker point.");
        if(GetAncestor(WindowFromPoint(pt),2)!=main)throw new InvalidOperationException("The generated video marker is obscured.");
        var dc=GetDC(IntPtr.Zero);try{uint c=GetPixel(dc,pt.X,pt.Y);if(c==0xffffffff)throw new Win32Exception();return (c&255).ToString("X2")+((c>>8)&255).ToString("X2")+((c>>16)&255).ToString("X2");}finally{ReleaseDC(IntPtr.Zero,dc);}
    }
    static bool[,] Ink(Bitmap image){
        int peak=0,low=255;
        for(int y=0;y<image.Height;y+=2)for(int x=0;x<image.Width;x+=2){int v=image.GetPixel(x,y).G;peak=Math.Max(peak,v);low=Math.Min(low,v);}
        int threshold=low+(int)((peak-low)*.53),l=image.Width,t=image.Height,r=0,b=0;
        if(peak-low<30)throw new InvalidOperationException("The generated caption area has no text contrast.");
        for(int y=0;y<image.Height;y++)for(int x=0;x<image.Width;x++)if(image.GetPixel(x,y).G>threshold){l=Math.Min(l,x);t=Math.Min(t,y);r=Math.Max(r,x);b=Math.Max(b,y);}
        if(r<=l || b<=t)throw new InvalidOperationException("The generated caption area has no text.");
        var mask=new bool[r-l+1,b-t+1];for(int y=t;y<=b;y++)for(int x=l;x<=r;x++)mask[x-l,y-t]=image.GetPixel(x,y).G>threshold;return mask;
    }
    static bool Near(bool[,] mask,int x,int y){
        for(int dy=-1;dy<=1;dy++)for(int dx=-1;dx<=1;dx++){int u=x+dx,v=y+dy;if(u>=0 && v>=0 && u<mask.GetLength(0) && v<mask.GetLength(1) && mask[u,v])return true;}
        return false;
    }
    public sealed class Words {public double Similarity,OnePixelFScore;public int ActualW,ActualH,ExpectedW,ExpectedH;}
    public static Words EmptyWords(IntPtr main,int pid,string expected,string privateImage){
        Verify(main,pid);IntPtr open=IntPtr.Zero;
        EnumChildWindows(main,delegate(IntPtr w,IntPtr u){if(Class(w)=="Button" && GetDlgCtrlID(w)==101 && IsWindowVisible(w)){open=w;return false;}return true;},IntPtr.Zero);
        Rect b,player;if(open==IntPtr.Zero || !GetWindowRect(open,out b) || !GetWindowRect(main,out player))throw new InvalidOperationException("The empty-view Open button was unavailable.");
        float dpi=GetDpiForWindow(main)/96f;
        int width=Math.Min((int)(400*dpi),player.R-player.L-10),height=(int)Math.Ceiling(41*dpi);
        int x0=(player.L+player.R-width)/2,y0=b.B+(int)(2*dpi);
        using(var screen=new Bitmap(width,height))using(var reference=new Bitmap(width,height)){
            for(int y=1;y<height;y+=3)for(int x=1;x<width;x+=3)if(GetAncestor(WindowFromPoint(new Pt{X=x0+x,Y=y0+y}),2)!=main)throw new InvalidOperationException("The empty-view text is obscured.");
            using(var g=Graphics.FromImage(screen))g.CopyFromScreen(x0,y0,0,0,screen.Size);
            using(var g=Graphics.FromImage(reference))using(var format=(StringFormat)StringFormat.GenericTypographic.Clone())
            using(var face=new Font("Segoe UI",13f,FontStyle.Regular,GraphicsUnit.Pixel)){
                g.Clear(Color.Black);g.PageUnit=GraphicsUnit.Pixel;g.ScaleTransform(dpi,dpi);g.TextRenderingHint=System.Drawing.Text.TextRenderingHint.ClearTypeGridFit;
                format.Alignment=StringAlignment.Center;format.LineAlignment=StringAlignment.Center;format.FormatFlags=StringFormatFlags.NoWrap;
                g.DrawString(expected,face,Brushes.White,new RectangleF(0,4,width/dpi,34),format);
            }
            var a=Ink(screen);var e=Ink(reference);int aw=a.GetLength(0),ah=a.GetLength(1),ew=e.GetLength(0),eh=e.GetLength(1);double best=0,soft=0;
            if(Math.Abs(aw-ew)<7 && Math.Abs(ah-eh)<5){
                for(int dy=-2;dy<=2;dy++)for(int dx=-2;dx<=2;dx++){
                    int shared=0,combined=0,ai=0,ei=0,matchedA=0,matchedE=0;
                    for(int y=-2;y<Math.Max(eh,ah)+2;y++)for(int x=-2;x<Math.Max(ew,aw)+2;x++){
                        bool actual=x>=0 && x<aw && y>=0 && y<ah && a[x,y];
                        int u=x+dx,v=y+dy;bool want=u>=0 && u<ew && v>=0 && v<eh && e[u,v];
                        if(actual&&want)++shared;if(actual||want)++combined;
                        if(actual){++ai;if(Near(e,u,v))++matchedA;}if(want){++ei;if(Near(a,x,y))++matchedE;}
                    }
                    if(combined>0)best=Math.Max(best,(double)shared/combined);
                    if(matchedA>0 && matchedE>0){double precision=(double)matchedA/ai,recall=(double)matchedE/ei;soft=Math.Max(soft,2*precision*recall/(precision+recall));}
                }
            }
            if(!String.IsNullOrEmpty(privateImage))screen.Save(privateImage,System.Drawing.Imaging.ImageFormat.Png);
            return new Words{Similarity=best,OnePixelFScore=soft,ActualW=aw,ActualH=ah,ExpectedW=ew,ExpectedH=eh};
        }
    }
    public static void Reserved(IntPtr main,int pid,char letter){
        Verify(main,pid);if(letter!='C' && letter!='B' && letter!='T')throw new ArgumentOutOfRangeException("letter");
        foreach(int k in new[]{16,17,18,91,92})if(GetAsyncKeyState(k)<0)throw new InvalidOperationException("A modifier key is held.");
        ushort[] keys={18,letter,letter,18};var data=new Input[keys.Length];
        for(int i=0;i<keys.Length;i++)data[i]=new Input{Kind=1,Data=new Events{Key=new Key{Vk=keys[i],Flags=i<2?0u:2u}}};
        if(SendInput(4,data,Marshal.SizeOf(typeof(Input)))!=4)throw new Win32Exception();
    }
}
