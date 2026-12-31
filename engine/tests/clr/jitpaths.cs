// Những lệnh mà bản dịch ARM64 tự chạy lấy thay vì nhường vòng thông dịch; mỗi hàm chạy đủ nhiều lần để được dịch. Dùng: unsafe
using System; using System.Collections.Generic; using System.Runtime.CompilerServices; using System.Text;
interface I { int Get(int x); } class A : I { public virtual int Get(int x) { return x + 1; } } class B : A { public override int Get(int x) { return x * 3; } } class C : I { public int Get(int x) { return x ^ 5; } } class D : I { public int Get(int x) { return x - 2; } } class E : B { }
struct S3 { public byte a, b, c; } struct S70 { public long a; public S3 b; public long c, d, e, f, g, h, i; public short z; } struct S24 { public long a, b, c; public override string ToString() { return a + "/" + b + "/" + c; } }
struct V { public int x; public V(int a) { x = a; } } unsafe struct S300 { public fixed byte p[293]; public int q; } struct Rf { public string s; public object o; public int n; public string t; }
static unsafe class P {
    static int log; static S24 st; static S300 sb; static Rf rf; static readonly object gate = new object();
    [MethodImpl(MethodImplOptions.NoInlining)] static int Fin(int x) {
        for (int i = 0; ; i++) { try { if (x == i) return i * 10; if (x < 0) throw new ArgumentException("am"); if ((x & 1) == 1 && i > 2) break; try { if (i == 1) continue; } finally { log += 100; } } catch (ArgumentException) { return -1; } finally { log++; } }
        return 7; }
    [MethodImpl(MethodImplOptions.NoInlining)] static int FinThrow(int x) { int k = x; try { try { k++; if (x % 3 == 0) throw new InvalidOperationException("k" + k); k += 10; } finally { k *= 2; log += k & 3; } } catch (InvalidOperationException e) { k += e.Message.Length; } return k; }
    [MethodImpl(MethodImplOptions.NoInlining)] static string Cast(object o) { try { var a = (A)o; return a == null ? "null" : a.Get(4).ToString(); } catch (InvalidCastException) { return "saikieu"; } }
    [MethodImpl(MethodImplOptions.NoInlining)] static int Is(object o) { int r = 0; if (o is I) r |= 1; if (o is A) r |= 2; if (o is B) r |= 4; if (o is int[]) r |= 8; if (o is IEnumerable<object>) r |= 16; if (o is IComparable) r |= 32; o = o as B; return o != null ? r | 64 : r; }
    [MethodImpl(MethodImplOptions.NoInlining)] static int Call(I i, int x) { return i.Get(x); }
    [MethodImpl(MethodImplOptions.NoInlining)] static S70 Mk(int n) { var s = new S70 { a = n, c = n + 1, i = n + 2, z = (short)n }; s.b.c = (byte)n; return s; }
    [MethodImpl(MethodImplOptions.NoInlining)] static long Sum(int k, S70 s, S70 t) { return k + s.a + s.b.c + s.c + s.i + s.z - t.a - t.z; }
    [MethodImpl(MethodImplOptions.NoInlining)] static S300 Big(S300 s, int n) { s.p[292] += (byte)n; s.q += n; sb = s; return sb; }
    [MethodImpl(MethodImplOptions.NoInlining)] static ulong Ul(double d) { return (ulong)d; }
    [MethodImpl(MethodImplOptions.NoInlining)] static string Unb(object o) { try { int? v = (int?)o; return v.HasValue ? v.Value.ToString() : "trong"; } catch (InvalidCastException) { return "sai"; } }
    [MethodImpl(MethodImplOptions.NoInlining)] static int Stk(int n) { byte* p = stackalloc byte[n]; int s = 0; for (int i = 0; i < n; i++) { s += p[i]; p[i] = (byte)i; } for (int i = 0; i < n; i++) s += p[i]; return s; }
    [MethodImpl(MethodImplOptions.Synchronized | MethodImplOptions.NoInlining)] static int Sync(int x) { if (x % 50 == 49) throw new Exception("s"); return ++log; }
    [MethodImpl(MethodImplOptions.NoInlining)] static int Lock(int x) { lock (gate) { if (x % 7 == 0) throw new Exception("l"); return x; } }
    [MethodImpl(MethodImplOptions.NoInlining)] static Func<int, int> Virt(A a) { return a.Get; }
    [MethodImpl(MethodImplOptions.NoInlining)] static string Box(int i) { object a = i, b = (byte)i, c = new S24 { a = i, c = -i }, d = (int?)null, e = (long?)i, f = i % 2 == 0, g = i / 4.0, h = new Rf { s = "s" + i, n = i }; return a + " " + b + " " + c + " " + (d == null) + " " + e + " " + f + " " + g + " " + ((Rf)h).s; }
    static int Try(Func<int> f) { try { return f(); } catch (Exception e) { return -e.Message.Length; } }
    static void Main() {
        long h = 0; for (int i = -2; i < 300; i++) h = h * 31 + Fin(i % 9) + FinThrow(i); Console.WriteLine("finally {0} {1}", h, log);
        object[] os = { new A(), new B(), new C(), new D(), new E(), "x", null, new int[1], new object[0], 5 }; h = 0; var sb1 = new StringBuilder(); for (int i = 0; i < 400; i++) { h = h * 7 + Is(os[i % 10]); if (i >= 390) sb1.Append(Cast(os[i % 10])).Append(' ').Append(Is(os[i % 10])).Append(' '); else Cast(os[i % 10]); } Console.WriteLine("cast {0} {1}", h, sb1);
        h = 0; for (int i = 0; i < 400; i++) h = h * 5 + Call((I)os[i % 5], i); Console.WriteLine("giao dien {0}", h);
        h = 0; var arr = new S70[4]; for (int i = 0; i < 300; i++) { arr[i & 3] = Mk(i); var c = arr[(i + 1) & 3]; h += Sum(i, arr[i & 3], c); } Console.WriteLine("struct {0}", h);
        var big = new S300(); for (int i = 0; i < 300; i++) big = Big(big, i); Console.WriteLine("lon {0} {1} {2}", big.p[292], big.q, big.p[0]);
        for (int i = 0; i < 300; i++) { var m = st; m.a += i; m.b ^= m.a; st = m; var r = rf; r.n++; r.t = r.s; r.s = "n" + r.n; rf = r; } Console.WriteLine("tinh {0} {1} {2}", st, rf.s, rf.t);
        double[] ds = { 0, 0.9, -0.5, 1.5, 4294967296.7, 9223372036854775807.0, 9223372036854775808.0, 1e19, 18446744073709549568.0 }; ulong u = 0; for (int i = 0; i < 300; i++) u = u * 3 + Ul(ds[i % 9]); Console.WriteLine("ulong {0} {1} {2} {3}", u, Ul(ds[6]), Ul(ds[7]), Ul(ds[8]));
        object[] un = { 5, null, 7L, "q", -3 }; sb1.Clear(); for (int i = 0; i < 300; i++) { var s = Unb(un[i % 5]); if (i >= 295) sb1.Append(s).Append(' '); } Console.WriteLine("nullable {0}", sb1);
        h = 0; for (int i = 0; i < 300; i++) h = h * 3 + Stk(i % 200); Console.WriteLine("stackalloc {0}", h);
        log = 0; h = 0; for (int i = 0; i < 300; i++) { int k = i; h = h * 3 + Try(() => Sync(k)) + Try(() => Lock(k)); } Console.WriteLine("khoa {0} {1} {2}", h, log, System.Threading.Monitor.IsEntered(gate));
        h = 0; A[] vs = { new A(), new B(), new E() }; for (int i = 0; i < 300; i++) h = h * 3 + Virt(vs[i % 3])(i); Console.WriteLine("ldvirtftn {0}", h); for (int i = 0; i < 2; i++) try { Virt(null); } catch (NullReferenceException) { Console.WriteLine("nre"); }
        var md = new S24[5, 7]; var m3 = new S3[3, 4, 5]; var mr = new Rf[4, 4]; h = 0; for (int i = 0; i < 300; i++) { md[i % 5, i % 7] = new S24 { a = i, b = -i, c = i * 2 }; m3[i % 3, i % 4, i % 5] = new S3 { a = (byte)i, c = (byte)(i * 3) }; mr[i & 3, i >> 2 & 3] = new Rf { s = i.ToString(), n = i }; h = h * 3 + md[(i + 1) % 5, i % 7].c + m3[i % 3, i % 4, i % 5].c + m3[0, i % 4, 1].a + (mr[i >> 2 & 3, i & 3].s ?? "").Length; } Console.WriteLine("mang {0}", h);
        try { for (int i = 0; ; i++) md[i % 5, i / 40] = md[0, 0]; } catch (IndexOutOfRangeException) { Console.WriteLine("qua mang"); }
        string bx = null; for (int i = 0; i < 300; i++) bx = Box(i); Console.WriteLine("hop {0}", bx);
        object[] hs = { "abc", 5, 7L, 2.5, 'c' }; h = 0; for (int i = 0; i < 300; i++) h += hs[i % 5].Equals(hs[i % 4]) ? i : hs[i % 5].GetType() == typeof(int) ? 1 : 0; Console.WriteLine("ao {0}", h);
        Action f = () => log++; f += () => log += 2; f += () => { if (log % 100 == 0) throw new Exception("mc"); }; int ex = 0; for (int i = 0; i < 300; i++) try { f(); } catch (Exception) { ex++; } Console.WriteLine("nhieu {0} {1}", log, ex);
        int bad = 0; for (int i = 0; i < 300; i++) try { Buffer.BlockCopy(new byte[4], 0, new byte[2], 0, i % 4); } catch (ArgumentException) { bad++; } Console.WriteLine("icall nem {0}", bad);
    }
}
