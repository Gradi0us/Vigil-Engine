// Card màn hình: D3D9, DXGI, EnumDisplayDevices và registry phải khai cùng tên, cùng mã, cùng phiên bản driver như trên Windows có card.
// Gọi COM qua con trỏ hàm trong bảng ảo, nên thử luôn GetDelegateForFunctionPointer và marshal cấu trúc có mảng, chuỗi cố định.
using System; using System.Runtime.InteropServices; using Microsoft.Win32;
static class P {
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Ansi)] struct Ident {
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 512)] public string Driver, Description; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string DeviceName;
        public long Version; public uint Vendor, Device, SubSys, Rev; public Guid Id; public uint Whql; }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct Desc1 {
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string Description; public uint Vendor, Device, SubSys, Rev; public UIntPtr Vram, Sys, Shared; public long Luid; public uint Flags; }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] struct Dd {
        public int Cb; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 32)] public string Name; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string Text; public uint Flags;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string Id; [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)] public string Key; }
    [DllImport("d3d9.dll")] static extern IntPtr Direct3DCreate9(uint v);
    [DllImport("dxgi.dll")] static extern int CreateDXGIFactory1(ref Guid g, out IntPtr f);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool EnumDisplayDevices(string d, uint i, ref Dd o, uint f);
    delegate int GetIdent(IntPtr o, uint i, uint f, out Ident id); delegate int EnumAdapters1(IntPtr o, uint i, out IntPtr a); delegate int GetDesc1(IntPtr o, out Desc1 d);
    delegate int CheckInterface(IntPtr o, ref Guid g, out long v); delegate uint Release(IntPtr o);
    static T Fn<T>(IntPtr o, int k) { return (T)(object)Marshal.GetDelegateForFunctionPointer(Marshal.ReadIntPtr(Marshal.ReadIntPtr(o), k * IntPtr.Size), typeof(T)); }
    static string Ver(long v) { return (v >> 48) + "." + (v >> 32 & 65535) + "." + (v >> 16 & 65535) + "." + (v & 65535); }
    static void Main() {
        IntPtr d = Direct3DCreate9(32), f, a; Ident id; Console.WriteLine("d3d9 {0} {1:x}", d != IntPtr.Zero, Fn<GetIdent>(d, 5)(d, 0, 0, out id));
        Console.WriteLine("{0} {1} {2}", Marshal.SizeOf(typeof(Ident)), id.Driver.EndsWith(".dll"), id.DeviceName);
        Guid g = new Guid("770aae78-f26f-4dba-a829-253c83d1b387"); Console.WriteLine("dxgi {0:x} {1:x}", CreateDXGIFactory1(ref g, out f), Fn<EnumAdapters1>(f, 12)(f, 0, out a));
        Desc1 x; Console.WriteLine("desc {0:x}", Fn<GetDesc1>(a, 10)(a, out x)); long v; g = new Guid("9b7e4c0f-342c-4106-a19f-4f2704f689f0"); Console.WriteLine("d3d10 {0:x}", Fn<CheckInterface>(a, 9)(a, ref g, out v));
        Dd dd = new Dd(); dd.Cb = Marshal.SizeOf(dd); Console.WriteLine("display {0} {1} {2}", EnumDisplayDevices(null, 0, ref dd, 0), dd.Name, dd.Flags & 5);
        Console.WriteLine("name {0} {1}", id.Description == x.Description, dd.Text == x.Description);
        Console.WriteLine("id {0} {1}", id.Vendor == x.Vendor && id.Device == x.Device, dd.Id == string.Format("PCI\\VEN_{0:X4}&DEV_{1:X4}&SUBSYS_{2:X8}&REV_{3:X2}", x.Vendor & 65535, x.Device & 65535, x.SubSys, x.Rev));
        const string top = "\\Registry\\Machine\\"; Console.WriteLine("key {0}", dd.Key.StartsWith(top, StringComparison.OrdinalIgnoreCase));
        using (RegistryKey k = Registry.LocalMachine.OpenSubKey(dd.Key.Substring(top.Length))) Console.WriteLine("registry {0} {1}", (string)k.GetValue("DriverDesc") == x.Description, (string)k.GetValue("DriverVersion") == Ver(v));
        Console.WriteLine("version {0}", id.Version == v);
        Console.WriteLine("release {0} {1}", Fn<Release>(a, 2)(a), Fn<Release>(d, 2)(d));
    }
}
