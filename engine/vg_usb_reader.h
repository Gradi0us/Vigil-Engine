/* Read-only VGI1/VGR1 bridge, Android/Linux. Include in one translation
 * unit. Call vgu_init once, before publishing this volume to worker threads.
 * The index and returned names live for the lifetime of the process. */
#ifndef VG_USB_READER_H
#define VG_USB_READER_H

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

enum { VGU_CHUNK = 1 << 20, VGU_TIMEOUT_MS = 5000, VGU_CHANNELS = 4 };
typedef struct { const char *name; uint64_t size; } vgu_row;
typedef struct { pthread_mutex_t lock; int fd; } vgu_channel;
static vgu_channel vgu_channels[VGU_CHANNELS] = {
    {PTHREAD_MUTEX_INITIALIZER, -1}, {PTHREAD_MUTEX_INITIALIZER, -1},
    {PTHREAD_MUTEX_INITIALIZER, -1}, {PTHREAD_MUTEX_INITIALIZER, -1}
};
static struct {
    vgu_row *rows;
    int count;
    uint16_t port;
    uint8_t prefix[68]; /* magic + token + snapshot */
} vgu_volume;

static inline int vgu_fail(int error) { errno = error; return -1; }

static inline uint32_t vgu_u32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static inline void vgu_put32(uint8_t *p, uint32_t value) {
    for (int i = 0; i < 4; ++i) p[i] = (uint8_t)(value >> (8 * i));
}

/* A child can open its own channels. Sharing even an idle stream after
 * fork could deliver one process's reply to a different process. */
static void vgu_before_fork(void) {
    for (int i = 0; i < VGU_CHANNELS; ++i) pthread_mutex_lock(&vgu_channels[i].lock);
}
static void vgu_after_fork(void) {
    for (int i = VGU_CHANNELS; i-- > 0;) pthread_mutex_unlock(&vgu_channels[i].lock);
}
static void vgu_after_fork_child(void) {
    for (int i = 0; i < VGU_CHANNELS; ++i) {
        if (vgu_channels[i].fd >= 0) close(vgu_channels[i].fd);
        vgu_channels[i].fd = -1;
    }
    vgu_after_fork();
}

static inline int vgu_file(const char *path, uint8_t **out, size_t min, size_t max) {
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return -1;
    struct stat st;
    int error = 0;
    uint8_t *data = NULL;
    size_t used = 0;
    if (fstat(fd, &st)) error = errno;
    else if (!S_ISREG(st.st_mode) || st.st_size < 0 ||
             (uint64_t)st.st_size < min || (uint64_t)st.st_size > max) error = EINVAL;
    else {
        size_t size = (size_t)st.st_size;
        data = *out ? *out : (uint8_t *)malloc(size);
        if (!data) error = ENOMEM;
        while (!error && used < size) {
            ssize_t n = read(fd, data + used, size - used);
            if (n > 0) used += (size_t)n;
            else if (n == 0) error = EIO;
            else if (errno != EINTR) error = errno;
        }
        if (!error && (fstat(fd, &st) || (uint64_t)st.st_size != size)) error = EIO;
    }
    close(fd);
    if (error) {
        if (!*out) free(data);
        return vgu_fail(error);
    }
    *out = data;
    return (int)used;
}

/* Check relative components and canonical UTF-8 before exposing names. */
static inline int vgu_valid_name(const uint8_t *p, size_t n) {
    size_t start = 0;
    for (size_t i = 0; i < n;) {
        unsigned c = p[i++];
        if (c == '/') {
            if (i - 1 == start || p[i-2] == '.' || p[i-2] == ' ') return 0;
            start = i;
        } else if (c < 32 || c == '\\' || c == ':' || c == 127) return 0;
        else if (c >= 128) {
            unsigned tail = c < 224 ? 1u : c < 240 ? 2u : 3u;
            if (c < 194 || c > 244 || n - i < tail ||
                (c == 224 && p[i] < 160) || (c == 237 && p[i] >= 160) ||
                (c == 240 && p[i] < 144) || (c == 244 && p[i] >= 144)) return 0;
            while (tail--) if ((p[i++] & 192) != 128) return 0;
        }
    }
    return start < n && p[n-1] != '.' && p[n-1] != ' ';
}

static inline int vgu_init(const char *index_file, const char *token_file, int port) {
    if (vgu_volume.rows) return vgu_fail(EALREADY);
    if (!index_file || !token_file || port <= 0 || port > 65535) return vgu_fail(EINVAL);
    uint8_t *index = NULL;
    int len = vgu_file(index_file, &index, 40, 64u << 20);
    if (len < 0) return -1;
    uint32_t count = vgu_u32(index + 36);
    vgu_row *rows = NULL;
    int error = EINVAL;
    if (memcmp(index, "VGI1", 4) || !count || count > (1u << 20) ||
        count > (uint32_t)(len - 40) / 11) goto fail;
    rows = (vgu_row *)calloc(count, sizeof(*rows));
    if (!rows) { error = ENOMEM; goto fail; }
    memcpy(vgu_volume.prefix, "VGR1", 4);
    memcpy(vgu_volume.prefix + 36, index + 4, 32);
    /* Compact the strings into the already allocated index. Each row
     * consumes ten bytes of metadata, so the NUL cannot overtake input. */
    uint8_t *p = index + 40, *dst = index, *end = index + len;
    for (uint32_t i = 0; i < count; ++i) {
        if (end - p < 10) goto fail;
        rows[i].size = vgu_u32(p) | ((uint64_t)vgu_u32(p + 4) << 32);
        size_t n = (size_t)p[8] | ((size_t)p[9] << 8);
        p += 10;
        if (n > (size_t)(end - p) || !vgu_valid_name(p, n)) goto fail;
        memmove(dst, p, n);
        dst[n] = 0;
        rows[i].name = (const char *)dst;
        if (i && strcmp(rows[i-1].name, rows[i].name) >= 0) goto fail;
        dst += n + 1;
        p += n;
    }
    if (p != end) goto fail;
    uint8_t *token = vgu_volume.prefix + 4;
    if (vgu_file(token_file, &token, 32, 32) < 0) { error = errno; goto fail; }
    error = pthread_atfork(vgu_before_fork, vgu_after_fork, vgu_after_fork_child);
    if (error) goto fail;
    vgu_volume.port = (uint16_t)port;
    vgu_volume.count = (int)count;
    vgu_volume.rows = rows;
    return 0;
fail:
    memset(vgu_volume.prefix, 0, sizeof(vgu_volume.prefix));
    free(rows);
    free(index);
    return vgu_fail(error);
}

static inline int vgu_count(void) { return vgu_volume.count; }

static inline const char *vgu_name(int index) {
    if (index < 0 || index >= vgu_count()) { errno = EINVAL; return NULL; }
    return vgu_volume.rows[index].name;
}

static inline uint64_t vgu_size(int index) {
    if (index < 0 || index >= vgu_count()) { errno = EINVAL; return 0; }
    return vgu_volume.rows[index].size;
}

static inline int vgu_find(const char *name) {
    if (!name) return vgu_fail(EINVAL);
    int lo = 0, hi = vgu_count();
    while (lo < hi) {
        int mid = lo + (hi - lo) / 2;
        int cmp = strcmp(name, vgu_name(mid));
        if (!cmp) return mid;
        if (cmp < 0) hi = mid;
        else lo = mid + 1;
    }
    return vgu_fail(ENOENT);
}

static inline int64_t vgu_now_ms(void) {
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts)) return -1;
    return (int64_t)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

static inline int vgu_ready(int fd, short events, int64_t deadline) {
    struct pollfd pfd = {fd, events, 0};
    for (;;) {
        int64_t now = vgu_now_ms();
        if (now < 0) return -1;
        if (now >= deadline) return vgu_fail(ETIMEDOUT);
        int rc = poll(&pfd, 1, (int)(deadline - now));
        if (rc > 0) return 0; /* recv/send/SO_ERROR resolves HUP or ERR */
        if (!rc) return vgu_fail(ETIMEDOUT);
        if (errno != EINTR) return -1;
    }
}

static inline int vgu_open(vgu_channel *ch, int64_t deadline) {
    ch->fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    if (ch->fd < 0) return -1;
    int one = 1;
    (void)setsockopt(ch->fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof(one));
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(vgu_volume.port);
    if (!connect(ch->fd, (const struct sockaddr *)&addr, sizeof(addr))) return 0;
    if (errno != EINPROGRESS && errno != EINTR) return -1;
    if (vgu_ready(ch->fd, POLLOUT, deadline)) return -1;
    int error = 0;
    socklen_t n = sizeof(error);
    if (getsockopt(ch->fd, SOL_SOCKET, SO_ERROR, &error, &n)) return -1;
    return error ? vgu_fail(error) : 0;
}

static inline int vgu_xfer(int fd, uint8_t *p, size_t n, int writing, int64_t deadline) {
    while (n) {
        ssize_t rc = writing ? send(fd, p, n, MSG_NOSIGNAL) : recv(fd, p, n, 0);
        if (!rc) return vgu_fail(ECONNRESET);
        if (rc < 0) {
            if (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR) return -1;
            if (vgu_ready(fd, writing ? POLLOUT : POLLIN, deadline)) return -1;
        } else {
            p += rc;
            n -= (size_t)rc;
            if (n && vgu_now_ms() >= deadline) return vgu_fail(ETIMEDOUT);
        }
    }
    return 0;
}

static inline int vgu_request(vgu_channel *ch, uint8_t *request, uint8_t *out, uint32_t n) {
    uint8_t response[12];
    int64_t deadline = vgu_now_ms();
    if (deadline < 0) return -1;
    deadline += VGU_TIMEOUT_MS;
    /* A previously idle connection can be closed by the host. Only retry
     * transport failures, with the same snapshot and the original budget. */
    int retry = ch->fd >= 0;
    for (;;) {
        if ((ch->fd >= 0 || !vgu_open(ch, deadline)) &&
            !vgu_xfer(ch->fd, request, 84, 1, deadline) &&
            !vgu_xfer(ch->fd, response, sizeof(response), 0, deadline)) {
            if (memcmp(response, "VGD1", 4) || vgu_u32(response + 8) != n ||
                vgu_u32(response + 4)) {
                errno = !memcmp(response, "VGD1", 4) && vgu_u32(response + 4) ? EIO : EPROTO;
                retry = 0;
            } else if (!vgu_xfer(ch->fd, out, n, 0, deadline)) return 0;
        }
        int error = errno;
        if (ch->fd >= 0) close(ch->fd);
        ch->fd = -1;
        if (!retry || error == ETIMEDOUT) return vgu_fail(error);
        retry = 0;
    }
}

static inline ssize_t vgu_pread(int index, void *buf, size_t count, uint64_t offset) {
    if (index < 0 || index >= vgu_count()) return vgu_fail(EINVAL);
    uint64_t size = vgu_size(index);
    if (!count || offset >= size) return 0;
    if (!buf) return vgu_fail(EFAULT);
    if (count > size - offset) count = (size_t)(size - offset);
    if (count > SIZE_MAX / 2) return vgu_fail(EINVAL);
    uint8_t request[84];
    memcpy(request, vgu_volume.prefix, 68);
    vgu_put32(request + 68, (uint32_t)index);
    size_t done = 0;
    while (done < count) {
        size_t remaining = count - done;
        uint32_t n = remaining > VGU_CHUNK ? VGU_CHUNK : (uint32_t)remaining;
        vgu_put32(request + 72, (uint32_t)offset);
        vgu_put32(request + 76, (uint32_t)(offset >> 32));
        vgu_put32(request + 80, n);
        int i = 0;
        while (i < VGU_CHANNELS && pthread_mutex_trylock(&vgu_channels[i].lock)) ++i;
        if (i == VGU_CHANNELS) {
            i = index % VGU_CHANNELS;
            int rc = pthread_mutex_lock(&vgu_channels[i].lock);
            if (rc) { errno = rc; break; }
        }
        int rc = vgu_request(&vgu_channels[i], request, (uint8_t *)buf + done, n);
        pthread_mutex_unlock(&vgu_channels[i].lock);
        if (rc) break;
        done += n;
        offset += n;
    }
    return done ? (ssize_t)done : -1;
}
#endif
