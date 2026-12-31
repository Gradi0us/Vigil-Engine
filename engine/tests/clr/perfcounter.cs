// Bộ đếm hiệu năng: loại tự tạo, nhiều thực thể, mẫu số trung bình, bộ đếm có sẵn, và lỗi khi không có.
using System; using System.Diagnostics; using System.Linq;
class P {
    static void Try(string n, Action a) { try { a(); Console.WriteLine(n + ": êm"); } catch (Exception e) { Console.WriteLine(n + ": " + e.GetType().Name); } }
    static void Main() {
        var id = Guid.NewGuid().ToString("N"); string c1 = "Đơn " + id, c2 = "Nhiều " + id;
        Console.WriteLine(PerformanceCounterCategory.Exists(c1));
        var d = new CounterCreationDataCollection(); d.Add(new CounterCreationData("tb", "trung bình", PerformanceCounterType.AverageCount64)); d.Add(new CounterCreationData("tb gốc", "", PerformanceCounterType.AverageBase)); d.Add(new CounterCreationData("số", "", PerformanceCounterType.NumberOfItems32));
        PerformanceCounterCategory.Create(c1, "giúp đỡ", PerformanceCounterCategoryType.SingleInstance, d);
        Console.WriteLine(PerformanceCounterCategory.Exists(c1) + " " + PerformanceCounterCategory.CounterExists("số", c1) + " " + PerformanceCounterCategory.CounterExists("khác", c1) + " " + new PerformanceCounterCategory(c1).CategoryHelp);
        var tb = new PerformanceCounter(c1, "tb", false); var goc = new PerformanceCounter(c1, "tb gốc", false); var so = new PerformanceCounter(c1, "số", false);
        var s0 = tb.NextSample(); tb.IncrementBy(30); goc.IncrementBy(4); var s1 = tb.NextSample(); Console.WriteLine(tb.CounterType + " " + (s1.RawValue - s0.RawValue) + "/" + (s1.BaseValue - s0.BaseValue) + " " + CounterSample.Calculate(s0, s1));
        so.RawValue = 7; Console.WriteLine(so.Increment() + " " + so.Decrement() + " " + so.IncrementBy(5) + " " + so.RawValue + " " + so.NextValue());
        Console.WriteLine(string.Join(",", new PerformanceCounterCategory(c1).GetCounters().Select(q => q.CounterName + "=" + q.RawValue).ToArray()));
        var m = new CounterCreationDataCollection(); m.Add(new CounterCreationData("n", "", PerformanceCounterType.NumberOfItems64)); PerformanceCounterCategory.Create(c2, "", PerformanceCounterCategoryType.MultiInstance, m);
        var x = new PerformanceCounter(c2, "n", "x", false); var y = new PerformanceCounter(c2, "n", "y", false); x.RawValue = 1L << 40; y.Increment(); Console.WriteLine(x.RawValue + " " + y.RawValue + " " + string.Join(",", new PerformanceCounterCategory(c2).GetInstanceNames().OrderBy(q => q).ToArray()) + " " + PerformanceCounterCategory.InstanceExists("x", c2) + " " + PerformanceCounterCategory.InstanceExists("z", c2));
        Try("tạo lại", () => PerformanceCounterCategory.Create(c1, "", PerformanceCounterCategoryType.SingleInstance, d));
        Try("xoá", () => PerformanceCounterCategory.Delete(c1)); Try("xoá nữa", () => PerformanceCounterCategory.Delete(c1)); Console.WriteLine(PerformanceCounterCategory.Exists(c1));
        Try("không có loại", () => new PerformanceCounter("Không có " + id, "a").NextValue()); Try("không có bộ đếm", () => new PerformanceCounter(c2, "a", "x").NextValue());
        var me = Process.GetCurrentProcess().ProcessName; Console.WriteLine(new PerformanceCounter("Process", "Working Set", me).NextValue() > 1e6); Console.WriteLine(new PerformanceCounter("Memory", "Available MBytes").NextValue() > 1); Console.WriteLine(PerformanceCounterCategory.InstanceExists(me, "Process"));
        var cats = PerformanceCounterCategory.GetCategories().Select(q => q.CategoryName).ToArray(); Console.WriteLine(cats.Contains("Processor") + " " + cats.Contains(c2) + " " + cats.Contains(c1));
        var q0 = new PerformanceCounter("ASP.NET", "Requests Queued", false); q0.Increment(); q0.Increment(); q0.Decrement(); Console.WriteLine(q0.RawValue);
    }
}
