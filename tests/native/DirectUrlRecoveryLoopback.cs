using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Net;
using System.Net.Sockets;
using System.Text;
using System.Threading;

// Independent loopback observer. Only generated labels, byte counts, timing and
// comparisons leave the server. The submitted target and validators stay in memory.
public sealed class DirectUrlRecoveryLoopback : IDisposable
{
    public const int Prefix = 65536;
    public sealed class Receipt
    {
        public string Label;
        public int Attempt, Sent;
        public long BeganMs, EndedMs;
        public bool TargetMatched, HeadersMatched, PrivateHeadersAbsent, Held, PeerClosed;
        public Receipt Copy() { return (Receipt)MemberwiseClone(); }
    }
    readonly object sync = new object();
    readonly List<Receipt> receipts = new List<Receipt>();
    readonly List<TcpClient> clients = new List<TcpClient>();
    readonly HashSet<string> released = new HashSet<string>();
    readonly Stopwatch clock = Stopwatch.StartNew();
    readonly byte[] movie;
    readonly int initialBytes;
    readonly bool holdBody;
    readonly string scope, query, tag;
    readonly TcpListener listener;
    readonly Thread accept;
    volatile bool stopped;
    public int Port { get; private set; }

    public DirectUrlRecoveryLoopback(string fixture, string generatedScope, string generatedQuery, string generatedTag)
        : this(fixture, generatedScope, generatedQuery, generatedTag, Prefix, false) {}

    public DirectUrlRecoveryLoopback(string fixture, string generatedScope, string generatedQuery, string generatedTag,
                                    int generatedPrefix, bool holdSameResponse)
    {
        movie = File.ReadAllBytes(fixture);
        if ((!holdSameResponse && movie.Length <= Prefix * 2) || generatedPrefix <= 0 ||
            generatedPrefix >= movie.Length || movie.Length > (holdSameResponse ? 4194304 : 1048576))
            throw new ArgumentException("Unexpected generated MP4 length.");
        initialBytes = generatedPrefix;
        holdBody = holdSameResponse;
        scope = generatedScope;
        query = generatedQuery;
        tag = "\"" + generatedTag + "\"";
        listener = new TcpListener(IPAddress.Loopback, 0);
        listener.Start(8);
        Port = ((IPEndPoint)listener.LocalEndpoint).Port;
        accept = new Thread(Accept) { IsBackground = true };
        accept.Start();
    }
    void Accept()
    {
        while (!stopped)
        {
            TcpClient c;
            try { c = listener.AcceptTcpClient(); }
            catch (SocketException) { if (stopped) return; throw; }
            catch (ObjectDisposedException) { return; }
            lock (sync)
            {
                if (stopped || clients.Count >= 8) { c.Close(); continue; }
                clients.Add(c);
            }
            ThreadPool.QueueUserWorkItem(delegate { Serve(c); });
        }
    }
    static string[] ReadHead(NetworkStream stream)
    {
        var text = new StringBuilder(1024);
        for (int i = 0; i < 16384; i++)
        {
            int b = stream.ReadByte();
            if (b < 0) break;
            text.Append((char)b);
            int n = text.Length;
            if (n >= 4 && text[n-4]=='\r' && text[n-3]=='\n' && text[n-2]=='\r' && text[n-1]=='\n')
                return text.ToString().Split(new string[]{"\r\n"}, StringSplitOptions.None);
        }
        return new string[0];
    }
    static string Field(string[] lines, string name)
    {
        string value = null;
        foreach (string line in lines)
        {
            if (!line.StartsWith(name+":", StringComparison.OrdinalIgnoreCase)) continue;
            if (value != null) return "duplicate";
            value = line.Substring(name.Length+1).Trim();
        }
        return value;
    }
    static string Label(string target)
    {
        string path = target.Split('?')[0];
        string name = path.Substring(path.LastIndexOf('/')+1);
        switch (name)
        {
            case "play.mp4": case "cancel.mp4": case "replace.mp4": case "exit.mp4": case "close.mp4":
            case "changed.mp4": case "wrong-start.mp4": case "ignored.mp4": case "redirect.mp4":
            case "target.mp4": case "weak.mp4": case "deadline.mp4": case "unknown-length.mp4": return name;
            default: return "other";
        }
    }
    static void Head(NetworkStream stream, string status, int size, string extra, bool omitLength=false)
    {
        string length = omitLength ? "" : "Content-Length: "+size.ToString(CultureInfo.InvariantCulture)+"\r\n";
        string header = "HTTP/1.1 "+status+"\r\nContent-Type: video/mp4\r\n"+length+"Connection: close\r\n"+extra+"\r\n";
        byte[] bytes = Encoding.ASCII.GetBytes(header);
        stream.Write(bytes,0,bytes.Length);
    }
    bool Hold(TcpClient client, Receipt row)
    {
        long until = clock.ElapsedMilliseconds + 45000;
        string key = row.Label + "#" + row.Attempt.ToString(CultureInfo.InvariantCulture);
        lock(sync) row.Held=true;
        while (!stopped && clock.ElapsedMilliseconds < until)
        {
            lock(sync) if (released.Contains(key)) return true;
            if (client.Client.Poll(1000,SelectMode.SelectRead) && client.Client.Available == 0)
            {
                lock(sync) row.PeerClosed=true;
                return false;
            }
            Thread.Sleep(4);
        }
        return false;
    }
    void Serve(TcpClient client)
    {
        Receipt row = null;
        try
        {
            client.ReceiveTimeout = 3000;
            client.SendTimeout = 3000;
            client.NoDelay = true;
            using (NetworkStream stream = client.GetStream())
            {
                string[] lines = ReadHead(stream);
                string[] request = lines.Length > 0 ? lines[0].Split(' ') : new string[0];
                string target = request.Length == 3 ? request[1] : "";
                string label = Label(target);
                lock(sync)
                {
                    int attempt = 1;
                    foreach(var item in receipts) if(item.Label == label) attempt++;
                    row = new Receipt {Label=label, Attempt=attempt, BeganMs=clock.ElapsedMilliseconds,
                        TargetMatched=request.Length==3 && request[0]=="GET" && target=="/"+scope+"/"+label+"?signature="+query,
                        PrivateHeadersAbsent=Field(lines,"Authorization")==null && Field(lines,"Cookie")==null &&
                            Field(lines,"Proxy-Authorization")==null && Field(lines,"Referer")==null};
                    row.HeadersMatched = attempt==1
                        ? Field(lines,"Range")==null && Field(lines,"If-Range")==null
                        : Field(lines,"Range")=="bytes="+initialBytes.ToString(CultureInfo.InvariantCulture)+"-" && Field(lines,"If-Range")==tag;
                    receipts.Add(row);
                }
                if (label=="target.mp4" || !row.TargetMatched || !row.HeadersMatched || !row.PrivateHeadersAbsent || row.Attempt>2)
                {
                    Head(stream, "400 Bad Request", 0, "");
                    return;
                }
                if (row.Attempt==1)
                {
                    Head(stream,"200 OK",movie.Length,"Accept-Ranges: bytes\r\nETag: "+(label=="weak.mp4" ? "W/" : "")+tag+"\r\n",
                        holdBody && label=="unknown-length.mp4");
                    stream.Write(movie,0,initialBytes);
                    lock(sync) row.Sent=initialBytes;
                    if (Hold(client,row) && holdBody && label!="changed.mp4")
                    {
                        stream.Write(movie,initialBytes,movie.Length-initialBytes);
                        lock(sync) row.Sent=movie.Length;
                    }
                    return;
                }
                if(label=="redirect.mp4") { Head(stream,"302 Found",0,"Location: /target.mp4\r\n"); return; }
                if(label=="ignored.mp4") { Head(stream,"200 OK",movie.Length,"ETag: "+tag+"\r\n"); stream.Write(movie,0,movie.Length); return; }
                string range = "Content-Range: bytes "+(label=="wrong-start.mp4" ? initialBytes-1 : initialBytes).ToString(CultureInfo.InvariantCulture)+
                    "-"+(movie.Length-1).ToString(CultureInfo.InvariantCulture)+"/"+movie.Length.ToString(CultureInfo.InvariantCulture)+"\r\n";
                Head(stream,"206 Partial Content",movie.Length-initialBytes,range+"ETag: "+(label=="changed.mp4" ? "\"different\"" : tag)+"\r\n");
                if (label=="changed.mp4" || label=="wrong-start.mp4") { stream.Write(movie,initialBytes,movie.Length-initialBytes); return; }
                if (!Hold(client,row)) return;
                stream.Write(movie,initialBytes,movie.Length-initialBytes);
                lock(sync) row.Sent=movie.Length-initialBytes;
            }
        }
        catch(IOException) {}
        catch(SocketException) {}
        catch(ObjectDisposedException) {}
        finally
        {
            lock(sync) { if(row!=null) row.EndedMs=clock.ElapsedMilliseconds; clients.Remove(client); }
            client.Close();
        }
    }
    public void Release(string label, int attempt)
    { lock(sync) released.Add(label+"#"+attempt.ToString(CultureInfo.InvariantCulture)); }
    public Receipt Get(string label, int attempt)
    {
        lock(sync)
        {
            foreach(var row in receipts) if(row.Label==label && row.Attempt==attempt) return row.Copy();
            return new Receipt();
        }
    }
    public Receipt[] Snapshot()
    { lock(sync) return receipts.ConvertAll(delegate(Receipt r){return r.Copy();}).ToArray(); }
    public int Total { get { lock(sync) return receipts.Count; } }
    public void Dispose()
    {
        if(stopped) return;
        stopped=true;
        listener.Stop();
        lock(sync) foreach(var c in clients) c.Close();
        accept.Join(1500);
    }
}
