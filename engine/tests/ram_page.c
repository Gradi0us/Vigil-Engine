// EXE x64 chạy trong engine thật. Mỗi trang có số riêng cả ở đầu lẫn cuối.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
enum { MB = 1 << 20, AREA_BYTES = 96 * MB, PAGE = 4096, COUNT = AREA_BYTES / PAGE };
static BYTE *area;
static LONG caught;
static LONG CALLBACK access_fault(EXCEPTION_POINTERS *p) {
    EXCEPTION_RECORD *e = p->ExceptionRecord;
    DWORD old;
    if (e->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || e->ExceptionInformation[1] != (ULONG_PTR)area ||
        !VirtualProtect(area, PAGE, PAGE_READWRITE, &old)) return EXCEPTION_CONTINUE_SEARCH;
    InterlockedIncrement(&caught);
    return EXCEPTION_CONTINUE_EXECUTION;
}
static void pattern(DWORD *p, unsigned i) {
    memset(p, (int)(i & 255), PAGE);
    p[0] = i + 1;
    p[PAGE / 4 - 1] = ~i;
}
static DWORD WINAPI verify(void *arg) {
    unsigned mode = (unsigned)(ULONG_PTR)arg;
    DWORD buf[PAGE / 4];
    for (unsigned j = 0; j < COUNT; j++) {
        unsigned i = mode == 0 ? j : mode == 1 ? COUNT - 1 - j : (j * 7919u + mode) % COUNT;
        pattern(buf, i);
        if (memcmp(area + i * PAGE, buf, PAGE)) return i + 1;
    }
    return 0;
}
#define CHECK(expr) do { if (!(expr)) { printf("SAI %d %s\n", __LINE__, #expr); return 1; } } while (0)
int main(int argc, char **argv) {
    int page = argc > 1 ? atoi(argv[1]) : 128;
    MEMORYSTATUSEX m = { .dwLength = sizeof m };
    CHECK(GlobalMemoryStatusEx(&m));
    CHECK(m.ullTotalPhys == 64ull * MB && m.ullTotalPageFile == (64ull + page) * MB);
    CHECK(m.ullAvailPhys <= m.ullTotalPhys && m.ullAvailPageFile >= m.ullAvailPhys);
    CHECK(m.ullAvailPageFile - m.ullAvailPhys == (ULONGLONG)page * MB);
    BYTE *base = VirtualAlloc(NULL, AREA_BYTES + 2 * MB, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    CHECK(base);
    area = (BYTE *)(((ULONG_PTR)base + 2 * MB - 1) & ~(ULONG_PTR)(2 * MB - 1));
    for (unsigned i = 0; i < COUNT; i++) pattern((DWORD *)(area + i * PAGE), i);
    ULONGLONG used = 0;
    for (int i = 0; i < 60; i++) {
        Sleep(200);
        CHECK(GlobalMemoryStatusEx(&m));
        CHECK(m.ullAvailPageFile >= m.ullAvailPhys && m.ullAvailPageFile - m.ullAvailPhys <= (ULONGLONG)page * MB);
        used = (ULONGLONG)page * MB - (m.ullAvailPageFile - m.ullAvailPhys);
        if (!page || used >= (page == 2 ? 2 : 32) * MB) break;
    }
    CHECK(page == 0 ? !used : used >= (page == 2 ? 2 : 32) * MB);
    DWORD old;
    CHECK(VirtualProtect(area, PAGE, PAGE_READONLY, &old));
    CHECK(old == PAGE_READWRITE && *(volatile DWORD *)area == 1);
    void *handler = AddVectoredExceptionHandler(1, access_fault);
    CHECK(handler);
    *(volatile DWORD *)area = 1;
    CHECK(caught == 1 && RemoveVectoredExceptionHandler(handler));
    for (ULONG_PTR i = 0; i < 3; i++) CHECK(!verify((void *)i));
    HANDLE threads[4];
    for (ULONG_PTR i = 0; i < 4; i++) {
        threads[i] = CreateThread(NULL, 0, verify, (void *)(i + 2), 0, NULL);
        CHECK(threads[i]);
    }
    CHECK(WaitForMultipleObjects(4, threads, TRUE, INFINITE) == WAIT_OBJECT_0);
    for (int i = 0; i < 4; i++) {
        DWORD code;
        CHECK(GetExitCodeThread(threads[i], &code) && !code);
        CloseHandle(threads[i]);
    }
    CHECK(VirtualAlloc(area, 2 * MB, MEM_RESET, PAGE_READWRITE) == area);
    CHECK(*(DWORD *)(area + 2 * MB) == 513);
    CHECK(VirtualFree(area, 2 * MB, MEM_DECOMMIT));
    CHECK(VirtualAlloc(area, 2 * MB, MEM_COMMIT, PAGE_READWRITE) == area);
    for (int i = 0; i < 2 * MB; i++) CHECK(!area[i]);
    CHECK(*(DWORD *)(area + 2 * MB) == 513);
    CHECK(VirtualFree(base, 0, MEM_RELEASE));
    printf("RAM 64 MB, page %d MB, dung %llu MB\n", page, (unsigned long long)(used / MB));
    return 0;
}
