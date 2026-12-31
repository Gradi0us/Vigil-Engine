// debug
// Lỗi không ai bắt: chữ in ra luồng lỗi và mã thoát như .NET Framework; vết ngăn xếp có tệp và dòng; ngoại lệ Windows từ mã gốc.
using System; using System.Collections.Generic; using System.Diagnostics; using System.IO; using System.Runtime.InteropServices; using System.Threading;
unsafe class P {
    [DllImport("kernel32")] static extern void RaiseException(uint c, uint f, uint n, IntPtr a);
    [DllImport("kernel32", EntryPoint = "RtlMoveMemory")] static extern void Move(IntPtr a, IntPtr b, IntPtr n);
    string s = null; static int zero;
    int Len() { return s.Length; }
    int Prop { get {
        return Len(); } }
    static int Deep(int n) { return Deep(n + 1) + 1; }
    static void Inner() {
        throw new ArgumentException("bad", "p"); }
    static void Outer() { try { Inner(); } catch (Exception e) {
        throw new ApplicationException("outer", e); } }
    static void Again() { try { Inner(); } catch {
        throw; } }
    static IEnumerable<int> Iter() { yield return 1;
        throw new Exception("iter"); }
    class Nest { public static int X = int.Parse("zz"); }
    class Odd : Exception { public override string ToString() { throw new Exception("tostring"); } }
    static void Try(string n, Action a) { try { a(); } catch (Exception e) { Console.WriteLine("== " + n); Console.WriteLine(Clean(e.ToString())); } }
    static string Clean(string t) { return System.Text.RegularExpressions.Regex.Replace(t, @" in \S*[\\/]", " in "); }
    static void Main(string[] a) {
        if (a.Length > 0) { Child(a[0]); return; }
        Try("nre", () => Console.WriteLine(new P().Prop)); Try("outer", Outer); Try("again", Again); Try("cctor", () => Console.WriteLine(Nest.X));
        Try("iter", () => { foreach (int i in Iter()) ; });
        var st = new StackTrace(true); Console.WriteLine(st.FrameCount + " " + st.GetFrame(0).GetMethod().Name + " " + st.GetFrame(0).GetFileLineNumber() + " " + new StackTrace(false).GetFrame(0).GetFileName() + "|" + new StackFrame(0, true).GetFileLineNumber());
        Console.WriteLine(Clean(Environment.StackTrace)); Console.WriteLine(new StackTrace(1).FrameCount);
        try { RaiseException(0xC0001234, 0, 0, IntPtr.Zero); } catch (SEHException e) { Console.WriteLine("SEH " + e.ErrorCode.ToString("x") + " " + e.Message); }
        try { RaiseException(0xC0000094, 0, 0, IntPtr.Zero); } catch (DivideByZeroException e) { Console.WriteLine(e.Message); }
        foreach (string k in "exc nre div odd event thread deep wild native seh fail".Split(' ')) {
            var p = Process.Start(new ProcessStartInfo(typeof(P).Assembly.Location, k) { UseShellExecute = false, RedirectStandardError = true, RedirectStandardOutput = true });
            string err = p.StandardError.ReadToEnd(), o = p.StandardOutput.ReadToEnd(); p.WaitForExit(); Console.WriteLine("== {0} {1:X8} [{2}] [{3}]", k, p.ExitCode, o.Trim(), Clean(err).Replace("\r\n", "\\r\\n\n").Replace("]\n", "]"));
        }
    }
    static void Child(string k) {
        switch (k) {
        case "exc": Outer(); break;
        case "nre": Console.WriteLine(new P().Prop); break;
        case "div": Console.WriteLine(1 / zero); break;
        case "odd": throw new Odd();
        case "event": AppDomain.CurrentDomain.UnhandledException += (s, e) => Console.WriteLine("event " + e.IsTerminating); throw new Exception("x");
        case "thread": var t = new Thread(Inner); t.Start(); t.Join(); break;
        case "deep": Deep(0); break;
        case "wild": try { *(int*)0x12345678 = 1; } catch (Exception) { Console.WriteLine("wrong"); } break;
        case "native": try { Move((IntPtr)0x12345678, (IntPtr)0x12345678, (IntPtr)8); } catch (Exception) { Console.WriteLine("wrong"); } break;
        case "seh": RaiseException(0xC0001234, 0, 0, IntPtr.Zero); break;
        case "fail": try { Environment.FailFast("stop"); } finally { Console.WriteLine("wrong"); } break;
        }
    }
}
