// Phản chiếu: kiểu, thành viên, gọi động, thuộc tính, sinh mã lúc chạy, tuần tự hoá, tài nguyên, bảo mật và băm.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Reflection.Emit;
using System.Runtime.Serialization;
using System.Runtime.Serialization.Formatters.Binary;
using System.Security.Cryptography;
using System.Text;

[assembly: AssemblyTitle("Bộ dò phản chiếu")]
[assembly: AssemblyVersion("1.2.3.4")]

class Program
{
    static readonly string[] Sections = { "types", "members", "invoke", "attributes", "emit", "expressions", "serialize", "crypto", "assembly", "component" };
    static readonly Action[] Bodies = { Types, Members, Invoke, Attributes, Emitting, Expressions, Serialize, Crypto, Assemblies, Component };
    const BindingFlags All = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance | BindingFlags.Static | BindingFlags.DeclaredOnly;

    [AttributeUsage(AttributeTargets.All, AllowMultiple = true)] public class TagAttribute : Attribute { public string Name; public int[] Nums { get; set; } public Type T; public DayOfWeek Day; public TagAttribute(string n) { Name = n; } }
    public interface IFoo { int Bar(int x); }
    [Tag("a", Day = DayOfWeek.Friday, T = typeof(List<int>)), Serializable] public class Foo : IFoo, ICloneable
    {
        public int Pub = 1; private string priv = "bí mật"; protected static readonly long Stat = 5; public const string Const = "hằng"; [NonSerialized] public int Skip = 9;
        [Tag("p")] public int Prop { get; private set; } public string this[int i] { get { return "ô" + i; } } public event EventHandler Changed;
        public Foo() { } public Foo(int p) { Prop = p; } protected Foo(string s, int n) { priv = s + n; }
        public int Bar(int x) { return x + Pub; } [Tag("m1"), Tag("m2", Nums = new[] { 1, 2 })] public virtual string Over(string s) { return "s:" + s; } public string Over(int i, double d = 1.5) { return "i:" + i; } private static int Hidden(ref int a, out string b, params object[] c) { a++; b = "ra" + c.Length; return a * 2; } public T Gen<T>(T x) { return x; } public object Clone() { return MemberwiseClone(); } public string Secret() { return priv; } protected void Fire() { if (Changed != null) Changed(this, EventArgs.Empty); } public void Throws() { throw new InvalidOperationException("trong"); }
    }
    public class Sub : Foo { public override string Over(string s) { return "sub"; } public new int Pub = 2; } abstract class Abs { public abstract void M(); } struct Val { public int A; public string B; } enum Col : short { Red = 1, Green } delegate int Del(string s, int n);
    public class Gen1<T, U> where T : class, new() where U : struct { public T F; public List<U> G; public class Nest { } }

    static void Types()
    {
        foreach (Type t in new[] { typeof(int), typeof(string), typeof(Foo), typeof(Abs), typeof(Val), typeof(Col), typeof(Del), typeof(IFoo), typeof(int[]), typeof(int[,]), typeof(int?), typeof(List<int>), typeof(List<>), typeof(void), typeof(int).MakePointerType(), typeof(Gen1<,>.Nest) })
            Line("type_" + t.Name, t.FullName + "|" + (t.BaseType == null ? "null" : t.BaseType.Name) + "|" + (t.IsClass ? "C" : "") + (t.IsValueType ? "V" : "") + (t.IsEnum ? "E" : "") + (t.IsInterface ? "I" : "") + (t.IsArray ? "A" : "") + (t.IsAbstract ? "b" : "") + (t.IsSealed ? "s" : "") + (t.IsPublic ? "p" : "") + (t.IsNested ? "n" : "") + (t.IsGenericType ? "g" : "") + (t.ContainsGenericParameters ? "o" : "") + (t.IsPrimitive ? "r" : "") + (t.IsSerializable ? "z" : "") + "|" + Type.GetTypeCode(t) + "|" + (int)t.Attributes);
        Line("aqn", typeof(int).AssemblyQualifiedName + "|" + typeof(Dictionary<int, Foo>)); Try("gettype", () => Type.GetType("System.Collections.Generic.List`1[System.Int32]") + "," + Type.GetType("Program+Foo") + "," + (Type.GetType("Không.Có") == null) + "," + Type.GetType("system.int32", false, true) + "," + Type.GetType("System.Int32[,]")); Try("gettype_throw", () => Type.GetType("Nope", true));
        Line("assignable", typeof(object).IsAssignableFrom(typeof(int)) + "," + typeof(IFoo).IsAssignableFrom(typeof(Sub)) + "," + typeof(IEnumerable<object>).IsAssignableFrom(typeof(List<string>)) + "," + typeof(int).IsAssignableFrom(typeof(short)) + "," + typeof(Sub).IsSubclassOf(typeof(Foo)) + "," + typeof(int[]).IsAssignableFrom(typeof(uint[]))); Line("interfaces", string.Join(",", typeof(List<int>).GetInterfaces().Select(x => x.Name).OrderBy(x => x, StringComparer.Ordinal)));
        var g = typeof(Gen1<,>); Line("generic", string.Join(",", g.GetGenericArguments().Select(x => x.Name + ":" + x.GenericParameterAttributes + ":" + x.GenericParameterPosition)) + "|" + g.MakeGenericType(typeof(Foo), typeof(int)).GetField("G").FieldType + "|" + typeof(List<int>).GetGenericTypeDefinition() + "|" + g.GetGenericArguments()[1].GetGenericParameterConstraints().Length); Try("generic_bad", () => g.MakeGenericType(typeof(int), typeof(int)));
        Line("element", typeof(int[][]).GetElementType() + "," + typeof(int).MakeArrayType(2) + "," + typeof(int).MakeByRefType() + "," + typeof(int).MakePointerType() + "," + typeof(int[,,]).GetArrayRank() + "," + typeof(Foo).DeclaringType + "," + typeof(int?).GetGenericArguments()[0] + "," + Nullable.GetUnderlyingType(typeof(int?)));
    }

    static void Members()
    {
        Line("methods", string.Join(";", typeof(Foo).GetMethods(All).Select(m => m.ToString()).OrderBy(x => x, StringComparer.Ordinal))); Line("fields", string.Join(";", typeof(Foo).GetFields(All).Select(f => f + ":" + f.Attributes).OrderBy(x => x, StringComparer.Ordinal))); Line("ctors", string.Join(";", typeof(Foo).GetConstructors(All).Select(c => c + ":" + c.IsPublic).OrderBy(x => x, StringComparer.Ordinal))); Line("props", string.Join(";", typeof(Foo).GetProperties(All).Select(p => p + ":" + p.CanWrite + ":" + p.GetIndexParameters().Length).OrderBy(x => x, StringComparer.Ordinal)));
        Line("events", string.Join(";", typeof(Foo).GetEvents(All).Select(e => e + ":" + e.GetAddMethod().Name))); Line("nested", string.Join(";", typeof(Program).GetNestedTypes(All).Where(t => !t.Name.Contains("<")).Select(t => t.Name).OrderBy(x => x, StringComparer.Ordinal))); Line("inherited", typeof(Sub).GetMethods().Count(m => m.DeclaringType == typeof(Foo)) + "," + typeof(Sub).GetMethod("Over", new[] { typeof(string) }).DeclaringType.Name + "," + typeof(Sub).GetField("Pub").DeclaringType.Name + "," + typeof(Sub).GetMethod("Over", new[] { typeof(string) }).GetBaseDefinition().DeclaringType.Name);
        var h = typeof(Foo).GetMethod("Hidden", All); Line("params", string.Join(";", h.GetParameters().Select(p => p.Position + p.Name + ":" + p.ParameterType + ":" + p.IsOut + ":" + p.Attributes)) + "|" + h.ReturnType + "|" + h.Attributes); var o = typeof(Foo).GetMethod("Over", new[] { typeof(int), typeof(double) }); Line("default_param", o.GetParameters()[1].IsOptional + "," + Convert.ToString(o.GetParameters()[1].DefaultValue, CultureInfo.InvariantCulture)); Try("ambiguous", () => typeof(Foo).GetMethod("Over")); Line("member_type", typeof(Foo).GetMember("Bar")[0].MemberType + "," + typeof(Foo).GetMember("Pro*").Length + "," + (typeof(Foo).GetMethod("priv") == null)); Line("const", typeof(Foo).GetField("Const").GetRawConstantValue() + "," + typeof(Foo).GetField("Const").IsLiteral + "," + typeof(Col).GetField("Green").GetRawConstantValue());
        Line("map", string.Join(",", typeof(Foo).GetInterfaceMap(typeof(IFoo)).TargetMethods.Select(x => x.Name))); var il = typeof(Foo).GetMethod("Bar").GetMethodBody(); Line("body", il.GetILAsByteArray().Length + "," + il.LocalVariables.Count + "," + BitConverter.ToString(il.GetILAsByteArray()).Substring(0, 8)); Line("enum_fields", string.Join(",", typeof(Col).GetFields().Select(f => f.Name)));
    }

    static void Invoke()
    {
        var f = (Foo)Activator.CreateInstance(typeof(Foo), 7); Line("create", f.Prop + "," + Activator.CreateInstance<Sub>().Over("x") + "," + Activator.CreateInstance(typeof(Val)) + "," + ((int[])Activator.CreateInstance(typeof(int[]), 3)).Length); Line("ctor_protected", ((Foo)typeof(Foo).GetConstructor(All, null, new[] { typeof(string), typeof(int) }, null).Invoke(new object[] { "z", 3 })).Secret()); var h = typeof(Foo).GetMethod("Hidden", All); object[] a = { 4, null, new object[] { 1, 2 } }; Line("ref_out", h.Invoke(null, a) + "," + a[0] + "," + a[1]);
        typeof(Foo).GetField("priv", All).SetValue(f, "đổi"); Line("field", f.Secret() + "," + typeof(Foo).GetField("Stat", All).GetValue(null)); typeof(Foo).GetProperty("Prop").SetValue(f, 42, null); Line("prop", f.Prop + "," + typeof(Foo).GetProperty("Item").GetValue(f, new object[] { 3 })); Line("virtual", typeof(Foo).GetMethod("Over", new[] { typeof(string) }).Invoke(new Sub(), new object[] { "x" })); Line("generic", typeof(Foo).GetMethod("Gen").MakeGenericMethod(typeof(int)).Invoke(f, new object[] { 5 }) + "," + typeof(Foo).GetMethod("Gen").MakeGenericMethod(typeof(string)));
        Try("target_ex", () => { try { return typeof(Foo).GetMethod("Throws").Invoke(f, null); } catch (TargetInvocationException e) { return e.InnerException.Message; } }); Try("bad_arg", () => typeof(Foo).GetMethod("Bar").Invoke(f, new object[] { "x" })); Try("bad_count", () => typeof(Foo).GetMethod("Bar").Invoke(f, new object[0])); Try("null_target", () => typeof(Foo).GetMethod("Bar").Invoke(null, new object[] { 1 })); Try("wrong_target", () => typeof(Foo).GetMethod("Bar").Invoke("x", new object[] { 1 })); Try("widen", () => typeof(Foo).GetMethod("Bar").Invoke(f, new object[] { (short)3 })); Try("null_to_int", () => typeof(Foo).GetMethod("Bar").Invoke(f, new object[] { null }));
        Try("invokemember", () => typeof(Foo).InvokeMember("Over", BindingFlags.InvokeMethod | BindingFlags.Public | BindingFlags.Instance, null, f, new object[] { "q" }) + "," + typeof(Foo).InvokeMember("Pub", BindingFlags.GetField | BindingFlags.Public | BindingFlags.Instance, null, f, null)); Try("abstract", () => Activator.CreateInstance(typeof(Abs))); Try("no_ctor", () => Activator.CreateInstance(typeof(Foo), "a", "b", "c")); Try("static_readonly", () => { typeof(Foo).GetField("Const").SetValue(null, "x"); return 0; }); object bx = new Val(); typeof(Val).GetField("A").SetValue(bx, 5); Line("struct_field", ((Val)bx).A); object en = Enum.ToObject(typeof(Col), (short)2); Line("enum", en); int n = 0; EventHandler eh = (s, e) => n++; typeof(Foo).GetEvent("Changed").AddEventHandler(f, eh); typeof(Foo).GetMethod("Fire", All).Invoke(f, null); Line("event", n);
    }

    static string Show(TagAttribute t) { return t.Name + "/" + t.Day + "/" + t.T + "/" + (t.Nums == null ? "null" : string.Join("+", t.Nums)); }
    static void Attributes()
    {
        Line("class", string.Join(";", typeof(Foo).GetCustomAttributes(typeof(TagAttribute), false).Cast<TagAttribute>().Select(Show))); Line("inherit", typeof(Sub).GetCustomAttributes(typeof(TagAttribute), true).Length + "," + typeof(Sub).GetCustomAttributes(typeof(TagAttribute), false).Length + "," + Attribute.IsDefined(typeof(Sub), typeof(TagAttribute))); Line("method", string.Join(";", typeof(Foo).GetMethod("Over", new[] { typeof(string) }).GetCustomAttributes(typeof(TagAttribute), false).Cast<TagAttribute>().Select(Show).OrderBy(x => x, StringComparer.Ordinal))); Line("prop", ((TagAttribute)Attribute.GetCustomAttribute(typeof(Foo).GetProperty("Prop"), typeof(TagAttribute))).Name); Line("data", string.Join(";", CustomAttributeData.GetCustomAttributes(typeof(Foo)).Select(x => x.Constructor.DeclaringType.Name + ":" + x.ConstructorArguments.Count + ":" + x.NamedArguments.Count).OrderBy(x => x, StringComparer.Ordinal))); Line("pseudo", typeof(Foo).IsSerializable + "," + typeof(Foo).GetField("Skip").IsNotSerialized + "," + typeof(AttributeUsageAttribute).GetCustomAttributes(false).Length); Line("usage", ((AttributeUsageAttribute)typeof(TagAttribute).GetCustomAttributes(typeof(AttributeUsageAttribute), true)[0]).ValidOn + "," + new TagAttribute("x").Equals(new TagAttribute("x")));
    }

    static void Emitting()
    {
        var dm = new DynamicMethod("cong", typeof(int), new[] { typeof(int), typeof(int) }, typeof(Program).Module); var g = dm.GetILGenerator(); var l = g.DeclareLocal(typeof(int)); var top = g.DefineLabel(); g.Emit(OpCodes.Ldc_I4_0); g.Emit(OpCodes.Stloc, l); g.MarkLabel(top); g.Emit(OpCodes.Ldloc, l); g.Emit(OpCodes.Ldarg_1); g.Emit(OpCodes.Add); g.Emit(OpCodes.Stloc, l); g.Emit(OpCodes.Ldarg_0); g.Emit(OpCodes.Ldc_I4_1); g.Emit(OpCodes.Sub); g.Emit(OpCodes.Starg_S, (byte)0); g.Emit(OpCodes.Ldarg_0); g.Emit(OpCodes.Ldc_I4_0); g.Emit(OpCodes.Bgt, top); g.Emit(OpCodes.Ldloc, l); g.Emit(OpCodes.Ret); Line("dynamic_method", ((Func<int, int, int>)dm.CreateDelegate(typeof(Func<int, int, int>)))(6, 7) + "," + dm.Invoke(null, new object[] { 2, 5 }));
        var ab = AppDomain.CurrentDomain.DefineDynamicAssembly(new AssemblyName("Sinh"), AssemblyBuilderAccess.Run); var mb = ab.DefineDynamicModule("m"); var tb = mb.DefineType("Nguoi", TypeAttributes.Public, typeof(object), new[] { typeof(IFoo) }); var fb = tb.DefineField("x", typeof(int), FieldAttributes.Private); var cb = tb.DefineConstructor(MethodAttributes.Public, CallingConventions.Standard, new[] { typeof(int) }); g = cb.GetILGenerator(); g.Emit(OpCodes.Ldarg_0); g.Emit(OpCodes.Call, typeof(object).GetConstructor(Type.EmptyTypes)); g.Emit(OpCodes.Ldarg_0); g.Emit(OpCodes.Ldarg_1); g.Emit(OpCodes.Stfld, fb); g.Emit(OpCodes.Ret); var mt = tb.DefineMethod("Bar", MethodAttributes.Public | MethodAttributes.Virtual, typeof(int), new[] { typeof(int) }); g = mt.GetILGenerator(); g.BeginExceptionBlock(); g.Emit(OpCodes.Ldarg_1); g.Emit(OpCodes.Ldarg_0); g.Emit(OpCodes.Ldfld, fb); g.Emit(OpCodes.Div); var res = g.DeclareLocal(typeof(int)); g.Emit(OpCodes.Stloc, res); g.BeginCatchBlock(typeof(DivideByZeroException)); g.Emit(OpCodes.Pop); g.Emit(OpCodes.Ldc_I4_M1); g.Emit(OpCodes.Stloc, res); g.EndExceptionBlock(); g.Emit(OpCodes.Ldloc, res); g.Emit(OpCodes.Ret); var ty = tb.CreateType(); Line("type_builder", ((IFoo)Activator.CreateInstance(ty, 4)).Bar(20) + "," + ((IFoo)Activator.CreateInstance(ty, 0)).Bar(20) + "," + ty.Name + "," + ty.Assembly.GetName().Name + "," + ty.GetFields(All).Length); var eb = mb.DefineEnum("Mau", TypeAttributes.Public, typeof(int)); eb.DefineLiteral("Do", 3); Line("enum_builder", Enum.ToObject(eb.CreateType(), 3));
    }

    static void Expressions()
    {
        var x = System.Linq.Expressions.Expression.Parameter(typeof(int), "x"); var body = System.Linq.Expressions.Expression.Condition(System.Linq.Expressions.Expression.GreaterThan(x, System.Linq.Expressions.Expression.Constant(3)), System.Linq.Expressions.Expression.Multiply(x, x), System.Linq.Expressions.Expression.Negate(x)); var f = System.Linq.Expressions.Expression.Lambda<Func<int, int>>(body, x); Line("lambda", f + "|" + f.Compile()(5) + "|" + f.Compile()(2)); System.Linq.Expressions.Expression<Func<Foo, string, string>> m = (o, s) => o.Over(s).ToUpper() + o.Prop; Line("member", m + "|" + m.Compile()(new Foo(3), "k")); int cap = 5; System.Linq.Expressions.Expression<Func<int, bool>> c = z => z > cap && z % 2 == 0; Line("closure", c.Compile()(6) + "," + c.Compile()(7) + "," + c.Compile()(4)); System.Linq.Expressions.Expression<Func<object>> n = () => new { A = 1, B = new[] { 1, 2 } }; Line("new", n.Compile()()); var i = System.Linq.Expressions.Expression.Variable(typeof(int), "i"); var brk = System.Linq.Expressions.Expression.Label(typeof(int)); var loop = System.Linq.Expressions.Expression.Block(new[] { i }, System.Linq.Expressions.Expression.Loop(System.Linq.Expressions.Expression.IfThenElse(System.Linq.Expressions.Expression.LessThan(i, System.Linq.Expressions.Expression.Constant(10)), System.Linq.Expressions.Expression.PostIncrementAssign(i), System.Linq.Expressions.Expression.Break(brk, i)), brk)); Line("loop", System.Linq.Expressions.Expression.Lambda<Func<int>>(loop).Compile()());
    }

    [Serializable] class Graph : ISerializable { public string S; public Graph Self; public Graph(string s) { S = s; Self = this; } protected Graph(SerializationInfo i, StreamingContext c) { S = i.GetString("s") + "!"; Self = (Graph)i.GetValue("self", typeof(Graph)); } public void GetObjectData(SerializationInfo i, StreamingContext c) { i.AddValue("s", S); i.AddValue("self", Self); } }
    static T Round<T>(T o) { var b = new BinaryFormatter(); var m = new MemoryStream(); b.Serialize(m, o); m.Position = 0; return (T)b.Deserialize(m); }
    static void Serialize() { Try("foo", () => { var f = Round(new Foo(8) { Pub = 77, Skip = 5 }); return f.Prop + "," + f.Pub + "," + f.Skip + "," + f.Secret(); }); Try("list", () => string.Join(",", Round(new List<int> { 1, 2, 3 }))); Try("dict", () => string.Join(",", Round(new Dictionary<string, int> { { "a", 1 }, { "b", 2 } }))); Try("graph", () => { var g = Round(new Graph("g")); return g.S + "," + ReferenceEquals(g, g.Self); }); Try("array", () => string.Join(",", Round(new object[] { 1, "x", null, 2.5m, DayOfWeek.Friday, new DateTime(2024, 1, 1) }).Select(x => Convert.ToString(x, CultureInfo.InvariantCulture)))); Try("exception", () => Round(new InvalidOperationException("tin")).Message); Try("not_serializable", () => Round(new Program())); Try("formatter_uninit", () => ((Foo)FormatterServices.GetUninitializedObject(typeof(Foo))).Pub); }

    static string Hex(byte[] b) { return BitConverter.ToString(b).Replace("-", "").ToLowerInvariant(); }
    static void Crypto()
    {
        byte[] d = Encoding.UTF8.GetBytes("Vigil Engine"); Line("md5", Hex(MD5.Create().ComputeHash(d))); Line("sha1", Hex(SHA1.Create().ComputeHash(d))); Line("sha256", Hex(SHA256.Create().ComputeHash(d))); Line("sha512", Hex(SHA512.Create().ComputeHash(d))); Line("hmac", Hex(new HMACSHA256(new byte[] { 1, 2, 3 }).ComputeHash(d))); Line("pbkdf2", Hex(new Rfc2898DeriveBytes("mk", new byte[8], 100).GetBytes(16)));
        Try("aes", () => { var a = new RijndaelManaged { Key = new byte[32], IV = new byte[16] }; byte[] c = a.CreateEncryptor().TransformFinalBlock(d, 0, d.Length); return Hex(c) + "," + Encoding.UTF8.GetString(a.CreateDecryptor().TransformFinalBlock(c, 0, c.Length)); }); Try("aes_stream", () => { var a = Aes.Create(); a.Key = new byte[16]; a.IV = new byte[16]; var m = new MemoryStream(); using (var c = new CryptoStream(m, a.CreateEncryptor(), CryptoStreamMode.Write)) c.Write(new byte[100], 0, 100); return m.ToArray().Length + "," + Hex(MD5.Create().ComputeHash(m.ToArray())); }); Try("3des", () => Hex(new TripleDESCryptoServiceProvider { Key = Enumerable.Range(1, 24).Select(x => (byte)x).ToArray(), IV = new byte[8] }.CreateEncryptor().TransformFinalBlock(d, 0, d.Length)));
        Try("rng", () => { var r = new byte[64]; new RNGCryptoServiceProvider().GetBytes(r); return r.Distinct().Count() > 20; }); Try("rsa", () => { using (var r = new RSACryptoServiceProvider(1024)) { r.PersistKeyInCsp = false; byte[] s = r.SignData(d, "SHA1"); return s.Length + "," + r.VerifyData(d, "SHA1", s) + "," + Encoding.UTF8.GetString(r.Decrypt(r.Encrypt(d, false), false)); } }); Try("aes_badpad", () => { var a = new RijndaelManaged { Key = new byte[16], IV = new byte[16] }; return a.CreateDecryptor().TransformFinalBlock(new byte[16], 0, 16).Length; });
    }

    static void Assemblies()
    {
        var a = Assembly.GetExecutingAssembly(); Line("name", a.GetName().Name + "," + a.GetName().Version + "," + a.EntryPoint.Name + "," + a.ImageRuntimeVersion + "," + ((AssemblyTitleAttribute)a.GetCustomAttributes(typeof(AssemblyTitleAttribute), false)[0]).Title + "," + a.ManifestModule.Name + "," + a.GlobalAssemblyCache); Line("location", Path.GetFileName(a.Location) + "," + a.CodeBase.StartsWith("file:///") + "," + (a == typeof(Program).Assembly) + "," + a.GetManifestResourceNames().Length); Line("corlib", typeof(object).Assembly.FullName + "," + typeof(object).Assembly.GlobalAssemblyCache + "," + typeof(Uri).Assembly.GetName().Name + "," + typeof(Enumerable).Assembly.GetName().Name); Line("references", string.Join(",", a.GetReferencedAssemblies().Select(x => x.Name + " " + x.Version).OrderBy(x => x, StringComparer.Ordinal))); Line("version", Environment.Version.Major + "," + a.GetType("Program+Foo").Name + "," + (a.GetType("Zz") == null)); var n = new AssemblyName("Ten, Version=1.0.0.0, Culture=neutral, PublicKeyToken=b77a5c561934e089"); Line("assembly_name", n.Name + "," + n.Version + "," + BitConverter.ToString(n.GetPublicKeyToken()) + "," + n.FullName); Try("load_missing", () => Assembly.Load("khong_co_dll")); Try("load_system", () => Assembly.Load("System, Version=4.0.0.0, Culture=neutral, PublicKeyToken=b77a5c561934e089").GetType("System.Uri").Name);
        Try("resolve", () => { ResolveEventHandler h = (s, e) => e.Name.StartsWith("gia_lap") ? typeof(Program).Assembly : null; AppDomain.CurrentDomain.AssemblyResolve += h; try { return Assembly.Load("gia_lap").GetName().Name; } finally { AppDomain.CurrentDomain.AssemblyResolve -= h; } }); Line("domain", AppDomain.CurrentDomain.FriendlyName + "," + AppDomain.CurrentDomain.IsDefaultAppDomain() + "," + (AppDomain.CurrentDomain.BaseDirectory.TrimEnd('\\') == Environment.CurrentDirectory) + "," + AppDomain.CurrentDomain.GetAssemblies().Any(x => x.GetName().Name == "mscorlib")); Try("load_bytes", () => Assembly.Load(File.ReadAllBytes(a.Location)).GetTypes().Length == a.GetTypes().Length); Line("stackframe", new StackTrace().GetFrame(0).GetMethod().Name + "," + new StackFrame(0, false).GetMethod().DeclaringType.Name);
    }

    static void Component()
    {
        var c = TypeDescriptor.GetConverter(typeof(int)); Line("int_converter", c.ConvertFromInvariantString("42") + "," + c.ConvertToInvariantString(7) + "," + c.CanConvertFrom(typeof(string)) + "," + c.GetType().Name); Line("converters", string.Join(",", new[] { typeof(DateTime), typeof(bool), typeof(DayOfWeek), typeof(Guid), typeof(TimeSpan), typeof(int?), typeof(Uri), typeof(string[]) }.Select(t => TypeDescriptor.GetConverter(t).GetType().Name))); Line("properties", string.Join(",", TypeDescriptor.GetProperties(new Foo(5)).Cast<PropertyDescriptor>().Select(p => p.Name + ":" + p.IsReadOnly + ":" + p.GetValue(new Foo(5))))); var e = new CancelEventArgs(true); Line("cancel", e.Cancel); var bl = new BindingList<int>(); int n = 0; bl.ListChanged += (s, a) => n += (int)a.ListChangedType; bl.Add(1); bl.Add(2); bl.RemoveAt(0); Line("bindinglist", n + "," + bl.Count); Line("win32", new Win32Exception(2).NativeErrorCode + "," + new Win32Exception(2).Message + "," + new Win32Exception(5).Message); Try("stopwatch", () => { var w = Stopwatch.StartNew(); System.Threading.Thread.Sleep(30); return w.ElapsedMilliseconds >= 25 && Stopwatch.IsHighResolution; });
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
