using System;
using System.Runtime.InteropServices;
// Hai phía COM trong một tiến trình: bảng hàm của CCW được gọi qua delegate như mã Windows vẫn gọi.
[ComImport, Guid("7a5b1c00-0000-4000-8000-000000000001"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)] interface ITest { void Pt([In, Out] Point p); void Cfg([Out, MarshalAs(UnmanagedType.LPArray, SizeConst = 2)] int[] a); int[] Sq(int n); void Both([In, Out] ref object v); }
[StructLayout(LayoutKind.Sequential)] public class Point { public int X, Y; }
[StructLayout(LayoutKind.Sequential, Size = 32)] class B0 { public int A; } [StructLayout(LayoutKind.Sequential, Size = 32)] class D0 : B0 { public int C; }
public interface IShow { void Seen(); [ComVisible(false)] void Hidden(); }
[ClassInterface(ClassInterfaceType.None)] public class Shown : IShow { [ComVisible(false)] public void Seen() { } public void Hidden() { } }
class Impl : ITest { public void Pt(Point p) { p.X = -p.X; p.Y *= 2; } public void Cfg(int[] a) { a[0] = 5; a[1] = 6; } public int[] Sq(int n) { var r = new int[n]; for (int i = 0; i < n; i++) r[i] = i * i; return r; } public void Both(ref object v) { v = v + "!"; } }
unsafe class Program {
    delegate int FPt(IntPtr me, int* p); delegate int FA(IntPtr me, int* a); delegate int FSq(IntPtr me, int n, out IntPtr sa); delegate int FV(IntPtr me, IntPtr v); delegate int FN(IntPtr me, Guid* g, IntPtr* nm, int n, int l, int* id);
    delegate int CbArr(ref int n, [MarshalAs(UnmanagedType.LPArray, SizeParamIndex = 0)] ref string[] a);
    [DllImport("oleaut32", EntryPoint = "VariantCopy")] static extern int CopyDefault(IntPtr d, object s); [DllImport("oleaut32")] static extern int VariantClear(IntPtr p);
    [DllImport("oleaut32", EntryPoint = "VariantCopy")] static extern int CopyArr(IntPtr d, [MarshalAs(UnmanagedType.LPArray)] object[] s);
    [DllImport("kernel32", EntryPoint = "RtlZeroMemory")] static extern void Zero1(ref int[] a, IntPtr n);
    static T Fn<T>(IntPtr p, int slot) { return (T)(object)Marshal.GetDelegateForFunctionPointer((*(IntPtr**)p)[slot], typeof(T)); }
    static int Id(IntPtr p, string s) { IntPtr nm = Marshal.StringToHGlobalUni(s); int id; Guid g = Guid.Empty; int hr = Fn<FN>(p, 5)(p, &g, &nm, 1, 0, &id); Marshal.FreeHGlobal(nm); return hr; }
    static void Main() {
        IntPtr t = Marshal.GetComInterfaceForObject(new Impl(), typeof(ITest)); int* xy = stackalloc int[2]; xy[0] = 7; xy[1] = 8; Console.WriteLine(Fn<FPt>(t, 3)(t, xy) + " " + xy[0] + " " + xy[1]);
        Console.WriteLine(Fn<FA>(t, 4)(t, xy) + " " + xy[0] + " " + xy[1]); IntPtr v = Marshal.AllocHGlobal(48), sa; Console.Write(Fn<FSq>(t, 5)(t, 4, out sa)); Marshal.WriteInt64(v, 0x2003); Marshal.WriteIntPtr(v + 8, sa); Console.WriteLine(" " + ((int[])Marshal.GetObjectForNativeVariant(v))[3]); VariantClear(v);
        Marshal.GetNativeVariantForObject("a", v); Console.WriteLine(Fn<FV>(t, 6)(t, v) + " " + Marshal.GetObjectForNativeVariant(v)); VariantClear(v); Marshal.Release(t);
        CopyDefault(v, 12.5); Console.WriteLine(Marshal.GetObjectForNativeVariant(v)); VariantClear(v); CopyArr(v, new object[] { "đầu", 2 }); Console.WriteLine(Marshal.GetObjectForNativeVariant(v)); VariantClear(v);
        Console.WriteLine(Marshal.SizeOf(typeof(B0)) + " " + Marshal.SizeOf(typeof(D0)) + " " + Marshal.OffsetOf(typeof(D0), "A") + " " + Marshal.OffsetOf(typeof(D0), "C"));
        IntPtr d = Marshal.GetIDispatchForObject(new Shown()), u = Marshal.GetIUnknownForObject(new Shown()); Console.WriteLine(Id(d, "seen").ToString("x") + " " + Id(d, "hidden").ToString("x"));
        int[] z = { 1, 2 }; Zero1(ref z, (IntPtr)8); Console.WriteLine(z == null);
    }
}
