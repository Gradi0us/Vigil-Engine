// Khoá, Wait/Pulse, Interlocked, SpinLock, Semaphore, Barrier, ReaderWriterLockSlim dưới tải nhiều luồng, kèm GC chạy nền.
using System; using System.Collections.Concurrent; using System.Collections.Generic; using System.Threading; using System.Threading.Tasks;
class Box { public int A, B, C, D; public string S; public Box(int i) { A = i; B = i + 1; C = i + 2; D = ~i; S = i.ToString(); } public bool Ok { get { return B == A + 1 && C == A + 2 && D == ~A && S != null && S.Length > 0; } } }
struct Pair { public Box X, Y; public int N; public Pair(int i) { X = new Box(i); Y = new Box(i); N = i; } }
class P {
    static volatile bool stop; static int bad; static Box shared = new Box(0); static Pair[] pairs = new Pair[8]; static volatile Box vshared = new Box(0);
    static void Run(int n, Action<int> f) { var ts = new Thread[n]; for (int i = 0; i < n; i++) { int k = i; ts[i] = new Thread(() => f(k)); ts[i].Start(); } foreach (var t in ts) t.Join(); }
    static void Main() {
        var gc = new Thread(() => { while (!stop) { GC.Collect(); Thread.Sleep(3); } }) { IsBackground = true }; gc.Start();
        // hàng đợi có giới hạn bằng Wait/Pulse, mỗi lần chỉ đánh thức một luồng
        var q = new Queue<int>(); object full = new object(), empty = new object(); long sum = 0;
        { int cap = 4; object L = new object(); Run(6, k => { for (int i = 0; i < 3000; i++) { if (k < 3) lock (L) { while (q.Count >= cap) Monitor.Wait(L); q.Enqueue(i); Monitor.PulseAll(L); } else { int x; lock (L) { while (q.Count == 0) Monitor.Wait(L); x = q.Dequeue(); Monitor.PulseAll(L); } Interlocked.Add(ref sum, x); } } }); }
        Console.WriteLine("hàng đợi " + sum + " " + q.Count);
        // bóng bàn: thiếu một lần đánh thức là treo
        { object L = new object(); int turn = 0; Run(2, k => { for (int i = 0; i < 5000; i++) lock (L) { while (turn != k) Monitor.Wait(L); turn = 1 - k; Monitor.Pulse(L); } }); } Console.WriteLine("bóng bàn");
        // khoá lồng nhau và Wait nhả hết các lần giữ
        { object L = new object(); int c = 0; Run(4, k => { for (int i = 0; i < 3000; i++) lock (L) lock (L) { c++; if ((i & 63) == 0) Monitor.Wait(L, 0); } }); Console.WriteLine("lồng nhau " + c); }
        { int c = 0; long d = 0; object o = null; Run(4, k => { for (int i = 0; i < 20000; i++) { Interlocked.Increment(ref c); long v; do v = Volatile.Read(ref d); while (Interlocked.CompareExchange(ref d, v + 3, v) != v); if ((i & 255) == 0) Interlocked.Exchange(ref o, new Box(i)); } }); Console.WriteLine("interlocked " + c + " " + d); }
        { var sl = new SpinLock(false); int c = 0; Run(4, k => { for (int i = 0; i < 5000; i++) { bool g = false; try { sl.Enter(ref g); c++; } finally { if (g) sl.Exit(); } } }); Console.WriteLine("spinlock " + c); }
        { var sm = new SemaphoreSlim(2); int now = 0, max = 0, c = 0; Run(5, k => { for (int i = 0; i < 1500; i++) { sm.Wait(); int m = Interlocked.Increment(ref now); if (m > 2) Interlocked.Increment(ref bad); Interlocked.Increment(ref c); Interlocked.Decrement(ref now); sm.Release(); } }); Console.WriteLine("semaphore " + c + " " + (max == 0)); }
        { int ph = 0; using (var b = new Barrier(4, _ => ph++)) Run(4, k => { for (int i = 0; i < 400; i++) b.SignalAndWait(); }); Console.WriteLine("barrier " + ph); }
        { var rw = new ReaderWriterLockSlim(); int a = 0, b2 = 0; Run(5, k => { for (int i = 0; i < 1500; i++) if (k == 0) { rw.EnterWriteLock(); a++; b2++; rw.ExitWriteLock(); } else { rw.EnterReadLock(); if (a != b2) Interlocked.Increment(ref bad); rw.ExitReadLock(); } }); Console.WriteLine("rwlock " + a); }
        // Dekker: Interlocked phải là rào hai chiều
        { int x = 0, y = 0, both = 0, r0 = 0, r1 = 0; using (var b = new Barrier(2, _ => { if (r0 == 0 && r1 == 0 && x == 1) both++; x = y = 0; })) Run(2, k => { for (int i = 0; i < 1500; i++) { b.SignalAndWait(); if (k == 0) { Interlocked.Exchange(ref x, 1); r0 = y; } else { Interlocked.Exchange(ref y, 1); r1 = x; } } }); Console.WriteLine("dekker " + both); }
        // công bố đối tượng không khoá: người đọc không bao giờ thấy đối tượng dở dang
        Run(4, k => { for (int i = 0; i < 40000; i++) if (k < 2) { shared = new Box(i); vshared = new Box(i); pairs[i & 7] = new Pair(i); } else { if (!shared.Ok || !vshared.Ok) Interlocked.Increment(ref bad); var p = pairs[i & 7]; if ((p.X != null && !p.X.Ok) || (p.Y != null && !p.Y.Ok)) Interlocked.Increment(ref bad); } }); Console.WriteLine("công bố");
        { var d = new ConcurrentDictionary<int, Box>(); var cq = new ConcurrentQueue<int>(); var st = new ConcurrentStack<int>(); int got = 0; Run(4, k => { for (int i = 0; i < 3000; i++) { d.AddOrUpdate(i % 97, z => new Box(z), (z, o) => { if (!o.Ok) Interlocked.Increment(ref bad); return new Box(z); }); cq.Enqueue(i); st.Push(i); int v; if (cq.TryDequeue(out v)) Interlocked.Increment(ref got); if (st.TryPop(out v)) Interlocked.Increment(ref got); } }); Console.WriteLine("đồng thời " + d.Count + " " + (got + cq.Count + st.Count)); }
        stop = true; gc.Join(); Console.WriteLine("sai " + bad);
    }
}
