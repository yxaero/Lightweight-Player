using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;

// Measurements on an isolated player capture. Avoid screen-wide capture or desktop sampling.
public static class SmoothReviewPixels {
    [DllImport("user32.dll")] public static extern IntPtr GetParent(IntPtr child);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] private static extern IntPtr FindWindowEx(IntPtr parent,IntPtr after,string cls,string title);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] private static extern IntPtr SendMessageTimeout(IntPtr w,uint m,IntPtr wp,System.Text.StringBuilder lp,uint flags,uint ms,out IntPtr result);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr w);
    public static IntPtr SpeedBadge(IntPtr parent) {
        IntPtr child=IntPtr.Zero,result;
        while((child=FindWindowEx(parent,child,null,null))!=IntPtr.Zero) {
            var cls=new System.Text.StringBuilder(64);
            if(GetClassName(child,cls,cls.Capacity)==0) continue;
            string name=cls.ToString();
            if(!String.Equals(name,"Button",StringComparison.OrdinalIgnoreCase) &&
               !String.Equals(name,"Static",StringComparison.OrdinalIgnoreCase)) continue;
            var caption=new System.Text.StringBuilder(128);
            if(SendMessageTimeout(child,13,(IntPtr)caption.Capacity,caption,2,300,out result)!=IntPtr.Zero &&
               caption.ToString().StartsWith("Playback speed",StringComparison.Ordinal)) return child;
        }
        return IntPtr.Zero;
    }
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] private static extern int GetClassName(IntPtr window,System.Text.StringBuilder name,int limit);
    public class Edge {
        public int IntermediatePixels, Levels, DarkPixels, LightPixels, Width, Height;
    }
    public static Bitmap Crop(Bitmap player, Rectangle screenClient, Rectangle target) {
        Rectangle r = new Rectangle(target.X - screenClient.X - 12, target.Y - screenClient.Y - 12, target.Width, target.Height);
        if (!new Rectangle(Point.Empty, player.Size).Contains(r)) throw new InvalidOperationException("Target falls outside isolated player capture.");
        return player.Clone(r, PixelFormat.Format24bppRgb);
    }
    public static Edge Checkmark(Bitmap control, string file) {
        // Find the solid amber checkbox independently from focus rings, labels and padding.
        int w = Math.Min(control.Width, control.Height), h = control.Height;
        bool[,] amber = new bool[w,h];
        for (int y=0;y<h;y++) for (int x=0;x<w;x++) {
            Color c=control.GetPixel(x,y);
            amber[x,y]=c.R>=180 && c.R-c.G>=20 && c.G-c.B>=26;
        }
        int largest=0;
        Rectangle box=Rectangle.Empty;
        for (int y=0;y<h;y++) for (int x=0;x<w;x++) {
            if (!amber[x,y]) continue;
            var queue=new Queue<Point>();
            queue.Enqueue(new Point(x,y)); amber[x,y]=false;
            int left=x,right=x,top=y,bottom=y,area=0;
            while(queue.Count>0) {
                Point p=queue.Dequeue(); area++;
                left=Math.Min(left,p.X);right=Math.Max(right,p.X);top=Math.Min(top,p.Y);bottom=Math.Max(bottom,p.Y);
                foreach(Point n in new[]{new Point(p.X-1,p.Y),new Point(p.X+1,p.Y),new Point(p.X,p.Y-1),new Point(p.X,p.Y+1)}) {
                    if(n.X>=0 && n.X<w && n.Y>=0 && n.Y<h && amber[n.X,n.Y]){amber[n.X,n.Y]=false;queue.Enqueue(n);}
                }
            }
            if (area>largest && Math.Abs((right-left)-(bottom-top))<=2) {
                largest=area;box=Rectangle.FromLTRB(left,top,right+1,bottom+1);
            }
        }
        if (largest<30 || box.Width<8) throw new InvalidOperationException("Checked amber square unavailable.");
        using (Bitmap crop = control.Clone(box, PixelFormat.Format24bppRgb)) {
            crop.Save(file, ImageFormat.Png);
            var levels = new HashSet<int>();
            var e = new Edge { Width = crop.Width, Height = crop.Height };
            for (int y = crop.Height / 4; y < 3 * crop.Height / 4; ++y) {
                for (int x = crop.Width / 7; x < 6 * crop.Width / 7; ++x) {
                    int red = crop.GetPixel(x,y).R;
                    if (red < 48) e.DarkPixels++;
                    else if (red > 222) e.LightPixels++;
                    else if (red >= 56 && red <= 207) { e.IntermediatePixels++; levels.Add(red); }
                }
            }
            e.Levels = levels.Count;
            if (e.DarkPixels < 5 || e.LightPixels < 5) throw new InvalidOperationException("Checkmark interior or fill missing.");
            return e;
        }
    }
    public static Edge Dock(Bitmap player, Rectangle client, Rectangle dock, int dpi, string file) {
        int span = Math.Min(Math.Min(dock.Width / 3, dock.Height / 2), (int)Math.Ceiling(dpi * .26));
        var sample = new Rectangle(dock.Left-2, dock.Top-2, span+3, span+3);
        using (Bitmap b = Crop(player, client, sample)) {
            b.Save(file, ImageFormat.Png);
            var levels = new HashSet<int>();
            var e = new Edge {Width = b.Width, Height = b.Height};
            for (int y = 0; y < b.Height; ++y) {
                Color source=b.GetPixel(0,y), body=b.GetPixel(b.Width-1,y);
                int sourceChroma=source.G-source.R, bodyChroma=body.G-body.R, range=sourceChroma-bodyChroma;
                if (range < 90) continue;
                for (int x = 1; x < b.Width; ++x) {
                    Color c=b.GetPixel(x,y); int chroma=c.G-c.R;
                    double t=(double)(chroma-bodyChroma)/range;
                    if (t<.1) e.DarkPixels++;
                    if (t>.9) e.LightPixels++;
                    if (t>=.2 && t<=.8) {e.IntermediatePixels++; levels.Add(chroma);}
                }
            }
            e.Levels=levels.Count;
            if (e.DarkPixels<5 || e.LightPixels<5) throw new InvalidOperationException("Dock curve or clear source missing.");
            return e;
        }
    }
}
