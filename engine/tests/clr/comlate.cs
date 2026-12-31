// ref: Microsoft.CSharp.dll
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Reflection;
using System.Runtime.InteropServices;
// Đối tượng COM thật trong bộ nhớ gốc: chuyển mọi lời gọi IDispatch tới CCW của một đối tượng .NET, nên phía .NET chỉ thấy __ComObject.
unsafe class Fwd {
    delegate int Q(IntPtr me, Guid* g, IntPtr* o); delegate int R(IntPtr me); delegate int C(IntPtr me, IntPtr n); delegate int T(IntPtr me, uint i, uint l, IntPtr o); delegate int N(IntPtr me, IntPtr riid, IntPtr nm, uint n, uint l, IntPtr id); delegate int I(IntPtr me, int id, IntPtr riid, uint l, ushort f, IntPtr p, IntPtr r, IntPtr e, IntPtr a);
    static List<object> keep = new List<object>(); int refs = 1; public static int Alive; bool disp;
    static IntPtr P(Delegate d) { keep.Add(d); return Marshal.GetFunctionPointerForDelegate(d); }
    public static object Wrap(object inner, bool disp = true) { var f = new Fwd { disp = disp }; IntPtr d = Marshal.GetIDispatchForObject(inner); IntPtr* dv = *(IntPtr**)d; var names = (N)Marshal.GetDelegateForFunctionPointer(dv[5], typeof(N)); var inv = (I)Marshal.GetDelegateForFunctionPointer(dv[6], typeof(I));
        IntPtr* vt = (IntPtr*)Marshal.AllocHGlobal(8 * 8); vt[7] = (IntPtr)vt; IntPtr self = (IntPtr)(vt + 7); Alive++;
        vt[0] = P(new Q((IntPtr me, Guid* g, IntPtr* o) => { if (*g == new Guid("00000000-0000-0000-C000-000000000046") || (f.disp && *g == new Guid("00020400-0000-0000-C000-000000000046"))) { *o = self; f.refs++; return 0; } *o = IntPtr.Zero; return unchecked((int)0x80004002); }));
        vt[1] = P(new R(me => ++f.refs)); vt[2] = P(new R(me => { if (--f.refs == 0) Alive--; return f.refs; })); vt[3] = P(new C((me, n) => 0)); vt[4] = P(new T((a, b, c, e) => unchecked((int)0x80004001)));
        vt[5] = P(new N((me, riid, nm, n, l, id) => names(d, riid, nm, n, l, id))); vt[6] = P(new I((me, id, riid, l, fl, p, r, e, a) => inv(d, id, riid, l, fl, p, r, e, a)));
        var o2 = Marshal.GetObjectForIUnknown(self); Marshal.Release(self); return o2; }
}
[ComImport, Guid("00020400-0000-0000-C000-000000000046"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)] public interface IDisp { } public class Holder { public readonly IDisp D; public Holder(IDisp d) { D = d; } }
[ComVisible(true)] public class Calc {
    public int Total { get; set; } public string Name = "calc"; int[] cells = new int[8]; public Calc Child { get { return new Calc { Name = "con" }; } }
    public int Add(int a, int b) { return a + b; } public string Join(string a, object b) { return a + "/" + (b == null ? "null" : b.GetType().Name + ":" + Convert.ToString(b, CultureInfo.InvariantCulture)); }
    public void Swap(ref int a, ref string b) { a = a * 2; b = b + "!"; } public int this[int i] { get { return cells[i]; } set { cells[i] = value; } }
    public void Fail() { throw new InvalidOperationException("hỏng rồi"); } public object Echo(object o) { return o; } public string Kind(object o) { return o == null ? "null" : o.GetType().FullName; } [DispId(77)] public string Id77() { return "77"; }
    public int[] Range(int n) { var v = new int[n]; for (int i = 0; i < n; i++) v[i] = i * i; return v; } public double Half(double x) { return x / 2; } public string Opt(int a, int b = 5) { return a + ":" + b; } [ComVisible(false)] public int Hidden() { return 1; }
}
class Program {
    static object Call(object o, string n, BindingFlags f, params object[] a) { return o.GetType().InvokeMember(n, f, null, o, a); }
    const BindingFlags M = BindingFlags.InvokeMethod, G = BindingFlags.GetProperty, S = BindingFlags.SetProperty;
    static void Try(string s, Action a) { try { a(); Console.WriteLine(s + ": không lỗi"); } catch (Exception e) { Console.WriteLine("{0}: {1} {2:x8} {3} | {4}", s, e.GetType().Name, e is COMException ? ((COMException)e).ErrorCode : 0, e.Message, e.InnerException == null ? "" : e.InnerException.GetType().Name + " " + e.InnerException.HResult.ToString("x8") + " " + e.InnerException.Message); } }
    static void Main() {
        CultureInfo.DefaultThreadCurrentCulture = CultureInfo.InvariantCulture; var real = new Calc(); object c = Fwd.Wrap(real); Console.WriteLine(c.GetType() + " " + Marshal.IsComObject(c) + " " + c.GetType().IsCOMObject);
        Console.WriteLine(Call(c, "Add", M, 2, 3)); Console.WriteLine(Call(c, "add", M, (short)4, "5")); Call(c, "Total", S, 42); Console.WriteLine(Call(c, "Total", G) + " " + real.Total); Call(c, "Name", S, "mới"); Console.WriteLine(Call(c, "Name", G));
        foreach (var v in new object[] { null, DBNull.Value, true, (sbyte)-1, (byte)200, (short)-5, (ushort)6, 'x', 7, 8u, -9L, 10UL, 1.5f, 2.5, 12.34m, "chữ", new DateTime(2026, 12, 31, 8, 30, 0), DayOfWeek.Friday, new CurrencyWrapper(3.5m), new ErrorWrapper(5), new[] { "a", "b" }, new object[] { 1, "x", null }, new[,] { { 1, 2, 3 }, { 4, 5, 6 } } }) {
            var r = Call(c, "Echo", M, v); var a = r as Array; Console.WriteLine((v == null ? "null" : v.GetType().Name) + " -> " + (r == null ? "null" : r.GetType().Name + " " + (a == null ? Convert.ToString(r, CultureInfo.InvariantCulture) : a.Rank + "/" + a.Length + ":" + Show(a)))); }
        Console.WriteLine(Call(c, "Join", M, "a", 1.5)); Console.WriteLine(Call(c, "Kind", M, real)); Console.WriteLine(Call(c, "Echo", M, real) == (object)real); Console.WriteLine(Call(c, "Echo", M, c) == c); Console.WriteLine(((int[])Call(c, "Range", M, 5))[4]);
        var ar = new object[] { 21, "ok" }; var pm = new ParameterModifier(2); pm[0] = pm[1] = true; c.GetType().InvokeMember("Swap", M, null, c, ar, new[] { pm }, null, null); Console.WriteLine(ar[0] + " " + ar[1]);
        Console.WriteLine(c.GetType().InvokeMember("Opt", M, null, c, new object[] { 9, 1 }, null, null, new[] { "b" }) + " " + Call(c, "Opt", M, 3)); Console.WriteLine(Call(c, "[DISPID=77]", M)); Console.WriteLine(Call(c, "Half", M, 5));
        Try("không có", () => Call(c, "Nope", M)); Try("ẩn", () => Call(c, "Hidden", M)); Try("ném", () => Call(c, "Fail", M)); Try("sai kiểu", () => Call(c, "Add", M, "x", 1)); Try("thiếu", () => Call(c, "Add", M, 1)); Try("không IDispatch", () => Call(Fwd.Wrap(real, false), "Add", M, 1, 2)); Try("cờ", () => Call(c, "Total", G | S, 1));
        dynamic d = c; Console.WriteLine(d.Add(10, 20)); d.Total = 5; d.Total += 3; Console.WriteLine(d.Total); d[2] = 11; Console.WriteLine(d[2] + real[2]); Console.WriteLine(d.Join("k", "v").Length); Console.WriteLine(d.Opt(b: 7, a: 1)); Console.WriteLine(d.Child.Name); string s = d.Name; Console.WriteLine(s); foreach (var x in d.Range(3)) Console.Write(x + ","); Console.WriteLine();
        for (int i = 0; i < 2000; i++) d.Total = d.Add(d.Total, 1); Console.WriteLine(d.Total); Try("dynamic không có", () => d.Nope()); Try("dynamic ném", () => d.Fail()); d = "chuỗi"; Console.WriteLine(d.Length); d = real; Console.WriteLine(d.Add(1, 1));
        IntPtr p = Marshal.GetIDispatchForObject(real); Console.WriteLine(Marshal.GetObjectForIUnknown(p) == (object)real); Marshal.Release(p); Try("delegate", () => Marshal.GetIDispatchForObject(new Hid()));
        Console.WriteLine(((Holder)Activator.CreateInstance(typeof(Holder), c)).D == c); Console.WriteLine(typeof(IDisp).IsInstanceOfType(c) + " " + typeof(IDisposable).IsInstanceOfType(c));
        d = null; Marshal.FinalReleaseComObject(c); Try("đã nhả", () => Call(c, "Add", M, 1, 2)); Console.WriteLine(Fwd.Alive);
    }
    static string Show(Array a) { var s = ""; foreach (var x in a) s += (x ?? "null") + ","; return s; }
    [ComVisible(false)] public class Hid { }
}
