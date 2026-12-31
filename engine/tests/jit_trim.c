// Use a private directory with a small byte budget. Test real file ownership,
// cache-name filtering, zero-byte entries, links, recency and bounded eviction.
#include "../jit_cache.c"
#include <assert.h>
#include <time.h>

bool wow_on;
char vg_root[1024];
CsSample *cs_samples;
_Atomic u8 vg_opt[OPT_COUNT];
_Atomic u64 jit_reasons[JR_COUNT];

static u64 stamp(void) {
    struct timespec t;
    assert(!clock_gettime(CLOCK_MONOTONIC, &t));
    return t.tv_sec * 1000000000ull + t.tv_nsec;
}
static const char *cache_name(unsigned n) {
    static char name[17];
    snprintf(name, sizeof name, "%016x", n);
    return name;
}
static int make_entry(int parent, const char *name, unsigned age, bool empty) {
    static unsigned char data[4096] = {42};
    int fd = openat(parent, name, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    assert(fd >= 0);
    if (!empty) assert(write(fd, data, sizeof data) == sizeof data);
    struct timespec times[2] = { { 1000000000, 0 }, { 1000000000 + age, 0 } };
    assert(!futimens(fd, times));
    return fd;
}
static bool exists(int parent, const char *name) {
    struct stat st;
    if (!fstatat(parent, name, &st, AT_SYMLINK_NOFOLLOW)) return true;
    assert(errno == ENOENT);
    return false;
}
int main(void) {
    enum { N = 256 };
    const char *tmp = getenv("TMPDIR");
    if (!tmp || !*tmp) tmp = "/tmp";
    assert(snprintf(dir, sizeof dir, "%s/vg-trim-XXXXXX", tmp) < (int)sizeof dir);
    assert(mkdtemp(dir));
    int parent = open(dir, O_DIRECTORY | O_RDONLY | O_CLOEXEC);
    assert(parent >= 0);
    u64 bytes = 0;
    for (unsigned i = N; i; i--) {
        int fd = make_entry(parent, cache_name(i), i, false);
        struct stat st;
        assert(!fstat(fd, &st) && st.st_blocks > 0);
        bytes += (u64)st.st_blocks * 512;
        assert(!close(fd));
    }
    u64 under = stamp();
    trim_to(bytes);
    printf("under_us=%llu ", (unsigned long long)((stamp()-under)/1000));
    for (unsigned i = 1; i <= N; i++) assert(exists(parent, cache_name(i)));
    u64 start = stamp();
    trim_to(0);
    u64 duration = stamp() - start;
    for (unsigned i = 1; i <= N; i++) assert(exists(parent, cache_name(i)) == (i > 64));
    printf("files=%d evicted=64 trim_us=%llu ", N, (unsigned long long)(duration / 1000));
    assert(!close(make_entry(parent, cache_name(0), 0, true)));
    assert(!close(make_entry(parent, "0123456789abcdef.txt", 0, false)));
    assert(!close(make_entry(parent, "0123456789abcdeg", 0, false)));
    assert(!symlinkat("0123456789abcdef.txt", parent, cache_name(1)));
    assert(!mkdirat(parent, cache_name(2), 0700));
    int writer = openat(parent, cache_name(65), O_RDWR | O_CLOEXEC);
    assert(writer >= 0 && !flock(writer, LOCK_EX | LOCK_NB));
    bytes = 0;
    for (unsigned i = 65; i <= N; i++) {
        struct stat st;
        assert(!fstatat(parent, cache_name(i), &st, 0));
        bytes += (u64)st.st_blocks * 512;
    }
    // One byte above budget. The oldest file is locked, so evict only #66.
    trim_to(bytes - 1);
    assert(exists(parent, cache_name(65)) && !exists(parent, cache_name(66)));
    for (unsigned i = 67; i <= N; i++) assert(exists(parent, cache_name(i)));
    assert(!close(writer));
    assert(!unlinkat(parent, cache_name(0), 0));
    assert(!unlinkat(parent, cache_name(1), 0));
    assert(!unlinkat(parent, cache_name(2), AT_REMOVEDIR));
    assert(!unlinkat(parent, "0123456789abcdef.txt", 0));
    assert(!unlinkat(parent, "0123456789abcdeg", 0));
    assert(!unlinkat(parent, cache_name(65), 0));
    for (unsigned i = 67; i <= N; i++) assert(!unlinkat(parent, cache_name(i), 0));
    assert(!close(parent) && !rmdir(dir));
    puts("OK");
    return 0;
}
