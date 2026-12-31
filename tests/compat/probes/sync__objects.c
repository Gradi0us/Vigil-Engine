// Đối tượng đồng bộ của nhân: event, mutex, semaphore, chờ nhiều, SignalObjectAndWait, quyền, tên.
#include "../probe.h"

static HANDLE go(LPTHREAD_START_ROUTINE f, void *p) { return CreateThread(NULL, 0, f, p, 0, NULL); }
static DWORD join(HANDLE h) { DWORD c = 0xDEAD; if (!h) return c; if (WaitForSingleObject(h, 5000) == WAIT_OBJECT_0) GetExitCodeThread(h, &c); CloseHandle(h); return c; }
static DWORD run(LPTHREAD_START_ROUTINE f, void *p) { return join(go(f, p)); }
static HANDLE ev(BOOL manual, BOOL set) { return CreateEventW(NULL, manual, set, NULL); }

// ---- event ----
typedef struct { HANDLE h, ready; volatile LONG count; LONG order[8]; } Line;
typedef struct { Line *l; int id; } Seat;
static DWORD WINAPI seat_wait(void *p) {
    Seat *s = (Seat *)p;
    SetEvent(s->l->ready);
    if (WaitForSingleObject(s->l->h, 4000) != WAIT_OBJECT_0) return 1;
    s->l->order[InterlockedIncrement(&s->l->count) - 1] = s->id;
    return 0;
}
static void until(volatile LONG *v, LONG want) { for (int i = 0; i < 300 && *v < want; i++) Sleep(10); }
static void events(void) {
    Line l; Seat s[4]; HANDLE t[4];
    memset(&l, 0, sizeof l); l.h = ev(FALSE, FALSE); l.ready = ev(FALSE, FALSE);
    for (int i = 0; i < 4; i++) { s[i].l = &l; s[i].id = i; t[i] = go(seat_wait, &s[i]); WaitForSingleObject(l.ready, 3000); Sleep(60); }
    for (int i = 0; i < 4; i++) { SetEvent(l.h); until(&l.count, i + 1); Sleep(20); }
    P_NUM("auto event: number released", l.count);
    printf("auto event: order = %ld %ld %ld %ld\n", l.order[0], l.order[1], l.order[2], l.order[3]);
    WaitForMultipleObjects(4, t, TRUE, 5000); for (int i = 0; i < 4; i++) CloseHandle(t[i]);
    CloseHandle(l.h);

    l.h = ev(TRUE, FALSE); l.count = 0;
    for (int i = 0; i < 4; i++) { t[i] = go(seat_wait, &s[i]); WaitForSingleObject(l.ready, 3000); } Sleep(100);
    P_VAL("PulseEvent(manual, 4 waiting)", PulseEvent(l.h)); until(&l.count, 4); Sleep(30);
    P_NUM("pulse manual released", l.count); P_VAL("state after pulse", WaitForSingleObject(l.h, 0));
    SetEvent(l.h); WaitForMultipleObjects(4, t, TRUE, 5000); for (int i = 0; i < 4; i++) CloseHandle(t[i]);
    CloseHandle(l.h);

    l.h = ev(FALSE, FALSE); l.count = 0;
    for (int i = 0; i < 3; i++) { t[i] = go(seat_wait, &s[i]); WaitForSingleObject(l.ready, 3000); } Sleep(100);
    PulseEvent(l.h); Sleep(100); P_NUM("pulse auto released", l.count);
    for (int i = 0; i < 3; i++) { SetEvent(l.h); Sleep(40); }
    WaitForMultipleObjects(3, t, TRUE, 5000); for (int i = 0; i < 3; i++) CloseHandle(t[i]);
    CloseHandle(l.h); CloseHandle(l.ready);

    HANDLE h;
    P_OK("CreateEventEx(flags 4)", h = CreateEventExW(NULL, NULL, 4, EVENT_ALL_ACCESS)); if (h) CloseHandle(h);
    P_OK("CreateEventEx(access 0)", h = CreateEventExW(NULL, NULL, 0, 0));
    P_VAL("SetEvent(access 0)", SetEvent(h)); P_VAL("Wait(access 0)", WaitForSingleObject(h, 0)); if (h) CloseHandle(h);
    P_OK("CreateMutexEx(flags 2)", h = CreateMutexExW(NULL, NULL, 2, MUTEX_ALL_ACCESS)); if (h) CloseHandle(h);
    P_OK("CreateSemaphoreEx(flags 1)", h = CreateSemaphoreExW(NULL, 0, 1, NULL, 1, SEMAPHORE_ALL_ACCESS)); if (h) CloseHandle(h);
    P_OK("CreateSemaphoreEx(modify only)", h = CreateSemaphoreExW(NULL, 1, 2, NULL, 0, SEMAPHORE_MODIFY_STATE));
    P_VAL("Wait(semaphore, modify only)", WaitForSingleObject(h, 0)); P_VAL("Release(semaphore, modify only)", ReleaseSemaphore(h, 1, NULL)); if (h) CloseHandle(h);
    P_OK("CreateMutexEx(synchronize only)", h = CreateMutexExW(NULL, NULL, 0, SYNCHRONIZE));
    P_VAL("Wait(mutex, synchronize)", WaitForSingleObject(h, 0)); P_VAL("Release(mutex, synchronize)", ReleaseMutex(h)); if (h) CloseHandle(h);
}

// ---- mutex bị bỏ rơi ----
typedef struct { HANDLE a, b; int mode; } Two;
static DWORD WINAPI grab_and_die(void *p) { Two *t = (Two *)p; WaitForSingleObject(t->a, 2000); if (t->mode == 2) WaitForSingleObject(t->a, 2000); if (t->b) WaitForSingleObject(t->b, 2000); if (t->mode == 1) ExitThread(9); return 9; }
static DWORD WINAPI release_mutex(void *p) { SetLastError(0); return ReleaseMutex((HANDLE)p) ? 1000 : GetLastError(); }
static DWORD WINAPI try_mutex(void *p) { DWORD r = WaitForSingleObject((HANDLE)p, 0); if (r == WAIT_OBJECT_0) ReleaseMutex((HANDLE)p); return r; }
static void mutexes(void) {
    Two t; HANDLE m = CreateMutexW(NULL, FALSE, NULL), n = CreateMutexW(NULL, FALSE, NULL), e = ev(TRUE, TRUE); HANDLE h[3];
    for (int mode = 0; mode < 3; mode++) {
        char k[64]; t.a = m; t.b = NULL; t.mode = mode;
        sprintf(k, "owner exit code(%d)", mode); P_NUM(k, run(grab_and_die, &t));
        sprintf(k, "wait after owner died(%d)", mode); P_VAL(k, WaitForSingleObject(m, 1000));
        sprintf(k, "wait again(%d)", mode); P_VAL(k, WaitForSingleObject(m, 0));
        sprintf(k, "release 1(%d)", mode); P_VAL(k, ReleaseMutex(m)); sprintf(k, "release 2(%d)", mode); P_VAL(k, ReleaseMutex(m)); sprintf(k, "release 3(%d)", mode); P_VAL(k, ReleaseMutex(m));
    }
    t.a = m; t.b = n; t.mode = 0; run(grab_and_die, &t);
    h[0] = ev(FALSE, FALSE); h[1] = m; h[2] = n;
    P_VAL("wait any: abandoned at index 1", WaitForMultipleObjects(3, h, FALSE, 1000)); ReleaseMutex(m);
    P_VAL("wait any: abandoned at index 2", WaitForMultipleObjects(3, h, FALSE, 1000)); ReleaseMutex(n);
    P_VAL("wait any: free mutex", WaitForMultipleObjects(3, h, FALSE, 0)); ReleaseMutex(m);
    run(grab_and_die, &t); h[2] = e;
    P_VAL("wait all: one abandoned", WaitForMultipleObjects(2, h + 1, TRUE, 1000)); ReleaseMutex(m);
    P_VAL("wait: other abandoned", WaitForSingleObject(n, 0)); ReleaseMutex(n);
    CloseHandle(h[0]);
    WaitForSingleObject(m, 0);
    P_NUM("release from other thread", run(release_mutex, m)); P_NUM("try from other thread", run(try_mutex, m)); ReleaseMutex(m); P_NUM("try when free", run(try_mutex, m));
    P_VAL("ReleaseMutex(event)", ReleaseMutex(e)); P_VAL("SetEvent(mutex)", SetEvent(m));
    CloseHandle(m); CloseHandle(n); CloseHandle(e);
    P_VAL("ReleaseMutex(closed)", ReleaseMutex(m));
}

// ---- semaphore ----
static DWORD WINAPI sem_taker(void *p) { Line *l = (Line *)p; if (WaitForSingleObject(l->h, 4000) == WAIT_OBJECT_0) InterlockedIncrement(&l->count); return 0; }
static void semaphores(void) {
    Line l; HANDLE t[5]; LONG prev = -7; memset(&l, 0, sizeof l); l.h = CreateSemaphoreW(NULL, 0, 10, NULL);
    for (int i = 0; i < 5; i++) t[i] = go(sem_taker, &l); Sleep(120);
    P_VAL("release 3 to 5 waiting", ReleaseSemaphore(l.h, 3, &prev)); until(&l.count, 3); Sleep(60); P_NUM("previous", prev); P_NUM("woken", l.count);
    ReleaseSemaphore(l.h, 4, &prev); WaitForMultipleObjects(5, t, TRUE, 4000); P_NUM("woken all", l.count);
    for (int i = 0; i < 5; i++) CloseHandle(t[i]);
    int left = 0; while (left < 20 && WaitForSingleObject(l.h, 0) == WAIT_OBJECT_0) left++; P_NUM("left over", left);
    prev = -7; P_VAL("release -1", ReleaseSemaphore(l.h, -1, &prev)); P_NUM("previous after -1", prev);
    P_VAL("release 0", ReleaseSemaphore(l.h, 0, &prev)); P_NUM("previous after 0", prev);
    P_VAL("release 11 of 10", ReleaseSemaphore(l.h, 11, &prev)); P_NUM("previous after 11", prev); P_VAL("still empty", WaitForSingleObject(l.h, 0));
    P_VAL("release 10", ReleaseSemaphore(l.h, 10, &prev)); P_VAL("release MAXLONG", ReleaseSemaphore(l.h, MAXLONG, &prev)); P_NUM("previous when full", prev);
    CloseHandle(l.h);
    HANDLE s = NULL; P_OK("CreateSemaphore(MAXLONG)", s = CreateSemaphoreW(NULL, 0, MAXLONG, NULL)); if (s) CloseHandle(s);
}

// ---- chờ nhiều ----
typedef struct { HANDLE h[3]; DWORD n; BOOL all; DWORD ms; HANDLE ready; } Many;
static DWORD WINAPI many_wait(void *p) { Many *m = (Many *)p; SetEvent(m->ready); return WaitForMultipleObjects(m->n, m->h, m->all, m->ms); }
static void multiple(void) {
    HANDLE a = ev(FALSE, FALSE), b = ev(FALSE, FALSE), c = ev(TRUE, FALSE), ready = ev(FALSE, FALSE), h[70];
    Many m = { { 0 }, 2, TRUE, 4000, 0 }; m.h[0] = a; m.h[1] = b; m.ready = ready;
    HANDLE t = go(many_wait, &m); WaitForSingleObject(ready, 3000); Sleep(80);
    SetEvent(a); Sleep(50); P_VAL("pending wait all does not consume", WaitForSingleObject(a, 0)); // a vẫn lấy được
    SetEvent(b); Sleep(50); P_NUM("wait all still pending", WaitForSingleObject(t, 0)); SetEvent(a);
    P_NUM("wait all result", join(t)); P_VAL("a consumed", WaitForSingleObject(a, 0)); P_VAL("b consumed", WaitForSingleObject(b, 0));
    SetEvent(a); SetEvent(b); h[0] = b; h[1] = a; P_VAL("lowest index wins", WaitForMultipleObjects(2, h, FALSE, 0)); P_VAL("other left signalled", WaitForSingleObject(a, 0));
    h[0] = a; h[1] = a; h[2] = c;
    P_VAL("all with duplicates", WaitForMultipleObjects(2, h, TRUE, 0)); P_VAL("all with duplicates, 3", WaitForMultipleObjects(3, h, TRUE, 0)); SetEvent(a); P_VAL("any with duplicates", WaitForMultipleObjects(2, h, FALSE, 0));
    HANDLE dup = NULL; DuplicateHandle(GetCurrentProcess(), a, GetCurrentProcess(), &dup, 0, FALSE, DUPLICATE_SAME_ACCESS); h[1] = dup;
    P_VAL("all with duplicated handle", WaitForMultipleObjects(2, h, TRUE, 0)); CloseHandle(dup);
    h[0] = c; h[1] = NULL; P_VAL("NULL in list", WaitForMultipleObjects(2, h, FALSE, 0)); SetEvent(c); P_VAL("NULL in list, first ready", WaitForMultipleObjects(2, h, FALSE, 0));
    h[1] = GetCurrentProcess(); P_VAL("pseudo process in list", WaitForMultipleObjects(2, h, FALSE, 0)); h[1] = GetCurrentThread(); P_VAL("pseudo thread in list", WaitForMultipleObjects(2, h, FALSE, 0));
    P_VAL("Wait(pseudo process)", WaitForSingleObject(GetCurrentProcess(), 0)); P_VAL("Wait(pseudo thread)", WaitForSingleObject(GetCurrentThread(), 0));
    for (int i = 0; i < 70; i++) h[i] = c;
    P_VAL("count 0", WaitForMultipleObjects(0, h, FALSE, 0)); P_VAL("count 64", WaitForMultipleObjects(64, h, FALSE, 0)); P_VAL("count 65", WaitForMultipleObjects(65, h, FALSE, 0)); P_VAL("count -1", WaitForMultipleObjects(0xFFFFFFFF, h, FALSE, 0));
    h[0] = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 1); P_VAL("Wait(empty completion port)", WaitForSingleObject(h[0], 0));
    PostQueuedCompletionStatus(h[0], 1, 2, NULL); P_VAL("Wait(port with packet)", WaitForSingleObject(h[0], 0)); P_VAL("Wait(port with packet, again)", WaitForSingleObject(h[0], 0)); CloseHandle(h[0]);
    h[0] = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 4096, NULL); P_VAL("Wait(section)", WaitForSingleObject(h[0], 0)); CloseHandle(h[0]);
    CloseHandle(a); CloseHandle(b); CloseHandle(c); CloseHandle(ready);
    P_VAL("Wait(closed)", WaitForSingleObject(a, 0)); P_VAL("Wait(INVALID_HANDLE_VALUE)", WaitForSingleObject(INVALID_HANDLE_VALUE, 0));
}
// 64 luồng, mỗi luồng một event: kiểu bộ chia việc cũ
static DWORD WINAPI worker(void *p) { HANDLE *h = (HANDLE *)p; if (WaitForSingleObject(h[0], 4000)) return 1; SetEvent(h[1]); return 0; }
static void fanout(void) {
    HANDLE pair[64][2], done[64], t[64], start = ev(TRUE, FALSE); int good = 0;
    for (int i = 0; i < 64; i++) { pair[i][0] = start; pair[i][1] = done[i] = ev(FALSE, FALSE); t[i] = go(worker, pair[i]); }
    SetEvent(start); P_NUM("wait all 64 events", WaitForMultipleObjects(64, done, TRUE, 10000)); P_NUM("wait all 64 threads", WaitForMultipleObjects(64, t, TRUE, 10000));
    for (int i = 0; i < 64; i++) { DWORD c = 1; GetExitCodeThread(t[i], &c); good += c == 0; CloseHandle(t[i]); CloseHandle(done[i]); }
    P_NUM("threads ok", good); CloseHandle(start);
}

// ---- SignalObjectAndWait ----
static void NTAPI count_apc(ULONG_PTR p) { ++*(volatile LONG *)p; }
static void signal_wait(void) {
    HANDLE a = ev(FALSE, FALSE), b = ev(FALSE, FALSE), m = CreateMutexW(NULL, FALSE, NULL), s = CreateSemaphoreW(NULL, 1, 1, NULL); volatile LONG n = 0;
    P_VAL("event, timeout", SignalObjectAndWait(a, b, 10, FALSE)); P_VAL("first was set", WaitForSingleObject(a, 0));
    P_VAL("same event", SignalObjectAndWait(a, a, 0, FALSE));
    P_VAL("mutex not owned", SignalObjectAndWait(m, b, 0, FALSE)); WaitForSingleObject(m, 0); P_VAL("mutex owned", SignalObjectAndWait(m, b, 0, FALSE)); P_VAL("mutex now free", ReleaseMutex(m));
    P_VAL("semaphore full", SignalObjectAndWait(s, b, 0, FALSE)); WaitForSingleObject(s, 0); SetEvent(b); P_VAL("semaphore", SignalObjectAndWait(s, b, 0, FALSE)); P_VAL("semaphore count", WaitForSingleObject(s, 0));
    P_VAL("signal a thread", SignalObjectAndWait(GetCurrentThread(), b, 0, FALSE)); P_VAL("signal NULL", SignalObjectAndWait(NULL, b, 0, FALSE)); P_VAL("wait on NULL", SignalObjectAndWait(a, NULL, 0, FALSE)); P_VAL("signalled though wait failed", WaitForSingleObject(a, 0));
    QueueUserAPC(count_apc, GetCurrentThread(), (ULONG_PTR)&n); P_VAL("alertable", SignalObjectAndWait(a, b, 1000, TRUE)); P_NUM("apc ran", n);
    CloseHandle(a); CloseHandle(b); CloseHandle(m); CloseHandle(s);
}

// ---- tên và quyền ----
static void names(void) {
    HANDLE a, b; char longa[400]; wchar_t longw[400];
    P_OK("create plain", a = CreateEventW(NULL, TRUE, FALSE, L"VigilProbeN1")); P_OK("open with Local prefix", b = OpenEventW(SYNCHRONIZE, FALSE, L"Local\\VigilProbeN1")); P_VAL("set via read-only handle", SetEvent(b)); if (b) CloseHandle(b);
    P_OK("open with other case", b = OpenEventW(SYNCHRONIZE, FALSE, L"vigilprobeN1")); if (b) CloseHandle(b);
    P_OK("open via A", b = OpenEventA(EVENT_MODIFY_STATE, FALSE, "VigilProbeN1")); P_VAL("wait without synchronize", WaitForSingleObject(b, 0)); P_VAL("set", SetEvent(b)); if (b) CloseHandle(b); P_VAL("state seen", WaitForSingleObject(a, 0));
    P_OK("create existing, other args", b = CreateEventW(NULL, FALSE, FALSE, L"VigilProbeN1")); P_VAL("stays manual and set", WaitForSingleObject(b, 0)); P_VAL("stays manual and set 2", WaitForSingleObject(b, 0)); if (b) CloseHandle(b);
    P_OK("create semaphore same name", b = CreateSemaphoreW(NULL, 0, 1, L"VigilProbeN1")); if (b) CloseHandle(b);
    P_OK("create section same name", b = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 4096, L"VigilProbeN1")); if (b) CloseHandle(b);
    P_OK("create timer same name", b = CreateWaitableTimerW(NULL, FALSE, L"VigilProbeN1")); if (b) CloseHandle(b);
    CloseHandle(a); P_OK("open after last close", OpenEventW(SYNCHRONIZE, FALSE, L"VigilProbeN1"));
    P_OK("open NULL name", OpenEventW(SYNCHRONIZE, FALSE, NULL)); P_OK("open mutex NULL name", OpenMutexW(SYNCHRONIZE, FALSE, NULL)); P_OK("open semaphore NULL name", OpenSemaphoreW(SYNCHRONIZE, FALSE, NULL)); P_OK("open empty name", OpenEventW(SYNCHRONIZE, FALSE, L""));
    P_OK("create empty name", a = CreateEventW(NULL, TRUE, FALSE, L"")); P_OK("create empty name again", b = CreateEventW(NULL, TRUE, FALSE, L"")); if (a) CloseHandle(a); if (b) CloseHandle(b);
    P_OK("Global prefix", a = CreateMutexW(NULL, TRUE, L"Global\\VigilProbeG")); P_OK("Global seen from Local", OpenMutexW(SYNCHRONIZE, FALSE, L"Local\\VigilProbeG")); if (a) { ReleaseMutex(a); CloseHandle(a); }
    memset(longa, 'v', sizeof longa); longa[399] = 0; for (int i = 0; i < 400; i++) longw[i] = longa[i];
    P_OK("A name 399 chars", a = CreateEventA(NULL, TRUE, FALSE, longa)); if (a) CloseHandle(a); P_OK("W name 399 chars", a = CreateEventW(NULL, TRUE, FALSE, longw)); if (a) CloseHandle(a);
    P_OK("forward slash", a = CreateEventW(NULL, TRUE, FALSE, L"Vigil/Probe/x")); if (a) CloseHandle(a);
    P_OK("backslash", a = CreateEventW(NULL, TRUE, FALSE, L"VigilNo\\Probe")); if (a) CloseHandle(a);
    a = CreateMutexW(NULL, TRUE, L"VigilProbeM1"); P_OK("initial owner on existing", b = CreateMutexW(NULL, TRUE, L"VigilProbeM1")); P_VAL("release once", ReleaseMutex(b)); P_VAL("release twice", ReleaseMutex(b)); if (b) CloseHandle(b);
    Two t; t.a = a; t.b = NULL; t.mode = 0; run(grab_and_die, &t); P_VAL("named mutex abandoned", WaitForSingleObject(a, 1000)); ReleaseMutex(a); CloseHandle(a);
    a = CreateSemaphoreW(NULL, 2, 5, L"VigilProbeS1"); b = CreateSemaphoreW(NULL, 0, 1, L"VigilProbeS1"); LONG prev = -1; P_VAL("semaphore keeps first limits", ReleaseSemaphore(b, 3, &prev)); P_NUM("semaphore previous", prev); CloseHandle(a); CloseHandle(b);
    // Đối tượng có tên và không tên trong cùng một lượt chờ
    HANDLE h[2]; h[0] = CreateEventW(NULL, FALSE, TRUE, L"VigilProbeMix"); h[1] = ev(FALSE, TRUE); P_VAL("named with unnamed, all", WaitForMultipleObjects(2, h, TRUE, 0)); P_VAL("named with unnamed, consumed", WaitForMultipleObjects(2, h, FALSE, 0)); SetEvent(h[0]); P_VAL("named with unnamed, all missing one", WaitForMultipleObjects(2, h, TRUE, 20)); P_VAL("not consumed", WaitForSingleObject(h[0], 0)); CloseHandle(h[0]); CloseHandle(h[1]);
}
static void private_space(void) {
    HANDLE bd, ns, m, o; BYTE sid[SECURITY_MAX_SID_SIZE]; DWORD n = sizeof sid; CreateWellKnownSid(WinWorldSid, NULL, sid, &n);
    P_OK("CreateBoundaryDescriptor", bd = CreateBoundaryDescriptorW(L"VigilProbeBoundary", 0)); if (!bd) return;
    P_VAL("AddSIDToBoundaryDescriptor", AddSIDToBoundaryDescriptor(&bd, sid)); P_OK("open missing namespace", OpenPrivateNamespaceW(bd, L"vprobe"));
    P_OK("CreatePrivateNamespace", ns = CreatePrivateNamespaceW(NULL, bd, L"vprobe")); if (!ns) return;
    P_OK("mutex in namespace", m = CreateMutexW(NULL, FALSE, L"vprobe\\M")); P_OK("open in namespace", o = OpenMutexW(SYNCHRONIZE, FALSE, L"vprobe\\M")); if (o) CloseHandle(o); if (m) CloseHandle(m);
    P_VAL("ClosePrivateNamespace", ClosePrivateNamespace(ns, PRIVATE_NAMESPACE_FLAG_DESTROY)); DeleteBoundaryDescriptor(bd);
}

// ---- hỏi trạng thái qua ntdll ----
typedef LONG (NTAPI *QueryFn)(HANDLE, int, void *, ULONG, ULONG *);
static void queries(void) {
    HMODULE nt = GetModuleHandleW(L"ntdll.dll"); LONG d[4]; ULONG n; HANDLE h;
    QueryFn e = (QueryFn)GetProcAddress(nt, "NtQueryEvent"), m = (QueryFn)GetProcAddress(nt, "NtQueryMutant"), s = (QueryFn)GetProcAddress(nt, "NtQuerySemaphore");
    if (e) { for (int i = 0; i < 4; i++) { char k[48]; h = ev(i & 1, i >> 1); memset(d, 0x55, sizeof d); n = 0; sprintf(k, "NtQueryEvent(%d)", i); P_HR(k, e(h, 0, d, 8, &n)); printf("event info(%d) = %ld %ld %lu\n", i, d[0], d[1], n); CloseHandle(h); } } else P_SKIP("NtQueryEvent");
    if (m) {
        h = CreateMutexW(NULL, TRUE, NULL); WaitForSingleObject(h, 0); memset(d, 0, sizeof d); P_HR("NtQueryMutant", m(h, 0, d, 8, &n)); printf("mutant owned twice = %ld %d %d\n", d[0], ((BYTE *)d)[4], ((BYTE *)d)[5]);
        ReleaseMutex(h); ReleaseMutex(h); Two t; t.a = h; t.b = NULL; t.mode = 0; run(grab_and_die, &t); m(h, 0, d, 8, &n); printf("mutant abandoned = %ld %d %d\n", d[0], ((BYTE *)d)[4], ((BYTE *)d)[5]); CloseHandle(h);
    } else P_SKIP("NtQueryMutant");
    if (s) { h = CreateSemaphoreW(NULL, 2, 7, NULL); P_HR("NtQuerySemaphore", s(h, 0, d, 8, &n)); printf("semaphore info = %ld %ld\n", d[0], d[1]); P_HR("NtQuerySemaphore(size 4)", s(h, 0, d, 4, &n)); CloseHandle(h); } else P_SKIP("NtQuerySemaphore");
}

#pragma comment(lib, "advapi32.lib")
PROBE_MAIN({ "events", events }, { "mutexes", mutexes }, { "semaphores", semaphores }, { "multiple", multiple }, { "fanout", fanout }, { "signal_wait", signal_wait }, { "names", names }, { "private_space", private_space }, { "queries", queries })
