// Đối chiếu với Windows thật: chỉ in sự thật, không tự chấm đúng sai. Chạy cùng một EXE trên Windows và trên engine rồi so từng dòng
// (tools/so_that.py). Mỗi dòng: nhóm.hàm(tham số) = giá trị | mã lỗi | đầu ra.
// Chỉ dùng thứ không đổi theo máy: không in đường dẫn, tên người dùng, tên máy, giờ, địa chỉ. Không ghi tệp hay registry.
#define _WIN32_WINNT 0x0A00
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

WINBASEAPI HRESULT WINAPI SetThreadDescription(HANDLE, PCWSTR); WINBASEAPI HRESULT WINAPI GetThreadDescription(HANDLE, PWSTR *);
#define UNSET 0xBEEF
#define R(name, expr) do { SetLastError(UNSET); long long r_ = (long long)(expr); DWORD e_ = GetLastError(); \
    if (e_ == UNSET) printf("%s = %lld | -", name, r_); else printf("%s = %lld | %lu", name, r_, e_); tail(); } while (0)
// chỉ quan tâm được hay không (giá trị trả về là handle hay con trỏ)
#define B(name, expr) R(name, (expr) != 0)
static char extra[1024];
static void tail(void) { if (extra[0]) printf(" | %s", extra); putchar('\n'); extra[0] = 0; }
static void hex(const char *name, const void *p, size_t n) { printf("%s :", name); for (size_t i = 0; i < n; i++) printf(" %02x", ((const unsigned char *)p)[i]); putchar('\n'); }
static void wide(const char *name, const WCHAR *s, int n) { printf("%s :", name); for (int i = 0; i < n; i++) printf(" %04x", s[i]); putchar('\n'); }

// Mỗi nhãn có cả tham số và thao tác để đối chiếu từng bước độc lập.
#define FACT(fmt, key, expr) do { char label_[128]; snprintf(label_, sizeof label_, fmt, key); R(label_, expr); } while (0)
static void event_rights(void) {
    static const DWORD rights[] = { 0, SYNCHRONIZE, EVENT_MODIFY_STATE, SYNCHRONIZE | EVENT_MODIFY_STATE };
    HANDLE proc = GetCurrentProcess();
    for (unsigned i = 0; i < sizeof rights / sizeof *rights; i++) {
        DWORD mask = rights[i], flags = 0;
        HANDLE src = CreateEventW(NULL, TRUE, FALSE, NULL), copy = NULL, again = NULL;
        FACT("handle.duplicate(%lx)", mask, DuplicateHandle(proc, src, proc, &copy, mask, TRUE, 0));
        FACT("handle.inherit(%lx)", mask, GetHandleInformation(copy, &flags) ? (int)flags : -1);
        FACT("handle.set(%lx)", mask, SetEvent(copy));
        FACT("handle.source after set(%lx)", mask, WaitForSingleObject(src, 0));
        SetEvent(src);
        FACT("handle.wait(%lx)", mask, (int)WaitForSingleObject(copy, 0));
        FACT("handle.same access(%lx)", mask, DuplicateHandle(proc, copy, proc, &again, 0, FALSE, DUPLICATE_SAME_ACCESS));
        FACT("handle.reset copy(%lx)", mask, ResetEvent(again));
        FACT("handle.source after reset(%lx)", mask, WaitForSingleObject(src, 0));
        if (again) CloseHandle(again);
        if (copy) CloseHandle(copy);
        if (src) CloseHandle(src);
    }
}
static void t_handles(void) {
    event_rights();
    HANDLE bad = (HANDLE)(INT_PTR)0x7ffc; DWORD n = 0; char b[16];
    R("handle.CloseHandle(NULL)", CloseHandle(NULL)); R("handle.CloseHandle(bad)", CloseHandle(bad));
    R("handle.WaitForSingleObject(bad)", WaitForSingleObject(bad, 0)); R("handle.WaitForSingleObject(NULL)", WaitForSingleObject(NULL, 0));
    R("handle.SetEvent(bad)", SetEvent(bad)); R("handle.ReleaseMutex(bad)", ReleaseMutex(bad));
    R("handle.ReadFile(bad)", ReadFile(bad, b, 1, &n, NULL)); R("handle.WriteFile(bad)", WriteFile(bad, b, 1, &n, NULL));
    R("handle.GetFileType(bad)", GetFileType(bad)); R("handle.GetFileSize(bad)", (int)GetFileSize(bad, NULL));
    R("handle.GetHandleInformation(bad)", GetHandleInformation(bad, &n)); R("handle.GetExitCodeThread(bad)", GetExitCodeThread(bad, &n));
    HANDLE e = CreateEventA(NULL, TRUE, FALSE, NULL), d = NULL;
    R("handle.ReleaseMutex(event)", ReleaseMutex(e)); R("handle.ReleaseSemaphore(event)", ReleaseSemaphore(e, 1, NULL)); R("handle.ReadFile(event)", ReadFile(e, b, 1, &n, NULL));
    R("handle.GetHandleInformation(event)", GetHandleInformation(e, &n) ? (int)n : -1);
    R("handle.SetHandleInformation(protect)", SetHandleInformation(e, HANDLE_FLAG_PROTECT_FROM_CLOSE, HANDLE_FLAG_PROTECT_FROM_CLOSE)); R("handle.CloseHandle(protected)", CloseHandle(e));
    SetHandleInformation(e, HANDLE_FLAG_PROTECT_FROM_CLOSE, 0);
    R("handle.DuplicateHandle(synchronize)", DuplicateHandle(GetCurrentProcess(), e, GetCurrentProcess(), &d, SYNCHRONIZE, FALSE, 0)); R("handle.SetEvent(no right)", SetEvent(d)); R("handle.Wait(synchronize)", WaitForSingleObject(d, 0));
    CloseHandle(d); CloseHandle(e); R("handle.SetEvent(closed)", SetEvent(e));
}
static void CALLBACK apc_cb(void *p, DWORD lo, DWORD hi) { (void)lo; (void)hi; ++*(volatile int *)p; }
static DWORD WINAPI nop(void *p) { return (DWORD)(INT_PTR)p; }
static void sync_transitions(void) {
    for (DWORD flags = 0; flags < 4; flags++) {
        HANDLE e = CreateEventExW(NULL, NULL, flags, EVENT_ALL_ACCESS);
        FACT("sync.event initial(%lu)", flags, WaitForSingleObjectEx(e, 0, FALSE));
        FACT("sync.event second(%lu)", flags, WaitForSingleObject(e, 0));
        FACT("sync.event set(%lu)", flags, SetEvent(e));
        FACT("sync.event set twice(%lu)", flags, SetEvent(e));
        FACT("sync.event consume(%lu)", flags, WaitForSingleObject(e, 0));
        FACT("sync.event after consume(%lu)", flags, WaitForSingleObject(e, 0));
        FACT("sync.event reset(%lu)", flags, ResetEvent(e));
        FACT("sync.event after reset(%lu)", flags, WaitForSingleObject(e, 0));
        if (e) CloseHandle(e);
    }
    for (int initial = 0; initial <= 3; initial++) {
        LONG before = -1;
        HANDLE sem = CreateSemaphoreW(NULL, initial, 3, NULL);
        HANDLE event = CreateEventW(NULL, FALSE, FALSE, NULL);
        HANDLE pair[] = { sem, event };
        FACT("sync.sem wait all blocked(%d)", initial, WaitForMultipleObjects(2, pair, TRUE, 0));
        FACT("sync.sem release(%d)", initial, ReleaseSemaphore(sem, 1, &before));
        printf("sync.sem previous(%d) = %ld\n", initial, before);
        SetEvent(event);
        FACT("sync.sem wait all ready(%d)", initial, WaitForMultipleObjects(2, pair, TRUE, 0));
        FACT("sync.sem wait any(%d)", initial, WaitForMultipleObjects(2, pair, FALSE, 0));
        FACT("sync.sem remaining(%d)", initial, WaitForSingleObject(sem, 0));
        if (sem) CloseHandle(sem);
        if (event) CloseHandle(event);
    }
    for (unsigned width = 1; width <= 8; width *= 2) {
        ULONGLONG value = 1, match = 1, other = 2;
        FACT("sync.address differs(%u)", width, WaitOnAddress(&value, &other, width, 0));
        FACT("sync.address equal(%u)", width, WaitOnAddress(&value, &match, width, 0));
    }
    HANDLE mutex = CreateMutexW(NULL, TRUE, NULL);
    R("sync.mutex recurse", WaitForSingleObject(mutex, 0));
    R("sync.mutex release nested", ReleaseMutex(mutex));
    R("sync.mutex release owner", ReleaseMutex(mutex));
    R("sync.mutex release extra", ReleaseMutex(mutex));
    if (mutex) CloseHandle(mutex);
}
static void t_sync(void) {
    sync_transitions();
    HANDLE h, g; LONG prev = 77; LARGE_INTEGER due; volatile int fired = 0; HANDLE many[65];
    R("sync.CreateSemaphore(5,3)", CreateSemaphoreA(NULL, 5, 3, NULL)); R("sync.CreateSemaphore(0,0)", CreateSemaphoreA(NULL, 0, 0, NULL)); R("sync.CreateSemaphore(-1,3)", CreateSemaphoreA(NULL, -1, 3, NULL));
    h = CreateSemaphoreA(NULL, 1, 2, NULL); R("sync.ReleaseSemaphore(over)", ReleaseSemaphore(h, 2, &prev)); printf("sync.prev = %ld\n", prev); R("sync.ReleaseSemaphore(0)", ReleaseSemaphore(h, 0, &prev)); R("sync.ReleaseSemaphore(-1)", ReleaseSemaphore(h, -1, &prev)); R("sync.ReleaseSemaphore(1)", ReleaseSemaphore(h, 1, &prev)); printf("sync.prev = %ld\n", prev); CloseHandle(h);
    h = CreateMutexA(NULL, FALSE, NULL); R("sync.ReleaseMutex(not owner)", ReleaseMutex(h)); CloseHandle(h);
    B("sync.CreateEvent(named)", h = CreateEventA(NULL, FALSE, FALSE, "Local\\VigilThat")); B("sync.CreateEvent(exists)", g = CreateEventA(NULL, FALSE, FALSE, "Local\\VigilThat")); CloseHandle(g);
    B("sync.CreateMutex(name is event)", CreateMutexA(NULL, FALSE, "Local\\VigilThat")); B("sync.OpenEvent(missing)", OpenEventA(EVENT_ALL_ACCESS, FALSE, "Local\\VigilThatKhong")); B("sync.OpenMutex(name is event)", OpenMutexA(MUTEX_ALL_ACCESS, FALSE, "Local\\VigilThat"));
    B("sync.CreateEvent(bad name)", CreateEventA(NULL, FALSE, FALSE, "Vigil\\khong\\co")); B("sync.CreateEvent(case)", g = CreateEventA(NULL, FALSE, FALSE, "Local\\VIGILTHAT")); CloseHandle(g); CloseHandle(h);
    for (int i = 0; i < 65; i++) many[i] = CreateEventA(NULL, TRUE, i == 3 || i == 5, NULL);
    R("sync.WaitMultiple(0)", (int)WaitForMultipleObjects(0, many, FALSE, 0)); R("sync.WaitMultiple(65)", (int)WaitForMultipleObjects(65, many, FALSE, 0)); R("sync.WaitMultiple(any)", (int)WaitForMultipleObjects(64, many, FALSE, 0)); R("sync.WaitMultiple(all)", (int)WaitForMultipleObjects(64, many, TRUE, 0));
    CloseHandle(many[1]); many[1] = many[0]; R("sync.WaitMultiple(all, twice the same)", (int)WaitForMultipleObjects(2, many, TRUE, 0)); R("sync.WaitMultiple(any, twice the same)", (int)WaitForMultipleObjects(2, many, FALSE, 0));
    R("sync.SignalObjectAndWait(event)", (int)SignalObjectAndWait(many[0], many[0], 0, FALSE)); R("sync.PulseEvent", PulseEvent(many[0])); R("sync.Wait(after pulse)", (int)WaitForSingleObject(many[0], 0));
    CloseHandle(many[0]);
    for (int i = 2; i < 65; i++) CloseHandle(many[i]);
    due.QuadPart = -10000;
    h = CreateWaitableTimerExW(NULL, NULL, 0, TIMER_ALL_ACCESS); R("sync.SetWaitableTimer(apc)", SetWaitableTimer(h, &due, 0, apc_cb, (void *)&fired, FALSE)); R("sync.SleepEx(timer apc)", SleepEx(500, TRUE)); printf("sync.fired = %d\n", fired); R("sync.SetWaitableTimer(period -1)", SetWaitableTimer(h, &due, -1, NULL, NULL, FALSE)); R("sync.CancelWaitableTimer(idle)", CancelWaitableTimer(h)); CloseHandle(h);
    fired = 0; h = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS); R("sync.SetWaitableTimer(high resolution, apc)", SetWaitableTimer(h, &due, 0, apc_cb, (void *)&fired, FALSE)); R("sync.SleepEx(high resolution apc)", SleepEx(200, TRUE)); printf("sync.fired = %d\n", fired); CloseHandle(h);
    B("sync.CreateWaitableTimerEx(bad flags)", CreateWaitableTimerExW(NULL, NULL, 0x80, TIMER_ALL_ACCESS));
    LONG v = 1, z = 1; R("sync.WaitOnAddress(timeout)", WaitOnAddress(&v, &z, 4, 1)); z = 2; R("sync.WaitOnAddress(differs)", WaitOnAddress(&v, &z, 4, 1)); R("sync.WaitOnAddress(size 3)", WaitOnAddress(&v, &z, 3, 1));
    SRWLOCK s = SRWLOCK_INIT; CONDITION_VARIABLE cv = CONDITION_VARIABLE_INIT; R("sync.TryAcquireSRW", TryAcquireSRWLockExclusive(&s)); R("sync.TryAcquireSRW(again)", TryAcquireSRWLockExclusive(&s)); R("sync.TryAcquireSRWShared(owned)", TryAcquireSRWLockShared(&s)); R("sync.SleepConditionVariableSRW", SleepConditionVariableSRW(&cv, &s, 1, 0)); hex("sync.SRW owned", &s, 8); ReleaseSRWLockExclusive(&s); AcquireSRWLockShared(&s); AcquireSRWLockShared(&s); hex("sync.SRW two shared", &s, 8); ReleaseSRWLockShared(&s); ReleaseSRWLockShared(&s);
    INIT_ONCE o = INIT_ONCE_STATIC_INIT; BOOL pend = 9; void *ctx = (void *)1; R("sync.InitOnceBeginInitialize", InitOnceBeginInitialize(&o, 0, &pend, &ctx)); printf("sync.pending = %d\n", pend); R("sync.InitOnceComplete", InitOnceComplete(&o, 0, (void *)16)); R("sync.InitOnceBegin(again)", InitOnceBeginInitialize(&o, 0, &pend, &ctx)); printf("sync.pending = %d, ctx = %d\n", pend, (int)(INT_PTR)ctx); R("sync.InitOnceComplete(again)", InitOnceComplete(&o, 0, NULL)); R("sync.InitOnceBegin(check only)", InitOnceBeginInitialize(&(INIT_ONCE)INIT_ONCE_STATIC_INIT, INIT_ONCE_CHECK_ONLY, &pend, NULL));
}
static void thread_storage(void) {
    DWORD tls = TlsAlloc(), fls = FlsAlloc(NULL);
    int token = 0;
    R("thread.TlsGetValue(fresh)", TlsGetValue(tls) == NULL);
    R("thread.TlsSetValue(token)", TlsSetValue(tls, &token));
    R("thread.TlsGetValue(token)", TlsGetValue(tls) == &token);
    R("thread.FlsGetValue(fresh)", FlsGetValue(fls) == NULL);
    R("thread.FlsSetValue(token)", FlsSetValue(fls, &token));
    R("thread.FlsGetValue(token)", FlsGetValue(fls) == &token);
    R("thread.TlsSetValue(clear)", TlsSetValue(tls, NULL));
    R("thread.TlsGetValue(clear)", TlsGetValue(tls) == NULL);
    R("thread.FlsGetValue(after TLS clear)", FlsGetValue(fls) == &token);
    R("thread.FlsSetValue(clear)", FlsSetValue(fls, NULL));
    R("thread.FlsGetValue(clear)", FlsGetValue(fls) == NULL);
    R("thread.TlsFree(valid)", TlsFree(tls));
    R("thread.FlsFree(valid)", FlsFree(fls));
    HANDLE me = GetCurrentThread();
    R("thread.GetThreadId(self)", GetThreadId(me) == GetCurrentThreadId());
    R("thread.GetProcessIdOfThread(self)", GetProcessIdOfThread(me) == GetCurrentProcessId());
    R("thread.wait self", WaitForSingleObject(me, 0));
    R("thread.wait process", WaitForSingleObject(GetCurrentProcess(), 0));
}
static void t_threads(void) {
    thread_storage();
    DWORD id = 0, c = 0; HANDLE h = CreateThread(NULL, 0, nop, (void *)7, CREATE_SUSPENDED, &id);
    R("thread.GetExitCodeThread(alive)", GetExitCodeThread(h, &c) ? (int)c : -1); R("thread.SuspendThread", (int)SuspendThread(h)); R("thread.ResumeThread", (int)ResumeThread(h)); R("thread.ResumeThread", (int)ResumeThread(h)); WaitForSingleObject(h, 5000); R("thread.ResumeThread(ended)", (int)ResumeThread(h)); R("thread.GetExitCodeThread(ended)", GetExitCodeThread(h, &c) ? (int)c : -1); R("thread.SuspendThread(ended)", (int)SuspendThread(h)); R("thread.TerminateThread(ended)", TerminateThread(h, 3)); R("thread.QueueUserAPC(ended)", QueueUserAPC((PAPCFUNC)(void *)nop, h, 0)); R("thread.GetThreadPriority(ended)", GetThreadPriority(h));
    CloseHandle(h); h = GetCurrentThread();
    static const int prio[] = { -15, -3, -2, -1, 0, 1, 2, 3, 15, 16, 100 }; for (unsigned i = 0; i < sizeof prio / sizeof *prio; i++) { char t[64]; snprintf(t, sizeof t, "thread.SetThreadPriority(%d)", prio[i]); R(t, SetThreadPriority(h, prio[i])); printf("thread.priority = %d\n", GetThreadPriority(h)); } SetThreadPriority(h, 0);
    R("thread.SetThreadAffinityMask(0)", SetThreadAffinityMask(h, 0)); R("thread.TlsGetValue(ok)", (INT_PTR)TlsGetValue(TlsAlloc())); R("thread.TlsGetValue(5000)", (INT_PTR)TlsGetValue(5000)); R("thread.TlsSetValue(5000)", TlsSetValue(5000, NULL)); R("thread.TlsFree(5000)", TlsFree(5000)); R("thread.FlsFree(5000)", FlsFree(5000)); R("thread.FlsGetValue(0)", (INT_PTR)FlsGetValue(0));
    WCHAR *s = NULL; R("thread.SetThreadDescription", SetThreadDescription(h, L"vigil")); R("thread.GetThreadDescription", GetThreadDescription(h, &s)); if (s) { wide("thread.description", s, (int)wcslen(s)); LocalFree(s); }
    B("thread.OpenThread(0)", OpenThread(THREAD_ALL_ACCESS, FALSE, 0)); B("thread.OpenProcess(0)", OpenProcess(PROCESS_ALL_ACCESS, FALSE, 0)); B("thread.OpenProcess(3)", OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, 0x7ffffff0));
    R("thread.GetPriorityClass", GetPriorityClass(GetCurrentProcess())); R("thread.SleepEx(0)", SleepEx(0, FALSE)); R("thread.GetProcessVersion", GetProcessVersion(0) != 0);
}
static void page_transitions(void) {
    static const DWORD protections[] = { PAGE_NOACCESS, PAGE_READONLY, PAGE_READWRITE, PAGE_READWRITE | PAGE_GUARD };
    for (unsigned i = 0; i < sizeof protections / sizeof *protections; i++) {
        DWORD prot = protections[i], old = 0;
        MEMORY_BASIC_INFORMATION info = { 0 };
        char *base = VirtualAlloc(NULL, 3 * 4096, MEM_RESERVE, PAGE_READWRITE);
        if (!base) continue;
        char *middle = base + 4096;
        FACT("mem.commit page(%lx)", prot, VirtualAlloc(middle, 1, MEM_COMMIT, prot) == middle);
        FACT("mem.query page(%lx)", prot, VirtualQuery(middle + 3, &info, sizeof info));
        printf("mem.protection(%lx) = %lx\n", prot, info.Protect);
        printf("mem.page state(%lx) = %lx\n", prot, info.State);
        printf("mem.page size(%lx) = %llu\n", prot, (unsigned long long)info.RegionSize);
        FACT("mem.reprotect page(%lx)", prot, VirtualProtect(middle, 1, PAGE_READWRITE, &old));
        printf("mem.previous protection(%lx) = %lx\n", prot, old);
        FACT("mem.decommit page(%lx)", prot, VirtualFree(middle, 1, MEM_DECOMMIT));
        FACT("mem.query released page(%lx)", prot, VirtualQuery(middle, &info, sizeof info) && info.State == MEM_RESERVE);
        FACT("mem.release pages(%lx)", prot, VirtualFree(base, 0, MEM_RELEASE));
    }
}
static void heap_blocks(void) {
    static const unsigned sizes[] = { 1, 15, 16, 17, 255, 4096, 65537 };
    HANDLE heap = GetProcessHeap();
    for (unsigned i = 0; i < sizeof sizes / sizeof *sizes; i++) {
        unsigned size = sizes[i];
        unsigned char *block = HeapAlloc(heap, HEAP_ZERO_MEMORY, size);
        if (!block) continue;
        FACT("heap.request size(%u)", size, HeapSize(heap, 0, block));
        printf("heap.zero ends(%u) = %d\n", size, !block[0] && !block[size - 1]);
        block[0] = 42;
        unsigned char *grown = HeapReAlloc(heap, HEAP_ZERO_MEMORY, block, size + 31);
        if (grown) {
            block = grown;
            FACT("heap.grown size(%u)", size, HeapSize(heap, 0, block));
            printf("heap.kept data(%u) = %d\n", size, block[0] == 42);
            printf("heap.zero tail(%u) = %d\n", size, !block[size] && !block[size + 30]);
        }
        FACT("heap.free block(%u)", size, HeapFree(heap, 0, block));
    }
}
static void t_memory(void) {
    page_transitions();
    heap_blocks();
    MEMORY_BASIC_INFORMATION m; DWORD old = 0; SYSTEM_INFO si; GetSystemInfo(&si);
    printf("mem.page %lu, granularity %lu, min %llx, max %llx, arch %u\n", si.dwPageSize, si.dwAllocationGranularity, (unsigned long long)(ULONG_PTR)si.lpMinimumApplicationAddress, (unsigned long long)(ULONG_PTR)si.lpMaximumApplicationAddress, si.wProcessorArchitecture);
    char *p = VirtualAlloc(NULL, 0x30000, MEM_RESERVE, PAGE_READWRITE); B("mem.reserve", p); printf("mem.aligned = %d\n", ((ULONG_PTR)p & 0xffff) == 0);
    B("mem.VirtualAlloc(0)", VirtualAlloc(NULL, 0, MEM_COMMIT, PAGE_READWRITE)); B("mem.VirtualAlloc(protect 0)", VirtualAlloc(NULL, 4096, MEM_COMMIT, 0)); B("mem.VirtualAlloc(type 0)", VirtualAlloc(NULL, 4096, 0, PAGE_READWRITE)); B("mem.VirtualAlloc(writecopy)", VirtualAlloc(NULL, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_WRITECOPY)); B("mem.VirtualAlloc(too large)", VirtualAlloc(NULL, 0x7fffffffffffull, MEM_RESERVE, PAGE_READWRITE));
    B("mem.commit(middle)", VirtualAlloc(p + 0x1010, 0x1000, MEM_COMMIT, PAGE_READONLY)); B("mem.reserve(again)", VirtualAlloc(p, 0x1000, MEM_RESERVE, PAGE_READWRITE)); B("mem.commit(past end)", VirtualAlloc(p + 0x2f000, 0x2000, MEM_COMMIT, PAGE_READWRITE));
    static const int at[] = { 0, 0x1000, 0x2fff, 0x3000 }; for (int i = 0; i < 4; i++) { SetLastError(UNSET); SIZE_T n = VirtualQuery(p + at[i], &m, sizeof m); printf("mem.VirtualQuery(+%x) = %d: base +%llx, alloc +%llx, protect %lx/%lx, size %llx, state %lx, type %lx\n", at[i], (int)n, (unsigned long long)((char *)m.BaseAddress - p), (unsigned long long)((char *)m.AllocationBase - p), m.AllocationProtect, m.Protect, (unsigned long long)m.RegionSize, m.State, m.Type); }
    R("mem.VirtualProtect(reserved)", VirtualProtect(p, 0x1000, PAGE_READWRITE, &old)); R("mem.VirtualProtect(across)", VirtualProtect(p + 0x1000, 0x3000, PAGE_READWRITE, &old)); R("mem.VirtualProtect(ok)", VirtualProtect(p + 0x1000, 0x1000, PAGE_EXECUTE_READ, &old)); printf("mem.old = %lx\n", old); R("mem.VirtualProtect(bad)", VirtualProtect(p + 0x1000, 0x1000, 3, &old)); R("mem.VirtualProtect(no old)", VirtualProtect(p + 0x1000, 0x1000, PAGE_READWRITE, NULL));
    R("mem.VirtualFree(decommit 0)", VirtualFree(p + 0x1000, 0, MEM_DECOMMIT)); R("mem.VirtualFree(release sized)", VirtualFree(p, 0x30000, MEM_RELEASE)); R("mem.VirtualFree(release middle)", VirtualFree(p + 0x10000, 0, MEM_RELEASE)); R("mem.VirtualFree(both)", VirtualFree(p, 0, MEM_RELEASE | MEM_DECOMMIT)); R("mem.VirtualFree(release)", VirtualFree(p, 0, MEM_RELEASE)); R("mem.VirtualFree(twice)", VirtualFree(p, 0, MEM_RELEASE)); R("mem.VirtualFree(NULL)", VirtualFree(NULL, 0, MEM_RELEASE));
    R("mem.VirtualLock(NULL)", VirtualLock(NULL, 4096)); SetLastError(UNSET); R("mem.VirtualQuery(kernel)", VirtualQuery((void *)0xffff800000000000ull, &m, sizeof m)); R("mem.VirtualQuery(short)", VirtualQuery(&m, &m, 8));
    R("mem.ReadProcessMemory(NULL)", ReadProcessMemory(GetCurrentProcess(), NULL, &old, 4, NULL)); R("mem.IsBadReadPtr(NULL)", IsBadReadPtr(NULL, 1)); R("mem.IsBadReadPtr(NULL,0)", IsBadReadPtr(NULL, 0));
    HANDLE f = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 0x5000, NULL); B("mem.CreateFileMapping", f); B("mem.CreateFileMapping(0)", CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 0, NULL)); B("mem.CreateFileMapping(protect 0)", CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, 0, 0, 4096, NULL));
    B("mem.MapViewOfFile(offset 4096)", MapViewOfFile(f, FILE_MAP_WRITE, 0, 0x1000, 0)); B("mem.MapViewOfFile(too large)", MapViewOfFile(f, FILE_MAP_WRITE, 0, 0, 0x6000)); B("mem.MapViewOfFile(past end)", MapViewOfFile(f, FILE_MAP_WRITE, 0, 0x10000, 0)); char *v = MapViewOfFile(f, FILE_MAP_WRITE, 0, 0, 0);
    if (v) { VirtualQuery(v, &m, sizeof m); printf("mem.view: protect %lx, size %llx, state %lx, type %lx\n", m.Protect, (unsigned long long)m.RegionSize, m.State, m.Type); R("mem.VirtualFree(view)", VirtualFree(v, 0, MEM_RELEASE)); R("mem.UnmapViewOfFile(+10)", UnmapViewOfFile(v + 0x10)); R("mem.UnmapViewOfFile(again)", UnmapViewOfFile(v)); } CloseHandle(f);
    HANDLE hp = HeapCreate(0, 0, 0); void *a = HeapAlloc(hp, 0, 100); R("heap.HeapSize", HeapSize(hp, 0, a)); R("heap.HeapSize(0)", HeapSize(hp, 0, HeapAlloc(hp, 0, 0))); R("heap.HeapValidate", HeapValidate(hp, 0, a)); B("heap.HeapReAlloc(in place, large)", HeapReAlloc(hp, HEAP_REALLOC_IN_PLACE_ONLY, a, 1 << 22)); B("heap.HeapReAlloc(NULL)", HeapReAlloc(hp, 0, NULL, 10)); B("heap.HeapAlloc(too large)", HeapAlloc(hp, 0, (SIZE_T)1 << 50)); R("heap.HeapFree(NULL)", HeapFree(hp, 0, NULL)); R("heap.HeapDestroy", HeapDestroy(hp)); R("heap.HeapDestroy(process)", HeapDestroy(GetProcessHeap()));
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, 20); R("heap.GlobalSize", GlobalSize(g)); R("heap.GlobalFlags", GlobalFlags(g)); B("heap.GlobalLock", GlobalLock(g)); R("heap.GlobalFlags(locked)", GlobalFlags(g)); R("heap.GlobalUnlock", GlobalUnlock(g)); R("heap.GlobalUnlock(again)", GlobalUnlock(g)); B("heap.GlobalFree", GlobalFree(g)); R("heap.GlobalSize(NULL)", GlobalSize(NULL)); R("heap.LocalSize(NULL)", LocalSize(NULL));
}
static void more_files(void) {
    static const WCHAR *const paths[] = {
        L"C:\\", L"C:\\foo\\.", L"C:\\foo\\..", L"C:\\foo\\..\\", L"C:\\foo\\..\\..\\bar",
        L"C:\\a.\\b", L"C:\\a..\\b", L"C:\\a \\b. ", L"C:/foo//bar/", L"C:\\a\\...\\x",
        L"C:\\a\\NUL", L"C:\\a\\CON", L"C:\\a\\nul.log", L"C:\\a\\file:stream",
        L"\\\\srv\\share\\a\\..\\x", L"\\\\?\\C:\\a\\.\\x", L"\\\\.\\C:\\a\\..\\x"
    };
    char label[96]; WCHAR out[128];
    for (unsigned i = 0; i < sizeof paths / sizeof *paths; i++) {
        WCHAR *part = NULL;
        DWORD n = GetFullPathNameW(paths[i], 128, out, &part);
        printf("path.fullW(%u) = %lu, part %ld\n", i, n, n && n < 128 && part ? (long)(part - out) : -1L);
        snprintf(label, sizeof label, "path.requiredW(%u)", i);
        R(label, GetFullPathNameW(paths[i], 0, NULL, NULL));
    }
    WIN32_FILE_ATTRIBUTE_DATA data;
    R("file.attributesW(root)", GetFileAttributesExW(L"C:\\", GetFileExInfoStandard, &data));
    R("file.attributesW(bad level)", GetFileAttributesExW(L"C:\\", (GET_FILEEX_INFO_LEVELS)9, &data));
    R("file.attributesW(invalid)", GetFileAttributesExW(L"C:\\a|b", GetFileExInfoStandard, &data));
    R("file.attributesW(device)", GetFileAttributesExW(L"NUL", GetFileExInfoStandard, &data));
    HANDLE h = CreateFileW(L"C:\\Windows\\System32\\kernel32.dll", GENERIC_READ,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        BYTE info[128]; DWORD read = 0; LARGE_INTEGER pos = { 0 };
        R("file.readW(zero)", ReadFile(h, info, 0, &read, NULL));
        R("file.readW(header)", ReadFile(h, info, 2, &read, NULL));
        printf("file.header = %lu %d\n", read, read == 2 && info[0] == 'M' && info[1] == 'Z');
        R("file.positionW", SetFilePointerEx(h, pos, &pos, FILE_CURRENT));
        printf("file.offset = %lld\n", (long long)pos.QuadPart);
        static const FILE_INFO_BY_HANDLE_CLASS cls[] = { FileBasicInfo, FileStandardInfo, FileNameInfo, FileAttributeTagInfo };
        for (unsigned i = 0; i < sizeof cls / sizeof *cls; i++) {
            snprintf(label, sizeof label, "file.info(%d,1)", (int)cls[i]);
            R(label, GetFileInformationByHandleEx(h, cls[i], info, 1));
            snprintf(label, sizeof label, "file.info(%d,128)", (int)cls[i]);
            R(label, GetFileInformationByHandleEx(h, cls[i], info, sizeof info));
        }
        CloseHandle(h);
    }
    HANDLE rd, wr;
    if (CreatePipe(&rd, &wr, NULL, 0)) {
        DWORD count = 0; LARGE_INTEGER zero = { 0 };
        R("pipe.peek(empty)", PeekNamedPipe(rd, NULL, 0, NULL, &count, NULL));
        R("pipe.peek(write end)", PeekNamedPipe(wr, NULL, 0, NULL, &count, NULL));
        R("pipe.position(current)", SetFilePointerEx(rd, zero, NULL, FILE_CURRENT));
        R("pipe.position(end)", SetFilePointerEx(rd, zero, NULL, FILE_END));
        R("pipe.size", GetFileSizeEx(rd, &zero));
        CloseHandle(wr); CloseHandle(rd);
    }
    static const DWORD caps[] = { 0, 1, 4, 5, 6, 12 };
    for (unsigned i = 0; i < sizeof caps / sizeof *caps; i++) {
        char buf[16];
        snprintf(label, sizeof label, "env.literalA(%lu)", caps[i]);
        R(label, ExpandEnvironmentStringsA("game", buf, caps[i]));
        snprintf(label, sizeof label, "env.literalW(%lu)", caps[i]);
        R(label, ExpandEnvironmentStringsW(L"game", out, caps[i]));
    }
}

static void more_registry(void) {
    static const REGSAM masks[] = { KEY_QUERY_VALUE, KEY_READ, KEY_READ | KEY_WOW64_32KEY, KEY_READ | KEY_WOW64_64KEY };
    for (unsigned i = 0; i < sizeof masks / sizeof *masks; i++) {
        HKEY h = NULL; char label[64];
        snprintf(label, sizeof label, "reg.openW(%lx)", masks[i]);
        R(label, RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE", 0, masks[i], &h));
        if (!h) continue;
        DWORD cb = 0;
        snprintf(label, sizeof label, "reg.queryW(missing,%lx)", masks[i]);
        R(label, RegQueryValueExW(h, L"VigilMissing_A112", NULL, NULL, NULL, &cb));
        snprintf(label, sizeof label, "reg.enumW(end,%lx)", masks[i]);
        WCHAR name[64]; cb = 64;
        R(label, RegEnumKeyExW(h, 1000000, name, &cb, NULL, NULL, NULL, NULL));
        RegCloseKey(h);
    }
}

static void more_text(void) {
    char label[96], bytes[32]; WCHAR widebuf[32];
    static const char *const utf[] = { "", "game", "\xc3\xa9", "\xe2\x82\xac", "\xf0\x9f\x8e\xae",
        "\x80", "\xc0\xaf", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xe2\x82", "\xf0\x9f", "a\xff\x62" };
    for (unsigned i = 0; i < sizeof utf / sizeof *utf; i++) {
        snprintf(label, sizeof label, "text.utf8.size(%u)", i);
        R(label, MultiByteToWideChar(CP_UTF8, 0, utf[i], -1, NULL, 0));
        snprintf(label, sizeof label, "text.utf8.strict(%u)", i);
        R(label, MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf[i], -1, widebuf, 32));
        snprintf(label, sizeof label, "text.utf8.units(%u)", i);
        int n = MultiByteToWideChar(CP_UTF8, 0, utf[i], -1, widebuf, 32);
        wide(label, widebuf, n);
    }
    static const UINT pages[] = { 65001, 1252, 20127, 932, 936, 949, 950, 1200, 65000, 99999 };
    for (unsigned i = 0; i < sizeof pages / sizeof *pages; i++) {
        CPINFO ci;
        snprintf(label, sizeof label, "text.cp.valid(%u)", pages[i]);
        R(label, IsValidCodePage(pages[i]));
        snprintf(label, sizeof label, "text.cp.info(%u)", pages[i]);
        R(label, GetCPInfo(pages[i], &ci));
        snprintf(label, sizeof label, "text.cp.encode(%u)", pages[i]);
        int n = WideCharToMultiByte(pages[i], 0, L"A\u00e9\u0111\u3042", -1, bytes, 32, NULL, NULL);
        hex(label, bytes, n > 0 && n <= 32 ? (size_t)n : 0);
    }
    static const WCHAR *const pairs[][2] = { { L"map2", L"map11" }, { L"a-b", L"ab" }, { L"it's", L"its" },
        { L"01", L"1" }, { L"\uff41", L"a" }, { L"Game", L"game" }, { L"a\u0301", L"\u00e1" }, { L"a.b", L"ab" } };
    static const DWORD flags[] = { 0, SORT_DIGITSASNUMBERS, SORT_STRINGSORT, NORM_IGNOREWIDTH, NORM_IGNORECASE | NORM_IGNORESYMBOLS };
    for (unsigned i = 0; i < sizeof pairs / sizeof *pairs; i++) for (unsigned j = 0; j < sizeof flags / sizeof *flags; j++) {
        snprintf(label, sizeof label, "text.sort(%u,%lx)", i, flags[j]);
        R(label, CompareStringEx(L"en-US", flags[j], pairs[i][0], -1, pairs[i][1], -1, NULL, NULL, 0));
    }
    static const SYSTEMTIME dates[] = {
        { 1601, 1, 0, 1, 0, 0, 0, 0 }, { 1979, 12, 0, 31, 23, 59, 59, 999 },
        { 1980, 1, 0, 1, 0, 0, 0, 1 }, { 2000, 2, 0, 29, 23, 59, 59, 0 },
        { 2100, 2, 0, 29, 0, 0, 0, 0 }, { 2107, 12, 0, 31, 23, 59, 59, 0 },
        { 2020, 1, 0, 1, 0, 0, 2, 0 }, { 2020, 1, 0, 1, 0, 0, 2, 1 }
    };
    for (unsigned i = 0; i < sizeof dates / sizeof *dates; i++) {
        FILETIME ft = { 0 }; WORD day = 0, tick = 0;
        snprintf(label, sizeof label, "time.convert(%u)", i);
        R(label, SystemTimeToFileTime(&dates[i], &ft));
        snprintf(label, sizeof label, "time.dos.convert(%u)", i);
        R(label, FileTimeToDosDateTime(&ft, &day, &tick));
        printf("time.dos.bits(%u) = %04x %04x\n", i, day, tick);
    }
}

static void more_window(void) {
    static const int keys[] = { VK_HOME, VK_END, VK_UP, VK_DOWN, VK_RIGHT, VK_INSERT, VK_DELETE,
        VK_PRIOR, VK_NEXT, VK_NUMPAD5, VK_NUMPAD9, VK_RSHIFT, VK_RMENU, VK_DIVIDE, VK_ESCAPE, VK_F12 };
    for (unsigned i = 0; i < sizeof keys / sizeof *keys; i++) {
        UINT sc = MapVirtualKeyW(keys[i], MAPVK_VK_TO_VSC_EX);
        printf("key.scan(%x) = %x, reverse %x\n", keys[i], sc, MapVirtualKeyW(sc, MAPVK_VSC_TO_VK_EX));
    }
    static const RECT boxes[] = { { 0, 0, 5, 5 }, { 5, 5, 10, 10 }, { 2, 1, 2, 8 }, { 8, 8, 1, 1 },
        { -5, -2, 7, 13 }, { 0, 0, 10, 10 }, { 2, 2, 8, 8 }, { -5, -5, 15, 15 } };
    RECT base = { 0, 0, 10, 10 };
    for (unsigned i = 0; i < sizeof boxes / sizeof *boxes; i++) {
        RECT out = { 0 };
        printf("rect.empty(%u) = %d\n", i, IsRectEmpty(&boxes[i]));
        BOOL ok = SubtractRect(&out, &base, &boxes[i]);
        printf("rect.subtract(%u) = %d [%ld %ld %ld %ld]\n", i, ok, out.left, out.top, out.right, out.bottom);
        ok = IntersectRect(&out, &base, &boxes[i]);
        printf("rect.intersect(%u) = %d [%ld %ld %ld %ld]\n", i, ok, out.left, out.top, out.right, out.bottom);
    }
    R("win.IsWindowUnicode(NULL)", IsWindowUnicode(NULL));
    R("win.IsChild(NULL)", IsChild(NULL, NULL));
    R("msg.InSendMessage", InSendMessage());
    R("msg.InSendMessageEx", InSendMessageEx(NULL));
}

static void more_gdi(void) {
    HRGN a = CreateRectRgn(0, 0, 10, 10), b = CreateRectRgn(4, 4, 14, 14), dest = CreateRectRgn(0, 0, 0, 0);
    for (int op = RGN_AND; op <= RGN_COPY; op++) {
        int kind = CombineRgn(dest, a, b, op);
        printf("gdi.region(%d) = %d, bytes %lu\n", op, kind, GetRegionData(dest, 0, NULL));
        printf("gdi.contains(%d) = %d %d %d %d\n", op, PtInRegion(dest, 0, 0), PtInRegion(dest, 4, 4),
            PtInRegion(dest, 10, 10), PtInRegion(dest, 14, 14));
    }
    DeleteObject(dest); DeleteObject(b); DeleteObject(a);
}

static void more_net(void) {
    static const char *const input[] = { "0.0.0.0", "127.0.0.1", "255.255.255.255", "01.02.03.04",
        "0x7f000001", "127.1", "127.0.1", "1.2.3.4 ", "1.2.3.4:80", "::1", "2001:db8::1", "::ffff:192.0.2.1", "1::2::3" };
    for (unsigned i = 0; i < sizeof input / sizeof *input; i++) {
        struct in_addr v4; struct in6_addr v6;
        printf("net.pton4(%u) = %d\n", i, inet_pton(AF_INET, input[i], &v4));
        printf("net.pton6(%u) = %d\n", i, inet_pton(AF_INET6, input[i], &v6));
    }
}

static void t_files(void) {
    WIN32_FIND_DATAA fd; char b[300]; DWORD n = 0; WCHAR w[300]; LARGE_INTEGER li;
    static const char *const open[] = { "", " ", "khong-co", "khong-co\\tep", "C:\\", "C:\\Windows", "C:\\Windows\\", "C:\\khong\\co\\tep", "Z:\\khong", "a|b", "a*b", "a?b", "con", "nul", "NUL.txt", "C:\\Windows\\win.ini ", "C:\\Windows\\win.ini.", "C:\\Windows\\win.ini\\", "C:\\Windows\\win.ini\\x", "\\\\.\\khongco", "\\\\?\\C:\\Windows\\khongco" };
    for (unsigned i = 0; i < sizeof open / sizeof *open; i++) {
        HANDLE h; char t[128]; snprintf(t, sizeof t, "file.CreateFile(%s)", open[i]); SetLastError(UNSET); h = CreateFileA(open[i], GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL); DWORD e = GetLastError(); printf("%s = %d | %ld\n", t, h != INVALID_HANDLE_VALUE, e == UNSET ? -1 : (long)e); if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        snprintf(t, sizeof t, "file.GetFileAttributes(%s)", open[i]); SetLastError(UNSET); DWORD a = GetFileAttributesA(open[i]); e = GetLastError(); printf("%s = %d | %ld\n", t, a == INVALID_FILE_ATTRIBUTES ? -1 : (int)(a & FILE_ATTRIBUTE_DIRECTORY), e == UNSET ? -1 : (long)e);
        snprintf(t, sizeof t, "file.FindFirstFile(%s)", open[i]); SetLastError(UNSET); h = FindFirstFileA(open[i], &fd); e = GetLastError(); printf("%s = %d | %ld\n", t, h != INVALID_HANDLE_VALUE, e == UNSET ? -1 : (long)e); if (h != INVALID_HANDLE_VALUE) FindClose(h);
    }
    static const char *const full[] = { "C:\\a\\..\\b", "C:\\..\\..\\b", "C:/a//b/./c", "C:\\a\\b. ", "C:\\a \\b", "\\\\srv\\share\\..\\x", "\\\\?\\C:\\a\\..\\b", "\\\\.\\C:\\a\\..\\b", "C:\\a\\nul", "nul", "C:\\nul.txt", "C:\\a...\\b", "C:\\a\\.", "C:\\com1:" };
    for (unsigned i = 0; i < sizeof full / sizeof *full; i++) { char *part = NULL; b[0] = 0; SetLastError(UNSET); n = GetFullPathNameA(full[i], 300, b, &part); printf("path.GetFullPathName(%s) = %lu [%s] [%s]\n", full[i], n, b, part ? part : "NULL"); }
    R("path.GetFullPathName(empty)", GetFullPathNameA("", 300, b, NULL)); R("path.GetFullPathName(short)", GetFullPathNameA("C:\\abc", 3, b, NULL));
    R("path.GetDriveType(NULL)", GetDriveTypeA(NULL) > 1); R("path.GetDriveType(C:)", GetDriveTypeA("C:\\")); R("path.GetDriveType(bad)", GetDriveTypeA("khong")); R("path.GetDriveType(Q)", GetDriveTypeA("Q:\\"));
    R("path.GetWindowsDirectory", GetWindowsDirectoryA(b, 300)); R("path.GetSystemDirectory(short)", GetSystemDirectoryA(b, 3)); R("path.GetSystemDirectory", GetSystemDirectoryA(b, 300)); R("path.GetLongPathName(missing)", GetLongPathNameA("C:\\khongco", b, 300)); R("path.GetShortPathName(missing)", GetShortPathNameA("C:\\khongco", b, 300)); R("path.SearchPath(missing)", SearchPathA(NULL, "khong-co.dll", NULL, 300, b, NULL));
    R("file.DeleteFile(missing)", DeleteFileA("khong-co-tep")); R("file.RemoveDirectory(missing)", RemoveDirectoryA("khong-co-tep")); R("file.CreateDirectory(C:\\)", CreateDirectoryA("C:\\", NULL)); R("file.CreateDirectory(exists)", CreateDirectoryA("C:\\Windows", NULL)); R("file.CreateDirectory(deep)", CreateDirectoryA("C:\\khongco\\a\\b", NULL)); R("file.MoveFile(missing)", MoveFileA("khong-co-tep", "khong-co-2")); R("file.CopyFile(missing)", CopyFileA("khong-co-tep", "khong-co-2", TRUE)); R("file.SetCurrentDirectory(missing)", SetCurrentDirectoryA("C:\\khongco"));
    HANDLE h = CreateFileA("C:\\Windows\\System32\\kernel32.dll", GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL); R("file.WriteFile(read only)", WriteFile(h, b, 1, &n, NULL)); R("file.SetFilePointer(-1)", (int)SetFilePointer(h, -1, NULL, FILE_BEGIN)); R("file.SetFilePointer(100)", (int)SetFilePointer(h, 100, NULL, FILE_BEGIN)); R("file.SetFilePointer(method 9)", (int)SetFilePointer(h, 0, NULL, 9)); li.QuadPart = 1LL << 40; R("file.SetFilePointerEx(1T)", SetFilePointerEx(h, li, NULL, FILE_BEGIN)); n = 9; R("file.ReadFile(past end)", ReadFile(h, b, 4, &n, NULL)); printf("file.read = %lu\n", n); R("file.LockFile", LockFile(h, 0, 0, 1, 0)); R("file.LockFile(again)", LockFile(h, 0, 0, 1, 0)); R("file.UnlockFile", UnlockFile(h, 0, 0, 1, 0)); R("file.UnlockFile(again)", UnlockFile(h, 0, 0, 1, 0)); R("file.SetEndOfFile(read only)", SetEndOfFile(h)); R("file.FlushFileBuffers(read only)", FlushFileBuffers(h));
    OVERLAPPED o = { 0 }; o.OffsetHigh = 0x100; n = 9; R("file.ReadFile(overlapped, past end)", ReadFile(h, b, 4, &n, &o)); R("file.GetFileType(disk)", GetFileType(h)); BY_HANDLE_FILE_INFORMATION bi; R("file.GetFileInformationByHandle", GetFileInformationByHandle(h, &bi)); CloseHandle(h);
    HANDLE rd, wr; R("pipe.CreatePipe", CreatePipe(&rd, &wr, NULL, 0)); R("pipe.GetFileType", GetFileType(rd)); n = 9; R("pipe.WriteFile(0)", WriteFile(wr, "", 0, &n, NULL)); WriteFile(wr, "abc", 3, &n, NULL); DWORD avail = 0; R("pipe.PeekNamedPipe", PeekNamedPipe(rd, NULL, 0, NULL, &avail, NULL)); printf("pipe.available = %lu\n", avail); R("pipe.SetFilePointer", (int)SetFilePointer(rd, 0, NULL, FILE_BEGIN)); CloseHandle(wr); R("pipe.ReadFile(data left)", ReadFile(rd, b, 9, &n, NULL)); printf("pipe.read = %lu\n", n); R("pipe.ReadFile(broken)", ReadFile(rd, b, 9, &n, NULL)); printf("pipe.read = %lu\n", n); R("pipe.PeekNamedPipe(broken)", PeekNamedPipe(rd, NULL, 0, NULL, &avail, NULL)); CloseHandle(rd);
    B("pipe.CreateFile(missing pipe)", CreateFileA("\\\\.\\pipe\\vigilkhongco", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL) != INVALID_HANDLE_VALUE); R("pipe.WaitNamedPipe(missing)", WaitNamedPipeA("\\\\.\\pipe\\vigilkhongco", 1));
    R("env.GetEnvironmentVariable(missing)", GetEnvironmentVariableA("VIGILKHONG", b, 9)); R("env.SetEnvironmentVariable(a=b)", SetEnvironmentVariableA("a=b", "x")); R("env.SetEnvironmentVariable(empty)", SetEnvironmentVariableA("", "x")); R("env.SetEnvironmentVariable(remove missing)", SetEnvironmentVariableA("VIGILKHONG", NULL)); SetEnvironmentVariableA("VIGILTRONG", ""); R("env.GetEnvironmentVariable(empty value)", GetEnvironmentVariableA("VIGILTRONG", b, 9)); SetEnvironmentVariableA("VT", "12345"); R("env.Expand", ExpandEnvironmentStringsA("[%VT%%khongco%]", b, 300)); printf("env.expanded [%s]\n", b); R("env.Expand(short)", ExpandEnvironmentStringsA("%VT%", b, 3)); R("env.ExpandW(short)", ExpandEnvironmentStringsW(L"%VT%", w, 3));
    more_files();
}
static void module_exports(void) {
    static const struct { const char *dll, *symbol; } exports[] = {
        { "kernel32", "GetSystemTimePreciseAsFileTime" }, { "kernel32", "GetTickCount64" },
        { "kernel32", "GetSystemCpuSetInformation" }, { "kernel32", "GetLogicalProcessorInformationEx" },
        { "kernel32", "SetThreadDescription" }, { "kernel32", "GetThreadInformation" },
        { "kernel32", "CreateWaitableTimerExW" }, { "kernel32", "SetWaitableTimerEx" },
        { "kernel32", "InitializeCriticalSectionEx" }, { "kernel32", "GetQueuedCompletionStatusEx" },
        { "kernel32", "GetCurrentProcessorNumberEx" }, { "kernel32", "SetThreadGroupAffinity" },
        { "kernel32", "GetProcessMitigationPolicy" }, { "kernel32", "HeapSetInformation" },
        { "kernelbase", "WaitOnAddress" }, { "kernelbase", "WakeByAddressSingle" },
        { "kernelbase", "WakeByAddressAll" }, { "kernelbase", "VirtualAlloc2" },
        { "ntdll", "NtQueryTimerResolution" }, { "ntdll", "NtSetTimerResolution" },
        { "ntdll", "RtlGetVersion" }, { "ntdll", "RtlCaptureStackBackTrace" },
        { "ntdll", "RtlAddFunctionTable" }, { "ntdll", "RtlLookupFunctionEntry" }
    };
    for (unsigned i = 0; i < sizeof exports / sizeof *exports; i++) {
        HMODULE m = GetModuleHandleA(exports[i].dll);
        char label[128];
        snprintf(label, sizeof label, "mod.export(%s,%s)", exports[i].dll, exports[i].symbol);
        B(label, m && GetProcAddress(m, exports[i].symbol));
    }
}
static void t_modules(void) {
    module_exports();
    char b[300]; HMODULE k = GetModuleHandleA("kernel32"); B("mod.GetModuleHandle(kernel32)", k); B("mod.GetModuleHandle(KERNEL32.DLL)", GetModuleHandleA("KERNEL32.DLL")); B("mod.GetModuleHandle(missing)", GetModuleHandleA("khongco.dll")); B("mod.GetModuleHandle(kernel32.)", GetModuleHandleA("kernel32."));
    B("mod.LoadLibrary(missing)", LoadLibraryA("khongco.dll")); B("mod.LoadLibrary(empty)", LoadLibraryA("")); B("mod.LoadLibrary(NULL)", LoadLibraryA(NULL)); B("mod.LoadLibrary(not a dll)", LoadLibraryA("C:\\Windows\\win.ini")); B("mod.LoadLibraryEx(bad flags)", LoadLibraryExA("version.dll", NULL, 0x80000000)); B("mod.LoadLibraryEx(relative search)", LoadLibraryExA("khong\\version.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32));
    B("mod.GetProcAddress(missing)", (INT_PTR)GetProcAddress(k, "KhongCo")); B("mod.GetProcAddress(ordinal 60000)", (INT_PTR)GetProcAddress(k, (char *)60000)); B("mod.GetProcAddress(case)", (INT_PTR)GetProcAddress(k, "getlasterror")); R("mod.FreeLibrary(NULL)", FreeLibrary(NULL)); R("mod.GetModuleFileName(short)", GetModuleFileNameA(k, b, 5)); printf("mod.name [%.4s] %d\n", b, b[4]); B("mod.FindResource(missing)", FindResourceA(NULL, "KHONGCO", (char *)RT_RCDATA)); B("mod.FindResource(type missing)", FindResourceA(k, "KHONGCO", "LOAIKHONG"));
    static const char *const dll[] = { "advapi32", "user32", "gdi32", "ole32", "oleaut32", "shell32", "shlwapi", "ws2_32", "winmm", "dinput8", "xinput1_4", "xinput1_3", "xinput9_1_0", "d3d9", "d3d11", "d3d12", "dxgi", "d3dcompiler_47", "d2d1", "dwrite", "windowscodecs", "mfplat", "mf", "mfreadwrite", "xaudio2_9", "bcrypt", "crypt32", "wintrust", "winhttp", "wininet", "iphlpapi", "setupapi", "hid", "cfgmgr32", "dbghelp", "psapi", "version", "imm32", "uxtheme", "dwmapi", "propsys", "powrprof", "userenv", "wtsapi32", "netapi32", "secur32", "msi", "opengl32", "glu32", "vulkan-1", "avrt", "dsound", "ddraw", "comctl32", "comdlg32", "msacm32", "msvfw32", "avifil32", "winspool.drv", "gdiplus", "msimg32", "usp10", "rpcrt4", "ntdll", "kernelbase", "ucrtbase", "msvcrt", "combase", "shcore", "wevtapi", "pdh", "wer", "xmllite", "dcomp", "mmdevapi", "audioses", "dxva2", "evr", "quartz", "normaliz", "webio", "ncrypt", "dnsapi", "mswsock", "fwpuclnt", "tdh", "wlanapi", "bluetoothapis", "gameinput", "directml", "mscoree", "wbemcli" };
    for (unsigned i = 0; i < sizeof dll / sizeof *dll; i++) { char t[64]; snprintf(t, sizeof t, "dll.%s", dll[i]); SetLastError(UNSET); HMODULE m = LoadLibraryExA(dll[i], NULL, LOAD_LIBRARY_SEARCH_SYSTEM32); printf("%s = %d | %ld\n", t, m != NULL, m ? 0L : (long)GetLastError()); }
}
static void t_registry(void) {
    HKEY k = NULL; DWORD n = 0, t = 0; char b[64];
    R("reg.OpenKey(missing)", RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\VigilKhongCo", 0, KEY_READ, &k)); R("reg.OpenKey(bad root)", RegOpenKeyExA((HKEY)(INT_PTR)0x1234, "a", 0, KEY_READ, &k)); R("reg.OpenKey(leading slash)", RegOpenKeyExA(HKEY_CURRENT_USER, "\\Software", 0, KEY_READ, &k)); R("reg.OpenKey(trailing slash)", RegOpenKeyExA(HKEY_CURRENT_USER, "Software\\", 0, KEY_READ, &k)); R("reg.OpenKey(empty)", RegOpenKeyExA(HKEY_CURRENT_USER, "", 0, KEY_READ, &k)); R("reg.CloseKey(NULL)", RegCloseKey(NULL)); R("reg.CloseKey(root)", RegCloseKey(HKEY_CURRENT_USER));
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", 0, KEY_READ, &k) == 0) {
        n = sizeof b; R("reg.Query(missing)", RegQueryValueExA(k, "VigilKhong", NULL, &t, (BYTE *)b, &n)); n = 2; R("reg.Query(short)", RegQueryValueExA(k, "SystemRoot", NULL, &t, (BYTE *)b, &n)); printf("reg.need = %lu, type %lu\n", n, t); R("reg.Query(no size)", RegQueryValueExA(k, "SystemRoot", NULL, &t, (BYTE *)b, NULL)); n = sizeof b; R("reg.GetValue(type)", RegGetValueA(k, NULL, "SystemRoot", RRF_RT_REG_DWORD, &t, b, &n)); n = sizeof b; R("reg.GetValue", RegGetValueA(k, NULL, "SystemRoot", RRF_RT_REG_SZ, &t, b, &n)); printf("reg.size = %lu, type %lu\n", n, t); R("reg.SetValue(read only key)", RegSetValueExA(k, "Vigil", 0, REG_DWORD, (BYTE *)&n, 4)); R("reg.DeleteValue(read only key)", RegDeleteValueA(k, "Vigil")); n = 1; R("reg.EnumKey(short)", RegEnumKeyExA(k, 0, b, &n, NULL, NULL, NULL, NULL)); n = sizeof b; R("reg.EnumKey(past end)", RegEnumKeyExA(k, 1000000, b, &n, NULL, NULL, NULL, NULL)); RegCloseKey(k);
    }
    more_registry();
}
static void t_text(void) {
    WCHAR w[64]; char b[64]; int n;
    R("text.MultiByteToWideChar(bad utf8)", MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, "a\xff", -1, w, 64)); n = MultiByteToWideChar(CP_UTF8, 0, "a\xffz\xe2\x82", -1, w, 64); wide("text.utf8 replaced", w, n); R("text.MultiByteToWideChar(short)", MultiByteToWideChar(CP_UTF8, 0, "abcd", -1, w, 2)); R("text.MultiByteToWideChar(len 0)", MultiByteToWideChar(CP_UTF8, 0, "abcd", 0, w, 2)); R("text.MultiByteToWideChar(cp 12345)", MultiByteToWideChar(12345, 0, "abcd", -1, w, 9)); R("text.MultiByteToWideChar(flags)", MultiByteToWideChar(CP_UTF8, MB_PRECOMPOSED, "abcd", -1, w, 9));
    n = WideCharToMultiByte(CP_UTF8, 0, L"a\xd800z", -1, b, 64, NULL, NULL); hex("text.lone surrogate", b, n); R("text.WideCharToMultiByte(lone, strict)", WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, L"a\xd800z", -1, b, 64, NULL, NULL)); BOOL used = 9; n = WideCharToMultiByte(1252, 0, L"\x20ac\x0111\x1ea1\x00e9", -1, b, 64, NULL, &used); hex("text.cp1252", b, n); printf("text.used default = %d\n", used); n = WideCharToMultiByte(1252, WC_NO_BEST_FIT_CHARS, L"\x0111\x221e", -1, b, 64, "*", &used); hex("text.cp1252 strict", b, n); R("text.WideCharToMultiByte(utf8, default)", WideCharToMultiByte(CP_UTF8, 0, L"a", -1, b, 64, "*", NULL));
    static const DWORD fl[] = { 0, NORM_IGNORECASE, SORT_STRINGSORT, NORM_IGNORENONSPACE, NORM_IGNOREWIDTH, LINGUISTIC_IGNORECASE, SORT_DIGITSASNUMBERS }; static const WCHAR *const pa[][2] = { { L"a", L"B" }, { L"a", L"A" }, { L"co-op", L"coop" }, { L"file10", L"file9" }, { L"\x00e9", L"e" }, { L"\xff21", L"A" }, { L"", L"a" }, { L"a b", L"ab" }, { L"\x0111", L"d" }, { L"_", L"a" } };
    for (unsigned i = 0; i < sizeof pa / sizeof *pa; i++) { printf("text.CompareStringEx(en-US, %u):", i); for (unsigned j = 0; j < sizeof fl / sizeof *fl; j++) printf(" %d", CompareStringEx(L"en-US", fl[j], pa[i][0], -1, pa[i][1], -1, NULL, NULL, 0)); printf(" ordinal %d %d\n", CompareStringOrdinal(pa[i][0], -1, pa[i][1], -1, FALSE), CompareStringOrdinal(pa[i][0], -1, pa[i][1], -1, TRUE)); }
    R("text.CompareStringOrdinal(NULL)", CompareStringOrdinal(NULL, 0, L"a", 1, FALSE)); R("text.LCMapStringEx(bad)", LCMapStringEx(L"en-US", LCMAP_UPPERCASE | LCMAP_LOWERCASE, L"a", 1, w, 9, NULL, NULL, 0)); n = LCMapStringEx(L"en-US", LCMAP_UPPERCASE, L"\x00df\x0131i\x1ea1\x03c3\x01c6", -1, w, 64, NULL, NULL, 0); wide("text.upper", w, n); n = LCMapStringEx(L"tr-TR", LCMAP_UPPERCASE | LCMAP_LINGUISTIC_CASING, L"i\x0131", -1, w, 64, NULL, NULL, 0); wide("text.upper tr", w, n); n = LCMapStringEx(L"en-US", LCMAP_FULLWIDTH, L"A1 ", -1, w, 64, NULL, NULL, 0); wide("text.fullwidth", w, n);
    SYSTEMTIME st = { 2024, 2, 4, 29, 15, 4, 5, 6 }; static const WCHAR *const df[] = { L"d/M/yy", L"dddd, dd MMMM yyyy", L"ddd MMM y gg", L"'d'd''M" }; for (int i = 0; i < 4; i++) { n = GetDateFormatEx(L"en-US", 0, &st, df[i], w, 64, NULL); wprintf(L"text.date %d = %d [%ls]\n", i, n, w); } n = GetTimeFormatEx(L"en-US", 0, &st, L"h:mm:ss tt HH t", w, 64); wprintf(L"text.time = %d [%ls]\n", n, w); GetTimeFormatEx(L"en-US", 0, &st, NULL, w, 64); wprintf(L"text.time default [%ls]\n", w); st.wDay = 31; R("text.GetDateFormat(31 Feb)", GetDateFormatEx(L"en-US", 0, &st, NULL, w, 64, NULL)); FILETIME ft; R("time.SystemTimeToFileTime(31 Feb)", SystemTimeToFileTime(&st, &ft)); st.wDay = 29; SystemTimeToFileTime(&st, &ft); hex("time.filetime", &ft, 8); WORD fd = 0, tm = 0; R("time.FileTimeToDosDateTime", FileTimeToDosDateTime(&ft, &fd, &tm)); printf("time.dos %04x %04x\n", fd, tm); ft.dwHighDateTime = 0x80000000; R("time.FileTimeToSystemTime(negative)", FileTimeToSystemTime(&ft, &st));
    static const WCHAR *const nu[] = { L"1234567.891", L"-0.5", L"abc", L"12" }; for (int i = 0; i < 4; i++) { w[0] = 0; SetLastError(UNSET); n = GetNumberFormatEx(L"en-US", 0, nu[i], NULL, w, 64); wprintf(L"text.number %d = %d [%ls] | %d\n", i, n, w, n ? 0 : (int)GetLastError()); w[0] = 0; n = GetCurrencyFormatEx(L"en-US", 0, nu[i], NULL, w, 64); wprintf(L"text.currency %d = %d [%ls]\n", i, n, w); }
    R("text.LocaleNameToLCID(vi-VN)", LocaleNameToLCID(L"vi-VN", 0)); R("text.LocaleNameToLCID(xx)", LocaleNameToLCID(L"xx-khong", 0)); R("text.IsValidLocaleName(zh-Hans-CN)", IsValidLocaleName(L"zh-Hans-CN")); static const DWORD er[] = { 0, 2, 5, 87, 122, 126, 183, 997, 1400, 0x80004005, 0x80070002, 99999 }; for (unsigned i = 0; i < sizeof er / sizeof *er; i++) { char t[64], m[300] = ""; SetLastError(UNSET); n = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, er[i], 0x409, m, 300, NULL); snprintf(t, sizeof t, "text.FormatMessage(%lx)", er[i]); while (n > 0 && (m[n - 1] == '\n' || m[n - 1] == '\r')) m[--n] = 0; printf("%s = [%s] | %d\n", t, m, n ? 0 : (int)GetLastError()); }
    DWORD_PTR ins[] = { (DWORD_PTR)"mot", 42 }; char m[100] = ""; n = FormatMessageA(FORMAT_MESSAGE_FROM_STRING | FORMAT_MESSAGE_ARGUMENT_ARRAY, "%1!-6s!|%2!05d!%% %n%0x", 0, 0, m, 100, (va_list *)ins); hex("text.FormatMessage(insert)", m, n);
    n = wsprintfA(b, "%05d|%-5s|%x|%#X|%c|%5.2s|%lu|%i", -42, "ab", 255, 255, 'z', "abc", 4000000000ul, 7); printf("text.wsprintf %d [%s]\n", n, b); R("text.lstrcmpi", lstrcmpiA("abc", "ABD")); R("text.lstrlen(NULL)", lstrlenA(NULL)); R("text.MulDiv(1,1,0)", MulDiv(1, 1, 0)); R("text.MulDiv(7,3,2)", MulDiv(7, 3, 2)); R("text.MulDiv(-7,3,2)", MulDiv(-7, 3, 2));
    more_text();
}
static LRESULT CALLBACK wp(HWND h, UINT m, WPARAM w, LPARAM l) { static int depth; if (depth++ == 0 && m != WM_GETICON && m < WM_USER) printf("  msg %04x\n", m); LRESULT r = DefWindowProcA(h, m, w, l); depth--; return r; }
static void t_window(void) {
    MSG m; RECT r = { 0, 0, 100, 100 }; WNDCLASSA c = { 0 }; c.lpfnWndProc = wp; c.lpszClassName = "VigilThat"; c.hInstance = GetModuleHandleA(NULL);
    B("win.CreateWindow(no class)", CreateWindowA("KhongCo", "", 0, 0, 0, 1, 1, NULL, NULL, NULL, NULL)); B("win.RegisterClass", RegisterClassA(&c)); B("win.RegisterClass(again)", RegisterClassA(&c)); R("win.UnregisterClass(missing)", UnregisterClassA("KhongCo", NULL)); R("win.DestroyWindow(NULL)", DestroyWindow(NULL)); R("win.IsWindow(NULL)", IsWindow(NULL)); R("win.GetWindowRect(bad)", GetWindowRect((HWND)(INT_PTR)0x123456, &r)); R("win.PostMessage(bad)", PostMessageA((HWND)(INT_PTR)0x123456, WM_USER, 0, 0)); R("win.SendMessage(bad)", SendMessageA((HWND)(INT_PTR)0x123456, WM_USER, 0, 0)); R("win.GetWindowLong(NULL)", GetWindowLongPtrA(NULL, GWLP_WNDPROC)); R("win.SetWindowPos(bad)", SetWindowPos((HWND)(INT_PTR)0x123456, NULL, 0, 0, 1, 1, 0));
    // cửa sổ ẩn, không bao giờ hiện lên màn hình
    printf("win.messages of create:\n"); HWND h = CreateWindowExA(0, "VigilThat", "ten", WS_OVERLAPPEDWINDOW, 10, 20, 400, 300, NULL, NULL, c.hInstance, NULL); B("win.CreateWindow", h);
    GetWindowRect(h, &r); printf("win.rect %ld %ld %ld %ld\n", r.left, r.top, r.right, r.bottom); R("win.style", GetWindowLongPtrA(h, GWL_STYLE)); R("win.exstyle", GetWindowLongPtrA(h, GWL_EXSTYLE)); R("win.GetWindowLong(bad index)", GetWindowLongPtrA(h, 4)); R("win.SetWindowLong(bad index)", SetWindowLongPtrA(h, 4, 1)); R("win.IsWindowVisible", IsWindowVisible(h)); R("win.GetParent", (INT_PTR)GetParent(h)); R("win.GetWindowText(short)", GetWindowTextA(h, (char[3]){ 0 }, 3)); R("win.GetWindowTextLength", GetWindowTextLengthA(h));
    printf("win.messages of move:\n"); R("win.SetWindowPos", SetWindowPos(h, NULL, 30, 40, 200, 150, SWP_NOZORDER | SWP_NOACTIVATE)); printf("win.messages of style:\n"); SetWindowLongPtrA(h, GWL_STYLE, WS_POPUP); printf("win.messages of text:\n"); R("win.SetWindowText", SetWindowTextA(h, "khac")); r = (RECT){ 0, 0, 100, 100 };
    PostMessageA(h, WM_USER + 5, 1, 2); PostQuitMessage(7); R("win.PeekMessage(posted before quit)", PeekMessageA(&m, NULL, 0, 0, PM_REMOVE) ? (int)m.message : -1); int got = 0; for (int i = 0; i < 20 && !got; i++) if (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) got = m.message == WM_QUIT; printf("win.quit = %d, code %d\n", got, (int)m.wParam); R("win.PeekMessage(empty)", PeekMessageA(&m, h, WM_USER, WM_USER + 9, PM_REMOVE)); R("win.PostThreadMessage(bad)", PostThreadMessageA(0x7ffffff0, WM_USER, 0, 0));
    r = (RECT){ 0, 0, 640, 480 }; R("win.AdjustWindowRectEx", AdjustWindowRectEx(&r, WS_OVERLAPPEDWINDOW, FALSE, 0)); printf("win.adjusted %ld %ld %ld %ld\n", r.left, r.top, r.right, r.bottom); r = (RECT){ 0, 0, 640, 480 }; AdjustWindowRectEx(&r, WS_CAPTION | WS_SYSMENU, TRUE, WS_EX_CLIENTEDGE); printf("win.adjusted %ld %ld %ld %ld\n", r.left, r.top, r.right, r.bottom);
    printf("win.messages of destroy:\n"); R("win.DestroyWindow", DestroyWindow(h)); R("win.DestroyWindow(again)", DestroyWindow(h)); R("win.UnregisterClass", UnregisterClassA("VigilThat", c.hInstance));
    RECT a = { 0, 0, 10, 10 }, b = { 10, 0, 20, 10 }, o; R("rect.IntersectRect(touch)", IntersectRect(&o, &a, &b)); printf("rect %ld %ld %ld %ld\n", o.left, o.top, o.right, o.bottom); R("rect.UnionRect", UnionRect(&o, &a, &b)); printf("rect %ld %ld %ld %ld\n", o.left, o.top, o.right, o.bottom); R("rect.PtInRect(edge)", PtInRect(&a, (POINT){ 10, 5 }));
    static const int sm[] = { SM_CXBORDER, SM_CYCAPTION, SM_CXFRAME, SM_CXPADDEDBORDER, SM_CYMENU, SM_CXVSCROLL, SM_CXICON, SM_CXSMICON, SM_CXCURSOR, SM_CXMINTRACK, SM_CYMINTRACK, SM_CXDOUBLECLK, SM_CXDRAG, SM_CXEDGE, SM_CMOUSEBUTTONS, SM_SLOWMACHINE, SM_CLEANBOOT, 9999 }; for (unsigned i = 0; i < sizeof sm / sizeof *sm; i++) printf("win.GetSystemMetrics(%d) = %d\n", sm[i], GetSystemMetrics(sm[i]));
    static const int vk[] = { 'A', VK_RETURN, VK_SPACE, VK_LEFT, VK_F5, VK_LSHIFT, VK_RCONTROL, VK_OEM_1, VK_NUMPAD0, VK_LWIN }; for (unsigned i = 0; i < sizeof vk / sizeof *vk; i++) { printf("key.%02x: scan %x, ex %x, char %x", vk[i], MapVirtualKeyA(vk[i], MAPVK_VK_TO_VSC), MapVirtualKeyA(vk[i], MAPVK_VK_TO_VSC_EX), MapVirtualKeyA(vk[i], MAPVK_VK_TO_CHAR)); char n[40] = ""; UINT sc = MapVirtualKeyA(vk[i], MAPVK_VK_TO_VSC); GetKeyNameTextA((LONG)sc << 16, n, 40); printf(", name [%s]\n", n); }
    more_window();
}
static void t_gdi(void) {
    HDC dc = CreateCompatibleDC(NULL); BITMAPINFO bi = { 0 }; bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = 16; bi.bmiHeader.biHeight = -16; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32; DWORD *px = NULL; HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&px, NULL, 0); HGDIOBJ old = SelectObject(dc, bm);
    R("gdi.DeleteObject(selected)", DeleteObject(bm)); R("gdi.DeleteObject(NULL)", DeleteObject(NULL)); R("gdi.SelectObject(NULL)", (INT_PTR)SelectObject(dc, NULL)); R("gdi.GetDeviceCaps(BITSPIXEL)", GetDeviceCaps(dc, BITSPIXEL)); R("gdi.SetPixel", SetPixel(dc, 3, 3, 0x112233)); R("gdi.SetPixel(outside)", (int)SetPixel(dc, 99, 3, 0x112233)); R("gdi.GetPixel(outside)", (int)GetPixel(dc, 99, 3)); R("gdi.SetBkMode(9)", SetBkMode(dc, 9)); R("gdi.SetTextColor", SetTextColor(dc, 0xffffff)); R("gdi.GetStockObject(99)", (INT_PTR)GetStockObject(99)); R("gdi.DeleteObject(stock)", DeleteObject(GetStockObject(BLACK_BRUSH)));
    RECT r = { 2, 2, 9, 7 }; HBRUSH br = CreateSolidBrush(0x0000ff); FillRect(dc, &r, br); SelectObject(dc, GetStockObject(NULL_BRUSH)); MoveToEx(dc, 0, 15, NULL); SelectObject(dc, GetStockObject(WHITE_PEN)); LineTo(dc, 9, 10); Rectangle(dc, 10, 1, 15, 6); Ellipse(dc, 8, 8, 16, 16); InvertRect(dc, &(RECT){ 0, 0, 2, 2 }); GdiFlush(); if (px) for (int y = 0; y < 16; y++) { printf("gdi.row %2d:", y); for (int x = 0; x < 16; x++) printf(" %06lx", px[y * 16 + x]); putchar('\n'); }
    HRGN a = CreateRectRgn(0, 0, 10, 10), b = CreateRectRgn(5, 5, 20, 20); R("gdi.CombineRgn(OR)", CombineRgn(a, a, b, RGN_OR)); R("gdi.CombineRgn(XOR self)", CombineRgn(b, b, b, RGN_XOR)); R("gdi.GetRegionData(size)", GetRegionData(a, 0, NULL)); GetRgnBox(a, &r); printf("gdi.box %ld %ld %ld %ld\n", r.left, r.top, r.right, r.bottom); SelectObject(dc, old); DeleteObject(bm); R("gdi.DeleteDC", DeleteDC(dc)); R("gdi.DeleteDC(again)", DeleteDC(dc)); B("gdi.CreateDIBSection(24 bit)", (bi.bmiHeader.biBitCount = 24, CreateDIBSection(NULL, &bi, 0, (void **)&px, NULL, 0))); B("gdi.CreateDIBSection(13 bit)", (bi.bmiHeader.biBitCount = 13, CreateDIBSection(NULL, &bi, 0, (void **)&px, NULL, 0)));
    more_gdi();
}
static void t_net(void) {
    WSADATA d; R("net.socket(before startup)", (int)socket(AF_INET, SOCK_STREAM, 0)); R("net.WSAStartup(9.9)", WSAStartup(0x0909, &d)); printf("net.version %x high %x\n", d.wVersion, d.wHighVersion); R("net.closesocket(bad)", closesocket((SOCKET)0x7ffc)); R("net.socket(bad family)", (int)socket(99, SOCK_STREAM, 0)); R("net.socket(bad type)", (int)socket(AF_INET, 77, 0)); SOCKET s = socket(AF_INET, SOCK_STREAM, 0); char b[8]; int n = 4; R("net.recv(not connected)", recv(s, b, 8, 0)); R("net.send(not connected)", send(s, b, 8, 0)); struct sockaddr_in a = { 0 }; int al = sizeof a; R("net.getsockname(unbound)", getsockname(s, (void *)&a, &al)); R("net.getpeername", getpeername(s, (void *)&a, &al)); R("net.listen(unbound)", listen(s, 1)); R("net.accept(not listening)", (int)accept(s, NULL, NULL)); R("net.getsockopt(SO_TYPE)", getsockopt(s, SOL_SOCKET, SO_TYPE, b, &n)); printf("net.type %d len %d\n", *(int *)b, n); n = 1; R("net.getsockopt(short)", getsockopt(s, SOL_SOCKET, SO_RCVTIMEO, b, &n)); R("net.setsockopt(bad)", setsockopt(s, SOL_SOCKET, 0x7777, b, 4)); R("net.ioctlsocket(bad)", ioctlsocket(s, 0x1234, (u_long *)b)); fd_set f; FD_ZERO(&f); struct timeval tv = { 0, 1000 }; R("net.select(empty)", select(0, &f, NULL, NULL, &tv)); closesocket(s); R("net.recv(closed)", recv(s, b, 8, 0));
    more_net();
    R("net.inet_addr(1.2)", inet_addr("1.2")); R("net.inet_addr(bad)", inet_addr("1.2.3.256")); R("net.inet_pton(1.2)", inet_pton(AF_INET, "1.2", b)); struct addrinfo *ai = NULL, hi = { 0 }; hi.ai_flags = AI_NUMERICHOST; R("net.getaddrinfo(numeric only)", getaddrinfo("khong.invalid", NULL, &hi, &ai)); R("net.WSACleanup", WSACleanup()); R("net.WSACleanup(again)", WSACleanup());
}
typedef LONG (NTAPI *QueryProcess)(HANDLE, ULONG, void *, ULONG, ULONG *);
typedef LONG (NTAPI *QuerySystem)(ULONG, void *, ULONG, ULONG *);
typedef LONG (NTAPI *CloseNative)(HANDLE);
typedef LONG (NTAPI *DelayNative)(BOOLEAN, LARGE_INTEGER *);
typedef struct { USHORT len, max; WCHAR *buf; } Ustr;
static void native_lengths(HMODULE ntdll) {
    QueryProcess query = (QueryProcess)(void *)GetProcAddress(ntdll, "NtQueryInformationProcess");
    static const ULONG classes[] = { 0, 7, 12, 20, 24, 26, 27, 29, 30, 31, 36 };
    static const ULONG sizes[] = { 0, 4, 16, 48 };
    ULONGLONG data[6];
    if (!query) return;
    for (unsigned i = 0; i < sizeof classes / sizeof *classes; i++) {
        for (unsigned j = 0; j < sizeof sizes / sizeof *sizes; j++) {
            ULONG used = 0;
            LONG status = query(GetCurrentProcess(), classes[i], data, sizes[j], &used);
            // Chỉ in trạng thái vì bộ đệm có thể chứa địa chỉ hoặc đường dẫn.
            printf("nt.process length(%lu,%lu) = %08lx\n", classes[i], sizes[j], (ULONG)status);
        }
    }
}
static void system_facts(void) {
    SYSTEM_INFO info;
    GetNativeSystemInfo(&info);
    R("sys.page power of two", info.dwPageSize && !(info.dwPageSize & (info.dwPageSize - 1)));
    R("sys.granularity multiple", info.dwPageSize && !(info.dwAllocationGranularity % info.dwPageSize));
    R("sys.processor count positive", info.dwNumberOfProcessors > 0);
    R("sys.active mask nonzero", info.dwActiveProcessorMask != 0);
    R("sys.active groups", GetActiveProcessorGroupCount() > 0);
    R("sys.active processors", GetActiveProcessorCount(ALL_PROCESSOR_GROUPS) > 0);
    R("sys.active processors(bad group)", GetActiveProcessorCount(0xfffe));
    R("sys.maximum processors(bad group)", GetMaximumProcessorCount(0xfffe));
    MEMORYSTATUSEX mem = { .dwLength = sizeof mem };
    R("sys.memory status", GlobalMemoryStatusEx(&mem));
    printf("sys.memory load valid = %d\n", mem.dwMemoryLoad <= 100);
    printf("sys.available physical valid = %d\n", mem.ullAvailPhys <= mem.ullTotalPhys);
    printf("sys.available virtual valid = %d\n", mem.ullAvailVirtual <= mem.ullTotalVirtual);
    LARGE_INTEGER a = { 0 }, b = { 0 };
    R("sys.counter first", QueryPerformanceCounter(&a));
    R("sys.counter second", QueryPerformanceCounter(&b));
    printf("sys.counter monotonic = %d\n", b.QuadPart >= a.QuadPart);
}
static void t_native(void) {
    native_lengths(GetModuleHandleW(L"ntdll.dll"));
    system_facts();
    HMODULE n = GetModuleHandleA("ntdll"); ULONG (NTAPI *map)(LONG) = (void *)GetProcAddress(n, "RtlNtStatusToDosError"); static const DWORD st[] = { 0, 0x103, 0x102, 0x80000005, 0xC0000001, 0xC0000005, 0xC0000008, 0xC000000D, 0xC0000017, 0xC0000022, 0xC0000023, 0xC0000034, 0xC0000035, 0xC000003A, 0xC0000043, 0xC00000BA, 0xC00000BB, 0xC0000103, 0xC0000120, 0xC0000135, 0xC0000139, 0xC0000225, 0xC0000409, 0xC0000719, 0xDEADBEEF };
    for (unsigned i = 0; map && i < sizeof st / sizeof *st; i++) printf("nt.status %08lx = %lu\n", st[i], map((LONG)st[i]));
    QuerySystem q = (QuerySystem)(void *)GetProcAddress(n, "NtQuerySystemInformation");
    QueryProcess qp = (QueryProcess)(void *)GetProcAddress(n, "NtQueryInformationProcess");
    QueryProcess qo = (QueryProcess)(void *)GetProcAddress(n, "NtQueryObject");
    CloseNative cl = (CloseNative)(void *)GetProcAddress(n, "NtClose");
    DelayNative dl = (DelayNative)(void *)GetProcAddress(n, "NtDelayExecution");
    unsigned char b[512]; ULONG len = 0;
    if (q) { static const int cls[] = { 0, 1, 3, 5, 8, 11, 16, 35, 103, 9999 }; for (unsigned i = 0; i < 10; i++) { len = 0; LONG r = q(cls[i], b, 4, &len); printf("nt.QuerySystemInformation(%d, 4) = %08lx%s\n", cls[i], r, len > 4 ? ", asks more" : ""); } }
    if (qp) { static const int cls[] = { 0, 7, 12, 20, 24, 26, 27, 29, 30, 31, 36, 9999 }; for (unsigned i = 0; i < 12; i++) { len = 0; LONG r = qp(GetCurrentProcess(), cls[i], b, 3, &len); printf("nt.QueryInformationProcess(%d, 3) = %08lx\n", cls[i], r); r = qp(GetCurrentProcess(), cls[i], b, 8, &len); printf("nt.QueryInformationProcess(%d, 8) = %08lx\n", cls[i], r); } }
    if (cl) printf("nt.NtClose(bad) = %08lx, NtClose(NULL) = %08lx\n", cl((HANDLE)(INT_PTR)0x7ffc), cl(NULL)); if (qo) { HANDLE e = CreateEventA(NULL, 0, 0, NULL); memset(b, 0, sizeof b); LONG r = qo(e, 2, b, 512, &len); Ustr *u = (Ustr *)b; printf("nt.NtQueryObject(type) = %08lx [%.*ls]\n", r, r ? 0 : u->len / 2, r ? L"" : u->buf); CloseHandle(e); } if (dl) { LARGE_INTEGER z; z.QuadPart = 0; printf("nt.NtDelayExecution(0) %s\n", (ULONG)dl(0, &z) & 0x80000000 ? "error" : "ok"); }
    R("sys.IsProcessorFeaturePresent(10)", IsProcessorFeaturePresent(10)); R("sys.IsProcessorFeaturePresent(999)", IsProcessorFeaturePresent(999)); R("sys.GetErrorMode", GetErrorMode()); R("sys.SetErrorMode(1)", SetErrorMode(1)); R("sys.SetErrorMode(0)", SetErrorMode(0)); R("sys.GetACP is valid", IsValidCodePage(GetACP())); R("sys.IsDebuggerPresent", IsDebuggerPresent()); BOOL w = 9; R("sys.IsWow64Process", IsWow64Process(GetCurrentProcess(), &w)); printf("sys.wow64 = %d\n", w); DWORD len2 = 0; R("sys.GetLogicalProcessorInformation(0)", GetLogicalProcessorInformation(NULL, &len2)); MEMORYSTATUSEX ms = { .dwLength = 5 }; R("sys.GlobalMemoryStatusEx(bad size)", GlobalMemoryStatusEx(&ms)); R("sys.Beep-free QueryPerformanceFrequency", QueryPerformanceFrequency(&(LARGE_INTEGER){ 0 }));
}
static void t_r18(void) {
    HKEY h = NULL;
    DWORD cb = 0;
    R("r18.open.enum", RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE", 0, KEY_ENUMERATE_SUB_KEYS, &h));
    if (h) {
        R("r18.query.denied", RegQueryValueExW(h,L"VigilMissing_R18",NULL,NULL,NULL,&cb));
        RegCloseKey(h);
    }
    h = NULL;
    R("r18.open.query", RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE", 0, KEY_QUERY_VALUE, &h));
    if (h) {
        R("r18.query.missing", RegQueryValueExW(h,L"VigilMissing_R18",NULL,NULL,NULL,&cb));
        WCHAR buf[256]; cb = 256;
        R("r18.enum.denied", RegEnumKeyExW(h,0,buf,&cb,NULL,NULL,NULL,NULL));
        RegCloseKey(h);
    }
    HANDLE f;
    R("r18.file.missing", (f = CreateFileW(L"C:\\Windows\\VigilMissing_R18.tmp",GENERIC_READ,
        FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,NULL,OPEN_EXISTING,0,NULL)) != INVALID_HANDLE_VALUE);
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    DWORD got = 0;
    BYTE byte;
    R("r18.read.invalid", ReadFile(NULL,&byte,1,&got,NULL));
    R("r18.read.count", got);
}

int main(int argc, char **argv) {
    static const struct { const char *name; void (*fn)(void); } part[] = { { "handles", t_handles }, { "sync", t_sync }, { "threads", t_threads }, { "memory", t_memory }, { "files", t_files }, { "modules", t_modules }, { "registry", t_registry }, { "text", t_text }, { "window", t_window }, { "gdi", t_gdi }, { "net", t_net }, { "native", t_native } };
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc == 2 && !strcmp(argv[1],"r18")) { t_r18(); return 0; }
    for (unsigned i = 0; i < sizeof part / sizeof *part; i++) if (argc < 2 || !strcmp(argv[1], part[i].name)) { printf("[%s]\n", part[i].name); part[i].fn(); }
    return 0;
}
