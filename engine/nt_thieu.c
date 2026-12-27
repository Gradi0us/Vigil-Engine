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

void api_result(const char *dll, const char *name, u64 result, u32 before, u32 after) {
    u32 r = (u32)result;
    if (!name || !dll || !strcmp(dll,"crt") || !strcmp(name,"GetLastError") ||
        !strcmp(name,"SetLastError") || !strcmp(name,"WSASetLastError") ||
        !strcmp(name,"RtlSetLastWin32Error") || !strcmp(name,"RtlRestoreLastWin32Error") ||
        !strcmp(name,"RestoreLastError") || !strcmp(name,"WSAGetLastError")) return;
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
                !strcmp(name,"DeviceIoControl") || !strncmp(name,"WSA",3) ||
                !strncmp(dll,"ws2_32",6))) api_error(dll,name,after);
    else if (r == 120 && after == 120 && before != after) api_error(dll,name,r);
}

void api_report(void) {
    static atomic_flag writing = ATOMIC_FLAG_INIT;
    if (!opt_on(OPT_API_ERRORS) || atomic_flag_test_and_set(&writing)) return;
    const char *path = getenv("VIGIL_LOI");
    char fallback[64];
    if (!path || !*path) {
        snprintf(fallback,sizeof fallback,"loi-api-%ld.tsv",(long)getpid());
        path = fallback;
    }
    int fd = open(path, O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC, 0600);
    if (fd < 0) { perror(path); return; }
    for (unsigned i = 0; i < 2048; i++)
        for (Failure *p = atomic_load(&failures[i]); p; p = p->next)
            if (dprintf(fd,"%s\t%u\t%llu\n",p->symbol,p->code,(unsigned long long)atomic_load(&p->calls)) < 0)
                goto done;
done:
    close(fd);
}
