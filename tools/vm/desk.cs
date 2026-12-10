// What desk.ps1 needs of Windows: input, windows, the screen, and Core Audio asked directly. C# 5, which is what
// Windows PowerShell compiles.
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

public static class Desk {
    // ---- keys and mouse
    [StructLayout(LayoutKind.Sequential)] struct MOUSEINPUT { public int dx, dy, data; public uint flags, time; public IntPtr extra; }
    [StructLayout(LayoutKind.Sequential)] struct KEYBDINPUT { public ushort vk, scan; public uint flags, time; public IntPtr extra; }
    [StructLayout(LayoutKind.Explicit)] struct INPUT {
        [FieldOffset(0)] public uint type;
        [FieldOffset(8)] public MOUSEINPUT mouse;
        [FieldOffset(8)] public KEYBDINPUT key;
    }
    [DllImport("user32", SetLastError = true)] static extern uint SendInput(uint n, INPUT[] all, int size);
    [DllImport("user32")] static extern uint MapVirtualKeyW(uint code, uint kind);
    [DllImport("user32")] static extern short GetAsyncKeyState(int vk);
    [DllImport("user32")] static extern int GetSystemMetrics(int i);
    static void Send(INPUT i) {
        if (SendInput(1, new[] { i }, Marshal.SizeOf(typeof(INPUT))) != 1) throw new Exception("SendInput: " + Marshal.GetLastWin32Error());
    }
    static void Key(int vk, bool up) {
        bool extended = vk == 0x5B || vk == 0x5C || (vk >= 0x21 && vk <= 0x2E);
        Send(new INPUT { type = 1, key = new KEYBDINPUT { vk = (ushort)vk, scan = (ushort)MapVirtualKeyW((uint)vk, 0), flags = (up ? 2u : 0u) | (extended ? 1u : 0u) } });
    }
    public static void Down(int vk) { Key(vk, false); }
    public static void Up(int vk) { Key(vk, true); }
    public static void Tap(int vk) { Key(vk, false); Thread.Sleep(40); Key(vk, true); Thread.Sleep(40); }
    public static bool Held(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }
    // Physical pixels of the whole desktop.
    public static void MoveTo(int x, int y) {
        int l = GetSystemMetrics(76), t = GetSystemMetrics(77), w = GetSystemMetrics(78), h = GetSystemMetrics(79);
        Send(new INPUT { mouse = new MOUSEINPUT { dx = (int)(((x - l) * 65536L + 32768) / w), dy = (int)(((y - t) * 65536L + 32768) / h), flags = 0xC001 } });
    }
    // As a mouse reports it, not as a tablet does.
    public static void Nudge(int dx, int dy) { Send(new INPUT { mouse = new MOUSEINPUT { dx = dx, dy = dy, flags = 1 } }); }
    public static void Button(bool down) { Send(new INPUT { mouse = new MOUSEINPUT { flags = down ? 2u : 4u } }); }
    public static void RightButton(bool down) { Send(new INPUT { mouse = new MOUSEINPUT { flags = down ? 8u : 0x10u } }); }
    public static void Wheel(int notches) { Send(new INPUT { mouse = new MOUSEINPUT { flags = 0x0800, data = notches * 120 } }); }
    public static void Glide(int x0, int y0, int x1, int y1, int ms) {
        int steps = Math.Max(1, ms / 15);
        for (int i = 1; i <= steps; i++) { MoveTo(x0 + (x1 - x0) * i / steps, y0 + (y1 - y0) * i / steps); Thread.Sleep(15); }
    }

    // ---- windows
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int l, t, r, b; }
    delegate bool EnumProc(IntPtr h, IntPtr p);
    [DllImport("user32")] static extern bool EnumWindows(EnumProc f, IntPtr p);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern int GetClassNameW(IntPtr h, StringBuilder s, int n);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern int GetWindowTextW(IntPtr h, StringBuilder s, int n);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr h, out int pid);
    [DllImport("user32")] static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr c);
    [DllImport("user32")] static extern bool SetProcessDpiAwarenessContext(IntPtr c);
    [DllImport("user32")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32")] public static extern bool LockWorkStation();
    // Without this Windows scales every pixel that goes in or out.
    public static void Aware() { SetProcessDpiAwarenessContext((IntPtr)(-4)); SetThreadDpiAwarenessContext((IntPtr)(-4)); }
    public static string ClassOf(IntPtr h) { var s = new StringBuilder(256); GetClassNameW(h, s, 256); return s.ToString(); }
    public static string TitleOf(IntPtr h) { var s = new StringBuilder(512); GetWindowTextW(h, s, 512); return s.ToString(); }
    public static int PidOf(IntPtr h) { int pid; GetWindowThreadProcessId(h, out pid); return pid; }
    public static int[] RectOf(IntPtr h) { RECT r; GetWindowRect(h, out r); return new[] { r.l, r.t, r.r - r.l, r.b - r.t }; }
    public static int Height(IntPtr h) { return RectOf(h)[3]; }
    // The top-level windows of a process with this class; 0 and "" for any.
    public static IntPtr[] Windows(int pid, string cls) {
        var all = new List<IntPtr>();
        EnumWindows((h, p) => { if ((pid == 0 || PidOf(h) == pid) && (cls == "" || ClassOf(h) == cls)) all.Add(h); return true; }, IntPtr.Zero);
        return all.ToArray();
    }
    [StructLayout(LayoutKind.Sequential)] struct NOTIFYICONIDENTIFIER { public int cb; public IntPtr hwnd; public uint id; public Guid guid; }
    [DllImport("shell32")] static extern int Shell_NotifyIconGetRect(ref NOTIFYICONIDENTIFIER i, out RECT r);
    // The window that the mouse would reach at a point.
    [StructLayout(LayoutKind.Sequential)] struct SPOT { public int x, y; }
    [DllImport("user32")] static extern IntPtr WindowFromPoint(SPOT p);
    public static IntPtr At(int x, int y) { return WindowFromPoint(new SPOT { x = x, y = y }); }
    // Where the shell has a tray icon, or why it has none.
    public static string TrayIcon(IntPtr window, uint id) {
        var i = new NOTIFYICONIDENTIFIER { hwnd = window, id = id };
        i.cb = Marshal.SizeOf(i);
        RECT r;
        int hr = Shell_NotifyIconGetRect(ref i, out r);
        return hr < 0 ? "none, 0x" + hr.ToString("X8") : "at " + r.l + "," + r.t + " " + (r.r - r.l) + "x" + (r.b - r.t) + (hr == 1 ? ", in the overflow" : "");
    }

    // ---- a popup menu that is open, read from its window (UI Automation does not always see into one)
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern int GetMenuStringW(IntPtr menu, uint item, StringBuilder s, int n, uint flags);
    [DllImport("user32")] static extern uint GetMenuState(IntPtr menu, uint item, uint flags);
    [DllImport("user32")] static extern bool GetMenuItemRect(IntPtr window, IntPtr menu, uint item, out RECT r);
    // "text|state|x,y,w,h" for each item; state has MF_GRAYED 1, MF_DISABLED 2, MF_CHECKED 8, MF_SEPARATOR 0x800.
    public static string[] MenuItems(IntPtr menuWindow) {
        IntPtr menu = SendMessageW(menuWindow, 0x01E1, IntPtr.Zero, IntPtr.Zero);  // MN_GETHMENU
        if (menu == IntPtr.Zero) return new string[0];
        int n = GetMenuItemCount(menu);
        var items = new string[Math.Max(n, 0)];
        for (int i = 0; i < n; i++) {
            var text = new StringBuilder(256);
            GetMenuStringW(menu, (uint)i, text, text.Capacity, 0x400);  // MF_BYPOSITION
            uint state = GetMenuState(menu, (uint)i, 0x400);
            RECT r;
            GetMenuItemRect(IntPtr.Zero, menu, (uint)i, out r);
            items[i] = text + "|" + state + "|" + r.l + "," + r.t + "," + (r.r - r.l) + "," + (r.b - r.t);
        }
        return items;
    }

    // ---- elevated or not
    [DllImport("kernel32", SetLastError = true)] static extern IntPtr OpenProcess(uint access, bool inherit, int pid);
    [DllImport("kernel32")] static extern bool CloseHandle(IntPtr h);
    [DllImport("advapi32", SetLastError = true)] static extern bool OpenProcessToken(IntPtr process, uint access, out IntPtr token);
    [DllImport("advapi32", SetLastError = true)] static extern bool GetTokenInformation(IntPtr token, int kind, out int value, int size, out int used);
    [DllImport("kernel32", CharSet = CharSet.Unicode)] static extern bool QueryFullProcessImageNameW(IntPtr process, int flags, StringBuilder path, ref int size);
    // The file a process runs from; unlike Process.Path this works for an elevated process too.
    public static string ImageOf(int pid) {
        IntPtr process = OpenProcess(0x1000, false, pid);
        if (process == IntPtr.Zero) return "";
        var path = new StringBuilder(1024);
        int size = path.Capacity;
        bool ok = QueryFullProcessImageNameW(process, 0, path, ref size);
        CloseHandle(process);
        return ok ? path.ToString() : "";
    }
    // "elevated" or "not elevated", with the kind of token: 1 nothing to elevate to, 2 elevated, 3 elevation held back.
    public static string Elevation(int pid) {
        IntPtr process = OpenProcess(0x1000, false, pid);  // PROCESS_QUERY_LIMITED_INFORMATION
        if (process == IntPtr.Zero) return "unknown, " + Marshal.GetLastWin32Error();
        IntPtr token;
        if (!OpenProcessToken(process, 8, out token)) { int e = Marshal.GetLastWin32Error(); CloseHandle(process); return "unknown, " + e; }
        int kind, elevated, used;
        GetTokenInformation(token, 18, out kind, 4, out used);      // TokenElevationType
        GetTokenInformation(token, 20, out elevated, 4, out used);  // TokenElevation
        CloseHandle(token);
        CloseHandle(process);
        return (elevated != 0 ? "elevated" : "not elevated") + ", type " + kind;
    }

    // ---- the screen
    // Everything that DWM composes is in it, Mixbar's windows as well.
    public static void Shot(string path, int x, int y, int w, int h) {
        if (w <= 0) { x = GetSystemMetrics(76); y = GetSystemMetrics(77); w = GetSystemMetrics(78); h = GetSystemMetrics(79); }
        using (var b = new Bitmap(w, h, PixelFormat.Format32bppRgb)) {
            using (var g = Graphics.FromImage(b)) g.CopyFromScreen(x, y, 0, 0, new Size(w, h));
            b.Save(path, ImageFormat.Png);
        }
    }
    // How many pixels of a part of the screen are not white, as a screenshot sees it.
    public static int NotWhite(int x, int y, int w, int h) {
        int n = 0;
        using (var b = new Bitmap(w, h, PixelFormat.Format32bppRgb)) {
            using (var g = Graphics.FromImage(b)) g.CopyFromScreen(x, y, 0, 0, new Size(w, h));
            for (int i = 0; i < w * h; i++) if ((b.GetPixel(i % w, i / w).ToArgb() & 0xFFFFFF) != 0xFFFFFF) n++;
        }
        return n;
    }
    [StructLayout(LayoutKind.Sequential)] struct LUID { public uint low; public int high; }
    [StructLayout(LayoutKind.Sequential)] struct SCALE { public int type, size; public LUID adapter; public uint id; public int a, b, c; }
    [DllImport("user32")] static extern int GetDisplayConfigBufferSizes(uint flags, out uint paths, out uint modes);
    [DllImport("user32")] static extern int QueryDisplayConfig(uint flags, ref uint np, IntPtr p, ref uint nm, IntPtr m, IntPtr topology);
    [DllImport("user32")] static extern int DisplayConfigGetDeviceInfo(ref SCALE s);
    [DllImport("user32")] static extern int DisplayConfigSetDeviceInfo(ref SCALE s);
    static readonly int[] kScales = { 100, 125, 150, 175, 200, 225, 250, 300, 350, 400, 450, 500 };
    const int kPath = 72, kMode = 64;  // the sizes of DISPLAYCONFIG_PATH_INFO, which begins with the source, and _MODE_INFO
    // The scaling of the n-th monitor, set at once, as the display settings do it: with two kinds of request that are in
    // no header. 0 percent only reads.
    public static string SetScale(int monitor, int percent) {
        uint np, nm;
        GetDisplayConfigBufferSizes(2, out np, out nm);
        IntPtr paths = Marshal.AllocHGlobal((int)np * kPath), modes = Marshal.AllocHGlobal((int)nm * kMode);
        try {
            int e = QueryDisplayConfig(2, ref np, paths, ref nm, modes, IntPtr.Zero);
            if (e != 0 || monitor >= np) return "no monitor " + monitor + " (" + e + ", " + np + " paths)";
            var adapter = (LUID)Marshal.PtrToStructure(IntPtr.Add(paths, monitor * kPath), typeof(LUID));
            uint id = (uint)Marshal.ReadInt32(paths, monitor * kPath + 8);
            var get = new SCALE { type = -3, size = 32, adapter = adapter, id = id };
            if ((e = DisplayConfigGetDeviceInfo(ref get)) != 0) return "cannot read the scaling: " + e;
            int recommended = Math.Abs(get.a), was = kScales[recommended + get.b];
            if (percent == 0) return was + "%";
            var set = new SCALE { type = -4, size = 24, adapter = adapter, id = id, a = Array.IndexOf(kScales, percent) - recommended };
            e = DisplayConfigSetDeviceInfo(ref set);
            return was + "% -> " + percent + "%" + (e == 0 ? "" : " failed: " + e);
        } finally {
            Marshal.FreeHGlobal(paths);
            Marshal.FreeHGlobal(modes);
        }
    }
}

// Every call looks the device up anew: they come and go in these checks.
public static class Sound {
    [ComImport, Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")] class Enumerator { }
    [ComImport, Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IEnumerator {
        [PreserveSig] int EnumAudioEndpoints(int flow, int states, out ICollection all);
        [PreserveSig] int GetDefaultAudioEndpoint(int flow, int role, out IDevice device);
        [PreserveSig] int GetDevice([MarshalAs(UnmanagedType.LPWStr)] string id, out IDevice device);
    }
    [ComImport, Guid("0BD7A1BE-7A1A-44DB-8397-CC5392387B5E"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface ICollection { void GetCount(out uint n); void Item(uint i, out IDevice device); }
    [ComImport, Guid("D666063F-1587-4E43-81F1-B948E807363F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IDevice {
        [PreserveSig] int Activate(ref Guid iid, int context, IntPtr parameters, [MarshalAs(UnmanagedType.IUnknown)] out object o);
        void OpenPropertyStore(int access, out IStore store);
        void GetId([MarshalAs(UnmanagedType.LPWStr)] out string id);
        void GetState(out int state);
    }
    [StructLayout(LayoutKind.Sequential)] struct PROPERTYKEY { public Guid fmtid; public int pid; }
    [StructLayout(LayoutKind.Sequential)] struct PROPVARIANT { public short vt, r1, r2, r3; public IntPtr p, q; }
    [ComImport, Guid("886D8EEB-8CF2-4446-8D02-CDBA1DBDCF99"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IStore { void GetCount(out int n); void GetAt(int i, out PROPERTYKEY k); void GetValue(ref PROPERTYKEY k, out PROPVARIANT v); }
    [ComImport, Guid("5CDF2C82-841E-4546-9722-0CF74078229A"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IVolume {
        void Register(IntPtr c); void Unregister(IntPtr c); void GetChannelCount(out uint n);
        void SetLevel(float l, IntPtr context); void SetScalar(float l, IntPtr context);
        void GetLevel(out float l); void GetScalar(out float l);
        void SetChannelLevel(uint c, float l, IntPtr x); void SetChannelScalar(uint c, float l, IntPtr x);
        void GetChannelLevel(uint c, out float l); void GetChannelScalar(uint c, out float l);
        void SetMute(int mute, IntPtr context); void GetMute(out int mute);
    }
    [ComImport, Guid("C02216F6-8C67-4B5B-9D00-D008E73E0064"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IMeter { void GetPeakValue(out float p); }
    // What Windows' own sound settings use; in no header. Declared here apart from Mixbar, and with the formats.
    [ComImport, Guid("870AF99C-171D-4F9E-AF0D-E63DF40C2BC9")] class PolicyClient { }
    [ComImport, Guid("F8679F50-850A-41CF-9C72-430F290290C8"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IPolicy {
        [PreserveSig] int GetMixFormat([MarshalAs(UnmanagedType.LPWStr)] string id, out IntPtr format);
        [PreserveSig] int GetDeviceFormat([MarshalAs(UnmanagedType.LPWStr)] string id, int byDefault, out IntPtr format);
        [PreserveSig] int ResetDeviceFormat([MarshalAs(UnmanagedType.LPWStr)] string id);
        [PreserveSig] int SetDeviceFormat([MarshalAs(UnmanagedType.LPWStr)] string id, IntPtr device, IntPtr mix);
        [PreserveSig] int GetProcessingPeriod(); [PreserveSig] int SetProcessingPeriod();
        [PreserveSig] int GetShareMode(); [PreserveSig] int SetShareMode();
        [PreserveSig] int GetPropertyValue(); [PreserveSig] int SetPropertyValue();
        [PreserveSig] int SetDefaultEndpoint([MarshalAs(UnmanagedType.LPWStr)] string id, int role);
        [PreserveSig] int SetEndpointVisibility([MarshalAs(UnmanagedType.LPWStr)] string id, int visible);
    }

    static IEnumerator All() { return (IEnumerator)new Enumerator(); }
    static string IdOf(IDevice d) { string id; d.GetId(out id); return id; }
    static T Get<T>(string id) where T : class {
        IDevice d;
        object o;
        Guid iid = typeof(T).GUID;
        return All().GetDevice(id, out d) == 0 && d.Activate(ref iid, 23, IntPtr.Zero, out o) == 0 ? (T)o : null;
    }
    // Of the default outputs for console, multimedia and communications; "" where there is none.
    public static string[] Defaults() {
        var ids = new string[3];
        for (int role = 0; role < 3; role++) { IDevice d; ids[role] = All().GetDefaultAudioEndpoint(0, role, out d) == 0 ? IdOf(d) : ""; }
        return ids;
    }
    // "id|name" of each output that is there, sorted by id.
    public static string[] Outputs() {
        ICollection c;
        uint n;
        var all = new List<string>();
        if (All().EnumAudioEndpoints(0, 1, out c) != 0) return all.ToArray();
        c.GetCount(out n);
        for (uint i = 0; i < n; i++) {
            IDevice d; IStore s; PROPVARIANT v;
            c.Item(i, out d);
            d.OpenPropertyStore(0, out s);
            var name = new PROPERTYKEY { fmtid = new Guid("a45c254e-df1c-4efd-8020-67d146a850e0"), pid = 14 };
            s.GetValue(ref name, out v);
            all.Add(IdOf(d) + "|" + (v.vt == 31 ? Marshal.PtrToStringUni(v.p) : ""));
        }
        all.Sort(StringComparer.Ordinal);
        return all.ToArray();
    }
    public static void SetDefault(string id) {
        for (int role = 0; role < 3; role++) Marshal.ThrowExceptionForHR(((IPolicy)new PolicyClient()).SetDefaultEndpoint(id, role));
    }
    // "Disable" and "Enable" of an output in the sound settings.
    public static string Show(string id, bool visible) { return "0x" + ((IPolicy)new PolicyClient()).SetEndpointVisibility(id, visible ? 1 : 0).ToString("X8"); }
    public static float Volume(string id) { var v = Get<IVolume>(id); if (v == null) return -1; float l; v.GetScalar(out l); return l; }
    public static void SetVolume(string id, float l) { Get<IVolume>(id).SetScalar(l, IntPtr.Zero); }
    public static bool Muted(string id) { int m; Get<IVolume>(id).GetMute(out m); return m != 0; }
    public static void SetMuted(string id, bool m) { Get<IVolume>(id).SetMute(m ? 1 : 0, IntPtr.Zero); }
    // The loudest of a while.
    public static float Peak(string id, int ms) {
        var m = Get<IMeter>(id);
        float most = 0;
        for (int t = 0; m != null && t < ms; t += 20) { float p; m.GetPeakValue(out p); most = Math.Max(most, p); Thread.Sleep(20); }
        return most;
    }
    public static string Format(string id) {
        IntPtr f;
        int e = ((IPolicy)new PolicyClient()).GetDeviceFormat(id, 0, out f);
        if (e != 0 || f == IntPtr.Zero) return "0x" + e.ToString("X8");
        return Marshal.ReadInt32(f, 4) + " Hz, " + Marshal.ReadInt16(f, 14) + " bit, " + Marshal.ReadInt16(f, 2) + " channels";
    }
    // A WAVEFORMATEXTENSIBLE with two channels.
    static IntPtr Extensible(int rate, int container, int bits, string kind) {
        IntPtr f = Marshal.AllocCoTaskMem(40);
        int align = 2 * container / 8;
        Marshal.WriteInt16(f, 0, unchecked((short)0xFFFE));
        Marshal.WriteInt16(f, 2, 2);
        Marshal.WriteInt32(f, 4, rate);
        Marshal.WriteInt32(f, 8, rate * align);
        Marshal.WriteInt16(f, 12, (short)align);
        Marshal.WriteInt16(f, 14, (short)container);
        Marshal.WriteInt16(f, 16, 22);
        Marshal.WriteInt16(f, 18, (short)bits);
        Marshal.WriteInt32(f, 20, 3);
        Marshal.Copy(new Guid(kind).ToByteArray(), 0, IntPtr.Add(f, 24), 16);
        return f;
    }
    // The "default format" in the properties of a device. Returns what it is afterwards.
    public static string SetFormat(string id, int rate, int bits) {
        int e = ((IPolicy)new PolicyClient()).SetDeviceFormat(id, Extensible(rate, bits == 24 ? 32 : bits, bits, "00000001-0000-0010-8000-00aa00389b71"),
                                                              Extensible(rate, 32, 32, "00000003-0000-0010-8000-00aa00389b71"));
        return (e == 0 ? "" : "0x" + e.ToString("X8") + ", ") + Format(id);
    }
}

// Opens files in a store app by the app's id, several at once so that they are a queue. Opening them by name asks a new
// user which app to take.
public static class Apps {
    [ComImport, Guid("2E941141-7F97-4756-BA1D-9DECDE894A3D"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IApplicationActivationManager {
        [PreserveSig] int ActivateApplication([MarshalAs(UnmanagedType.LPWStr)] string app, [MarshalAs(UnmanagedType.LPWStr)] string arguments, int options, out int pid);
        [PreserveSig] int ActivateForFile([MarshalAs(UnmanagedType.LPWStr)] string app, IntPtr items, [MarshalAs(UnmanagedType.LPWStr)] string verb, out int pid);
    }
    [ComImport, Guid("45BA127D-10A8-46EA-8AB7-56EA9078943C")] class ApplicationActivationManager { }
    [DllImport("shell32", CharSet = CharSet.Unicode)] static extern int SHParseDisplayName(string name, IntPtr context, out IntPtr item, uint ask, out uint got);
    [DllImport("shell32")] static extern int SHCreateShellItemArrayFromIDLists(int count, IntPtr[] items, out IntPtr array);
    public static int Open(string app, string[] files) {
        var items = new IntPtr[files.Length];
        uint got;
        for (int i = 0; i < files.Length; i++) Marshal.ThrowExceptionForHR(SHParseDisplayName(files[i], IntPtr.Zero, out items[i], 0, out got));
        IntPtr array;
        int pid;
        Marshal.ThrowExceptionForHR(SHCreateShellItemArrayFromIDLists(items.Length, items, out array));
        Marshal.ThrowExceptionForHR(((IApplicationActivationManager)new ApplicationActivationManager()).ActivateForFile(app, array, "open", out pid));
        return pid;
    }
}

// What is in a file that Mixbar saved: 24 bit, 48 kHz, two channels.
public static class Wav {
    public static double Seconds(string path) { return (new System.IO.FileInfo(path).Length - 44) / 6.0 / 48000; }
    // The level of a sine of this frequency in dBFS, the loudest tenth of a second of the last `seconds`.
    public static double Level(string path, double hz, double seconds) {
        byte[] b = System.IO.File.ReadAllBytes(path);
        int data = 12;
        while (System.Text.Encoding.ASCII.GetString(b, data, 4) != "data") data += 8 + BitConverter.ToInt32(b, data + 4);
        data += 8;
        int frames = (b.Length - data) / 6, piece = 4800;
        double most = 0;
        for (int from = Math.Max(0, frames - (int)(seconds * 48000)); from + piece <= frames; from += piece) {
            double re = 0, im = 0;
            for (int i = 0; i < piece; i++) {
                int at = data + (from + i) * 6;
                double v = ((b[at] << 8 | b[at + 1] << 16 | b[at + 2] << 24) >> 8) / 8388608.0, a = 2 * Math.PI * hz * i / 48000;
                re += v * Math.Cos(a);
                im += v * Math.Sin(a);
            }
            most = Math.Max(most, 2 * Math.Sqrt(re * re + im * im) / piece);
        }
        return most > 0 ? 20 * Math.Log10(most) : -200;
    }
}
