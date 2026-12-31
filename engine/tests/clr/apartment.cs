// manifest: apartment.manifest
// Căn hộ COM của từng loại luồng, và phiên bản Windows theo supportedOS trong manifest.
using System;
using System.Runtime.InteropServices;
using System.Threading;

class Apartment {
    [DllImport("ole32")] static extern int CoGetApartmentType(out int type, out int qualifier);
    [DllImport("ole32")] static extern int CoInitializeEx(IntPtr r, int flags);
    [DllImport("ole32")] static extern void CoUninitialize();

    static void Show(string name) {
        int k, q; int hr = CoGetApartmentType(out k, out q);
        Console.WriteLine("{0}: {1} hr={2:x} loại={3} kèm={4}", name, Thread.CurrentThread.GetApartmentState(), hr, k, q);
    }
    static void Mode(string name, int flags) {
        int hr = CoInitializeEx(IntPtr.Zero, flags); Console.WriteLine("{0}: CoInitializeEx({1}) = {2:x}", name, flags, hr);
        if (hr >= 0) CoUninitialize();
    }
    static void Create(string name) {
        // Shortcut của Windows: tạo được nghĩa là COM đã sẵn sàng trên luồng này
        object o = Activator.CreateInstance(Type.GetTypeFromCLSID(new Guid("00021401-0000-0000-C000-000000000046")));
        Console.WriteLine("{0}: đối tượng COM {1}", name, Marshal.IsComObject(o));
        try { Activator.CreateInstance(Type.GetTypeFromCLSID(new Guid("7E5FE3D9-985F-4908-91F9-000000000000"))); }
        catch (Exception e) { Console.WriteLine("{0}: lớp lạ {1:x}", name, (e.InnerException ?? e).HResult); }
    }
    static void Run(string name, ApartmentState s) {
        Thread t = new Thread(() => { Show(name); Mode(name, 0); Mode(name, 2); Create(name); });
        if (s != ApartmentState.Unknown) t.SetApartmentState(s);
        t.Start(); t.Join();
    }

    [STAThread]
    static void Main() {
        Show("chính"); Create("chính");
        Run("luồng thường", ApartmentState.Unknown);
        Run("luồng MTA", ApartmentState.MTA);
        Run("luồng STA", ApartmentState.STA);
        ManualResetEvent done = new ManualResetEvent(false);
        ThreadPool.QueueUserWorkItem(_ => { Show("bể"); Mode("bể", 2); Create("bể"); done.Set(); });
        done.WaitOne();
        Version v = Environment.OSVersion.Version;
        Console.WriteLine("manifest có Windows 10: {0} {1}", v.Major, v.Build >= 10240);
    }
}
