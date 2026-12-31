// R21.5 IOCP mixed dequeue and suspended thread lifecycle probe.
// cl /nologo /MT /O2 /W4 /WX engine\guest\ref665.c
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>

enum { THREADS = 4, EACH = 25000, TOTAL = THREADS * EACH };
static HANDLE port, start;
static DWORD tls;
static OVERLAPPED ops[TOTAL];
static DWORD ids[THREADS], next[THREADS];

static ULONG_PTR key_of(DWORD id) {
    return (ULONG_PTR)0x8123456700000000ULL | id;
}

static DWORD WINAPI producer(void *ptr) {
    DWORD k = (DWORD)(ULONG_PTR)ptr;
    if (GetCurrentThreadId() != ids[k] || TlsGetValue(tls) != NULL) return 1;
    if (!TlsSetValue(tls, &ids[k])) return 2;
    if (WaitForSingleObject(start, 10000) != WAIT_OBJECT_0) return 3;
    for (DWORD i = 0; i < EACH; i++) {
        DWORD id = EACH*k + i;
        if (!PostQueuedCompletionStatus(port, id, key_of(id), &ops[id])) return 4;
    }
    return TlsGetValue(tls) == &ids[k] ? 100+k : 5;
}

#define REQUIRE(x) do { if (!(x)) { printf("FAIL665 line=%d error=%lu\n",__LINE__,GetLastError());return 1; } } while(0)

int main(void) {
    HANDLE threads[THREADS];
    DWORD status;
    tls = TlsAlloc();
    REQUIRE(tls != TLS_OUT_OF_INDEXES && TlsSetValue(tls, &tls));
    port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, NULL, 0, 1);
    start = CreateEventW(NULL, TRUE, FALSE, NULL);
    REQUIRE(port && start);
    for (DWORD i = 0; i < THREADS; i++) {
        threads[i] = CreateThread(NULL, 0, producer, (void *)(ULONG_PTR)i,
                                  CREATE_SUSPENDED, &ids[i]);
        REQUIRE(threads[i] && ids[i] && GetThreadId(threads[i]) == ids[i]);
        REQUIRE(GetExitCodeThread(threads[i], &status) && status == STILL_ACTIVE);
        REQUIRE(WaitForSingleObject(threads[i], 0) == WAIT_TIMEOUT);
        REQUIRE(ResumeThread(threads[i]) == 1);
    }
    REQUIRE(SetEvent(start));
    for (ULONG count = 0, round = 0; count < TOTAL; round++) {
        OVERLAPPED_ENTRY batch[37];
        ULONG n = 1;
        if (round & 1) {
            REQUIRE(GetQueuedCompletionStatusEx(port, batch, 37, &n, 10000, FALSE));
        } else {
            REQUIRE(GetQueuedCompletionStatus(port, &batch[0].dwNumberOfBytesTransferred,
                    &batch[0].lpCompletionKey, &batch[0].lpOverlapped, 10000));
        }
        REQUIRE(n && n <= 37 && n <= TOTAL-count);
        for (ULONG j = 0; j < n; j++) {
            DWORD id = batch[j].dwNumberOfBytesTransferred;
            REQUIRE(id < TOTAL && batch[j].lpCompletionKey == key_of(id));
            REQUIRE(batch[j].lpOverlapped == &ops[id]);
            REQUIRE(next[id/EACH] == id%EACH);
            next[id/EACH]++;
        }
        count += n;
    }
    REQUIRE(WaitForMultipleObjects(THREADS, threads, TRUE, 10000) == WAIT_OBJECT_0);
    for (DWORD i = 0; i < THREADS; i++) {
        REQUIRE(next[i] == EACH && GetExitCodeThread(threads[i], &status) && status == 100+i);
        REQUIRE(CloseHandle(threads[i]));
    }
    ULONG_PTR key;
    DWORD bytes;
    OVERLAPPED *ov = &ops[0];
    REQUIRE(!GetQueuedCompletionStatus(port, &bytes, &key, &ov, 0) &&
            GetLastError() == WAIT_TIMEOUT && !ov);
    REQUIRE(TlsGetValue(tls) == &tls && TlsFree(tls));
    REQUIRE(CloseHandle(port) && CloseHandle(start));
    puts("QA665 posted=100000 ordered=100000 remaining=0 mixed=1 key64=1 threads=4 tls=1");
    return 0;
}
