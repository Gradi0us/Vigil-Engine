// Vòng chạy, gọi qua lại giữa mã Windows và mã C, và trạng thái luồng.
#include "nt_thieu.h"
#include "frame_log.h"
#include <strings.h>
#include <signal.h>
#include <time.h>
#include <stdarg.h>
#include <sys/mman.h>
#include <unistd.h>

bool use_jit, tso, trace_api;
_Atomic u64 blocks_made, insns_made, host_bytes;
__thread Thread *self;
Thread *fl_current(void);
Thread *fl_current(void) { return self; }
extern void fl_forget(Cpu *) __attribute__((weak));
u64 peb_address; // pe.c cấp

void die(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    fflush(stdout);
    fprintf(stderr, "vigil: ");
    vfprintf(stderr, fmt, a);
    fputc('\n', stderr);
    va_end(a);
    history_dump("fatal", 127);
    api_report(127);
    _exit(127);
}

// ---- cửa vào Windows API: mỗi hàm một mẩu mã F4 <số thứ tự> ở địa chỉ mà mã Windows gọi được ----
enum { STUB = 16, STUB_MAX = 32768 };
#define STUB_RETURN 0xffffffffu
static u8 *stubs;
static struct { ApiFn fn; const char *dll, *name; } natives[STUB_MAX];
static u32 native_count;
static bool history_enabled, qa_dispatch_only;
// R19: optional per-thread diagnostics. Never retain arguments or pointer values.
enum { HISTORY_SIZE = 1024, HISTORY_BUDGET = 16 * 1024 * 1024 };
typedef struct { u64 seq, entered_us; u32 error, elapsed_us; u16 api; char result; } ApiStep;
typedef struct { u64 seq; ApiStep step[HISTORY_SIZE]; } ApiHistory;
// Single-writer slots survive TLS destruction. No per-call locking, and an
// abnormal exit never has to wait for an interrupted publisher.
enum { FIRST_CAP = 128 };
typedef struct {
    _Atomic u32 ready;
    u32 tid, code;
    u64 entered_us;
    char kind, dll[33], name[65];
} FirstError;
static struct {
    _Atomic u32 count;
    FirstError slots[FIRST_CAP];
} first_errors;
static __thread bool first_reported;
// One bounded, process-owned group slot per reporting thread and category.
// The exit path never follows TLS pointers or waits for another publisher.
enum { G_ENV, G_LOADER, G_MAP, G_IO, G_FILE, G_SVC, G_SYNC, G_PROC, G_REG,
       G_GPU, G_NET, G_OTHER, G_COUNT, GROUP_CAP=512 };
static const char *const group_labels[G_COUNT] = {
    "env","loader","mapping","device","file","service","sync","process",
    "registry","graphics","network","other"
};
typedef struct {
    u64 us;
    u32 code;
    char kind, dll[33], name[65];
} HistoryPoint;
typedef struct {
    _Atomic u32 state; // 0 reserved, 1 busy, 2 readable
    u32 tid, group;
    u64 count;
    HistoryPoint first, last;
} HistoryGroup;
static struct {
    _Atomic u32 count, lost;
    HistoryGroup slots[GROUP_CAP];
} history_groups;
static __thread u16 group_ids[G_COUNT]; // 1-based, UINT16_MAX if exhausted
enum { HISTORY_FIXED = sizeof first_errors + sizeof history_groups,
       HISTORY_LIMIT = (HISTORY_BUDGET - HISTORY_FIXED) / sizeof(ApiHistory) };
_Static_assert(HISTORY_FIXED + HISTORY_LIMIT*sizeof(ApiHistory) <= HISTORY_BUDGET, "diagnostic storage");
_Static_assert(HISTORY_LIMIT > 0 && !(HISTORY_SIZE & (HISTORY_SIZE-1)), "history bounds");
static pthread_key_t history_key;
static _Atomic u32 history_live, history_skipped;
static __thread ApiHistory *history;
static __thread bool history_unavailable;
static u64 history_us(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC,&t)) return 0;
    return (u64)t.tv_sec*1000000 + (u64)t.tv_nsec/1000;
}
static unsigned history_category(const char *dll, const char *name) {
    if (strstr(name,"Environment") || strstr(name,"TempPath")) return G_ENV;
    if (strstr(name,"Library") || strstr(name,"Module") || strstr(name,"ProcAddress") ||
        !strncmp(name,"Ldr",3)) return G_LOADER;
    if (strstr(name,"Mapping") || strstr(name,"ViewOf") || strstr(name,"Section") ||
        strstr(name,"Virtual")) return G_MAP;
    if (strstr(name,"Service") || strstr(name,"SCManager")) return G_SVC;
    if (strstr(name,"DeviceIo") || strstr(name,"IoCompletion") || strstr(name,"Overlapped")) return G_IO;
    if (strstr(name,"File") || strstr(name,"Directory") || strstr(name,"Path")) return G_FILE;
    if (!strncmp(name,"Reg",3) && strncmp(name,"Register",8)) return G_REG;
    if (strstr(name,"Wait") || strstr(name,"Event") || strstr(name,"Semaphore") ||
        strstr(name,"Mutex")) return G_SYNC;
    if (strstr(name,"Process") || strstr(name,"Thread") || strstr(name,"Handle")) return G_PROC;
    if (!strncasecmp(dll,"d3d",3) || !strncasecmp(dll,"dxgi",4)) return G_GPU;
    if (!strncasecmp(dll,"ws2_",4) || !strncasecmp(dll,"winhttp",7)) return G_NET;
    return G_OTHER;
}
static void history_group_record(const char *dll, const char *name, char kind, u32 code, u64 us) {
    unsigned g=history_category(dll,name);
    if (!group_ids[g]) {
        u32 id=atomic_fetch_add(&history_groups.count,1);
        group_ids[g]=id<GROUP_CAP ? (u16)(id+1) : UINT16_MAX;
    }
    if (group_ids[g]==UINT16_MAX) { atomic_fetch_add(&history_groups.lost,1); return; }
    HistoryGroup *s=&history_groups.slots[group_ids[g]-1];
    u32 state=atomic_load_explicit(&s->state,memory_order_acquire);
    if (state==1 || !atomic_compare_exchange_strong(&s->state,&state,1)) {
        atomic_fetch_add(&history_groups.lost,1);
        return;
    }
    s->last.us=us;
    s->last.kind=kind;
    s->last.code=code;
    snprintf(s->last.dll,sizeof s->last.dll,"%.32s",dll);
    snprintf(s->last.name,sizeof s->last.name,"%.64s",name);
    if (!s->count++) {
        s->first=s->last;
        s->tid=self ? self->id : 0;
        s->group=g;
    }
    atomic_store_explicit(&s->state,2,memory_order_release);
}
static void history_group_dump(void) {
    u32 n=atomic_load(&history_groups.count), emitted=0, pending=0;
    for (u32 i=0;i<n && i<GROUP_CAP;i++) {
        HistoryGroup *s=&history_groups.slots[i];
        u32 state=2;
        if (!atomic_compare_exchange_strong(&s->state,&state,1)) { pending++; continue; }
        HistoryPoint a=s->first, b=s->last;
        u64 count=s->count;
        u32 tid=s->tid, g=s->group;
        atomic_store_explicit(&s->state,2,memory_order_release);
        fprintf(stderr,"[R186] pid=%d slot=%u tid=%u group=%s candidates=%llu first=%s.%s/%c%08x@%llu last=%s.%s/%c%08x@%llu\n",
            getpid(),i,tid,group_labels[g],(unsigned long long)count,
            a.dll,a.name,a.kind,a.code,(unsigned long long)a.us,
            b.dll,b.name,b.kind,b.code,(unsigned long long)b.us);
        emitted++;
    }
    fprintf(stderr,"[R186] pid=%d reserved=%u emitted=%u pending=%u overflow=%u lost_events=%u\n",
        getpid(),n,emitted,pending,n>GROUP_CAP?n-GROUP_CAP:0,atomic_load(&history_groups.lost));
}
// Only record result transitions on a small allowlist. A later success
// can refer to a different file/socket, so never label this as recovery.
// Aggregate only fixed API names. No paths, arguments, handles or packet data.
static const char *const milestones[]={
    "OpenProcessToken","OpenThreadToken","GetTokenInformation","NtQueryInformationToken",
    "CheckTokenMembership","AccessCheck","GetFileSecurityW","GetNamedSecurityInfoW",
    "CoInitializeEx","CoCreateInstance","CoSetProxyBlanket","RpcBindingFromStringBindingW",
    "SetupDiGetClassDevsW","OpenSCManagerA","OpenSCManagerW","OpenServiceA","OpenServiceW",
    "CreateServiceA","CreateServiceW","QueryServiceStatus","QueryServiceStatusEx",
    "NtLoadDriver","ZwLoadDriver","GetConsoleScreenBufferInfo","GetConsoleMode",
    "ReadConsoleA","ReadConsoleW","WriteConsoleA","WriteConsoleW",
    "StartServiceA","StartServiceW","D3D11CreateDevice","D3D11CreateDeviceAndSwapChain",
    "CreateDXGIFactory1","CreateDXGIFactory2","connect","send","recv","closesocket","select",
    "GetAddrInfoW","getaddrinfo","WSAPoll","WSARecv","WSASend","CreateWindowExW","CreateWindowExA",
    "WinHttpOpen","WinHttpConnect","WinHttpSendRequest","WinHttpReceiveResponse","WinHttpQueryHeaders",
    "HttpSendRequestW","HttpSendRequestA","InitializeSecurityContextA","InitializeSecurityContextW",
    "CertGetCertificateChain","CertVerifyCertificateChainPolicy","CreateDXGIFactory","D3D12CreateDevice",
    "vkCreateInstance","vkCreateDevice","CreateProcessW","CreateProcessA","OpenFileMappingW","OpenEventW",
    "OpenMutexW","GetFileVersionInfoW","RegOpenKeyExW","RegQueryValueExW","LoadLibraryExW",
    // Read-only aggregate counters in an explicit QA run. No arguments or
    // file, storage, certificate or connection details.
    "VirtualAlloc","VirtualAlloc2","VirtualAllocEx","VirtualFree","NtAllocateVirtualMemory",
    "CreateFileW","ReadFile","WriteFile","GetFileSizeEx","SetFilePointerEx",
    "CreateFileMappingA","CreateFileMappingW","MapViewOfFile","MapViewOfFileEx",
    "UnmapViewOfFile","CreateDirectoryW","GetTempPathW","SHGetKnownFolderPath",
    "CryptQueryObject","CryptMsgGetParam","CertGetNameStringW","CertFindCertificateInStore",
    "CertGetIntendedKeyUsage","CertGetEnhancedKeyUsage","CryptMsgClose",
    // Fixed scheduler labels only. Do not persist handles, targets or arguments.
    "Sleep","SleepEx","NtDelayExecution","WaitForSingleObject","WaitForSingleObjectEx",
    "NtWaitForSingleObject","WaitForMultipleObjects","WaitForMultipleObjectsEx",
    "NtWaitForMultipleObjects","MsgWaitForMultipleObjects","MsgWaitForMultipleObjectsEx",
    "WSAWaitForMultipleEvents","WaitOnAddress","SleepConditionVariableCS",
    "SleepConditionVariableSRW","GetQueuedCompletionStatus","GetQueuedCompletionStatusEx",
    "RegisterWaitForSingleObject","UnregisterWaitEx","SetThreadpoolWait",
    "CreateThread","CreateEventA","CreateEventW","CreateMutexA","CreateMutexW",
    "SignalObjectAndWait","WaitForThreadpoolWaitCallbacks","WaitForThreadpoolWorkCallbacks"
};
enum { MILESTONES=sizeof milestones/sizeof *milestones };
_Static_assert(MILESTONES < 255, "milestone index must fit in u8");
static _Atomic u64 first_call_us[MILESTONES], total_call_us[MILESTONES];
static _Atomic u64 longest_us[MILESTONES];
static _Atomic u32 timed_out[MILESTONES], timed_calls[MILESTONES];
static _Atomic u8 milestone_id[STUB_MAX];
static _Atomic u32 visits[MILESTONES], done[MILESTONES], pending_calls[MILESTONES], eof_calls[MILESTONES], failed_calls[MILESTONES];
static unsigned milestone_start(u32 k, u64 entered) {
    unsigned id=atomic_load_explicit(&milestone_id[k],memory_order_relaxed);
    if (!id) {
        id=MILESTONES+1;
        for (unsigned i=0;i<MILESTONES;i++)
            if (!strcmp(natives[k].name,milestones[i])) { id=i+1; break; }
        atomic_store_explicit(&milestone_id[k],id,memory_order_relaxed);
    }
    if (id<=MILESTONES && !atomic_fetch_add_explicit(&visits[id-1],1,memory_order_relaxed))
        atomic_store_explicit(&first_call_us[id-1],entered,memory_order_relaxed);
    return id-1;
}
static void milestone_end(unsigned i,u32 result,u32 err) {
    if (i>=MILESTONES) return;
    atomic_fetch_add_explicit(&done[i],1,memory_order_relaxed);
    const char *name=milestones[i];
    if (!strcmp(name,"recv") && !result) atomic_fetch_add(&eof_calls[i],1);
    if (result==UINT32_MAX && (!strcmp(name,"recv") || !strcmp(name,"send") ||
        !strcmp(name,"connect") || !strcmp(name,"select") || !strcmp(name,"WSAPoll"))) {
        if (err==10035 || err==997) atomic_fetch_add(&pending_calls[i],1);
        else atomic_fetch_add(&failed_calls[i],1);
    }
}
// Run only in history mode. Summed times can overlap across workers. Only
// documented timeout results are counted (FALSE alone is not a timeout).
static void milestone_time(unsigned i,u64 us,u32 result,u32 error) {
    atomic_fetch_add_explicit(&total_call_us[i],us,memory_order_relaxed);
    atomic_fetch_add_explicit(&timed_calls[i],1,memory_order_relaxed);
    u64 max=atomic_load_explicit(&longest_us[i],memory_order_relaxed);
    while (us>max && !atomic_compare_exchange_weak_explicit(&longest_us[i],&max,us,
            memory_order_relaxed,memory_order_relaxed)) {}
    const char *n=milestones[i];
    bool timeout=false;
    if (result==258) { // WAIT_TIMEOUT or STATUS_TIMEOUT
        timeout=!strncmp(n,"WaitForSingleObject",19) || !strncmp(n,"WaitForMultipleObjects",22) ||
                !strncmp(n,"MsgWaitForMultipleObjects",25) || !strcmp(n,"WSAWaitForMultipleEvents") ||
                !strcmp(n,"NtWaitForSingleObject") || !strcmp(n,"NtWaitForMultipleObjects") ||
                !strcmp(n,"SignalObjectAndWait");
    } else if (!result) {
        if (error==1460) timeout=!strcmp(n,"WaitOnAddress") || !strncmp(n,"SleepConditionVariable",22);
        if (error==258) timeout=!strncmp(n,"GetQueuedCompletionStatus",25);
    }
    if (timeout) atomic_fetch_add_explicit(&timed_out[i],1,memory_order_relaxed);
}
static void milestone_report(void) {
    for (unsigned i=0;i<MILESTONES;i++) if (atomic_load(&visits[i]))
        fprintf(stderr,"[R1860] api=%s entered=%u returned=%u socket_pending=%u socket_errors=%u recv_zero=%u\n",
            milestones[i],atomic_load(&visits[i]),atomic_load(&done[i]),atomic_load(&pending_calls[i]),
            atomic_load(&failed_calls[i]),atomic_load(&eof_calls[i]));
    for (unsigned i=0;i<MILESTONES;i++) if (atomic_load(&visits[i]))
        fprintf(stderr,"[R1876] pid=%d api=%s first_us=%llu total_us=%llu calls=%u returned=%u\n",
            getpid(),milestones[i],(unsigned long long)atomic_load(&first_call_us[i]),
            (unsigned long long)atomic_load(&total_call_us[i]),atomic_load(&visits[i]),atomic_load(&done[i]));
    for (unsigned i=0;i<MILESTONES;i++) if (atomic_load(&visits[i]))
        fprintf(stderr,"[R315TIME] api=%s entered=%u returned=%u timed=%u timeouts=%u longest_us=%llu total_us=%llu\n",
            milestones[i],atomic_load(&visits[i]),atomic_load(&done[i]),atomic_load(&timed_calls[i]),
            atomic_load(&timed_out[i]),(unsigned long long)atomic_load(&longest_us[i]),
            (unsigned long long)atomic_load(&total_call_us[i]));
    fprintf(stderr,"[R1860] summary_end\n");
}
static void history_outcome(u32 k, u64 result, u32 after, u64 us) {
    // Keep installer I/O independent of the general transition log's row cap.
    // Do not record paths, handles, or payloads.
    if (main_module && strstr(main_module->name, "setup") && natives[k].dll &&
        !strcasecmp(natives[k].dll, "kernel32")) {
        const char *api = natives[k].name;
        static _Atomic u32 io_rows;
        if (api && atomic_load_explicit(&io_rows, memory_order_relaxed) < 512 &&
            (strstr(api, "CopyFile") || strstr(api, "MoveFile") || strstr(api, "ReplaceFile") ||
             !strcmp(api, "GetExitCodeProcess") || strstr(api, "CreateProcess") ||
             ((!result || result == ~0ull || result == UINT32_MAX) &&
              (strstr(api, "SetFile") || strstr(api, "WriteFile") || strstr(api, "ReadFile") ||
               strstr(api, "CreateFile") || strstr(api, "CreateDirectory") || strstr(api, "DeleteFile")))) &&
            atomic_fetch_add_explicit(&io_rows, 1, memory_order_relaxed) < 512) {
            unsigned kind = !result ? 0 : result == ~0ull || result == UINT32_MAX ? 2 : 1;
            fprintf(stderr, "[R1823] tid=%u api=%s result=%s last=%u us=%llu\n",
                self ? self->id : 0, api, kind == 0 ? "zero" : kind == 1 ? "value" : "minus1",
                after, (unsigned long long)us);
        }
    }
    enum { BOOL_API, HANDLE_API, SOCKET_API, STATUS_API, LENGTH_API };
    static const struct { const char *dll,*name; unsigned kind; } watched[] = {
        {"kernel32","GetEnvironmentVariableA",LENGTH_API},
        {"kernel32","GetEnvironmentVariableW",LENGTH_API},
        {"kernel32","CreateFileW",HANDLE_API},
        {"kernel32","GetConsoleScreenBufferInfo",BOOL_API},
        {"kernel32","VirtualAlloc",BOOL_API},
        {"kernel32","VirtualAlloc2",BOOL_API},
        {"kernel32","CreateFileMappingW",BOOL_API},
        {"kernel32","MapViewOfFile",BOOL_API},
        {"kernel32","MapViewOfFileEx",BOOL_API},
        {"kernel32","GetFileSizeEx",BOOL_API},
        {"kernel32","SetFilePointerEx",BOOL_API},
        {"kernel32","ReadFile",BOOL_API},
        {"kernel32","WriteFile",BOOL_API},
        {"crypt32","CryptQueryObject",BOOL_API},
        {"crypt32","CryptMsgGetParam",BOOL_API},
        {"crypt32","CertFindCertificateInStore",BOOL_API},
        {"crypt32","CertGetEnhancedKeyUsage",BOOL_API},
        {"ws2_32","connect",SOCKET_API}, {"ws2_32","recv",SOCKET_API},
        {"ws2_32","send",SOCKET_API}, {"ws2_32","getsockopt",SOCKET_API},
        {"advapi32","RegOpenKeyExW",STATUS_API},
        {"advapi32","RegQueryValueExW",STATUS_API},
        {"advapi32","StartServiceW",BOOL_API},
        {"kernel32","DeviceIoControl",BOOL_API},
        {"kernel32","LoadLibraryExW",BOOL_API}
    };
    static _Atomic u32 rows;
    static __thread u8 last[sizeof watched/sizeof *watched];
    if (atomic_load_explicit(&rows,memory_order_relaxed)>=192 || !natives[k].dll) return;
    for (unsigned i=0;i<sizeof watched/sizeof *watched;i++) {
        if (*natives[k].name != *watched[i].name || strcmp(natives[k].name,watched[i].name) ||
                strcasecmp(natives[k].dll,watched[i].dll)) continue;
        u32 code=0;
        switch (watched[i].kind) {
        case STATUS_API: code=(u32)result; break;
        case HANDLE_API: if (result==~0ull || result==UINT32_MAX) code=after ? after : UINT32_MAX; break;
        case SOCKET_API: if ((u32)result==UINT32_MAX) code=after ? after : UINT32_MAX; break;
        case LENGTH_API: if (!(u32)result) code=after ? after : UINT32_MAX; break;
        default: if (!result) code=after ? after : UINT32_MAX;
        }
        u8 state=!code ? 1 : code==10035 || code==997 ? 2 : 3;
        if (last[i]==state) return;
        last[i]=state;
        if (atomic_fetch_add_explicit(&rows,1,memory_order_relaxed)<192)
            fprintf(stderr,"[R189] pid=%d tid=%u api=%s.%s state=%s code=%08x entered_us=%llu\n",
                getpid(),self ? self->id : 0,watched[i].dll,watched[i].name,
                state==1 ? "value" : state==2 ? "pending" : "candidate",code,(unsigned long long)us);
        return;
    }
}
// Keep one *candidate* per thread. LastError is sticky, so require a
// transition and a failure-shaped result; an expected probe can still match.
static void history_first(u32 k, u64 result, u32 before, u32 after, u64 entered_us) {
    const char *dll=natives[k].dll, *name=natives[k].name;
    if (!dll || !name) return;
    history_outcome(k,result,after,entered_us);
    u32 code=(u32)result;
    char kind;
    if (!strcmp(dll,"ntdll") && (!strncmp(name,"Nt",2) || !strncmp(name,"Zw",2)) &&
            (code >> 30) == 3) {
        kind='N';
    } else {
        if (!after || before == after || (result && result != ~0ull && result != UINT32_MAX) ||
                !strcmp(name,"SetLastError") || !strcmp(name,"RestoreLastError") ||
                !strcmp(name,"WSASetLastError") || !strcmp(name,"RtlSetLastWin32Error") ||
                !strcmp(name,"RtlRestoreLastWin32Error")) return;
        code=after;
        kind='W';
    }
    history_group_record(dll,name,kind,code,entered_us);
    if (first_reported) return;
    first_reported=true;
    u32 id=atomic_fetch_add(&first_errors.count,1);
    if (id>=FIRST_CAP) return;
    FirstError *f=&first_errors.slots[id];
    f->tid=self ? self->id : 0;
    f->code=code;
    f->kind=kind;
    f->entered_us=entered_us;
    snprintf(f->dll,sizeof f->dll,"%.32s",dll);
    snprintf(f->name,sizeof f->name,"%.64s",name);
    atomic_store_explicit(&f->ready,1,memory_order_release);
}
static void history_first_dump(void) {
    u32 n=atomic_load(&first_errors.count);
    for (u32 i=0;i<n && i<FIRST_CAP;i++) {
        const FirstError *f=&first_errors.slots[i];
        if (!atomic_load_explicit(&f->ready,memory_order_acquire)) continue;
        fprintf(stderr,"[R185] pid=%d tid=%u first_error=%s.%s kind=%c code=%08x entered_us=%llu\n",
                getpid(),f->tid,f->dll,f->name,f->kind,f->code,(unsigned long long)f->entered_us);
    }
    if (n>FIRST_CAP) fprintf(stderr,"[R185] pid=%d first_errors_dropped=%u\n",getpid(),n-FIRST_CAP);
}
static void history_release(void *ptr) {
    history = NULL;
    free(ptr);
    atomic_fetch_sub(&history_live,1);
}
static ApiHistory *history_acquire(void) {
    if (history || history_unavailable) return history;
    if (atomic_fetch_add(&history_live,1) < HISTORY_LIMIT) {
        ApiHistory *h = calloc(1,sizeof(*h));
        if (h && !pthread_setspecific(history_key,h)) return history = h;
        free(h);
    }
    atomic_fetch_sub(&history_live,1);
    atomic_fetch_add(&history_skipped,1);
    history_unavailable = true;
    return NULL;
}
static const char *history_role(void) {
    const char *cmd = cmdline_utf8 ? cmdline_utf8 : "";
    if (strstr(cmd, "--type=gpu-process")) return "gpu";
    if (strstr(cmd, "--type=renderer")) return "renderer";
    if (strstr(cmd, "--type=utility")) return "utility";
    return "app";
}
static void history_mark(const char *why, u32 code) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    fprintf(stderr, "[R182] ms=%lld pid=%d ppid=%d tid=%u role=%s image=%.63s event=%s code=%08x\n",
            (long long)t.tv_sec*1000+t.tv_nsec/1000000, getpid(), getppid(), self ? self->id : 0,
            history_role(), main_module ? main_module->name : "-", why, code);
    // Aggregate elapsed time on the JIT initialization thread only. No guest
    // addresses or symbol names. Can be used even when no window was created.
    if (!strcmp(why,"image") || !strcmp(why,"exit") || !strcmp(why,"terminate")) {
        u64 freq = atomic_load_explicit(&jit_freq, memory_order_relaxed);
        if (!freq) return;
        unsigned long long us[JT_COUNT];
        for (int i = 0; i < JT_COUNT; ++i)
            us[i] = (unsigned long long)((double)atomic_load_explicit(&jit_ticks[i],
                memory_order_relaxed) * 1000000.0 / (double)freq);
        fprintf(stderr, "[R315JIT] phase=%s build_us=%llu restore_us=%llu clear_us=%llu link_us=%llu\n",
                why, us[JT_BUILD], us[JT_RESTORE], us[JT_CLEAR], us[JT_LINK]);
    }
}
// Never record guest paths, private variable names, or their values.
void history_missing(const char *name, u32 error, u32 disposition, const char *reason) {
    static _Atomic u32 files;
    static _Atomic u64 env_seen;
    if (!history_enabled || !name) return;
    const char *kind="other", *ext="other";
    if (error==203) {
        static const char *const keys[]={"APPDATA","LOCALAPPDATA","TEMP","TMP","USERPROFILE","HOMEPATH",
            "ProgramData","USERDOMAIN_ROAMINGPROFILE","SystemRoot","windir","PATH","ComSpec","OS",
            "PROCESSOR_ARCHITEW6432","NUMBER_OF_PROCESSORS","PSModulePath","PUBLIC","ProgramFiles",
            "ProgramFiles(x86)","CommonProgramFiles","SystemDrive","SESSIONNAME","USERNAME","USERDOMAIN",
            "ALLUSERSPROFILE","HOMEDRIVE","__COMPAT_LAYER","LANG","TZ","HOME",
            "ProgramW6432","CommonProgramW6432","CommonProgramFiles(x86)","PATHEXT","LOGONSERVER",
            "PROCESSOR_LEVEL","PROCESSOR_REVISION","PROCESSOR_IDENTIFIER","PROCESSOR_ARCHITECTURE",
            "COMPUTERNAME","OSVER","OneDrive","APPDATA_ROAMING","LOCALAPPDATALOW","WINDIR_OVERRIDE",
            "WINEPREFIX","WINEDEBUG","DXVK_CONFIG_FILE","VK_ICD_FILENAMES","OMP_NUM_THREADS"};
        size_t index=0;
        for (size_t i=0;i<sizeof keys/sizeof *keys;i++) if (!strcasecmp(keys[i],name)) {kind=keys[i];index=i+1;break;}
        _Static_assert(sizeof keys/sizeof *keys < 51, "reserve category bits");
        if (!strncasecmp(name,"mimalloc_",9)) {kind="mimalloc";index=51;}
        if (!strcasecmp(name,"SSLKEYLOGFILE")) {kind="tls_debug";index=52;}
        if (!strcasecmp(name,"no_proxy")) {kind="no_proxy";index=53;}
        if (!strcasecmp(name,"http_proxy")) {kind="http_proxy";index=54;}
        if (!strcasecmp(name,"https_proxy")) {kind="https_proxy";index=55;}
        if (!strcasecmp(name,"all_proxy")) {kind="all_proxy";index=56;}
        if (!strcasecmp(name,"SSL_CERT_FILE")) {kind="tls_file";index=57;}
        if (!strcasecmp(name,"SSL_CERT_DIR")) {kind="tls_dir";index=58;}
        if (!strncasecmp(name,"QT_",3)) {kind="qt";index=60;}
        if (!strncasecmp(name,"SDL_",4)) {kind="sdl";index=61;}
        if (!strncasecmp(name,"OPENSSL_",8)) {kind="openssl";index=62;}
        if (!strncasecmp(name,"COMPlus_",8)) {kind="clr";index=63;}
        u64 bit=1ull<<index;
        if (atomic_fetch_or_explicit(&env_seen,bit,memory_order_relaxed)&bit) return;
    } else {
        if (atomic_fetch_add_explicit(&files,1,memory_order_relaxed)>=48) return;
        kind=!strncasecmp(name,"\\\\.\\",4) ? "device" :
             !strncasecmp(name,"\\\\?\\",4) ? "extended" :
             !strncasecmp(name,"C:\\Windows\\",11) ? "windows" :
             !strncasecmp(name,"C:\\Users\\",9) ? "profile" :
             !strncasecmp(name,"C:\\ProgramData\\",15) ? "programdata" :
             !strncasecmp(name,"C:\\",3) ? "system_drive" :
             name[0] && name[1]==':' ? "other_drive" : "relative_or_unc";
        if (!strcasecmp(kind,"other_drive") || !strcmp(kind,"relative_or_unc")) {
            char resolved[4096];
            extern bool path_full(const char *, char *, size_t);
            if (path_full(name,resolved,sizeof resolved)) {
                if (!strncasecmp(resolved,"Z:\\storage\\emulated\\",20)) kind="internal";
                else if (!strncasecmp(resolved,"Z:\\storage\\",11)) kind="volume";
                else if (!strncasecmp(resolved,"Z:\\sdcard\\",10)) kind="internal";
                else if (resolved[0]=='Z') kind="host";
                else if (!strncasecmp(resolved,"C:\\Windows\\",11)) kind="windows";
                else if (!strncasecmp(resolved,"C:\\Users\\",9)) kind="profile";
                else if (!strncasecmp(resolved,"C:\\ProgramData\\",15)) kind="programdata";
                else if (!strncasecmp(resolved,"C:\\Program Files",16) &&
                         (resolved[16]=='\\' || !strncasecmp(resolved+16," (x86)\\",7))) kind="programfiles";
                else if (resolved[0]=='C') kind="system_drive";
                else kind="unmapped";
            } else if (name[0]=='\\' && name[1]=='\\') kind="unc";
        }
        if (!strcmp(kind,"system_drive") || !strcmp(kind,"relative_or_unc")) {
            char path[4096];
            extern bool path_full(const char *, char *, size_t);
            if (path_full(name,path,sizeof path)) {
                static const char *const dirs[]={"Windows","Program Files","Program Files (x86)","HoYoPlay","Users","ProgramData","Temp"};
                static const char *const labels[]={"windows","programfiles","programfiles32","launcher","profile","programdata","temp"};
                if (path[0]=='C') for (size_t i=0;i<sizeof dirs/sizeof *dirs;i++) {
                    size_t n=strlen(dirs[i]);
                    if (!strncasecmp(path+3,dirs[i],n) && (!path[n+3] || path[n+3]=='\\')) { kind=labels[i]; break; }
                }
                if (!strncasecmp(path,"C:\\ssl\\",7)) {
                    kind="ssl";
                    if (!strcasecmp(path+7,"openssl.cnf")) kind="ssl_config";
                    if (!strcasecmp(path+7,"cert.pem")) kind="ssl_bundle";
                }
                unsigned depth=0;
                static _Thread_local u64 previous;
                u64 key=5381;
                for (const unsigned char *q=(const unsigned char *)path; *q; ++q) {
                    if (*q=='\\') ++depth;
                    key=key*33u+*q;
                }
                fprintf(stderr,"[path-check] tid=%u depth=%u repeat=%d relative=%d\n",
                    self ? self->id : 0,depth,previous==key,!(name[0] && name[1]==':'));
                previous=key;
            }
        }
        const char *dot=strrchr(name,'.');
        static const char *const types[]={".log",".ini",".json",".exe",".dll",".sys",".dat",".cfg",".txt",".xml",".db",".tmp",".pak"};
        if (dot) for (size_t i=0;i<sizeof types/sizeof *types;i++)
            if (!strcasecmp(dot,types[i])) {ext=types[i]+1;break;}
    }
    fprintf(stderr,"[R1811] pid=%d tid=%u missing=%u category=%s ext=%s disposition=%u reason=%s trailing=%d\n",
        getpid(),self ? self->id : 0,error,kind,ext,disposition,reason,
        error==3 && *name && (name[strlen(name)-1]=='\\' || name[strlen(name)-1]=='/'));
}
void history_wait(const char *event, u32 code);
void history_wait(const char *event, u32 code) {
    static _Atomic u32 marks;
    if (history_enabled && atomic_fetch_add_explicit(&marks,1,memory_order_relaxed)<64)
        history_mark(event,code);
}
void history_graphics(const char *event, u32 code) {
    static _Atomic u32 marks;
    if (history_enabled && atomic_fetch_add_explicit(&marks,1,memory_order_relaxed)<96)
        history_mark(event,code);
}
// Startup diagnostics for Win32 compatibility. Keep only the identities of
// Vigil's implemented Windows APIs and aggregate counters. No arguments,
// environment, registry keys, return values or guest pointers are retained.
// Gate all work on VIGIL_HISTORY=1. Calls on short-lived threads count too.
typedef struct {
    _Atomic u32 count, zero, invalid, changed;
    _Atomic u64 first_us, last_us;
} StartupCounts;
static StartupCounts *startup_counts;

static void startup_collect(u32 k, u64 result, u32 before, u32 after, u64 us) {
    if (!startup_counts) return;
    StartupCounts *s = &startup_counts[k];
    if (!atomic_fetch_add_explicit(&s->count,1,memory_order_relaxed))
        atomic_store_explicit(&s->first_us,us,memory_order_relaxed);
    atomic_store_explicit(&s->last_us,us,memory_order_relaxed);
    if (!result) atomic_fetch_add_explicit(&s->zero,1,memory_order_relaxed);
    if ((u32)result == UINT32_MAX)
        atomic_fetch_add_explicit(&s->invalid,1,memory_order_relaxed);
    if (after && after != before)
        atomic_fetch_add_explicit(&s->changed,1,memory_order_relaxed);
}
static void startup_report(void) {
    if (!startup_counts) return;
    u32 emitted=0, skipped=0;
    for (u32 k=0;k<STUB_MAX;++k) {
        StartupCounts *s = &startup_counts[k];
        u32 n=atomic_load_explicit(&s->count,memory_order_relaxed);
        if (!n) continue;
        if (emitted >= 512) { skipped++; continue; }
        const char *name=natives[k].name, *dll=natives[k].dll;
        if (!name || !dll || !*dll || !*name) continue;
        fprintf(stderr,"[R39API] %.32s.%.64s count=%u zero=%u invalid=%u changed=%u first_us=%llu last_us=%llu\n",
                dll,name,n,atomic_load(&s->zero),atomic_load(&s->invalid),
                atomic_load(&s->changed),(unsigned long long)atomic_load(&s->first_us),
                (unsigned long long)atomic_load(&s->last_us));
        emitted++;
    }
    fprintf(stderr,"[R39API] emitted=%u skipped=%u\n",emitted,skipped);
}
void history_start(void) {
    const char *flag = getenv("VIGIL_HISTORY");
    qa_dispatch_only = flag && !strcmp(flag,"dispatch");
    history_enabled = flag && !strcmp(flag,"1");
    if (!history_enabled) return;
    if (pthread_key_create(&history_key,history_release)) {
        history_enabled = false;
        fprintf(stderr,"[R19] history unavailable\n");
        return;
    }
    startup_counts=calloc(STUB_MAX,sizeof(*startup_counts));
    history_mark("start",0);
    fprintf(stderr,"[R19] history_pid=%d ring=%u bytes=%zu max_rings=%u\n",
            getpid(),(unsigned)HISTORY_SIZE,sizeof(ApiHistory),(unsigned)HISTORY_LIMIT);
}
void history_dump(const char *why, u32 code) {
    if (!history_enabled) return;
    history_mark(why, code);
    if (code || !strcmp(why,"exit") || !strcmp(why,"terminate")) {
        milestone_report();
        history_first_dump();
        history_group_dump();
        startup_report();
    }
    if (!code) return;
    fprintf(stderr,"[R19] history_pid=%d live=%u skipped=%u\n",getpid(),
            atomic_load(&history_live),atomic_load(&history_skipped));
    if (!history) return;
    u64 last = history->seq;
    u32 count = last < HISTORY_SIZE ? (u32)last : HISTORY_SIZE;
    char line[2048];
    for (u32 i=0; i<count;) {
        int pos = snprintf(line,sizeof(line),"[R182] pid=%d tid=%u first=%llu", getpid(),
                self ? self->id : 0, (unsigned long long)(last-count+i+1));
        for (int j=0; j<12 && i<count; j++,i++) {
            ApiStep a = history->step[(last-count+i+1)&(HISTORY_SIZE-1)];
            int n = snprintf(line+pos,sizeof(line)-(size_t)pos," %.32s.%.64s%s%x@%llu+%u:%c",
                natives[a.api].dll ? natives[a.api].dll : "-", natives[a.api].name,
                a.result ? "/" : "?",a.error,(unsigned long long)a.entered_us,
                a.elapsed_us,a.result ? a.result : '-');
            if (n<0 || (size_t)n>=sizeof(line)-(size_t)pos) return;
            pos+=n;
        }
        fprintf(stderr,"%s\n",line);
    }
}
static u8 groups[STUB_MAX];
int native_group(u32 k) { return k < STUB_MAX && groups[k] ? groups[k] : CPU_FRAMELOG_OTHER; }
int fl_group(const char *s) {
    if (!s) return CPU_FRAMELOG_OTHER;
    if (!strncasecmp(s, "ntdll", 5) || !strncasecmp(s, "kernel32", 8) || !strncasecmp(s, "kernelbase", 10)) return CPU_FRAMELOG_NT;
    if (strcasestr(s, "d3d") || strcasestr(s, "dxgi") || strcasestr(s, "direct3d")) return CPU_FRAMELOG_D3D;
    if (!strncasecmp(s, "user32", 6) || !strncasecmp(s, "win32u", 6)) return CPU_FRAMELOG_GUI;
    return CPU_FRAMELOG_OTHER;
}
static pthread_mutex_t native_lock = PTHREAD_MUTEX_INITIALIZER;
static u64 return_stub;
u32 return_stub_code(void); // số của cửa kết thúc guest_call
u64 thread_base[2]; // pe.c: chỗ trong kernel32!BaseThreadInitThunk và ntdll!RtlUserThreadStart mà hàm chính của luồng trả về

u64 native_stub(const char *dll, const char *name, ApiFn fn); // pe.c dùng
u64 native_stub(const char *dll, const char *name, ApiFn fn) { // fn NULL: hàm engine chưa viết, chỉ báo khi bị gọi
    pthread_mutex_lock(&native_lock);
    if (native_count == STUB_MAX) die("quá nhiều hàm API");
    u32 k = native_count++;
    static const char *last; static int last_g; if (dll != last || !dll) { last_g = fl_group(dll); last = dll; } // dựng ảnh DLL gọi hàng nghìn lần liền với cùng một hằng chuỗi
    groups[k] = last_g;
    natives[k].fn = fn; natives[k].dll = dll; natives[k].name = name;
    u8 *p = stubs + STUB * k;
    memcpy(p + 1, &k, 4);
    p[0] = 0xf4;
    pthread_mutex_unlock(&native_lock);
    return (u64)p;
}

// VIGIL_TRACE="d3d12,dxgi.,CreateFile": --trace chỉ in hàm có chứa một trong các mẩu này, hàm khác vẫn chạy đường nhanh
static bool traced(u32 k) {
    static const char *only; static u8 seen[STUB_MAX]; static bool asked;    // seen: 1 có, 2 không
    if (!trace_api) return false;
    if (!asked) { only = getenv("VIGIL_TRACE"); asked = true; }
    if (!only) return true;
    if (!seen[k]) {
        char full[200]; bool yes = false; snprintf(full, sizeof full, "%s.%s", natives[k].dll ? natives[k].dll : "", natives[k].name ? natives[k].name : "");
        for (const char *p = only; *p && !yes; ) { char t[64]; size_t n = strcspn(p, ","); snprintf(t, sizeof t, "%.*s", (int)n, p); yes = *t && strcasestr(full, t); p += n; if (*p) p++; }
        seen[k] = yes ? 1 : 2;
    }
    return seen[k] == 1;
}
static inline bool api_leave(Cpu *c) { // true: có bên muốn dừng luồng này
    if (!gate_light) { atomic_store(&c->in_api, 0); return atomic_load(&c->poll); }
    atomic_store_explicit(&c->in_api, 0, memory_order_relaxed);
    atomic_signal_fence(memory_order_seq_cst);
    bool stop = atomic_load_explicit(&c->poll, memory_order_relaxed);
    atomic_thread_fence(stop ? memory_order_seq_cst : memory_order_acquire); // dừng: bên kia phải thấy in_api tắt trước khi thấy thanh ghi đổi
    return stop;
}
void native_call(Cpu *c, u32 k);
void native_call(Cpu *c, u32 k) {
    if (k == STUB_RETURN) { c->stop = 1; return; }
    if (k >= STUB_MAX || !natives[k].name) { // cửa API nằm rải rác (pe.c dựng ảnh cho từng DLL), nên F4 nào không mang số đã cấp thì là HLT thật
        c->trap = 0xC0000096; raise(SIGILL);
        die("HLT tại rip %#lx", (long)c->rip);
    }
    bool audit = opt_on(OPT_API_ERRORS);
    if (!natives[k].fn && audit) api_error(natives[k].dll,natives[k].name,127);
    if (!natives[k].fn) die("chưa có hàm %s.%s, bị gọi từ %#lx", natives[k].dll, natives[k].name, (long)*(u64 *)c->r[RSP]);
    c->native++;
    atomic_store_explicit(&c->in_api, 1, memory_order_release);
    u64 seq = 0;
    ApiStep *step = NULL;
    if (history_enabled && history_acquire()) {
        seq = ++history->seq;
        step = &history->step[seq & (HISTORY_SIZE-1)];
        *step = (ApiStep){ .seq=seq, .api=(u16)k, .entered_us=history_us() };
    }
    bool show = traced(k);
    if (show) fprintf(stderr, "[%u] %s.%s(%lx, %lx, %lx, %lx)\n", self->id, natives[k].dll, natives[k].name, (long)c->r[RCX], (long)c->r[RDX], (long)c->r[R8], (long)c->r[R9]);
    u64 stamp = audit ? api_error_stamp : 0;
    bool capture_first = history_enabled;
    unsigned mark = capture_first ? milestone_start(k,step ? step->entered_us : 0) : MILESTONES;
    u32 before = (audit || capture_first) ? get_err(c) : 0;
    if (audit) api_enter(natives[k].name);
    u64 v = fl_detail() ? fl_api(c, natives[k].fn, native_group(k)) : natives[k].fn(c); // rip vẫn ở cửa API trong lúc này: phần ngoại lệ dựa vào đó
    if (mark < MILESTONES) milestone_end(mark,(u32)v,get_err(c));
    if (step && step->seq == seq) {
        u64 now = history_us();
        u64 elapsed = now >= step->entered_us ? now-step->entered_us : 0;
        if (mark < MILESTONES) milestone_time(mark,elapsed,(u32)v,get_err(c));
        step->elapsed_us = elapsed > UINT32_MAX ? UINT32_MAX : (u32)elapsed;
        step->error = get_err(c);
        startup_collect(k,v,before,step->error,step->entered_us);
        // Classify the return value, not success: individual APIs differ.
        step->result = !v ? 'Z' : v == ~0ull ? 'M' : 'V';
    }
    if (capture_first)
        history_first(k,v,before,get_err(c),step && step->seq == seq ? step->entered_us : 0);
    if (audit) api_result(natives[k].dll,natives[k].name,v,stamp == api_error_stamp ? before : 0,get_err(c));
    if (show) fprintf(stderr, "[%u] %s = %lx\n", self->id, natives[k].name, (long)v);
    c->r[RAX] = v;
    c->rip = *(u64 *)c->r[RSP];
    c->r[RSP] += 8;
    // Một bên bật poll rồi xem in_api, bên này tắt in_api rồi xem poll: ít nhất một bên thấy bên kia.
    if (api_leave(c)) c->stop |= 2;
}

// Cho jit.c gọi thẳng hàm C của một cửa API. NULL: phải đi qua native_call ở trên
const char *native_info(u32 k, void **fn);
// History disables JIT shortcuts, not the WOW import resolver.
const char *wow_native_info(u32 k, void **fn);
const char *native_info(u32 k, void **fn) {
    if (k >= STUB_MAX || !natives[k].fn || history_enabled || qa_dispatch_only || traced(k)) return NULL;
    return wow_native_info(k, fn);
}
const char *wow_native_info(u32 k, void **fn) {
    if (k >= STUB_MAX || !natives[k].fn) return NULL;
    memcpy(fn, &natives[k].fn, sizeof(*fn));
    return natives[k].name ? natives[k].name : "";
}

bool native_label(u32 k, char *out, size_t cap);
bool native_label(u32 k, char *out, size_t cap) {
    if (k >= STUB_MAX || !natives[k].name || !*natives[k].name) return false;
    snprintf(out, cap, "%s.%s", natives[k].dll ? natives[k].dll : "?", natives[k].name);
    return true;
}
// Tên hàm của cửa API đang đứng ở rip, cho báo cáo ngăn xếp. false: rip không phải cửa API
bool native_at(u64 rip, char *out, size_t cap);
bool native_at(u64 rip, char *out, size_t cap) {
    u32 k; if (!rip || (rip - (u64)stubs >= STUB * STUB_MAX && !module_at(rip))) return false;
    if (*(u8 *)rip != 0xf4) return false;
    memcpy(&k, (u8 *)rip + 1, 4);
    return native_label(k, out, cap);
}

// Hàm ghi lệnh vẽ và hàm của thiết bị D3D12: chỉ đọc tham số game đưa vào, mà luật API cấm luồng khác sửa chúng giữa chừng. Fence, Map, QueryInterface
// của đối tượng khác không nằm trong nhóm này: game đọc chúng rồi đọc tiếp dữ liệu do bên khác ghi, nên thứ tự các lần đọc phải giữ.
bool native_draw(u32 k);
bool native_draw(u32 k) { return k < STUB_MAX && natives[k].dll && (!strcmp(natives[k].dll, "ID3D12GraphicsCommandList") || !strcmp(natives[k].dll, "ID3D12Device")); }

void run_init(void) {
    decode_init();
    size_t n = STUB * (STUB_MAX + 1);
    stubs = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (stubs == MAP_FAILED) die("không cấp được vùng cửa API");
    u32 k = STUB_RETURN;
    return_stub = (u64)(stubs + STUB * STUB_MAX);
    memcpy((u8 *)return_stub + 1, &k, 4);
    *(u8 *)return_stub = 0xf4;
}

// Khi không dịch được: chạy từng lệnh, giữ lệnh đã giải mã trong một bảng nhỏ của từng luồng.
typedef struct { u64 rip; u32 epoch; Insn i; u8 raw[16]; } Decoded; // epoch: lượt code_epoch lúc giải mã, khác thì ô coi như trống (không xoá cả bảng mỗi khi mã đổi). raw: byte gốc, để thấy chương trình tự sửa mã mà không báo (Java)
enum { DECODED = 1 << 13, DECODED_JIT = 1 << 8 }; // có bộ dịch thì chỉ vài lệnh lẻ qua đây: 8192 ô là hơn nửa MB cho mỗi luồng
static __thread Decoded *decoded;
static _Atomic u32 code_epoch;

void x87_slow(Cpu *c);
bool vm_noexec(u64 at) __attribute__((weak));    // nt_core.c: trang không cho chạy
void seh_no_exec(Cpu *c) __attribute__((weak));  // nt_seh.c
// So byte gốc với mã đang nằm trong bộ nhớ. Không gọi memcmp: đây là phần nặng nhất của mỗi lệnh. Sát cuối trang thì không được đọc lố.
static inline __attribute__((always_inline)) bool same_code(const Decoded *e, const u8 *at) {
    const u32 n = e->i.len; u64 a, b;
    if (__builtin_expect(((u64)at & 4095) > 4080, 0)) return !memcmp(e->raw, at, n);
    memcpy(&a, e->raw, 8); memcpy(&b, at, 8);
    if (n < 8) return !((a ^ b) & ((1ull << 8 * n) - 1));
    if (a != b) return false;
    memcpy(&a, e->raw + 8, 8); memcpy(&b, at + 8, 8);
    return n >= 16 ? a == b : !((a ^ b) & ((1ull << 8 * (n - 8)) - 1));
}
static inline __attribute__((always_inline)) void step(Cpu *c) { // ép inline: vòng lặp thông dịch không được mất thêm một lần gọi
    if (__builtin_expect(c->ftag & 0x300, 0)) x87_slow(c); // bộ dịch để x87 ở dạng riêng
    u32 now = atomic_load_explicit(&code_epoch, memory_order_acquire), size = use_jit ? DECODED_JIT : DECODED;
    if (__builtin_expect(!decoded, 0) && !(decoded = calloc(size, sizeof(*decoded)))) die("hết bộ nhớ");
    Decoded *e = &decoded[(c->rip * 0x9e3779b97f4a7c15ull) >> 51 & (size - 1)];
    if (!c->rip || e->rip != c->rip || e->epoch != now || !same_code(e, (const u8 *)c->rip)) { // 0 cũng là dấu ô trống, không được chạy lệnh cũ
        e->rip = 0; // decode có thể vấp trang cấm và nhảy ra ngoài: không để lại ô nửa vời
        if (vm_noexec && seh_no_exec && c->rip && vm_noexec(c->rip)) { seh_no_exec(c); return; }
        bool ok = decode((const u8 *)c->rip, c->rip, &e->i);
        if (ok && e->i.len <= sizeof e->raw) { memcpy(e->raw, (const void *)c->rip, e->i.len); e->rip = c->rip; e->epoch = now; }
    }
    execute(c, &e->i, c->rip + e->i.len);
}

void thread_poll(Cpu *c); // nt_thread.c: SuspendThread, TerminateThread
// jit.c
bool jit_run(Cpu *c, bool call);
void jit_out(Cpu *c, bool out);
void jit_drop(u64 at, u64 bytes);
void jit_thread_free(Cpu *c);

// Cờ TF: chạy đúng một lệnh rồi báo bẫy từng bước. Cờ không nằm trong Cpu, nên nơi đặt nó phải gọi tới đây
static __thread bool step_pending;
void step_after(u32 eflags);
void step_after(u32 eflags) { step_pending = eflags >> 8 & 1; }
_Noreturn void single_step(Cpu *c);
__attribute__((cold, noinline)) void single_step(Cpu *c) { // c->rip đã ở lệnh kế
    step(c);
    c->trap = 0x80000004; raise(SIGILL);
    die("bẫy từng bước mà không ai xử lý");
}
void run_loop(Cpu *c);
void run_first(Cpu *c);
void run_loop(Cpu *c) {
    if (__builtin_expect(step_pending, 0)) { step_pending = false; single_step(c); }
    for (;;) {
        if (__builtin_expect(atomic_load(&c->poll), 0)) { c->stop &= ~2u; jit_out(c, true); thread_poll(c); jit_out(c, false); }
        if (c->stop & 1) break;
        c->stop = 0;
        if (!use_jit || !jit_run(c, false)) step(c);
    }
    c->stop = 0;
}
void run_first(Cpu *c) { // vào một hàm khách: thường thì nó chạy trọn trong lượt này
    bool halt = api_leave(c);
    c->stop = 0;
    if (__builtin_expect(use_jit && !halt, 1)) jit_run(c, true);
    if (__builtin_expect(c->stop & 1, 1)) c->stop = 0; else run_loop(c);
}

void code_changed(u64 at, u64 bytes) {
    atomic_fetch_add(&code_epoch, 1);
    if (use_jit) jit_drop(at, bytes);
}

void enable_tso(void) {
    if (tso) return;
    tso = true;
    if (use_jit) jit_flush();
}

// frame_run cất những thanh ghi mà hàm C phải giữ vào jb rồi sang run_first. frame_jump lấy lại chúng rồi sang run_loop, và run_loop trả về đúng chỗ gọi
// frame_run. Nhìn từ C thì frame_run chỉ trả về một lần, nên không cần setjmp, vốn nặng hơn và bắt trình biên dịch cất mọi biến ra ngăn xếp.
void frame_run(void *jb, Cpu *c);
_Noreturn void frame_jump(void *jb, Cpu *c);
#if defined(__aarch64__)
__asm__(".text\n.p2align 4\n.globl frame_run\n.hidden frame_run\n.type frame_run, %function\nframe_run:\n"
        "stp x19, x20, [x0]\nstp x21, x22, [x0, #16]\nstp x23, x24, [x0, #32]\nstp x25, x26, [x0, #48]\nstp x27, x28, [x0, #64]\nstp x29, x30, [x0, #80]\n"
        "mov x2, sp\nstp d8, d9, [x0, #96]\nstp d10, d11, [x0, #112]\nstp d12, d13, [x0, #128]\nstp d14, d15, [x0, #144]\nstr x2, [x0, #160]\nmov x0, x1\nb run_first\n"
        ".globl frame_jump\n.hidden frame_jump\n.type frame_jump, %function\nframe_jump:\n"
        "ldp x19, x20, [x0]\nldp x21, x22, [x0, #16]\nldp x23, x24, [x0, #32]\nldp x25, x26, [x0, #48]\nldp x27, x28, [x0, #64]\nldp x29, x30, [x0, #80]\n"
        "ldr x2, [x0, #160]\nldp d8, d9, [x0, #96]\nldp d10, d11, [x0, #112]\nldp d12, d13, [x0, #128]\nldp d14, d15, [x0, #144]\nmov sp, x2\nmov x0, x1\nb run_loop\n");
#elif defined(__x86_64__)
__asm__(".text\n.p2align 4\n.globl frame_run\n.hidden frame_run\n.type frame_run, @function\nframe_run:\n"
        "mov %rbx, (%rdi)\nmov %rbp, 8(%rdi)\nmov %r12, 16(%rdi)\nmov %r13, 24(%rdi)\nmov %r14, 32(%rdi)\nmov %r15, 40(%rdi)\nmov %rsp, 48(%rdi)\n"
        "mov (%rsp), %rax\nmov %rax, 56(%rdi)\nmov %rsi, %rdi\njmp run_first@PLT\n"
        ".globl frame_jump\n.hidden frame_jump\n.type frame_jump, @function\nframe_jump:\n"
        "mov (%rdi), %rbx\nmov 8(%rdi), %rbp\nmov 16(%rdi), %r12\nmov 24(%rdi), %r13\nmov 32(%rdi), %r14\nmov 40(%rdi), %r15\nmov 48(%rdi), %rsp\n"
        "mov 56(%rdi), %rax\nmov %rax, (%rsp)\nmov %rsi, %rdi\njmp run_loop@PLT\n");
#else
#error "cần viết frame_run cho loại máy này"
#endif
_Static_assert(sizeof(sigjmp_buf) >= 168, "chỗ cất trong CallFrame quá nhỏ");

u32 return_stub_code(void) { u32 k; memcpy(&k, (u8 *)return_stub + 1, 4); return k; }
u64 guest_call(Cpu *c, u64 fn, int n, const u64 *a) {
    if (__builtin_expect(wow_on, 0)) return wow_call(c, fn, n, a); // EXE 32 bit: nt_wow.c
    CallFrame f; // không khởi tạo cả jb: 300 byte
    f.prev = self->frames; f.rsp = c->r[RSP];
    u64 r[16], rip = c->rip;
    u32 in_api = atomic_load_explicit(&c->in_api, memory_order_relaxed);
    memcpy(r, c->r, sizeof(r)); // hàm C đang gọi còn đọc tham số của nó trong c->r
    u64 sp = (f.rsp - 8 * (u64)(n < 4 ? 4 : n)) & ~15ull;
    switch (n) {
    default: for (int k = 4; k < n; k++) ((u64 *)sp)[k] = a[k]; // fall through
    case 4: c->r[R9] = a[3]; // fall through
    case 3: c->r[R8] = a[2]; // fall through
    case 2: c->r[RDX] = a[1]; // fall through
    case 1: c->r[RCX] = a[0]; // fall through
    case 0: break;
    }
    u64 back = return_stub;
    if (!f.prev && n <= 4 && thread_base[1]) { // lần gọi ngoài cùng của luồng: hai khung nền như Windows, để ai lùi ngăn xếp cũng tới 0 đúng chỗ
        u64 low = sp - 0x60;
        memset((void *)low, 0, 0x60);
        *(u64 *)(low + 0x28) = thread_base[1];
        back = thread_base[0]; sp = low;
    }
    sp -= 8;
    *(u64 *)sp = back;
    c->r[RSP] = sp;
    c->rip = fn;
    self->frames = &f;
    frame_run(&f.jb, c); // guest_resume quay về đây khi longjmp hay unwind dừng ở khung nằm trong lần gọi này
    self->frames = f.prev;
    u64 v = c->r[RAX];
    memcpy(c->r, r, sizeof(r));
    c->rip = rip;
    atomic_store_explicit(&c->native, atomic_load_explicit(&c->native, memory_order_relaxed) + 1, memory_order_relaxed); // chỉ luồng này ghi
    atomic_store_explicit(&c->in_api, in_api, memory_order_release);
    return v;
}

void wow_unwound(u32 sp); // nt_wow.c
void guest_resume(Cpu *c) {
    CallFrame *f = self->frames;
    if (!f) die("guest_resume ngoài mọi lần gọi");
    while (f->prev && f->rsp <= c->r[RSP]) f = f->prev; // lần gọi bắt đầu ở dưới nơi muốn tới thì đã bị bỏ lại
    self->frames = f;
    if (wow_on) wow_unwound((u32)c->r[RSP]);
    c->stop = 0;
    frame_jump(&f->jb, c);
}

enum { TEB_SIZE = 0x4000, GUARD = 0x4000 }; // 16 KB: đủ cho cả máy dùng trang 4 KB lẫn 16 KB
Thread *thread_new(u64 stack_size) {
    static _Atomic u32 next_id = 0x100;
    if (stack_size < 1 << 16) stack_size = 1 << 16;
    stack_size = (stack_size + 0xffff) & ~0xffffull;
    Thread *t = NULL;
    if (posix_memalign((void **)&t, 64, (sizeof(*t) + 63) & ~63ul)) return NULL;
    memset(t, 0, sizeof(*t));
    u8 *m = mmap(NULL, TEB_SIZE + GUARD + stack_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (m == MAP_FAILED) { free(t); return NULL; }
    mprotect(m + TEB_SIZE, GUARD, PROT_NONE);
    t->teb = m;
    t->stack_low = (u64)m + TEB_SIZE + GUARD;
    t->stack_high = t->stack_low + stack_size;
    t->id = atomic_fetch_add(&next_id, 4);
    Cpu *c = &t->cpu;
    c->gs = (u64)m;
    c->thread = t;
    c->r[RSP] = t->stack_high - 0x100;
    c->mxcsr = 0x1f80;
    x87_reset(c);
    c->fcw = 0x27f; // Windows mở luồng với x87 làm tròn 53 bit
    *(u64 *)(m + TEB_STACKBASE) = t->stack_high;
    *(u64 *)(m + TEB_STACKLIMIT) = t->stack_low + (stack_size > 0x10000 ? 0x3000 : 0); // như Windows: trên các trang canh, không trùng DeallocationStack
    *(u64 *)(m + 0x1478) = t->stack_low; // DeallocationStack
    *(u64 *)(m + TEB_SELF) = (u64)m;
    *(u64 *)(m + TEB_PID) = (u64)getpid();
    *(u64 *)(m + TEB_TID) = t->id;
    *(u64 *)(m + TEB_PEB) = peb_address;
    return t;
}

void thread_free(Thread *t) { // luồng tự gọi cho chính nó, hoặc luồng mẹ gọi khi con chưa từng chạy
    if (t == self || !self) { free(decoded); decoded = NULL; }
    if (fl_forget) fl_forget(&t->cpu);
    jit_thread_free(&t->cpu);
    munmap(t->teb, t->stack_high - (u64)t->teb);
    free(t);
}
