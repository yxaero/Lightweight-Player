using System;
using System.Collections.Generic;
using System.Drawing;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;

// Independent one-dimensional observations. Red encodes horizontal position, green
// encodes vertical position. A pan across either ruler preserves the other channel.
public static class ActualSizeRuler
{
    public class Axis {
        public int Size, First, End;
        public int[] Edges;
    }
    [StructLayout(LayoutKind.Sequential)] struct Point { public int X, Y; }
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr w, out int pid);
    [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(Point p);
    [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr w, uint flags);

    static byte[] Channel(int size, int[] offsets, int thickness) {
        var result = new byte[size];
        for (int i = 0; i < size; i++) result[i] = 82;
        var starts = new List<int>{12, size - 22};
        foreach (int offset in offsets) starts.Add(size / 2 + offset);
        foreach (int start in starts)
            for (int i = start; i < start + thickness; i++) result[i] = 226;
        return result;
    }
    public static void WritePpm(string path, int width, int height) {
        var red = Channel(width, new[]{-100,-38,24,92}, 10);
        var green = Channel(height, new[]{-54,-24,18,52}, 8);
        using (var output = new FileStream(path, FileMode.CreateNew, FileAccess.Write)) {
            var header = Encoding.ASCII.GetBytes("P6\n" + width + " " + height + "\n255\n");
            output.Write(header, 0, header.Length);
            var row = new byte[width * 3];
            for (int y = 0; y < height; y++) {
                for (int x = 0; x < width; x++) {
                    row[x*3] = red[x]; row[x*3+1] = green[y]; row[x*3+2] = 82;
                }
                output.Write(row, 0, row.Length);
            }
        }
    }
    static Axis Measure(byte[] values) {
        var edges = new List<int>();
        int first = -1, end = -1;
        for (int i = 0; i < values.Length; i++) {
            if (values[i] >= 42) { if (first < 0) first = i; end = i + 1; }
            if (i > 0 && (values[i] >= 151) != (values[i-1] >= 151)) edges.Add(i);
        }
        return new Axis{Size=values.Length, First=first, End=end, Edges=edges.ToArray()};
    }
    public static Axis[] Reference(string path, int w, int h) {
        var rgb = File.ReadAllBytes(path);
        if (rgb.Length != checked(w*h*3)) throw new InvalidDataException("Wrong decoded RGB raster size.");
        var x = new byte[w]; var y = new byte[h];
        for (int i = 0; i < w; i++) x[i] = rgb[(h/2*w+i)*3];
        for (int i = 0; i < h; i++) y[i] = rgb[(i*w+w/2)*3+1];
        return new[]{Measure(x), Measure(y)};
    }
    public static Axis Screen(IntPtr main, int pid, int x, int y, int length, bool horizontal) {
        int owner;
        if (GetWindowThreadProcessId(main, out owner) == 0 || owner != pid ||
            GetForegroundWindow() != main || length < 1 || length > 16384)
            throw new InvalidOperationException("The owned calibration window is unavailable.");
        using (var scan = new Bitmap(horizontal ? length : 1, horizontal ? 1 : length)) {
            for (int i = 0; i < length; i++) {
                var p = new Point{X=horizontal ? x+i : x, Y=horizontal ? y : y+i};
                if (GetAncestor(WindowFromPoint(p), 2) != main)
                    throw new InvalidOperationException("Another surface covers the calibration line.");
            }
            using (var g = Graphics.FromImage(scan))
                g.CopyFromScreen(x, y, 0, 0, scan.Size, CopyPixelOperation.SourceCopy);
            var values = new byte[length];
            for (int i = 0; i < length; i++) {
                var c = scan.GetPixel(horizontal ? i : 0, horizontal ? 0 : i);
                values[i] = horizontal ? c.R : c.G;
            }
            return Measure(values);
        }
    }
}
