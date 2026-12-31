// Đo tốc độ: mỗi mục in mili giây và kết quả để so giữa các bộ chạy.
using System; using System.Collections.Generic; using System.Diagnostics; using System.Linq; using System.Text;
abstract class Sh { public abstract double Area(); } class Ci : Sh { double r = 2; public override double Area() { return r * r * 3.14; } } class Sq : Sh { double a = 3; public override double Area() { return a * a; } } interface IV { int Get(int x); } class IA : IV { public int Get(int x) { return x + 1; } } class IB : IV { public int Get(int x) { return x ^ 3; } } class Node { public Node l, r; public int v; } struct V3 { public double x, y, z; public V3(double a, double b, double c) { x = a; y = b; z = c; } public static V3 operator +(V3 a, V3 b) { return new V3(a.x + b.x, a.y + b.y, a.z + b.z); } public double Dot(V3 b) { return x * b.x + y * b.y + z * b.z; } }
class B {
    static void Run(string n, Func<object> f) { var s = Stopwatch.StartNew(); object r = f(); Console.WriteLine("{0,-12}{1,8} ms  {2}", n, s.ElapsedMilliseconds, r); }
    static int Fib(int n) { return n < 2 ? n : Fib(n - 1) + Fib(n - 2); } static Node Mk(int d) { var n = new Node { v = d }; if (d > 0) { n.l = Mk(d - 1); n.r = Mk(d - 1); } return n; } static int Cnt(Node n) { return n == null ? 0 : 1 + Cnt(n.l) + Cnt(n.r); }
    static void Main() {
        Run("loop", () => { long s = 0; for (int i = 0; i < 100000000; i++) s += i ^ (i >> 3); return s; });
        Run("fib", () => Fib(32));
        Run("sieve", () => { int c = 0; for (int k = 0; k < 5; k++) { var p = new bool[2000000]; c = 0; for (int i = 2; i < p.Length; i++) if (!p[i]) { c++; for (int j = i + i; j < p.Length; j += i) p[j] = true; } } return c; });
        Run("matrix", () => { int n = 160; var a = new double[n, n]; var b = new double[n, n]; var c = new double[n, n]; for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) { a[i, j] = i + j; b[i, j] = i - j; } for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) { double s = 0; for (int k = 0; k < n; k++) s += a[i, k] * b[k, j]; c[i, j] = s; } return c[5, 7]; });
        Run("mandel", () => { int t = 0; for (int y = 0; y < 200; y++) for (int x = 0; x < 200; x++) { double cr = x / 100.0 - 1.5, ci = y / 100.0 - 1, zr = 0, zi = 0; int i = 0; while (i < 200 && zr * zr + zi * zi < 4) { double q = zr * zr - zi * zi + cr; zi = 2 * zr * zi + ci; zr = q; i++; } t += i; } return t; });
        Run("virtual", () => { Sh[] s = { new Ci(), new Sq() }; double t = 0; for (int i = 0; i < 10000000; i++) t += s[i & 1].Area(); return t; });
        Run("iface", () => { IV[] s = { new IA(), new IB() }; int t = 0; for (int i = 0; i < 10000000; i++) t = s[i & 1].Get(t); return t; });
        Run("deleg", () => { Func<int, int> f = x => x + 3; int t = 0; for (int i = 0; i < 10000000; i++) t = f(t); return t; });
        Run("alloc", () => { int t = 0; for (int i = 0; i < 10000000; i++) t += new Node { v = i }.v; return t; });
        Run("tree", () => { int c = 0; for (int i = 0; i < 10; i++) c += Cnt(Mk(16)); return c; });
        Run("struct", () => { var s = new V3(0, 0, 0); var d = new V3(1, 2, 3); double t = 0; for (int i = 0; i < 5000000; i++) { s = s + d; t += s.Dot(d); } return t; });
        Run("list", () => { long t = 0; for (int k = 0; k < 10; k++) { var l = new List<int>(); for (int i = 0; i < 500000; i++) l.Add(i); for (int i = 0; i < l.Count; i++) t += l[i]; foreach (int x in l) t -= x / 2; } return t; });
        Run("dict", () => { var d = new Dictionary<int, int>(); for (int i = 0; i < 500000; i++) d[i * 7] = i; long t = 0; for (int i = 0; i < 1000000; i++) { int v; if (d.TryGetValue(i, out v)) t += v; } return t; });
        Run("strdict", () => { var d = new Dictionary<string, int>(); for (int i = 0; i < 200000; i++) d["k" + i % 5000] = i; return d.Count + d["k77"]; });
        Run("string", () => { var sb = new StringBuilder(); for (int i = 0; i < 300000; i++) { sb.Append(i); sb.Append(','); } var s = sb.ToString(); return s.Split(',').Length + s.IndexOf("299999") + s.Replace("9", "x").Length; });
        Run("sort", () => { var r = new Random(1); var a = new int[500000]; for (int i = 0; i < a.Length; i++) a[i] = r.Next(); Array.Sort(a); var l = a.Take(100000).Select(x => x % 1000).ToList(); l.Sort((x, y) => y - x); return a[1000] + l[5]; });
        Run("linq", () => Enumerable.Range(0, 2000000).Where(x => x % 3 == 0).Select(x => x * 2L).Sum());
        Run("except", () => { int c = 0; for (int i = 0; i < 20000; i++) try { throw new InvalidOperationException(); } catch (InvalidOperationException) { c++; } return c; });
        Run("bytes", () => { var a = new byte[1 << 20]; uint h = 0; for (int k = 0; k < 20; k++) for (int i = 0; i < a.Length; i++) { a[i] = (byte)(i + k); h = h * 31 + a[i]; } return h; });
    }
}
