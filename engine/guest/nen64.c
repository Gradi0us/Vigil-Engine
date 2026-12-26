// Các giao diện x64 dùng khi khởi động thư viện.
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0a00
#include <windows.h>
#include <authz.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { printf("SAI %d %s\n", __LINE__, #x); return 1; } } while (0)
typedef ULONG_PTR (*Fn)(ULONG_PTR, ...);
static Fn proc(const char *dll, const char *name) {
    HMODULE m = LoadLibraryA(dll);
    return m ? (Fn)(void *)GetProcAddress(m, name) : NULL;
}
static DWORD WINAPI stack_test(void *unused) {
    BOOL native = unused != NULL;
    MEMORY_BASIC_INFORMATION m;
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    CHECK(si.dwPageSize == 4096 && si.dwAllocationGranularity == 65536);
    CHECK(VirtualQuery(&m, &m, sizeof m) == sizeof m);
    ULONG_PTR low, high;
    GetCurrentThreadStackLimits(&low, &high);
    CHECK(low == (ULONG_PTR)m.AllocationBase && high - low >= 1024*1024);
    CHECK((ULONG_PTR)m.BaseAddress + m.RegionSize == high);
    if (!native) CHECK(VirtualQuery((void *)low, &m, sizeof m) == sizeof m && (m.Protect & PAGE_GUARD));
    ULONG n = 65536;
    CHECK(SetThreadStackGuarantee(&n));
    n = 0;
    CHECK(SetThreadStackGuarantee(&n) && n == 65536);
    if (!native) CHECK(VirtualQuery((void *)low, &m, sizeof m) == sizeof m && m.RegionSize >= n);
    DWORD old = 0; // chương trình tự lo trang canh của mình, như Java
    if (!native) {
        CHECK(VirtualAlloc((void *)low, 16384, MEM_COMMIT, PAGE_READWRITE) == (void *)low);
        CHECK(VirtualProtect((void *)low, 16384, PAGE_READWRITE, &old));
        CHECK(VirtualQuery((void *)low, &m, sizeof m) == sizeof m && m.Protect == PAGE_READWRITE);
        CHECK(VirtualProtect((void *)low, 16384, PAGE_READWRITE | PAGE_GUARD, &old) && old == PAGE_READWRITE);
        CHECK(VirtualQuery((void *)low, &m, sizeof m) == sizeof m && (m.Protect & PAGE_GUARD));
        CHECK(VirtualFree((void *)low, 16384, MEM_DECOMMIT));
        CHECK(VirtualProtect((void *)low, 16384, PAGE_READWRITE | PAGE_GUARD, &old));
    }
    unsigned long long was, flip; // lật cờ AC (18) và ID (21): cách cũ để biết CPU có CPUID
    __asm__ volatile("pushfq\npop %0\nmov %0, %1\nxor $0x240000, %1\npush %1\npopfq\npushfq\npop %1\npush %0\npopfq" : "=&r"(was), "=&r"(flip) : : "cc", "memory");
    CHECK(((was ^ flip) & 0x240000) == 0x240000);
    unsigned char *code = VirtualAlloc(NULL, 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE); // sửa mã không báo FlushInstructionCache
    CHECK(code != NULL); memcpy(code, "\xb8\1\0\0\0\xc3", 6); int same = 1;
    for (int i = 1; i < 200; i++) { *(volatile unsigned char *)(code + 1) = (unsigned char)i; same &= ((int (*)(void))code)() == i; }
    CHECK(same); VirtualFree(code, 0, MEM_RELEASE);
    char cp[8]; if (!native) { CHECK(GetLocaleInfoA(0x409, 0x1004, cp, sizeof cp) && !strcmp(cp, "1252")); }
    return 0;
}
// Khung lớn, ngoại lệ không tiếp tục được và điểm nhận do handler chỉ định.
static volatile DWORD seen_flags;
static CONTEXT unwind_out;
extern ULONG_PTR large_frame(void);
extern void resume_frame(void);
__attribute__((used)) EXCEPTION_DISPOSITION frame_filter(EXCEPTION_RECORD *r, void *frame, CONTEXT *ctx, void *dc) {
    (void)ctx; (void)dc; seen_flags = r->ExceptionFlags;
    if (r->ExceptionCode == 0xe0465043 && (r->ExceptionFlags & EXCEPTION_NONCONTINUABLE) &&
        r->NumberParameters == 4 && r->ExceptionInformation[3] == 44)
        RtlUnwindEx(frame, (void *)resume_frame, r, (void *)17, &unwind_out, NULL);
    return ExceptionContinueSearch;
}
__attribute__((used)) void raise_four(void) {
    ULONG_PTR args[] = {11, 22, 33, 44};
    RaiseException(0xe0465043, EXCEPTION_NONCONTINUABLE, 4, args);
}
__asm__(".text\n.globl large_frame\n.seh_proc large_frame\nlarge_frame:\n"
        "pushq %rbx\n.seh_pushreg %rbx\n"
        "leaq -1200(%rsp),%rsp\n.seh_stackalloc 1200\n"
        ".seh_handler frame_filter, @except\n.seh_endprologue\n"
        "call raise_four\nnop\nxorl %eax,%eax\n"
        ".globl resume_frame\nresume_frame:\n"
        "leaq 1200(%rsp),%rsp\npopq %rbx\nret\n.seh_endproc\n");

static volatile LONG caught;
static LONG CALLBACK bad_call(EXCEPTION_POINTERS *p) {
    EXCEPTION_RECORD *r = p->ExceptionRecord;
    if (r->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r->NumberParameters < 2 ||
        r->ExceptionInformation[0] != 8 || r->ExceptionInformation[1] || p->ContextRecord->Rip) return EXCEPTION_CONTINUE_SEARCH;
    p->ContextRecord->Rip = *(DWORD64 *)p->ContextRecord->Rsp;
    p->ContextRecord->Rsp += 8;
    caught++;
    return EXCEPTION_CONTINUE_EXECUTION;
}
int main(int argc, char **argv) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    CHECK(large_frame() == 17 && (seen_flags & 0x81) == 0x81);
    CHECK((unwind_out.ContextFlags & CONTEXT_CONTROL) == CONTEXT_CONTROL && unwind_out.Rsp && unwind_out.Rax == 17);
    void *veh = AddVectoredExceptionHandler(1, bad_call);
    CHECK(veh);
    void (*volatile invalid)(void) = NULL;
    invalid();
    CHECK(caught == 1 && RemoveVectoredExceptionHandler(veh));
    if (argc == 2 && !strcmp(argv[1], "seh")) { puts("SEH OK"); return 0; }
    BOOL native = argc == 2 && !strcmp(argv[1], "native");
    HANDLE h = CreateThread(NULL, 0, stack_test, native ? argv : NULL, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    DWORD code;
    CHECK(h && WaitForSingleObject(h, 5000) == WAIT_OBJECT_0);
    CHECK(GetExitCodeThread(h, &code) && !code);
    CloseHandle(h);
    Fn cy = proc("oleaut32", MAKEINTRESOURCEA(228));
    DECIMAL d = {0};
    d.scale = 5; d.Lo64 = 135;
    LONGLONG result = 0;
    CHECK(cy && !cy((ULONG_PTR)&d, &result) && result == 14);
    char text[6] = "xxxxx";
    Fn midi = proc("winmm", "midiInGetErrorTextA");
    CHECK(midi && !midi(2, text, 4) && text[0] && !text[3] && text[4] == 'x');
    CHECK(midi(999, text, 6) == 9 && !text[0]);
    AUTHZ_RESOURCE_MANAGER_HANDLE rm;
    AUTHZ_CLIENT_CONTEXT_HANDLE ctx;
    LUID id = {0};
    HANDLE token;
    CHECK(AuthzInitializeResourceManager(AUTHZ_RM_FLAG_NO_AUDIT, NULL, NULL, NULL, NULL, &rm));
    CHECK(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token));
    CHECK(AuthzInitializeContextFromToken(0, token, rm, NULL, id, NULL, &ctx));
    CloseHandle(token);
    SECURITY_DESCRIPTOR sd;
    ACL acl;
    DWORD grant, error;
    AUTHZ_ACCESS_REQUEST q = {0};
    AUTHZ_ACCESS_REPLY r = {1, &grant, NULL, &error};
    q.DesiredAccess = FILE_READ_DATA;
    CHECK(InitializeSecurityDescriptor(&sd, SECURITY_DESCRIPTOR_REVISION));
    BOOL ok = AuthzAccessCheck(0, ctx, &q, NULL, &sd, NULL, 0, &r, NULL);
    CHECK(!ok && GetLastError() == ERROR_INVALID_PARAMETER);
    SID_IDENTIFIER_AUTHORITY world = SECURITY_WORLD_SID_AUTHORITY;
    SID sid;
    CHECK(InitializeSid(&sid, &world, 1));
    *GetSidSubAuthority(&sid, 0) = SECURITY_WORLD_RID;
    CHECK(SetSecurityDescriptorOwner(&sd, &sid, FALSE));
    ok = AuthzAccessCheck(0, ctx, &q, NULL, &sd, NULL, 0, &r, NULL);
    CHECK(ok && !error && grant == FILE_READ_DATA);
    CHECK(SetSecurityDescriptorGroup(&sd, &sid, FALSE));
    CHECK(AuthzAccessCheck(0, ctx, &q, NULL, &sd, NULL, 0, &r, NULL) && !error && grant == FILE_READ_DATA);
    CHECK(InitializeAcl(&acl, sizeof acl, ACL_REVISION) && SetSecurityDescriptorDacl(&sd, TRUE, &acl, FALSE));
    CHECK(AuthzAccessCheck(0, ctx, &q, NULL, &sd, NULL, 0, &r, NULL) && error == ERROR_ACCESS_DENIED && !grant);
    CHECK(AuthzFreeContext(ctx));
    CHECK(AuthzInitializeContextFromSid(AUTHZ_SKIP_TOKEN_GROUPS, &sid, rm, NULL, id, NULL, &ctx));
    CHECK(AuthzFreeContext(ctx) && AuthzFreeResourceManager(rm));
    if (native) { puts("Windows OK"); return 0; }
    HMODULE cpp = LoadLibraryA("msvcp140");
    ULONG_PTR *data = (void *)GetProcAddress(cpp, "?_Raise_handler@std@@3P6AXAEBVexception@stdext@@@ZEA");
    CHECK(data && !*data);
    FARPROC lock = GetProcAddress(cpp, "_Lock_shared_ptr_spin_lock");
    FARPROC unlock = GetProcAddress(cpp, "_Unlock_shared_ptr_spin_lock");
    CHECK(lock && unlock);
    ULONG_PTR *alias = (void *)GetProcAddress(cpp, "?_Raise_handler@std@@3P6AXAEBVexception@1@@ZEA");
    CHECK(alias == data);
    lock(); *data = 42;
    CHECK(*alias == 42);
    *data = 0; unlock();
    Fn init = proc("msvcr120", "__crtInitializeCriticalSectionEx");
    CRITICAL_SECTION cs;
    CHECK(init && init((ULONG_PTR)&cs, 0, 0) && TryEnterCriticalSection(&cs));
    LeaveCriticalSection(&cs);
    DeleteCriticalSection(&cs);
    Fn ctor = proc("msvcr120", "??0bad_cast@std@@QEAA@PEBD@Z");
    Fn dtor = proc("msvcr120", "??1bad_cast@std@@UEAA@XZ");
    ULONG_PTR obj[3];
    CHECK(ctor && dtor && ctor((ULONG_PTR)obj, "cast") == (ULONG_PTR)obj);
    Fn *vt = (Fn *)obj[0];
    CHECK(!strcmp((char *)vt[1]((ULONG_PTR)obj), "cast"));
    dtor((ULONG_PTR)obj);
    Fn log2int = proc("msvcr120", "?Log2@details@Concurrency@@YAK_K@Z");
    CHECK(log2int && log2int(32) == 5);
    CHECK(proc("msvcr120", "?Alloc@Concurrency@@YAPEAX_K@Z"));
    CHECK(proc("msvcr120", "?__ExceptionPtrCopy@@YAXPEAXPEBX@Z"));
    puts("nen64 OK");
    return 0;
}
