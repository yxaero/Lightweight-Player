using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading.Tasks;
using System.Windows.Automation;

public static class PlayerCloseWindows
{
    private delegate bool WindowCallback(IntPtr window, IntPtr state);

    [DllImport("user32.dll")]
    private static extern bool EnumWindows(WindowCallback callback, IntPtr state);

    [DllImport("user32.dll")]
    private static extern bool EnumChildWindows(IntPtr parent, WindowCallback callback, IntPtr state);

    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern int GetClassName(IntPtr window, StringBuilder name, int capacity);

    [DllImport("user32.dll")]
    private static extern int GetDlgCtrlID(IntPtr window);

    [DllImport("user32.dll")]
    public static extern uint GetWindowThreadProcessId(IntPtr window, out uint processId);

    [DllImport("user32.dll", SetLastError = true)]
    private static extern bool PostMessage(IntPtr window, uint message, IntPtr wParam, IntPtr lParam);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern uint WaitForSingleObject(IntPtr handle, uint timeout);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool GetExitCodeProcess(IntPtr handle, out uint code);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool QueryFullProcessImageName(IntPtr process, uint flags, StringBuilder path, ref int capacity);

    public static string ImagePath(IntPtr process)
    {
        int size = 32768;
        var path = new StringBuilder(size);
        if (!QueryFullProcessImageName(process, 0, path, ref size)) throw new Win32Exception(Marshal.GetLastWin32Error());
        return path.ToString();
    }

    public static string ClassName(IntPtr window)
    {
        var name = new StringBuilder(256);
        GetClassName(window, name, name.Capacity);
        return name.ToString();
    }

    public static bool IsOriginalWindow(IntPtr window, int pid)
    {
        uint actual;
        return GetWindowThreadProcessId(window, out actual) != 0 && actual == pid &&
            ClassName(window) == "LightweightPlayerWindow";
    }

    public static IntPtr MainWindow(int pid)
    {
        var result = IntPtr.Zero;
        EnumWindows(delegate(IntPtr window, IntPtr state) {
            if (!IsOriginalWindow(window, pid)) return true;
            result = window;
            return false;
        }, IntPtr.Zero);
        return result;
    }

    public static IntPtr Control(IntPtr parent, int id)
    {
        var matches = 0;
        var result = IntPtr.Zero;
        EnumChildWindows(parent, delegate(IntPtr window, IntPtr state) {
            if (GetDlgCtrlID(window) == id) { result = window; matches++; }
            return true;
        }, IntPtr.Zero);
        return matches == 1 ? result : IntPtr.Zero;
    }

    public static bool PostClose(IntPtr window)
    {
        return PostMessage(window, 0x0010, IntPtr.Zero, IntPtr.Zero);
    }

    // A stuck accessibility provider must not block the independent deadline observer.
    public static Task InvokeClose(InvokePattern action)
    {
        return Task.Run((Action)action.Invoke);
    }

    public static bool Exited(IntPtr process)
    {
        uint result = WaitForSingleObject(process, 0);
        if (result == 0) return true;
        if (result == 258) return false; // WAIT_TIMEOUT
        throw new Win32Exception(Marshal.GetLastWin32Error());
    }

    public static uint ExitCode(IntPtr process)
    {
        uint result;
        if (!GetExitCodeProcess(process, out result)) throw new Win32Exception(Marshal.GetLastWin32Error());
        return result;
    }
}
