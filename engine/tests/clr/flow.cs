// Rẽ nhánh, vòng lặp, switch, đệ quy, tham số ref/out, tham số mặc định, goto.
using System;
class P {
    static int Fib(int n) { return n < 2 ? n : Fib(n - 1) + Fib(n - 2); }
    static int Ack(int m, int n) { return m == 0 ? n + 1 : n == 0 ? Ack(m - 1, 1) : Ack(m - 1, Ack(m, n - 1)); }
    static string Sw(int i) { switch (i) { case 0: return "zero"; case 1: case 2: return "few"; case 5: goto case 0; case 100: return "hundred"; default: return "many"; } }
    static int SwS(string s) { switch (s) { case "a": return 1; case "bb": return 2; case "ccc": return 3; case "dddd": return 4; case "eeeee": return 5; case "f": return 6; case "g": return 7; case "h": return 8; default: return -1; } }
    static void Swap(ref int a, ref int b) { int t = a; a = b; b = t; }
    static bool TryIt(string s, out int v) { v = s.Length; return v > 2; }
    static int Sum(params int[] v) { int s = 0; foreach (int x in v) s += x; return s; }
    static int Opt(int a, int b = 10, string c = "x") { return a * b + c.Length; }
    static long Many(int a, long b, byte c, short d, float e, double f, char g, bool h, uint i, ulong j) { return a + b + c + d + (long)e + (long)f + g + (h ? 1 : 0) + i + (long)j; }
    static bool Side(string s, bool r) { Console.Write(s); return r; }
    static void Main() {
        Console.WriteLine(Fib(20)); Console.WriteLine(Ack(2, 6)); for (int i = 0; i < 7; i++) Console.Write(Sw(i) + " "); Console.WriteLine(Sw(100)); foreach (var s in new[] { "a", "bb", "ccc", "dddd", "eeeee", "f", "g", "h", "zz" }) Console.Write(SwS(s) + " "); Console.WriteLine();
        int a = 1, b = 2; Swap(ref a, ref b); Console.WriteLine(a + " " + b); int v; Console.WriteLine(TryIt("abcd", out v) + " " + v); Console.WriteLine(Sum() + Sum(1) + Sum(1, 2, 3)); Console.WriteLine(Opt(3) + " " + Opt(3, 4) + " " + Opt(c: "hello", a: 1)); Console.WriteLine(Many(1, 2, 3, 4, 5.5f, 6.5, 'a', true, 7, 8));
        int n = 0; while (true) { n++; if (n % 2 == 0) continue; if (n > 10) break; } Console.WriteLine(n); do { n--; } while (n > 5); Console.WriteLine(n);
        for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) { if (j == 1) goto next; Console.Write(i + "" + j + " "); next:; } Console.WriteLine();
        Console.WriteLine(Side("a", false) && Side("b", true) || Side("c", true)); int k = 5; k += k++ + ++k; Console.WriteLine(k); int? q = null; Console.WriteLine(q ?? 7); string z = null; Console.WriteLine((z ?? "nil") + (z == null ? "!" : "?")); int x = 3; x = x > 2 ? x < 4 ? 40 : 50 : 60; Console.WriteLine(x); uint h = 2166136261; foreach (char c in "hash me") h = unchecked((h ^ c) * 16777619); Console.WriteLine(h);
        long total = 0; for (int i = 0; i < 100000; i++) { if ((i & 3) == 0) total += i; else if (i % 5 == 0) total -= 2; else total ^= i; } Console.WriteLine(total); byte bb = 250; for (int i = 0; i < 10; i++) bb++; Console.WriteLine(bb); sbyte sb = 127; sb++; Console.WriteLine(sb); short sh = short.MaxValue; sh += 2; Console.WriteLine(sh); char ch = 'a'; ch++; ch += (char)2; Console.WriteLine(ch); bool f = true; f &= false; f |= true; f ^= true; Console.WriteLine(f);
        ref int rr = ref a; rr = 99; Console.WriteLine(a); var arr = new int[5]; ref int e = ref arr[2]; e = 7; e++; Console.WriteLine(arr[2]);
    }
}
