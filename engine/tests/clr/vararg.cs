// Hàm __arglist: gọi thẳng, có this, ArgIterator, tham số mọi cỡ, qua Reflection.Emit và delegate trên phương thức giao diện.
using System; using System.Runtime.InteropServices; using System.Text; using System.Reflection; using System.Reflection.Emit;
public struct Big { public long A, B, C; public override string ToString() { return A + "/" + B + "/" + C; } } public enum Col { Red, Green } public interface IGet { int Two(); } public class Getter : IGet { public int Two() { return 22; } } public delegate int IntFn();
public class P {
 [DllImport("msvcrt.dll", CallingConvention = CallingConvention.Cdecl, CharSet = CharSet.Ansi)] static extern int sprintf(StringBuilder o, string f, __arglist);
 public static string Show(string head, __arglist) { var it = new ArgIterator(__arglist); string s = head + it.GetRemainingCount(); while (it.GetRemainingCount() > 0) { var ty = Type.GetTypeFromHandle(it.GetNextArgType()); s += " " + ty.Name + "=" + (TypedReference.ToObject(it.GetNextArg()) ?? "null"); } return s; }
 int k = 7; int Sum(int a, long b, __arglist) { var it = new ArgIterator(__arglist); int s = a + (int)b * k; int n = it.GetRemainingCount(); for (int i = 0; i < n; i++) s = s * 10 + __refvalue(it.GetNextArg(), int); return s; }
 static int Count(__arglist) { return new ArgIterator(__arglist).GetRemainingCount(); }
 static double Avg(int n, __arglist) { var it = new ArgIterator(__arglist); double t = 0; while (n-- > 0) t += __refvalue(it.GetNextArg(typeof(double).TypeHandle), double); GC.Collect(); return t; }
 static string Fwd(int depth, __arglist) { if (depth == 0) return new ArgIterator(__arglist).GetRemainingCount().ToString(); return Fwd(depth - 1, __arglist("x", depth)) + Show("d", __arglist(depth, "q")); }
 static void Main() {
  { var o = new StringBuilder(200); int k = sprintf(o, "%d|%s|%.3f|%c|%lld", __arglist(42, "chu", 3.14159, (int)'z', 1L << 40)); Console.WriteLine(k + " " + o); o.Clear(); sprintf(o, "khong", __arglist()); Console.WriteLine(o); }
  Console.WriteLine(Show("a", __arglist())); Console.WriteLine(Show("b", __arglist(1, "hai", 3.5, 'c', (byte)9, 1.25f, long.MaxValue))); Console.WriteLine(Show("c", __arglist(new Big { A = 1, B = 2, C = 3 }, Col.Green, (string)null, (object)5, new[] { 1, 2 }, DateTime.MinValue.Year)));
  Console.WriteLine(new P().Sum(1, 2, __arglist(3, 4, 5))); Console.WriteLine(Count(__arglist())); Console.WriteLine(Count(__arglist(1, 2, 3, 4))); double z = 0; for (int i = 0; i < 300; i++) z += Avg(3, __arglist(1.0 * i, 2.0, 3.0)); Console.WriteLine(z); Console.WriteLine(Fwd(3, __arglist()));
  try { typeof(P).GetMethod("Show").Invoke(null, new object[] { "x" }); } catch (Exception e) { Console.WriteLine(e.GetType().Name); }
  var ab = AppDomain.CurrentDomain.DefineDynamicAssembly(new AssemblyName("Va"), AssemblyBuilderAccess.RunAndSave); var mb = ab.DefineDynamicModule("Va", "Va.dll"); var tb = mb.DefineType("T", TypeAttributes.Public); var m = tb.DefineMethod("Go", MethodAttributes.Public | MethodAttributes.Static, typeof(string), Type.EmptyTypes); var il = m.GetILGenerator(); il.Emit(OpCodes.Ldstr, "dyn"); il.Emit(OpCodes.Ldc_I4, 5); il.Emit(OpCodes.Ldstr, "năm"); il.EmitCall(OpCodes.Call, typeof(P).GetMethod("Show"), new[] { typeof(int), typeof(string) }); il.Emit(OpCodes.Ret);
  m = tb.DefineMethod("Dl", MethodAttributes.Public | MethodAttributes.Static, typeof(int), Type.EmptyTypes); il = m.GetILGenerator(); il.Emit(OpCodes.Newobj, typeof(Getter).GetConstructor(Type.EmptyTypes)); il.Emit(OpCodes.Ldftn, typeof(IGet).GetMethod("Two")); il.Emit(OpCodes.Newobj, typeof(IntFn).GetConstructors()[0]); il.Emit(OpCodes.Call, typeof(IntFn).GetMethod("Invoke")); il.Emit(OpCodes.Ret);
  var t = tb.CreateType(); Console.WriteLine(t.GetMethod("Go").Invoke(null, null)); Console.WriteLine(t.GetMethod("Dl").Invoke(null, null)); ab.Save("Va.dll"); var u = Assembly.LoadFrom("Va.dll").GetType("T"); Console.WriteLine(u.GetMethod("Go").Invoke(null, null));
 }
}
