using System;
using System.Collections.Generic;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Windows.Forms;

// Each handle comes from the exact player process launched by the test.
public static class ExplicitPlaylistWindows
{
    [StructLayout(LayoutKind.Sequential)] struct PointI { public int X, Y; }
    [StructLayout(LayoutKind.Sequential)] struct Rect { public int L, T, R, B; }
    [StructLayout(LayoutKind.Sequential)] struct GuiInfo {
        public uint Size, Flags; public IntPtr Active, Focus, Capture, Menu, Move, Caret; public Rect CaretRect;
    }
    [StructLayout(LayoutKind.Sequential)] struct Mouse { public int X,Y; public uint Data, Flags, Time; public IntPtr Extra; }
    [StructLayout(LayoutKind.Sequential)] struct Input { public uint Type; public Mouse Data; }
    delegate bool Visit(IntPtr hwnd, IntPtr arg);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr w, out int pid);
    [DllImport("user32.dll")] static extern bool GetGUIThreadInfo(uint thread, ref GuiInfo info);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr FindWindowEx(IntPtr parent,IntPtr after,string cls,string name);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr w,StringBuilder b,int n);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr w,out Rect r);
    [DllImport("user32.dll")] static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr w,uint mode);
    [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(PointI point);
    [DllImport("user32.dll")] static extern bool SetCursorPos(int x,int y);
    [DllImport("user32.dll")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr value);
    [DllImport("user32.dll")] static extern bool ScreenToClient(IntPtr w,ref PointI p);
    [DllImport("user32.dll")] static extern short GetAsyncKeyState(int key);
    [DllImport("user32.dll")] static extern uint SendInput(uint count,Input[] data,int size);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr w,uint m,IntPtr wp,IntPtr lp,uint flags,uint ms,out IntPtr answer);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr w,uint m,IntPtr wp,StringBuilder output,uint flags,uint ms,out IntPtr answer);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr SendMessageTimeout(IntPtr w,uint m,IntPtr wp,string input,uint flags,uint ms,out IntPtr answer);
    [DllImport("user32.dll")] static extern bool EnumThreadWindows(uint thread,Visit callback,IntPtr arg);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr w,Visit callback,IntPtr arg);
    [DllImport("user32.dll")] static extern int GetDlgCtrlID(IntPtr w);
    [DllImport("user32.dll")] static extern bool PostMessage(IntPtr w,uint m,IntPtr wp,IntPtr lp);
    [DllImport("kernel32.dll")] static extern uint GetCurrentThreadId();
    [ComVisible(true),Guid("00000121-0000-0000-C000-000000000046"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IDropSource {
        [PreserveSig] int QueryContinueDrag([MarshalAs(UnmanagedType.Bool)]bool escape,uint keys);
        [PreserveSig] int GiveFeedback(uint effect);
    }
    [ComVisible(true),ClassInterface(ClassInterfaceType.None)] sealed class FileDrag : IDropSource {
        public volatile bool Ready,Cancel; public int Queries;
        public int QueryContinueDrag(bool escape,uint keys){Interlocked.Increment(ref Queries);return escape||Cancel?0x40101:Ready?0x40100:0;}
        public int GiveFeedback(uint effect){return 0x40102;}
    }
    [DllImport("shell32.dll")] static extern int SHDoDragDrop(IntPtr owner, System.Runtime.InteropServices.ComTypes.IDataObject data,IDropSource source,uint allowed,out uint result);
    [DllImport("ole32.dll")] static extern int OleInitialize(IntPtr reserved);
    [DllImport("ole32.dll")] static extern void OleUninitialize();
    [ComVisible(true),Guid("00000122-0000-0000-C000-000000000046"),InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    public interface IDropTarget {
        [PreserveSig]int DragEnter(System.Runtime.InteropServices.ComTypes.IDataObject data,uint keys,long point,ref uint effect);
        [PreserveSig]int DragOver(uint keys,long point,ref uint effect);
        [PreserveSig]int DragLeave();
        [PreserveSig]int Drop(System.Runtime.InteropServices.ComTypes.IDataObject data,uint keys,long point,ref uint effect);
    }
    [DllImport("ole32.dll")] static extern int RegisterDragDrop(IntPtr w,IDropTarget target);
    [DllImport("ole32.dll")] static extern int RevokeDragDrop(IntPtr w);
    [DllImport("ole32.dll")] static extern void ReleaseStgMedium(ref System.Runtime.InteropServices.ComTypes.STGMEDIUM medium);
    [DllImport("shell32.dll",CharSet=CharSet.Unicode)] static extern uint DragQueryFile(IntPtr drop,uint i,StringBuilder value,uint size);
    [ComVisible(true),ClassInterface(ClassInterfaceType.None)] sealed class FileTarget : IDropTarget {
        public string[] Received;
        public int DragEnter(System.Runtime.InteropServices.ComTypes.IDataObject data,uint keys,long point,ref uint effect){effect&=1;return 0;}
        public int DragOver(uint keys,long point,ref uint effect){effect&=1;return 0;}
        public int DragLeave(){return 0;}
        public int Drop(System.Runtime.InteropServices.ComTypes.IDataObject data,uint keys,long point,ref uint effect){
            var format=new System.Runtime.InteropServices.ComTypes.FORMATETC{cfFormat=15,lindex=-1,
                dwAspect=System.Runtime.InteropServices.ComTypes.DVASPECT.DVASPECT_CONTENT,tymed=System.Runtime.InteropServices.ComTypes.TYMED.TYMED_HGLOBAL};
            System.Runtime.InteropServices.ComTypes.STGMEDIUM medium;
            data.GetData(ref format,out medium);
            try{
                uint count=DragQueryFile(medium.unionmember,uint.MaxValue,null,0);
                if(count>4097){effect=0;return 0;}
                var paths=new List<string>();
                for(uint i=0;i<count;i++){
                    uint length=DragQueryFile(medium.unionmember,i,null,0);
                    if(length==0 || length>32767){effect=0;return 0;}
                    var value=new StringBuilder((int)length+1);
                    if(DragQueryFile(medium.unionmember,i,value,(uint)value.Capacity)!=length){effect=0;return 0;}
                    paths.Add(value.ToString());
                }
                Received=paths.ToArray();effect&=1;return 0;
            } finally {ReleaseStgMedium(ref medium);}
        }
    }
    [DllImport("user32.dll")] static extern bool PostThreadMessage(uint tid,uint m,IntPtr wp,IntPtr lp);
    [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)] struct OpenFile {
        public uint Size; public IntPtr Owner,Instance; public string Filter; public IntPtr CustomFilter;
        public uint MaxCustomFilter,FilterIndex; public IntPtr File; public uint MaxFile;
        public IntPtr FileTitle; public uint MaxFileTitle; public string InitialDir,Title; public uint Flags;
        public ushort FileOffset,Extension; public string DefaultExt; public IntPtr Data,Hook,Template,Reserved;
        public uint ReservedValue,FlagsEx;
    }
    [DllImport("comdlg32.dll",CharSet=CharSet.Unicode)] static extern bool GetOpenFileName(ref OpenFile data);

    static string Class(IntPtr w) { var b=new StringBuilder(100); GetClassName(w,b,b.Capacity); return b.ToString(); }
    static uint Verify(IntPtr main,int pid) {
        int actual; uint thread=GetWindowThreadProcessId(main,out actual);
        if(thread==0 || actual!=pid || Class(main)!="LightweightPlayerWindow")
            throw new InvalidOperationException("The test player is gone.");
        return thread;
    }
    static IntPtr List(IntPtr main,int pid) {
        Verify(main,pid);
        var panel=FindWindowEx(main,IntPtr.Zero,"LightweightPlayerPlaylist","Playlist");
        if(panel==IntPtr.Zero || !IsWindowVisible(panel)) return IntPtr.Zero;
        return FindWindowEx(panel,IntPtr.Zero,"LISTBOX",null);
    }
    static int Read(IntPtr w,uint message,int index) {
        IntPtr result;
        if(w==IntPtr.Zero || SendMessageTimeout(w,message,(IntPtr)index,IntPtr.Zero,2,500,out result)==IntPtr.Zero)
            throw new InvalidOperationException("The identified native list failed to respond.");
        return result.ToInt32();
    }
    public static bool Visible(IntPtr main,int pid) { return List(main,pid)!=IntPtr.Zero; }
    public static bool Focused(IntPtr main,int pid,bool panel) {
        var g=new GuiInfo{Size=(uint)Marshal.SizeOf(typeof(GuiInfo))};
        return GetGUIThreadInfo(Verify(main,pid),ref g) && g.Focus==(panel?List(main,pid):main);
    }
    public static bool Contained(IntPtr main,int pid) {
        var l=List(main,pid); if(l==IntPtr.Zero)return false;
        Rect p,r; return GetWindowRect(main,out p) && GetWindowRect(l,out r) && r.R>r.L && r.B>r.T &&
            r.L>=p.L && r.R<=p.R && r.T>=p.T && r.B<=p.B;
    }
    public static int Selection(IntPtr main,int pid) { return Read(List(main,pid),0x188,0); }
    public static string[] Rows(IntPtr main,int pid) {
        var list=List(main,pid); int count=Read(list,0x18B,0);
        if(count<0 || count>4096) throw new InvalidOperationException("Unexpected native list length.");
        var rows=new List<string>();
        for(int i=0;i<count;i++) {
            int length=Read(list,0x18A,i);
            if(length<0 || length>65535) throw new InvalidOperationException("Invalid native label length.");
            var b=new StringBuilder(length+1); IntPtr read;
            if(SendMessageTimeout(list,0x189,(IntPtr)i,b,2,500,out read)==IntPtr.Zero || read.ToInt32()!=length)
                throw new InvalidOperationException("The native row was unreadable.");
            rows.Add(b.ToString());
        }
        return rows.ToArray();
    }
    static void MouseEvent(uint flags) {
        var input=new[]{new Input{Data=new Mouse{Flags=flags}}};
        if(SendInput(1,input,Marshal.SizeOf(typeof(Input)))!=1) throw new InvalidOperationException("Windows rejected pointer input.");
    }
    public static void DoubleClickRow(IntPtr main,int pid,int index) {
        var list=List(main,pid);
        int top=Read(list,0x18e,0),height=Read(list,0x1a1,0);
        Rect r; if(GetForegroundWindow()!=main || GetAsyncKeyState(1)<0 || !GetWindowRect(list,out r)) throw new InvalidOperationException("The owned list cannot receive a click.");
        var p=new PointI{X=(r.L+r.R)/2,Y=r.T+(index-top)*height+height/2};
        if(p.Y>=r.B || WindowFromPoint(p)!=list || !SetCursorPos(p.X,p.Y)) throw new InvalidOperationException("The generated row is outside the visible list.");
        for(int i=0;i<2;i++){
            if(WindowFromPoint(p)!=list || GetForegroundWindow()!=main) throw new InvalidOperationException("The native row lost pointer ownership.");
            MouseEvent(2); MouseEvent(4); Thread.Sleep(35);
        }
    }
    public static int Drop(IntPtr main,int pid,string[] paths,bool directOwner) {
        Verify(main,pid);return DropAt(main,paths,true,directOwner);
    }
    static int DropAt(IntPtr main,string[] paths,bool requireFocus,bool directOwner) {
        Rect r;
        if((requireFocus && GetForegroundWindow()!=main) || !GetWindowRect(main,out r) || GetAsyncKeyState(1)<0) throw new InvalidOperationException("The identified window is unavailable for a generated file drop.");
        var target=new PointI{X=r.L+(r.R-r.L)/4,Y=r.T+(r.B-r.T)/3};
        if(directOwner){
            bool found=false;
            for(int y=r.T;y<r.B && !found;y++)for(int x=r.L;x<r.R;x+=Math.Max(1,(r.R-r.L)/80)){
                var p=new PointI{X=x,Y=y};if(WindowFromPoint(p)==main && WindowFromPoint(new PointI{X=x+1,Y=y})==main){target=p;found=true;break;}
            }
            if(!found)throw new InvalidOperationException("The visible player has no directly hit-tested top-level surface.");
        }
        if(GetAncestor(WindowFromPoint(target),2)!=main) throw new InvalidOperationException("The target belongs to another window.");
        int init=OleInitialize(IntPtr.Zero);
        if(init<0) Marshal.ThrowExceptionForHR(init);
        try {
            using(var complete=new ManualResetEvent(false)) {
                var source=new FileDrag();uint tid=GetCurrentThreadId();
                int senderPid;using(var self=System.Diagnostics.Process.GetCurrentProcess()){senderPid=self.Id;}
                if(!SetCursorPos(target.X,target.Y))throw new InvalidOperationException("The generated drop target is unavailable.");
                var driver=new Thread(delegate(){
                    SetThreadDpiAwarenessContext(new IntPtr(-4));
                    for(int tick=1;!complete.WaitOne(45) && tick<=50;tick++){
                        var next=new PointI{X=target.X+(tick%2),Y=target.Y};
                        var under=GetAncestor(WindowFromPoint(next),2);
                        int underPid;GetWindowThreadProcessId(under,out underPid);
                        if(under!=main && underPid!=senderPid)source.Cancel=true;
                        if(tick>=30)source.Cancel=true;
                        if(!source.Cancel)SetCursorPos(next.X,next.Y);
                        if(tick>=8)source.Ready=true;
                        var info=new GuiInfo{Size=(uint)Marshal.SizeOf(typeof(GuiInfo))};
                        if(!source.Ready && !source.Cancel || !GetGUIThreadInfo(tid,ref info))continue;
                        uint message=source.Cancel?0x100u:0x202u;
                        IntPtr key=source.Cancel?(IntPtr)27:IntPtr.Zero;
                        if(info.Capture!=IntPtr.Zero)ScreenToClient(info.Capture,ref next);
                        var xy=new IntPtr((next.X&65535)|((next.Y&65535)<<16));
                        if(info.Capture!=IntPtr.Zero)PostMessage(info.Capture,message,key,xy);
                        else PostThreadMessage(tid,message,key,xy);
                    }
                });
                driver.IsBackground=true;
                var data=new DataObject(); data.SetData(DataFormats.FileDrop,false,paths);
                try {
                    driver.Start();
                    uint effect; int hr=SHDoDragDrop(IntPtr.Zero,(System.Runtime.InteropServices.ComTypes.IDataObject)data,source,1,out effect);
                    if(hr<0) Marshal.ThrowExceptionForHR(hr);
                    if(!source.Ready || hr!=0x40100) throw new InvalidOperationException("Windows shell drop effect "+effect+", result "+hr+", source queries "+source.Queries+".");
                    if(effect==1){
                        for(int i=0;i<12;i++){Application.DoEvents();Thread.Sleep(20);}
                        GC.KeepAlive(data);
                    }
                    return (int)effect;
                } finally { complete.Set();driver.Join(500); }
            }
        } finally { OleUninitialize(); }
    }
    public static int Calibrate(IntPtr main,int pid,string[] paths) {
        Verify(main,pid);
        Rect r;if(!GetWindowRect(main,out r))throw new InvalidOperationException("Missing reference player bounds.");
        IntPtr target=IntPtr.Zero;string[] got=null;Exception error=null;
        using(var ready=new ManualResetEvent(false)){
            var thread=new Thread(delegate(){
                try {
                    SetThreadDpiAwarenessContext(new IntPtr(-4));
                    var receiver=new FileTarget();int ole=OleInitialize(IntPtr.Zero);if(ole<0)Marshal.ThrowExceptionForHR(ole);
                    try{using(var form=new Form{Text="Generated CF_HDROP calibration",FormBorderStyle=FormBorderStyle.None,
                        TopMost=true,ShowInTaskbar=false,StartPosition=FormStartPosition.Manual,Bounds=new Rectangle(r.L+35,r.T+65,224,150)})
                    using(var deadline=new System.Windows.Forms.Timer{Interval=8000}){
                        target=form.Handle;int registration=RegisterDragDrop(target,receiver);if(registration<0)Marshal.ThrowExceptionForHR(registration);
                        form.Shown+=delegate{ready.Set();};
                        form.FormClosing+=delegate{RevokeDragDrop(target);};
                        deadline.Tick+=delegate{form.Close();};deadline.Start();
                        Application.Run(form);got=receiver.Received;
                    }}finally{OleUninitialize();}
                }catch(Exception ex){error=ex;ready.Set();}
            });
            thread.IsBackground=true;thread.SetApartmentState(ApartmentState.STA);thread.Start();
            if(!ready.WaitOne(2500) || target==IntPtr.Zero)throw new InvalidOperationException("The independent native OLE calibration window did not open.",error);
            int effect;
            try{Thread.Sleep(180);effect=DropAt(target,paths,false,false);}
            finally{PostMessage(target,0x10,IntPtr.Zero,IntPtr.Zero);thread.Join(1000);}
            if(effect!=1 || got==null || got.Length!=paths.Length)throw new InvalidOperationException("The independent OLE target did not receive the generated paths (effect "+effect+").");
            for(int i=0;i<paths.Length;i++)if(got[i]!=paths[i])throw new InvalidOperationException("The independent OLE target received a different file sequence.");
            return got.Length;
        }
    }
    // Independently run the Windows native multiselect dialog and capture the file sequence it returns.
    public static string[] PickerOrder(string directory,string spec) {
        string[] paths=null; Exception failure=null;
        var thread=new Thread(delegate() {
            IntPtr buffer=IntPtr.Zero;
            try {
                using(var timer=new System.Windows.Forms.Timer{Interval=150}) {
                    const int capacity=65536;
                    buffer=Marshal.AllocHGlobal(capacity*2);Marshal.Copy(new char[capacity],0,buffer,capacity);
                    var dialog=new OpenFile{Size=(uint)Marshal.SizeOf(typeof(OpenFile)),File=buffer,MaxFile=capacity,
                        Filter="Generated videos\0*.mp4\0\0",InitialDir=directory,Title="Generated picker order",
                        Flags=0x80000 | 0x1000 | 0x800 | 8 | 0x2000000 | 0x200};
                    uint tid=GetCurrentThreadId(); int ticks=0;
                    timer.Tick+=delegate{
                        ++ticks;
                        EnumThreadWindows(tid,delegate(IntPtr w,IntPtr unused){
                            if(Class(w)!="#32770" || !IsWindowVisible(w))return true;
                            if(ticks>35){PostMessage(w,0x111,(IntPtr)2,IntPtr.Zero);return true;}
                            IntPtr edit=IntPtr.Zero;
                            EnumChildWindows(w,delegate(IntPtr child,IntPtr arg){
                                if(Class(child)=="Edit" && GetDlgCtrlID(child)==0x480){edit=child;return false;}
                                return true;
                            },IntPtr.Zero);
                            if(edit==IntPtr.Zero) {
                                EnumChildWindows(w,delegate(IntPtr child,IntPtr arg){
                                    if(Class(child)=="ComboBox" && GetDlgCtrlID(child)==0x47c){edit=FindWindowEx(child,IntPtr.Zero,"Edit",null);return edit==IntPtr.Zero;}
                                    return true;
                                },IntPtr.Zero);
                            }
                            IntPtr result;
                            if(edit!=IntPtr.Zero && SendMessageTimeout(edit,0xc,IntPtr.Zero,spec,2,500,out result)!=IntPtr.Zero)
                                PostMessage(w,0x111,(IntPtr)1,IntPtr.Zero);
                            return false;
                        },IntPtr.Zero);
                    };
                    timer.Start();
                    if(!GetOpenFileName(ref dialog))throw new InvalidOperationException("Windows did not return a reference selection.");
                    var chars=new char[capacity];Marshal.Copy(buffer,chars,0,capacity);
                    var values=new string(chars).Split(new char[]{'\0'},StringSplitOptions.RemoveEmptyEntries);
                    if(values.Length<2)throw new InvalidOperationException("Windows did not return multiple generated files.");
                    paths=new string[values.Length-1];
                    for(int i=1;i<values.Length;i++)paths[i-1]=System.IO.Path.Combine(values[0],values[i]);
                }
            } catch(Exception ex){failure=ex;} finally{if(buffer!=IntPtr.Zero)Marshal.FreeHGlobal(buffer);}
        });
        thread.IsBackground=true;thread.SetApartmentState(ApartmentState.STA);thread.Start();
        if(!thread.Join(9000))throw new InvalidOperationException("The generated reference chooser timed out.");
        if(failure!=null)throw failure;
        return paths;
    }
}
