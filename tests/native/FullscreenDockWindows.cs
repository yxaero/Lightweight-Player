using System;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows.Forms;

// Only inspect the observer launched by the caller. The solid underlay makes corner
// coverage measurable independently of the user's wallpaper or another application's colors.
public static class FullscreenDockWindows {
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr w,out int pid);
    [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(Point p);
    [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr w,int flag);
    [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr w,IntPtr after,int x,int y,int cx,int cy,uint flags);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr FindWindowEx(IntPtr parent,IntPtr after,string cls,string caption);
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr w,int id);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr w,uint message,IntPtr count,StringBuilder text,uint flags,uint wait,out IntPtr result);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr w,uint message,IntPtr wp,IntPtr lp,uint flags,uint wait,out IntPtr result);
    [DllImport("dwmapi.dll")] static extern int DwmFlush();
    [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr w,int attribute,out int value,int size);
    static void Owned(IntPtr w,int pid) {
        int actual;
        if(w==IntPtr.Zero || GetWindowThreadProcessId(w,out actual)==0 || pid!=actual)
            throw new InvalidOperationException("The selected test window is unavailable.");
    }
    public static int Corners(IntPtr main,int pid) {
        Owned(main,pid);int value;
        if(DwmGetWindowAttribute(main,33,out value,4)!=0)throw new InvalidOperationException("DWM corner preference is unavailable.");
        return value;
    }
    sealed class Underlay : Form {
        protected override bool ShowWithoutActivation { get { return true; } }
        protected override CreateParams CreateParams { get { var p=base.CreateParams;p.ExStyle|=0x08000080;return p; } }
    }
    public static int[] ExposedCorners(IntPtr main,int pid,Rectangle monitor) {
        Owned(main,pid);
        if(GetForegroundWindow()!=main)throw new InvalidOperationException("Test player lost foreground.");
        Point[] points={new Point(monitor.Left,monitor.Top),new Point(monitor.Right-1,monitor.Top),new Point(monitor.Left,monitor.Bottom-1),new Point(monitor.Right-1,monitor.Bottom-1)};
        using(var form=new Underlay()){
            form.FormBorderStyle=FormBorderStyle.None;form.ShowInTaskbar=false;form.StartPosition=FormStartPosition.Manual;
            form.Bounds=monitor;form.BackColor=Color.Magenta;form.Show();
            if(!SetWindowPos(form.Handle,main,monitor.X,monitor.Y,monitor.Width,monitor.Height,0x10))throw new InvalidOperationException("Could not position solid test background.");
            int[] count=new int[4];
            foreach(Color color in new[]{Color.Magenta,Color.Lime}){
                form.BackColor=color;form.Refresh();Application.DoEvents();DwmFlush();System.Threading.Thread.Sleep(90);
                if(GetForegroundWindow()!=main)throw new InvalidOperationException("Foreground changed while sampling.");
                for(int i=0;i<4;i++)using(var sample=new Bitmap(1,1)){
                    using(var g=Graphics.FromImage(sample))g.CopyFromScreen(points[i],Point.Empty,sample.Size);
                    Color c=sample.GetPixel(0,0);
                    if(Math.Abs(c.R-color.R)+Math.Abs(c.G-color.G)+Math.Abs(c.B-color.B)<50)count[i]++;
                }
            }
            return count;
        }
    }
    public static bool[] PlayerCorners(IntPtr main,int pid,Rectangle r){
        Owned(main,pid);
        return Array.ConvertAll(new[]{new Point(r.Left,r.Top),new Point(r.Right-1,r.Top),new Point(r.Left,r.Bottom-1),new Point(r.Right-1,r.Bottom-1)},p=>GetAncestor(WindowFromPoint(p),2)==main);
    }
    public static IntPtr Panel(IntPtr main,int pid) {
        Owned(main,pid);
        IntPtr p=FindWindowEx(main,IntPtr.Zero,"LightweightPlayerSpeed",null);
        if(p!=IntPtr.Zero && IsWindowVisible(p)){Owned(p,pid);return p;}
        return IntPtr.Zero;
    }
    public static string Name(IntPtr w,int pid) {
        Owned(w,pid);var text=new StringBuilder(160);IntPtr n;
        if(SendMessageTimeout(w,13,(IntPtr)text.Capacity,text,2,400,out n)==IntPtr.Zero)throw new InvalidOperationException("Test control timed out.");
        return text.ToString();
    }
    public static int SliderValue(IntPtr w,int pid){
        Owned(w,pid);IntPtr value;
        if(SendMessageTimeout(w,0x400,IntPtr.Zero,IntPtr.Zero,2,400,out value)==IntPtr.Zero)throw new InvalidOperationException("Slider timed out.");
        return value.ToInt32();
    }
    public static int[] Thumb(string file,Rectangle dock,Rectangle volume) {
        using(var bitmap=new Bitmap(file)){
            int y=volume.Top+volume.Height/2-dock.Top-2;
            int left=bitmap.Width,right=-1;
            for(int x=Math.Max(0,volume.Left-dock.Left-2);x<bitmap.Width;x++){
                Color c=bitmap.GetPixel(x,y);
                if(Math.Min(c.R,Math.Min(c.G,c.B))>190){left=Math.Min(x,left);right=x;}
            }
            if(right<left)throw new InvalidOperationException("Maximum-volume thumb has no visible body.");
            int mid=(left+right)/2,top=y,bottom=y;
            for(int row=Math.Max(0,y-30);row<Math.Min(bitmap.Height,y+31);row++){
                Color c=bitmap.GetPixel(mid,row);
                if(Math.Min(c.R,Math.Min(c.G,c.B))>190){top=Math.Min(top,row);bottom=Math.Max(bottom,row);}
            }
            return new[]{right-left+1,bottom-top+1,bitmap.Width-right-1+2};
        }
    }
    static void Check(IntPtr main,int pid,Rectangle r) {
        Owned(main,pid);
        if(GetForegroundWindow()!=main)throw new InvalidOperationException("Test player lost foreground during capture.");
        for(int y=r.Top;y<r.Bottom;y+=4)for(int x=r.Left;x<r.Right;x+=4)
            if(GetAncestor(WindowFromPoint(new Point(x,y)),2)!=main)throw new InvalidOperationException("Test crop is not fully covered by the player.");
    }
    static int Distance(Color a,Color b){return Math.Abs(a.R-b.R)+Math.Abs(a.G-b.G)+Math.Abs(a.B-b.B);}
    public static int[] Clocks(string before,string after,int hitBottom,int dpi) {
        using(var first=new Bitmap(before))using(var second=new Bitmap(after)){
            if(first.Size!=second.Size)throw new InvalidOperationException("Two clock captures require the same dock extent.");
            int[] counts=new int[4];double scale=dpi/96.0;int top=hitBottom-2;
            for(int side=0;side<2;side++)for(int y=top;y<Math.Min(first.Height,top+(int)(15*scale));y++)
                for(int offset=(int)(10*scale);offset<(int)(77*scale);offset++){
                    int x=side==0?offset:first.Width-1-offset;
                    Color a=first.GetPixel(x,y),b=second.GetPixel(x,y);
                    if(Math.Min(a.R,Math.Min(a.G,a.B))>105 || Math.Min(b.R,Math.Min(b.G,b.B))>105)
                        counts[side]++;
                    if(Distance(a,b)>64)counts[side+2]++;
                }
            return counts;
        }
    }
    public static int[] Rail(IntPtr main,int pid,Rectangle dock,Rectangle hit,int dpi,string file){
        // Inset slightly so rounded outer corners can only show the generated player.
        Rectangle area=dock;area.Inflate(-2,-2);
        Check(main,pid,area);DwmFlush();
        using(var bitmap=new Bitmap(area.Width,area.Height)){
            using(var g=Graphics.FromImage(bitmap))g.CopyFromScreen(area.Location,Point.Empty,area.Size);
            Check(main,pid,area);
            int y=hit.Top+hit.Height/2-area.Top;
            int reference=Math.Max(4,(int)Math.Round(dpi*4.0/96));
            int lo=bitmap.Width,hi=-1,streak=0;
            // At the rail's horizontal centerline the line contrasts with the same x
            // directly above. Require a sustained run to discard isolated glyph strokes.
            int margin=(int)Math.Ceiling(dpi*5.0/96);
            for(int x=Math.Max(0,hit.Left-area.Left-margin);x<Math.Min(bitmap.Width,hit.Right-area.Left+margin);x++){
                bool ink=Distance(bitmap.GetPixel(x,y),bitmap.GetPixel(x,y-reference))>24;
                streak=ink?streak+1:0;
                if(streak>=Math.Max(8,(int)Math.Round(dpi*7.0/96))){lo=Math.Min(lo,x-streak+1);hi=x;}
            }
            if(!String.IsNullOrEmpty(file))bitmap.Save(file,System.Drawing.Imaging.ImageFormat.Png);
            return new[]{lo+area.Left-dock.Left,dock.Right-(hi+area.Left+1)};
        }
    }
}
