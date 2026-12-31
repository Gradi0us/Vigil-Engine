// Đo riêng từng phần: gọi hàm, cấp phát, GC, ngoại lệ, ép kiểu, khoá. Mỗi mục in mili giây và kết quả để so giữa các bộ chạy.
using System; using System.Collections.Generic; using System.Diagnostics; using System.Text;
abstract class Op { public abstract int Do(int x, int y); public virtual int Twice(int x) { return Do(x, x) + 1; } } class Add : Op { public int k; public override int Do(int x, int y) { k += x; for (int i = 0; i < 1; i++) k ^= y; return k; } } class Mul : Op { public int k = 1; public override int Do(int x, int y) { k = k * 31 + x; for (int i = 0; i < 1; i++) k ^= y; return k; } } class Xor : Op { int k; public override int Do(int x, int y) { k ^= x; for (int i = 0; i < 1; i++) k += y; return k; } }
interface IW { int W(int x); } class W0 : IW { int s; public int W(int x) { for (int i = 0; i < 1; i++) s += x; return s; } } class W1 : IW { int s; public int W(int x) { for (int i = 0; i < 1; i++) s ^= x; return s; } } class W2 : IW { int s; public int W(int x) { for (int i = 0; i < 1; i++) s -= x; return s; } } class W3 : IW { int s; public int W(int x) { for (int i = 0; i < 1; i++) s = s * 3 + x; return s; } }
class Leaf { public object a, b; public int v; } class Big { public long a, b, c, d, e, f, g, h; public Big next; } struct Pt { public int x, y; public override int GetHashCode() { return x * 31 + y; } public override bool Equals(object o) { return o is Pt && ((Pt)o).x == x && ((Pt)o).y == y; } }
class B2 {
    static string only; // tham số đầu: chỉ chạy mục này
    static void Run(string n, Func<object> f) { if (only != null && only != n) return; GC.Collect(); var s = Stopwatch.StartNew(); object r = f(); Console.WriteLine("{0,-12}{1,8} ms  {2}", n, s.ElapsedMilliseconds, r); }
    static int Deep(int n) { if (n == 0) throw new ArgumentException("sâu"); return Deep(n - 1) + 1; }
    static int Fin(int n) { try { if (n == 0) throw new Exception("x"); return Fin(n - 1); } finally { cnt++; } } static int cnt;
    static Leaf Mk(int d) { var l = new Leaf { v = d }; if (d > 0) { l.a = Mk(d - 1); l.b = Mk(d - 1); } return l; }
    static int Sum(params int[] v) { int s = 0; foreach (int x in v) s += x; return s; } static T Id<T>(T x) { for (int i = 0; i < 1; i++) cnt++; return x; }
    static void Main(string[] av) {
        if (av.Length > 0) only = av[0];
        Run("vcall3", () => { Op[] s = { new Add(), new Mul(), new Xor() }; int t = 0; for (int i = 0, k = 0; i < 6000000; i++) { t += s[k].Do(i, t); if (++k == 3) k = 0; } return t; });
        Run("iface4", () => { IW[] s = { new W0(), new W1(), new W2(), new W3() }; int t = 0; for (int i = 0; i < 6000000; i++) t += s[i & 3].W(i); return t; });
        Run("throwdeep", () => { int c = 0; for (int i = 0; i < 20000; i++) try { Deep(10); } catch (ArgumentException e) { c += e.Message.Length; } return c; });
        Run("throwfin", () => { cnt = 0; for (int i = 0; i < 20000; i++) try { Fin(5); } catch (Exception) { } return cnt; });
        Run("nullref", () => { int c = 0; string s = null; for (int i = 0; i < 20000; i++) try { c += s.Length; } catch (NullReferenceException) { c++; } return c; });
        Run("box", () => { long t = 0; object o = 0; for (int i = 0; i < 6000000; i++) { o = i; t += (int)o; } return t; });
        Run("cast", () => { object[] a = { "a", new Leaf(), new int[1], new List<int>() }; int t = 0; for (int i = 0; i < 6000000; i++) { object o = a[i & 3]; if (o is string) t++; else if (o is IList<int>) t += 2; else if (o is Leaf) t += 3; } return t; });
        Run("arrays", () => { int t = 0; for (int i = 0; i < 3000000; i++) t += Sum(i, 1, 2); return t; });
        Run("strcat", () => { int t = 0; for (int i = 0; i < 1000000; i++) { string s = "k" + i; t += s.Length; } return t; });
        Run("bigobj", () => { Big h = null; for (int i = 0; i < 2000000; i++) { var b = new Big { a = i }; if ((i & 63) == 0) { b.next = h; h = b; } } int n = 0; for (; h != null; h = h.next) n++; return n; });
        Run("livegc", () => { var keep = Mk(20); int t = 0; for (int i = 0; i < 10000000; i++) t += new Leaf { v = i }.v; return t + keep.v; });
        Run("fullgc", () => { var keep = Mk(20); for (int i = 0; i < 10; i++) GC.Collect(); return keep.v; });
        Run("larray", () => { long t = 0; for (int i = 0; i < 4000; i++) { var a = new byte[200000]; a[i] = 1; t += a.Length + a[i]; } return t; });
        Run("lock", () => { object l = new object(); int t = 0; for (int i = 0; i < 4000000; i++) lock (l) t++; return t; });
        Run("structkey", () => { var d = new Dictionary<Pt, int>(); for (int i = 0; i < 300000; i++) { var p = new Pt { x = i % 1000, y = i % 7 }; int v; d.TryGetValue(p, out v); d[p] = v + 1; } return d.Count; });
        Run("generic", () => { int t = 0; for (int i = 0; i < 6000000; i++) t += Id(i) + (Id("a") == null ? 1 : 0); return t; });
        Run("static", () => { cnt = 0; for (int i = 0; i < 20000000; i++) cnt += i & 3; return cnt; });
        Run("yield", () => { int t = 0; foreach (int x in Seq(3000000)) t += x; return t; });
        Run("format", () => { int t = 0; for (int i = 0; i < 200000; i++) t += string.Format("{0}:{1:X}", i, i).Length; return t; });
    }
    static IEnumerable<int> Seq(int n) { for (int i = 0; i < n; i++) yield return i; }
}
