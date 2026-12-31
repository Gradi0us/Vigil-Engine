// Bộ lọc ngoại lệ (when) chạy ở khung ngoài khi khung trong chưa bị bỏ: finally ở khung trong còn cần tham số của nó.
using System;
class P {
    static int n; static bool Look(Exception e, int want) { int a = 1, b = 2, c = 3; n += a + b + c; try { if (want == 3) throw new Exception("trong bộ lọc"); } catch { n++; } return e.Message.Length == want; }
    static void Inner(object o, string s, long l, double d, int k) { try { try { throw new InvalidOperationException(new string('x', k)); } finally { Console.WriteLine("1 " + o + s + l + " " + d + " " + k); } } finally { Console.WriteLine("2 " + o + s + l + " " + d + " " + k); } }
    static int Mid(string who, int k) { int keep = k * 7; string t = who + keep; try { Inner(who, t, keep, k / 4.0, k); return -1; } catch (Exception e) when (Look(e, 2)) { return keep + t.Length; } catch (InvalidOperationException e) when ((keep += 100) > 0 && Look(e, 5)) { return keep; } finally { Console.WriteLine("mid " + t + " " + keep); } }
    struct S { public long a, b, c; public S(long x) { a = x; b = x + 1; c = x + 2; } public override string ToString() { return a + "," + b + "," + c; } }
    static S Big(S x, ref S y, int d) { try { if (d == 0) throw new Exception("đáy"); return Big(new S(x.a + 1), ref x, d - 1); } finally { y.c += d; Console.WriteLine("big " + x + " " + d); } }
    static bool Note(string s) { Console.WriteLine("lọc " + s); return false; }
    static void Main() {
        for (int k = 1; k < 7; k++) try { Console.WriteLine(Mid("a", k)); } catch (Exception e) { Console.WriteLine("ngoài " + e.Message); }
        var y = new S(50); try { Big(new S(1), ref y, 4); } catch (Exception) when (Note(y.ToString())) { } catch (Exception e) { Console.WriteLine(e.Message + " " + y); }
        try { try { throw new Exception("a"); } catch (Exception e) when (Note(e.Message)) { } finally { Console.WriteLine("fin"); } } catch (Exception e) when (e.Message == "a") { Console.WriteLine("bắt " + e.Message); } Console.WriteLine(n);
    }
}
