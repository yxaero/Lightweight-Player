using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text;

// Sample only the identified player. Persist glyph coverage and bounds, never a captured image.
public static class TextSubtitlePixels
{
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int L,T,R,B; }
    [StructLayout(LayoutKind.Sequential)] struct PointI { public int X,Y; }
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr w,out Rect r);
    [DllImport("user32.dll")] static extern bool ClientToScreen(IntPtr w,ref PointI p);
    [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(PointI point);
    [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr w,uint flags);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr w,out int pid);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr w,StringBuilder s,int n);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr w,Visitor fn,IntPtr arg);
    delegate bool Visitor(IntPtr w,IntPtr unused);
    [DllImport("user32.dll")] static extern int GetDlgCtrlID(IntPtr w);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr w,uint m,IntPtr wp,IntPtr lp,uint flags,uint ms,out IntPtr answer);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr w,uint m,IntPtr wp,StringBuilder lp,uint flags,uint ms,out IntPtr answer);
    static string Class(IntPtr w){var s=new StringBuilder(96);GetClassName(w,s,s.Capacity);return s.ToString();}
    static void Owned(IntPtr main,int pid){
        int actual;
        if(GetWindowThreadProcessId(main,out actual)==0 || actual!=pid || Class(main)!="LightweightPlayerWindow")throw new InvalidOperationException("The generated player identity changed.");
    }
    public static string[] FilterRows(IntPtr main,int pid,IntPtr dialog){
        Owned(main,pid);int actual;
        if(GetWindowThreadProcessId(dialog,out actual)==0 || actual!=pid || Class(dialog)!="#32770" || GetAncestor(dialog,3)!=main)throw new InvalidOperationException("The subtitle chooser identity changed.");
        IntPtr list=IntPtr.Zero;
        EnumChildWindows(dialog,delegate(IntPtr child,IntPtr u){
            if(Class(child)=="ComboBox" && GetDlgCtrlID(child)==0x470){list=child;return false;}return true;
        },IntPtr.Zero);
        if(list==IntPtr.Zero)throw new InvalidOperationException("The subtitle chooser had no file type control.");
        IntPtr count;if(SendMessageTimeout(list,0x146,IntPtr.Zero,IntPtr.Zero,2,400,out count)==IntPtr.Zero || count.ToInt32()<1 || count.ToInt32()>32)throw new InvalidOperationException("The file type list was unreadable.");
        var rows=new string[count.ToInt32()];
        for(int i=0;i<rows.Length;i++){
            var s=new StringBuilder(2048);IntPtr n;
            if(SendMessageTimeout(list,0x148,(IntPtr)i,s,2,400,out n)==IntPtr.Zero || n.ToInt32()<0 || n.ToInt32()>=s.Capacity)throw new InvalidOperationException("File filter unreadable.");
            rows[i]=s.ToString();
        }
        return rows;
    }
    public sealed class Ink{
        public int Count,Lines;public double Left,Top,Right,Bottom;
        public string Mask;public int Samples;
    }
    public static Ink Scan(IntPtr main,int pid,double left,double top,double right,double bottom,string color){
        Owned(main,pid);Rect r;var origin=new PointI();
        if(GetForegroundWindow()!=main || !GetClientRect(main,out r) || !ClientToScreen(main,ref origin))throw new InvalidOperationException("The generated video is not in front.");
        int w=r.R-r.L,h=r.B-r.T,x0=(int)(w*left),y0=(int)(h*top),sw=(int)(w*right)-x0,sh=(int)(h*bottom)-y0;
        if(sw<4 || sh<4 || sw>6000 || sh>3500)throw new InvalidOperationException("Unexpected player pixel dimensions.");
        int count=0,lines=0,minX=sw,minY=sh,maxX=-1,maxY=-1;uint mask=2166136261;bool previous=false;
        using(var bmp=new Bitmap(sw,sh,PixelFormat.Format32bppRgb)){
            for(int y=0;y<sh;y+=3)for(int x=0;x<sw;x+=3)
                if(GetAncestor(WindowFromPoint(new PointI{X=origin.X+x0+x,Y=origin.Y+y0+y}),2)!=main)throw new InvalidOperationException("The observed glyph region is obscured.");
            using(var g=Graphics.FromImage(bmp))g.CopyFromScreen(origin.X+x0,origin.Y+y0,0,0,bmp.Size,CopyPixelOperation.SourceCopy);
            var bitmap=bmp.LockBits(new Rectangle(0,0,sw,sh),ImageLockMode.ReadOnly,PixelFormat.Format32bppRgb);
            try{
                var row=new int[sw];
                for(int y=0;y<sh;y+=3){
                    Marshal.Copy(IntPtr.Add(bitmap.Scan0,y*bitmap.Stride),row,0,sw);int onRow=0;
                    for(int x=0;x<sw;x+=3){
                        int pixel=row[x],red=(pixel>>16)&255,green=(pixel>>8)&255,blue=pixel&255;
                        bool on=color=="red"?red>=226 && green<78 && blue<78:
                            color=="green"?green>=226 && red<78 && blue<78:red>=232 && green>=232 && blue>=232;
                        mask=unchecked((mask^(on?1u:0u))*16777619);
                        if(!on)continue;
                        ++count;++onRow;minX=Math.Min(minX,x);maxX=Math.Max(maxX,x);minY=Math.Min(minY,y);maxY=Math.Max(maxY,y);
                    }
                    if(onRow>=2 && !previous)++lines;previous=onRow>=2;
                }
            }finally{bmp.UnlockBits(bitmap);}
        }
        if(GetForegroundWindow()!=main)throw new InvalidOperationException("The generated player lost focus during sampling.");
        return new Ink{Count=count,Lines=lines,Left=count>0?(double)(x0+minX)/w:0,Top=count>0?(double)(y0+minY)/h:0,
            Right=count>0?(double)(x0+maxX)/w:0,Bottom=count>0?(double)(y0+maxY)/h:0,Mask=mask.ToString("X8"),Samples=((sw+2)/3)*((sh+2)/3)};
    }
}
