using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;

// Only map a generated subdirectory through the local machine's existing share.
public sealed class LoopbackShareFixture : IDisposable {
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct Resource {
        public int Scope, Type, Display, Usage;
        public string Local, Remote, Comment, Provider;
    }
    [DllImport("mpr.dll", CharSet = CharSet.Unicode)]
    private static extern int WNetAddConnection2(ref Resource resource, string password, string user, int flags);
    [DllImport("mpr.dll", CharSet = CharSet.Unicode)]
    private static extern int WNetGetConnection(string local, StringBuilder remote, ref int length);
    [DllImport("mpr.dll", CharSet = CharSet.Unicode)]
    private static extern int WNetCancelConnection2(string local, int flags, bool force);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
    private static extern uint GetDriveType(string root);
    private string remote;
    public string Local { get; private set; }
    public int Error { get; private set; }

    public static string Loopback(string path) {
        string full = Path.GetFullPath(path);
        string root = Path.GetPathRoot(full);
        string temp = Path.GetTempPath().TrimEnd('\\') + "\\";
        if (!full.StartsWith(temp, StringComparison.OrdinalIgnoreCase) || root.Length != 3 ||
            !char.IsLetter(root[0]) || full.IndexOf('"') >= 0)
            throw new InvalidOperationException("Fixture must be in local temporary storage.");
        return @"\\localhost\" + root[0] + @"$\" + full.Substring(root.Length);
    }

    public LoopbackShareFixture(string directory) {
        if (!Directory.Exists(directory) || !Path.GetFileName(directory).StartsWith("selected-share-"))
            throw new InvalidOperationException("Expected a generated share fixture.");
        remote = Loopback(directory);
        for (char c = 'Z'; c >= 'D'; --c) {
            string letter = c + ":";
            if (GetDriveType(letter + "\\") != 1) continue;
            Resource r = new Resource { Type = 1, Local = letter, Remote = remote };
            Error = WNetAddConnection2(ref r, null, null, 4); // CONNECT_TEMPORARY
            if (Error == 0) { Local = letter; return; }
            if (Error != 85 && Error != 1202) return;
        }
        if (Error == 0) Error = 85;
    }

    public bool IsNetworkDrive { get { return Local != null && GetDriveType(Local + "\\") == 4; } }
    public void Dispose() {
        if (Local == null) return;
        var buffer = new StringBuilder(32768);
        int length = buffer.Capacity;
        if (WNetGetConnection(Local, buffer, ref length) != 0 ||
            !String.Equals(remote.TrimEnd('\\'), buffer.ToString().TrimEnd('\\'), StringComparison.OrdinalIgnoreCase))
            throw new InvalidOperationException("The temporary drive no longer matches the fixture.");
        int result = WNetCancelConnection2(Local, 0, false);
        if (result != 0) throw new InvalidOperationException("Could not release the temporary drive: " + result);
        Local = null;
    }
}
