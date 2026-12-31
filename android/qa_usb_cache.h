/* Private debug-only USB cache. The caller serializes this table, then takes
 * its own descriptor before unlocking. Never truncate or punch holes in an
 * evicted file: a live mapping, stream or in-flight pread may still own it.
 * The four backing helpers below are supplied by qa_usb.c or the host test. */
#ifndef VIGIL_QA_USB_CACHE_H
#define VIGIL_QA_USB_CACHE_H

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>

typedef struct UsbFile {
    struct UsbFile *older, *newer;
    unsigned char *present;
    uint64_t bytes;
    int id, fd;
} UsbFile;

typedef struct {
    UsbFile *oldest, *newest;
    unsigned opened;
    uint64_t used, reads, logical_bytes, hits, misses, fetched, evictions, failures;
    const char *stage;
    int cause;
} UsbCache;

static int usb_backing_open(uint64_t size);
static void usb_backing_close(int fd);
static int usb_backing_space(int fd, size_t bytes);
static int usb_backing_fill(UsbCache *cache, UsbFile *file, unsigned char *buffer,
                            size_t bytes, uint64_t offset);

static int usb_present(const UsbFile *f, uint64_t i) {
    return !!(f->present[i >> 3] & (1u << (i & 7)));
}

static void usb_detach(UsbCache *c, UsbFile *f) {
    if (f->newer) f->newer->older = f->older;
    else c->newest = f->older;
    if (f->older) f->older->newer = f->newer;
    else c->oldest = f->newer;
    f->older = f->newer = NULL;
}

static void usb_drop(UsbCache *c, UsbFile *f) {
    usb_detach(c, f);
    usb_backing_close(f->fd);
    free(f->present);
    f->present = NULL;
    f->fd = -1;
    c->used -= f->bytes;
    f->bytes = 0;
    --c->opened;
    ++c->evictions;
}

static void usb_touch(UsbCache *c, UsbFile *f) {
    if (c->newest == f) return;
    if (f->newer) usb_detach(c, f);
    f->older = c->newest;
    if (c->newest) c->newest->newer = f;
    else c->oldest = f;
    c->newest = f;
}

/* Return a borrowed fd valid only while the caller holds the cache lock.
 * The index enforces 0 < size <= 1 TiB. A request must fit in one generation.
 * A stream through a file larger than the budget can rotate generations. */
static int usb_fill(UsbCache *c, UsbFile *f, uint64_t size, uint64_t offset, size_t len) {
    uint64_t start = offset < size && len ? offset : 0;
    uint64_t end = offset >= size || !len ? 0 : len >= size - offset ? size : offset + len;
    uint64_t first = start / VGU_CHUNK;
    uint64_t last = (end + VGU_CHUNK - 1) / VGU_CHUNK;
    uint64_t limit = last * VGU_CHUNK < size ? last * VGU_CHUNK : size;
    uint64_t span = limit - first * VGU_CHUNK;
    c->stage = "range";
    c->cause = 0;
    ++c->reads;
    c->logical_bytes += end - start;
    if (span > CACHE_LIMIT) {
        errno = ENOSPC;
        return -1;
    }

    /* Only walk the bitmap twice when the incoming range could overflow
     * this file's own budget. Re-reading an existing range never evicts it. */
    if (f->fd >= 0 && f->bytes > CACHE_LIMIT - span) {
        uint64_t need = 0;
        for (uint64_t i = first; i < last; ++i) {
            if (usb_present(f, i)) continue;
            uint64_t remain = size - i * VGU_CHUNK;
            need += remain < VGU_CHUNK ? remain : VGU_CHUNK;
        }
        if (f->bytes > CACHE_LIMIT - need) usb_drop(c, f);
    }
    if (f->fd < 0) {
        c->stage = "open";
        if (c->opened >= CACHE_FILES) usb_drop(c, c->oldest);
        f->fd = usb_backing_open(size);
        if (f->fd < 0) return -1;
        size_t chunks = (size_t)((size + VGU_CHUNK - 1) / VGU_CHUNK);
        f->present = calloc((chunks + 7) / 8, 1);
        if (!f->present) {
            usb_backing_close(f->fd);
            f->fd = -1;
            errno = ENOMEM;
            return -1;
        }
        ++c->opened;
    }
    usb_touch(c, f);

    unsigned char *buffer = NULL;
    for (uint64_t i = first; i < last; ++i) {
        if (usb_present(f, i)) {
            ++c->hits;
            continue;
        }
        ++c->misses;
        uint64_t at = i * VGU_CHUNK;
        size_t bytes = size - at < VGU_CHUNK ? (size_t)(size - at) : VGU_CHUNK;
        c->stage = "space";
        /* f is newest, and its own incoming blocks already fit. */
        while (c->used > CACHE_LIMIT - bytes) usb_drop(c, c->oldest);
        while (usb_backing_space(f->fd, bytes) < 0) {
            if (errno != ENOSPC || c->oldest == f) goto fail;
            usb_drop(c, c->oldest);
        }
        c->stage = "alloc";
        if (!buffer && !(buffer = malloc(VGU_CHUNK))) goto fail;
        if (usb_backing_fill(c, f, buffer, bytes, at)) goto fail;
        c->used += bytes;
        f->bytes += bytes;
        f->present[i >> 3] |= (unsigned char)(1u << (i & 7));
    }
    free(buffer);
    return f->fd;
fail: {
        int error = errno;
        free(buffer);
        errno = error;
        return -1;
    }
}
#endif
