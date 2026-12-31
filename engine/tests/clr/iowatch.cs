// FileSystemWatcher theo ReadDirectoryChangesW, lỗi nén, HRESULT của lỗi Win32, GCHandle ghim và câu lỗi của Directory.
using System; using System.Collections.Generic; using System.IO; using System.IO.Compression; using System.Runtime.InteropServices; using System.Threading;
class P {
    [DllImport("kernel32", SetLastError = true)] static extern bool CloseHandle(IntPtr h); [DllImport("ole32.dll", PreserveSig = false, CharSet = CharSet.Unicode)] static extern Guid CLSIDFromString(string s);
    struct Ref { public int A; public string B; } struct Val { public int A; public double B; }
    static void M(string n, Action a) { try { a(); Console.WriteLine(n + ": khong nem"); } catch (Exception e) { Console.WriteLine(n + ": " + e.GetType().Name + ": " + e.Message.Replace(Environment.CurrentDirectory, "<d>").Replace("\r\n", "/") + " " + Marshal.GetHRForException(e).ToString("X8")); } }
    static void Main() {
        string d = Path.Combine(Environment.CurrentDirectory, "iowatch_tmp"); if (Directory.Exists(d)) Directory.Delete(d, true); Directory.CreateDirectory(d); Directory.CreateDirectory(Path.Combine(d, "muc"));
        var log = new List<string>(); var done = new ManualResetEvent(false);
        using (var w = new FileSystemWatcher(d, "*.txt")) {
            w.IncludeSubdirectories = true; w.NotifyFilter = NotifyFilters.FileName;
            w.Created += (s, e) => { lock (log) log.Add(e.ChangeType + " " + e.Name + " " + e.FullPath.Replace(d, "<w>")); }; w.Deleted += (s, e) => { lock (log) log.Add(e.ChangeType + " " + e.Name); if (e.Name == "het.txt") done.Set(); }; w.Renamed += (s, e) => { lock (log) log.Add(e.ChangeType + " " + e.OldName + ">" + e.Name + " " + e.OldFullPath.Replace(d, "<w>")); };
            w.EnableRaisingEvents = true;
            File.WriteAllText(Path.Combine(d, "a.txt"), "x"); File.WriteAllText(Path.Combine(d, "b.dat"), "x"); File.WriteAllText(Path.Combine(d, @"muc\c.txt"), "x"); File.Move(Path.Combine(d, "a.txt"), Path.Combine(d, "het.txt")); File.Delete(Path.Combine(d, "het.txt"));
            Console.WriteLine(done.WaitOne(10000)); w.EnableRaisingEvents = false; File.WriteAllText(Path.Combine(d, "tat.txt"), "");
            var t = new Thread(() => { Thread.Sleep(200); File.WriteAllText(Path.Combine(d, "cho.txt"), ""); }); t.Start(); var r = w.WaitForChanged(WatcherChangeTypes.Created, 10000); t.Join(); Console.WriteLine(r.TimedOut + " " + r.ChangeType + " " + r.Name);
        }
        lock (log) foreach (string s in log) if (!s.Contains("cho.txt")) Console.WriteLine(s);
        M("khong rong", () => Directory.Delete(d)); M("cwd", () => Directory.SetCurrentDirectory(Path.Combine(d, "q"))); M("mode", () => new FileStream(Path.Combine(d, "x"), FileMode.Truncate, FileAccess.Read)); M("thu muc trung", () => Directory.CreateDirectory(Path.Combine(d, "b.dat"))); M("chuyen trung", () => File.Move(Path.Combine(d, "tat.txt"), Path.Combine(d, "b.dat")));
        Directory.Delete(d, true);
        try { new GZipStream(new MemoryStream(new byte[20]), CompressionMode.Decompress).ReadByte(); } catch (Exception e) { Console.WriteLine(e.GetType().Name); } try { new DeflateStream(new MemoryStream(new byte[] { 0xff, 0xff }), CompressionMode.Decompress).ReadByte(); } catch (Exception e) { Console.WriteLine(e.GetType().Name); }
        CloseHandle((IntPtr)0x7ffffff0); new EventWaitHandle(false, EventResetMode.AutoReset).Close(); Environment.GetEnvironmentVariable("khong_co"); Console.Write(CLSIDFromString("{00112233-4455-6677-8899-AABBCCDDEEFF}") + " " + Marshal.GetLastWin32Error() + " "); M("chep", () => File.Copy("khong_co_n1", "n2")); Console.WriteLine(Marshal.GetHRForLastWin32Error().ToString("X8"));
        foreach (uint hr in new[] { 0x80070005, 0x80070057, 0x80004005, 0x80070002, 0x80131509, 0x88880001 }) { var e = Marshal.GetExceptionForHR(unchecked((int)hr)); Console.WriteLine(e.GetType().Name + ": " + (hr == 0x80131509 ? "" : e.Message) + " " + Marshal.GetHRForException(e).ToString("X8")); } Console.WriteLine(Marshal.GetExceptionForHR(1) == null);
        foreach (object o in new object[] { new object[1], new string[1], new Ref[1], "abc", new int[2], new Val[2], new char[1], null, 5 }) try { GCHandle.Alloc(o, GCHandleType.Pinned).Free(); Console.Write("ghim "); } catch (ArgumentException) { Console.Write("loi "); } Console.WriteLine();
    }
}
