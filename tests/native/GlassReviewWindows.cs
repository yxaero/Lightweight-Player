using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text;

// Uses only a newly launched player and test-generated pictures.
public static class GlassReviewWindows {
    public struct Rect { public int L,T,R,B; }
    public struct Pt { public int X,Y; }
    private delegate bool EnumProc(IntPtr w,IntPtr data);
    [DllImport("user32.dll")] private static extern bool EnumChildWindows(IntPtr w,EnumProc p,IntPtr data);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr w,out int pid);
    [DllImport("user32.dll")] private static extern int GetDlgCtrlID(IntPtr w);
    [DllImport("user32.dll")] private static extern IntPtr GetWindow(IntPtr w,uint direction);
    [DllImport("user32.dll")] private static extern bool GetClientRect(IntPtr w,out Rect r);
    [DllImport("user32.dll")] private static extern bool GetWindowRect(IntPtr w,out Rect r);
    [DllImport("user32.dll")] private static extern bool ClientToScreen(IntPtr w,ref Pt p);
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr w);
    public static bool Visible(IntPtr root,int pid,int id){return IsWindowVisible(Child(root,pid,id));}
    [DllImport("user32.dll")] private static extern IntPtr GetAncestor(IntPtr w,int kind);
    [DllImport("user32.dll")] private static extern IntPtr WindowFromPoint(Pt p);
    [DllImport("user32.dll")] private static extern bool SetCursorPos(int x,int y);
    [DllImport("user32.dll")] private static extern IntPtr GetForegroundWindow();
    [StructLayout(LayoutKind.Sequential)] private struct GuiInfo {
        public int Size;public uint Flags;public IntPtr Active,Focus,Capture,MenuOwner,MoveSize,Caret;public Rect CaretRect;
    }
    [DllImport("user32.dll")] private static extern bool GetGUIThreadInfo(uint thread,ref GuiInfo info);
    public static int FocusedId(IntPtr root,int pid){
        Check(root,pid);int ignored;uint thread=GetWindowThreadProcessId(root,out ignored);
        GuiInfo info=new GuiInfo();info.Size=Marshal.SizeOf(info);
        if(!GetGUIThreadInfo(thread,ref info)||info.Focus==IntPtr.Zero||GetAncestor(info.Focus,2)!=root)return -1;
        return GetDlgCtrlID(info.Focus);
    }
    [DllImport("user32.dll")] private static extern bool SetWindowPos(IntPtr w,IntPtr insert,int x,int y,int cx,int cy,uint flags);
    [DllImport("user32.dll")] private static extern bool RedrawWindow(IntPtr w,IntPtr rect,IntPtr region,uint flags);
    [DllImport("user32.dll")] private static extern IntPtr SendMessageTimeout(IntPtr w,uint msg,IntPtr wp,IntPtr lp,uint flags,uint timeout,out IntPtr result);
    [DllImport("user32.dll")] private static extern bool SystemParametersInfo(uint action,uint param,out Rect r,uint flags);
    [DllImport("dwmapi.dll")] private static extern int DwmGetWindowAttribute(IntPtr w,int id,out int attr,int size);
    [DllImport("dwmapi.dll")] private static extern int DwmFlush();

    static void Check(IntPtr w,int pid) {
        int process; GetWindowThreadProcessId(w,out process);
        if(w==IntPtr.Zero || process!=pid) throw new InvalidOperationException("Glass observer lost its target.");
    }
    static void Msg(IntPtr w,uint msg,IntPtr wp,IntPtr lp) {
        IntPtr result;
        if(SendMessageTimeout(w,msg,wp,lp,2,1200,out result)==IntPtr.Zero)
            throw new InvalidOperationException("Control paint message timed out.");
    }
    public static IntPtr Child(IntPtr root,int pid,int id) {
        Check(root,pid); IntPtr found=IntPtr.Zero;
        EnumChildWindows(root,delegate(IntPtr w,IntPtr d){if(GetDlgCtrlID(w)!=id)return true;
            Check(w,pid);found=w;return false;},IntPtr.Zero);
        if(found==IntPtr.Zero)throw new InvalidOperationException("Missing control "+id);
        return found;
    }
    public static Rectangle Bounds(IntPtr w,int pid) {
        Check(w,pid); Rect r;
        if(!GetWindowRect(w,out r)) throw new InvalidOperationException("Missing bounds.");
        return Rectangle.FromLTRB(r.L,r.T,r.R,r.B);
    }
    public static Rectangle Client(IntPtr w,int pid) {
        Check(w,pid); Rect r; Pt p=new Pt();
        if(!GetClientRect(w,out r)||!ClientToScreen(w,ref p))throw new InvalidOperationException("Missing client.");
        return new Rectangle(p.X,p.Y,r.R,r.B);
    }
    public static void Place(IntPtr root,int pid,int targetWidth) {
        Check(root,pid); Rect r; if(!SystemParametersInfo(48,0,out r,0))throw new InvalidOperationException("No work area.");
        int width=Math.Min(targetWidth,Math.Min(r.R-r.L-40,(r.B-r.T-40)*16/9));
        if(width<500)throw new InvalidOperationException("Screen too small for experiment.");
        int height=width*9/16;
        if(!SetWindowPos(root,new IntPtr(-1),r.L+(r.R-r.L-width)/2,r.T+(r.B-r.T-height)/2,width,height,0x40))
            throw new InvalidOperationException("Could not place the test window.");
    }
    static void CheckVisible(IntPtr root,int pid,Rectangle region) {
        Check(root,pid);
        if(!IsWindowVisible(root))throw new InvalidOperationException("Player is not visible.");
        // Refuse even small foreign windows/popups above the player. This collects no other window content.
        int count=0;
        for(IntPtr w=GetWindow(root,3);w!=IntPtr.Zero;w=GetWindow(w,3)) {
            if(++count>2048)throw new InvalidOperationException("Unstable desktop order.");
            int cloaked;Rect r;
            if(!IsWindowVisible(w)||!GetWindowRect(w,out r)||(DwmGetWindowAttribute(w,14,out cloaked,4)==0 && cloaked!=0))continue;
            if(!Rectangle.Intersect(region,Rectangle.FromLTRB(r.L,r.T,r.R,r.B)).IsEmpty)
                throw new InvalidOperationException("Player region obscured; screenshot refused.");
        }
        for(int i=0;i<3;++i)for(int j=0;j<3;++j){
            Pt p=new Pt{X=region.Left+i*(region.Width-1)/2,Y=region.Top+j*(region.Height-1)/2};
            if(GetAncestor(WindowFromPoint(p),2)!=root)throw new InvalidOperationException("Player bounds not entirely exposed.");
        }
    }
    public static Bitmap Capture(IntPtr root,int pid) {
        Rectangle region=Client(root,pid);
        // A small inset excludes any pixels visible through system-rounded corners.
        region.Inflate(-12,-12);
        DwmFlush();CheckVisible(root,pid,region);
        Bitmap bmp=new Bitmap(region.Width,region.Height,PixelFormat.Format24bppRgb);
        try{
            using(Graphics g=Graphics.FromImage(bmp))g.CopyFromScreen(region.Location,Point.Empty,region.Size);
            CheckVisible(root,pid,region);return bmp;
        } catch {bmp.Dispose();throw;}
    }
    public static int[] Frame(IntPtr root,int pid) {
        Rectangle w=Bounds(root,pid), c=Client(root,pid);
        int color;int hr=DwmGetWindowAttribute(root,34,out color,4);
        // Inspect the straight middle of each edge, where rounded corners cannot expose another window.
        int bright=0,total=0;
        foreach(Rectangle r in new[]{new Rectangle(w.Left+w.Width/3,w.Top,w.Width/3,4),
            new Rectangle(w.Left+w.Width/3,w.Bottom-4,w.Width/3,4),new Rectangle(w.Left,w.Top+w.Height/3,4,w.Height/3),
            new Rectangle(w.Right-4,w.Top+w.Height/3,4,w.Height/3)}){
            CheckVisible(root,pid,r);
            using(var b=new Bitmap(r.Width,r.Height)){
                using(var g=Graphics.FromImage(b))g.CopyFromScreen(r.Location,Point.Empty,r.Size);
                CheckVisible(root,pid,r);
                for(int x=0;x<b.Width;x+=2)for(int y=0;y<b.Height;y+=2){
                    Color sample=b.GetPixel(x,y);total++;if(sample.R>175&&sample.G>175&&sample.B>175)bright++;
                }
            }
        }
        return new int[]{c.Left-w.Left,c.Top-w.Top,w.Right-c.Right,w.Bottom-c.Bottom,bright,total,hr,color};
    }
    public static void Hover(IntPtr root,int pid,int id) {
        IntPtr w=id==0?root:Child(root,pid,id);
        Rectangle r=Bounds(w,pid);
        Pt p=new Pt{X=r.Left+r.Width/2,Y=r.Top+r.Height/2};
        if(GetAncestor(WindowFromPoint(p),2)!=root)throw new InvalidOperationException("Foreign hover target.");
        if(!SetCursorPos(p.X,p.Y))throw new InvalidOperationException("Mouse unavailable.");
    }
    public class Paint { public double Sentinel,Light,Dark;public int Colors;public string Name,Hash;}
    [DllImport("user32.dll",CharSet=CharSet.Unicode)]private static extern int GetWindowText(IntPtr w,StringBuilder text,int count);
    public static Paint ControlPaint(IntPtr root,int pid,int id,bool pressed) {
        IntPtr w=Child(root,pid,id);Rectangle r=Bounds(w,pid);var name=new StringBuilder(512);GetWindowText(w,name,name.Capacity);
        if(pressed)Msg(w,0xF3,new IntPtr(1),IntPtr.Zero);
        try{
            if(!RedrawWindow(w,IntPtr.Zero,IntPtr.Zero,0x185))throw new InvalidOperationException("Child redraw unavailable.");
            DwmFlush();CheckVisible(root,pid,r);
            using(Bitmap b=new Bitmap(r.Width,r.Height)) {
                using(Graphics g=Graphics.FromImage(b)) {
                    // Sample actual compositor output following an independent child redraw. A
                    // raw HDC from this test process would not be valid in the player process.
                    g.CopyFromScreen(r.Location,Point.Empty,r.Size);
                }
                CheckVisible(root,pid,r);
                int sentinel=0,white=0,dark=0,n=0;var colors=new System.Collections.Generic.HashSet<int>();
                for(int y=2;y<r.Height-2;y+=2)for(int x=2;x<r.Width-2;x+=2){
                    Color c=b.GetPixel(x,y);n++;colors.Add(c.ToArgb());
                    if(c.R==255&&c.G==0&&c.B==255)sentinel++;
                    if(c.R>175&&c.G>175&&c.B>175)white++;
                    if(c.R<105&&c.G<105&&c.B<105)dark++;
                }
                if(n==0)throw new InvalidOperationException("Empty control extent.");
                using(var stream=new System.IO.MemoryStream())
                using(var sha=System.Security.Cryptography.SHA256.Create()) {
                    b.Save(stream,ImageFormat.Png);stream.Position=0;
                    return new Paint{Sentinel=(double)sentinel/n,Light=(double)white/n,Dark=(double)dark/n,Colors=colors.Count,
                        Name=name.ToString(),Hash=BitConverter.ToString(sha.ComputeHash(stream)).Replace("-","")};
                }
            }
        }finally{if(pressed)Msg(w,0xF3,IntPtr.Zero,IntPtr.Zero);}
    }
    public static void Scene(string file) {
        // Original synthetic lake at dawn, generated entirely offline. No fonts or external images.
        using(Bitmap b=new Bitmap(1280,720))
        using(Graphics g=Graphics.FromImage(b)) {
            g.SmoothingMode=SmoothingMode.AntiAlias;
            Rectangle full=new Rectangle(0,0,b.Width,b.Height);
            using(var sky=new LinearGradientBrush(full,Color.Black,Color.White,90)){
                sky.InterpolationColors=new ColorBlend{Positions=new float[]{0,.24f,.53f,.63f,1},Colors=new Color[]{Color.FromArgb(40,66,115),Color.FromArgb(115,130,174),Color.FromArgb(252,186,143),Color.FromArgb(250,199,157),Color.FromArgb(53,79,105)}};
                g.FillRectangle(sky,full);
            }
            for(int i=95;i>=1;--i)using(var glow=new SolidBrush(Color.FromArgb(2,255,213,163)))
                g.FillEllipse(glow,845-i*2,305-i*2,i*4,i*4);
            using(var sun=new SolidBrush(Color.FromArgb(255,222,158)))g.FillEllipse(sun,809,269,72,72);
            Color[] mountains={Color.FromArgb(160,146,165),Color.FromArgb(124,125,151),Color.FromArgb(85,107,133),Color.FromArgb(55,83,110)};
            for(int i=0;i<4;i++){
                var p=new System.Collections.Generic.List<PointF>();p.Add(new PointF(0,460));
                for(int x=0;x<=1280;x+=4){
                    double t=x/1280.0;
                    double rolling=38*Math.Sin(t*7+i*1.7)+21*Math.Sin(t*17+i*.9)+7*Math.Sin(t*39+i)+4*Math.Sin(t*92+i);
                    p.Add(new PointF(x,(float)(340+i*27+rolling*(1.15-i*.13))));
                }
                p.Add(new PointF(1280,460));using(var m=new SolidBrush(mountains[i]))g.FillPolygon(m,p.ToArray());
            }
            var lake=new Rectangle(0,457,1280,263);
            using(var water=new LinearGradientBrush(lake,Color.FromArgb(189,174,171),Color.FromArgb(56,87,113),90))g.FillRectangle(water,lake);
            var rand=new Random(26001);
            for(int i=0;i<4400;i++){
                int y=rand.Next(458,720),x=rand.Next(0,1280);double t=(y-457)/263.0;
                bool reflection=Math.Abs(x-845)<(20+90*t)*rand.NextDouble();
                using(var line=new Pen(reflection?Color.FromArgb(68,250,208,153):Color.FromArgb(rand.Next(10,30),172,188,195),1)){
                    g.DrawLine(line,x,y,x+(float)(rand.Next(2,18)*(.35+t)),y);
                }
            }
            b.Save(file,ImageFormat.Png);
        }
    }
}
