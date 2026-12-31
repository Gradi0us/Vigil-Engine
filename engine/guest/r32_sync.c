#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>

#define CHECK(test) do { if (!(test)) { printf("FAIL line %d  %s\n", __LINE__, #test); return 1; } } while (0)

typedef LONG (NTAPI *ChangeEvent)(HANDLE, LONG *);
static ChangeEvent nt_set, nt_reset, nt_pulse;
static HANDLE gate, event, sem;

static int check_event(BOOL manual) {
    HANDLE h = CreateEventW(NULL, manual, FALSE, NULL);
    CHECK(h);
    LONG old = -1;
    CHECK(nt_set(h, &old) == 0 && old == 0);
    CHECK(nt_set(h, &old) == 0 && old == 1);
    CHECK(WaitForSingleObject(h, 0) == WAIT_OBJECT_0);
    old = -1;
    CHECK(nt_reset(h, &old) == 0 && old == manual);
    old = -1;
    CHECK(nt_reset(h, &old) == 0 && old == 0);
    CHECK(nt_set(h, NULL) == 0);
    CHECK(nt_pulse(h, &old) == 0 && old == 1);
    CHECK(WaitForSingleObject(h, 0) == WAIT_TIMEOUT);
    CHECK(nt_pulse(h, &old) == 0 && old == 0);
    CHECK(nt_reset(h, NULL) == 0);
    CHECK(CloseHandle(h));
    return 0;
}

// Each winner sets one bit. The main thread checks the totals after joining.
static DWORD WINAPI compete(void *unused) {
    (void)unused;
    LONG old = -1;
    if (WaitForSingleObject(gate, 5000) != WAIT_OBJECT_0) return 4;
    if (nt_set(event, &old) != 0 || (old != 0 && old != 1)) return 8;
    DWORD r = SignalObjectAndWait(sem, gate, 0, FALSE);
    if (r == WAIT_OBJECT_0) return 2 | !old;
    if (r == WAIT_FAILED && GetLastError() == ERROR_TOO_MANY_POSTS) return !old;
    return 16;
}

int main(void) {
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    CHECK(nt);
    nt_set = (ChangeEvent)(void *)GetProcAddress(nt, "NtSetEvent");
    nt_reset = (ChangeEvent)(void *)GetProcAddress(nt, "NtResetEvent");
    nt_pulse = (ChangeEvent)(void *)GetProcAddress(nt, "NtPulseEvent");
    CHECK(nt_set && nt_reset && nt_pulse);
    CHECK(check_event(FALSE) == 0);
    CHECK(check_event(TRUE) == 0);

    gate = CreateEventW(NULL, TRUE, FALSE, NULL);
    event = CreateEventW(NULL, TRUE, FALSE, NULL);
    sem = CreateSemaphoreW(NULL, 0, 1, NULL);
    CHECK(gate && event && sem);
    enum { N = 8 };
    HANDLE workers[N];
    for (int i = 0; i < N; ++i) {
        workers[i] = CreateThread(NULL, 0, compete, NULL, 0, NULL);
        CHECK(workers[i]);
    }
    CHECK(SetEvent(gate));
    CHECK(WaitForMultipleObjects(N, workers, TRUE, 10000) == WAIT_OBJECT_0);
    int setters = 0, posters = 0;
    for (int i = 0; i < N; ++i) {
        DWORD bits;
        CHECK(GetExitCodeThread(workers[i], &bits) && bits < 4);
        setters += bits & 1;
        posters += bits >> 1;
        CHECK(CloseHandle(workers[i]));
    }
    CHECK(setters == 1 && posters == 1);
    CHECK(WaitForSingleObject(sem, 0) == WAIT_OBJECT_0);
    CHECK(WaitForSingleObject(sem, 0) == WAIT_TIMEOUT);
    CHECK(CloseHandle(sem) && CloseHandle(event) && CloseHandle(gate));
    puts("PASS r32_sync");
    return 0;
}
