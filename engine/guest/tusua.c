// Không gọi FlushInstructionCache trong bất kỳ ca nào.
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef unsigned char Byte;
typedef unsigned (*Func)(void);
#define CHECK(x) do { if (!(x)) { printf("SAI dong %d: %s\n", __LINE__, #x); return 1; } } while (0)
static unsigned invoke(Byte *p) { return ((Func)p)(); }
static void put(Byte *p, unsigned v) {
    p[0] = 0xb8;
    memcpy(p + 1, &v, 4);
    p[5] = 0xc3;
}

static volatile LONG ready, done;
static DWORD WINAPI reader(void *arg) {
    for (LONG i = 1; i <= 2000; i++) {
        while (InterlockedCompareExchange(&ready, 0, 0) != i) SwitchToThread();
        if (invoke(arg) != (unsigned)i) { InterlockedExchange(&done, -1); return 1; }
        InterlockedExchange(&done, i);
    }
    return 0;
}
static int threaded(Byte *p) {
    HANDLE thread = CreateThread(NULL, 0, reader, p, 0, NULL);
    CHECK(thread);
    for (LONG i = 1; i <= 2000; i++) {
        Byte *target = p + 64 + 16 * (i & 1);
        put(target, (unsigned)i);
        Byte *q = p;
#ifdef _WIN64
        *q++ = 0x48;
#endif
        *q++ = 0xb8;
        memcpy(q, &target, sizeof target);
        q += sizeof target;
        *q++ = 0xff;
        *q = 0xe0;
        InterlockedExchange(&ready, i);
        LONG v;
        while ((v = InterlockedCompareExchange(&done, 0, 0)) != i) {
            CHECK(v >= 0);
            SwitchToThread();
        }
    }
    CHECK(WaitForSingleObject(thread, 10000) == WAIT_OBJECT_0);
    CloseHandle(thread);
    return 0;
}

int main(void) {
    const DWORD rwx = PAGE_EXECUTE_READWRITE;
    const DWORD alloc = MEM_RESERVE | MEM_COMMIT;
    Byte *p = VirtualAlloc(NULL, 65536, alloc, rwx);
    CHECK(p);
    put(p, 10);
    CHECK(invoke(p) == 10);
    MEMORY_BASIC_INFORMATION m;
    CHECK(VirtualQuery(p, &m, sizeof m) && m.Protect == rwx && m.AllocationProtect == rwx);
    DWORD old;
    CHECK(VirtualProtect(p, 4096, PAGE_EXECUTE_READ, &old) && old == rwx);
    CHECK(VirtualProtect(p, 4096, rwx, &old) && old == PAGE_EXECUTE_READ);
    CHECK(invoke(p) == 10);

    char path[64];
    snprintf(path, sizeof path, "tusua-%lu-%u.tmp", GetCurrentProcessId(), (unsigned)sizeof p);
    HANDLE f = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_NEW,
                            FILE_ATTRIBUTE_TEMPORARY, NULL);
    CHECK(f != INVALID_HANDLE_VALUE);
    DWORD value = 23, n = 0;
    CHECK(WriteFile(f, &value, 4, &n, NULL) && n == 4);
    CHECK(SetFilePointer(f, 0, NULL, FILE_BEGIN) == 0);
    CHECK(ReadFile(f, p + 1, 4, &n, NULL) && n == 4 && invoke(p) == value);
    CloseHandle(f);
    DeleteFileA(path);
    value++;
    CHECK(WriteProcessMemory(GetCurrentProcess(), p + 1, &value, 4, NULL) && invoke(p) == value);

    Byte *a = p + 16384, *b = p + 32768;
    put(b, 77);
    a[0] = 0xe8;
    int rel = (int)(b - a - 5);
    memcpy(a + 1, &rel, 4);
    a[5] = 0xc3;
    CHECK(invoke(a) == 77 && invoke(a) == 77);
    put(b, 78);
    CHECK(invoke(a) == 78);
    Byte *edge = p + 49152 - 3;
    put(edge, 33);
    CHECK(invoke(edge) == 33);
    edge[3] = 1;
    CHECK(invoke(edge) == 65569);
    CHECK(!threaded(p + 49152 + 128));

    DWORD start = GetTickCount();
    for (unsigned i = 0; i < 200000; i++) {
        memcpy(p + 1, &i, 4);
        CHECK(invoke(p) == i);
    }
    DWORD elapsed = GetTickCount() - start;
    start = GetTickCount();
    volatile unsigned *counter = (volatile unsigned *)(a + 512);
    *counter = 0;
    for (unsigned i = 0; i < 200000; i++) {
        ++*counter;
        CHECK(invoke(a) == 78);
    }
    DWORD mixed = GetTickCount() - start;
    CHECK(*counter == 200000);
    CHECK(VirtualFree(p, 0, MEM_RELEASE));
    CHECK(VirtualAlloc(p, 65536, alloc, rwx) == p);
    put(p, 91);
    CHECK(invoke(p) == 91);
    CHECK(VirtualFree(p, 0, MEM_RELEASE));

    HANDLE map = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, rwx, 0, 65536, NULL);
    CHECK(map);
    Byte *view = MapViewOfFile(map, FILE_MAP_WRITE | FILE_MAP_EXECUTE, 0, 0, 65536);
    CHECK(view);
    put(view, 12);
    CHECK(invoke(view) == 12);
    put(view, 13);
    CHECK(invoke(view) == 13);
    CHECK(UnmapViewOfFile(view));
    CloseHandle(map);
    printf("tusua %u bit: 200000 edits %lu ms, mixed %lu ms\n", (unsigned)(8 * sizeof p), elapsed, mixed);
    return 0;
}
