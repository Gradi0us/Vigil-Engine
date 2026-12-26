// Sổ TSV: loại, tên, nơi gọi, chương trình, số lần.
#include "nt_thieu.h"
#include <errno.h>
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

#define CONSTANTS(X) X(CoInitializeSecurity) X(CoFreeUnusedLibraries) X(CoFreeUnusedLibrariesEx) \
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
