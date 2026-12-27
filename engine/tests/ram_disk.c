// Dùng tệp tạm thật nhưng giả số byte còn trống, không làm đầy máy thử.
#define _GNU_SOURCE
#include "bo_nho.h"
#include "toi_uu.h"
#include "nt_core_nhip.h"
_Atomic u8 vg_opt[OPT_COUNT];
#include <errno.h>
#include <stdlib.h>
#include <fcntl.h>
#include <string.h>
#include <sys/file.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
enum { DISK_CHUNK = 2 << 20, DISK_SLOTS = 2 };
#include "nt_core_rate.h"
static int disk_fd, disk_log;
static bool disk_buffered = true;
static _Atomic u64 disk_wrote;
RamPageStats ram_pages;
static u64 space, unit = 4096;
static int space_left(int fd, struct statvfs *v) {
    if (fd != disk_fd) return -1;
    v->f_frsize = unit;
    v->f_bavail = space / unit;
    return 0;
}
#define fstatvfs space_left
#include "nt_core_ghi.h"
#undef fstatvfs
int main(int argc, char **argv) {
    vg_opt[OPT_MEM_QUOTA] = 1;
    if (argc == 3) {
        disk_log = open(argv[1], O_CREAT | O_RDWR, 0600);
        if (disk_log < 0) return 23;
        disk_fd = disk_log;
        space = 128ull << 30;
        disk_limit = disk_guard(atoi(argv[2]));
        // Cùng sổ qua ba lần chạy: 32 cho ghi 20, hạ 16 phải chặn, -1 cho ghi tiếp.
        bool allowed = disk_quota(disk_limit == (32ull<<30) ? 20ull<<30 : 4096);
        close(disk_log);
        if (disk_limit == (16ull<<30)) return allowed || ram_pages.quota != (20ull<<30);
        return !allowed || ram_pages.quota != (20ull<<30) + (disk_limit == UINT64_MAX ? 4096 : 0);
    }
    DiskReads reads = {0};
    if (disk_repeat(&reads, 1) || disk_repeat(&reads, 5) || disk_repeat(&reads, 10) ||
        disk_repeat(&reads, 34) || !disk_repeat(&reads, 35)) return 10;
    if (disk_changed(127,512,true) || !disk_changed(128,512,true) ||
        disk_changed(255,512,false) || !disk_changed(256,512,false)) return 11;
    if (disk_stable(400,512,1,false) || !disk_stable(400,512,2,false) ||
        disk_stable(100,512,9,false) || !disk_stable(100,512,3,true)) return 12;
    if (disk_budget(500,0,0,true) != 32ull << 20 ||
        disk_budget(500,80ull << 20,0,true) != 112ull << 20 ||
        disk_budget(500,0,0,false) != 128ull << 20 ||
        disk_budget(500,0,90ull << 20,true) != 128ull << 20) return 13;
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
    if (disk_guard(0) != 32ull << 30 || disk_rate(0,10000000,0) >= disk_rate(0,10000000,128ull<<20) ||
        disk_rate(0,10000000,0) >= disk_rate(0,1000000,0)) return 16;
    for (int speed=100; speed<=500; speed = speed==100 ? 250 : speed*2) {
        DiskBucket bucket = {0};
        u64 ns=1, bytes=0;
        while (ns < 2000000001ull) {
            u64 delay=disk_delay(&bucket,speed,DISK_CHUNK,ns);
            if (delay) ns+=delay;
            else bytes+=DISK_CHUNK;
        }
        double actual=bytes/2097152.;
        if (actual < speed*.8 || actual > speed*1.2 || disk_delay(&bucket,-1,DISK_CHUNK,ns)) return 17;
    }
    DiskMinute full[61] = {0};
    u64 now = time(NULL)/60;
    for (int gb=16; gb<=64; gb*=2) {
        disk_limit=disk_guard(gb);
        if (disk_limit != (u64)gb << 30) return 18;
        full[now%61] = (DiskMinute){now,disk_limit-4096};
        if (pwrite(disk_log,full,sizeof full,0) != (ssize_t)sizeof full || !disk_quota(4096) ||
            !ram_pages.exhausted || ram_pages.quota != disk_limit || disk_quota(4096)) return 14;
    }
    disk_limit=disk_guard(16);
    if (disk_quota(4096) || ram_pages.quota != 64ull << 30) return 19;
    disk_limit=disk_guard(-1);
    if (disk_limit != UINT64_MAX || !disk_quota(4096) || ram_pages.exhausted) return 20;
    space=2ull << 30;
    if (disk_quota(4096)) return 21;
    space+=DISK_CHUNK;
    disk_limit=disk_guard(32);
    if (disk_quota(4096) || ram_pages.quota <= 64ull << 30) return 22;
    full[now%61].minute -= 61;
    if (pwrite(disk_log,full,sizeof full,0) != (ssize_t)sizeof full || !disk_quota(4096) ||
        ram_pages.exhausted || ram_pages.quota != 4096) return 15;
    if (ftruncate(disk_log,3) || disk_quota(1)) return 24;
    full[now%61] = (DiskMinute){now+61,4096};
    if (pwrite(disk_log,full,sizeof full,0) != (ssize_t)sizeof full || disk_quota(1)) return 25;
    if (ftruncate(disk_log,0)) return 26;
    for (unit=4096;unit<=16384;unit*=4) {
        for (unsigned buffered=0;buffered<2;buffered++) {
            disk_buffered=buffered;
            space=((buffered?2ull:3ull)<<30)+DISK_CHUNK;
            if (!disk_quota(DISK_CHUNK) || disk_quota(DISK_CHUNK+1)) return 27;
        }
    }
    unit=4096;
    char path[]="/tmp/vigil-odia-XXXXXX";
    int shared=mkstemp(path),other=open(path,O_RDWR);
    if (shared<0 || other<0 || unlink(path)) return 28;
    disk_log=other;
    if (flock(shared,LOCK_EX) || disk_quota(4096) || !disk_busy || flock(shared,LOCK_UN)) return 29;
    full[now%61]=(DiskMinute){now,disk_limit-4096};
    if (pwrite(shared,full,sizeof full,0)!=(ssize_t)sizeof full) return 30;
    pid_t child=fork();
    if (child<0) return 31;
    buf[4097]=41;
    if (!child) _exit(disk_store(0,buf)?0:1);
    int status;
    if (waitpid(child,&status,0)!=child || !WIFEXITED(status) || WEXITSTATUS(status)) return 32;
    disk_log=shared;
    buf[4097]=42;
    if (disk_store(0,buf) || disk_busy || pread(disk_fd,check,sizeof check,0)!=DISK_CHUNK || check[4097]!=41) return 33;
    close(shared); close(other);
    fclose(file);
    fclose(logfile);
    return 0;
}
