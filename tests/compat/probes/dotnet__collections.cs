// Tập hợp, mảng và LINQ của .NET.
using System;
using System.Collections;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Collections.Specialized;
using System.Globalization;
using System.Linq;
using System.Text;

class Program
{
    static readonly string[] Sections = { "list", "dictionary", "sets", "legacy", "arrays", "linq", "comparers" };
    static readonly Action[] Bodies = { Lists, Dictionaries, Sets, Legacy, Arrays, Linq, Comparers };

    static string J<T>(IEnumerable<T> e) { return string.Join(",", e); }
    static string J2(IEnumerable e) { return string.Join(",", e.Cast<object>()); }

    static void Lists()
    {
        var l = new List<int> { 5, 3, 9, 1 };
        l.Add(7); l.Insert(1, 8); l.Remove(9); l.RemoveAt(0); l.AddRange(new[] { 3, 3, 2 });
        Line("ops", J(l) + "|" + l.Count + "|" + l.IndexOf(3) + "|" + l.LastIndexOf(3) + "|" + l.Contains(99));
        l.Sort(); Line("sort", J(l) + "|" + l.BinarySearch(7) + "|" + l.BinarySearch(4) + "|" + ~l.BinarySearch(100));
        l.Sort((a, b) => b.CompareTo(a)); Line("sort_cmp", J(l));
        l.Reverse(1, 3); Line("reverse", J(l) + "|" + J(l.GetRange(2, 2)));
        Line("find", l.Find(x => x < 3) + "," + l.FindIndex(x => x == 3) + "," + J(l.FindAll(x => x % 2 == 1)) + "," + l.Exists(x => x > 50) + "," + l.TrueForAll(x => x > 0) + "," + l.RemoveAll(x => x == 3) + "," + J(l.ConvertAll(x => x * 2)));
        Line("capacity", new List<int>().Capacity + "," + new List<int> { 1 }.Capacity + "," + new List<int>(10).Capacity + "," + new List<int>(Enumerable.Range(0, 5)).Capacity);
        Try("index_bad", () => l[100]);
        Try("modify_enum", () => { foreach (int x in l) l.Add(x); return "không ném"; });
        Try("readonly", () => { ((IList<int>)l.AsReadOnly()).Add(1); return "không ném"; });
        var k = new LinkedList<string>(new[] { "b", "c" }); k.AddFirst("a"); k.AddAfter(k.Find("b"), "b2"); k.RemoveLast();
        Line("linked", J(k) + "|" + k.First.Next.Value + "|" + (k.Last.Next == null));
        var q = new Queue<int>(); for (int i = 0; i < 10; i++) { q.Enqueue(i); if (i % 3 == 0) q.Dequeue(); } Line("queue", J(q) + "|" + q.Peek());
        var s = new Stack<int>(new[] { 1, 2, 3 }); s.Push(4); Line("stack", J(s) + "|" + s.Pop() + "|" + s.Peek());
        Try("queue_empty", () => new Queue<int>().Dequeue());
        Try("stack_empty", () => new Stack<int>().Pop());
        var oc = new ObservableCollection<int>(); var log = new StringBuilder(); oc.CollectionChanged += (o, e) => log.Append(e.Action + "@" + e.NewStartingIndex + "/" + e.OldStartingIndex + " ");
        oc.Add(1); oc.Add(2); oc[0] = 5; oc.Move(0, 1); oc.RemoveAt(0); oc.Clear(); Line("observable", log);
    }

    static void Dictionaries()
    {
        var d = new Dictionary<string, int> { { "one", 1 }, { "two", 2 }, { "three", 3 }, { "four", 4 } };
        Line("order", J(d.Keys) + "|" + J(d.Values));
        d.Remove("two"); d["five"] = 5; d["one"] = 11; Line("reuse_slot", string.Join(",", d)); // .NET Framework dùng lại chỗ trống
        int v; Line("tryget", d.TryGetValue("three", out v) + "," + v + "," + d.TryGetValue("zz", out v) + "," + v + "," + d.ContainsValue(5));
        Try("missing", () => d["none"]);
        Try("dup", () => { d.Add("one", 1); return "không ném"; });
        Try("null_key", () => d[null]);
        Try("missing_msg", () => { try { return d["none"]; } catch (KeyNotFoundException e) { return e.Message; } });
        var ci = new Dictionary<string, int>(StringComparer.OrdinalIgnoreCase); ci["Key"] = 1; ci["KEY"]++; Line("ignorecase", ci.Count + "," + ci["key"] + "," + J(ci.Keys));
        var big = new Dictionary<int, int>(); for (int i = 0; i < 10000; i++) big[i * 7919] = i; int sum = 0; foreach (var p in big) sum += p.Value; for (int i = 0; i < 10000; i += 2) big.Remove(i * 7919);
        Line("big", sum + "," + big.Count + "," + big.ContainsKey(7919) + "," + big.ContainsKey(0) + "," + big[7919 * 9999]);
        var sd = new SortedDictionary<string, int>(StringComparer.Ordinal) { { "b", 2 }, { "a", 1 }, { "C", 3 } }; Line("sorteddict", string.Join(",", sd));
        var sl = new SortedList<int, string> { { 3, "c" }, { 1, "a" }, { 2, "b" } }; Line("sortedlist", string.Join(",", sl) + "|" + sl.IndexOfKey(2) + "|" + sl.Values[2]);
        var st = new Dictionary<DayOfWeek, int>(); st[DayOfWeek.Friday] = 5; Line("enum_key", st[DayOfWeek.Friday] + "," + st.ContainsKey(DayOfWeek.Monday));
        var ck = new Dictionary<Key, string>(); ck[new Key(1, 2)] = "x"; ck[new Key(1, 2)] = "y"; Line("custom_key", ck.Count + "," + ck[new Key(1, 2)]);
        var tk = new Dictionary<Tuple<int, string>, int>(); tk[Tuple.Create(1, "a")] = 1; Line("tuple_key", tk.ContainsKey(Tuple.Create(1, "a")) + "," + Tuple.Create(1, "a", 2.5));
        Try("modify_enum", () => { foreach (var p in d) d["new" + p.Key] = 1; return "không ném"; });
    }

    struct Key { public int A, B; public Key(int a, int b) { A = a; B = b; } }

    static void Sets()
    {
        var a = new HashSet<int> { 1, 2, 3, 4 }; var b = new[] { 3, 4, 5 };
        Line("add", a.Add(4) + "," + a.Add(6) + "," + a.Remove(1) + "," + J(a));
        Line("test", a.Overlaps(b) + "," + a.IsSubsetOf(b) + "," + new HashSet<int>(b).IsSupersetOf(new[] { 5 }) + "," + a.SetEquals(new[] { 6, 4, 3, 2, 2 }));
        a.UnionWith(b); Line("union", J(a.OrderBy(x => x))); a.IntersectWith(b); Line("intersect", J(a.OrderBy(x => x))); a.SymmetricExceptWith(new[] { 5, 9 }); Line("symmetric", J(a.OrderBy(x => x))); a.ExceptWith(new[] { 9 }); Line("except", J(a.OrderBy(x => x)));
        var s = new SortedSet<int> { 5, 1, 9, 3, 7 }; Line("sorted", J(s) + "|" + s.Min + "|" + s.Max + "|" + J(s.GetViewBetween(2, 7)) + "|" + J(s.Reverse()));
        var r = new SortedSet<int>(); for (int i = 0; i < 1000; i++) r.Add(i * 37 % 1009); r.RemoveWhere(x => x % 2 == 0); Line("sorted_big", r.Count + "," + r.Min + "," + r.Max + "," + r.Skip(100).First());
    }

    static void Legacy()
    {
        var l = new ArrayList { 1, "a", null, 2.5 }; l.Insert(0, 'c'); Line("arraylist", J2(l) + "|" + l.Count + "|" + l.IndexOf("a") + "|" + l.Contains(null));
        var h = new Hashtable(); for (int i = 0; i < 5; i++) h[i] = i * i; Line("hashtable", h.Count + "," + h[3] + "," + (h[9] == null) + "," + J(h.Keys.Cast<int>().OrderBy(x => x)));
        Line("hashtable_order", J2(h.Keys));
        var b = new BitArray(new[] { true, false, true, true }); Line("bitarray", J2(b) + "|" + J2(b.Not()) + "|" + new BitArray(new byte[] { 5, 1 }).Length + "|" + J2(new BitArray(new byte[] { 5 }).And(new BitArray(8, true))));
        var s = new SortedList(); s["b"] = 2; s["a"] = 1; Line("sortedlist", s.GetKey(0) + "," + s.GetByIndex(1));
        var q = new Queue(); q.Enqueue(1); q.Enqueue("x"); Line("queue", q.Dequeue() + "," + q.Count);
        var st = new Stack(); st.Push(1); st.Push("x"); Line("stack", st.Pop() + "," + st.Count);
        var n = new NameValueCollection(); n.Add("k", "1"); n.Add("K", "2"); n.Add("z", null); Line("namevalue", n["k"] + "|" + n.Count + "|" + string.Join(";", n.AllKeys) + "|" + n.GetValues("k").Length);
        var o = new OrderedDictionary(); o["z"] = 1; o["a"] = 2; o.Insert(1, "m", 3); Line("ordered", J2(o.Keys) + "|" + o[1]);
        var v = new BitVector32(0); v[BitVector32.CreateMask()] = true; var sec = BitVector32.CreateSection(15); v[sec] = 9; Line("bitvector", v.Data + "," + v);
        var hy = new HybridDictionary(); for (int i = 0; i < 20; i++) hy[i] = i; Line("hybrid", hy.Count + "," + hy[15]);
        Try("arraylist_cast", () => (int)(object)l[2]);
    }

    static void Arrays()
    {
        int[] a = { 5, 2, 8, 1, 9, 3 };
        Array.Sort(a); Line("sort", J(a) + "|" + Array.BinarySearch(a, 8) + "|" + Array.BinarySearch(a, 4)); Array.Reverse(a); Line("reverse", J(a));
        string[] k = { "c", "a", "b" }; int[] v = { 3, 1, 2 }; Array.Sort(k, v); Line("sort_keys", J(k) + "|" + J(v));
        var r = new Random(12345); var big = new int[5000]; for (int i = 0; i < big.Length; i++) big[i] = r.Next(1000); long before = big.Sum(x => (long)x); Array.Sort(big); bool ok = true; for (int i = 1; i < big.Length; i++) ok &= big[i - 1] <= big[i];
        Line("random_sort", before + "," + ok + "," + big[0] + "," + big[2500] + "," + big[4999]);
        Line("random", new Random(1).Next() + "," + new Random(42).Next(100) + "," + new Random(7).Next(-5, 5) + "," + new Random(3).NextDouble().ToString("R", CultureInfo.InvariantCulture));
        var rb = new byte[6]; new Random(9).NextBytes(rb); Line("random_bytes", BitConverter.ToString(rb));
        int[,] m = { { 1, 2, 3 }, { 4, 5, 6 } }; Line("multi", m.Rank + "," + m.Length + "," + m.GetLength(1) + "," + m[1, 2] + "," + J2(m) + "," + m.GetUpperBound(0));
        int[][] j = { new[] { 1 }, new[] { 2, 3 } }; Line("jagged", j[1][1] + "," + j.Length + "," + j.GetType());
        var c = Array.CreateInstance(typeof(int), new[] { 3 }, new[] { 5 }); c.SetValue(7, 6); Line("lower_bound", c.GetLowerBound(0) + "," + c.GetUpperBound(0) + "," + c.GetValue(6) + "," + c.GetType());
        Try("multi_bad", () => m[2, 0]);
        Try("bounds", () => a[a.Length]);
        Try("negative", () => { int n = -1; return new int[n]; });
        Try("covariance", () => { object[] o = new string[1]; o[0] = 5; return "không ném"; });
        Array.Resize(ref a, 8); Line("resize", J(a)); Array.Clear(a, 0, 2); Line("clear", J(a)); Array.Copy(a, 0, a, 1, 5); Line("copy_overlap", J(a));
        Line("clone", J((int[])a.Clone()) + "|" + ReferenceEquals(a.Clone(), a)); var bb = new byte[8]; Buffer.BlockCopy(new[] { 1, 0x01020304 }, 0, bb, 0, 8); Line("blockcopy", BitConverter.ToString(bb) + "," + Buffer.ByteLength(new int[3]));
        Line("find", Array.Find(a, x => x > 4) + "," + Array.IndexOf(a, 3) + "," + Array.IndexOf(a, 77) + "," + Array.Exists(a, x => x == 0) + "," + J(Array.ConvertAll(a, x => x.ToString("X"))));
        Line("ilist", ((IList<int>)a).IsReadOnly + "," + ((IList)a).IsFixedSize + "," + (a is IEnumerable<int>) + "," + ((object)a is uint[]) + "," + (new string[0] is object[]));
        var seg = new ArraySegment<int>(a, 2, 3); Line("segment", seg.Offset + "," + seg.Count + "," + J(seg));
        Line("structural", ((IStructuralEquatable)new[] { 1, 2 }).Equals(new[] { 1, 2 }, EqualityComparer<object>.Default) + "," + new[] { 1, 2 }.Equals(new[] { 1, 2 }));
        long total = 0; var cube = new int[4, 5, 6]; for (int x = 0; x < 4; x++) for (int y = 0; y < 5; y++) for (int z = 0; z < 6; z++) cube[x, y, z] = x * 100 + y * 10 + z; foreach (int x in cube) total += x; Line("cube", total + "," + cube[3, 4, 5]);
    }

    class P { public string N; public int A; public P(string n, int a) { N = n; A = a; } }

    static void Linq()
    {
        var p = new[] { new P("An", 30), new P("Bi", 25), new P("Cu", 30), new P("Du", 20) };
        Line("order", J(p.OrderByDescending(x => x.A).ThenBy(x => x.N).Select(x => x.N)) + "|" + J(p.OrderBy(x => x.A).ThenByDescending(x => x.N).Select(x => x.N)));
        Line("group", string.Join(";", p.GroupBy(x => x.A).Select(g => g.Key + ":" + J(g.Select(x => x.N)))));
        Line("query", J(from x in p join y in new[] { 30, 20 } on x.A equals y let t = x.N.ToLower() where t != "cu" orderby t descending select t + y));
        Line("groupjoin", J(new[] { 30, 99 }.GroupJoin(p, o => o, i => i.A, (o, i) => o + ":" + i.Count())));
        Line("agg", p.Sum(x => x.A) + "," + p.Average(x => x.A).ToString(CultureInfo.InvariantCulture) + "," + p.Max(x => x.A) + "," + p.Min(x => x.N) + "," + p.Aggregate("", (s, x) => s + x.N[0]) + "," + p.Count(x => x.A == 30));
        Line("set", J(new[] { 1, 2, 2, 3 }.Distinct()) + "|" + J(new[] { 1, 2 }.Union(new[] { 2, 5 })) + "|" + J(new[] { 1, 2, 3 }.Intersect(new[] { 3, 1 })) + "|" + J(new[] { 1, 2, 3 }.Except(new[] { 2 })));
        Line("take", J(Enumerable.Range(1, 9).Skip(2).Take(3)) + "|" + J(Enumerable.Range(1, 9).SkipWhile(x => x < 7)) + "|" + J(Enumerable.Range(1, 9).TakeWhile(x => x < 4)) + "|" + J(Enumerable.Repeat("z", 3)));
        Line("first", new int[0].FirstOrDefault() + "," + new[] { 4, 5 }.Last() + "," + new[] { 4 }.Single() + "," + new[] { 4, 5 }.ElementAtOrDefault(9) + "," + new[] { 1, 2 }.Any(x => x > 1) + "," + new int[0].All(x => false) + "," + J(new int[0].DefaultIfEmpty(3)));
        Try("empty_first", () => new int[0].First()); Try("empty_max", () => new int[0].Max()); Try("single_many", () => new[] { 1, 2 }.Single()); Line("empty_sum", new int[0].Sum() + "," + (new int?[] { null, 3 }).Sum() + "," + (new int?[0].Max() == null));
        Line("select", J(new[] { "ab", "cd" }.SelectMany(x => x)) + "|" + J(new[] { 5, 6 }.Select((x, i) => x * i)) + "|" + J(new[] { 1, 2, 3 }.Zip(new[] { "a", "b" }, (x, y) => x + y)) + "|" + J(new[] { 1, 2 }.Concat(new[] { 3 }).Reverse()));
        Line("dict", string.Join(",", p.ToDictionary(x => x.N, x => x.A)) + "|" + J(p.ToLookup(x => x.A)[30].Select(x => x.N)) + "|" + p.ToLookup(x => x.A).Count);
        Line("cast", J(new object[] { 1, "s", 2 }.OfType<int>()) + "|" + new[] { 1, 2 }.SequenceEqual(new List<int> { 1, 2 }));
        Try("cast_bad", () => J(new object[] { 1, "s" }.Cast<int>()));
        int calls = 0; var lazy = Enumerable.Range(0, 10).Where(x => { calls++; return x > 3; }); int c0 = calls; lazy.First(); Line("lazy", c0 + "," + calls);
        Line("anon", new { A = 1, B = "x" } + "," + new { A = 1 }.Equals(new { A = 1 }) + "," + (new { A = 1 }.GetHashCode() == new { A = 1 }.GetHashCode()));
        System.Linq.Expressions.Expression<Func<int, int>> e = x => x * 2 + 1; Line("expression", e + "|" + e.Compile()(20) + "|" + e.Body.NodeType);
        Line("plinq", ParallelEnumerable.Range(1, 1000).Where(x => x % 7 == 0).Sum() + "," + J(ParallelEnumerable.Range(0, 5).AsOrdered().Select(x => x * x)));
        Line("queryable", J(p.AsQueryable().Where(x => x.A > 22).Select(x => x.N)));
        Line("stable", J(Enumerable.Range(0, 50).OrderBy(x => x % 3)));
    }

    class Mod : IEqualityComparer<int>, IComparer<int> { public bool Equals(int a, int b) { return a % 10 == b % 10; } public int GetHashCode(int a) { return a % 10; } public int Compare(int a, int b) { return (a % 10).CompareTo(b % 10); } }

    static void Comparers()
    {
        Line("equality", new[] { 1, 11, 2, 21, 3 }.Distinct(new Mod()).Count() + "," + J(new SortedSet<int>(new Mod()) { 19, 5, 15, 21 }));
        Line("default", Comparer<string>.Default.Compare("a", "b") + "," + EqualityComparer<string>.Default.Equals("a", "a") + "," + Comparer<int>.Default.Compare(5, 3) + "," + Comparer.Default.Compare(1, 1));
        Try("nocompare", () => { Array.Sort(new object[] { new object(), new object() }); return "không ném"; });
        Try("mixed", () => Comparer.Default.Compare(1, "a"));
        Line("null", Comparer<string>.Default.Compare(null, "a") + "," + EqualityComparer<object>.Default.Equals(null, null) + "," + EqualityComparer<string>.Default.GetHashCode(null));
        Line("nullable", new int?[] { 3, null, 1 }.OrderBy(x => x).Select(x => x.HasValue ? x.ToString() : "null").Aggregate((x, y) => x + "," + y));
        Line("hash", 5.GetHashCode() + "," + true.GetHashCode() + "," + 'a'.GetHashCode() + "," + 1.5.GetHashCode() + "," + 0x100000002L.GetHashCode() + "," + ((short)-1).GetHashCode() + "," + DayOfWeek.Friday.GetHashCode() + "," + new Guid(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11).GetHashCode() + "," + TimeSpan.FromTicks(5).GetHashCode());
        Line("hash_string", "".GetHashCode() + "," + "abc".GetHashCode()); // phụ thuộc kiến trúc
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
