using System;
using System.Runtime.InteropServices;
using System.Text;
struct Big { public long A, B; public string C; }
class V {
    public virtual string Who(string h, __arglist) { return "V " + h + Program.Join(__arglist); }
}
class W : V { public override string Who(string h, __arglist) { return "W " + h + Program.Join(__arglist); } }
class Program {
    [DllImport("msvcrt", CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Ansi)] static extern int sprintf(StringBuilder b, string f, __arglist);
    [DllImport("msvcrt", CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Unicode)] static extern int swprintf(StringBuilder b, string f, __arglist);
    public static string Join(RuntimeArgumentHandle h) { var s = ""; var it = new ArgIterator(h); while (it.GetRemainingCount() > 0) { var t = Type.GetTypeFromHandle(it.GetNextArgType()); s += "|" + t.Name + "=" + TypedReference.ToObject(it.GetNextArg()); } return s; }
    static int Sum(__arglist) { int r = 0; var it = new ArgIterator(__arglist); while (it.GetRemainingCount() > 0) r += __refvalue(it.GetNextArg(), int); return r; }
    static Big Mix(int a, double b, __arglist) { var it = new ArgIterator(__arglist); var x = new Big { A = a, B = (long)b }; while (it.GetRemainingCount() > 0) { var v = TypedReference.ToObject(it.GetNextArg()); if (v is Big) { x.A += ((Big)v).A; x.C += ((Big)v).C; } else x.C += v; GC.Collect(); } return x; }
    static int Skip(__arglist) { var it = new ArgIterator(__arglist); return __refvalue(it.GetNextArg(typeof(int).TypeHandle), int); }
    static unsafe void Change(__arglist) { var it = new ArgIterator(__arglist); __refvalue(it.GetNextArg(), int*)[0] = 77; }
    static int Rec(int n, __arglist) { return n == 0 ? new ArgIterator(__arglist).GetRemainingCount() : n + Rec(n - 1, __arglist(n, "x", 1.5)); }
    static unsafe void Main() {
        Console.WriteLine(Sum(__arglist())); Console.WriteLine(Sum(__arglist(1, 2, 3)) + Sum(__arglist(4)));
        Console.WriteLine(Join2("a", __arglist(1, "hai", 3.5, 'c', true, 7L, (byte)9, 2.5f, (short)-3, DayOfWeek.Friday, 12.75m)));
        var m = Mix(5, 6.5, __arglist("p", new Big { A = 10, C = "q" }, 8, new string('z', 3))); Console.WriteLine(m.A + " " + m.B + " " + m.C);
        V v = new W(); Console.WriteLine(v.Who("h", __arglist(1, "s"))); Console.WriteLine(new V().Who("h", __arglist()));
        Console.WriteLine(Skip(__arglist("s", 2.0, 42, 43))); int k = 1; Change(__arglist(&k)); Console.WriteLine(k); Console.WriteLine(Rec(4, __arglist()));
        long tot = 0; for (int i = 0; i < 200000; i++) tot += Sum(__arglist(i, 1, 2)); Console.WriteLine(tot);
        Console.WriteLine(string.Concat("a", 1, 'b', 2.5, __arglist("đuôi", 9)));
        try { var it = new ArgIterator(); it.GetNextArg(); } catch (InvalidOperationException) { Console.WriteLine("hết"); }
        try { typeof(Program).GetMethod("Sum", (System.Reflection.BindingFlags)40).Invoke(null, new object[0]); } catch (NotSupportedException) { Console.WriteLine("không gọi được qua reflection"); }
        Console.WriteLine(typeof(Program).GetMethod("Sum", (System.Reflection.BindingFlags)40).CallingConvention);
        var b = new StringBuilder(200); Console.WriteLine(sprintf(b, "%d %s %.3f %c %lld", __arglist(12, "abc", 3.25, 65, 1L << 40)) + " " + b);
        b = new StringBuilder(200); Console.WriteLine(swprintf(b, "%s-%d-%g", __arglist("độ", -4, 0.5)) + " " + b); b = new StringBuilder(50); Console.WriteLine(sprintf(b, "trống", __arglist()) > 0);
    }
    static string Join2(string p, __arglist) { return p + Join(__arglist); }
}
