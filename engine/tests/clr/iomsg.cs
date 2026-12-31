// Câu báo lỗi tệp theo .NET Framework (Mono viết khác), và Interrupt/Abort ngay sau Start không bị mất.
using System; using System.ComponentModel; using System.Globalization; using System.IO; using System.Threading;
class P {
    static void M(string n, Action a) { try { a(); Console.WriteLine(n + ": khong nem"); } catch (Exception e) { Console.WriteLine(n + ": " + e.GetType().Name + ": " + e.Message.Replace(Environment.CurrentDirectory, "<d>").Replace("\r\n", "/")); } }
    static void Main() {
        string d = Path.Combine(Environment.CurrentDirectory, "iomsg_tmp"); if (Directory.Exists(d)) Directory.Delete(d, true); Directory.CreateDirectory(d); string f = Path.Combine(d, "a");
        File.WriteAllText(f, "x");
        M("thieu", () => File.OpenRead(f + "z").Close()); M("thieu thu muc", () => File.OpenRead(Path.Combine(d, "q", "z")).Close()); M("co roi", () => new FileStream(f, FileMode.CreateNew).Close());
        M("rong", () => new FileStream("", FileMode.Open).Close());
        using (new FileStream(f, FileMode.Open, FileAccess.Read, FileShare.None)) M("dang dung", () => File.OpenRead(f).Close());
        File.SetAttributes(f, FileAttributes.ReadOnly); M("chi doc", () => File.OpenWrite(f).Close()); File.SetAttributes(f, FileAttributes.Normal);
        Directory.Delete(d, true);
        Console.WriteLine(new Win32Exception(2).Message + "|" + new Win32Exception(5).Message + "|" + new Win32Exception(0x12345).Message);
        Console.WriteLine(new CultureInfo("en-US").EnglishName + "|" + new CultureInfo("en").EnglishName + "|" + new CultureInfo("de-DE").EnglishName);
        int n = 0, m = 0;
        for (int i = 0; i < 100; i++) { var t = new Thread(() => { try { Thread.Sleep(Timeout.Infinite); } catch (ThreadInterruptedException) { n++; } }); t.Start(); t.Interrupt(); t.Join(); }
        for (int i = 0; i < 100; i++) { var l = new object(); var t = new Thread(() => { try { lock (l) Monitor.Wait(l); } catch (ThreadInterruptedException) { n++; } }); t.Start(); if (i % 2 == 0) Thread.Yield(); t.Interrupt(); t.Join(); }
        for (int i = 0; i < 50; i++) { var t = new Thread(() => { try { while (true) Thread.Sleep(1); } finally { m++; } }); t.Start(); if (i % 2 == 0) Thread.Sleep(1); t.Abort(); if (!t.Join(20000)) { Console.WriteLine("treo"); return; } }
        Console.WriteLine(n + " " + (m > 0));
    }
}
