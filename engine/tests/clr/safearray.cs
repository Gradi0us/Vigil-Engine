using System;
using System.Runtime.InteropServices;
class Program {
    [DllImport("oleaut32")] static extern int SafeArrayGetDim([MarshalAs(UnmanagedType.SafeArray)] int[] a);
    [DllImport("oleaut32")] static extern int SafeArrayGetElemsize([MarshalAs(UnmanagedType.SafeArray, SafeArraySubType = VarEnum.VT_VARIANT)] object[] a);
    [DllImport("oleaut32")] static extern int SafeArrayGetVartype([MarshalAs(UnmanagedType.SafeArray)] string[] a, out short vt);
    [DllImport("oleaut32", EntryPoint = "SafeArrayGetVartype")] static extern int VtSub([MarshalAs(UnmanagedType.SafeArray, SafeArraySubType = VarEnum.VT_DATE)] DateTime[] a, out short vt);
    [DllImport("oleaut32", EntryPoint = "SafeArrayGetVartype")] static extern int VtBool([MarshalAs(UnmanagedType.SafeArray)] bool[] a, out short vt);
    [DllImport("oleaut32", EntryPoint = "SafeArrayGetUBound")] static extern int Ub([MarshalAs(UnmanagedType.SafeArray)] int[,] a, int dim, out int ub);
    [DllImport("oleaut32", EntryPoint = "SafeArrayGetElement")] static extern int Get2([MarshalAs(UnmanagedType.SafeArray)] int[,] a, int[] ix, out int v);
    [DllImport("oleaut32")] static extern int SafeArrayCopy([MarshalAs(UnmanagedType.SafeArray)] double[] a, [MarshalAs(UnmanagedType.SafeArray)] out double[] b);
    [DllImport("oleaut32", EntryPoint = "SafeArrayCopy")] static extern int CopyStr([MarshalAs(UnmanagedType.SafeArray)] string[] a, [MarshalAs(UnmanagedType.SafeArray)] out string[] b);
    [DllImport("oleaut32", EntryPoint = "SafeArrayPutElement")] static extern int Put([In, Out, MarshalAs(UnmanagedType.SafeArray)] int[] a, ref int ix, ref int v);
    [DllImport("oleaut32", EntryPoint = "SafeArrayPutElement")] static extern int PutIn([MarshalAs(UnmanagedType.SafeArray)] int[] a, ref int ix, ref int v);
    [DllImport("oleaut32")] [return: MarshalAs(UnmanagedType.SafeArray)] static extern byte[] SafeArrayCreateVector(short vt, int lb, int n);
    [DllImport("oleaut32", EntryPoint = "SafeArrayCreateVector")] [return: MarshalAs(UnmanagedType.SafeArray)] static extern string[] Bad(short vt, int lb, int n);
    [DllImport("oleaut32")] static extern int VariantChangeType([MarshalAs(UnmanagedType.Struct)] out object d, [MarshalAs(UnmanagedType.Struct)] ref object s, short f, short vt);
    [DllImport("oleaut32")] static extern int VariantClear(IntPtr p);
    [DllImport("oleaut32", EntryPoint = "SafeArrayDestroy")] static extern int Destroy(IntPtr p);
    delegate int CB([MarshalAs(UnmanagedType.SafeArray)] int[] a, [MarshalAs(UnmanagedType.SafeArray)] ref string[] b);
    delegate int CBN(IntPtr a, ref IntPtr b);
    [StructLayout(LayoutKind.Sequential)] struct WithSa { public int A; [MarshalAs(UnmanagedType.SafeArray)] public string[] S; [MarshalAs(UnmanagedType.Struct)] public object V; }
    static object Round(object o) { IntPtr p = Marshal.AllocHGlobal(24); Marshal.GetNativeVariantForObject(o, p); int vt = Marshal.ReadInt16(p); var r = Marshal.GetObjectForNativeVariant(p); VariantClear(p); Marshal.FreeHGlobal(p); Console.Write(vt.ToString("x") + " "); return r; }
    static void Main() {
        short vt; int k; Console.WriteLine(SafeArrayGetDim(new[] { 1, 2 }) + " " + SafeArrayGetDim(null) + " " + SafeArrayGetElemsize(new object[] { 1, "a" })); SafeArrayGetVartype(new[] { "x" }, out vt); Console.Write(vt); VtSub(new[] { DateTime.Now }, out vt); Console.Write(" " + vt); VtBool(new[] { true }, out vt); Console.WriteLine(" " + vt);
        var m = new[,] { { 1, 2, 3 }, { 4, 5, 6 } }; Ub(m, 1, out k); Console.Write(k); Ub(m, 2, out k); Console.Write(" " + k); Get2(m, new[] { 1, 2 }, out k); Console.WriteLine(" " + k); Get2(m, new[] { 0, 1 }, out k); Console.WriteLine(k);
        double[] b; Console.WriteLine(SafeArrayCopy(new[] { 1.5, 2.5 }, out b) + " " + b.Length + " " + b[1]); string[] sb; CopyStr(new[] { "một", null, "" }, out sb); Console.WriteLine(sb.Length + sb[0] + (sb[1] == null) + (sb[2] == ""));
        var a = new[] { 1, 2, 3 }; int ix = 1, v = 99; Put(a, ref ix, ref v); Console.WriteLine(a[1]); v = 7; PutIn(a, ref ix, ref v); Console.WriteLine(a[1]); Console.WriteLine(SafeArrayCreateVector(17, 0, 4).Length);
        try { Bad(3, 0, 1); } catch (SafeArrayTypeMismatchException) { Console.WriteLine("lệch kiểu"); }
        object s = 12, d; Console.WriteLine(VariantChangeType(out d, ref s, 0, 8) + " " + d.GetType().Name + " " + d); s = "3.5"; VariantChangeType(out d, ref s, 0, 5); Console.WriteLine(d.GetType().Name);
        foreach (var o in new object[] { null, DBNull.Value, Type.Missing, 1, "s", 5m, true, new DateTime(2000, 1, 2), new IntPtr(5), new[] { 1, 2 }, new[] { true, false }, new[] { 1.25m, -7m }, new[] { 'a' }, new DateTime[] { new DateTime(2001, 2, 3) } }) { var r = Round(o); var ra = r as Array; Console.WriteLine(r == null ? "null" : r.GetType().Name + " " + (r is DateTime ? ((DateTime)r).Ticks.ToString() : ra != null ? ra.Length + " " + (ra.GetValue(0) is DateTime ? "ngày" : ra.GetValue(0)) : r)); }
        var lb = Array.CreateInstance(typeof(int), new[] { 2 }, new[] { 5 }); lb.SetValue(8, 6); var back = (Array)Round(lb); Console.WriteLine(back.GetLowerBound(0) + " " + back.GetValue(6));
        CB cb = (int[] x, ref string[] y) => { Console.Write(x.Length + " " + y[0] + " "); y = new[] { "ra", "hai" }; return x[0]; }; var fn = (CBN)Marshal.GetDelegateForFunctionPointer(Marshal.GetFunctionPointerForDelegate(cb), typeof(CBN)); IntPtr va = Marshal.AllocHGlobal(48); Marshal.GetNativeVariantForObject(new[] { 6, 7 }, va); Marshal.GetNativeVariantForObject(new[] { "vào" }, va + 24); IntPtr sa = Marshal.ReadIntPtr(va + 8), sb2 = Marshal.ReadIntPtr(va + 32); Console.Write(fn(sa, ref sb2) + " "); Marshal.WriteIntPtr(va + 32, sb2); Console.WriteLine(((string[])Marshal.GetObjectForNativeVariant(va + 24))[1]);
        var w = new WithSa { A = 3, S = new[] { "p", "q" }, V = 2.5 }; IntPtr q = Marshal.AllocHGlobal(Marshal.SizeOf(typeof(WithSa))); Marshal.StructureToPtr(w, q, false); var w2 = (WithSa)Marshal.PtrToStructure(q, typeof(WithSa)); Marshal.DestroyStructure(q, typeof(WithSa)); Console.WriteLine(Marshal.SizeOf(typeof(WithSa)) + " " + w2.A + w2.S[1] + w2.V);
        var big = new int[100000]; for (int i = 0; i < 200; i++) { big[5] = i; Round2(big, i); } Console.WriteLine("xong");
    }
    static void Round2(int[] x, int i) { IntPtr p = Marshal.AllocHGlobal(24); Marshal.GetNativeVariantForObject(x, p); var r = (int[])Marshal.GetObjectForNativeVariant(p); if (r[5] != i) Console.WriteLine("sai"); VariantClear(p); Marshal.FreeHGlobal(p); }
}
