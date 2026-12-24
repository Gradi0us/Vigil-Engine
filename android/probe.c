// Dò những điều engine dựa vào trên máy này. Chạy: adb shell /data/local/tmp/vigil/vigil-probe
// Chỉ đọc và thử trong bộ nhớ của chính nó. In mỗi dòng "tên: kết quả".
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <sched.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/auxv.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#endif

static sigjmp_buf back;
static void caught(int s) { siglongjmp(back, s); }
static const char *run_code(void *at) { // hàm "return 42"
#ifdef __aarch64__
    int s = sigsetjmp(back, 1);
    if (s) return s == SIGSEGV ? "SIGSEGV" : s == SIGILL ? "SIGILL" : "tín hiệu khác";
    return ((int (*)(void))at)() == 42 ? "chạy được" : "chạy sai";
#else
    (void)at; return "bỏ qua (không phải ARM64)";
#endif
}
static void put_code(void *w) { static const uint32_t code[2] = { 0x52800540, 0xd65f03c0 }; memcpy(w, code, 8); __builtin___clear_cache((char *)w, (char *)w + 8); }
static void call_test(const char *name, long nr, long a, long b, long c) { // bị bộ lọc của Android chặn thì thường là SIGSYS chứ không phải ENOSYS
    if (sigsetjmp(back, 1)) { printf("%s: bị chặn (SIGSYS)\n", name); return; }
    errno = 0;
    const long r = syscall(nr, a, b, c);
    printf("%s: %s\n", name, r >= 0 ? "có" : strerror(errno));
}
static void spot(uint64_t at, size_t n, const char *name) {
    void *p = mmap((void *)at, n, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    printf("địa chỉ %#llx (%s): %s\n", (unsigned long long)at, name, p == (void *)at ? "trống" : "đã có chủ");
    if (p != MAP_FAILED) munmap(p, n);
}
int main(void) {
    const int sig[] = { SIGSEGV, SIGILL, SIGBUS, SIGSYS };
    for (int i = 0; i < 4; i++) signal(sig[i], caught);
    struct utsname u; uname(&u);
    const long page = sysconf(_SC_PAGESIZE), cpus = sysconf(_SC_NPROCESSORS_CONF);
    printf("nhân máy: %s %s\ntrang nhớ: %ld\nsố nhân: %ld\nHWCAP: %#lx %#lx\n", u.release, u.machine, page, cpus, getauxval(AT_HWCAP), getauxval(AT_HWCAP2));
#ifdef __ANDROID__
    char v[PROP_VALUE_MAX] = "";
    __system_property_get("ro.build.version.sdk", v); printf("API: %s\n", v);
    __system_property_get("ro.soc.model", v); printf("chip: %s\n", v);
#endif
    // mã tự sinh: một vùng vừa ghi vừa chạy, rồi hai lối vào cùng một memfd
    void *p = mmap(NULL, (size_t)page, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) printf("vùng ghi+chạy: %s\n", strerror(errno)); else { put_code(p); printf("vùng ghi+chạy: %s\n", run_code(p)); }
    int fd = -1;
    if (!sigsetjmp(back, 1)) fd = (int)syscall(SYS_memfd_create, "vigil", 1);
    if (fd < 0 || ftruncate(fd, page)) printf("memfd: không có\n");
    else {
        void *w = mmap(NULL, (size_t)page, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0), *x = mmap(NULL, (size_t)page, PROT_READ | PROT_EXEC, MAP_SHARED, fd, 0);
        if (w == MAP_FAILED || x == MAP_FAILED) printf("memfd hai lối: %s\n", strerror(errno)); else { put_code(w); __builtin___clear_cache((char *)x, (char *)x + 8); printf("memfd hai lối: %s\n", run_code(x)); }
    }
    call_test("membarrier", SYS_membarrier, 0, 0, 0);
    static uint64_t word; call_test("futex", SYS_futex, (long)&word, 129, 1); call_test("getrandom", SYS_getrandom, (long)&word, 4, 0); call_test("sched_getaffinity", SYS_sched_getaffinity, 0, 8, (long)&word);
    spot(0x7ffe0000, (size_t)page, "trang giờ của Windows"); spot(0x140000000, 0x1000000, "EXE 64 bit"); spot(0x180000000, 0x1000000, "DLL 64 bit"); spot(0x10000, 0x10000, "64 KB đầu");
    char *m = strdup("thử thẻ con trỏ"); printf("byte cao của malloc: %#x\n", (unsigned)((uintptr_t)m >> 56));
#ifdef __aarch64__
    // máy có nhân to nhân nhỏ: thử lệnh LSE và CRC trên từng nhân
    for (volatile int c = 0; c < cpus; c++) {
        cpu_set_t one; CPU_ZERO(&one); CPU_SET(c, &one);
        if (sched_setaffinity(0, sizeof one, &one)) { printf("nhân %d: không ghim được (%s)\n", c, strerror(errno)); continue; }
        volatile int lse = 0, crc = 0; static uint64_t cell; uint64_t add = 1, old; static uint32_t k; cell = 1; k = 0;
        if (!sigsetjmp(back, 1)) { __asm__ volatile(".arch_extension lse\n ldaddal %1, %0, [%2]" : "=&r"(old) : "r"(add), "r"(&cell) : "memory"); lse = cell == 2; }
        if (!sigsetjmp(back, 1)) { __asm__ volatile(".arch_extension crc\n crc32cw %w0, %w0, %w1" : "+r"(k) : "r"(1)); crc = k != 0; }
        uint64_t hz; __asm__("mrs %0, cntfrq_el0" : "=r"(hz));
        printf("nhân %d: LSE %s, CRC %s, đồng hồ %llu Hz\n", c, lse ? "có" : "không", crc ? "có" : "không", (unsigned long long)hz);
    }
#endif
    return 0;
}
