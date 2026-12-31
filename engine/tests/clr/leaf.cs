// Các hàm lá của mscorlib được viết lại bằng C (clr_trans.c, quick_find) phải cho đúng kết quả của thân IL; và GC đi hết danh sách móc nối dài, cây sâu.
using System; using System.Collections.Generic; using System.Text;
class N { public N next; public int v; public object x; }
class P {
    static int Sign(int x) { return x < 0 ? -1 : x > 0 ? 1 : 0; }
    static unsafe void Main() {
        foreach (int v in new[] { 0, 1, 9, 10, 99, 100, 12345, int.MaxValue, int.MinValue, -1, -10, 1000000000 }) Console.Write(v + " " + v.ToString("D1") + " " + v.ToString("D5") + " " + v.ToString("D25") + " " + ((uint)v) + " " + string.Format("[{0,12}|{0,-12:D3}]", v) + "; ");
        Console.WriteLine();
        var sb = new StringBuilder(); for (int n = 0; n < 40; n++) { string s = new string('a', n) + "é" + new string('b', n); sb.Append(s.IndexOf('é')).Append(' ').Append(s.IndexOf('z')).Append(' ').Append(s.IndexOf('b')).Append(' ').Append(s.IndexOf('b', n / 2)).Append(' ').Append(s.LastIndexOf('a')).Append(';'); } Console.WriteLine(sb);
        sb.Clear(); var r = new Random(5);
        for (int i = 0; i < 300; i++) {
            var c = new char[r.Next(20)]; for (int k = 0; k < c.Length; k++) c[k] = (char)(r.Next(3) == 0 ? r.Next(65536) : 'a' + r.Next(2)); var d = (char[])c.Clone(); if (d.Length > 0 && r.Next(2) == 0) d[r.Next(d.Length)] ^= (char)(1 << r.Next(16));
            string a = new string(c), b = new string(d) + (r.Next(4) == 0 ? "x" : "");
            sb.Append(a == b ? '=' : '!').Append(a.Equals(b) ? '=' : '!').Append(Sign(string.CompareOrdinal(a, b)) + 1).Append((a == b) == (a.GetHashCode() == b.GetHashCode()) ? '.' : '?');
        }
        Console.WriteLine(sb);
        for (int len = 0; len < 70; len += 3) for (int off = 0; off < 5; off++) { // chép chồng nhau hai chiều
            var x = new byte[100]; for (int i = 0; i < 100; i++) x[i] = (byte)i; var y = (byte[])x.Clone(); Buffer.BlockCopy(x, off, x, 3, len); Buffer.BlockCopy(y, 3, y, off, len); int h = 0; foreach (byte q in x) h = h * 31 + q; foreach (byte q in y) h = h * 31 + q; sb.Clear(); Console.Write(h.ToString("x") + " ");
            fixed (byte* p = x, w = y) Buffer.MemoryCopy(p, w, 100, len); h = 0; foreach (byte q in y) h = h * 31 + q; Console.Write(h.ToString("x") + " ");
        }
        Console.WriteLine();
        var t = new Dictionary<string, int>(); for (int i = 0; i < 5000; i++) t["khoá" + i] = i; long sum = 0; for (int i = 0; i < 6000; i++) { int v; if (t.TryGetValue("khoá" + i, out v)) sum += v; } Console.WriteLine(sum);
        Console.WriteLine("a\0b".GetHashCode() == "a\0c".GetHashCode()); Console.WriteLine("abcabcabd".Replace("abd", "x\0y").Length + "|".PadLeft(5) + "x".PadRight(3, '-') + "chuỗi dài hơn một chút".Substring(6, 8).Insert(2, "##").Remove(1, 2));
        N head = null; for (int i = 0; i < 300000; i++) head = new N { next = head, v = i, x = (i & 7) == 0 ? (object)i : null }; GC.Collect(); GC.Collect(); for (int i = 0; i < 200000; i++) new N();
        long all = 0; int cnt = 0; for (var n = head; n != null; n = n.next) { all += n.v; if (n.x != null) all += (int)n.x; cnt++; } Console.WriteLine(cnt + " " + all);
        var arr = new object[5000]; for (int i = 0; i < arr.Length; i++) { N q = null; for (int k = 0; k < i % 40; k++) q = new N { next = q, v = k }; arr[i] = q; } GC.Collect(); for (int i = 0; i < 300000; i++) new N { v = -1 }; int bad = 0; for (int i = 0; i < arr.Length; i++) { int k = i % 40; for (var q = (N)arr[i]; q != null; q = q.next) if (q.v != --k) bad++; if (k != 0) bad++; } Console.WriteLine("sai " + bad);
    }
}
