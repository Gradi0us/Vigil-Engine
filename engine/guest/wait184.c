#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>

static HANDLE entered, release_cb;
static volatile LONG finished;
static VOID CALLBACK callback(PVOID arg, BOOLEAN timeout) {
    (void)arg;
    SetEvent(entered);
    if (WaitForSingleObject(release_cb, 5000) == WAIT_OBJECT_0)
        InterlockedExchange(&finished, timeout ? 2 : 1);
}

int main(void) {
    HANDLE trigger = CreateEventW(NULL, FALSE, FALSE, NULL);
    HANDLE done = CreateEventW(NULL, TRUE, FALSE, NULL);
    HANDLE reg = NULL;
    entered = CreateEventW(NULL, FALSE, FALSE, NULL);
    release_cb = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!trigger || !done || !entered || !release_cb) return 2;
    for (int i = 0; i < 20; ++i) {
        ResetEvent(done);
        InterlockedExchange(&finished, 0);
        if (!RegisterWaitForSingleObject(&reg, trigger, callback, NULL,
                i % 2 ? 10 : INFINITE, WT_EXECUTEONLYONCE)) return 3;
        if (!(i % 2)) {
            if (WaitForSingleObject(entered, 15) != WAIT_TIMEOUT) return 6;
            SetEvent(trigger);
        }
        if (WaitForSingleObject(entered, 3000) != WAIT_OBJECT_0) return 4;
        SetLastError(0);
        BOOL ok = UnregisterWaitEx(reg, done);
        DWORD error = GetLastError(), early = WaitForSingleObject(done, 0);
        SetEvent(release_cb);
        DWORD late = WaitForSingleObject(done, 3000);
        if (i < 2) printf("ok=%d error=%lu early=%lu late=%lu callback=%ld\n",
                          ok, error, early, late, finished);
        if (early != WAIT_TIMEOUT || late != WAIT_OBJECT_0 ||
            finished != 1 + i % 2 || ok || error != ERROR_IO_PENDING) return 5;
    }
    CloseHandle(entered); CloseHandle(release_cb); CloseHandle(trigger); CloseHandle(done);
    puts("PASS 20");
    return 0;
}
