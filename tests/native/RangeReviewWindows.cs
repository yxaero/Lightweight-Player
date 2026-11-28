using System;
using System.Globalization;
using System.Runtime.InteropServices;
using System.Text;

// The pixel reader samples only the generated player's owned surface and retains no screen image.
public static class RangeReviewWindows
{
    delegate bool Visit(IntPtr window, IntPtr state);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr parent, Visit visit, IntPtr state);
    [DllImport("user32.dll")] static extern int GetDlgCtrlID(IntPtr window);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out int pid);
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32.dll")] static extern bool IsIconic(IntPtr w);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr window, StringBuilder value, int n);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr window, uint msg, IntPtr wp, StringBuilder lp, uint flags, uint timeout, out IntPtr result);

    public static string FocusState(IntPtr main,int pid) {
        int owner, activeOwner;
        var active=GetForegroundWindow();
        GetWindowThreadProcessId(active,out activeOwner);
        bool own=GetWindowThreadProcessId(main,out owner)!=0 && owner==pid;
        return "owned="+own+" visible="+(own && IsWindowVisible(main))+" minimized="+(own && IsIconic(main))+
            " foreground="+(active==IntPtr.Zero?"none":active==main?"main":activeOwner==pid?"owned window":"another process");
    }

    public static IntPtr SeekRail(IntPtr main,int pid) {
        int owner;
        if (GetWindowThreadProcessId(main,out owner)==0 || owner!=pid)
            throw new InvalidOperationException("The generated player closed.");
        IntPtr found=IntPtr.Zero;
        EnumChildWindows(main,delegate(IntPtr w,IntPtr unused) {
            if (GetDlgCtrlID(w)!=106 || GetWindowThreadProcessId(w,out owner)==0 || owner!=pid) return true;
            var name=new StringBuilder(96);
            if (GetClassName(w,name,name.Capacity)==0 || !name.ToString().Equals("msctls_trackbar32",StringComparison.OrdinalIgnoreCase)) return true;
            found=w;
            return false;
        },IntPtr.Zero);
        return found;
    }
    public static string RangeLabel(IntPtr main,int pid) {
        var w=SeekRail(main,pid);
        var caption=new StringBuilder(256);
        IntPtr result;
        if(w!=IntPtr.Zero && SendMessageTimeout(w,13,(IntPtr)caption.Capacity,caption,2,300,out result)!=IntPtr.Zero)
            return caption.ToString();
        return "";
    }

    // A decoded 1x1 RGB reference per frame comes from an independent ffmpeg software decode.
    public static int Identify(string color,byte[] rgb) {
        if (rgb.Length==0 || rgb.Length%3!=0 || color.Length!=6) return -1;
        int observed=int.Parse(color,NumberStyles.HexNumber,CultureInfo.InvariantCulture);
        int best=int.MaxValue, second=int.MaxValue, selected=-1;
        for (int i=0;i<rgb.Length/3;i++) {
            int r=(observed>>16)-rgb[i*3],g=((observed>>8)&255)-rgb[i*3+1],b=(observed&255)-rgb[i*3+2];
            int distance=r*r+g*g+b*b;
            if (distance<best) {second=best;best=distance;selected=i;}
            else if(distance<second) second=distance;
        }
        return best<=48*48 && second-best>=800 ? selected : -1;
    }
}
