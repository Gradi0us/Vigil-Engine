// IsBackground đổi ngay sau Start, trước khi luồng kịp gắn vào bộ chạy: số luồng tiền cảnh vẫn phải đúng để chương trình thoát được.
using System; using System.Threading;
class P {
    static void Main() {
        var go = new ManualResetEvent(false); int n = 0;
        for (int i = 0; i < 200; i++) {
            var t = new Thread(() => { go.WaitOne(); Interlocked.Increment(ref n); }); t.Start(); t.IsBackground = true;
            var u = new Thread(() => { go.WaitOne(); Interlocked.Increment(ref n); }) { IsBackground = true }; u.Start(); u.IsBackground = false;
            if (i % 20 == 19) { go.Set(); t.Join(); u.Join(); go.Reset(); }
        }
        for (int i = 0; i < 20; i++) ThreadPool.QueueUserWorkItem(_ => { Thread.CurrentThread.IsBackground = false; Interlocked.Increment(ref n); });
        go.Set(); while (Volatile.Read(ref n) < 420) Thread.Sleep(1);
        Console.WriteLine("xong " + n);
    }
}
