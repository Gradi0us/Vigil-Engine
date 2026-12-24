// Chương trình 32 bit: luồng, khoá, sự kiện, TLS, ngoại lệ C++ và ngoại lệ hệ thống, module, Interlocked, bộ nhớ ảo, tệp Win32.
#include <windows.h>
#include <process.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdexcept>
#include <string>
#include <vector>
#include <map>
static int bad;
#define CK(x) do { if (!(x)) { printf("SAI dong %d: %s\n", __LINE__, #x); bad++; } } while (0)
static CRITICAL_SECTION cs; static volatile LONG count; static int guarded; static DWORD slot; static HANDLE ev; static __thread int tls_v = 5; static SRWLOCK srw = SRWLOCK_INIT; static CONDITION_VARIABLE cv = CONDITION_VARIABLE_INIT; static int ready;
static DWORD WINAPI work(void *p) {
    TlsSetValue(slot, p); tls_v += (int)(INT_PTR)p;
    for (int i = 0; i < 2000; i++) { InterlockedIncrement(&count); EnterCriticalSection(&cs); guarded++; LeaveCriticalSection(&cs); }
    CK(TlsGetValue(slot) == p); CK(tls_v == 5 + (int)(INT_PTR)p);
    return (DWORD)(INT_PTR)p * 3;
}
static unsigned __stdcall work2(void *p) { WaitForSingleObject(ev, INFINITE); AcquireSRWLockExclusive(&srw); *(int *)p += 1; ready = 1; ReleaseSRWLockExclusive(&srw); WakeAllConditionVariable(&cv); return 9; }
struct D { int *n; ~D() { ++*n; } };
static int thrower(int k, int *n) { D d = { n }; if (k == 0) throw std::runtime_error("loi thu"); if (k == 1) throw 42; return k; }
static LONG CALLBACK veh(EXCEPTION_POINTERS *e) {
    if (e->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && e->ExceptionRecord->ExceptionInformation[1] == 0x1234) { e->ContextRecord->Eax = 0x12345; e->ContextRecord->Eip += 2; return EXCEPTION_CONTINUE_EXECUTION; }
    if (e->ExceptionRecord->ExceptionCode == 0xE0001234) { CK(e->ExceptionRecord->NumberParameters == 2 && e->ExceptionRecord->ExceptionInformation[1] == 77); return EXCEPTION_CONTINUE_EXECUTION; }
    if (e->ExceptionRecord->ExceptionCode == EXCEPTION_INT_DIVIDE_BY_ZERO) { e->ContextRecord->Ecx = 5; return EXCEPTION_CONTINUE_EXECUTION; }
    return EXCEPTION_CONTINUE_SEARCH;
}
static int seh_hit;
static EXCEPTION_DISPOSITION __cdecl frame_handler(EXCEPTION_RECORD *r, void *, CONTEXT *x, void *) { if (r->ExceptionCode == 0xE0000001) { seh_hit++; return ExceptionContinueExecution; } (void)x; return ExceptionContinueSearch; }
int main() {
    printf("con tro %d byte\n", (int)sizeof(void *));
    InitializeCriticalSection(&cs); slot = TlsAlloc(); HANDLE t[4]; DWORD id;
    for (int i = 0; i < 4; i++) { t[i] = CreateThread(NULL, 0, work, (void *)(INT_PTR)(i + 1), 0, &id); CK(t[i]); }
    CK(WaitForMultipleObjects(4, t, TRUE, 20000) == WAIT_OBJECT_0);
    DWORD code = 0, sum = 0; for (int i = 0; i < 4; i++) { GetExitCodeThread(t[i], &code); sum += code; CloseHandle(t[i]); }
    printf("luong %ld %d %lu\n", count, guarded, sum); CK(tls_v == 5);
    ev = CreateEventA(NULL, FALSE, FALSE, NULL); int n = 0; HANDLE b = (HANDLE)_beginthreadex(NULL, 0, work2, &n, 0, NULL); SetEvent(ev);
    AcquireSRWLockExclusive(&srw); while (!ready) if (!SleepConditionVariableSRW(&cv, &srw, 5000, 0)) { CK(!"cho qua lau"); break; } ReleaseSRWLockExclusive(&srw);
    WaitForSingleObject(b, 5000); GetExitCodeThread(b, &code); printf("beginthreadex %lu %d\n", code, n);
    int d = 0; try { thrower(0, &d); } catch (std::exception &e) { printf("bat duoc: %s, huy %d\n", e.what(), d); }
    try { try { thrower(1, &d); } catch (int v) { printf("bat so %d, huy %d\n", v, d); throw; } } catch (...) { puts("nem lai duoc"); }
    std::map<std::string, int> m; std::vector<std::string> v; for (int i = 0; i < 300; i++) { v.push_back(std::to_string(i * 7)); m[v.back()] = i; } printf("stl %d %s\n", m["700"], v[99].c_str());
    void *h = AddVectoredExceptionHandler(1, veh); int r; __asm__ volatile("movl (%1), %0" : "=a"(r) : "c"(0x1234)); printf("loi truy cap da sua: %x\n", r);
    ULONG_PTR info[2] = { 1, 77 }; RaiseException(0xE0001234, 0, 2, info); puts("RaiseException tro ve");
    int q; __asm__ volatile("xorl %%edx, %%edx\n movl $100, %%eax\n divl %%ecx" : "=a"(q) : "c"(0) : "edx"); printf("chia 0 da sua: %d\n", q); RemoveVectoredExceptionHandler(h);
    struct { void *prev; void *fn; } fr; fr.fn = (void *)frame_handler; __asm__ volatile("movl %%fs:0, %%eax\n movl %%eax, (%0)\n movl %0, %%fs:0" : : "r"(&fr) : "eax", "memory");
    RaiseException(0xE0000001, 0, 0, NULL); __asm__ volatile("movl (%0), %%eax\n movl %%eax, %%fs:0" : : "r"(&fr) : "eax", "memory"); printf("khung fs:0 %d\n", seh_hit);
    char *p = (char *)VirtualAlloc(NULL, 65536, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); CK(p); strcpy(p, "vung nho"); MEMORY_BASIC_INFORMATION mb; CK(VirtualQuery(p, &mb, sizeof mb) == sizeof mb); printf("ao %s %lu %lx\n", p, (unsigned long)mb.RegionSize, mb.Protect); DWORD old; CK(VirtualProtect(p, 4096, PAGE_READONLY, &old) && old == PAGE_READWRITE); VirtualFree(p, 0, MEM_RELEASE);
    HANDLE f = CreateFileA("w32_t.bin", GENERIC_READ | GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); CK(f != INVALID_HANDLE_VALUE); DWORD got; WriteFile(f, "0123456789", 10, &got, NULL); LARGE_INTEGER to, at; to.QuadPart = 4; SetFilePointerEx(f, to, &at, FILE_BEGIN); char buf[8] = ""; ReadFile(f, buf, 3, &got, NULL); LARGE_INTEGER sz; GetFileSizeEx(f, &sz); printf("tep %s %lu %ld\n", buf, got, (long)sz.QuadPart); CloseHandle(f);
    WIN32_FIND_DATAA fd; HANDLE ff = FindFirstFileA("w32_t.*", &fd); CK(ff != INVALID_HANDLE_VALUE); printf("tim %s %lu\n", fd.cFileName, fd.nFileSizeLow); FindClose(ff); DeleteFileA("w32_t.bin");
    CK(CreateFileA("khong_co", GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL) == INVALID_HANDLE_VALUE && GetLastError() == 2);
    HMODULE k = GetModuleHandleA("kernel32.dll"); typedef DWORD (WINAPI *T)(void); T tick = (T)GetProcAddress(k, "GetTickCount"); CK(tick && tick() > 0); CK(!GetProcAddress(k, "KhongCo") && GetLastError() == 127); char path[260]; GetModuleFileNameA(NULL, path, 260); printf("module %s\n", strrchr(path, '\\') + 1);
    SYSTEM_INFO si; GetSystemInfo(&si); BOOL wow = 0; IsWow64Process(GetCurrentProcess(), &wow); printf("cpu %d wow %d trang %lu\n", si.wProcessorArchitecture, wow, si.dwPageSize);
    HANDLE hp = HeapCreate(0, 0, 0); void *x = HeapAlloc(hp, HEAP_ZERO_MEMORY, 100); CK(x && HeapSize(hp, 0, x) == 100); HeapFree(hp, 0, x); HeapDestroy(hp); CK(HeapAlloc(GetProcessHeap(), 0, 10));
    STARTUPINFOA s = { sizeof s }; GetStartupInfoA(&s); CK(s.cb == 68); LARGE_INTEGER pf; CK(QueryPerformanceFrequency(&pf) && pf.QuadPart > 0); HKEY key; CK(!RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE", 0, KEY_READ, &key)); RegCloseKey(key);
    WCHAR w[64]; wsprintfW(w, L"%s-%d-%c", L"rong", 12, L'z'); char nb[64]; WideCharToMultiByte(CP_UTF8, 0, w, -1, nb, 64, NULL, NULL); puts(nb); CK(GetTickCount64() > 0);
    printf("%d loi\n", bad); return bad;
}
