// Quyền trên đối tượng nhân: DACL đặt cho semaphore, mutex, event đọc lại đúng như đã đặt và chặn việc mở lại theo tên; đóng hết thì tên lại tạo được.
using System; using System.Security.AccessControl; using System.Security.Principal; using System.Threading;
class P {
    static void W(object o) { Console.WriteLine(o); }
    static string X(Func<object> a) { try { return "" + a(); } catch (Exception e) { return e.GetType().Name; } }
    static int N(CommonObjectSecurity s) { return s.GetAccessRules(true, false, typeof(SecurityIdentifier)).Count; }
    static void Main() {
        var me = new SecurityIdentifier(WellKnownSidType.WorldSid, null); bool fresh;
        using (var s = new Semaphore(1, 5, "vigil_quyen_s", out fresh)) {
            W(fresh); var q = s.GetAccessControl(); W(N(q) > 0); foreach (SemaphoreAccessRule r in q.GetAccessRules(true, false, typeof(SecurityIdentifier))) q.RemoveAccessRuleSpecific(r); s.SetAccessControl(q); W(N(s.GetAccessControl()));
            W(X(() => { using (var o = Semaphore.OpenExisting("vigil_quyen_s")) return "mở được"; }));
            q = s.GetAccessControl(); q.AddAccessRule(new SemaphoreAccessRule(me, SemaphoreRights.FullControl, AccessControlType.Allow)); s.SetAccessControl(q); W(N(s.GetAccessControl())); W(X(() => { using (var o = Semaphore.OpenExisting("vigil_quyen_s")) return o.WaitOne(0); })); s.Release();
        }
        using (var s = new Semaphore(1, 5, "vigil_quyen_s", out fresh)) W(fresh + " " + (N(s.GetAccessControl()) > 0));
        using (var m = new Mutex(false, "vigil_quyen_m")) {
            var q = m.GetAccessControl(); foreach (MutexAccessRule r in q.GetAccessRules(true, false, typeof(SecurityIdentifier))) q.RemoveAccessRuleSpecific(r); q.AddAccessRule(new MutexAccessRule(me, MutexRights.Modify | MutexRights.Synchronize, AccessControlType.Allow)); m.SetAccessControl(q);
            W(X(() => { using (var o = Mutex.OpenExisting("vigil_quyen_m")) return "mở được"; })); W(X(() => { using (var o = Mutex.OpenExisting("vigil_quyen_m", MutexRights.FullControl)) return "mở được"; })); W(m.WaitOne(0)); m.ReleaseMutex();
        }
        using (var e = new EventWaitHandle(false, EventResetMode.ManualReset, "vigil_quyen_e")) {
            var q = new EventWaitHandleSecurity(); q.AddAccessRule(new EventWaitHandleAccessRule(me, EventWaitHandleRights.Synchronize, AccessControlType.Allow)); e.SetAccessControl(q); W(N(e.GetAccessControl()));
            W(X(() => { using (var o = EventWaitHandle.OpenExisting("vigil_quyen_e", EventWaitHandleRights.Synchronize)) return o.WaitOne(0); })); W(X(() => { using (var o = EventWaitHandle.OpenExisting("vigil_quyen_e")) return "mở được"; }));
        }
    }
}
