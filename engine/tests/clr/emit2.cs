// Reflection.Emit: token, GUID, kiểu chưa dựng xong, TypeResolve, quyền private, ném vật không phải Exception.
using System; using System.Collections.Generic; using System.Reflection; using System.Reflection.Emit; using System.Runtime.CompilerServices; using System.Runtime.InteropServices;
public class Lookup<T> { public static string N = typeof(T).Name; } public class Box<T> { public T F; public string Who() { return typeof(T).Name; } }
public interface IPlain { int A(string s, ref int n, object[] o); [ComVisible(false)] void Hid(); List<int> B([In] double d, out byte b); } public class Outer { public class Inner { } public struct Val { } } public class Gen<T> { }
class P {
 static void W(object o) { Console.WriteLine(o); }
 static void Try(string n, Action a) { try { a(); W(n + ": ok"); } catch (Exception e) { while (e is TargetInvocationException) e = e.InnerException; W(n + ": " + e.GetType().Name); } }
 static ModuleBuilder Mod(string n, AssemblyBuilderAccess ac = AssemblyBuilderAccess.RunAndSave) { return AppDomain.CurrentDomain.DefineDynamicAssembly(new AssemblyName(n), ac).DefineDynamicModule(n, n + ".dll"); }
 static Func<int> Thrower(Module m) {
  var dm = m == null ? new DynamicMethod("th", typeof(int), Type.EmptyTypes) : new DynamicMethod("th", typeof(int), Type.EmptyTypes, m); var il = dm.GetILGenerator(); var r = il.DeclareLocal(typeof(int));
  il.BeginExceptionBlock(); il.Emit(OpCodes.Ldstr, "hello"); il.Emit(OpCodes.Throw); il.BeginCatchBlock(typeof(string)); il.Emit(OpCodes.Pop); il.Emit(OpCodes.Ldc_I4_3); il.Emit(OpCodes.Stloc, r); il.EndExceptionBlock(); il.Emit(OpCodes.Ldloc, r); il.Emit(OpCodes.Ret); return (Func<int>)dm.CreateDelegate(typeof(Func<int>));
 }
 static void Main() {
  { // token theo thứ tự khai báo, ResolveMember
   var m = Mod("Tok"); var tb = m.DefineType("T"); var m1 = tb.DefineMethod("First", MethodAttributes.Static | MethodAttributes.Public, typeof(string), Type.EmptyTypes); var il = m1.GetILGenerator(); il.Emit(OpCodes.Ldsfld, typeof(string).GetField("Empty")); il.Emit(OpCodes.Ret); tb.DefineDefaultConstructor(MethodAttributes.Public);
   var m2 = tb.DefineMethod("Second", MethodAttributes.Static | MethodAttributes.Public, typeof(void), Type.EmptyTypes); m2.GetILGenerator().Emit(OpCodes.Ret); var t = tb.CreateType(); W(m1.GetToken().Token.ToString("x")); W(m2.GetToken().Token.ToString("x")); W(m.ResolveMethod(m1.GetToken().Token).Name); W(m.ResolveMethod(m2.GetToken().Token).Name); W(m.ResolveMember(0x0a000001)); W(t.GetMethod("Second").MetadataToken == m2.GetToken().Token);
   W(m.GetMethodToken(typeof(Console).GetMethod("Beep", Type.EmptyTypes)).Token == m.GetMethodToken(typeof(Console).GetMethod("Beep", Type.EmptyTypes)).Token); Try("token hỏng", () => m.ResolveField(0x4001234)); W(m.ResolveString(m.GetStringConstant("chuỗi").Token));
  }
  { // ldtoken trên kiểu generic trần, thể hiện mở trong phương thức generic, trước và sau khi Save
   var m = Mod("GenTok"); var g = m.DefineType("G", TypeAttributes.Public); var tp = g.DefineGenericParameters("T")[0]; var ctor = g.DefineDefaultConstructor(MethodAttributes.Public); var f = g.DefineField("F", tp, FieldAttributes.Public); var p = m.DefineType("Q", TypeAttributes.Public);
   var mm = p.DefineMethod("M", MethodAttributes.Public | MethodAttributes.Static); var ta = mm.DefineGenericParameters("TA")[0]; mm.SetReturnType(typeof(Type)); var gi = g.MakeGenericType(ta); var il = mm.GetILGenerator(); il.Emit(OpCodes.Newobj, TypeBuilder.GetConstructor(gi, ctor)); il.Emit(OpCodes.Ldfld, TypeBuilder.GetField(gi, f)); il.Emit(OpCodes.Pop); il.Emit(OpCodes.Ldtoken, typeof(List<>)); il.Emit(OpCodes.Call, typeof(Type).GetMethod("GetTypeFromHandle")); il.Emit(OpCodes.Ret);
   var who = p.DefineMethod("Who", MethodAttributes.Public | MethodAttributes.Static); ta = who.DefineGenericParameters("TB")[0]; who.SetReturnType(typeof(string)); gi = typeof(Box<>).MakeGenericType(ta); il = who.GetILGenerator(); il.Emit(OpCodes.Newobj, TypeBuilder.GetConstructor(gi, typeof(Box<>).GetConstructor(Type.EmptyTypes))); il.Emit(OpCodes.Call, TypeBuilder.GetMethod(gi, typeof(Box<>).GetMethod("Who"))); il.Emit(OpCodes.Ret);
   g.CreateType(); var q = p.CreateType(); ((AssemblyBuilder)m.Assembly).Save("GenTok.dll"); W(q.GetMethod("M").MakeGenericMethod(typeof(int)).Invoke(null, null)); W(q.GetMethod("Who").MakeGenericMethod(typeof(int)).Invoke(null, null)); W(q.GetMethod("Who").MakeGenericMethod(typeof(string)).Invoke(null, null));
  }
  W(new Guid(typeof(IPlain).GUID.ToByteArray())); W(typeof(Outer.Inner).GUID); W(typeof(Outer.Val).GUID); { var m = Mod("GuidAsm"); var tb = m.DefineType("NS.GuidType"); tb.CreateType(); W(tb.GUID); }
  { // lớp thiếu phương thức của giao diện, trường tĩnh kiểu chưa dựng, assembly chỉ để ghi
   var m = Mod("Bad"); var tb = m.DefineType("Miss", TypeAttributes.Class, null, new[] { typeof(IComparable) }); Try("thiếu phương thức", () => Activator.CreateInstance(tb.CreateType())); var en = m.DefineEnum("En", TypeAttributes.Public, typeof(int)); var ho = m.DefineType("Holder", TypeAttributes.Public); ho.DefineDefaultConstructor(MethodAttributes.Public); ho.DefineField("e", en, FieldAttributes.Static | FieldAttributes.Public); var ht = ho.CreateType(); try { Activator.CreateInstance(ht); W("?"); } catch (TypeLoadException e) { W(e.TypeName); }
   var s = Mod("SaveOnly", AssemblyBuilderAccess.Save); Try("chỉ ghi", () => Activator.CreateInstance(s.DefineType("S", TypeAttributes.Public).CreateType()));
  }
  { // gọi ctor private của lớp cha
   var m = Mod("Priv"); var a = m.DefineType("Pa"); a.DefineDefaultConstructor(MethodAttributes.Private); var pa = a.CreateType(); var b = m.DefineType("Ch", TypeAttributes.Class, pa); b.DefineDefaultConstructor(MethodAttributes.Public); var ch = b.CreateType(); Try("private", () => Activator.CreateInstance(ch));
  }
  { // TypeResolve cho tham số của thể hiện generic
   var m = Mod("Res"); var late = m.DefineType("Late"); int hits = 0; ResolveEventHandler h = (o, e) => { hits++; late.CreateType(); return late.Assembly; }; AppDomain.CurrentDomain.TypeResolve += h; var fld = TypeBuilder.GetField(typeof(Lookup<>).MakeGenericType(late), typeof(Lookup<>).GetField("N")); var u = m.DefineType("User"); var me = u.DefineMethod("Go", MethodAttributes.Public | MethodAttributes.Static, typeof(string), Type.EmptyTypes); var il = me.GetILGenerator(); il.Emit(OpCodes.Ldsfld, fld); il.Emit(OpCodes.Ret); W(u.CreateType().GetMethod("Go").Invoke(null, null)); W(hits); AppDomain.CurrentDomain.TypeResolve -= h;
  }
  { // vật ném không phải Exception
   var wrap = AppDomain.CurrentDomain.DefineDynamicAssembly(new AssemblyName("Wr"), AssemblyBuilderAccess.Run); wrap.SetCustomAttribute(new CustomAttributeBuilder(typeof(RuntimeCompatibilityAttribute).GetConstructor(Type.EmptyTypes), new object[0], new[] { typeof(RuntimeCompatibilityAttribute).GetProperty("WrapNonExceptionThrows") }, new object[] { true }));
   W(Thrower(null)()); try { W(Thrower(wrap.ManifestModule)()); } catch (RuntimeWrappedException e) { W("bọc " + e.WrappedException); } try { W(Thrower(typeof(P).Module)()); } catch (Exception e) { W(e.GetType().Name + " " + ((RuntimeWrappedException)e).WrappedException); }
  }
  Try("TypeDelegator", () => { var tb = Mod("Dlg").DefineType("D", TypeAttributes.Public); tb.DefineField("Foo", new TypeDelegator(typeof(int)), FieldAttributes.Public); W(tb.CreateType().GetField("Foo").FieldType); });
 }
}
