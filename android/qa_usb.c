// R34. Host data never leaves loopback except through the operator's adb reverse.
// Only a debug build can mount a qa-usb-* tree in the Engine app's private cache.
// Directory enumeration and stat see read-only placeholders. Fetch into unlinked
// per-process files and never serve holes from a failed or partial transfer.
#define _GNU_SOURCE 1
#include "vg_usb_reader.h"
#include <stdio.h>
#include <inttypes.h>
#include <sys/mman.h>
#include <sys/sendfile.h>
#include <sys/statvfs.h>
#include <sys/uio.h>

#define PARENT "/data/user/0/com.vigil.engine/cache/qa-usb-"
#define CACHE_LIMIT (1536LL << 20)
#define FREE_FLOOR (4LL << 30)
#define CACHE_FILES 128u
#include "qa_usb_cache.h"
typedef struct {
    dev_t dev;
    ino_t ino;
    UsbFile file;
} Entry;
static Entry *entries;
static int count;
static UsbCache cache;
static char root[160];
static pthread_mutex_t filling = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t position = PTHREAD_MUTEX_INITIALIZER;

static int compare_key(const void *a, const void *b) {
    const Entry *x = a, *y = b;
    if (x->dev != y->dev) return x->dev < y->dev ? -1 : 1;
    return (x->ino > y->ino) - (x->ino < y->ino);
}
static Entry *lookup(int fd) {
    if (!count || fd < 0) return NULL;
    int saved = errno;
    struct stat st;
    int rc = fstat(fd, &st);
    errno = saved;
    if (rc || !S_ISREG(st.st_mode)) return NULL;
    Entry key = { .dev = st.st_dev, .ino = st.st_ino };
    return bsearch(&key, entries, (size_t)count, sizeof key, compare_key);
}
static int placeholder(Entry *e, int dir, int id) {
    char path[4096];
    const char *name = vgu_name(id);
    uint64_t size = vgu_size(id);
    if (!name || !size || size > (1ULL << 40) || strlen(name) >= sizeof path)
        return vgu_fail(EINVAL);
    strcpy(path, name);
    int parent = dup(dir);
    if (parent < 0) return -1;
    char *p = path, *slash;
    while ((slash = strchr(p, '/'))) {
        *slash = 0;
        int next = openat(parent, p, O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_RDONLY);
        close(parent);
        if (next < 0) return -1;
        parent = next;
        p = slash + 1;
    }
    int fd = openat(parent, p, O_CREAT | O_EXCL | O_CLOEXEC | O_RDWR | O_NOFOLLOW, 0400);
    if (fd >= 0) {
        if (ftruncate(fd, (off_t)size)) {
            close(fd);
            unlinkat(parent, p, 0);
            close(parent);
            return -1;
        }
    } else if (errno == EEXIST)
        fd = openat(parent, p, O_CLOEXEC | O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    close(parent);
    if (fd < 0) return -1;
    struct stat st;
    int rc = fstat(fd, &st);
    close(fd);
    if (rc || !S_ISREG(st.st_mode) || st.st_nlink != 1 || st.st_uid != getuid() ||
        (st.st_mode & 0777) != 0400 || (uint64_t)st.st_size != size || st.st_blocks)
        return vgu_fail(EINVAL);
    *e = (Entry){ .dev = st.st_dev, .ino = st.st_ino, .file = { .id = id, .fd = -1 } };
    return 0;
}
int qa_usb_mount(const char *exe) {
    const char *path = getenv("VIGIL_QA_USB");
    if (exe && !strncmp(exe, PARENT, sizeof(PARENT)-1)) path = exe;
    if (!path || !*path) return 0;
    if (strncmp(path, PARENT, sizeof(PARENT)-1)) return vgu_fail(EINVAL);
    const char *tail = path + (sizeof(PARENT)-1);
    if (strspn(tail, "0123456789abcdef") != 16 || strncmp(tail+16, "/game/", 6))
        return vgu_fail(EINVAL);
    snprintf(root, sizeof root, "%.*s", (int)(sizeof(PARENT)-1+16), path);
    char real[PATH_MAX], index[192], token[192], port[192], list[192], game[192];
    // Android app namespaces can resolve /data/user/0 to /data/data.
    struct stat root_stat;
    if (!realpath(root, real) || lstat(root, &root_stat) || !S_ISDIR(root_stat.st_mode) ||
        root_stat.st_uid != getuid() || (strcmp(real, root) &&
        (strncmp(real, "/data/data/", 11) || strcmp(real+11, root+13))))
        return vgu_fail(EINVAL);
    if (exe) {
        struct stat a, b;
        if (stat(path, &a) || stat(exe, &b) || a.st_dev != b.st_dev || a.st_ino != b.st_ino)
            return vgu_fail(EINVAL);
    }
    snprintf(game, sizeof game, "%s/game", root);
    snprintf(index, sizeof index, "%s/usb.vgi", root);
    snprintf(token, sizeof token, "%s/token", root);
    snprintf(port, sizeof port, "%s/port", root);
    snprintf(list, sizeof list, "%s/remote", root);
    uint8_t tmp[6] = {0}, *buf = tmp, *ids = NULL;
    int digits = vgu_file(port, &buf, 1, 5);
    if (digits < 1 || strspn((char *)tmp, "0123456789") != (size_t)digits ||
        vgu_init(index, token, atoi((char *)tmp))) return -1;
    int n = vgu_file(list, &ids, 4, (size_t)vgu_count()*4);
    if (n < 0 || n % 4) return vgu_fail(EINVAL);
    int dir = open(game, O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC | O_RDONLY);
    if (dir < 0) return -1;
    entries = calloc((size_t)n / 4, sizeof *entries);
    if (!entries) { close(dir); free(ids); return -1; }
    int prev = -1;
    for (int k = 0; k < n/4; ++k) {
        int id = (int)vgu_u32(ids + 4*k);
        if (id <= prev || id >= vgu_count() || placeholder(&entries[k], dir, id)) {
            fprintf(stderr, "[USB] mount failed at row %d errno=%d\n", k, errno);
            close(dir); free(ids); return -1;
        }
        prev = id;
    }
    free(ids);
    close(dir);
    qsort(entries, (size_t)n/4, sizeof *entries, compare_key);
    if (exe && setenv("VIGIL_QA_USB", path, 1)) return -1;
    if (exe) {
        // The Android session log can drop early stderr. Record this session
        // only after the complete index is mounted and the host answers.
        uint8_t byte;
        if (vgu_pread(entries[0].file.id, &byte, 1, 0) != 1) return vgu_fail(EIO);
        char marker[192], tmpfile[192];
        snprintf(marker, sizeof marker, "%s/ready", root);
        snprintf(tmpfile, sizeof tmpfile, "%s/ready.tmp", root);
        int out = open(tmpfile, O_WRONLY|O_CREAT|O_EXCL|O_NOFOLLOW|O_CLOEXEC, 0600);
        if (out < 0) return -1;
        int written = dprintf(out, "%d %d %d %d\n", getpid(), atoi((char *)tmp), vgu_count(), n/4);
        if (close(out) || written < 0 || rename(tmpfile, marker)) return vgu_fail(EIO);
    }
    count = n/4;
    fprintf(stderr, "[USB] ready entries=%d remote=%d\n", vgu_count(), count);
    return 0;
}

static int usb_backing_open(uint64_t size) {
    char path[200];
    snprintf(path, sizeof path, "%s/chunk-XXXXXX", root);
    int fd = mkostemp(path, O_CLOEXEC);
    if (fd < 0) return -1;
    if (unlink(path) || ftruncate(fd, (off_t)size)) {
        int error = errno;
        close(fd);
        return vgu_fail(error);
    }
    return fd;
}
static void usb_backing_close(int fd) { close(fd); }
static int usb_backing_space(int fd, size_t bytes) {
    struct statvfs st;
    if (fstatvfs(fd, &st)) return -1;
    if (!st.f_frsize || st.f_bavail < (FREE_FLOOR + bytes + st.f_frsize - 1) / st.f_frsize)
        return vgu_fail(ENOSPC);
    return 0;
}
static int usb_backing_fill(UsbCache *c, UsbFile *f, unsigned char *buffer,
                            size_t bytes, uint64_t at) {
    c->stage = "fetch";
    ssize_t received = vgu_pread(f->id, buffer, bytes, at);
    if (received != (ssize_t)bytes) {
        c->cause = received < 0 ? errno : EIO;
        return vgu_fail(EIO); // keep ReadFile's established ERROR_IO_DEVICE
    }
    c->fetched += bytes;
    c->stage = "write";
    for (size_t done = 0; done < bytes;) {
        ssize_t n = pwrite(f->fd, buffer + done, bytes - done, (off_t)(at + done));
        if (n > 0) { done += (size_t)n; continue; }
        if (n < 0 && errno == EINTR) continue;
        int error = n < 0 ? errno : EIO;
        // A partial write occupies blocks even if the bitmap is clear.
        if (done) usb_drop(c, f);
        return vgu_fail(error);
    }
    return 0;
}

// Snapshot counters under the cache lock, log outside it. Logarithmic
// checkpoints keep small reads cheap. Explicit mappings also report totals.
static int materialize(Entry *e, uint64_t off, size_t len, int mapping) {
    int saved = errno;
    pthread_mutex_lock(&filling);
    uint64_t before = cache.evictions;
    int fd = usb_fill(&cache, &e->file, vgu_size(e->file.id), off, len);
    if (fd >= 0) {
        cache.stage = "dup";
        fd = fcntl(fd, F_DUPFD_CLOEXEC, 0);
    }
    int error = errno;
    if (fd < 0) ++cache.failures;
    int report = !(cache.reads & (cache.reads - 1)) ||
                 (before != cache.evictions && !(cache.evictions & (cache.evictions - 1))) ||
                 (mapping && cache.reads <= 128) || fd < 0;
    UsbCache snapshot;
    if (report) snapshot = cache;
    pthread_mutex_unlock(&filling);
    if (fd < 0)
        fprintf(stderr, "[USB] read failed row=%d errno=%d stage=%s cause=%d\n",
                e->file.id, error, snapshot.stage, snapshot.cause ? snapshot.cause : error);
    if (report)
        fprintf(stderr, "[USB] cache reads=%" PRIu64 " logical_bytes=%" PRIu64
                " hit=%" PRIu64 " miss=%" PRIu64 " fetched=%" PRIu64
                " evicted=%" PRIu64 " open=%u used=%" PRIu64 " errors=%" PRIu64 "\n",
                snapshot.reads, snapshot.logical_bytes, snapshot.hits, snapshot.misses,
                snapshot.fetched, snapshot.evictions, snapshot.opened, snapshot.used,
                snapshot.failures);
    errno = fd < 0 ? error : saved;
    return fd;
}

static void close_copy(int fd) {
    int error = errno;
    close(fd);
    errno = error;
}

ssize_t __real_read(int, void *, size_t);
ssize_t __real_pread(int, void *, size_t, off_t);
ssize_t __real_preadv(int, const struct iovec *, int, off_t);
void *__real_mmap(void *, size_t, int, int, int, off_t);
ssize_t __real_sendfile(int, int, off_t *, size_t);
FILE *__real_fopen(const char *, const char *);

ssize_t __wrap_pread(int fd, void *p, size_t n, off_t off) {
    Entry *e = lookup(fd);
    if (!e || off < 0) return __real_pread(fd, p, n, off);
    int cached = materialize(e, (uint64_t)off, n, 0);
    if (cached < 0) return -1;
    ssize_t got = __real_pread(cached, p, n, off);
    close_copy(cached);
    return got;
}
ssize_t __wrap_read(int fd, void *p, size_t n) {
    Entry *e = lookup(fd);
    if (!e) return __real_read(fd, p, n);
    pthread_mutex_lock(&position);
    off_t at = lseek(fd, 0, SEEK_CUR);
    int cached = at < 0 ? -1 : materialize(e, (uint64_t)at, n, 0);
    ssize_t got = cached < 0 ? -1 : __real_pread(cached, p, n, at);
    if (got > 0 && lseek(fd, at+got, SEEK_SET) < 0) got = -1;
    if (cached >= 0) close_copy(cached);
    pthread_mutex_unlock(&position);
    return got;
}
ssize_t __wrap_preadv(int fd, const struct iovec *v, int nr, off_t off) {
    Entry *e = lookup(fd);
    if (!e) return __real_preadv(fd, v, nr, off);
    if (off < 0 || nr < 0 || nr > 1024 || (!v && nr)) return vgu_fail(EINVAL);
    size_t len = 0;
    for (int i = 0; i < nr; ++i) {
        if (v[i].iov_len > SSIZE_MAX-len) return vgu_fail(EINVAL);
        len += v[i].iov_len;
    }
    int cached = materialize(e, (uint64_t)off, len, 0);
    if (cached < 0) return -1;
    ssize_t got = __real_preadv(cached, v, nr, off);
    close_copy(cached);
    return got;
}
void *__wrap_mmap(void *addr, size_t len, int prot, int flags, int fd, off_t off) {
    Entry *e = flags & MAP_ANONYMOUS ? NULL : lookup(fd);
    if (!e) return __real_mmap(addr, len, prot, flags, fd, off);
    if ((flags & MAP_SHARED) && (prot & PROT_WRITE)) { errno = EACCES; return MAP_FAILED; }
    if (off < 0 || !len) { errno = EINVAL; return MAP_FAILED; }
    int cached = materialize(e, (uint64_t)off, len, 1);
    if (cached < 0) return MAP_FAILED;
    // No write access to the shared cache, even on a later mprotect.
    char path[64];
    snprintf(path, sizeof path, "/proc/self/fd/%d", cached);
    int ro = open(path, O_RDONLY | O_CLOEXEC);
    close_copy(cached);
    if (ro < 0) return MAP_FAILED;
    void *p = __real_mmap(addr, len, prot, flags, ro, off);
    close_copy(ro);
    return p;
}
ssize_t __wrap_sendfile(int out, int in, off_t *off, size_t n) {
    Entry *e = lookup(in);
    if (!e) return __real_sendfile(out, in, off, n);
    pthread_mutex_lock(&position);
    off_t at = off ? *off : lseek(in, 0, SEEK_CUR);
    int cached = at < 0 ? -1 : materialize(e, (uint64_t)at, n, 0);
    ssize_t got = cached < 0 ? -1 : __real_sendfile(out, cached, &at, n);
    if (got > 0) {
        if (off) *off = at;
        else if (lseek(in, at, SEEK_SET) < 0) got = -1;
    }
    if (cached >= 0) close_copy(cached);
    pthread_mutex_unlock(&position);
    return got;
}
FILE *__wrap_fopen(const char *path, const char *mode) {
    FILE *f = __real_fopen(path, mode);
    Entry *e = f && count ? lookup(fileno(f)) : NULL;
    if (!e) return f;
    fclose(f);
    if (mode[0] != 'r' || strchr(mode, '+')) { errno = EACCES; return NULL; }
    int cached = materialize(e, 0, (size_t)vgu_size(e->file.id), 1);
    if (cached < 0) return NULL;
    char name[64];
    snprintf(name, sizeof name, "/proc/self/fd/%d", cached);
    f = __real_fopen(name, mode);
    close_copy(cached);
    return f;
}

// Route nt_core file I/O explicitly, including fortified reads, through
// the same checked cache as file mappings, including synchronous handles.
int qa_usb_known(int fd) { return lookup(fd) != NULL; }
ssize_t qa_usb_read(int fd, void *buf, size_t len, int64_t offset) {
    return offset < 0 ? __wrap_read(fd, buf, len) : __wrap_pread(fd, buf, len, offset);
}
