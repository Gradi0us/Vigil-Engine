// Public, process-local Win32 waits. Same binary for Windows and Vigil.
// No external network or other processes. Bound every wait in the fixture.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>

static unsigned checks;
#define CHECK(x) do { ++checks; if (!(x)) { \
    printf("ERR syncwait line=%u last=%lu\n", (unsigned)__LINE__, GetLastError()); return 1; } \
} while (0)

static struct {
    DWORD before;
    SRWLOCK lock;
    DWORD gap;
    CONDITION_VARIABLE cv;
    DWORD after;
} gate = {0x1357, SRWLOCK_INIT, 0x2468, CONDITION_VARIABLE_INIT, 0x789a};
static BOOL released;
static LONG apc_seen;
static void CALLBACK notice(ULONG_PTR value) {
    if (value == 42) InterlockedIncrement(&apc_seen);
}
static DWORD WINAPI worker(void *p) {
    HANDLE ready = p;
    AcquireSRWLockExclusive(&gate.lock);
    if (!SetEvent(ready)) return 2;
    while (!released)
        if (!SleepConditionVariableSRW(&gate.cv, &gate.lock, 2000, 0)) {
            ReleaseSRWLockExclusive(&gate.lock);
            return 3;
        }
    ReleaseSRWLockExclusive(&gate.lock);
    return 17;
}

static int wake_workers(int count) {
    HANDLE threads[4], ready[4];
    released = FALSE;
    for (int i = 0; i < count; ++i) {
        CHECK((ready[i] = CreateEventW(NULL, TRUE, FALSE, NULL)));
        CHECK((threads[i] = CreateThread(NULL, 0, worker, ready[i], 0, NULL)));
    }
    CHECK(WaitForMultipleObjects(count, ready, TRUE, 3000) == WAIT_OBJECT_0);
    AcquireSRWLockExclusive(&gate.lock);
    released = TRUE;
    if (count == 1) WakeConditionVariable(&gate.cv);
    else WakeAllConditionVariable(&gate.cv);
    ReleaseSRWLockExclusive(&gate.lock);
    CHECK(WaitForMultipleObjects(count, threads, TRUE, 3000) == WAIT_OBJECT_0);
    for (int i = 0; i < count; ++i) {
        DWORD code;
        CHECK(GetExitCodeThread(threads[i], &code) && code == 17);
        CloseHandle(threads[i]);
        CloseHandle(ready[i]);
    }
    CHECK(gate.before == 0x1357 && gate.gap == 0x2468 && gate.after == 0x789a);
    return 0;
}

int main(void) {
    setvbuf(stdout, NULL, _IONBF, 0);
    ULONGLONG t = GetTickCount64();
    Sleep(80);
    CHECK(GetTickCount64() - t >= 48);
    CHECK(QueueUserAPC(notice, GetCurrentThread(), 42));
    CHECK(SleepEx(20, FALSE) == 0 && !apc_seen);
    CHECK(SleepEx(500, TRUE) == WAIT_IO_COMPLETION && apc_seen == 1);
    for (int shared = 0; shared < 2; ++shared) {
        if (shared) AcquireSRWLockShared(&gate.lock);
        else AcquireSRWLockExclusive(&gate.lock);
        t = GetTickCount64();
        BOOL ok = SleepConditionVariableSRW(&gate.cv, &gate.lock, 60,
                                            shared ? CONDITION_VARIABLE_LOCKMODE_SHARED : 0);
        DWORD status = GetLastError();
        if (shared) ReleaseSRWLockShared(&gate.lock);
        else ReleaseSRWLockExclusive(&gate.lock);
        CHECK(!ok && status == ERROR_TIMEOUT);
        CHECK(GetTickCount64() - t >= 28);
        CHECK(TryAcquireSRWLockExclusive(&gate.lock));
        ReleaseSRWLockExclusive(&gate.lock);
    }
    if (wake_workers(1) || wake_workers(4)) return 1;
    WSADATA state;
    CHECK(!WSAStartup(MAKEWORD(2,2), &state));
    WSAEVENT events[2] = {WSACreateEvent(), WSACreateEvent()};
    CHECK(events[0] && events[1]);
    CHECK(WSAWaitForMultipleEvents(2, events, FALSE, 40, FALSE) == WSA_WAIT_TIMEOUT);
    CHECK(WSASetEvent(events[1]));
    CHECK(WSAWaitForMultipleEvents(2, events, FALSE, 50, FALSE) == WSA_WAIT_EVENT_0 + 1);
    CHECK(WSAWaitForMultipleEvents(2, events, TRUE, 0, FALSE) == WSA_WAIT_TIMEOUT);
    CHECK(WSASetEvent(events[0]));
    CHECK(WSAWaitForMultipleEvents(2, events, TRUE, 50, FALSE) == WSA_WAIT_EVENT_0);
    CHECK(WSAResetEvent(events[0]) && WSAResetEvent(events[1]));
    CHECK(QueueUserAPC(notice, GetCurrentThread(), 42));
    CHECK(WSAWaitForMultipleEvents(2, events, FALSE, 500, TRUE) == WSA_WAIT_IO_COMPLETION);
    CHECK(apc_seen == 2);
    CHECK(WSACloseEvent(events[0]) && WSACloseEvent(events[1]));
    CHECK(!WSACleanup());
    printf("QA syncwait width=%u checks=%u errors=0\n", (unsigned)sizeof(void *) * 8, checks);
    return 0;
}
