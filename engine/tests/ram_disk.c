// Dùng tệp tạm thật nhưng giả số byte còn trống, không làm đầy máy thử.
#define _GNU_SOURCE
#include "bo_nho.h"
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/file.h>
#include <sys/statvfs.h>
#include <time.h>
#include <unistd.h>
enum { DISK_CHUNK = 2 << 20, DISK_SLOTS = 2 };
#define DISK_HOUR (16ull << 30)
static int disk_fd, disk_log;
static bool disk_buffered = true;
static _Atomic u64 disk_wrote;
RamPageStats ram_pages;
static u64 space;
static int space_left(int fd, struct statvfs *v) {
    if (fd != disk_fd) return -1;
    v->f_frsize = 4096;
    v->f_bavail = space / 4096;
    return 0;
}
#define fstatvfs space_left
#include "nt_core_ghi.h"
#undef fstatvfs
int main(void) {
    FILE *file = tmpfile(), *logfile = tmpfile();
    if (!file || !logfile) return 1;
    disk_fd = fileno(file);
    disk_log = fileno(logfile);
    if (ftruncate(disk_fd, DISK_CHUNK)) return 2;
    static u8 buf[DISK_CHUNK], check[DISK_CHUNK];
    space = 2ull << 30;
    memset(buf, 17, sizeof buf);
    if (disk_store(0, buf) || disk_wrote) return 3;
    space += DISK_CHUNK;
    if (!disk_store(0, buf) || disk_wrote != DISK_CHUNK) return 4;
    memset(buf, 0, sizeof buf);
    buf[4097] = 42;
    if (!disk_store(0, buf) || disk_wrote != DISK_CHUNK + 4096) return 5;
    if (pread(disk_fd, check, sizeof check, 0) != DISK_CHUNK || memcmp(buf, check, sizeof buf)) return 6;
    buf[4097] = 0;
    if (!disk_store(0, buf) || disk_wrote != DISK_CHUNK + 4096) return 7;
    if (pread(disk_fd, check, sizeof check, 0) != DISK_CHUNK || memcmp(buf, check, sizeof buf)) return 8;
    fclose(file);
    fclose(logfile);
    return 0;
}
