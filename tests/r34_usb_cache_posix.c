/* Exercise live descriptors on Linux/Android, without a server or game.
 * cc -Iengine -std=gnu11 -Wall -Wextra -Werror -O2 -pthread tests/r34_usb_cache_posix.c -o /tmp/r34posix
 * Run from a writable scratch directory with >= 4 GiB free. */
#define _GNU_SOURCE 1
#ifdef NDEBUG
#undef NDEBUG
#endif
#include <assert.h>
#include "vg_usb_reader.h"
#include <stdio.h>

static int fail_fetch;
static ssize_t fixture_read(int id, void *out, size_t len, uint64_t offset) {
    if (fail_fetch) return vgu_fail(ECONNRESET);
    for (size_t i = 0; i < len; ++i)
        ((uint8_t *)out)[i] = (uint8_t)(id + 1 + offset + i);
    return (ssize_t)len;
}

#define vgu_pread fixture_read
#define __real_read read
#define __real_pread pread
#define __real_preadv preadv
#define __real_mmap mmap
#define __real_sendfile sendfile
#define __real_fopen fopen
#include "../android/qa_usb.c"

enum { FILES = CACHE_FILES + 2, LENGTH = 160 };
static vgu_row rows[FILES];
static Entry table[FILES];

static void make_placeholders(void) {
    strcpy(root, "./r34-posix-XXXXXX");
    assert(mkdtemp(root));
    int dir = open(root, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    assert(dir >= 0);
    static char names[FILES][16];
    vgu_volume.rows = rows;
    vgu_volume.count = FILES;
    for (int i = 0; i < FILES; ++i) {
        snprintf(names[i], sizeof names[i], "row-%03d.bin", i);
        rows[i] = (vgu_row){names[i], LENGTH};
        assert(!placeholder(&table[i], dir, i));
    }
    close(dir);
    qsort(table, FILES, sizeof table[0], compare_key);
    count = FILES;
    entries = table;
}

int main(void) {
    make_placeholders();
    char path[200];
    snprintf(path, sizeof path, "%s/%s", root, rows[0].name);
    int source = open(path, O_RDONLY | O_CLOEXEC);
    assert(source >= 0 && qa_usb_known(source));
    Entry *first = lookup(source);
    int retained = materialize(first, 0, LENGTH, 0);
    assert(retained >= 0 && (fcntl(retained, F_GETFD) & FD_CLOEXEC));
    FILE *stream = __wrap_fopen(path, "rb");
    assert(stream);
    uint8_t *view = __wrap_mmap(NULL, LENGTH, PROT_READ, MAP_SHARED, source, 0);
    assert(view != MAP_FAILED && view[0] == 1);
    assert(__wrap_mmap(NULL, LENGTH, PROT_READ | PROT_WRITE, MAP_SHARED, source, 0)
           == MAP_FAILED && errno == EACCES);
    assert(mprotect(view, LENGTH, PROT_READ | PROT_WRITE) < 0 && errno == EACCES);
    uint8_t value = 0;
    for (int i = 1; i < FILES; ++i) {
        snprintf(path, sizeof path, "%s/%s", root, rows[i].name);
        int fd = open(path, O_RDONLY | O_CLOEXEC);
        assert(fd >= 0 && qa_usb_known(fd));
        assert(qa_usb_read(fd, &value, 1, -1) == 1 && value == i + 1);
        assert(lseek(fd, 0, SEEK_CUR) == 1 && !close(fd));
    }
    assert(cache.opened == CACHE_FILES && cache.evictions == FILES - CACHE_FILES);
    assert(first->file.fd < 0);
    for (int i = 0; i < LENGTH; ++i) {
        assert(view[i] == i + 1);
        assert(fgetc(stream) == i + 1);
        assert(pread(retained, &value, 1, i) == 1 && value == i + 1);
    }
    assert(!fclose(stream) && !close(retained) && !munmap(view, LENGTH));
    fail_fetch = 1;
    value = 0xee;
    assert(qa_usb_read(source, &value, 1, 0) == -1 && errno == EIO);
    assert(value == 0xee && cache.failures == 1 && cache.cause == ECONNRESET);
    fail_fetch = 0;
    uint8_t next = 0;
    struct iovec pieces[] = {{&value, 1}, {&next, 1}};
    assert(__wrap_preadv(source, pieces, 2, 3) == 2 && value == 4 && next == 5);
    assert(qa_usb_read(source, &value, 1, LENGTH) == 0);
    assert(qa_usb_read(source, &value, 1, 0) == 1 && value == 1);
    assert(cache.fetched == (FILES + 1) * LENGTH);
    assert(!close(source));
    while (cache.oldest) usb_drop(&cache, cache.oldest);
    assert(!cache.opened && !cache.used);
    for (int i = 0; i < FILES; ++i) {
        snprintf(path, sizeof path, "%s/%s", root, rows[i].name);
        assert(!unlink(path));
    }
    assert(!rmdir(root));
    puts("R34 POSIX OK rows=130 mapping=preserved stream=preserved read=preserved disconnect=EIO retry=OK");
    return 0;
}
