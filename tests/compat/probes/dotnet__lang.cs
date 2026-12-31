// Ngôn ngữ và máy ảo: ngoại lệ, generic, delegate, iterator, struct, enum, async, ép kiểu.
using System;
using System.Collections;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading.Tasks;

class Program
{
    static readonly string[] Sections = { "exceptions", "messages", "generics", "delegates", "iterators", "structs", "dispatch", "enums", "async", "arith", "lifetime" };
    static readonly Action[] Bodies = { Exceptions, Messages, Generics, Delegates, Iterators, Structs, Dispatch, Enums, Async, Arith, Lifetime };

    static StringBuilder log = new StringBuilder();
    static string Log() { string s = log.ToString().Trim(); log.Clear(); return s; }

    class MyEx : Exception { public int Code; public MyEx(int c, Exception inner = null) : base("mã " + c, inner) { Code = c; } }

    static int Finally(int n)
    {
        try { log.Append("try "); if (n == 1) return 1; if (n == 2) throw new MyEx(2); if (n == 3) throw new InvalidOperationException("x"); }
        catch (MyEx e) { log.Append("bắt" + e.Code + " "); return 20; }
        finally { log.Append("cuối "); }
        return 0;
    }
    [MethodImpl(MethodImplOptions.NoInlining)] static void Deep(int n) { if (n == 0) throw new MyEx(7); try { Deep(n - 1); } finally { log.Append(n + " "); } }
    [MethodImpl(MethodImplOptions.NoInlining)] static void ThrowIt() { throw new ArgumentException("sai", "p"); }

    static void Exceptions()
    {
        for (int i = 0; i < 3; i++) { int r = Finally(i); Line("finally_" + i, r + " " + Log()); }
        Try("finally_3", () => Finally(3)); Line("finally_3_log", Log());
        try { Deep(4); } catch (MyEx) { } Line("deep", Log());
        try { try { ThrowIt(); } catch (Exception e) { throw new MyEx(5, e); } } catch (MyEx e) { Line("inner", e.InnerException.GetType().Name + "|" + e.Message + "|" + e.GetBaseException().Message.Replace("\r\n", "/") + "|" + e.Code); }
        try { ThrowIt(); } catch (ArgumentException e) { Line("trace", e.StackTrace.Contains("Program.ThrowIt()") + "," + e.StackTrace.Contains("Program.Exceptions()") + "," + e.TargetSite.Name + "," + e.Source + "," + e.ParamName + "," + e.StackTrace.TrimStart().StartsWith("at ")); }
        try { try { ThrowIt(); } catch { throw; } } catch (Exception e) { Line("rethrow", e.StackTrace.Contains("ThrowIt")); }
        try { try { throw new MyEx(1); } finally { throw new MyEx(2); } } catch (MyEx e) { Line("replace", e.Code); }
        Try("null_field", () => { string[] a = null; return a.Length; });
        Try("null_call", () => ((MyEx)null).Code);
        Try("null_throw", () => { throw null; });
        Try("bad_cast", () => (string)(object)5);
        Try("bad_unbox", () => (int)(object)5L);
        Try("null_unbox", () => (int)(object)null);
        Try("array_store", () => { object[] a = new string[1]; a[0] = new object(); return 0; });
        Try("range", () => new int[3][4 - 1]);
        Try("type_init", () => Broken.X);
        Try("type_init2", () => { try { return Broken.X; } catch (TypeInitializationException e) { return e.TypeName + "|" + e.InnerException.GetType().Name + "|" + e.Message; } });
        Try("aggregate", () => { try { Task.WaitAll(Task.Factory.StartNew(() => { throw new MyEx(3); }), Task.Factory.StartNew(() => { throw new MyEx(4); })); return 0; } catch (AggregateException e) { return e.InnerExceptions.Count + "|" + string.Join(",", e.Flatten().InnerExceptions.Select(x => x.Message)); } });
        Try("using", () => { using (new Disp("a")) using (new Disp("b")) log.Append("thân "); return Log(); });
        Try("using_throw", () => { try { using (new Disp("a")) throw new MyEx(1); } catch (MyEx) { return Log(); } });
        Try("hresult", () => string.Join(",", new Exception[] { new Exception(), new ArgumentException(), new NullReferenceException(), new IOException(), new FileNotFoundException(), new InvalidCastException(), new OverflowException(), new COMException("x", 5), new OutOfMemoryException() }.Select(e => Marshal.GetHRForException(e).ToString("X8"))));
        Try("data", () => { var e = new Exception("m"); e.Data["k"] = 5; e.HelpLink = "h"; return e.Data["k"] + "|" + e.HelpLink + "|" + e + "|" + new MyEx(3, e).ToString().Replace("\r\n", "/"); });
        Try("loop_throw", () => { int n = 0; for (int i = 0; i < 2000; i++) try { if (i % 2 == 0) throw new MyEx(i); n++; } catch (MyEx e) { n += e.Code & 1; } return n; });
        Try("catch_order", () => { try { throw new FileNotFoundException("f", "tên"); } catch (FileNotFoundException e) { return "fnf " + e.FileName; } catch (IOException) { return "io"; } });
        Try("exc_filter_finally", () => { foreach (int i in new[] { 1, 2, 3 }) try { if (i == 2) continue; log.Append(i); } finally { log.Append("f"); } return Log(); });
    }
    static class Broken { public static int X = int.Parse("x"); }
    class Disp : IDisposable { string n; public Disp(string s) { n = s; } public void Dispose() { log.Append("bỏ" + n + " "); } }

    static void Msg(string name, Action a) { try { a(); Line(name, "không ném"); } catch (Exception e) { Line(name, e.GetType().Name + ": " + e.Message.Replace("\r\n", "/")); } }
    static void Messages()
    {
        Msg("nullref", () => { object o = null; o.ToString(); }); Msg("cast", () => { object o = 5; ((string)o).Trim(); }); Msg("cast2", () => { object o = new List<int>(); ((IDisposable)o).Dispose(); });
        Msg("index", () => { var a = new int[1]; int i = 2; a[i] = 1; }); Msg("list_index", () => new List<int>()[0].ToString()); Msg("argnull", () => new List<int>((IEnumerable<int>)null)); Msg("divzero", () => { int z = 0; z = 1 / z; });
        Msg("overflow", () => { int z = int.MaxValue; z = checked(z + 1); }); Msg("format", () => int.Parse("a")); Msg("format_string", () => string.Format("{0}{1}", 1)); Msg("substring", () => "abc".Substring(1, 5)); Msg("argrange", () => new ArgumentOutOfRangeExceptionTest().Go());
        Msg("empty_seq", () => new int[0].First()); Msg("multi_seq", () => new[] { 1, 2 }.Single()); Msg("dup_key", () => new Dictionary<int, int> { { 1, 1 }, { 1, 2 } }.ToString()); Msg("missing_key", () => new Dictionary<int, int>()[1].ToString()); Msg("nullable", () => ((int?)null).Value.ToString());
        Msg("file", () => { try { File.OpenRead("khong_co.bin").Close(); } catch (FileNotFoundException e) { throw new Exception(e.Message.Replace(Environment.CurrentDirectory, "<thư mục>") + "/" + Path.GetFileName(e.FileName)); } }); Msg("invalid_enum", () => Enum.Parse(typeof(DayOfWeek), "zz")); Msg("stack_empty", () => new Stack<int>().Pop()); Msg("modified", () => { var l = new List<int> { 1, 2 }; foreach (int x in l) l.Add(x); }); Msg("array_store", () => { object[] o = new string[1]; o[0] = 1; });
        Msg("default_msgs", () => { throw new NotImplementedException(); }); Msg("notsup", () => { throw new NotSupportedException(); }); Msg("base", () => { throw new Exception(); }); Msg("custom", () => { throw new CustomEx(); }); Msg("disposed", () => { throw new ObjectDisposedException("Tên"); }); Msg("date", () => new DateTime(2024, 13, 1).ToString()); Msg("guid", () => new Guid("x").ToString()); Msg("activator", () => Activator.CreateInstance(typeof(string))); Msg("negative_array", () => new int[int.Parse("-1")].ToString());
    }
    class CustomEx : Exception { }
    class ArgumentOutOfRangeExceptionTest { public void Go() { throw new ArgumentOutOfRangeException("chỉ_số", 5, "ngoài khoảng"); } }

    interface IShape<out T> { T Get(); } class Str : IShape<string> { public string Get() { return "s"; } }
    interface ISink<in T> { string Put(T x); } class ObjSink : ISink<object> { public string Put(object x) { return x.GetType().Name; } }
    class Box<T> { public static int Count; public T V; public Box(T v) { V = v; Count++; } public override string ToString() { return typeof(T).Name + ":" + V; } public Box<U> Map<U>(Func<T, U> f) { return new Box<U>(f(V)); } public class In<K> { public string N() { return typeof(T).Name + "/" + typeof(K).Name; } } }
    static T Max<T>(T a, T b) where T : IComparable<T> { return a.CompareTo(b) >= 0 ? a : b; }
    static T Make<T>() where T : new() { return new T(); }
    static bool Same<T>(T a, T b) where T : class { return a == b; }
    static string Kind<T>(T x) { return typeof(T) == typeof(int) ? "int" : typeof(T).IsValueType ? "giá trị" : "tham chiếu"; }
    class Node<T> where T : Node<T> { public T Next; } class Leaf : Node<Leaf> { }
    static void Swap<T>(ref T a, ref T b) { T t = a; a = b; b = t; }
    struct Pt { public int X, Y; public override string ToString() { return "(" + X + "," + Y + ")"; } }

    static void Generics()
    {
        Line("statics", new Box<int>(1) + "," + new Box<int>(2) + "," + new Box<string>("a") + "," + Box<int>.Count + "," + Box<string>.Count + "," + Box<object>.Count);
        Line("map", new Box<int>(5).Map(x => x * 1.5m).Map(x => "v" + x.ToString(CultureInfo.InvariantCulture)) + "," + new Box<int>.In<string>().N());
        Line("constraint", Max(3, 9) + "," + Max("a", "b") + "," + Max(1.5, -2) + "," + Make<Pt>() + "," + Make<List<int>>().Count + "," + Same("a", "b"));
        Line("kind", Kind(1) + "," + Kind(1L) + "," + Kind("s") + "," + Kind(new Pt()));
        IShape<object> co = new Str(); ISink<string> contra = new ObjSink(); Line("variance", co.Get() + "," + contra.Put("x") + "," + (co is IShape<object>) + "," + ((object)new List<string>() is IEnumerable<object>) + "," + ((object)new List<int>() is IEnumerable<object>));
        Func<object> fo = () => 1; Func<string> fs = () => "z"; fo = fs; Action<object> ao = x => log.Append(x + " "); Action<string> asx = ao; asx("q"); Line("delegate_variance", fo() + "," + Log());
        var l = new Leaf(); l.Next = l; Line("curious", l.Next.Next == l); string s1 = "a", s2 = "b"; Swap(ref s1, ref s2); var p1 = new Pt { X = 1 }; var p2 = new Pt { X = 2 }; Swap(ref p1, ref p2); Line("swap", s1 + s2 + p1 + p2);
        Line("names", typeof(Dictionary<string, List<int>>) + "|" + typeof(Dictionary<,>).Name + "|" + typeof(Box<int>.In<string>) + "|" + typeof(int?).Name + "|" + typeof(List<>).MakeGenericType(typeof(Pt)));
        Line("default", default(int) + "," + (default(string) == null) + "," + default(Pt) + "," + default(DateTime).Ticks + "," + (default(int?) == null));
        int? a = 5, b = null; Line("nullable", (a + b == null) + "," + (a > b) + "," + (b ?? 7) + "," + a.GetValueOrDefault() + "," + b.HasValue + "," + ((object)b == null) + "," + (a == 5) + "," + ((object)a).GetType().Name + "," + (true & (bool?)null == null));
        Line("virtual_generic", new GDer().M(1) + "," + ((GBase)new GDer()).M("s") + "," + ((IGen)new GDer()).M<object>(null));
    }
    interface IGen { string M<T>(T x); } class GBase : IGen { public virtual string M<T>(T x) { return "b" + typeof(T).Name; } } class GDer : GBase { public override string M<T>(T x) { return "d" + typeof(T).Name + base.M(x); } }

    delegate int Op(int a, ref int b, out int c); static event EventHandler<EventArgs> Ev;
    static int Mul(int a, ref int b, out int c) { b *= 2; c = a + b; return a * b; }
    int inst = 3; int Add(int x) { return x + inst; } static string Ext(string s, int n) { return s + n; }
    static void Delegates()
    {
        Op op = Mul; int b = 4, c; int r = op(3, ref b, out c); Line("ref_out", r + "," + b + "," + c);
        Action m = null; for (int i = 0; i < 3; i++) { int k = i; m += () => log.Append(k + " "); } m += Two; m += Two; m(); Line("multicast", Log() + "|" + m.GetInvocationList().Length); m -= Two; m(); Line("remove", Log());
        Func<int> many = () => 1; many += () => 2; Line("last_result", many() + "," + string.Join("+", many.GetInvocationList().Cast<Func<int>>().Select(f => f())));
        EventHandler<EventArgs> h = (o, e) => log.Append("sk " + (o == null) + " "); Ev += h; Ev(null, EventArgs.Empty); Ev -= h; Line("event", Log() + "|" + (Ev == null));
        var p = new Program(); Func<int, int> f1 = p.Add, f2 = p.Add; p.inst = 10; Line("instance", f1(1) + "," + (f1 == f2) + "," + f1.Method.Name + "," + ReferenceEquals(f1.Target, p) + "," + f1.Equals(new Func<int, int>(new Program().Add)));
        var open = (Func<Program, int, int>)Delegate.CreateDelegate(typeof(Func<Program, int, int>), typeof(Program).GetMethod("Add", System.Reflection.BindingFlags.Instance | System.Reflection.BindingFlags.NonPublic)); var closed = (Func<int, string>)Delegate.CreateDelegate(typeof(Func<int, string>), "s", typeof(Program).GetMethod("Ext", System.Reflection.BindingFlags.Static | System.Reflection.BindingFlags.NonPublic)); Line("open_closed", open(p, 5) + "," + closed(4) + "," + f1.DynamicInvoke(2));
        Func<int, Func<int, int>> curry = x => y => x * 10 + y; Func<int, int> fib = null; fib = n => n < 2 ? n : fib(n - 1) + fib(n - 2); Line("closure", curry(4)(2) + "," + fib(18));
        Func<int, int> sq = x => x * x; IAsyncResult ar = sq.BeginInvoke(9, null, "tt"); Line("begin_invoke", sq.EndInvoke(ar) + "," + ar.AsyncState + "," + ar.IsCompleted);
        Try("throwing", () => { Action t = () => log.Append("1 "); t += () => { throw new MyEx(1); }; t += () => log.Append("3 "); try { t(); } catch (MyEx) { } return Log(); });
        Try("null_invoke", () => { Action z = null; z(); return 0; });
        Line("list_foreach", string.Join(",", new[] { "b", "a" }.Select(string.Intern).OrderBy(x => x, StringComparer.Ordinal)) + "," + new Comparison<int>((x, y) => y - x)(1, 2));
        var acts = new List<Func<int>>(); foreach (int v in new[] { 1, 2, 3 }) acts.Add(() => v); Line("foreach_capture", string.Join(",", acts.Select(x => x())));
    }
    static void Two() { log.Append("hai "); }

    static IEnumerable<int> Gen(int n) { try { log.Append("bắt_đầu "); for (int i = 0; i < n; i++) { if (i == 3) yield break; yield return i; } } finally { log.Append("dọn "); } }
    static IEnumerable<T> Walk<T>(IList<T> l) { for (int i = l.Count - 1; i >= 0; i--) yield return l[i]; }
    class Coll : IEnumerable { public IEnumerator GetEnumerator() { yield return 1; yield return "x"; } public void Add(int a, int b) { log.Append(a * b + " "); } public int this[string k, int i = 2] { get { return k.Length * i; } } }
    static void Iterators()
    {
        Line("full", string.Join(",", Gen(9)) + "|" + Log()); foreach (int i in Gen(5)) if (i == 1) break; Line("break", Log()); Gen(5); Line("not_started", "[" + Log() + "]");
        var e = Gen(5).GetEnumerator(); e.MoveNext(); e.MoveNext(); Line("manual", e.Current + "," + e.MoveNext() + "," + e.MoveNext() + "," + e.MoveNext()); Log(); Try("reset", () => { e.Reset(); return "không ném"; });
        Line("generic", string.Join(",", Walk(new[] { "a", "b", "c" }))); var c = new Coll { { 2, 3 }, { 4, 5 } }; string s = ""; foreach (object o in c) s += o; Line("collection", Log() + "|" + s + "|" + c["abc"] + "|" + c["ab", 5]);
        var g = Gen(2); Line("twice", g.Count() + "," + g.Count() + "," + Log());
    }

    [StructLayout(LayoutKind.Explicit)] struct Uni { [FieldOffset(0)] public int I; [FieldOffset(0)] public float F; [FieldOffset(2)] public ushort Hi; }
    [StructLayout(LayoutKind.Sequential, Pack = 1)] struct Packed { public byte A; public int B; public short C; }
    struct Mixed { public byte A; public double B; public byte C; } struct Rich { public string S; public Pt P; public int[] A; }
    struct Num : IComparable<Num> { public int V; public Num(int v) { V = v; } public static Num operator +(Num a, Num b) { return new Num(a.V + b.V); } public static bool operator ==(Num a, Num b) { return a.V == b.V; } public static bool operator !=(Num a, Num b) { return !(a == b); } public static implicit operator int(Num n) { return n.V; } public static explicit operator Num(string s) { return new Num(s.Length); } public static Num operator ++(Num n) { return new Num(n.V + 1); } public static bool operator true(Num n) { return n.V != 0; } public static bool operator false(Num n) { return n.V == 0; } public int CompareTo(Num o) { return V - o.V; } public override bool Equals(object o) { return o is Num && ((Num)o).V == V; } public override int GetHashCode() { return V; } }
    static void Mutate(Pt p) { p.X = 99; } static void MutateRef(ref Pt p) { p.X = 99; } class Holder { public Pt P; public readonly Pt R = new Pt { X = 1 }; }
    interface IInc { void Inc(); } struct Counter : IInc { public int N; public void Inc() { N++; } }
    static void Structs()
    {
        var u = new Uni { F = 1.5f }; Line("union", u.I.ToString("X") + "," + u.Hi.ToString("X")); Line("sizes", Marshal.SizeOf(typeof(Packed)) + "," + Marshal.SizeOf(typeof(Mixed)) + "," + Marshal.SizeOf(typeof(Uni)) + "," + Marshal.OffsetOf(typeof(Mixed), "C") + "," + Marshal.OffsetOf(typeof(Packed), "B"));
        var p = new Pt { X = 1, Y = 2 }; var q = p; q.X = 5; Mutate(p); Line("copy", p + "," + q); MutateRef(ref p); Line("byref", p); var arr = new Pt[3]; arr[1].Y = 7; var h = new Holder(); h.P.X = 4; Line("in_place", arr[1] + "," + h.P + "," + h.R);
        Line("equals", p.Equals(new Pt { X = 99, Y = 2 }) + "," + p.Equals(q) + "," + new Rich { S = "a" }.Equals(new Rich { S = "a" }) + "," + new Rich { A = new int[1] }.Equals(new Rich { A = new int[1] })); object box = p; ((IFormattable)5).ToString("X", null); p.X = 0; Line("box", box + "," + (box is Pt) + "," + ((Pt)box).X);
        Num n = new Num(3) + new Num(4); n++; Line("operators", n.V + "," + (n == new Num(8)) + "," + (n + 1) + "," + ((Num)"abcd").V + "," + (n ? "đúng" : "sai") + "," + new[] { new Num(3), new Num(1) }.Min().V);
        IInc ic = new Counter(); ic.Inc(); ic.Inc(); var cc = new Counter(); ((IInc)cc).Inc(); cc.Inc(); Line("boxed_mutation", ((Counter)ic).N + "," + cc.N); Line("tostring", new Packed() + "," + new Rich().P + "," + new KeyValuePair<int, string>(1, "a"));
        var d = new Dictionary<int, Pt>(); d[1] = new Pt { X = 5 }; var t = d[1]; t.X = 6; Line("dict_copy", d[1] + "," + t); decimal m = 1.10m; Line("decimal_struct", m + "," + Marshal.SizeOf(m));
    }

    abstract class A { public A() { Init(); } protected virtual void Init() { log.Append("A "); } public virtual string V() { return "A"; } public string N() { return "A"; } public abstract int P { get; } }
    class B : A { int x = 5; public B() { log.Append("ctorB" + x + " "); } protected override void Init() { log.Append("B" + x + " "); } public override string V() { return "B" + base.V(); } public new string N() { return "B"; } public override int P { get { return x; } } }
    sealed class C : B, I1, I2 { public new string V() { return "C"; } string I1.F() { return "I1"; } string I2.F() { return "I2"; } public string F() { return "F"; } }
    interface I1 { string F(); } interface I2 { string F(); } static string Ov(object o) { return "object"; } static string Ov(string s) { return "string"; } static string Ov(int i) { return "int"; } static string Ov(long l) { return "long"; } static string Ov(params int[] a) { return "params" + a.Length; } static string Opt(int a = 1, string b = "z") { return a + b; }
    static class S1 { public static readonly int X = Mark("S1"); static S1() { log.Append("cctor "); } } static int Mark(string s) { log.Append(s + " "); return 1; }
    static void Dispatch()
    {
        A a = new C(); Line("ctor_order", Log()); Line("virtual", a.V() + "," + a.N() + "," + ((B)a).N() + "," + ((C)a).V() + "," + a.P); var c = (C)a; Line("explicit", c.F() + "," + ((I1)c).F() + "," + ((I2)c).F()); short sh = 1; Line("overload", Ov(null as string) + "," + Ov(1) + "," + Ov(sh) + "," + Ov(1u) + "," + Ov('a') + "," + Ov(1.5) + "," + Ov() + "," + Ov(1, 2) + "," + Opt(b: "q") + "," + Opt(5));
        Line("cctor", (S1.X + 1) + " " + Log()); Line("is_as", (a is I1) + "," + ((object)a as string == null) + "," + (a.GetType() == typeof(C)) + "," + typeof(A).IsInstanceOfType(a)); switch ("hai") { case "một": Line("switch", 1); break; case "hai": Line("switch", 2); break; default: Line("switch", 0); break; }
        string r = ""; for (int i = 0; i < 12; i++) switch (i) { case 0: r += "a"; break; case 1: case 2: r += "b"; break; case 10: r += "z"; goto case 0; default: r += "."; break; } Line("switch_int", r); object o = new object(); Line("object", o + "," + o.Equals(o) + "," + (o.GetHashCode() == o.GetHashCode()) + "," + new int[2] + "," + new C());
        int x = 1; x += x++ + ++x; int y = 5; y = y-- - --y; Line("eval_order", x + "," + y); bool side = false; if (false & (side = true)) { } bool s2 = false; if (false && (s2 = true)) { } Line("shortcircuit", side + "," + s2);
    }

    [Flags] enum Fl : byte { None = 0, A = 1, B = 2, AB = 3, D = 8 } enum Big : long { X = 1L << 40, Neg = -1 } enum Dup { One = 1, Uno = 1, Two = 2 }
    static void Enums()
    {
        Line("tostring", Fl.A + "," + (Fl.A | Fl.B) + "," + (Fl.A | Fl.D) + "," + (Fl)16 + "," + (Fl)0 + "," + (Fl)9 + "," + Big.X + "," + (Big)5 + "," + (DayOfWeek)99); Line("format", Fl.D.ToString("X") + "," + Fl.D.ToString("D") + "," + (Fl.A | Fl.D).ToString("G") + "," + Enum.Format(typeof(Big), Big.Neg, "x") + "," + string.Format("{0:D}", DayOfWeek.Friday) + "," + ((Fl)17).ToString("F"));
        Line("reflect", string.Join(",", Enum.GetNames(typeof(Fl))) + "|" + string.Join(",", Enum.GetValues(typeof(Big)).Cast<Big>()) + "|" + Enum.GetUnderlyingType(typeof(Fl)) + "|" + Enum.IsDefined(typeof(Fl), (byte)3) + "|" + Enum.IsDefined(typeof(Fl), "D") + "|" + Enum.GetName(typeof(Big), 5L)); Line("misc", (Fl.AB).HasFlag(Fl.B) + "," + Fl.A.CompareTo(Fl.B) + "," + Fl.A.Equals((byte)1) + "," + Enum.ToObject(typeof(Fl), 2) + "," + (int)Big.Neg + "," + Fl.A.GetTypeCode() + "," + Dup.Uno.Equals(Dup.One) + "," + (byte)(~Fl.A));
        Fl r; Line("tryparse", Enum.TryParse("A, D", out r) + "," + r + "," + Enum.TryParse("q", out r) + "," + r + "," + Enum.TryParse("b", true, out r) + "," + r); object b = Fl.B; Line("unbox", (Fl)b + "," + (byte)b + "," + Convert.ToInt32(b)); Try("isdefined_bad", () => Enum.IsDefined(typeof(Fl), 3)); Try("hasflag_bad", () => Fl.A.HasFlag(Big.X));
    }

    static async Task<int> Sum(int n) { int s = 0; for (int i = 1; i <= n; i++) { if (i % 2 == 0) await Task.Yield(); s += await Task.FromResult(i); } return s; }
    static async Task Fail() { await Task.Delay(1); throw new MyEx(9); } static async Task<string> Order() { var sb = new StringBuilder(); sb.Append("1"); Task t = In(sb); sb.Append("3"); await t; sb.Append("5"); return sb.ToString(); } static async Task In(StringBuilder s) { s.Append("2"); await Task.Delay(20); s.Append("4"); }
    static async Task<string> Fin() { try { await Fail(); return "?"; } catch (MyEx e) { return "bắt" + e.Code; } finally { log.Append("cuối"); } }
    static void Async()
    {
        Line("sum", Sum(20).Result); Line("order", Order().Result); Try("wait_throws", () => { try { Fail().Wait(); return 0; } catch (AggregateException e) { return e.InnerException.Message; } }); Try("getresult", () => { try { Fail().GetAwaiter().GetResult(); return 0; } catch (MyEx e) { return "trực tiếp " + e.Code; } }); Line("finally", Fin().Result + "," + Log());
        Line("whenall", string.Join(",", Task.WhenAll(Sum(3), Sum(4), Sum(5)).Result)); Func<Task<int>> l = async () => { await Task.Delay(5); return 7; }; Line("lambda", l().Result); var t = Fail(); try { t.Wait(); } catch { } Line("status", t.Status + "," + t.IsFaulted + "," + t.Exception.InnerExceptions.Count + "," + Task.FromResult(1).Status); Line("whenany", Task.WhenAny(Task.Delay(5000), Task.Delay(5)).Result.IsCompleted);
        var tc = new TaskCompletionSource<int>(); var cont = tc.Task.ContinueWith(x => x.Result + 1); tc.SetResult(4); Line("tcs", cont.Result + "," + tc.TrySetResult(5)); var ca = new TaskCompletionSource<int>(); ca.SetCanceled(); Try("canceled", () => ca.Task.GetAwaiter().GetResult());
    }

    static void Arith()
    {
        int i = int.MinValue; uint u = 0x80000001; long l = -1; byte b = 250; b += 10; sbyte sb = (sbyte)-128; sb--; Line("wrap", unchecked(i - 1) + "," + unchecked(-i) + "," + b + "," + sb + "," + (u >> 31) + "," + ((int)u >> 31) + "," + (u << 1) + "," + unchecked((uint)l) + "," + unchecked((short)0x18000)); int s = 33; Line("shift", (1 << s) + "," + (1L << s) + "," + (-1 >> s) + "," + (8u >> 34) + "," + (l >> 63) + "," + ((ulong)l >> 63) + "," + (1L << 65));
        Line("divmod", (-7 / 2) + "," + (-7 % 3) + "," + (7 % -3) + "," + (u / 3) + "," + (u % 10) + "," + (ulong.MaxValue / 7) + "," + (long.MinValue / 10) + "," + (-7.5 % 2)); Line("bitops", (~5) + "," + (5 ^ 3) + "," + (-5 & 0xff) + "," + (u | 6) + "," + (!true ^ true) + "," + (long.MaxValue & ~0xffL));
        double d = 1e10, nan = double.NaN; Line("cmp_nan", (nan > 1) + "," + (nan <= 1) + "," + !(nan > 1) + "," + (nan != nan) + "," + (1 > nan ? "a" : "b")); Try("conv_ovf", () => checked((int)d)); Try("conv_ovf_nan", () => checked((long)nan)); Try("conv_ovf_neg", () => checked((uint)i)); Try("mul_ovf", () => { long z = long.MaxValue; return checked(z * 2); }); Try("sub_ovf", () => { uint z = 0; return checked(z - 1); }); Try("rem_min", () => { int m1 = -1; return i % m1; });
        ulong h = 14695981039346656037; foreach (char c in "băm chuỗi này") { h ^= c; h *= 1099511628211; } Line("fnv", h.ToString("x")); uint x = 2463534242; for (int k = 0; k < 1000; k++) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; } Line("xorshift", x); float f = 16777216f; f += 1; Line("float", f.ToString("R") + "," + (0.1f + 0.2f == 0.3f) + "," + (0.1 + 0.2 == 0.3) + "," + (double)0.1f + "," + (float)0.1); char ch = 'a'; ch++; ch += (char)1; Line("char", ch + "," + (int)ch + "," + (ch - 'a') + "," + (char)(ch + 1)); long mix = 1; for (int k = 1; k < 25; k++) mix = unchecked(mix * k + (k << k)); Line("mix", mix); int p = 0; for (int k = 2; k < 5000; k++) { bool ok = true; for (int j = 2; j * j <= k && ok; j++) ok = k % j != 0; if (ok) p++; } Line("primes", p);
    }

    class Fz { public static int N; ~Fz() { N++; } } [MethodImpl(MethodImplOptions.NoInlining)] static WeakReference Drop() { for (int i = 0; i < 100; i++) new Fz(); return new WeakReference(new object()); } class Res { public static Res Kept; public int Id = 5; ~Res() { Kept = this; } } [MethodImpl(MethodImplOptions.NoInlining)] static void DropRes() { new Res(); }
    static void Lifetime()
    {
        var w = Drop(); GC.Collect(); GC.WaitForPendingFinalizers(); GC.Collect(); Line("finalizers", (Fz.N >= 90) + "," + w.IsAlive); object keep = new object(); var k = new WeakReference(keep); GC.Collect(); Line("kept", k.IsAlive + "," + ReferenceEquals(k.Target, keep)); GC.KeepAlive(keep); DropRes(); GC.Collect(); GC.WaitForPendingFinalizers(); Line("resurrect", Res.Kept != null && Res.Kept.Id == 5);
        var t = new ConditionalWeakTable<object, string>(); t.Add(keep, "v"); string v; Line("cwt", t.TryGetValue(keep, out v) + "," + v + "," + t.TryGetValue(new object(), out v)); var hd = GCHandle.Alloc(new byte[] { 1, 2, 3 }, GCHandleType.Pinned); Line("pinned", Marshal.ReadByte(hd.AddrOfPinnedObject(), 2) + "," + hd.IsAllocated); hd.Free(); Try("handle_freed", () => hd.Target); Line("generation", GC.MaxGeneration + "," + (GC.GetGeneration(new object()) == 0)); long sum = 0; for (int i = 0; i < 200000; i++) { var a = new int[8]; a[i & 7] = i; sum += a[i & 7]; } Line("churn", sum); var lz = new Lazy<int>(() => { log.Append("tạo "); return 5; }); Line("lazy", lz.IsValueCreated + "," + (lz.Value + lz.Value) + "," + Log());
    }

    static void Line(string name, object value)
    {
        string s = value == null ? "null" : Convert.ToString(value, CultureInfo.InvariantCulture);
        var b = new StringBuilder();
        foreach (char c in s) if (c < ' ' || c > '~') b.Append("\\u" + ((int)c).ToString("x4")); else b.Append(c);
        Console.WriteLine(name + " = " + b);
    }

    static void Try(string name, Func<object> f)
    {
        try { Line(name, f()); }
        catch (Exception e) { Line(name, "ném " + e.GetType().FullName); }
    }

    static int Main(string[] args)
    {
        Console.OutputEncoding = new UTF8Encoding(false);
        if (args.Length > 0 && args[0] == "--list") { foreach (var s in Sections) Console.WriteLine(s); return 0; }
        for (int i = 0; i < Sections.Length; i++)
        {
            if (args.Length > 0 && args[0] != Sections[i]) continue;
            Console.WriteLine("#begin " + Sections[i]);
            Bodies[i]();
            Console.WriteLine("#end " + Sections[i]);
        }
        return 0;
    }
}
