// Shared by mem.odia workers, never taken on a guest execution thread.
// Keep the 61-entry odia.gio layout so upgrades retain the previous hour.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <sys/file.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include <time.h>
#include <errno.h>

#define DISK_HOUR (16ull << 30)
#define DISK_RESERVE (3ull << 30)
typedef struct { uint64_t minute, bytes; } DiskMinute;
typedef enum { ODIA_BLOCKED = -1, ODIA_BUSY = -2, ODIA_WRITTEN = 1 } OdiaWrite;

static bool odia_room(uint64_t blocks, uint64_t unit, uint64_t n) {
    if (!unit || !n || n > DISK_HOUR) return false;
    uint64_t need = DISK_RESERVE + n;
    return blocks >= need / unit + (need % unit != 0);
}

static bool odia_charge(DiskMinute m[61], uint64_t now, uint64_t n) {
    if (!n || n > DISK_HOUR) return false;
    uint64_t remaining = DISK_HOUR;
    for (unsigned i = 0; i < 61; ++i) {
        if (!m[i].bytes) continue;
        // Fail closed on a clock rollback. Dropping a future bucket would
        // silently grant another full write allowance after a clock change.
        if (m[i].minute > now || m[i].minute % 61 != i || m[i].bytes > DISK_HOUR) return false;
        if (now - m[i].minute > 60) continue;
        if (remaining < m[i].bytes) return false;
        remaining -= m[i].bytes;
    }
    if (remaining < n) return false;
    DiskMinute *k = &m[now % 61];
    if (k->minute != now) *k = (DiskMinute){now, 0};
    k->bytes += n;
    return true;
}

static OdiaWrite odia_write(int log_fd, int data_fd, const void *data, size_t n, off_t offset) {
    // Never hold vm_mu here. Check free space *after* locking and keep the
    // lock through the write, so a second guest cannot spend the same space.
    if (flock(log_fd, LOCK_EX | LOCK_NB))
        return errno == EWOULDBLOCK || errno == EINTR ? ODIA_BUSY : ODIA_BLOCKED;
    OdiaWrite result = ODIA_BLOCKED;
    DiskMinute m[61] = {0};
    struct statvfs v;
    time_t now = time(NULL);
    if (now < 0 || fstatvfs(data_fd, &v) || !odia_room(v.f_bavail, v.f_frsize, n)) goto out;
    ssize_t bytes = pread(log_fd, m, sizeof m, 0);
    if (bytes != 0 && bytes != (ssize_t)sizeof m) goto out;
    if (!odia_charge(m, (uint64_t)now / 60, n)) goto out;
    // Charge before I/O so an interrupted write cannot reset the allowance.
    if (pwrite(log_fd, m, sizeof m, 0) != (ssize_t)sizeof m) goto out;
    if (pwrite(data_fd, data, n, offset) == (ssize_t)n) result = ODIA_WRITTEN;
out:
    while (flock(log_fd, LOCK_UN) < 0 && errno == EINTR) {}
    return result;
}
