// Shared PE32/PE32+ input. A disk image is not a second, file-backed copy
// of the whole program. Keep the section table stable and read directly into
// the private destination. An OTG disconnect or short file is a read error.
#ifndef VIGIL_PE_INPUT_H
#define VIGIL_PE_INPUT_H
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { PE_CHUNK = 4 * 1024 * 1024, PE_MAX_LANES = 4 };
typedef struct {
    const uint8_t *memory, *nt;
    uint8_t *owned;
    uint64_t length, bytes;
    uint32_t offset, header;
    int fd;
    unsigned lanes, limit;
    uint64_t began;
} PeInput;

static uint16_t pe_in16(const uint8_t *p) {
    return (uint16_t)p[0] | (uint16_t)p[1] << 8;
}
static uint32_t pe_in32(const uint8_t *p) {
    return (uint32_t)pe_in16(p) | (uint32_t)pe_in16(p + 2) << 16;
}
static uint64_t pe_in_time(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts)) return 0;
    return (uint64_t)ts.tv_sec * 1000000 + (unsigned long)ts.tv_nsec / 1000;
}
static bool pe_in_read(int fd, uint64_t pos, uint8_t *dst, size_t n) {
    while (n) {
        ssize_t r = pread(fd, dst, n > PE_CHUNK ? PE_CHUNK : n, (off_t)pos);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) return false;
        pos += (size_t)r; dst += r; n -= (size_t)r;
    }
    return true;
}
typedef struct {
    int fd;
    uint64_t pos;
    uint8_t *dst;
    size_t n;
    _Atomic size_t next;
    _Atomic bool error;
} PeRead;

// Each worker owns distinct chunks. It never calls a loader or guest routine.
// A single forward-moving cursor avoids scattering reads across a slow disk.
static void *pe_in_worker(void *p) {
    PeRead *job = p;
    while (!atomic_load_explicit(&job->error, memory_order_relaxed)) {
        size_t i = atomic_fetch_add_explicit(&job->next, PE_CHUNK, memory_order_relaxed);
        if (i >= job->n) break;
        size_t n = job->n - i;
        if (!pe_in_read(job->fd, job->pos+i, job->dst+i, n < PE_CHUNK ? n : PE_CHUNK)) {
            atomic_store_explicit(&job->error, true, memory_order_relaxed);
            break;
        }
    }
    return NULL;
}
static bool pe_in_copy(PeInput *s, uint8_t *dst, uint64_t pos, size_t n) {
    if (pos > s->length || n > s->length - pos) return false;
    if (!n) return true;
    s->bytes += n;
    if (s->memory) { memcpy(dst, s->memory + pos, n); return true; }
    if (n < 4 * PE_CHUNK || s->limit == 1) return pe_in_read(s->fd, pos, dst, n);
    if (!s->limit) {
        long cpus = sysconf(_SC_NPROCESSORS_ONLN);
        s->limit = cpus >= 8 ? PE_MAX_LANES : cpus >= 4 ? (unsigned)cpus / 2 : 1;
        const char *limit = getenv("VIGIL_PE_THREADS");
        if (limit && limit[0] >= '1' && limit[0] <= '4' && !limit[1] &&
            (unsigned)(limit[0] - '0') < s->limit) s->limit = (unsigned)(limit[0] - '0');
    }
    if (s->limit <= 1) return pe_in_read(s->fd, pos, dst, n);
    PeRead job = { .fd=s->fd, .pos=pos, .dst=dst, .n=n, .next=0, .error=false };
    pthread_t threads[PE_MAX_LANES - 1];
    unsigned started = 0;
    while (started + 1 < s->limit && started + 1 < PE_MAX_LANES &&
           pthread_create(&threads[started], NULL, pe_in_worker, &job) == 0) started++;
    if (s->lanes < started+1) s->lanes = started+1;
    pe_in_worker(&job);
    for (unsigned k = 0; k < started; k++) pthread_join(threads[k], NULL);
    return !atomic_load_explicit(&job.error, memory_order_relaxed);
}

// On success release with pe_in_end(). The caller owns fd and memory even
// on failure. No allocation based on e_lfanew or the length of an overlay.
static unsigned pe_in_begin(PeInput *s, int fd, const uint8_t *memory, uint64_t n, unsigned kind) { // kind: 1 là PE32, 2 là mở kiểu dữ liệu, máy nào cũng nhận
    bool x86 = kind & 1;
    *s = (PeInput){ .fd=fd, .memory=memory, .length=n, .lanes=1 };
    if (!memory && n >= 4 * PE_CHUNK) {
        const char *trace = getenv("VIGIL_HISTORY");
        if (trace && !strcmp(trace,"1")) s->began=pe_in_time();
    }
    if (n < (x86 ? 0x200u : 0x40u) || n >= (1ULL << 32)) return 193;
    uint8_t dos[64], fixed[24];
    if (memory) memcpy(dos, memory, sizeof dos);
    else if (!pe_in_read(fd, 0, dos, sizeof dos)) return 193;
    uint32_t off = pe_in32(dos+60);
    if (pe_in16(dos) != 0x5a4d || off < 4 || off > n || sizeof fixed > n-off) return 193;
    if (memory) memcpy(fixed, memory+off, sizeof fixed);
    else if (!pe_in_read(fd, off, fixed, sizeof fixed)) return 193;
    if (pe_in32(fixed) != 0x4550) return 193;
    if (!(kind & 2) && pe_in16(fixed+4) != (x86 ? 0x14c : 0x8664)) return x86 ? 193 : 216;
    unsigned sections = pe_in16(fixed+6), opt = pe_in16(fixed+20);
    if ((!x86 && (!sections || sections>96)) || opt < (x86 ? 224u : 112u)) return 193;
    unsigned span = 24 + opt + 40 * sections, min = x86 ? 0x100u : 0x108u;
    if (span < min) span = min;
    if (span > n - off) return 193;
    if (memory) s->nt = memory + off;
    else {
        // Native bookkeeping only. Do not consume the guest's low address
        // space or route this allocation through the WOW heap macros.
        uint8_t *p = (malloc)(span);
        if (!p) return 8;
        memcpy(p, fixed, sizeof fixed);
        if (!pe_in_read(fd, (uint64_t)off + sizeof fixed, p+sizeof fixed, span-sizeof fixed)) {
            (free)(p); return 193;
        }
        s->nt = s->owned = p;
    }
    if (pe_in16(s->nt+24) != (x86 ? 0x10b : 0x20b)) {
        (free)(s->owned); s->owned = NULL; return 193;
    }
    s->offset = off;
    s->header = span;
    return 0;
}
static bool pe_in_headers(PeInput *s, uint8_t *dst, size_t n) {
    if (n < (uint64_t)s->offset + s->header || !pe_in_copy(s,dst,0,n)) return false;
    // Do not let a header replaced between the two reads change the validated
    // sizes or section count used by later protection and relocation passes.
    return pe_in16(dst) == 0x5a4d && pe_in32(dst+60) == s->offset &&
           !memcmp(dst+s->offset, s->nt, s->header);
}
static void pe_in_end(PeInput *s, bool success) {
    if (s->began) {
        uint64_t now = pe_in_time();
        fprintf(stderr, "[VPE] bytes=%llu lanes=%u elapsed_us=%llu ok=%u\n",
            (unsigned long long)s->bytes, s->lanes,
            (unsigned long long)(now > s->began ? now - s->began : 0), success ? 1u : 0u);
    }
    (free)(s->owned);
    s->owned = NULL;
}
#endif
