// ThreadPool, Task, async/await, Timer, huỷ, finalizer, con trỏ yếu dưới tải.
using System; using System.Collections.Generic; using System.Linq; using System.Runtime.CompilerServices; using System.Threading; using System.Threading.Tasks;
class F { public static int made, dead; public byte[] B = new byte[200]; public F() { Interlocked.Increment(ref made); } ~F() { Interlocked.Increment(ref dead); } }
class P {
    static int bad; static volatile bool stop;
    static async Task<int> Fib(int n) { if (n < 2) return n; await Task.Yield(); var a = Fib(n - 1); var b = Fib(n - 2); return await a + await b; }
    static async Task<int> Loop(int n) { int s = 0; for (int i = 0; i < n; i++) { if (i % 50 == 0) await Task.Delay(1); else await Task.Yield(); s += i; } return s; }
    [MethodImpl(MethodImplOptions.NoInlining)] static void Fin(int n) { for (int i = 0; i < n; i++) new F(); }
    static void Main() {
        var gc = new Thread(() => { while (!stop) { GC.Collect(); Thread.Sleep(5); } }) { IsBackground = true }; gc.Start();
        { int c = 0; var ev = new CountdownEvent(5000); for (int i = 0; i < 5000; i++) ThreadPool.QueueUserWorkItem(_ => { Interlocked.Increment(ref c); ev.Signal(); }); ev.Wait(); Console.WriteLine("bể luồng " + c); }
        for (int r = 0; r < 60; r++) { var ev = new ManualResetEvent(false); ThreadPool.QueueUserWorkItem(_ => ev.Set()); if (!ev.WaitOne(20000)) bad++; if (r % 10 == 0) Thread.Sleep(2); } Console.WriteLine("từng việc");
        Console.WriteLine("task " + Task.WhenAll(Enumerable.Range(0, 1000).Select(i => Task.Run(() => i))).Result.Sum()); Console.WriteLine("fib " + Fib(13).Result); Console.WriteLine("vòng " + Task.WhenAll(Enumerable.Range(0, 20).Select(_ => Loop(200))).Result.Sum());
        { long s = 0; Parallel.For(0, 20000, i => Interlocked.Add(ref s, i)); Console.WriteLine("parallel " + s); }
        { int n = 0; var done = new ManualResetEvent(false); var ts = new List<Timer>(); for (int i = 0; i < 20; i++) ts.Add(new Timer(_ => { if (Interlocked.Increment(ref n) == 100) done.Set(); }, null, i % 5, 2)); if (!done.WaitOne(20000)) bad++; foreach (var t in ts) t.Dispose(); Console.WriteLine("timer"); }
        { int can = 0; for (int i = 0; i < 100; i++) { var cts = new CancellationTokenSource(); var t = Task.Delay(-1, cts.Token); if ((i & 1) == 0) cts.CancelAfter(1); else ThreadPool.QueueUserWorkItem(_ => cts.Cancel()); try { t.Wait(); } catch (AggregateException) { can++; } } Console.WriteLine("huỷ " + can); }
        { var t = new Thread[3]; for (int i = 0; i < 3; i++) { t[i] = new Thread(() => { for (int k = 0; k < 20; k++) { Fin(200); if (k % 5 == 0) GC.WaitForPendingFinalizers(); } }); t[i].Start(); } foreach (var x in t) x.Join(); for (int i = 0; i < 4; i++) { GC.Collect(); GC.WaitForPendingFinalizers(); } Console.WriteLine("finalizer " + F.made + " " + (F.dead > 11900)); }
        { var cwt = new ConditionalWeakTable<object, F>(); var keys = new List<object>(); for (int i = 0; i < 500; i++) { var k = new object(); cwt.Add(k, new F()); if (i % 5 == 0) keys.Add(k); } GC.Collect(); foreach (var k in keys) { F f; if (!cwt.TryGetValue(k, out f) || f.B.Length != 200) bad++; } Console.WriteLine("bảng yếu"); }
        stop = true; gc.Join(); Console.WriteLine("sai " + bad);
    }
}
