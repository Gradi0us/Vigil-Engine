// Đo những mẫu mã mà bản dịch ARM64 hay phải nhường vòng thông dịch: finally, lock, giao diện nhiều lớp, struct lớn, trường tĩnh kiểu struct...
using System; using System.Collections.Generic; using System.Diagnostics; using System.Linq; using System.Runtime.CompilerServices;
interface IA { int Get(int x); } class C0 : IA { public int Get(int x) { return x + 1; } } class C1 : IA { public int Get(int x) { return x ^ 1; } } class C2 : IA { public int Get(int x) { return x + 2; } } class C3 : IA { public int Get(int x) { return x - 1; } } class C4 : C3 { }
struct Big { public long a, b, c, d, e, f, g, h, i, j; } struct Mid { public long a, b, c; public Mid(long x) { a = x; b = x + 1; c = x + 2; } } class Res : IDisposable { public int n; public void Dispose() { n++; } } class G<T> { public static T v; }
class B2 {
    static void Run(string n, Func<object> f) { var s = Stopwatch.StartNew(); object r = f(); Console.WriteLine("{0,-12}{1,8} ms  {2}", n, s.ElapsedMilliseconds, r); }
    static Mid sm = new Mid(5); static Big sb; static int cnt; static object lk = new object(); [MethodImpl(MethodImplOptions.Synchronized)] static void Sync() { cnt++; }
    [MethodImpl(MethodImplOptions.NoInlining)] static int Fin(int x) { try { return x + 1; } finally { cnt++; } }
    static int Ack(int m, int n) { return m == 0 ? n + 1 : n == 0 ? Ack(m - 1, 1) : Ack(m - 1, Ack(m, n - 1)); }
    static unsafe int Stk(int n) { byte* p = stackalloc byte[64]; for (int i = 0; i < 8; i++) p[i] = (byte)(n + i); return p[7]; }
    static void Main() {
        Run("ack", () => { int t = 0; for (int i = 0; i < 20; i++) t += Ack(2, 300); return t; });
        Run("finally", () => { int t = 0; for (int i = 0; i < 1000000; i++) t = Fin(t); return t + cnt; });
        Run("using", () => { var r = new Res(); for (int i = 0; i < 1000000; i++) using (r) r.n++; return r.n; });
        Run("lock", () => { int t = 0; for (int i = 0; i < 500000; i++) lock (lk) t++; return t; });
        Run("sync", () => { cnt = 0; for (int i = 0; i < 500000; i++) Sync(); return cnt; });
        Run("mega", () => { IA[] s = { new C0(), new C1(), new C2(), new C3() }; int t = 0; for (int i = 0; i < 2000000; i++) t = s[i & 3].Get(t); return t; });
        Run("isinst", () => { object[] s = { new C0(), new C1(), "x", new C3(), new C4() }; int t = 0; for (int i = 0; i < 2000000; i++) { if (s[i % 5] is IA) t++; if (s[i % 5] is C3) t += 3; } return t; });
        Run("bigstruct", () => { var a = new Big[8]; var x = new Big { a = 1, j = 2 }; for (int i = 0; i < 1000000; i++) { x.a += i; a[i & 7] = x; x = a[(i + 1) & 7]; sb = x; x.j += sb.a; } return x.a + x.j; });
        Run("staticstruct", () => { long t = 0; for (int i = 0; i < 1000000; i++) { var m = sm; m.a += i; sm = m; t += m.c; } return t + sm.a; });
        Run("nullable", () => { int? v = 0; object o = 5; for (int i = 0; i < 1000000; i++) { v += i; int? w = (int?)o; v -= w; } return v; });
        Run("multicast", () => { int t = 0; Action f = () => t++; f += () => t += 2; for (int i = 0; i < 500000; i++) f(); return t; });
        Run("stackalloc", () => { int t = 0; for (int i = 0; i < 1000000; i++) t += Stk(i); return t; });
        Run("mdstruct", () => { var a = new Mid[16, 16]; long t = 0; for (int i = 0; i < 1000000; i++) { a[i & 15, i >> 4 & 15] = new Mid(i); t += a[i >> 4 & 15, i & 15].b; } return t; });
        Run("hashcode", () => { int t = 0; object[] o = { "abc", 5, 7L, new object() }; for (int i = 0; i < 1000000; i++) t += o[i % 3].GetHashCode() & 1; return t; });
        Run("decimal", () => { decimal d = 0; for (int i = 0; i < 200000; i++) d += i * 1.5m; return d; });
        Run("date", () => { var d = new DateTime(2020, 1, 1); long t = 0; for (int i = 0; i < 300000; i++) { d = d.AddDays(1); if (d.Year > 2100) d = new DateTime(2020, 1, 1); t += d.Day; } return t; });
        Run("copy", () => { var a = new byte[256]; var b = new byte[256]; for (int i = 0; i < 1000000; i++) Buffer.BlockCopy(a, 0, b, 0, 128); return b[3]; });
        Run("array", () => { var a = new int[1024]; int t = 0; for (int k = 0; k < 5000; k++) for (int i = 1; i < a.Length; i++) { a[i] = a[i] + a[i - 1] + k; t ^= a[i]; } return t; });
        Run("fields", () => { var n = new long[1]; var r = new Res(); for (int i = 0; i < 10000000; i++) { r.n += i; r.n ^= r.n >> 3; } return r.n; });
        Run("vfloat", () => { float x = 0, y = 1, z = 2; for (int i = 0; i < 10000000; i++) { x = x * 0.5f + y; y = y * 0.25f + z; z = (float)Math.Sqrt(x * x + y * y); } return (int)(x + y + z); });
        Run("ulongconv", () => { ulong t = 0; double d = 1; for (int i = 0; i < 2000000; i++) { t += (ulong)d; d += 1.5; } return t; });
        Run("newarr", () => { int t = 0; for (int i = 0; i < 2000000; i++) t += new int[i & 15].Length; return t; });
        Run("box", () => { int t = 0; for (int i = 0; i < 3000000; i++) { object o = i; t += (int)o; } return t; });
        Run("foreach", () => { var l = Enumerable.Range(0, 1000).ToList(); IEnumerable<int> e = l; long t = 0; for (int k = 0; k < 1000; k++) foreach (var x in e) t += x; return t; });
        Run("gstatic", () => { for (int i = 0; i < 5000000; i++) { G<int>.v += i; G<long>.v ^= i; } return G<int>.v + G<long>.v; });
        Run("switchstr", () => { string[] s = { "one", "two", "three", "four" }; int t = 0; for (int i = 0; i < 1000000; i++) switch (s[i & 3]) { case "one": t++; break; case "two": t += 2; break; case "three": t += 3; break; } return t; });
    }
}
