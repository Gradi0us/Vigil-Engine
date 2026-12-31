// Luồng, khoá, sự kiện, tác vụ, hẹn giờ và song song của .NET. Kết quả không phụ thuộc thứ tự chạy.
using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Text;
using System.Threading;
using System.Threading.Tasks;

class Program
{
    static readonly string[] Sections = { "thread", "monitor", "events", "atomic", "pool", "tasks", "concurrent", "parallel", "timers", "context" };
    static readonly Action[] Bodies = { Threads, Monitors, Events, Atomic, Pool, Tasks, Concurrents, Parallels, Timers, Contexts };

    [ThreadStatic] static int ts; static int shared; static volatile bool flag;
    static void Run(int n, Action<int> a) { var t = new Thread[n]; for (int i = 0; i < n; i++) { int k = i; t[i] = new Thread(() => a(k)); t[i].Start(); } foreach (var x in t) x.Join(); }

    static void Threads()
    {
        ts = 5; int seen = -1; object got = null; var t = new Thread(o => { seen = ts; got = o; ts = 9; }) { Name = "thợ", IsBackground = true, Priority = ThreadPriority.AboveNormal }; Line("before", t.ThreadState + "," + t.IsAlive + "," + t.Name + "," + t.Priority + "," + t.IsBackground); t.Start("tham số"); t.Join(); Line("after", t.ThreadState + "," + t.IsAlive + "," + seen + "," + ts + "," + got);
        Try("start_twice", () => { t.Start(); return 0; }); Try("name_twice", () => { t.Name = "x"; return "không ném"; }); Line("current", Thread.CurrentThread.IsBackground + "," + Thread.CurrentThread.IsThreadPoolThread + "," + (Thread.CurrentThread.ManagedThreadId > 0) + "," + Thread.CurrentThread.GetApartmentState());
        var s = new Thread(() => got = Thread.CurrentThread.GetApartmentState()); s.SetApartmentState(ApartmentState.STA); s.Start(); s.Join(); Line("sta", got); var tl = new ThreadLocal<int>(() => 7, true); Run(3, i => tl.Value += i); Line("threadlocal", string.Join(",", tl.Values.OrderBy(x => x)) + "," + tl.IsValueCreated + "," + tl.Value);
        Exception ex = null; var b = new Thread(() => { try { Thread.Sleep(Timeout.Infinite); } catch (ThreadInterruptedException e) { ex = e; } }); b.Start(); b.Interrupt(); b.Join(); Line("interrupt", ex == null ? "null" : ex.GetType().Name); string ab = ""; var started = new ManualResetEvent(false); var c = new Thread(() => { try { started.Set(); while (true) Thread.Sleep(1); } catch (ThreadAbortException e) { ab += "bắt " + e.ExceptionState; Thread.ResetAbort(); } finally { ab += " cuối"; } ab += " tiếp"; }); c.Start(); started.WaitOne(); c.Abort("lý do"); c.Join(); Line("abort", ab);
        Line("join_timeout", new Func<bool>(() => { var z = new Thread(() => Thread.Sleep(300)); z.Start(); bool r = z.Join(1); z.Join(); return r; })()); var slot = Thread.AllocateNamedDataSlot("s"); Thread.SetData(slot, 3); object other = 1; Run(1, i => other = Thread.GetData(slot)); Line("dataslot", Thread.GetData(slot) + "," + (other == null)); int deep = 0; var big = new Thread(() => deep = Rec(20000), 16 * 1024 * 1024); big.Start(); big.Join(); Line("deep", deep);
    }
    static int Rec(int n) { return n == 0 ? 0 : 1 + Rec(n - 1); }

    static void Monitors()
    {
        object l = new object(); int n = 0; Run(4, i => { for (int k = 0; k < 5000; k++) lock (l) n++; }); Line("lock", n); lock (l) lock (l) Line("recursive", Monitor.IsEntered(l)); Line("released", Monitor.IsEntered(l)); bool other = true; lock (l) Run(1, i => other = Monitor.TryEnter(l, 10)); Line("tryenter", other); Try("exit_unowned", () => { Monitor.Exit(l); return 0; }); Try("pulse_unowned", () => { Monitor.Pulse(l); return 0; }); Try("enter_null", () => { Monitor.Enter(null); return 0; });
        var q = new Queue<int>(); long sum = 0; var p = new Thread(() => { for (int i = 1; i <= 2000; i++) lock (q) { while (q.Count > 5) Monitor.Wait(q); q.Enqueue(i); Monitor.PulseAll(q); } }); var c = new Thread(() => { for (int i = 1; i <= 2000; i++) lock (q) { while (q.Count == 0) Monitor.Wait(q); sum += q.Dequeue(); Monitor.PulseAll(q); } }); p.Start(); c.Start(); p.Join(); c.Join(); Line("prodcons", sum); lock (l) Line("wait_timeout", Monitor.Wait(l, 5)); bool taken = false; Monitor.Enter(l, ref taken); Line("taken", taken); Monitor.Exit(l);
        var rw = new ReaderWriterLockSlim(); int v = 0, bad = 0; Run(4, i => { for (int k = 0; k < 500; k++) if (i == 0) { rw.EnterWriteLock(); v++; v++; rw.ExitWriteLock(); } else { rw.EnterReadLock(); if (v % 2 != 0) Interlocked.Increment(ref bad); rw.ExitReadLock(); } }); Line("rwslim", v + "," + bad + "," + rw.IsWriteLockHeld); Try("rwslim_recursion", () => { rw.EnterReadLock(); try { rw.EnterReadLock(); return "không ném"; } finally { rw.ExitReadLock(); } }); rw.EnterUpgradeableReadLock(); rw.EnterWriteLock(); Line("upgrade", rw.IsWriteLockHeld + "," + rw.IsUpgradeableReadLockHeld); rw.ExitWriteLock(); rw.ExitUpgradeableReadLock(); var old = new ReaderWriterLock(); old.AcquireReaderLock(100); Line("rwold", old.IsReaderLockHeld + "," + old.IsWriterLockHeld); old.ReleaseReaderLock(); var sp = new SpinLock(); int spn = 0; Run(3, i => { for (int k = 0; k < 1000; k++) { bool g = false; sp.Enter(ref g); spn++; sp.Exit(); } }); Line("spinlock", spn);
        var sync = new MethodSync(); Run(4, i => { for (int k = 0; k < 1000; k++) sync.Inc(); }); Line("synchronized", sync.N);
    }
    class MethodSync { public int N; [System.Runtime.CompilerServices.MethodImpl(System.Runtime.CompilerServices.MethodImplOptions.Synchronized)] public void Inc() { N++; } }

    static void Events()
    {
        var a = new AutoResetEvent(true); Line("auto", a.WaitOne(0) + "," + a.WaitOne(0)); var m = new ManualResetEvent(true); Line("manual", m.WaitOne(0) + "," + m.WaitOne(0) + "," + m.Reset() + "," + m.WaitOne(0)); a.Set(); Line("waitany", WaitHandle.WaitAny(new WaitHandle[] { m, a }, 100) + "," + WaitHandle.WaitAny(new WaitHandle[] { m, a }, 1) + "," + WaitHandle.WaitTimeout); m.Set(); a.Set(); Line("waitall", WaitHandle.WaitAll(new WaitHandle[] { m, a }, 100) + "," + WaitHandle.WaitAll(new WaitHandle[] { m, a }, 1));
        var s = new Semaphore(1, 2); Line("semaphore", s.WaitOne(0) + "," + s.WaitOne(0) + "," + s.Release() + "," + s.Release()); Try("semaphore_full", () => s.Release()); bool made, again; using (var x = new Mutex(true, "Local\\vigil_do_dotnet", out made)) using (var y = new Mutex(false, "Local\\vigil_do_dotnet", out again)) { bool o = true; Run(1, i => o = y.WaitOne(1)); Line("mutex", made + "," + again + "," + o); x.ReleaseMutex(); } var mx = new Mutex(); Try("mutex_unowned", () => { mx.ReleaseMutex(); return 0; }); Run(1, i => mx.WaitOne()); Try("abandoned", () => mx.WaitOne(1000)); var ev = new EventWaitHandle(false, EventResetMode.AutoReset, "vigil_ev_dotnet"); Line("named", EventWaitHandle.OpenExisting("vigil_ev_dotnet").Set() + "," + ev.WaitOne(0)); Try("open_missing", () => EventWaitHandle.OpenExisting("vigil_khong_co"));
        var ss = new SemaphoreSlim(2, 3); ss.Wait(); Line("semslim", ss.CurrentCount + "," + ss.Wait(0) + "," + ss.Wait(1) + "," + ss.Release(2) + "," + ss.CurrentCount); Try("semslim_full", () => ss.Release(5)); var ce = new CountdownEvent(3); Run(3, i => ce.Signal()); Line("countdown", ce.IsSet + "," + ce.CurrentCount + "," + ce.InitialCount); int phases = 0; var bar = new Barrier(3, b => phases++); Run(3, i => { for (int k = 0; k < 4; k++) bar.SignalAndWait(); }); Line("barrier", phases + "," + bar.CurrentPhaseNumber); var ms = new ManualResetEventSlim(); new Thread(() => { Thread.Sleep(5); ms.Set(); }).Start(); ms.Wait(); Line("mreslim", ms.IsSet); a.Close(); Try("closed", () => a.WaitOne(0));
    }

    static void Atomic()
    {
        int i = 5; long l = 1L << 40; Line("basic", Interlocked.Increment(ref i) + "," + Interlocked.Add(ref l, 5) + "," + Interlocked.Exchange(ref i, 9) + "," + Interlocked.CompareExchange(ref i, 1, 9) + "," + i + "," + Interlocked.CompareExchange(ref i, 7, 99) + "," + Interlocked.Read(ref l) + "," + Interlocked.Decrement(ref l)); double d = 1.5; object o = "a"; Line("types", Interlocked.Exchange(ref d, 2.5).ToString(CultureInfo.InvariantCulture) + "," + Interlocked.CompareExchange(ref o, "b", o) + "," + o); shared = 0; long big = 0; Run(4, k => { for (int z = 0; z < 5000; z++) { Interlocked.Increment(ref shared); Interlocked.Add(ref big, 1L << 33); int c; do c = shared; while (Interlocked.CompareExchange(ref shared, c, c) != c); } }); Line("contended", shared + "," + big); flag = false; int w = 0; var t = new Thread(() => { while (!flag) { } w = 1; }); t.Start(); Thread.Sleep(5); flag = true; t.Join(); Line("volatile", w); int vv = 3; Thread.MemoryBarrier(); Line("volatile_api", Volatile.Read(ref vv) + "," + Thread.VolatileRead(ref vv)); string lz = null; Line("lazyinit", LazyInitializer.EnsureInitialized(ref lz, () => "mới") + "," + lz); int made = 0; var la = new Lazy<int>(() => Interlocked.Increment(ref made)); Run(4, k => { int q = la.Value; }); Line("lazy_once", made);
    }

    static void Pool()
    {
        int n = 0; var c = new CountdownEvent(200); for (int i = 0; i < 200; i++) ThreadPool.QueueUserWorkItem(o => { Interlocked.Add(ref n, (int)o); c.Signal(); }, i); Line("queue", c.Wait(20000) + "," + n); bool pt = false, bg = false; var d = new ManualResetEvent(false); ThreadPool.QueueUserWorkItem(o => { pt = Thread.CurrentThread.IsThreadPoolThread; bg = Thread.CurrentThread.IsBackground; d.Set(); }); d.WaitOne(5000); Line("kind", pt + "," + bg); var w = new AutoResetEvent(false); var r = new ManualResetEvent(false); bool timedOut = true; ThreadPool.RegisterWaitForSingleObject(w, (o, t) => { timedOut = t; r.Set(); }, null, 5000, true); w.Set(); Line("registerwait", r.WaitOne(5000) + "," + timedOut); r.Reset(); ThreadPool.RegisterWaitForSingleObject(new ManualResetEvent(false), (o, t) => { timedOut = t; r.Set(); }, "x", 10, true); Line("registerwait_timeout", r.WaitOne(5000) + "," + timedOut); Func<int, int> f = x => x + 1; var rs = Enumerable.Range(0, 20).Select(x => f.BeginInvoke(x, null, null)).ToArray(); Line("begininvoke", rs.Sum(x => f.EndInvoke(x))); Func<int> th = () => { throw new InvalidOperationException("nền"); }; Try("begininvoke_throw", () => { var a = th.BeginInvoke(null, null); return th.EndInvoke(a); }); int wt, io; ThreadPool.GetMinThreads(out wt, out io); Line("min", wt >= 1);
    }

    static void Tasks()
    {
        Line("run", Task.Run(() => 5).Result + "," + Task.Factory.StartNew(x => (int)x * 2, 21).Result); var cs = new CancellationTokenSource(); var t = Task.Factory.StartNew(() => { while (true) { cs.Token.ThrowIfCancellationRequested(); Thread.Sleep(1); } }, cs.Token); cs.Cancel(); Try("cancel", () => { try { t.Wait(); return "xong"; } catch (AggregateException e) { return e.InnerException.GetType().Name + "," + t.Status; } }); int order = 0; var c = Task.Run(() => 1).ContinueWith(x => x.Result + 1).ContinueWith(x => { order = x.Result; }); c.Wait(); Line("continue", order); var f = Task.Run(() => { throw new ArgumentException("x"); }); string s = ""; Task.WhenAll(f.ContinueWith(x => s += "lỗi" + x.Exception.InnerException.GetType().Name, TaskContinuationOptions.OnlyOnFaulted)).Wait(); Line("onfaulted", s); var pa = Task.Factory.StartNew(() => { for (int i = 0; i < 3; i++) Task.Factory.StartNew(() => Interlocked.Increment(ref shared), TaskCreationOptions.AttachedToParent); }); shared = 0; pa = Task.Factory.StartNew(() => { for (int i = 0; i < 3; i++) Task.Factory.StartNew(() => { Thread.Sleep(5); Interlocked.Add(ref order, 10); }, TaskCreationOptions.AttachedToParent); }); pa.Wait(); Line("attached", order); Line("waitany", Task.WaitAny(Task.Delay(3000), Task.Run(() => { }))); Line("waitall_timeout", Task.WaitAll(new[] { Task.Delay(2000) }, 5)); var ct = new CancellationTokenSource(10); Try("delay_cancel", () => { Task.Delay(5000, ct.Token).GetAwaiter().GetResult(); return 0; }); Line("linked", CancellationTokenSource.CreateLinkedTokenSource(cs.Token, CancellationToken.None).IsCancellationRequested); int reg = 0; var cr = new CancellationTokenSource(); cr.Token.Register(() => reg++); cr.Token.Register(() => reg += 10).Dispose(); cr.Cancel(); Line("register", reg); var un = new Task(() => { }); Line("cold", un.Status); un.RunSynchronously(); Line("sync", un.Status + "," + un.IsCompleted); Line("fromasync", Task.Factory.FromAsync((cb, o) => new Func<int>(() => 8).BeginInvoke(cb, o), ar => ((Func<int>)((System.Runtime.Remoting.Messaging.AsyncResult)ar).AsyncDelegate).EndInvoke(ar), null).Result);
        Line("async_many", Many().Result); Line("semaphore_async", SemAsync().Result);
    }
    static async Task<int> Many() { var l = new List<Task<int>>(); for (int i = 0; i < 100; i++) l.Add(One(i)); int s = 0; foreach (int r in await Task.WhenAll(l)) s += r; return s; } static async Task<int> One(int i) { if (i % 3 == 0) await Task.Delay(1); else await Task.Yield(); return i; } static async Task<int> SemAsync() { var s = new SemaphoreSlim(1); int n = 0; await Task.WhenAll(Enumerable.Range(0, 20).Select(async i => { await s.WaitAsync(); int c = n; await Task.Yield(); n = c + 1; s.Release(); })); return n; }

    static void Concurrents()
    {
        var d = new ConcurrentDictionary<int, int>(); Run(4, i => { for (int k = 0; k < 1000; k++) d.AddOrUpdate(k % 50, 1, (key, cur) => cur + 1); }); Line("dictionary", d.Count + "," + d.Values.Sum() + "," + d.GetOrAdd(999, x => x * 2) + "," + d.TryAdd(999, 1) + "," + d.TryUpdate(999, 5, 1998)); int v; Line("tryremove", d.TryRemove(999, out v) + "," + v + "," + d.ContainsKey(999)); var q = new ConcurrentQueue<int>(); var got = 0L; Run(4, i => { int x; for (int k = 0; k < 1000; k++) if (i % 2 == 0) q.Enqueue(k); else if (q.TryDequeue(out x)) Interlocked.Add(ref got, x); }); long rest = q.Sum(x => (long)x); Line("queue", got + rest); var st = new ConcurrentStack<int>(); st.PushRange(new[] { 1, 2, 3 }); int[] o = new int[2]; Line("stack", st.TryPopRange(o) + "," + o[0] + "," + o[1] + "," + st.Count); var b = new ConcurrentBag<int>(); Run(3, i => { for (int k = 0; k < 100; k++) b.Add(k); }); Line("bag", b.Count + "," + b.Sum()); var bc = new BlockingCollection<int>(4); var p = Task.Run(() => { for (int i = 0; i < 500; i++) bc.Add(i); bc.CompleteAdding(); }); Line("blocking", bc.GetConsumingEnumerable().Sum() + "," + bc.IsCompleted); Try("blocking_done", () => bc.Take()); Line("trytake", bc.TryTake(out v, 1));
    }

    static void Parallels()
    {
        long s = 0; Parallel.For(0, 1000, i => Interlocked.Add(ref s, i)); Line("for", s); s = 0; Parallel.ForEach(Enumerable.Range(1, 100), () => 0L, (x, st, l) => l + x, l => Interlocked.Add(ref s, l)); Line("foreach_local", s); int a = 0; Parallel.Invoke(() => Interlocked.Add(ref a, 1), () => Interlocked.Add(ref a, 2), () => Interlocked.Add(ref a, 4)); Line("invoke", a); var r = Parallel.For(0, 1000, (i, st) => { if (i == 10) st.Break(); }); Line("break", r.IsCompleted + "," + r.LowestBreakIteration); Try("throw", () => { Parallel.For(0, 10, i => { if (i == 3) throw new ArgumentException("x"); }); return 0; }); Line("options", Parallel.ForEach(new[] { 1, 2 }, new ParallelOptions { MaxDegreeOfParallelism = 1 }, x => { }).IsCompleted); Line("plinq", Enumerable.Range(0, 2000).AsParallel().Where(x => x % 3 == 0).Select(x => (long)x * x).Sum() + "," + string.Join(",", Enumerable.Range(0, 8).AsParallel().AsOrdered().WithDegreeOfParallelism(3).Select(x => 8 - x)) + "," + Enumerable.Range(0, 100).AsParallel().GroupBy(x => x % 4).Count() + "," + Enumerable.Range(0, 100).AsParallel().OrderByDescending(x => x).First()); Try("plinq_throw", () => Enumerable.Range(0, 10).AsParallel().Select(x => 10 / (x - 5)).Sum());
    }

    static void Timers()
    {
        int n = 0; var done = new ManualResetEvent(false); using (var t = new Timer(o => { if (Interlocked.Increment(ref n) == 3) done.Set(); }, null, 5, 5)) Line("threading", done.WaitOne(10000)); int one = 0; using (var t = new Timer(o => Interlocked.Increment(ref one), null, 1, Timeout.Infinite)) { Thread.Sleep(150); } Line("once", one); var e = new ManualResetEvent(false); var tt = new System.Timers.Timer(5) { AutoReset = false }; tt.Elapsed += (s, a) => e.Set(); tt.Start(); Line("timers", e.WaitOne(5000) + "," + tt.Enabled); int never = 0; var nt = new Timer(o => never++, null, Timeout.Infinite, 1); Thread.Sleep(30); nt.Dispose(); Line("never", never); var w = System.Diagnostics.Stopwatch.StartNew(); Thread.Sleep(50); Line("sleep", w.ElapsedMilliseconds >= 45 && w.ElapsedMilliseconds < 5000); Line("tick", Environment.TickCount != 0 && DateTime.UtcNow > new DateTime(2024, 1, 1)); Line("spinwait", SpinWait.SpinUntil(() => false, 5));
    }

    class Ctx : SynchronizationContext { public int Posts; public override void Post(SendOrPostCallback d, object s) { Interlocked.Increment(ref Posts); ThreadPool.QueueUserWorkItem(o => { SetSynchronizationContext(this); d(o); }, s); } } static async Task Hop() { await Task.Delay(1); await Task.Delay(1).ConfigureAwait(false); await Task.Delay(1); }
    static void Contexts()
    {
        Line("sync_null", SynchronizationContext.Current == null); var c = new Ctx(); SynchronizationContext.SetSynchronizationContext(c); var h = Hop(); SynchronizationContext.SetSynchronizationContext(null); h.Wait(); Line("posts", c.Posts); System.Runtime.Remoting.Messaging.CallContext.LogicalSetData("k", "chảy"); Line("logical_flow", Task.Run(() => System.Runtime.Remoting.Messaging.CallContext.LogicalGetData("k")).Result); using (ExecutionContext.SuppressFlow()) Line("suppressed", ExecutionContext.IsFlowSuppressed()); string cu = ""; Thread.CurrentThread.CurrentCulture = new CultureInfo("de-DE"); Run(1, i => cu = Thread.CurrentThread.CurrentCulture.Name); Line("culture", 1.5.ToString() + "," + cu); Thread.CurrentThread.CurrentCulture = CultureInfo.InvariantCulture; object st = null; ExecutionContext.Run(ExecutionContext.Capture(), o => st = o, "x"); Line("exec_run", st); Line("async_state", AsyncOperationTest());
    }
    static string AsyncOperationTest() { var op = System.ComponentModel.AsyncOperationManager.CreateOperation("st"); var e = new ManualResetEvent(false); op.PostOperationCompleted(o => e.Set(), null); return op.UserSuppliedState + "," + e.WaitOne(5000); }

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
