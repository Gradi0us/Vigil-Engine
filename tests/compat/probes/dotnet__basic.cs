// Chương trình .NET Framework tối thiểu: game XNA, MonoGame và nhiều trình khởi chạy viết bằng .NET.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading;

class Program
{
    static readonly string[] Sections = { "basic", "io", "threads" };

    static void Line(string name, object value) { Console.WriteLine(name + " = " + value); }

    static void Basic()
    {
        Line("int_add", unchecked(int.MaxValue + Sections.Length));
        Line("string_format", string.Format("{0:D4}|{1:X}|{2}", 42, 255, true));
        Line("linq_sum", Enumerable.Range(1, 100).Where(x => x % 3 == 0).Sum());
        var d = new Dictionary<string, int>();
        d["a"] = 1; d["b"] = 2;
        Line("dictionary", string.Join(",", d.Keys.ToArray()));
        Line("sb", new StringBuilder("abc").Append(123).Insert(0, 'x').ToString());
        Line("math", Math.Round(Math.Sqrt(2) * 1000000));
        try { object o = null; o.ToString(); Line("nre", "none"); }
        catch (NullReferenceException) { Line("nre", "caught"); }
        Line("utf8", BitConverter.ToString(Encoding.UTF8.GetBytes("Việt")));
        Line("is64", IntPtr.Size);
    }

    static void Io()
    {
        string p = Path.Combine(Environment.CurrentDirectory, "dotnet_probe.tmp");
        File.WriteAllText(p, "hello\r\nworld");
        Line("lines", File.ReadAllLines(p).Length);
        using (var f = new FileStream(p, FileMode.Open)) Line("length", f.Length);
        File.Delete(p);
        Line("exists", File.Exists(p));
        Line("ext", Path.GetExtension("game.pak"));
    }

    static void Threads()
    {
        int total = 0;
        var t = new Thread[4];
        for (int i = 0; i < t.Length; i++) { t[i] = new Thread(() => { for (int k = 0; k < 1000; k++) Interlocked.Increment(ref total); }); t[i].Start(); }
        foreach (var x in t) x.Join();
        Line("interlocked", total);
        var done = new ManualResetEvent(false);
        ThreadPool.QueueUserWorkItem(_ => done.Set());
        Line("pool", done.WaitOne(5000));
    }

    static int Main(string[] args)
    {
        Console.OutputEncoding = new UTF8Encoding(false);
        if (args.Length > 0 && args[0] == "--list") { foreach (var s in Sections) Console.WriteLine(s); return 0; }
        foreach (var s in Sections)
        {
            if (args.Length > 0 && args[0] != s) continue;
            Console.WriteLine("#begin " + s);
            if (s == "basic") Basic(); else if (s == "io") Io(); else Threads();
            Console.WriteLine("#end " + s);
        }
        return 0;
    }
}
