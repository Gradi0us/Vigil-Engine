// Lớp có Finalize được tạo từ mã đã dịch trong khi hàm dựng chưa dịch: không đối tượng nào được bỏ dở mà vẫn bị gọi Finalize.
using System; using System.Runtime.CompilerServices; using System.Threading;
class F { static public int bad, made, done; readonly int v; [MethodImpl(MethodImplOptions.NoInlining)] public F(int x) { v = x; made++; } ~F() { if (v == 0) bad++; done++; } }
class G { static public int bad; readonly int v; [MethodImpl(MethodImplOptions.NoInlining)] public G(int x) { v = x; } ~G() { if (v == 0) bad++; } }
static class P {
    [MethodImpl(MethodImplOptions.NoInlining)] static void Mk(int i) { if (i % 2 == 0) new F(i + 1); if (i > 150) new G(i); }
    static void Main() { for (int i = 0; i < 400; i++) Mk(i); for (int k = 0; k < 5; k++) { GC.Collect(); GC.WaitForPendingFinalizers(); } Console.WriteLine("{0} {1} {2} {3}", F.made, F.done >= 190 && F.done <= 200, F.bad, G.bad); }
}
