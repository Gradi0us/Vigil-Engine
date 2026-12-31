// Windows x64 / WOW64 reference. Run in a fresh process, without helper threads.
// In an x86 or x64 MSVC tools prompt: cl /O2 /MT /std:c11 client_gsthreadinfo.c
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

typedef LONG (NTAPI *Query)(HANDLE, ULONG, void *, ULONG, ULONG *);
typedef union {
    BYTE bytes[64];
    ULONG value;
    ULONGLONG ticks[4];
    LPTHREAD_START_ROUTINE start;
} Buffer;
enum {
    Times = 1, StartAddress = 9, LastThread = 12, DisableBoost = 14,
    IoPending = 16, IoPriority = 22, CycleTime = 23, PagePriority = 24,
    SuspendCount = 35
};
static Query query;
static unsigned checks, failures;
static ULONG current_class, capacity;
static const char *phase;

#define CHECK(cond) do { ++checks; if (!(cond)) { \
    ++failures; printf("FAIL %s class=%lu size=%lu line=%d %s\n", \
                        phase, current_class, capacity, __LINE__, #cond); \
} } while (0)

static DWORD WINAPI worker(void *ignored) {
    (void)ignored;
    return 23;
}

static void query_one(HANDLE thread, ULONG cls, ULONG cap, ULONG size,
                      ULONG expected_status, ULONG expected_length, Buffer *b) {
    ULONG n = 0x12345678;
    ULONG status;
    current_class = cls;
    capacity = cap;
    memset(b, 0xa5, sizeof(*b));
    status = (ULONG)query(thread, cls, b, cap, &n);
    if (status != expected_status || n != expected_length)
        printf("observed status=%08lx length=%08lx expected=%08lx/%08lx\n",
               status, n, expected_status, expected_length);
    CHECK(status == expected_status);
    CHECK(n == expected_length);
    ULONG i = expected_status ? 0 : size;
    while (i < sizeof b->bytes && b->bytes[i] == 0xa5) ++i;
    CHECK(i == sizeof b->bytes);
}

static void check_sizes(HANDLE thread) {
    static const struct { ULONG cls, size, wow_bad_length; } fixed[] = {
        { Times, 32, 0 },
        { StartAddress, sizeof(void *), 0xfffffffcUL },
        { LastThread, 4, 0x12345678 },
        { DisableBoost, 4, 0x12345678 },
        { IoPending, 4, 0x12345678 },
        { IoPriority, 4, 0x12345678 },
        { CycleTime, 16, 0 },
        { PagePriority, 4, 0x12345678 },
        { SuspendCount, 4, 0x12345678 }
    };
    Buffer b;
    for (unsigned i = 0; i < sizeof fixed / sizeof *fixed; ++i) {
        ULONG size = fixed[i].size;
        ULONG lengths[] = { 0, size - 1, size + 1, sizeof b };
        for (unsigned j = 0; j < sizeof lengths / sizeof *lengths; ++j)
            query_one(thread, fixed[i].cls, lengths[j], size, 0xc0000004UL,
                      sizeof(void *) == 4 ? fixed[i].wow_bad_length : 0x12345678, &b);
        memset(&b, 0xa5, sizeof b);
        capacity = size;
        CHECK(query(thread, fixed[i].cls, &b, size, NULL) == 0);
    }
    // ThreadPriority, ThreadBasePriority and ThreadAffinityMask are set-only.
    for (ULONG cls = 2; cls <= 4; ++cls)
        query_one(thread, cls, cls == 4 ? sizeof(void *) : 4, 0,
                  0xc0000003UL, 0x12345678, &b);
}

static void check_worker(HANDLE thread, int exited) {
    Buffer b;
    FILETIME created, ended, kernel, user;
    BOOL disabled = FALSE;
    DWORD code = 0;
    ULONGLONG cycles = 0;
    phase = exited ? "exited" : "suspended";

    query_one(thread, Times, 32, 32, 0, 32, &b);
    CHECK(GetThreadTimes(thread, &created, &ended, &kernel, &user));
    CHECK(b.ticks[0] != 0 && !memcmp(&created, &b.ticks[0], sizeof created));
    CHECK(exited ? b.ticks[1] >= b.ticks[0] : b.ticks[1] == 0);
    if (exited) CHECK(!memcmp(&ended, &b.ticks[1], sizeof ended));
    CHECK(GetExitCodeThread(thread, &code));
    CHECK(code == (exited ? 23UL : STILL_ACTIVE));

    query_one(thread, StartAddress, sizeof(void *), sizeof(void *), 0, sizeof(void *), &b);
    CHECK(b.start == worker);
    query_one(thread, LastThread, 4, 4, 0, 4, &b);
    CHECK(b.value == (ULONG)exited);
    query_one(thread, DisableBoost, 4, 4, 0, 4, &b);
    CHECK(GetThreadPriorityBoost(thread, &disabled));
    CHECK(b.value == (ULONG)!!disabled);
    query_one(thread, IoPending, 4, 4, 0, 4, &b);
    CHECK(b.value == 0);
    query_one(thread, IoPriority, 4, 4, 0, 4, &b);
    CHECK(b.value <= 4);
    printf("%s io=%lu ", phase, b.value);
    query_one(thread, PagePriority, 4, 4, 0, 4, &b);
    CHECK(b.value >= 1 && b.value <= 5);
    printf("page=%lu\n", b.value);
    query_one(thread, CycleTime, 16, 16, 0, 16, &b);
    CHECK(QueryThreadCycleTime(thread, &cycles));
    CHECK(b.ticks[0] <= cycles);
    query_one(thread, SuspendCount, 4, 4, 0, 4, &b);
    CHECK(b.value == (ULONG)!exited);
}

int main(void) {
    query = (Query)(void *)GetProcAddress(GetModuleHandleW(L"ntdll.dll"),
                                         "NtQueryInformationThread");
    if (!query) return 2;
    HANDLE thread = CreateThread(NULL, 0, worker, NULL, CREATE_SUSPENDED, NULL);
    if (!thread) return 3;
    phase = "sizes";
    check_sizes(thread);
    check_worker(thread, 0);
    if (ResumeThread(thread) != 1 || WaitForSingleObject(thread, 5000) != WAIT_OBJECT_0) {
        CloseHandle(thread);
        return 4;
    }
    check_worker(thread, 1);
    CHECK(CloseHandle(thread));
    printf("GSTHREADINFO bits=%u checks=%u failures=%u\n",
           (unsigned)sizeof(void *) * 8, checks, failures);
    return failures != 0;
}
