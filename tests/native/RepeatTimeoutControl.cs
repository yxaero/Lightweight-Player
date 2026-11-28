using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Drawing;
using System.Drawing.Imaging;
using System.IO;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;

// Hold only the staged playback child launched for this synthetic-video observation.
// Releasing our thread handles removes exactly the suspend count that we acquired.
public sealed class RepeatTimeoutControl : IDisposable
{
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern SafeWaitHandle OpenThread(uint access, bool inherit, int threadId);
    [DllImport("kernel32.dll")]
    private static extern uint GetProcessIdOfThread(SafeWaitHandle thread);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern uint SuspendThread(SafeWaitHandle thread);
    [DllImport("kernel32.dll")]
    private static extern uint ResumeThread(SafeWaitHandle thread);
    [DllImport("user32.dll")]
    private static extern bool GetClientRect(IntPtr window, out RectangleBounds bounds);
    [DllImport("user32.dll")]
    private static extern bool PrintWindow(IntPtr window, IntPtr target, uint flags);
    [StructLayout(LayoutKind.Sequential)]
    private struct RectangleBounds { public int Left, Top, Right, Bottom; }

    private readonly List<SafeWaitHandle> held = new List<SafeWaitHandle>();
    private RepeatTimeoutControl() {}

    public static RepeatTimeoutControl PauseChild(IntPtr window, Process player, Process child)
    {
        var children = SeekPreviewWindows.PlaybackChildren(window, player.Id);
        var expected = Path.Combine(Path.GetDirectoryName(player.MainModule.FileName), "runtime", "mpv.exe");
        if (children.Length != 1 || children[0] != child.Id || child.HasExited ||
            !player.StartInfo.Arguments.EndsWith("repeat-colors.mp4\"", StringComparison.OrdinalIgnoreCase) ||
            !String.Equals(child.MainModule.FileName, expected, StringComparison.OrdinalIgnoreCase))
            throw new InvalidOperationException("The generated player's staged child could not be verified.");

        var control = new RepeatTimeoutControl();
        try
        {
            foreach (ProcessThread thread in child.Threads)
            {
                var handle = OpenThread(0x0802, false, thread.Id); // QUERY_LIMITED_INFORMATION | SUSPEND_RESUME
                if (handle.IsInvalid || GetProcessIdOfThread(handle) != child.Id || SuspendThread(handle) == UInt32.MaxValue)
                {
                    int error = Marshal.GetLastWin32Error();
                    handle.Dispose();
                    throw new Win32Exception(error, "Could not hold the verified playback thread.");
                }
                control.held.Add(handle);
            }
            if (control.held.Count == 0) throw new InvalidOperationException("The test child has no threads.");
            return control;
        }
        catch { control.Dispose(); throw; }
    }
    public void Dispose()
    {
        foreach (var handle in held) { ResumeThread(handle); handle.Dispose(); }
        held.Clear();
    }

    public static void CaptureFailureMessage(IntPtr window, Process player, string png)
    {
        // Print just this process's generated player client. No desktop pixels are read.
        if (SeekPreviewWindows.PlaybackChildren(window, player.Id).Length != 0 ||
            !player.StartInfo.Arguments.EndsWith("repeat-colors.mp4\"", StringComparison.OrdinalIgnoreCase))
            throw new InvalidOperationException("The generated timeout player's helper is still present.");
        RectangleBounds r;
        if (!GetClientRect(window, out r) || r.Right < 200 || r.Bottom < 100 ||
            r.Right > 12000 || r.Bottom > 8000)
            throw new InvalidOperationException("Unexpected test window bounds.");
        using (var image = new Bitmap(r.Right, r.Bottom))
        {
            using (var g = Graphics.FromImage(image))
            {
                var dc = g.GetHdc();
                try { if (!PrintWindow(window, dc, 3)) throw new InvalidOperationException("Player client could not be printed."); }
                finally { g.ReleaseHdc(dc); }
            }
            image.Save(png, ImageFormat.Png);
        }
    }
}
