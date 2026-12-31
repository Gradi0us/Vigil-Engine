// Same cache implementation as jit.c. Exercise growth, aliases and misses after
// dropping the mapping's PTEs. Only the synthetic file in our own temp dir is used.
#include "../jit_cache.c"
#include <assert.h>
#include <sys/resource.h>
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
static bool allow(u64 page) { (void)page; return true; }
static bool deny(u64 page) { (void)page; return false; }
static void discard(Store *f) {
    assert(msync(f->map, f->room, MS_SYNC) == 0);
    assert(madvise(f->map, f->room, MADV_DONTNEED) == 0);
}
static void release(Store *f) {
    assert(!munmap(f->map, FILE_MAX));
    assert(!close(f->fd));
    free(f->index);
    *f = (Store){0};
}

int main(void) {
    // Slot zero, the last legal slot, and a tag collision must never turn a
    // lookup into a false hit, even when the low bits of the hash are equal.
    assert(index_at(index_tag(0)) == 0 && index_tag(0));
    assert(index_at(((FILE_MAX - 16u) << 4) | index_tag(UINT32_MAX)) == FILE_MAX - 16u);
    {
        Head h[2] = { { .rip = 111 }, { .rip = 222 } };
        u32 index[8] = {0};
        Store s = { .map = (u8 *)h, .index = index, .mask = 7 };
        const u32 hash = 0xfeffffffu;
        index[7] = index_tag(hash);
        assert(probe_index(&s, hash, 111, 0) == &index[7]);
        assert(probe_index(&s, hash, 222, 0) == &index[0]);
        assert(probe_index(&s, hash, 111, 1) == &index[0]);
    }
    enum { N = 32768 };
    static u8 guest[N * 32], code[1024];
    const char *tmp = getenv("TMPDIR");
    if (!tmp || !*tmp) tmp = "/tmp";
    assert(snprintf(dir, sizeof dir, "%s/vg-index-XXXXXX", tmp) < (int)sizeof dir);
    assert(mkdtemp(dir));
    ready = true; nfiles = 1;
    Store *f = &files[0];
    u64 base = (u64)guest;
    f->base = base; f->size = sizeof guest;
    assert(file_open(f, 1) && f->writer);
    CacheSpan span = { base, 8, 0 };
    Cached in = { .code = code, .bytes = sizeof code, .span = &span, .nspan = 1 }, out;
    for (u32 i = 0; i < N; i++) {
        span.at = in.rip = base + 16*i;
        memcpy(code, &i, sizeof i);
        cache_add(&in);
    }
    assert(f->count == N);
    discard(f);
    struct rusage u, v;
    assert(!getrusage(RUSAGE_SELF, &u));
    u64 t = stamp();
    for (u32 i = 0; i < N; i++)
        assert(!cache_find(base + 16*(N+i), 0, allow, &out));
    u64 miss = stamp() - t;
    assert(!getrusage(RUSAGE_SELF, &v));
    printf("miss_us=%llu faults=%ld ", (unsigned long long)(miss/1000),
           (v.ru_minflt+v.ru_majflt) - (u.ru_minflt+u.ru_majflt));
    discard(f);
    assert(f->mask + 1 == 2*N);
    t = stamp();
    span.at = in.rip = base;
    code[0] = 39;
    cache_add(&in); // at exactly 50%, replacing an old key must not double RAM
    printf("replace_us=%llu replace_bytes=%zu ", (unsigned long long)((stamp()-t)/1000),
           (size_t)(f->mask+1)*sizeof(*f->index));
    assert(f->count == N && f->mask + 1 == 2*N);
    assert(cache_find(base, 0, allow, &out) && out.code[0] == 39);
    discard(f);
    t = stamp();
    span.at = in.rip = base + N*16;
    cache_add(&in); // crosses 50% load
    printf("grow_us=%llu ", (unsigned long long)((stamp()-t)/1000));
    assert(f->count == N+1);
    span.at = in.rip = base;
    code[0] = 42; cache_add(&in);
    in.tso = 1; code[0] = 93; cache_add(&in);
    assert(f->count == N+2);
    cache_odd(base+1); cache_odd(base+1);
    assert(f->count == N+3);
    release(f);
    f->base = base; f->size = sizeof guest;
    t = stamp();
    assert(file_open(f, 1) && f->count == N+3);
    printf("reopen_us=%llu index_bytes=%zu ", (unsigned long long)((stamp()-t)/1000),
           (size_t)(f->mask+1)*sizeof(*f->index));
    assert(cache_find(base, 0, allow, &out) && out.code[0] == 42);
    assert(cache_find(base, 1, allow, &out) && out.code[0] == 93);
    assert(!cache_find(base, 0, deny, &out));
    guest[0] ^= 1;
    assert(!cache_find(base, 0, allow, &out));
    guest[0] ^= 1;
    t = stamp();
    for (u32 i = 1; i < N; i++) {
        u32 x = (i*257) % N;
        assert(cache_find(base + 16*x, 0, allow, &out));
        assert(!memcmp(out.code, &x, sizeof x));
    }
    printf("hits_us=%llu ", (unsigned long long)((stamp()-t)/1000));
    assert(cache_find(base, 0, allow, &out));
    f->map[out.offset] ^= 1;
    assert(!cache_find(base, 0, allow, &out));
    release(f);
    char path[sizeof dir + 32];
    snprintf(path, sizeof path, "%s/%016llx", dir, 1ull);
    assert(!unlink(path) && !rmdir(dir));
    puts("OK");
    return 0;
}
