// Những góc hiếm của bộ chạy: modifier trong chữ ký, calli sai kiểu, delegate tới phương thức generic mở, kiểu thiếu thân, stack trace qua bộ lọc.
using System;
using System.IO;
using System.Reflection;
using System.Reflection.Emit;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

[ComImport, Guid("06A82D35-8946-4E2E-AE71-DADDE8341F5D")]
class NoItf { [MethodImpl(MethodImplOptions.InternalCall)] public static extern void Lost(); }
class Open<A, B> { public static void Blah() { } }
public class GBase { public virtual string Name<T>(int i) { return "base " + typeof(T).Name + " " + i; } }
public interface INeed { int A(); int B(); }
public class Far : MarshalByRefObject {
    public string Who<T>() { return "generic " + typeof(T).Name + " " + AppDomain.CurrentDomain.FriendlyName; }
    public string Who() { return "plain " + AppDomain.CurrentDomain.FriendlyName; }
    public string Who(int x) { return "int " + x; }
    public string Who(string s) { return "string " + s; }
    public T Echo<T>(T v, string s) { return v; }
}

static class P {
    static object nil;
    static bool Hash(int i) { return nil.GetHashCode() == i; }
    static bool Inner(int i) { return Hash(i); }
    static bool No(Exception e) { GC.Collect(); return false; }
    static bool Filtered(int i) { bool r = true; try { r = Inner(i); } catch (Exception e) when (No(e)) { } return r; }
    static string Try(Action a) { try { a(); return "êm"; } catch (Exception e) { while (e is TargetInvocationException) e = e.InnerException; return e.GetType().Name; } }

    static ModuleBuilder mb;
    static Type WithM(string name, Type parent, Type[] req, Type[] opt) {
        TypeBuilder tb = mb.DefineType(name, TypeAttributes.Public, parent ?? typeof(object));
        MethodBuilder m = tb.DefineMethod("M", MethodAttributes.Public | MethodAttributes.HideBySig | MethodAttributes.Virtual, CallingConventions.Standard, typeof(string), null, null,
            new[] { typeof(int) }, req == null ? null : new[] { req }, opt == null ? null : new[] { opt });
        ILGenerator il = m.GetILGenerator(); il.Emit(OpCodes.Ldstr, name); il.Emit(OpCodes.Ret); return tb.CreateType();
    }
    static string CallM(Type decl, Type real) {
        DynamicMethod d = new DynamicMethod("c", typeof(string), new[] { typeof(object) }, typeof(P).Module, true); ILGenerator il = d.GetILGenerator();
        il.Emit(OpCodes.Ldarg_0); il.Emit(OpCodes.Ldc_I4_0); il.Emit(OpCodes.Callvirt, decl.GetMethod("M")); il.Emit(OpCodes.Ret);
        return ((Func<object, string>)d.CreateDelegate(typeof(Func<object, string>)))(Activator.CreateInstance(real));
    }

    static void Main() {
        // stack trace còn đủ phương thức nhỏ, kể cả khi bộ lọc đã chạy ở giữa
        try { Filtered(1); } catch (NullReferenceException e) { string s = e.StackTrace; Console.WriteLine("{0} {1} {2} {3}", s.Contains("P.Hash"), s.Contains("P.Inner"), s.Contains("P.Filtered"), s.IndexOf("P.Hash") < s.IndexOf("P.Inner")); }

        Console.WriteLine("com: " + Try(NoItf.Lost));
        Delegate open = Delegate.CreateDelegate(typeof(Action), null, typeof(Open<,>).GetMethod("Blah"), true);
        Console.WriteLine("mở: " + Try((Action)open));

        mb = AppDomain.CurrentDomain.DefineDynamicAssembly(new AssemblyName("dyn"), AssemblyBuilderAccess.Run).DefineDynamicModule("dyn");
        Type a = typeof(IsVolatile), b = typeof(IsConst);
        Type p = WithM("Parent", null, new[] { a }, null), p2 = WithM("Parent2", null, new[] { a, b }, null);
        foreach (Type t in new[] { WithM("Same", p, new[] { a }, null), WithM("None", p, null, null), WithM("Opt", p, null, new[] { a }), WithM("Other", p, new[] { b }, null) }) Console.WriteLine("modifier: {0} -> {1}", t.Name, CallM(p, t));
        foreach (Type t in new[] { WithM("Fwd", p2, new[] { a, b }, null), WithM("Back", p2, new[] { b, a }, null) }) Console.WriteLine("modifier: {0} -> {1}", t.Name, CallM(p2, t));

        // Emit(Call, định nghĩa generic) là gọi với tham số generic của chính phương thức đang viết
        TypeBuilder g = mb.DefineType("G", TypeAttributes.Public, typeof(GBase)); MethodInfo bm = typeof(GBase).GetMethod("Name");
        MethodBuilder gm = g.DefineMethod("Name", MethodAttributes.Public | MethodAttributes.Virtual, typeof(string), new[] { typeof(int) }); gm.DefineGenericParameters("T");
        ILGenerator il = gm.GetILGenerator(); il.Emit(OpCodes.Ldarg_0); il.Emit(OpCodes.Ldc_I4, 7); il.Emit(OpCodes.Call, bm); il.Emit(OpCodes.Ret);
        Console.WriteLine(((GBase)Activator.CreateInstance(g.CreateType())).Name<Version>(1));

        // lớp thiếu một phương thức của giao diện
        Console.WriteLine("thiếu thân: " + Try(delegate {
            TypeBuilder n = mb.DefineType("Lack", TypeAttributes.Public, typeof(object), new[] { typeof(INeed) });
            MethodBuilder m = n.DefineMethod("A", MethodAttributes.Public | MethodAttributes.Virtual | MethodAttributes.Final | MethodAttributes.NewSlot, typeof(int), Type.EmptyTypes);
            ILGenerator x = m.GetILGenerator(); x.Emit(OpCodes.Ldc_I4_1); x.Emit(OpCodes.Ret); Activator.CreateInstance(n.CreateType());
        }));

        // calli đưa số vào chỗ của chuỗi
        Console.WriteLine("calli: " + Try(delegate {
            DynamicMethod d = new DynamicMethod("ci", typeof(int), Type.EmptyTypes, typeof(P).Module, true); ILGenerator x = d.GetILGenerator();
            x.Emit(OpCodes.Ldc_R4, 1.13f); x.Emit(OpCodes.Ldftn, typeof(P).GetMethod("Len", BindingFlags.NonPublic | BindingFlags.Static)); x.EmitCalli(OpCodes.Calli, CallingConventions.Standard, typeof(int), new[] { typeof(string) }, null); x.Emit(OpCodes.Ret);
            ((Func<int>)d.CreateDelegate(typeof(Func<int>)))();
        }));

        // qua AppDomain: M() và M<T>() cùng tên, cùng số tham số
        AppDomain dom = AppDomain.CreateDomain("xa");
        Far f = (Far)dom.CreateInstanceAndUnwrap(typeof(Far).Assembly.FullName, "Far");
        Console.WriteLine("{0}; {1}; {2}; {3}; {4}", f.Who<Uri>(), f.Who(), f.Who(3), f.Who("s"), f.Echo(5, "x"));

        // thư mục hiện tại quá dài
        string back = Directory.GetCurrentDirectory(), top = Path.Combine(back, "sau-" + System.Diagnostics.Process.GetCurrentProcess().Id), part = new string('d', 40);
        Console.WriteLine("sâu: " + Try(delegate { Directory.CreateDirectory(top); Directory.SetCurrentDirectory(top); for (int i = 0; i < 200; i++) { Directory.CreateDirectory(part); Directory.SetCurrentDirectory(part); if (!Directory.GetCurrentDirectory().EndsWith(part)) throw new Exception("lệch"); } }));
        Directory.SetCurrentDirectory(back); try { Directory.Delete(top, true); } catch (IOException) { }
    }
    static int Len(string s) { return s.Length; }
}
