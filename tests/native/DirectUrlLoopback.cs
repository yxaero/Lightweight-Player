using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Threading;

// Generated fixture server. The listener is IPv4 loopback only; its receipt contains no URL or request headers.
public sealed class DirectUrlLoopback : IDisposable
{
    public sealed class Receipt
    {
        public string Label;
        public int Requests, Finished, PeerClosed;
        public long Sent;
    }
    readonly object sync = new object();
    readonly Dictionary<string, Receipt> rows = new Dictionary<string, Receipt>();
    readonly Dictionary<string, bool> released = new Dictionary<string, bool>();
    readonly List<TcpClient> clients = new List<TcpClient>();
    readonly byte[] first, second;
    readonly TcpListener listener;
    readonly Thread accept;
    volatile bool stopped;
    public int Port { get; private set; }

    public DirectUrlLoopback(string firstFile, string secondFile)
    {
        first = File.ReadAllBytes(firstFile);
        second = File.ReadAllBytes(secondFile);
        if (first.Length < 512 || second.Length < 512 || first.Length > 1048576 || second.Length > 1048576)
            throw new ArgumentException("Unexpected generated fixture size.");
        listener = new TcpListener(IPAddress.Loopback, 0);
        listener.Start(6);
        Port = ((IPEndPoint)listener.LocalEndpoint).Port;
        accept = new Thread(Accept) { IsBackground = true };
        accept.Start();
    }

    void Accept()
    {
        while (!stopped)
        {
            TcpClient client;
            try { client = listener.AcceptTcpClient(); }
            catch (SocketException) { if (stopped) return; throw; }
            catch (ObjectDisposedException) { return; }
            lock (sync)
            {
                if (stopped || clients.Count >= 8) { client.Close(); continue; }
                clients.Add(client);
            }
            ThreadPool.QueueUserWorkItem(delegate { Serve(client); });
        }
    }

    static string ReadLabel(NetworkStream net)
    {
        var header = new StringBuilder(2048);
        for (int i = 0; i < 16384; i++)
        {
            int b = net.ReadByte();
            if (b < 0) return "incomplete";
            header.Append((char)b);
            int n = header.Length;
            if (n >= 4 && header[n-4] == '\r' && header[n-3] == '\n' && header[n-2] == '\r' && header[n-1] == '\n')
            {
                string[] request = header.ToString().Split('\n')[0].Split(' ');
                if (request.Length != 3 || request[0] != "GET" || !request[1].StartsWith("/")) return "other";
                var path = request[1].Split('?')[0];
                string name = path.Substring(path.LastIndexOf('/') + 1);
                switch (name)
                {
                    case "first.mp4": case "second.mp4": case "held.mp4": case "cancel.mp4":
                    case "replace.mp4": case "local.mp4": case "close.mp4": case "exit.mp4": case "stall.mp4":
                    case "reject403.mp4": case "missing.mp4": case "redirect.mp4": case "target.mp4":
                    case "empty.mp4": case "html.mp4": case "playlist.mp4": case "short.mp4":
                    case "invalid.mp4": case "large.mp4": case "unknown.mp4": case "list.m3u8": case "page.html":
                        return name;
                    default: return "other";
                }
            }
        }
        return "invalid-header";
    }

    Receipt Row(string label)
    {
        Receipt row;
        if (!rows.TryGetValue(label, out row)) rows[label] = row = new Receipt { Label = label };
        return row;
    }

    void Serve(TcpClient client)
    {
        string label = null;
        try
        {
            client.ReceiveTimeout = 2200;
            client.SendTimeout = 2200;
            using (NetworkStream stream = client.GetStream())
            {
                var socket = client.Client;
                label = ReadLabel(stream);
                lock (sync) Row(label).Requests++;
                string status = "200 OK", contentType = "video/mp4", extra = "";
                byte[] body = second;
                long length = -1;
                bool held = false;
                switch (label)
                {
                    case "first.mp4": body = first; break;
                    case "second.mp4": break;
                    case "held.mp4": case "cancel.mp4": case "replace.mp4": case "local.mp4": case "close.mp4": case "exit.mp4": case "stall.mp4":
                        held = true; break;
                    case "reject403.mp4": status = "403 Forbidden"; body = new byte[0]; break;
                    case "redirect.mp4":
                        status = "302 Found"; body = new byte[0]; extra = "Location: /target.mp4\r\n"; break;
                    case "empty.mp4": body = new byte[0]; break;
                    case "html.mp4": contentType = "text/html"; body = Encoding.ASCII.GetBytes("<html><title>Generated page</title></html>"); break;
                    case "playlist.mp4": contentType = "application/vnd.apple.mpegurl"; body = Encoding.ASCII.GetBytes("#EXTM3U\n#EXTINF:1,\ntarget.mp4\n#EXT-X-ENDLIST\n"); break;
                    case "short.mp4": length = body.Length; body = new byte[64]; break;
                    case "invalid.mp4": body = Encoding.ASCII.GetBytes("This generated file contains no media."); break;
                    case "large.mp4": length = 64L * 1024 * 1024 + 1; body = new byte[0]; held = true; break;
                    case "unknown.mp4": body = new byte[1]; held = true; break;
                    default: status = "404 Not Found"; body = new byte[0]; break;
                }
                if (length < 0) length = body.Length;
                string lengthHeader = label == "unknown.mp4" ? "" : "Content-Length: " + length.ToString(CultureInfo.InvariantCulture) + "\r\n";
                var headers = Encoding.ASCII.GetBytes("HTTP/1.1 " + status + "\r\nContent-Type: " + contentType +
                    "\r\n" + lengthHeader + "Connection: close\r\n" + extra + "\r\n");
                stream.Write(headers, 0, headers.Length);
                int position = 0;
                if (held)
                {
                    if(label=="unknown.mp4")
                    {
                        byte[] block = new byte[64 * 1024];
                        for(int i=0;i<1024 && !stopped;i++)
                        {
                            stream.Write(block,0,block.Length);
                            lock(sync) Row(label).Sent+=block.Length;
                        }
                    }
                    else
                    {
                        position = Math.Min(96, body.Length);
                        stream.Write(body, 0, position);
                        lock (sync) Row(label).Sent += position;
                    }
                    var timer = Stopwatch.StartNew();
                    while (!stopped && timer.ElapsedMilliseconds < 45000)
                    {
                        lock (sync) if (released.ContainsKey(label)) break;
                        if (socket.Poll(1000, SelectMode.SelectRead) && socket.Available == 0)
                        {
                            lock (sync) Row(label).PeerClosed++;
                            return;
                        }
                        Thread.Sleep(15);
                    }
                    if (stopped || timer.ElapsedMilliseconds >= 45000) return;
                }
                stream.Write(body, position, body.Length - position);
                lock (sync) { Row(label).Sent += body.Length - position; Row(label).Finished++; }
            }
        }
        catch (IOException) { if (label != null) lock (sync) Row(label).PeerClosed++; }
        catch (SocketException) { if (label != null) lock (sync) Row(label).PeerClosed++; }
        catch (ObjectDisposedException) {}
        finally { lock (sync) clients.Remove(client); client.Close(); }
    }

    public Receipt Get(string label)
    {
        lock (sync)
        {
            var r = Row(label);
            return new Receipt { Label=r.Label, Requests=r.Requests, Sent=r.Sent, Finished=r.Finished, PeerClosed=r.PeerClosed };
        }
    }
    public int Total { get { lock (sync) { int count=0; foreach(var row in rows.Values) count+=row.Requests; return count; } } }
    public Receipt[] Snapshot()
    {
        lock (sync) { var result = new List<Receipt>(); foreach(string name in rows.Keys) result.Add(Get(name)); return result.ToArray(); }
    }
    public void Release(string name) { lock (sync) released[name] = true; }
    public void Dispose()
    {
        stopped = true;
        listener.Stop();
        lock (sync) { foreach(var c in clients) c.Close(); }
        accept.Join(1500);
    }
}
