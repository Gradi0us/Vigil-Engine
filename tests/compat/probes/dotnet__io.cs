// Tệp, thư mục, đường dẫn, luồng dữ liệu của .NET.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.IO.IsolatedStorage;
using System.Linq;
using System.Text;

class Program
{
    static readonly string[] Sections = { "files", "directories", "paths", "streams", "binary", "text", "sharing", "compress", "errors", "watch" };
    static readonly Action[] Bodies = { Files, Dirs, Paths, Streams, Binary, Texts, Sharing, Compress, Errors, Watch };
    static string root;
    static string P(string n) { if (root == null) { root = Path.Combine(Environment.CurrentDirectory, "dotnet_io_tmp"); if (Directory.Exists(root)) Directory.Delete(root, true); Directory.CreateDirectory(root); } return Path.Combine(root, n); }
    static void Clean() { if (root != null) Directory.Delete(root, true); root = null; }
    static string Rel(string s) { return s.Replace(Environment.CurrentDirectory, "<đây>"); }
    static string Msg(Action a) { try { a(); return "không ném"; } catch (Exception e) { return e.GetType().Name + ": " + Rel(e.Message).Replace("\r\n", "/"); } }

    static void Files()
    {
        File.WriteAllText(P("a.txt"), "Việt\r\nhai\nba"); Line("lines", string.Join("|", File.ReadAllLines(P("a.txt"))) + "," + new FileInfo(P("a.txt")).Length + "," + File.ReadAllText(P("a.txt")).Length); File.WriteAllText(P("bom.txt"), "é", Encoding.UTF8); File.WriteAllText(P("u16.txt"), "é", Encoding.Unicode); Line("bom", BitConverter.ToString(File.ReadAllBytes(P("bom.txt"))) + "," + BitConverter.ToString(File.ReadAllBytes(P("u16.txt"))) + "," + File.ReadAllText(P("u16.txt"))); File.AppendAllText(P("a.txt"), "+"); File.AppendAllLines(P("l.txt"), new[] { "1", "2" }); Line("append", File.ReadAllText(P("a.txt")).EndsWith("ba+") + "," + new FileInfo(P("l.txt")).Length + "," + File.ReadLines(P("l.txt")).Count());
        File.Copy(P("a.txt"), P("b.txt")); Line("copy_exists", Msg(() => File.Copy(P("a.txt"), P("b.txt")))); File.Copy(P("a.txt"), P("b.txt"), true); File.Move(P("b.txt"), P("c.txt")); Line("move", File.Exists(P("b.txt")) + "," + File.Exists(P("c.txt")) + "," + File.Exists(P("C.TXT")) + "," + File.Exists(root) + "," + File.Exists("")); var t = new DateTime(2020, 5, 17, 12, 34, 56, DateTimeKind.Utc); File.SetLastWriteTimeUtc(P("c.txt"), t); File.SetCreationTimeUtc(P("c.txt"), t.AddDays(-1)); Line("times", File.GetLastWriteTimeUtc(P("c.txt")).ToString("o") + "," + File.GetCreationTimeUtc(P("c.txt")).ToString("s") + "," + File.GetLastWriteTimeUtc(P("none")).ToString("s"));
        File.SetAttributes(P("c.txt"), FileAttributes.ReadOnly | FileAttributes.Hidden); Line("attrs", File.GetAttributes(P("c.txt")) + "," + new FileInfo(P("c.txt")).IsReadOnly + "," + Msg(() => File.Delete(P("c.txt"))) + "," + Msg(() => File.WriteAllText(P("c.txt"), "x"))); File.SetAttributes(P("c.txt"), FileAttributes.Normal); File.Delete(P("c.txt")); File.Delete(P("khong_co")); Line("deleted", File.Exists(P("c.txt"))); var fi = new FileInfo(P("a.txt")); Line("info", fi.Name + "," + fi.Extension + "," + fi.Exists + "," + Rel(fi.DirectoryName) + "," + new FileInfo(P("zz")).Exists + "," + Msg(() => new FileInfo(P("zz")).Length.ToString())); File.WriteAllText(P("r1"), "một"); File.WriteAllText(P("r2"), "hai"); File.Replace(P("r1"), P("r2"), P("r3")); Line("replace", File.ReadAllText(P("r2")) + "," + File.ReadAllText(P("r3")) + "," + File.Exists(P("r1"))); string tmp = Path.GetTempFileName(); Line("temp", File.Exists(tmp) + "," + Path.GetExtension(tmp) + "," + new FileInfo(tmp).Length); File.Delete(tmp); Clean();
    }

    static void Dirs()
    {
        Directory.CreateDirectory(P(@"x\y\z")); foreach (string s in new[] { "b.txt", "A.txt", "c.TXT", "d.txt1", "e", @"x\f.txt", @"x\y\g.dat" }) File.WriteAllText(P(s), s); Func<IEnumerable<string>, string> J = e => string.Join("|", e.Select(s => s.Substring(root.Length + 1)).OrderBy(s => s, StringComparer.Ordinal)); Line("files", J(Directory.GetFiles(root))); Line("pattern", J(Directory.GetFiles(root, "*.txt")) + " " + J(Directory.GetFiles(root, "?.txt")) + " " + J(Directory.GetFiles(root, "*.")) + " " + J(Directory.GetFiles(root, "*.*"))); Line("recursive", J(Directory.GetFiles(root, "*", SearchOption.AllDirectories)) + " " + J(Directory.EnumerateDirectories(root, "*", SearchOption.AllDirectories))); Line("entries", J(Directory.GetFileSystemEntries(root))); Line("ntfs_order", string.Join("|", Directory.GetFiles(root).Select(Path.GetFileName)));
        Line("nonempty", Msg(() => Directory.Delete(P("x")))); Directory.Move(P("x"), P("w")); Line("move", Directory.Exists(P("x")) + "," + File.Exists(P(@"w\y\g.dat"))); var d = new DirectoryInfo(P("w")); Line("info", d.Name + "," + d.Parent.Name + "," + d.Attributes + "," + d.GetFiles().Length + "," + d.GetDirectories()[0].Name + "," + d.CreateSubdirectory("sub").Exists + "," + Rel(d.FullName) + "," + new DirectoryInfo(P("nope")).Exists); d.Delete(true); Line("deleted", Directory.Exists(P("w"))); Line("missing", Msg(() => Directory.GetFiles(P("nope")))); Line("missing_delete", Msg(() => Directory.Delete(P("nope")))); Line("dir_over_file", Msg(() => Directory.CreateDirectory(P("e")))); string old = Environment.CurrentDirectory; Directory.SetCurrentDirectory(root); Line("cwd", File.Exists("e") + "," + (Path.GetFullPath("e") == Path.Combine(root, "e")) + "," + Path.GetFileName(Directory.GetCurrentDirectory())); Directory.SetCurrentDirectory(old); Line("root", Directory.GetDirectoryRoot(@"C:\a\b") + "," + Directory.GetParent(@"C:\a\b") + "," + (Directory.GetParent(@"C:\") == null) + "," + Directory.Exists(@"C:\") + "," + Directory.GetLogicalDrives().Contains(@"C:\")); var dr = new DriveInfo("C"); Line("drive", dr.Name + "," + dr.DriveType + "," + dr.IsReady + "," + dr.DriveFormat + "," + (dr.TotalSize > 0)); Clean();
    }

    static void Paths()
    {
        foreach (string s in new[] { @"C:\a\b.c.txt", @"a/b\c", @"C:", @"C:\", @"\\srv\share\f", @"file.", @".git", "", @"C:a", @"\x", @"a\", @"C:\a\..\b" }) { string q = s; string k = q.Replace(@"\", "%").Replace("/", "!"); Line("p_" + k, Path.GetFileName(q) + "|" + Path.GetFileNameWithoutExtension(q) + "|" + Path.GetExtension(q) + "|" + (q == "" ? "-" : Path.GetDirectoryName(q) ?? "null") + "|" + (q == "" ? "-" : Path.GetPathRoot(q)) + "|" + Path.IsPathRooted(q) + "|" + Path.HasExtension(q)); }
        Try("combine", () => Path.Combine("a", "b") + "|" + Path.Combine(@"a\", "b") + "|" + Path.Combine("a", @"\b") + "|" + Path.Combine("a", @"C:\b") + "|" + Path.Combine("", "b") + "|" + Path.Combine("a", "b", "c", "d") + "|" + Path.Combine("C:", "x")); Try("combine_null", () => Path.Combine("a", null)); Try("combine_bad", () => Path.Combine("a", "b|c")); Try("change", () => Path.ChangeExtension("a.b.c", "d") + "|" + Path.ChangeExtension("a", ".x") + "|" + Path.ChangeExtension("a.b", null) + "|" + Path.ChangeExtension("a.b", "")); foreach (string s in new[] { @"C:\a\.\b\..\c", @"C:/x//y\\z", @"C:\a\b\..\..\..\..", @"C:\a. \b.", @"C:\a\...", @"\\s\h\a\..\..\..", @"C:\dir\", "C:\\a\\b c.txt " }) { string q = s; Try("full_" + q.Replace(@"\", "%").Replace("/", "!").Trim(), () => Path.GetFullPath(q)); } Try("full_empty", () => Path.GetFullPath("")); Try("full_star", () => Path.GetFullPath(@"C:\a*b")); Try("full_colon", () => Path.GetFullPath(@"C:\a:b:c")); Line("chars", Path.DirectorySeparatorChar + "," + Path.AltDirectorySeparatorChar + "," + Path.PathSeparator + "," + Path.VolumeSeparatorChar + "," + Path.GetInvalidPathChars().Length + "," + Path.GetInvalidFileNameChars().Length); Line("random", Path.GetRandomFileName().Length + "," + Path.GetTempPath().EndsWith(@"\")); Line("special", Environment.GetFolderPath(Environment.SpecialFolder.System).ToLowerInvariant() + "," + Environment.GetFolderPath(Environment.SpecialFolder.Windows).ToLowerInvariant() + "," + Environment.GetFolderPath(Environment.SpecialFolder.CommonApplicationData) + "," + Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData).EndsWith(@"AppData\Roaming") + "," + Environment.GetFolderPath(Environment.SpecialFolder.MyDocuments).EndsWith("Documents")); Try("long", () => { string l = new string('a', 300); File.Exists(l); return Path.GetFullPath(@"C:\" + l).Length; });
    }

    static void Streams()
    {
        using (var f = new FileStream(P("s"), FileMode.Create, FileAccess.ReadWrite, FileShare.None, 16)) { f.Write(Enumerable.Range(0, 100).Select(x => (byte)x).ToArray(), 0, 100); Line("pos", f.Position + "," + f.Length); f.Seek(-10, SeekOrigin.End); Line("seek", f.ReadByte() + "," + f.Position); f.Position = 200; f.WriteByte(7); Line("hole", f.Length); f.Position = 150; Line("zero", f.ReadByte()); f.SetLength(5); Line("setlength", f.Length + "," + f.Position + "," + f.ReadByte()); f.Seek(0, SeekOrigin.Begin); var b = new byte[10]; Line("short_read", f.Read(b, 2, 8) + "," + BitConverter.ToString(b)); Line("can", f.CanRead + "," + f.CanWrite + "," + f.CanSeek + "," + f.CanTimeout + "," + Rel(f.Name)); Try("seek_neg", () => f.Seek(-1, SeekOrigin.Begin)); }
        Line("modes", string.Join("; ", new[] { FileMode.CreateNew, FileMode.Create, FileMode.Open, FileMode.OpenOrCreate, FileMode.Truncate, FileMode.Append }.Select(m => m + "=" + Msg(() => { using (var f = new FileStream(P("s"), m, m == FileMode.Append ? FileAccess.Write : FileAccess.ReadWrite)) f.WriteByte(1); }) + "/" + new FileInfo(P("s")).Length))); Try("append_read", () => new FileStream(P("s"), FileMode.Append, FileAccess.Read)); using (var f = File.OpenRead(P("s"))) { Try("write_ro", () => { f.WriteByte(1); return 0; }); } Try("closed", () => { var f = File.OpenRead(P("s")); f.Close(); return f.Length; });
        var ms = new MemoryStream(); ms.Write(new byte[] { 1, 2, 3 }, 0, 3); ms.Position = 1; Line("memory", ms.ReadByte() + "," + ms.Length + "," + ms.Capacity + "," + ms.ToArray().Length + "," + ms.GetBuffer().Length); var fx = new MemoryStream(new byte[4]); Try("memory_fixed", () => { fx.Write(new byte[5], 0, 5); return 0; }); Try("memory_getbuffer", () => fx.GetBuffer().Length); var o = new MemoryStream(); ms.Position = 0; ms.CopyTo(o); Line("copyto", o.Length); using (var bs = new BufferedStream(new FileStream(P("bs"), FileMode.Create), 8)) { for (int i = 0; i < 20; i++) bs.WriteByte((byte)i); bs.Position = 3; Line("buffered", bs.ReadByte() + "," + bs.Length); } using (var f = new FileStream(P("as"), FileMode.Create, FileAccess.ReadWrite, FileShare.None, 4096, true)) { f.WriteAsync(new byte[10000], 0, 10000).Wait(); f.Position = 5; var b = new byte[20000]; Line("async", f.ReadAsync(b, 0, 20000).Result + "," + f.IsAsync); f.Position = 0; IAsyncResult r = f.BeginRead(b, 0, 10, null, "tt"); Line("beginread", f.EndRead(r) + "," + r.AsyncState); } Line("null", Stream.Null.Read(new byte[5], 0, 5) + "," + Stream.Null.Length); Clean();
    }

    static void Binary()
    {
        var m = new MemoryStream(); var w = new BinaryWriter(m); w.Write(1); w.Write((short)-2); w.Write(1.5); w.Write(2.5f); w.Write("Việt"); w.Write(true); w.Write('đ'); w.Write(1.1m); w.Write(ulong.MaxValue); w.Write(new byte[] { 9, 8 }); w.Write(new string('x', 200)); w.Flush(); Line("bytes", BitConverter.ToString(m.ToArray(), 0, 60)); m.Position = 0; var r = new BinaryReader(m); Line("read", r.ReadInt32() + "," + r.ReadInt16() + "," + r.ReadDouble().ToString(CultureInfo.InvariantCulture) + "," + r.ReadSingle().ToString(CultureInfo.InvariantCulture) + "," + r.ReadString() + "," + r.ReadBoolean() + "," + r.ReadChar() + "," + r.ReadDecimal().ToString(CultureInfo.InvariantCulture) + "," + r.ReadUInt64() + "," + r.ReadBytes(2).Length + "," + r.ReadString().Length + "," + r.PeekChar()); Try("eof", () => r.ReadInt32()); Line("readbytes_eof", r.ReadBytes(5).Length);
    }

    static void Texts()
    {
        using (var w = new StreamWriter(P("t"), false, new UTF8Encoding(false)) { NewLine = "\n" }) { w.WriteLine("a{0}", 1); w.Write('b'); w.Write(1.5m); w.WriteLine(); w.WriteLine(new[] { 'c', 'd' }); } Line("content", File.ReadAllText(P("t"))); using (var r = new StreamReader(P("t"))) Line("reader", r.Peek() + "," + r.ReadLine() + "," + (char)r.Read() + "," + r.ReadToEnd() + "," + r.EndOfStream + "," + (r.ReadLine() == null) + "," + r.CurrentEncoding.WebName); File.WriteAllBytes(P("be"), new byte[] { 0xFE, 0xFF, 0, 0x41 }); using (var r = new StreamReader(P("be"))) Line("detect", r.ReadToEnd() + "," + r.CurrentEncoding.WebName); var s = new StringReader("x\r\ny\rz\n\nw"); var l = new List<string>(); string q; while ((q = s.ReadLine()) != null) l.Add(q); Line("stringreader", string.Join("|", l)); var sw = new StringWriter(CultureInfo.InvariantCulture); sw.WriteLine("{0:N1}", 1234.56); sw.Write(true); Line("stringwriter", sw.ToString()); File.WriteAllText(P("big"), string.Concat(Enumerable.Range(0, 3000).Select(i => "dòng " + i + "\n"))); int n = 0, len = 0; using (var r = new StreamReader(P("big"), Encoding.UTF8, true, 128)) while ((q = r.ReadLine()) != null) { n++; len += q.Length; } Line("big", n + "," + len); File.WriteAllText(P("cp"), "Việt é", Encoding.GetEncoding(1252)); Line("codepage", BitConverter.ToString(File.ReadAllBytes(P("cp")))); using (var r = new StreamReader(P("t"))) Line("async", r.ReadLineAsync().Result + "," + r.ReadToEndAsync().Result.Length); var c = new StringWriter(); var old = Console.Out; Console.SetOut(c); Console.Write("x{0}", 5); Console.SetOut(old); Line("console_redirect", c.ToString() + "," + (Console.In.ReadLine() == null) + "," + Console.IsOutputRedirected + "," + Console.OutputEncoding.CodePage); Clean();
    }

    static void Sharing()
    {
        File.WriteAllText(P("s"), "abc"); using (var f = new FileStream(P("s"), FileMode.Open, FileAccess.Read, FileShare.Read)) { Line("read_share", Msg(() => File.ReadAllText(P("s")))); Line("write_denied", Msg(() => File.WriteAllText(P("s"), "x"))); Line("delete_denied", Msg(() => File.Delete(P("s")))); } using (var f = new FileStream(P("s"), FileMode.Open, FileAccess.ReadWrite, FileShare.None)) Line("none", Msg(() => File.OpenRead(P("s")).Close())); using (var f = new FileStream(P("s"), FileMode.Open, FileAccess.ReadWrite, FileShare.ReadWrite | FileShare.Delete)) { f.Lock(0, 2); using (var g = new FileStream(P("s"), FileMode.Open, FileAccess.ReadWrite, FileShare.ReadWrite | FileShare.Delete)) Line("lock", Msg(() => { if (g.Read(new byte[1], 0, 1) != 1) throw new Exception("?"); })); f.Unlock(0, 2); File.Delete(P("s")); Line("delete_pending", Msg(() => File.OpenRead(P("s")).Close()).Split(':')[0]); } Line("gone", File.Exists(P("s"))); using (new FileStream(P("doc"), FileMode.Create, FileAccess.Write, FileShare.None, 10, FileOptions.DeleteOnClose)) Line("doc_open", File.Exists(P("doc"))); Line("doc_closed", File.Exists(P("doc"))); Clean();
    }

    static void Compress()
    {
        byte[] d = Encoding.UTF8.GetBytes(string.Concat(Enumerable.Range(0, 500).Select(i => "khối " + i % 7 + ";"))); foreach (bool gz in new[] { false, true }) { var m = new MemoryStream(); using (Stream z = gz ? (Stream)new GZipStream(m, CompressionMode.Compress, true) : new DeflateStream(m, CompressionMode.Compress, true)) z.Write(d, 0, d.Length); bool small = m.Length < d.Length / 4; m.Position = 0; var o = new MemoryStream(); using (Stream z = gz ? (Stream)new GZipStream(m, CompressionMode.Decompress) : new DeflateStream(m, CompressionMode.Decompress)) z.CopyTo(o); Line(gz ? "gzip" : "deflate", small + "," + o.ToArray().SequenceEqual(d)); } byte[] raw = Convert.FromBase64String("S0xKTklNS8/IBAA="); Try("known", () => new StreamReader(new DeflateStream(new MemoryStream(raw), CompressionMode.Decompress)).ReadToEnd()); Try("bad_gzip", () => new GZipStream(new MemoryStream(new byte[20]), CompressionMode.Decompress).ReadByte()); Try("bad_deflate", () => new DeflateStream(new MemoryStream(new byte[] { 0xff, 0xff, 0xff }), CompressionMode.Decompress).ReadByte());
    }

    static void Errors()
    {
        P("x"); Line("file_missing", Msg(() => File.ReadAllText(P("none.txt")))); Line("dir_missing", Msg(() => File.ReadAllText(P(@"d\none.txt")))); Line("open_dir", Msg(() => File.OpenRead(root).Close())); Line("empty", Msg(() => File.ReadAllText(""))); Line("null", Msg(() => File.ReadAllText(null))); Line("bad_char", Msg(() => File.ReadAllText("a<b"))); Line("star", Msg(() => File.OpenRead("a*").Close())); Line("move_missing", Msg(() => File.Move(P("n1"), P("n2")))); Line("copy_missing", Msg(() => File.Copy(P("n1"), P("n2")))); File.WriteAllText(P("m1"), ""); File.WriteAllText(P("m2"), ""); Line("move_exists", Msg(() => File.Move(P("m1"), P("m2")))); Line("create_new", Msg(() => new FileStream(P("m1"), FileMode.CreateNew).Close())); Line("delete_dir", Msg(() => File.Delete(root))); Line("dir_to_missing", Msg(() => Directory.Move(P("q1"), P("q2")))); Line("attr_missing", Msg(() => File.GetAttributes(P("none")))); Line("cwd_missing", Msg(() => Directory.SetCurrentDirectory(P("none")))); Line("bad_mode", Msg(() => new FileStream(P("m1"), FileMode.Truncate, FileAccess.Read))); Line("negative_buf", Msg(() => new FileStream(P("m1"), FileMode.Open, FileAccess.Read, FileShare.Read, -1))); Line("hresult", new Func<string>(() => { try { File.OpenRead(P("none")); return ""; } catch (IOException e) { return System.Runtime.InteropServices.Marshal.GetHRForException(e).ToString("X8"); } })()); Clean();
    }

    static void Watch()
    {
        P("x"); var e = new System.Threading.ManualResetEvent(false); string got = null; using (var w = new FileSystemWatcher(root, "*.txt")) { w.Created += (s, a) => { if (got == null) got = a.ChangeType + " " + a.Name + " " + Rel(a.FullPath); e.Set(); }; w.EnableRaisingEvents = true; File.WriteAllText(P("bo.dat"), ""); File.WriteAllText(P("moi.txt"), "x"); Line("created", e.WaitOne(10000) + "," + got); } var r = new System.Threading.ManualResetEvent(false); using (var w = new FileSystemWatcher(root)) { w.Renamed += (s, a) => { got = a.OldName + ">" + a.Name; r.Set(); }; w.EnableRaisingEvents = true; File.Move(P("moi.txt"), P("cu.txt")); Line("renamed", r.WaitOne(10000) + "," + got); } Line("defaults", new FileSystemWatcher().NotifyFilter + "," + new FileSystemWatcher().Filter + "," + new FileSystemWatcher().InternalBufferSize); Try("bad_dir", () => new FileSystemWatcher(P("khong"))); Clean();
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
