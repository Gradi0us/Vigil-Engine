// Tham số __arglist: ArgIterator, phương thức tĩnh, thực thể, ảo, hàm C kiểu sprintf; và StackTrace không mất khung vì chép thân.
using System; using System.Diagnostics; using System.Runtime.InteropServices; using System.Text;
struct P3 { public int a; public long b; public string s; public override string ToString() { return "P3(" + a + "," + b + "," + s + ")"; } }
class Base { public int k = 5; public virtual int Count(string tag, __arglist) { var it = new ArgIterator(__arglist); return k + it.GetRemainingCount(); } public string Inst(int x, double y, __arglist) { return k + ":" + x + ":" + y + ":" + V.Join(new ArgIterator(__arglist)); } }
class Der : Base { public override int Count(string tag, __arglist) { var it = new ArgIterator(__arglist); int n = 0; while (it.GetRemainingCount() > 0) n += (int)TypedReference.ToObject(it.GetNextArg()); return n * 100; } }
class V {
    public static string Join(ArgIterator it) { var b = new StringBuilder(); while (it.GetRemainingCount() > 0) { Type ty = Type.GetTypeFromHandle(it.GetNextArgType()); object o = TypedReference.ToObject(it.GetNextArg()); b.Append(ty.Name).Append('=').Append(o ?? "null").Append(' '); } return b.ToString(); }
    static string S(__arglist) { return Join(new ArgIterator(__arglist)); }
    static string S2(string head, P3 v, __arglist) { GC.Collect(); return head + v + " " + Join(new ArgIterator(__arglist)); }
    static long Sum(int depth, __arglist) { var it = new ArgIterator(__arglist); long s = 0; for (int n = it.GetRemainingCount(); n > 0; n--) s += __refvalue(it.GetNextArg(), long); return depth == 0 ? s : s + Sum(depth - 1, __arglist(s, 1L, (long)depth)); }
    [DllImport("msvcrt", CallingConvention = CallingConvention.Cdecl)] static extern int sprintf(StringBuilder b, string f, __arglist);
    static StackTrace T1() { return new StackTrace(); } static StackTrace T2() { return T1(); } static StackTrace T3() { return T2(); }
    static StackFrame F1() { return new StackFrame(1); } static StackFrame F2() { return F1(); }
    static void Main() {
        Console.WriteLine("[" + S(__arglist()) + "]");
        Console.WriteLine(S(__arglist(1, 2L, (short)-3, (byte)250, (sbyte)-7, 'c', true, 1.5f, 2.25, "chuoi", (object)null, 12.5m, DayOfWeek.Friday)));
        Console.WriteLine(S2("dau ", new P3 { a = 1, b = 1L << 40, s = "x" }, __arglist(new P3 { a = 7, b = -1, s = "trong" }, new string('z', 5), new int[3])));
        Console.WriteLine(Sum(3, __arglist(10L, 20L)));
        Base b = new Base(), d = new Der(); Console.WriteLine(b.Count("a", __arglist(1, 2, 3)) + " " + d.Count("b", __arglist(4, 5)) + " " + d.Inst(9, 0.5, __arglist("q", 3)));
        
        Over(__arglist(1));
        var sb = new StringBuilder(200); int n = sprintf(sb, "%d|%s|%.3f|%5d|%x", __arglist(-12, "abc", 3.14159, 42, 255)); Console.WriteLine(n + " " + sb);
        var st = T3(); for (int i = 0; i < 4; i++) Console.Write(st.GetFrame(i).GetMethod().Name + " "); Console.WriteLine(st.FrameCount + " " + F2().GetMethod().Name);
    }
    static void Over(__arglist) { var it = new ArgIterator(__arglist); it.GetNextArg(); try { it.GetNextArg(); } catch (InvalidOperationException e) { Console.WriteLine(e.GetType()); } }
}
