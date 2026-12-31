/* Offline test of the exact debug cache policy. No game, device or socket.
 * cc -std=c11 -Wall -Wextra -Werror tests/r34_usb_cache.c -o /tmp/r34cache
 * cl /std:c11 /W4 /WX tests\r34_usb_cache.c /Fe:r34cache.exe */
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define VGU_CHUNK 16u
#define CACHE_LIMIT 48u
#define CACHE_FILES 2u
#include "../android/qa_usb_cache.h"

static unsigned char data[32][512];
static int live[32], created, fetch_error, low_space;
static int usb_backing_open(uint64_t size) {
    assert(size <= sizeof data[0]);
    if (created == 32) created = 0;
    while (live[created]) created = (created + 1) % 32;
    memset(data[created], 0xa5, sizeof data[created]);
    live[created] = 1;
    return created++;
}
static void usb_backing_close(int fd) {
    assert(live[fd]);
    live[fd] = 0;
}
static int usb_backing_space(int fd, size_t bytes) {
    assert(live[fd] && bytes && bytes <= VGU_CHUNK);
    if (!low_space) return 0;
    --low_space;
    errno = ENOSPC;
    return -1;
}
static int usb_backing_fill(UsbCache *c, UsbFile *f, unsigned char *buf,
                            size_t bytes, uint64_t off) {
    assert(live[f->fd]);
    assert(c->used + bytes <= CACHE_LIMIT && c->opened <= CACHE_FILES);
    if (fetch_error) { errno = EIO; return -1; }
    for (size_t i = 0; i < bytes; ++i) buf[i] = (unsigned char)(off + i + 19 * f->id);
    memcpy(data[f->fd] + off, buf, bytes);
    c->fetched += bytes;
    return 0;
}
static void invariant(UsbCache *c) {
    unsigned opened = 0;
    uint64_t used = 0;
    UsbFile *prev = NULL;
    for (UsbFile *f = c->oldest; f; f = f->newer) {
        assert(f->older == prev && live[f->fd]);
        ++opened;
        used += f->bytes;
        prev = f;
        assert(opened <= CACHE_FILES && used <= CACHE_LIMIT);
    }
    assert(prev == c->newest && opened == c->opened && used == c->used);
}
static int read_region(UsbCache *c, UsbFile *f, uint64_t size, uint64_t off, size_t len) {
    int fd = usb_fill(c, f, size, off, len);
    invariant(c);
    if (fd >= 0) {
        assert(live[fd] && fd == f->fd);
        for (size_t i = 0; off < size && i < len && i < size - off; ++i)
            assert(data[fd][off+i] == (unsigned char)(off+i+19*f->id));
    }
    return fd;
}
int main(void) {
    UsbCache c = {0};
    UsbFile a = {.id = 1, .fd = -1}, b = {.id = 2, .fd = -1}, d = {.id = 3, .fd = -1};
    int first = read_region(&c, &a, 81, 15, 2);
    assert(first >= 0 && c.misses == 2 && c.used == 32);
    assert(read_region(&c, &a, 81, 0, 32) == first && c.hits == 2);
    assert(read_region(&c, &b, 11, 10, SIZE_MAX) >= 0 && c.used == 43);
    assert(read_region(&c, &a, 81, 1, 1) == first);
    assert(read_region(&c, &d, 5, 0, 5) >= 0 && b.fd == -1 && c.evictions == 1);
    assert(read_region(&c, &a, 81, 32, 16) == first && d.fd == -1 && c.used == 48);
    assert(read_region(&c, &a, 81, 0, 48) == first && c.evictions == 2);
    assert(read_region(&c, &a, 81, 1, 48) < 0 && errno == ENOSPC && a.fd == first);
    assert(read_region(&c, &a, 81, 48, SIZE_MAX) != first && a.fd >= 0 && c.used == 33);
    assert(c.evictions == 3 && !live[first] && data[first][16] == 35);
    int newfd = a.fd;
    assert(read_region(&c, &a, 81, UINT64_MAX, 1) == newfd && c.used == 33);
    assert(read_region(&c, &a, 81, 0, 0) == newfd && c.used == 33);
    fetch_error = 1;
    assert(read_region(&c, &b, 11, 0, 5) < 0 && errno == EIO);
    assert(!usb_present(&b, 0) && c.used == 33);
    fetch_error = 0;
    assert(read_region(&c, &b, 11, 0, 5) >= 0 && c.used == 44);
    low_space = 1;
    assert(read_region(&c, &d, 3, 0, 3) >= 0 && c.used == 3);
    assert(a.fd == -1 && b.fd == -1 && c.evictions == 5);
    low_space = 1;
    assert(read_region(&c, &a, 81, 0, 16) >= 0 && c.used == 16);
    low_space = 1;
    assert(read_region(&c, &a, 81, 16, 16) < 0 && errno == ENOSPC);
    assert(c.used == 16 && usb_present(&a, 0) && !usb_present(&a, 1));
    printf("R34 cache OK reads=%llu hits=%llu misses=%llu fetched=%llu evictions=%llu\n",
           (unsigned long long)c.reads, (unsigned long long)c.hits,
           (unsigned long long)c.misses, (unsigned long long)c.fetched,
           (unsigned long long)c.evictions);
    fflush(stdout);
    assert(c.reads == 16 && c.hits == 6 && c.misses == 13 && c.fetched == 127);
    usb_drop(&c, &a);
    invariant(&c);
    UsbFile *files[] = {&a, &b, &d};
    /* Exercise cursor movement, partial last blocks, cache turnover and
     * generation rotation. A request up to 32 bytes touches <= 3 blocks. */
    uint32_t seed = 3199u;
    for (unsigned i = 0; i < 10000; ++i) {
        seed = seed * 1664525u + 1013904223u;
        UsbFile *f = files[seed % 3];
        uint64_t size = 512u - 5u * (unsigned)f->id;
        uint64_t off = ((uint64_t)seed >> 8) % (size + 2);
        size_t len = (seed >> 20) % 33u;
        assert(read_region(&c, f, size, off, len) >= 0);
    }
    while (c.oldest) usb_drop(&c, c.oldest);
    invariant(&c);
    puts("R34 cache randomized=10000 OK");
    return 0;
}
