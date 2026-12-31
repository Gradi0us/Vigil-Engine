// SID có sẵn của Windows và thứ tự của modreq, modopt khi dựng phương thức bằng Reflection.Emit.
using System; using System.Linq; using System.Reflection; using System.Reflection.Emit; using System.Security.Principal;
class A { } class B { } class C { }
static class P {
    static void Main() {
        var d = new SecurityIdentifier("S-1-5-21-125-3215-342");
        for (int i = 0; i <= 60; i++) { if (i == 21) continue; try { var s = new SecurityIdentifier((WellKnownSidType)i, i >= 38 && i <= 50 ? d : null); Console.WriteLine(i + " " + s + " " + s.IsWellKnown((WellKnownSidType)i) + " " + s.IsWellKnown((WellKnownSidType)(i == 1 ? 2 : 1))); } catch (Exception e) { Console.WriteLine(i + " ! " + e.GetType().Name); } }
        Console.WriteLine(new SecurityIdentifier("S-1-5-22-125-3215-342-513").IsWellKnown(WellKnownSidType.AccountDomainUsersSid));
        foreach (var k in new[] { WellKnownSidType.WorldSid, WellKnownSidType.ProxySid, WellKnownSidType.TerminalServerSid, WellKnownSidType.BuiltinUsersSid, WellKnownSidType.ThisOrganizationSid, WellKnownSidType.BuiltinPerformanceLoggingUsersSid }) Console.WriteLine(new SecurityIdentifier(k, null).Translate(typeof(NTAccount)));
        var tb = AssemblyBuilder.DefineDynamicAssembly(new AssemblyName("m"), AssemblyBuilderAccess.Run).DefineDynamicModule("m").DefineType("T");
        var mb = tb.DefineMethod("M", MethodAttributes.Public, CallingConventions.HasThis, typeof(void), null, null, new[] { typeof(int), typeof(string) }, new[] { new[] { typeof(A), typeof(B), typeof(A) }, null }, new[] { new[] { typeof(C), typeof(B) }, new[] { typeof(C) } }); mb.GetILGenerator().Emit(OpCodes.Ret);
        foreach (var p in tb.CreateType().GetMethod("M").GetParameters()) Console.WriteLine(p.ParameterType + " " + string.Join(",", p.GetRequiredCustomModifiers().Select(t => t.Name)) + " | " + string.Join(",", p.GetOptionalCustomModifiers().Select(t => t.Name)));
    }
}
