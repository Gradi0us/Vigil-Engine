// Sổ TSV: loại, tên, nơi gọi, chương trình, số lần.
#include "nt_thieu.h"
#include <errno.h>
#include <strings.h>
#include <fcntl.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

enum { MAX_ROWS = 4096, WIDTH = 20 };

// Chỉ nhận tên, không đưa đường dẫn hoặc ký tự điều khiển vào sổ.
static const char *identifier(const char *s, size_t limit) {
    if (!s || !*s || strnlen(s, limit + 1) > limit) return "?";
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p)
        if (*p < 33 || *p > 126 || strchr("/\\:", *p)) return "?";
    return s;
}

static const char *base_name(const char *s) {
    const char *p = strrchr(s, '/');
    if (p) s = p + 1;
    p = strrchr(s, '\\');
    return identifier(p ? p + 1 : s, 128);
}

// Mỗi lần mở có khóa flock riêng, kể cả hai luồng trong cùng tiến trình.
// Ghi ngay bằng pwrite, không phụ thuộc atexit hay bộ đệm stdio.
static bool update(FILE *file, const char *key, size_t len) {
    int fd = fileno(file);
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode)) return false;
    while (flock(fd, LOCK_EX)) if (errno != EINTR) return false;

    char row[1024];
    unsigned rows = 0;
    off_t pos = 0;
    while (rows < MAX_ROWS && fgets(row, sizeof row, file)) {
        size_t n = strlen(row);
        if (!n || row[n - 1] != '\n') return false;
        if (n == len + WIDTH + 1 && !memcmp(row, key, len)) {
            char *end;
            unsigned long long count = strtoull(row + len, &end, 10);
            if (end != row + n - 1 || count >= UINT64_MAX) return false;
            snprintf(row, sizeof row, "%020llu", count + 1);
            return pwrite(fd, row, WIDTH, pos + len) == WIDTH;
        }
        pos += n;
        rows++;
    }
    if (rows == MAX_ROWS || ferror(file)) return false;
    int n = snprintf(row, sizeof row, "%s%020u\n", key, 1u);
    return n > 0 && (size_t)n < sizeof row && pwrite(fd, row, n, pos) == n;
}

static void record(const char *kind, const char *name, const Module *from) {
    int saved = errno;
    const char *path = getenv("VIGIL_THIEU");
    if (path && *path) {
        char key[960];
        int n = snprintf(key, sizeof key, "%s\t%s\t%s\t%s\t", kind, name,
                         from ? base_name(from->name) : "?",
                         main_module ? base_name(main_module->name) : "?");
        if (n > 0 && (size_t)n < sizeof key) {
            int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK, 0600);
            if (fd >= 0) {
                FILE *file = fdopen(fd, "r");
                if (file) {
                    if (update(file, key, (size_t)n)) opt_count(OPT_MISSING, 0);
                    fclose(file);
                } else close(fd);
            }
        }
    }
    errno = saved;
}

void missing_symbol(const char *kind, const char *dll, const char *name, u16 ordinal, const Module *from) {
    char symbol[672];
    if (name) snprintf(symbol, sizeof symbol, "%s!%s", base_name(dll), identifier(name, 512));
    else snprintf(symbol, sizeof symbol, "%s!#%u", base_name(dll), ordinal);
    record(kind, symbol, from);
}

void missing_event(Cpu *c, const char *kind, const char *name) {
    record(kind, name, module_at(*(u64 *)c->r[RSP]));
}

// Chỉ thay hàm khi nối DLL và đã bật sổ. Giữ nguyên kết quả và LastError.
static ApiFn device_control;
static u64 watch_control(Cpu *c) {
    u32 code = (u32)arg(c, 1);
    u64 result = device_control(c);
    if (!result && get_err(c) == 1) {
        char text[16];
        snprintf(text, sizeof text, "0x%08X", code);
        missing_event(c, "IOCTL", text);
    }
    return result;
}

#define CONSTANTS(X) X(CoFreeUnusedLibraries) X(CoFreeUnusedLibrariesEx) \
                     X(CoResumeClassObjects) X(CoSuspendClassObjects) X(CoFreeAllLibraries)
#define WATCH(n) static ApiFn original_##n; \
    static u64 watch_##n(Cpu *c) { missing_event(c, "constant", "ole32.dll!" #n); return original_##n(c); }
CONSTANTS(WATCH)

ApiFn missing_bind(const Api *api) {
    if (!strcmp(api->dll, "kernel32") && !strcmp(api->name, "DeviceIoControl")) {
        device_control = api->fn;
        return watch_control;
    }
    if (!strcmp(api->dll, "ole32")) {
#define MATCH(n) if (!strcmp(api->name, #n)) { original_##n = api->fn; return watch_##n; }
        CONSTANTS(MATCH)
    }
    return api->fn;
}

// Bảng chỉ thêm, không giữ khóa khi tiến trình dừng các luồng khác.
typedef struct Failure {
    struct Failure *next;
    _Atomic u64 calls;
    u32 code;
    char symbol[];
} Failure;
static _Atomic(Failure *) failures[2048];
static _Atomic u64 client_stages[QA_STAGE_COUNT];
void api_stage(enum ClientStage stage) {
    atomic_fetch_add_explicit(&client_stages[stage], 1, memory_order_relaxed);
}
__thread u64 api_error_stamp;

void api_error(const char *dll, const char *name, u32 code) {
    int saved = errno;
    char key[672];
    dll = base_name(dll ? dll : "?");
    snprintf(key, sizeof key, "%s%s!%s", dll, strchr(dll, '.') ? "" : ".dll", identifier(name, 512));
    u32 h = code;
    for (const unsigned char *s = (unsigned char *)key; *s; s++) h = h * 33 + *s;
    _Atomic(Failure *) *slot = &failures[h % 2048];
    Failure *head = atomic_load(slot), *item = NULL;
    do {
        for (Failure *p = head; p; p = p->next) {
            if (p->code == code && !strcmp(p->symbol, key)) {
                atomic_fetch_add_explicit(&p->calls, 1, memory_order_relaxed);
                free(item);
                goto done;
            }
        }
        if (!item) {
            item = malloc(sizeof *item + strlen(key) + 1);
            if (!item) goto done;
            strcpy(item->symbol, key);
            item->code = code;
            atomic_init(&item->calls, 1);
        }
        item->next = head;
    } while (!atomic_compare_exchange_weak(slot, &head, item));
done:
    errno = saved;
}

void api_absent(const char *dll, const char *name, u16 ordinal, u32 code) {
    char number[16];
    if (!name) { snprintf(number,sizeof number,"#%u",ordinal); name = number; }
    api_error(dll,name,code);
}

// LastError is sticky on success. In particular bind/listen/connect return
// zero on success, recv returns zero on EOF, and select returns zero on a
// timeout. None of them should inherit a prior environment lookup error.
static u32 winsock_error(const char *name, u64 value, u32 after) {
    const u32 r=(u32)value;
    if (!strcmp(name,"WSAStartup") || !strcasecmp(name,"getaddrinfo") ||
        !strcmp(name,"GetAddrInfoA") || !strcmp(name,"GetAddrInfoW") ||
        !strcasecmp(name,"getnameinfo") || !strcmp(name,"GetNameInfoW") ||
        !strncmp(name,"GetAddrInfoEx",13)) return r;
    if (!after) return 0;
    if (!strcmp(name,"WSAGetOverlappedResult") || !strcmp(name,"WSACreateEvent") ||
        !strcmp(name,"WSAResetEvent") || !strcmp(name,"WSASetEvent") ||
        !strcmp(name,"WSACloseEvent") || !strcmp(name,"gethostbyname") ||
        !strcmp(name,"gethostbyaddr") || !strncmp(name,"getservby",9) ||
        !strncmp(name,"getprotoby",10) || !strncmp(name,"WSAAsyncGet",11) ||
        !strcmp(name,"inet_ntop") || !strncmp(name,"InetNtop",8))
        return value ? 0 : after;
    // Address and byte-order helpers can legitimately return all bits set.
    if (r != UINT32_MAX || !strcmp(name,"inet_addr") || !strcmp(name,"htonl") ||
        !strcmp(name,"ntohl") || !strcmp(name,"htons") || !strcmp(name,"ntohs")) return 0;
    return after;
}

static bool device_api(const char *name) {
    return (name[0]=='D' && (!strcmp(name,"D3D11CreateDevice") ||
            !strcmp(name,"D3D11CreateDeviceAndSwapChain") ||
            !strcmp(name,"D3D11CoreCreateDevice") || !strcmp(name,"D3D11On12CreateDevice") ||
            !strcmp(name,"D3D12CreateDevice"))) ||
            (name[0]=='v' && !strcmp(name,"vkCreateDevice"));
}

// Count at dispatch even if the process exits before returning. No arguments
// or identifiers are retained. Only the opt-in QA path calls this function.
void api_enter(const char *name) {
    if (!name) return;
    // Đếm ngay khi vào hàm, không thu tên dịch vụ, đường dẫn hay dữ liệu I/O.
#define AW_IS(n) (!strcmp(name, #n "A") || !strcmp(name, #n "W"))
    switch (name[0]) {
    case 'O':
        if (AW_IS(OpenSCManager)) api_stage(QA_SCM_ENTER);
        else if (AW_IS(OpenService)) api_stage(QA_SVC_OPEN);
        break;
    case 'S':
        if (AW_IS(StartService)) api_stage(QA_SVC_START);
        else if (AW_IS(SetupDiGetClassDevs) || AW_IS(SetupDiGetClassDevsEx)) api_stage(QA_PNP_ENUM);
        break;
    case 'C':
        if (AW_IS(CreateService)) api_stage(QA_SVC_CREATE);
        else if (AW_IS(CreateProcess) || AW_IS(CreateProcessAsUser)) api_stage(QA_PROC_CREATE);
        else if (AW_IS(CreateFile) || !strcmp(name,"CreateFile2")) api_stage(QA_FILE_ENTER);
        break;
    case 'Q':
        if (!strcmp(name,"QueryServiceStatus") || !strcmp(name,"QueryServiceStatusEx")) api_stage(QA_SVC_QUERY);
        else if (AW_IS(QueryDosDevice)) api_stage(QA_DOS_DEVICE);
        break;
    case 'G':
        if (AW_IS(GetVolumeInformation) || AW_IS(GetVolumePathName) ||
            AW_IS(GetVolumeNameForVolumeMountPoint) || AW_IS(GetVolumePathNamesForVolumeName) ||
            !strcmp(name,"GetVolumeInformationByHandleW")) api_stage(QA_VOLUME_QUERY);
        break;
    case 'N': case 'Z':
        if (!strcmp(name,"NtLoadDriver") || !strcmp(name,"ZwLoadDriver")) api_stage(QA_DRIVER_LOAD);
        else if (!strcmp(name,"NtDeviceIoControlFile") || !strcmp(name,"ZwDeviceIoControlFile"))
            api_stage(QA_NT_IOCTL);
        break;
    case 'D': if (!strcmp(name,"DeviceIoControl")) api_stage(QA_IOCTL_ENTER); break;
    case 'L': if (AW_IS(LoadLibrary) || AW_IS(LoadLibraryEx)) api_stage(QA_LOADER_ENTER); break;
    case 'R': if (!strcmp(name,"RegisterWaitForSingleObject")) api_stage(QA_WAIT_REGISTER); break;
    }
#undef AW_IS
    if (device_api(name)) api_stage(QA_GFX_ENTER);
    else if (name[0]=='C') {
        if (!strcmp(name,"CreateDXGIFactory") || !strcmp(name,"CreateDXGIFactory1") ||
            !strcmp(name,"CreateDXGIFactory2")) api_stage(QA_DXGI_ENTER);
        else if (!strcmp(name,"CancelWaitableTimer")) api_stage(QA_TIMER_CANCEL);
        else if (!strcmp(name,"CreateDirectoryExA") || !strcmp(name,"CreateDirectoryExW"))
            api_stage(QA_MKDIR_EX);
    } else if (name[0]=='S' && (!strcmp(name,"SetWaitableTimer") || !strcmp(name,"SetWaitableTimerEx")))
        api_stage(QA_TIMER_SET);
}

void api_result(const char *dll, const char *name, u64 result, u32 before, u32 after) {
    u32 r = (u32)result;
    if (!name || !dll || !strcmp(dll,"crt") || !strcmp(name,"GetLastError") ||
        !strcmp(name,"SetLastError") || !strcmp(name,"WSASetLastError") ||
        !strcmp(name,"RtlSetLastWin32Error") || !strcmp(name,"RtlRestoreLastWin32Error") ||
        !strcmp(name,"RestoreLastError") || !strcmp(name,"WSAGetLastError")) return;
    if (!strncasecmp(dll,"ws2_32",6) || !strncasecmp(dll,"wsock32",7)) {
        if ((i32)r > 0 && !strcmp(name,"recv")) api_stage(QA_RECEIVED);
        else if ((i32)r > 0 && !strcmp(name,"send")) api_stage(QA_SENT);
        else if (!r && (!strcasecmp(name,"getaddrinfo") || !strcmp(name,"GetAddrInfoW") ||
                       !strcmp(name,"GetAddrInfoA"))) api_stage(QA_DNS_OK);
        u32 err=winsock_error(name,result,after);
        if (err) api_error(dll,name,err);
        return;
    }
    if (device_api(name)) {
        api_stage(QA_GFX_ATTEMPT);
        if (!r) api_stage(QA_GFX_SUCCESS);
    }
    // Count completed public calls without persisting arguments or return data.
    switch (name[0]) {
    case 'R':
        if (r && !strcmp(name,"RegisterWaitForSingleObject")) api_stage(QA_WAIT_REGISTER_OK);
        break;
    case 't':
        if (!strcmp(name,"timeGetTime") || !strcmp(name,"timeGetSystemTime")) api_stage(QA_WINMM_CLOCK);
        break;
    case 'L':
        if (result && (!strcmp(name,"LoadLibraryW") || !strcmp(name,"LoadLibraryA") ||
                       !strcmp(name,"LoadLibraryExW") || !strcmp(name,"LoadLibraryExA"))) api_stage(QA_LIBRARY_OK);
        break;
    case 'N': case 'Z':
        if (!strcmp(name,"NtQueryInformationThread") || !strcmp(name,"ZwQueryInformationThread")) {
            api_stage(QA_THREAD_QUERY);
            if ((i32)r >= 0) api_stage(QA_THREAD_QUERY_OK);
        }
        break;
    case 'G':
        if (!strcmp(name,"GetTickCount") || !strcmp(name,"GetTickCount64")) api_stage(QA_UPTIME);
        else if (!strcmp(name,"GetDiskFreeSpaceExA") || !strcmp(name,"GetDiskFreeSpaceExW") ||
                 !strcmp(name,"GetDiskFreeSpaceA") || !strcmp(name,"GetDiskFreeSpaceW")) {
            api_stage(QA_DISK_SPACE);
            if (r) api_stage(QA_DISK_SPACE_OK);
        }
        break;
    }
    // Public API activity only. ERROR_INSUFFICIENT_BUFFER on the first of a pair
    // of queries is normal. A count of calls is not a count of errors.
    if (name[0]=='C' && (!strcmp(name,"CreateActCtxW") || !strcmp(name,"CreateActCtxA"))) {
        api_stage(QA_SXS_CREATE);
        if (r!=UINT32_MAX) api_stage(QA_SXS_CREATE_OK);
    } else if ((name[0]=='Q' && (!strcmp(name,"QueryActCtxW") || !strcmp(name,"QueryActCtxSettingsW"))) ||
               (name[0]=='G' && !strcmp(name,"GetCurrentActCtx"))) {
        api_stage(QA_SXS_QUERY);
        if (r) api_stage(QA_SXS_QUERY_OK);
    } else if (name[0]=='A' && !strcmp(name,"ActivateActCtx")) {
        api_stage(QA_SXS_ACTIVATE);
        if (r) api_stage(QA_SXS_ACTIVATE_OK);
    } else if (name[0]=='F' && (!strcmp(name,"FindActCtxSectionStringW") ||
               !strcmp(name,"FindActCtxSectionStringA") || !strcmp(name,"FindActCtxSectionGuid"))) {
        api_stage(QA_SXS_LOOKUP);
        if (r) api_stage(QA_SXS_LOOKUP_OK);
    }
    // LSTATUS, NTSTATUS và HRESULT không cần đổi LastError.
    if ((!strncmp(name,"Reg",3) && strncmp(name,"Register",8) && !strncmp(dll,"advapi32",8)) ||
        (!strncmp(name,"XInput",6) && strcmp(name,"XInputEnable")) ||
        (!strncmp(name,"Msi",3) && strncmp(name,"MsiQuery",8) && strncmp(name,"MsiGetMode",10) &&
         strncmp(name,"MsiRecord",9) && strncmp(name,"MsiCreateRecord",15)) ||
        !strncmp(name,"NetUser",7) || !strncmp(name,"NetLocalGroup",13) ||
        !strncmp(name,"BCrypt",6) || !strncmp(name,"NCrypt",6) ||
        !strcmp(name,"GetThreadDescription") ||
        !strcmp(name,"SetThreadDescription") || !strcmp(name,"GetCurrentPackageFullName") ||
        !strcmp(name,"GetCurrentPackageFamilyName") || !strcmp(name,"GetCurrentApplicationUserModelId")) {
        if (r) api_error(dll,name,r);
    } else if (r != UINT32_MAX && (r >> 28 == 8 || r >> 28 == 12 || r >> 28 == 13) &&
               (result == r || result == (u64)(i64)(i32)r) &&
               (!strncmp(name,"Nt",2) || !strncmp(name,"Zw",2) || (r & 0xffff0000u) == 0x80070000u ||
                (r & 0xffff0000u) == 0x80000000u || strncmp(dll,"kernel32",8))) {
        api_error(dll,name,r);
    } else if ((!result || r == UINT32_MAX) && after &&
               (before != after || !strncmp(name,"GetProcAddress",14) ||
                !strcmp(name,"DeviceIoControl"))) api_error(dll,name,after);
    else if (r == 120 && after == 120 && before != after) api_error(dll,name,r);
}

void api_report(u32 exit_code) {
    static atomic_flag writing = ATOMIC_FLAG_INIT;
    if (!opt_on(OPT_API_ERRORS) || atomic_flag_test_and_set(&writing)) return;
    const char *path = getenv("VIGIL_LOI");
    const char *dir = getenv("VIGIL_LOI_DIR");
    char fallback[64];
    int fd;
    if (dir && *dir) {
        // One private QA run may contain a bootstrap, launcher, browser
        // helpers and a game. A shared O_EXCL file only kept the first exit.
        // Never place a sidecar into the game directory on a failed open.
        int folder = open(dir, O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        if (folder < 0) return;
        snprintf(fallback,sizeof fallback,"api-%ld-%08x.tsv",(long)getpid(),exit_code);
        fd = openat(folder, fallback, O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC, 0600);
        close(folder);
        if (fd < 0) return;
        // Only emit counts in the private per-process report. Explicit zero
        // differs from a report produced before these counters were available.
        // Derive totals from this same snapshot if another thread is still running.
        u64 snapshot[QA_STAGE_COUNT];
        for (unsigned i=0; i<QA_STAGE_COUNT; ++i)
            snapshot[i] = atomic_load_explicit(&client_stages[i],memory_order_relaxed);
        snapshot[QA_ENV_FOUND] = snapshot[QA_ENV_EMPTY] + snapshot[QA_ENV_VALUE] + snapshot[QA_ENV_RESIZE];
        snapshot[QA_ENV_QUERY] = snapshot[QA_ENV_FOUND] + snapshot[QA_ENV_MISSING] + snapshot[QA_ENV_OTHER];
        for (unsigned i=0; i<QA_STAGE_COUNT; ++i)
            if (dprintf(fd,"@stage-v7\t%u\t%llu\n",i,(unsigned long long)snapshot[i])<0)
                goto done;
    } else {
        if (!path || !*path) {
            snprintf(fallback,sizeof fallback,"loi-api-%ld.tsv",(long)getpid());
            path = fallback;
        }
        fd = open(path, O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC, 0600);
        if (fd < 0) { perror(path); return; }
    }
    for (unsigned i = 0; i < 2048; i++)
        for (Failure *p = atomic_load(&failures[i]); p; p = p->next)
            if (dprintf(fd,"%s\t%u\t%llu\n",p->symbol,p->code,(unsigned long long)atomic_load(&p->calls)) < 0)
                goto done;
done:
    close(fd);
}
