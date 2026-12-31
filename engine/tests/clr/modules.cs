// Assembly nhiều tệp: netmodule, tệp tài nguyên rời, và các lỗi khi thiếu tệp. Assembly dựng tại chỗ bằng AssemblyBuilder.Save.
using System; using System.IO; using System.Linq; using System.Reflection; using System.Reflection.Emit;
static class P {
    static void Try(string n, Func<object> f) { try { Console.WriteLine(n + " = " + (f() ?? "null")); } catch (Exception e) { var x = e as FileNotFoundException; Console.WriteLine(n + " ! " + e.GetType().Name + (x != null ? " " + Path.GetFileName(x.FileName) : "")); } }
    static void Build(string dir, string name, string mod) {
        var ab = AppDomain.CurrentDomain.DefineDynamicAssembly(new AssemblyName(name) { Version = new Version(1, 2, 3, 4) }, AssemblyBuilderAccess.RunAndSave, dir);
        var m1 = ab.DefineDynamicModule(name, name + ".dll"); var m2 = ab.DefineDynamicModule(mod, mod + ".netmodule");
        var b = m1.DefineType("N.Base", TypeAttributes.Public); b.DefineDefaultConstructor(MethodAttributes.Public); var f = b.DefineMethod("Name", MethodAttributes.Public | MethodAttributes.Virtual, typeof(string), Type.EmptyTypes); var il = f.GetILGenerator(); il.Emit(OpCodes.Ldstr, "base"); il.Emit(OpCodes.Ret); var bt = b.CreateType();
        var d = m2.DefineType("N.Derived", TypeAttributes.Public, bt); d.DefineDefaultConstructor(MethodAttributes.Public); var g = d.DefineMethod("Name", MethodAttributes.Public | MethodAttributes.Virtual, typeof(string), Type.EmptyTypes); il = g.GetILGenerator(); il.Emit(OpCodes.Ldarg_0); il.Emit(OpCodes.Call, bt.GetMethod("Name")); il.Emit(OpCodes.Ldstr, "+derived"); il.Emit(OpCodes.Call, typeof(string).GetMethod("Concat", new[] { typeof(string), typeof(string) })); il.Emit(OpCodes.Ret); d.CreateType();
        File.WriteAllText(Path.Combine(dir, "note.txt"), "hi"); ab.AddResourceFile("note", "note.txt"); ab.Save(name + ".dll");
    }
    static void Main() {
        string dir = Path.Combine(Path.GetTempPath(), "clr-modules-" + Guid.NewGuid().ToString("N")); Directory.CreateDirectory(dir);
        Build(dir, "multi1", "part1"); Build(dir, "multi2", "part2"); File.Delete(Path.Combine(dir, "part2.netmodule"));
        var a = Assembly.LoadFrom(Path.Combine(dir, "multi1.dll")); Console.WriteLine(string.Join(" ", a.GetTypes().Select(t => t.FullName).OrderBy(s => s, StringComparer.Ordinal)));
        Console.WriteLine(string.Join(" ", a.GetModules(true).Select(m => Path.GetFileName(m.FullyQualifiedName) + (m.IsResource() ? "*" : "")).OrderBy(s => s, StringComparer.Ordinal))); Console.WriteLine(a.GetModules().Length + " " + a.GetFiles().Length + " " + a.GetFiles(true).Length);
        var dt = a.GetType("N.Derived"); Console.WriteLine(dt.Assembly == a); Console.WriteLine(dt.Module.Name + " " + dt.BaseType.Module.Name + " " + dt.AssemblyQualifiedName); dynamic_(Activator.CreateInstance(dt));
        var ri = a.GetManifestResourceInfo("note"); Console.WriteLine(ri.FileName + " " + (int)ri.ResourceLocation); using (var r = new StreamReader(a.GetManifestResourceStream("note"))) Console.WriteLine(r.ReadToEnd());
        Try("thiếu tệp", () => Assembly.LoadFrom(Path.Combine(dir, "multi2.dll")).GetModules().Length); Try("netmodule", () => Assembly.LoadFrom(Path.Combine(dir, "part1.netmodule"))); Try("không có", () => Assembly.LoadFrom(Path.Combine(dir, "none.dll"))); Try("tên", () => Assembly.Load("Khong.Co"));
        Console.WriteLine(AppDomain.CurrentDomain.DefineDynamicAssembly(new AssemblyName("onlysave"), AssemblyBuilderAccess.Save, dir).GetName().Name + " " + AppDomain.CurrentDomain.GetAssemblies().Count(x => x.GetName().Name == "onlysave"));
    }
    static void dynamic_(object o) { Console.WriteLine(o.GetType().GetMethod("Name").Invoke(o, null)); }
}
