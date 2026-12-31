// AssemblyBuilder.Save: ghi tệp PE rồi nạp lại và chạy.
using System; using System.Collections.Generic; using System.Reflection; using System.Reflection.Emit; using System.IO;
class P { static void Main(){
 var ab=AppDomain.CurrentDomain.DefineDynamicAssembly(new AssemblyName("dynlib,Version=1.2.3.4"),AssemblyBuilderAccess.RunAndSave);
 var mb=ab.DefineDynamicModule("dynlib","dynlib.exe");
 var bx=mb.DefineType("N.Box`1",TypeAttributes.Public); var T=bx.DefineGenericParameters("T")[0];
 var v=bx.DefineField("v",T,FieldAttributes.Public); var bc=bx.DefineConstructor(MethodAttributes.Public,CallingConventions.Standard,new Type[]{T}); var il=bc.GetILGenerator();
 il.Emit(OpCodes.Ldarg_0); il.Emit(OpCodes.Call,typeof(object).GetConstructor(Type.EmptyTypes)); il.Emit(OpCodes.Ldarg_0); il.Emit(OpCodes.Ldarg_1); il.Emit(OpCodes.Stfld,v); il.Emit(OpCodes.Ret);
 var ts=bx.DefineMethod("ToString",MethodAttributes.Public|MethodAttributes.Virtual|MethodAttributes.HideBySig,typeof(string),Type.EmptyTypes); il=ts.GetILGenerator();
 il.Emit(OpCodes.Ldstr,"<{0}>"); il.Emit(OpCodes.Ldarg_0); il.Emit(OpCodes.Ldfld,v); il.Emit(OpCodes.Box,T); il.Emit(OpCodes.Call,typeof(string).GetMethod("Format",new[]{typeof(string),typeof(object)})); il.Emit(OpCodes.Ret);
 var en=mb.DefineEnum("N.Color",TypeAttributes.Public,typeof(int)); en.DefineLiteral("Red",1); en.DefineLiteral("Blue",2);
 var pr=mb.DefineType("N.Program",TypeAttributes.Public|TypeAttributes.Class); var ne=pr.DefineNestedType("In",TypeAttributes.NestedPublic);
 var prop=pr.DefineProperty("Name",PropertyAttributes.None,typeof(string),null); var gm=pr.DefineMethod("get_Name",MethodAttributes.Public|MethodAttributes.Static|MethodAttributes.SpecialName,typeof(string),Type.EmptyTypes); il=gm.GetILGenerator(); il.Emit(OpCodes.Ldstr,"tên đẹp"); il.Emit(OpCodes.Ret); prop.SetGetMethod(gm);
 var main=pr.DefineMethod("Main",MethodAttributes.Public|MethodAttributes.Static,typeof(int),new[]{typeof(string[])}); main.DefineParameter(1,ParameterAttributes.None,"args"); il=main.GetILGenerator();
 var l=il.DeclareLocal(typeof(List<string>)); var d=il.DeclareLocal(typeof(Dictionary<string,int[,]>)); var bi=bx.MakeGenericType(typeof(int));
 il.Emit(OpCodes.Newobj,typeof(List<string>).GetConstructor(Type.EmptyTypes)); il.Emit(OpCodes.Stloc,l);
 il.Emit(OpCodes.Ldloc,l); il.Emit(OpCodes.Ldc_I4,42); il.Emit(OpCodes.Newobj,TypeBuilder.GetConstructor(bi,bc)); il.Emit(OpCodes.Callvirt,typeof(object).GetMethod("ToString")); il.Emit(OpCodes.Callvirt,typeof(List<string>).GetMethod("Add"));
 il.Emit(OpCodes.Ldloc,l); il.Emit(OpCodes.Call,gm); il.Emit(OpCodes.Callvirt,typeof(List<string>).GetMethod("Add"));
 il.BeginExceptionBlock(); il.Emit(OpCodes.Ldstr,"boom"); il.Emit(OpCodes.Newobj,typeof(InvalidOperationException).GetConstructor(new[]{typeof(string)})); il.Emit(OpCodes.Throw);
 il.BeginCatchBlock(typeof(InvalidOperationException)); var x=il.DeclareLocal(typeof(Exception)); il.Emit(OpCodes.Stloc,x); il.Emit(OpCodes.Ldloc,l); il.Emit(OpCodes.Ldloc,x); il.Emit(OpCodes.Callvirt,typeof(Exception).GetMethod("get_Message")); il.Emit(OpCodes.Callvirt,typeof(List<string>).GetMethod("Add")); il.BeginFinallyBlock(); il.EmitWriteLine("finally"); il.EndExceptionBlock();
 il.Emit(OpCodes.Ldstr,"|"); il.Emit(OpCodes.Ldloc,l); il.Emit(OpCodes.Call,typeof(string).GetMethod("Join",new[]{typeof(string),typeof(IEnumerable<string>)})); il.Emit(OpCodes.Call,typeof(Console).GetMethod("WriteLine",new[]{typeof(string)}));
 il.Emit(OpCodes.Ldtoken,en); il.Emit(OpCodes.Call,typeof(Type).GetMethod("GetTypeFromHandle")); il.Emit(OpCodes.Call,typeof(Console).GetMethod("WriteLine",new[]{typeof(object)}));
 il.Emit(OpCodes.Ldc_I4_7); il.Emit(OpCodes.Ret);
 var data=mb.DefineInitializedData("blob",new byte[]{1,2,3,4,5},FieldAttributes.Public);
 pr.SetCustomAttribute(new CustomAttributeBuilder(typeof(ObsoleteAttribute).GetConstructor(new[]{typeof(string)}),new object[]{"cũ"}));
 ab.SetCustomAttribute(new CustomAttributeBuilder(typeof(AssemblyTitleAttribute).GetConstructor(new[]{typeof(string)}),new object[]{"Tiêu đề"}));
 bx.CreateType(); en.CreateType(); pr.CreateType(); ne.CreateType(); mb.CreateGlobalFunctions();
 var ms=new MemoryStream(new byte[]{9,8,7}); mb.DefineManifestResource("res.bin",ms,ResourceAttributes.Public);
 ab.SetEntryPoint(main); ab.Save("dynlib.exe"); Console.WriteLine(new FileInfo("dynlib.exe").Length>1000);
 var a=Assembly.LoadFile(Path.GetFullPath("dynlib.exe")); foreach(var t in a.GetTypes()) Console.WriteLine(t+" "+string.Join(",",(object[])t.GetFields())); Console.WriteLine(a.GetCustomAttribute<AssemblyTitleAttribute>().Title+" "+a.FullName); Console.WriteLine(a.GetManifestResourceStream("res.bin").Length); Console.WriteLine(a.EntryPoint.Invoke(null,new object[]{new string[0]}));
}}
