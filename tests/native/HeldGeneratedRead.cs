using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading;
using Microsoft.Win32.SafeHandles;

// A local exclusive oplock makes the next SMB open of this generated file wait in
// the Windows filesystem until release. The player and SMB server are unmodified.
public sealed class HeldGeneratedRead : IDisposable {
    [StructLayout(LayoutKind.Sequential)]
    private struct OverlappedData {
        public UIntPtr Internal, InternalHigh;
        public uint Offset, OffsetHigh;
        public IntPtr Event;
    }
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern SafeFileHandle CreateFile(string path, uint access, uint share, IntPtr security,
                                                    uint disposition, uint flags, IntPtr template);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool DeviceIoControl(SafeFileHandle file, uint code, IntPtr input, int inputSize,
                                               IntPtr output, int outputSize, out int bytes, IntPtr overlapped);
    [DllImport("kernel32.dll")]
    private static extern bool CancelIoEx(SafeFileHandle file, IntPtr overlapped);
    [DllImport("kernel32.dll")]
    private static extern bool GetOverlappedResult(SafeFileHandle file, IntPtr overlapped, out int bytes, bool wait);
    private readonly object gate = new object();
    private readonly EventWaitHandle signal = new EventWaitHandle(false, EventResetMode.ManualReset);
    private SafeFileHandle file;
    private IntPtr record;
    private bool pending, closed;
    private Timer deadline;
    public bool TimedOut { get; private set; }
    public int Error { get; private set; }
    public bool Requested { get { return pending; } }
    public bool BreakRequested { get { lock (gate) return !closed && signal.WaitOne(0); } }

    public HeldGeneratedRead(string path) {
        var full = Path.GetFullPath(path);
        if (!full.StartsWith(Path.GetTempPath(), StringComparison.OrdinalIgnoreCase) ||
            !Path.GetFileName(Path.GetDirectoryName(full)).StartsWith("selected-share-") ||
            !Path.GetFileName(full).StartsWith("Generated stalled"))
            throw new InvalidOperationException("Expected a disposable stall fixture.");
        file = CreateFile(full, 0x80000000, 7, IntPtr.Zero, 3, 0x40000000, IntPtr.Zero);
        if (file.IsInvalid) { Error = Marshal.GetLastWin32Error(); return; }
        record = Marshal.AllocHGlobal(Marshal.SizeOf(typeof(OverlappedData)));
        Marshal.StructureToPtr(new OverlappedData { Event = signal.SafeWaitHandle.DangerousGetHandle() }, record, false);
        int bytes;
        // FSCTL_REQUEST_OPLOCK_LEVEL_1, submitted via an overlapped local handle.
        if (!DeviceIoControl(file, 0x90000, IntPtr.Zero, 0, IntPtr.Zero, 0, out bytes, record)) {
            Error = Marshal.GetLastWin32Error();
            pending = Error == 997; // ERROR_IO_PENDING grants the oplock until a competing open arrives.
        }
        if (pending) deadline = new Timer(delegate { lock (gate) { if (!closed) { TimedOut = true; Dispose(); } } },
                                          null, 12000, Timeout.Infinite);
    }

    public void Dispose() {
        lock (gate) {
            if (closed) return;
            closed = true;
            if (deadline != null) deadline.Dispose();
            if (pending) {
                CancelIoEx(file, record);
                int bytes;
                GetOverlappedResult(file, record, out bytes, true);
            }
            file.Dispose(); // Acknowledge any break, releasing the waiting SMB reader.
            if (record != IntPtr.Zero) Marshal.FreeHGlobal(record);
            signal.Dispose();
        }
    }
}
