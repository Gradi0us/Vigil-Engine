// Phản chiếu, phần hai: khung ngăn xếp, ReflectionOnly, hàm tạo của mảng, proxy và Context qua Invoke, các lỗi mà .NET phải ném.
using System; using System.Diagnostics; using System.Reflection; using System.Runtime.CompilerServices; using System.Runtime.InteropServices; using System.Runtime.Remoting.Contexts; using System.Runtime.Remoting.Messaging; using System.Runtime.Remoting.Proxies; using System.Threading;

class G<T> { public T F; public void M<K>(T a, K b) { K x = b; T y = a; GC.KeepAlive(x); GC.KeepAlive(y); } }
class Px : RealProxy { public int N; public Px(Type t) : base(t) { } public override IMessage Invoke(IMessage m) { N++; var c = (IMethodCallMessage)m; return new ReturnMessage(c.MethodName == "GetType" ? typeof(IDisposable) : null, null, 0, c.LogicalCallContext, c); } }
[Synchronization(SynchronizationAttribute.REQUIRES_NEW)] class Own : ContextBoundObject {
    public double D = 14; public string S = "abcd";
    public bool Same(Context c) { return Thread.CurrentContext == c; }
    public bool Child() { var o = (Own)Activator.CreateInstance(typeof(Own)); return o.Same(Thread.CurrentContext); }
}
[ComImport, Guid("AAAAAAAA-AAAA-AAAA-AAAA-AAAAAAAAAAAA"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)] interface IUnk { void A(); void B(); }
[ComImport, Guid("AAAAAAAA-AAAA-AAAA-AAAA-AAAAAAAAAAAB")] interface IDual { void A(); void B(); }
interface IFace { }
class CF<T> where T : IFace { } class CC<T> where T : class, IFace { }
static class P {
    static int stat = 5;
    static void Try(string n, Func<object> f) { try { Console.WriteLine(n + " = " + (f() ?? "null")); } catch (Exception e) { Console.WriteLine(n + " ! " + e.GetType().Name + (e.InnerException != null ? "/" + e.InnerException.GetType().Name : "")); } }
    [MethodImpl(MethodImplOptions.NoInlining)] static void Inner() {
        Console.WriteLine(new StackFrame().GetMethod().Name + " " + new StackFrame(0).GetMethod().Name + " " + new StackFrame(1).GetMethod().Name + " " + new StackFrame(true).GetMethod().Name);
        var f = new StackFrame("a/b", 13, 45); Console.WriteLine(f.GetFileName() + " " + f.GetFileLineNumber() + " " + f.GetFileColumnNumber() + " " + f.GetMethod().Name);
        Console.WriteLine(new StackTrace().GetFrame(0).GetMethod().Name + " " + new StackTrace(1).GetFrame(0).GetMethod().Name + " " + new StackTrace().FrameCount);
    }
    [MethodImpl(MethodImplOptions.NoInlining)] static void Outer() { Inner(); }
    public static void Gen<T>() { }
    static void Main() {
        Outer();
        // mảng
        foreach (var t in new[] { typeof(int[]), typeof(int[][]), typeof(int[,]) }) { Console.Write(t + ":"); foreach (var c in t.GetConstructors()) Console.Write(" " + c.GetParameters().Length); Console.WriteLine(); }
        foreach (var c in typeof(object[][]).GetConstructors()) if (c.GetParameters().Length == 2) { var a = (object[][])c.Invoke(new object[] { 3, 4 }); Console.WriteLine(a.Length + " " + a[2].Length); }
        foreach (var c in typeof(int[,]).GetConstructors()) if (c.GetParameters().Length == 4) { var a = (Array)c.Invoke(new object[] { 5, 2, 7, 3 }); Console.WriteLine(a.GetLowerBound(0) + " " + a.GetLength(0) + " " + a.GetLowerBound(1) + " " + a.GetLength(1)); }
        // gán được hay không
        Type ib = typeof(int).MakeByRefType(), ub = typeof(uint).MakeByRefType(), eb = typeof(DayOfWeek).MakeByRefType(), lb = typeof(long).MakeByRefType();
        Console.WriteLine(ib.IsAssignableFrom(ub) + " " + eb.IsAssignableFrom(ub) + " " + ub.IsAssignableFrom(eb) + " " + ib.IsAssignableFrom(lb));
        Type v1 = typeof(CF<>).GetGenericArguments()[0], v2 = typeof(CC<>).GetGenericArguments()[0];
        Console.WriteLine(typeof(IFace).IsAssignableFrom(v1) + " " + typeof(IFace[]).IsAssignableFrom(v1.MakeArrayType()) + " " + typeof(IFace[]).IsAssignableFrom(v2.MakeArrayType()));
        // lỗi
        Try("byref", () => typeof(int[]).GetMethod("Address").Invoke(new int[1], new object[] { 0 }));
        Try("handle", () => FieldInfo.GetFieldFromHandle(typeof(G<int>).GetField("F").FieldHandle, typeof(G<string>).TypeHandle));
        Try("handle2", () => FieldInfo.GetFieldFromHandle(typeof(G<int>).GetField("F").FieldHandle, typeof(G<int>).TypeHandle));
        Try("open", () => Delegate.CreateDelegate(typeof(Action), typeof(P).GetMethod("Gen")));
        Try("const", () => typeof(string).GetProperty("Length").GetConstantValue());
        // biến cục bộ của phương thức generic trên lớp đã có đối số
        var k = typeof(G<>).GetMethod("M").GetGenericArguments()[0]; bool seen = false, i4 = false; foreach (var l in typeof(G<int>).GetMethod("M").GetMethodBody().LocalVariables) { if (l.LocalType == k) seen = true; if (l.LocalType == typeof(int)) i4 = true; } Console.WriteLine(seen + " " + i4);
        // ReflectionOnly
        var ro = Assembly.ReflectionOnlyLoadFrom(typeof(P).Assembly.Location); var rt = ro.GetType("P"); Console.WriteLine(ro.ReflectionOnly + " " + typeof(P).Assembly.ReflectionOnly + " " + (rt != typeof(P)) + " " + rt.BaseType + " " + AppDomain.CurrentDomain.ReflectionOnlyGetAssemblies().Length);
        var rf = rt.GetField("stat", BindingFlags.NonPublic | BindingFlags.Static); Try("get", () => rf.GetValue(null)); Try("set", () => { rf.SetValue(null, 8); return 0; }); Try("invoke", () => rt.GetMethod("Gen").MakeGenericMethod(typeof(int)).Invoke(null, null)); Try("new", () => ro.CreateInstance("Own")); Console.WriteLine(stat);
        // proxy
        var p = new Px(typeof(IComparable)); var tp = p.GetTransparentProxy(); Console.WriteLine(typeof(object).GetMethod("GetType").Invoke(tp, null) + " " + p.N);
        var w = new Own(); Console.WriteLine(w.Same(Thread.CurrentContext) + " " + w.Child()); Console.WriteLine(typeof(Own).GetField("D").GetValue(w) + " " + typeof(Own).GetField("S").GetValue(w)); typeof(Own).GetField("S").SetValue(w, "xyz"); Console.WriteLine(w.S);
        long b0 = GC.GetAllocatedBytesForCurrentThread(); var th = new Thread(() => { for (int i = 0; i < 1000; i++) GC.KeepAlive(new byte[10000]); }); th.Start(); th.Join(); long b1 = GC.GetAllocatedBytesForCurrentThread(); GC.KeepAlive(new byte[1000000]); long b2 = GC.GetAllocatedBytesForCurrentThread(); Console.WriteLine((b1 - b0 < 1000000) + " " + (b2 - b1 >= 1000000 && b2 - b1 < 1100000));
        Console.WriteLine(Marshal.GetComSlotForMethodInfo(typeof(IUnk).GetMethod("B")) + " " + Marshal.GetComSlotForMethodInfo(typeof(IDual).GetMethod("B")));
    }
}
