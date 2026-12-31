// Native regression tests for pe_input.h. Run from a writable scratch directory.
// cc -std=c11 -O2 -pthread engine/tests/pe_input.c -o /tmp/pe-test
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <fcntl.h>

static int starts;
static int budget = 3;
static int try_start(pthread_t *t, const pthread_attr_t *a, void *(*fn)(void *), void *arg) {
    if (starts >= budget) return EAGAIN;
    int rc = pthread_create(t, a, fn, arg);
    if (!rc) starts++;
    return rc;
}
static atomic_int interrupt_next;
static size_t max_read;
static off_t error_at = -1;
static ssize_t read_fragment(int fd, void *buf, size_t n, off_t pos) {
    if (atomic_exchange(&interrupt_next, 0)) { errno = EINTR; return -1; }
    if (pos == error_at) { errno = EIO; return -1; }
    if (max_read && n > max_read) n = max_read;
    return pread(fd, buf, n, pos);
}
#define pthread_create try_start
#define pread read_fragment
#include "../pe_input.h"
#undef pread
#undef pthread_create

static int checks;
#define CHECK(e) do { \
    ++checks; if (!(e)) { fprintf(stderr, "line %d failed: %s\n", __LINE__, #e); exit(1); } \
} while (0)

static void put16(uint8_t *p, unsigned v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void make_header(uint8_t *p, bool x86) {
    memset(p, 0, 1024);
    put16(p, 0x5a4d); put16(p+60, 128);
    put16(p+128, 0x4550); put16(p+132, x86 ? 0x14c : 0x8664);
    put16(p+134, 1); put16(p+148, x86 ? 224 : 240);
    put16(p+152, x86 ? 0x10b : 0x20b);
}
static void headers(int fd, bool x86) {
    uint8_t p[1024], copy[1024];
    PeInput s;
    make_header(p, x86);
    CHECK(pe_in_begin(&s, -1, p, sizeof p, x86) == 0);
    CHECK(!s.owned && s.nt == p+128 && s.offset == 128);
    CHECK(pe_in_headers(&s, copy, 512) && !memcmp(p, copy, 512));
    CHECK(!pe_in_headers(&s, copy, 160));
    CHECK(!pe_in_copy(&s, copy, UINT64_MAX, 1));
    CHECK(!pe_in_copy(&s, copy, 1020, SIZE_MAX));
    CHECK(pe_in_copy(&s, copy, 1024, 0));
    pe_in_end(&s, true);
    CHECK(pe_in_begin(&s, -1, p, sizeof p, !x86) == (x86 ? 216 : 193));
    CHECK(pe_in_begin(&s, -1, p, 20, x86) == 193);
    CHECK(pe_in_begin(&s, -1, p, 1ULL<<32, x86) == 193);
    CHECK(pwrite(fd, p, sizeof p, 0) == sizeof p);
    atomic_store(&interrupt_next, 1);
    max_read = 11;
    CHECK(pe_in_begin(&s, fd, NULL, sizeof p, x86) == 0);
    CHECK(s.owned && s.nt == s.owned && s.header == (x86 ? 288u : 304u));
    CHECK(pe_in_headers(&s, copy, 512) && !memcmp(p, copy, 512));
    max_read = 0;
    uint8_t changed = 0x77;
    CHECK(pwrite(fd, &changed, 1, 134) == 1);
    CHECK(!pe_in_headers(&s, copy, 512));
    CHECK(pwrite(fd, p+134, 1, 134) == 1);
    CHECK(pwrite(fd, &changed, 1, 60) == 1);
    CHECK(!pe_in_headers(&s, copy, 512));
    pe_in_end(&s, false);
    CHECK(!s.owned && fcntl(fd, F_GETFD) >= 0);
    memset(p+60, 255, 4);
    CHECK(pe_in_begin(&s, -1, p, sizeof p, x86) == 193);
    make_header(p, x86); put16(p+134, 65535);
    CHECK(pe_in_begin(&s, -1, p, sizeof p, x86) == 193);
    make_header(p, x86); put16(p+148, 36);
    CHECK(pe_in_begin(&s, -1, p, sizeof p, x86) == 193);
    make_header(p, x86); put16(p+152, 0);
    CHECK(pwrite(fd, p, sizeof p, 0) == sizeof p);
    CHECK(pe_in_begin(&s, fd, NULL, sizeof p, x86) == 193 && !s.owned);
    CHECK(ftruncate(fd, 200) == 0);
    CHECK(pe_in_begin(&s, fd, NULL, sizeof p, x86) == 193 && !s.owned);
}
static void payload(int fd) {
    const size_t n = PE_CHUNK*5+317, off = 1027;
    uint8_t p[1024];
    make_header(p, false);
    CHECK(pwrite(fd, p, sizeof p, 0) == sizeof p);
    uint8_t *from = malloc(n), *to = malloc(n+2);
    CHECK(from && to);
    for (size_t i=0; i<n; ++i) from[i] = (uint8_t)((i >> 19) + i*23 + (i >> 7));
    CHECK(pwrite(fd, from, n, (off_t)off) == (ssize_t)n);
    CHECK(lseek(fd, 77, SEEK_SET) == 77);
    const unsigned lanes[] = {1, 4, 4, 4, 99, 0};
    const int workers[] = {0, 3, 1, 0, 3, 0};
    CHECK(setenv("VIGIL_PE_THREADS", "1", 1) == 0);
    for (size_t k=0; k<sizeof lanes/sizeof lanes[0]; ++k) {
        PeInput s;
        CHECK(pe_in_begin(&s, fd, NULL, off+n, false) == 0);
        memset(to, 0x5d, n+2);
        starts = 0; budget = k == 5 ? 3 : workers[k];
        s.limit = lanes[k];
        max_read = k == 2 ? 65539 : 0;
        atomic_store(&interrupt_next, 1);
        CHECK(pe_in_copy(&s, to+1, off, n));
        CHECK(!memcmp(to+1, from, n) && to[0] == 0x5d && to[n+1] == 0x5d);
        CHECK(starts == workers[k] && s.lanes == (unsigned)starts+1);
        CHECK(lseek(fd, 0, SEEK_CUR) == 77 && s.bytes == n);
        pe_in_end(&s, true);
    }
    PeInput s;
    CHECK(pe_in_begin(&s, fd, NULL, off+n, false) == 0);
    budget = 3; starts = 0; s.limit = 4;
    CHECK(pe_in_copy(&s, to, off, PE_CHUNK-1) && !starts);
    error_at = (off_t)off + PE_CHUNK;
    CHECK(!pe_in_copy(&s, to, off, n));
    error_at = -1;
    CHECK(ftruncate(fd, (off_t)(off+n-1)) == 0);
    starts = 0;
    CHECK(!pe_in_copy(&s, to, off, n));
    pe_in_end(&s, false);
    free(from); free(to);
}
int main(void) {
    char tmp[] = "pe-qa-XXXXXX";
    int fd = mkstemp(tmp);
    CHECK(fd >= 0 && unlink(tmp) == 0);
    headers(fd, true); headers(fd, false); payload(fd);
    CHECK(close(fd) == 0);
    printf("pe_input checks=%d ok\n", checks);
    return 0;
}
