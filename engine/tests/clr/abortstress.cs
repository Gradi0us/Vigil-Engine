// Thread.Abort và Interrupt vào luồng đang chạy, đang chờ khoá, Wait, Sleep, Join; khoá không được kẹt lại.
using System; using System.Threading;
class P {
    static object L = new object(), W = new object(); static int inside, aborted, intr, bad;
    static void Body(int k) {
        try { for (; ; ) switch (k) {
            case 0: lock (L) { try { inside++; if (inside != 1) bad++; } finally { inside--; } } break;
            case 1: lock (W) Monitor.Wait(W); break; case 2: Thread.Sleep(-1); break; case 3: lock (W) Monitor.Wait(W, 100000); break;
            case 4: { int x = 0; for (int i = 0; i < 1000; i++) x += i; if (x == 1) return; break; }
            case 5: { var o = new object[50]; for (int i = 0; i < 50; i++) o[i] = new byte[i]; break; }
            case 6: try { throw new Exception("x"); } catch (InvalidCastException) { } catch (Exception) { } break; default: new ManualResetEvent(false).WaitOne(); break; } }
        catch (ThreadAbortException) { Interlocked.Increment(ref aborted); Thread.ResetAbort(); } catch (ThreadInterruptedException) { Interlocked.Increment(ref intr); } }
    static void Main() {
        for (int r = 0; r < 160; r++) { int k = r % 8; var t = new Thread(() => Body(k)); t.Start(); if (r % 3 == 0) Thread.Sleep(1); else Thread.SpinWait(r * 50); if (t.ThreadState == ThreadState.Unstarted) bad++; t.Abort(); if (!t.Join(20000)) { Console.WriteLine("treo abort " + k); Environment.Exit(3); } }
        for (int r = 0; r < 80; r++) { int k = 1 + r % 3; var t = new Thread(() => Body(k)); t.Start(); if (r % 3 == 0) Thread.Sleep(1); t.Interrupt(); for (int z = 0; !t.Join(50); z++) { if (z > 400) { Console.WriteLine("treo interrupt " + k); Environment.Exit(3); } t.Interrupt(); } }
        bool got = Monitor.TryEnter(L, 5000); Console.WriteLine("khoá " + got + " sai " + bad + " huỷ " + (aborted > 0 && aborted <= 160) + " ngắt " + (intr > 60));
    }
}
