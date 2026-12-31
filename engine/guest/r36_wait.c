/* R36. Public Win32 waiting and thread query contracts in our own process.
   All timeouts are bounded, no input files, networking or elevated rights. */
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <stdio.h>

static unsigned checks;
enum { LIMIT = 5000, SENTINEL = 0x4a02 };
#define CHECK(x) do { ++checks; if (!(x)) { \
    DWORD failure = GetLastError(); \
    printf("FAIL r36_wait line=%d le=%lu %s\n", __LINE__, failure, #x); \
    ExitProcess(2); } } while (0)
#define FAILS(x, e) do { SetLastError(SENTINEL); CHECK(!(x)); CHECK(GetLastError() == (e)); } while (0)

static HANDLE event(BOOL manual) {
    HANDLE h = CreateEventW(NULL, manual, FALSE, NULL);
    CHECK(h != NULL);
    return h;
}

static void thread_info(void) {
    HANDLE thread = GetCurrentThread(), other = event(TRUE);
    BOOL pending = SENTINEL;
    FAILS(GetThreadIOPendingFlag(NULL, &pending), ERROR_INVALID_HANDLE);
    CHECK(pending == SENTINEL);
    FAILS(GetThreadIOPendingFlag(other, &pending), ERROR_INVALID_HANDLE);
    CHECK(pending == SENTINEL);
    SetLastError(SENTINEL);
    CHECK(GetThreadIOPendingFlag(thread, &pending));
    CHECK(!pending && GetLastError() == SENTINEL);
    CHECK(CloseHandle(other));

    DWORD mem[2] = { 1, SENTINEL };
    for (DWORD n = 0; n <= 8; ++n) {
        if (n == sizeof(DWORD)) continue;
        FAILS(GetThreadInformation(thread, ThreadMemoryPriority, mem, n), ERROR_BAD_LENGTH);
        CHECK(mem[0] == 1 && mem[1] == SENTINEL);
        FAILS(SetThreadInformation(thread, ThreadMemoryPriority, mem, n), ERROR_BAD_LENGTH);
    }
    DWORD before = 0;
    CHECK(GetThreadInformation(thread, ThreadMemoryPriority, &before, sizeof before));
    CHECK(before >= 1 && before <= 5);
    for (DWORD n = 0; n <= 6; ++n) {
        if (n == 0 || n == 6) {
            FAILS(SetThreadInformation(thread, ThreadMemoryPriority, &n, sizeof n), ERROR_INVALID_PARAMETER);
        } else {
            CHECK(SetThreadInformation(thread, ThreadMemoryPriority, &n, sizeof n));
            CHECK(GetThreadInformation(thread, ThreadMemoryPriority, mem, sizeof(DWORD)));
            CHECK(mem[0] == n && mem[1] == SENTINEL);
        }
    }
    CHECK(SetThreadInformation(thread, ThreadMemoryPriority, &before, sizeof before));

    DWORD power[4] = { 1, 0, 0, SENTINEL };
    for (DWORD n = 0; n <= 16; n += 4) {
        if (n != 12) FAILS(GetThreadInformation(thread, ThreadPowerThrottling, power, n), ERROR_BAD_LENGTH);
        if (n < 12) FAILS(SetThreadInformation(thread, ThreadPowerThrottling, power, n), ERROR_INVALID_PARAMETER);
    }
    const DWORD pairs[][2] = { {1,1}, {1,0}, {0,0} };
    for (unsigned i = 0; i < sizeof pairs / sizeof *pairs; ++i) {
        DWORD request[3] = {1, pairs[i][0], pairs[i][1]};
        CHECK(SetThreadInformation(thread, ThreadPowerThrottling, request, sizeof request));
        DWORD invalid[][3] = { {2,0,0}, {1,2,0}, {1,0,1}, {1,1,2} };
        for (unsigned j = 0; j < sizeof invalid / sizeof *invalid; ++j)
            FAILS(SetThreadInformation(thread, ThreadPowerThrottling, invalid[j], 12), ERROR_INVALID_PARAMETER);
        power[1] = power[2] = SENTINEL;
#ifdef _WIN64
        CHECK(GetThreadInformation(thread, ThreadPowerThrottling, power, 12));
        CHECK(power[0] == 1 && power[1] == pairs[i][0] && power[2] == pairs[i][1]);
#else
        /* Windows 11 WOW64 on this reference host rejects the getter. */
        FAILS(GetThreadInformation(thread, ThreadPowerThrottling, power, 12), ERROR_INVALID_PARAMETER);
#endif
        CHECK(power[3] == SENTINEL);
    }
    power[0] = 2;
    FAILS(GetThreadInformation(thread, ThreadPowerThrottling, power, 12), ERROR_INVALID_PARAMETER);
    printf("thread_info checks=%u\n", checks);
}

typedef struct {
    HANDLE first, second, release, done;
    volatile LONG calls, completed, errors, result[2];
} Pair;

static void CALLBACK notify(void *arg, BOOLEAN timed) {
    Pair *p = arg;
    LONG n = InterlockedIncrement(&p->calls);
    if (n <= 2) {
        InterlockedExchange(&p->result[n - 1], !!timed);
        if (!SetEvent(n == 1 ? p->first : p->second))
            InterlockedIncrement(&p->errors);
    }
    if (n == 1 && WaitForSingleObject(p->release, 3 * LIMIT) != WAIT_OBJECT_0)
        InterlockedIncrement(&p->errors);
    InterlockedIncrement(&p->completed);
}

static void invalid_targets(void) {
    HANDLE targets[] = {NULL, GetCurrentProcess(), GetCurrentThread()};
    Pair p = {0};
    for (unsigned i = 0; i < sizeof targets / sizeof *targets; ++i) {
        HANDLE reg = INVALID_HANDLE_VALUE;
        FAILS(RegisterWaitForSingleObject(&reg, targets[i], notify, &p, INFINITE, WT_EXECUTEONLYONCE),
              ERROR_INVALID_PARAMETER);
        CHECK(reg == NULL);
    }
}

/* One active callback must not serialize an auto-reset wait's next signal
   or its next timeout. Completion must still wait for the first callback. */
static void repeating(DWORD ms, BOOL timeout) {
    Pair p = {0};
    p.first = event(TRUE); p.second = event(TRUE);
    p.release = event(TRUE); p.done = event(TRUE);
    HANDLE source = event(FALSE), reg = NULL;
    CHECK(SetEvent(source));
    CHECK(RegisterWaitForSingleObject(&reg, source, notify, &p, ms, 0));
    CHECK(WaitForSingleObject(p.first, LIMIT) == WAIT_OBJECT_0);
    if (!timeout) CHECK(SetEvent(source));
    CHECK(WaitForSingleObject(p.second, LIMIT) == WAIT_OBJECT_0);
    FAILS(UnregisterWaitEx(reg, p.done), ERROR_IO_PENDING);
    CHECK(WaitForSingleObject(p.done, 0) == WAIT_TIMEOUT);
    CHECK(SetEvent(p.release));
    CHECK(WaitForSingleObject(p.done, LIMIT) == WAIT_OBJECT_0);
    CHECK(p.calls >= 2 && (timeout || p.calls == 2));
    CHECK(p.calls == p.completed && p.errors == 0);
    CHECK(p.result[0] == 0 && p.result[1] == timeout);
    CHECK(CloseHandle(source) && CloseHandle(p.done) && CloseHandle(p.release));
    CHECK(CloseHandle(p.first) && CloseHandle(p.second));
    printf("repeat ms=%lu second_timeout=%d callbacks=%ld checks=%u\n", ms, timeout, p.completed, checks);
}

static DWORD WINAPI worker(void *gate) {
    return WaitForSingleObject(gate, LIMIT) == WAIT_OBJECT_0 ? 42 : 43;
}

/* A real thread handle supports one-shot registration before and after exit.
   Only the selected target's exit may trigger the callback. */
static void one_shot(BOOL after_exit) {
    Pair p = {0};
    p.first = event(TRUE); p.second = event(TRUE);
    p.release = event(TRUE); p.done = event(TRUE);
    HANDLE gate = event(TRUE);
    HANDLE target = CreateThread(NULL, 0, worker, gate, 0, NULL), reg = NULL;
    CHECK(target != NULL);
    if (after_exit) CHECK(SetEvent(gate) && WaitForSingleObject(target, LIMIT) == WAIT_OBJECT_0);
    CHECK(RegisterWaitForSingleObject(&reg, target, notify, &p, INFINITE, WT_EXECUTEONLYONCE));
    if (!after_exit) {
        CHECK(WaitForSingleObject(p.first, 0) == WAIT_TIMEOUT);
        CHECK(SetEvent(gate));
    }
    CHECK(WaitForSingleObject(p.first, LIMIT) == WAIT_OBJECT_0);
    DWORD code = 0;
    CHECK(GetExitCodeThread(target, &code) && code == 42);
    FAILS(UnregisterWaitEx(reg, p.done), ERROR_IO_PENDING);
    CHECK(WaitForSingleObject(p.done, 0) == WAIT_TIMEOUT);
    CHECK(SetEvent(p.release) && WaitForSingleObject(p.done, LIMIT) == WAIT_OBJECT_0);
    CHECK(p.calls == 1 && p.completed == 1 && !p.errors && !p.result[0]);
    CHECK(CloseHandle(target) && CloseHandle(gate));
    CHECK(CloseHandle(p.first) && CloseHandle(p.second));
    CHECK(CloseHandle(p.release) && CloseHandle(p.done));
    printf("thread after_exit=%d checks=%u\n", after_exit, checks);
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    thread_info();
    invalid_targets();
    one_shot(FALSE);
    one_shot(TRUE);
    repeating(INFINITE, FALSE);
    repeating(10000, FALSE);
    repeating(200, TRUE);
    printf("PASS r36_wait bits=%u checks=%u errors=0\n", (unsigned)(8 * sizeof(void *)), checks);
    return 0;
}
