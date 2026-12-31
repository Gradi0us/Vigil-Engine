// Hai lỗi do thử chương trình ngẫu nhiên tìm ra: kết quả 64 bit ghi đè trường 4 byte bên cạnh, và hằng 64 bit đổi vế đè lên vế kia.
using System;
struct S { public int i; public byte b; public float f; public int j; }
class P {
    static int Vf(int x) { return x * 3; }
    static S Set(S st, long p1, int p0) { st.i = unchecked((int)(p1 / -1L)); st.f = p0; st.j = unchecked((int)(1000000000000000L & p1)); return st; }
    static S Call(S st, int p) { st.i = Vf(p); st.j = Math.Max(p, 3); return st; }
    static long Swap(long p) { return unchecked((long.MaxValue * -1000000000000000L) & (1L & p)); }
    static long Swap2(long p) { return unchecked(0x123456789abcdefL ^ (p + p)) + unchecked(0x123456789abcdefL * (p - 1)); }
    static string T(S s) { return s.i + " " + s.b + " " + s.f + " " + s.j; }
    static void Main() {
        for (int k = 0; k < 100; k++) { var s = new S { i = 1, b = 200, f = 2.5f, j = 9 }; s = Set(s, k * 123456789L, k); string a = T(s); s = Call(s, k); if (k % 33 == 0) Console.WriteLine(a + " | " + T(s) + " | " + Swap(k) + " " + Swap2(k)); }
    }
}
