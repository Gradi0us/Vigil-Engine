// Dùng tệp tạm thật nhưng giả số byte còn trống, không làm đầy máy thử.
#define _GNU_SOURCE
#include "bo_nho.h"
#include "toi_uu.h"
#include "nt_core_nhip.h"
#include "ram_dot.h"
#include "ram_mau.h"
#include "ram_cpu.h"
#include "../ram_v3.h"
#include "ram_v3.h"
_Atomic u8 vg_opt[OPT_COUNT];
#include <errno.h>
#include <stdlib.h>
#include <fcntl.h>
#include <string.h>
#include <sys/file.h>
#include <sys/statvfs.h>
#include <sys/stat.h>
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
static time_t test_time;
#define time(ptr) test_time
#define fstatvfs space_left
#include "nt_core_ghi.h"
#undef fstatvfs
#undef time
static bool wave_simulation(void) {
    const u64 mb = 1ull << 20, total = 12ull << 30, low = total / 12;
    WaveCache c = {0};
    if (!wave_cache_due(&c, true, 1, 0, mb, 0, total, low+1, 0, 1) ||
        wave_cache_due(&c, true, 100000000, 0, mb, 0, total, low+1, 0, 2) ||
        !wave_cache_due(&c, true, 100000001, 0, mb, 0, total, low+1, 0, 1) ||
        !wave_cache_due(&c, true, 100000002, mb, mb, 0, total, low+1, 0, 1) ||
        !wave_cache_due(&c, true, 100000003, mb, 0, 0, total, low+1, 0, 1) ||
        !wave_cache_due(&c, true, 100000004, mb, 0, mb, total, low+1, 0, 1) ||
        !wave_cache_due(&c, true, 100000005, mb, 0, 0, total, low, 0, 1) ||
        !wave_cache_due(&c, true, 100000006, mb, 0, 0, total, low+1, 128*mb, 1) ||
        !wave_cache_due(&c, true, 100000007, mb, 0, 0, total, low+1, 0, 3) ||
        !wave_cache_due(&c, false, 100000008, mb, 0, 0, total, low+1, 0, 0)) return false;
    const u64 goal = wave_goal(total, 3781 * mb);
    for (int speed = -1; speed <= 256; speed += speed < 0 ? 1 : 256)
        if (wave_buffered(false, 0, false, speed) || !wave_buffered(true, 0, false, speed) ||
            !wave_buffered(false, mb, false, speed) || !wave_buffered(false, 0, true, speed)) return false;
    if (!wave_pick(false, false, true, 0) || wave_pick(true, false, true, 1) ||
        wave_pick(true, true, true, 0) || !wave_pick(true, true, false, 0) ||
        !wave_pick(true, true, true, 1)) return false;
    if (wave_allowed(true, false, false) || !wave_allowed(true, false, true) ||
        !wave_allowed(true, true, false) || !wave_allowed(false, false, false)) return false;
    if (wave_retry_ms(1, 1200, 160, 60, 0, 0) != 10 ||
        wave_retry_ms(3, 1200, 160, 60, 0, 1) != 40 ||
        wave_retry_ms(1000, 1200, 160, 60, 0, 2) != 125 ||
        wave_retry_ms(9, 1200, 160, 60, 128ull << 20, 0) != 10 ||
        wave_retry_ms(9, 1200, 133, 60, 0, 0) != 10 ||
        wave_retry_ms(9, 1200, 160, 36, 0, 2) != 10 ||
        wave_retry_ms(9, 1200, 160, 60, 0, 3) != 10) return false;
    if (wave_plan(false, false, false, 0, goal, 0, DISK_CHUNK).budget ||
        wave_plan(false, true, false, 0, goal, goal, DISK_CHUNK).budget ||
        wave_plan(true, false, false, 0, goal, goal, DISK_CHUNK).rescue) return false;
    // 20 giây menu, chờ 5 giây xác nhận nguội. Ổ chuyển 224 MiB/s.
    u64 avail = 1758 * mb, prev = avail, gpu = 0;
    for (int i = 0; i < 120; i++) {
        bool busy = i >= 80;
        if (busy) { gpu += 64 * mb; avail -= 64 * mb; }
        if (avail <= low) return false;
        u64 loss = wave_loss(prev, avail, 250);
        prev = avail;
        bool urgent = wave_urgent(total, avail, avail - low, 1);
        WavePlan p = wave_plan(busy, !busy, urgent, loss, goal, avail, DISK_CHUNK);
        if (busy && (!p.rescue || loss != (i == 80 ? 256 : 144) * mb)) return false;
        u64 moved = p.budget < 56 * mb ? p.budget : 56 * mb;
        // Vào map chỉ còn zram, thu về nửa số byte đã chuyển.
        if (i >= 20 && wave_pick(busy, p.rescue, busy, busy ? 1 : 0) &&
            wave_allowed(busy, !busy, p.rescue))
            avail += moved / DISK_CHUNK * DISK_CHUNK / (busy ? 2 : 1);
        if (!busy && (avail > goal || (i >= 60 && goal - avail >= DISK_CHUNK))) return false;
    }
    if (gpu != 2560 * mb || avail <= low) return false;
    // Phát lại mẫu lỗi, kể cả khi lần đo sau đứng yên dưới 1/8 RAM.
    const u64 trace[] = {1503, 1403, 1321, 1179, 989, 834, 834};
    prev = 1885 * mb;
    for (unsigned i = 0; i < sizeof trace / sizeof trace[0]; i++) {
        avail = trace[i] * mb;
        u64 loss = wave_loss(prev, avail, 250);
        bool urgent = wave_urgent(total, avail, avail > low ? avail - low : 0, 1);
        WavePlan p = wave_plan(true, false, urgent, loss, goal, avail, DISK_CHUNK);
        if (!urgent || !p.rescue || p.budget < 64 * mb || p.budget < loss / 4) return false;
        prev = avail;
    }
    return wave_urgent(total, total / 4, total / 32, 1) && !wave_loss(1, 2, 250);
}
static bool test_resident_order(void) {
    DiskCandidate v[] = {
        {.at=1, .age=6, .swapped=512}, {.at=2, .age=8},
        {.at=3, .age=10}, {.at=4, .age=9, .swapped=1}
    };
    qsort(v, 4, sizeof *v, disk_order);
    if (v[0].at != 1 || v[1].at != 4 || v[2].at != 3 || v[3].at != 2) return false;
    qsort(v, 4, sizeof *v, disk_ram_order);
    return v[0].at == 3 && v[1].at == 2 && v[2].at == 4 && v[3].at == 1;
}
static bool test_samples(void) {
    if (!disk_zram_line("/dev/block/zram0  partition") || !disk_zram_line("/dev/zram12\t") ||
        disk_zram_line("/dev/zram0file ") || disk_zram_line("/dev/sda1 ")) return false;
    DiskSamples s = {0};
    DiskCandidate d = {.age=6, .swapped=1};
    u64 room = 128ull << 20;
    if (disk_sample_due(&s, 1, &d, room)) return false;
    d.swapped = 0;
    if (disk_sample_due(&s, 1, &d, room / 2)) return false;
    for (unsigned i = 0; i < 32; i++)
        if (!disk_sample_due(&s, 1, &d, room)) return false;
    if (disk_sample_due(&s, 1, &d, room) || !disk_sample_due(&s, 2, &d, room)) return false;
    d.age = 30;
    if (disk_sample_due(&s, 2, &d, room)) return false;
    u32 words[256] = {0};
    if (disk_rle_bytes(words) != 20) return false;
    for (unsigned i = 0; i < 256; i++) words[i] = i;
    return disk_rle_bytes(words) == 1280;
}
static bool test_small_mask(void) {
    cpu_set_t allowed, small;
    CPU_ZERO(&allowed);
    CPU_SET(1, &allowed);
    CPU_SET(2, &allowed);
    CPU_SET(4, &allowed);
    unsigned power[CPU_SETSIZE] = {100, 500, 1024, 0, 500};
    if (!ram_small_mask(&allowed, power, &small) || CPU_COUNT(&small) != 2 ||
        !CPU_ISSET(1, &small) || !CPU_ISSET(4, &small)) return false;
    power[2] = 500;
    if (ram_small_mask(&allowed, power, &small)) return false;
    power[2] = 0;
    return !ram_small_mask(&allowed, power, &small);
}
int main(int argc, char **argv) {
    if (!test_resident_order()) return 81;
    if (!test_samples()) return 82;
    if (!test_small_mask()) return 83;
    const u64 total = 8ull << 30, pg = 4096;
    WaveWindow window = {0};
    wave_sample(&window, 1, 100);
    wave_sample(&window, 2001, 80);
    wave_sample(&window, 17001, 140);
    wave_sample(&window, 17002, 185);
    if (window.peak != 60 || wave_goal(total, 0) != total / 8 ||
        wave_goal(total, window.peak) != 60 || wave_goal(total, total) != total / 3) return 51;
    if (wave_busy(total, pg, 250, 128, 2048, 2048) ||
        !wave_busy(total, pg, 250, 129, 0, 0) ||
        !wave_busy(total, pg, 250, 0, 2049, 0) ||
        !wave_busy(total, pg, 250, 0, 0, 2049) ||
        wave_busy(total * 2, pg, 250, 129, 0, 0)) return 52;
    if (!wave_simulation()) return 54;
    if (!ram_v3_test()) return 94;
    u64 record[] = {11, 42, wave_check(11, 42)};
    if (!wave_valid(11, total, record) || wave_valid(12, total, record) || wave_valid(11, 41, record)) return 55;
    record[1]++;
    if (wave_valid(11, total, record)) return 56;
    if (wave_majflt("42 (tên ) có cách) R 4 5 6 7 8 9 10 11 1234 13", 7) != 1234 ||
        wave_majflt("42 (thiếu) R 4", 7) != 7) return 57;
    u64 entries[] = {1ull << 63, 5ull << 61, 0, 1ull << 62};
    if (wave_source(entries, 2) || wave_source(entries, 3) != -1 || wave_source(entries, 4) != 1) return 58;
    test_time = time(NULL);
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
    if (disk_age_bucket(4) != 0 || disk_age_bucket(5) != 1 ||
        disk_age_bucket(29) != 1 || disk_age_bucket(30) != 2) return 42;
    u64 limit = 32ull << 30;
    if (disk_guard(120) != 120ull << 30 || disk_guard(121) != limit) return 34;
    if (disk_min_age(false, 0, true, true, limit, limit) ||
        disk_min_age(true, 2, true, true, limit, limit) ||
        disk_min_age(true, 3, false, false, 0, limit)) return 35;
    if (disk_min_age(true, 0, false, false, limit/2, limit) != 5 ||
        disk_min_age(true, 1, true, false, 0, limit) != 10 ||
        disk_min_age(true, 0, true, true, 0, limit) != 30 ||
        disk_min_age(true, 0, false, false, limit*3/4, limit) != 35 ||
        disk_min_age(true, 0, false, false, limit, limit) != 65 ||
        disk_min_age(true, 0, false, false, UINT64_MAX, UINT64_MAX) != 5) return 36;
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
    u64 now = test_time/60;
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
    disk_limit = disk_guard(120);
    full[now%61] = (DiskMinute){now, disk_limit - 4096};
    if (pwrite(disk_log,full,sizeof full,0) != (ssize_t)sizeof full ||
        !disk_quota(4096) || disk_quota(1) || ram_pages.quota != disk_limit) return 37;
    disk_limit = disk_guard(32);
    for (int kind = 0; kind < 4; kind++) {
        memset(full, 0, sizeof full);
        if (kind == 2) full[now%61] = (DiskMinute){now+1,4096};
        if (kind == 3) full[now%61] = (DiskMinute){now,UINT64_MAX};
        if (pwrite(disk_log,full,sizeof full,0) != (ssize_t)sizeof full ||
            (kind == 0 && ftruncate(disk_log,3)) ||
            (kind == 1 && ftruncate(disk_log,sizeof full + 1)) ||
            disk_quota(1) || !ram_pages.exhausted || ram_pages.quota != disk_limit ||
            lseek(disk_log,0,SEEK_END) != (off_t)sizeof full) return 24;
        test_time += 59*60;
        if (disk_quota(1)) return 38;
        test_time += 60;
        if (!disk_quota(4096) || ram_pages.quota != 4096) return 39;
        now = test_time/60;
    }
    memset(full, 0, sizeof full);
    full[now%61] = (DiskMinute){now+61,4096};
    full[(now+2)%61] = (DiskMinute){now+2,8192};
    full[(now-1)%61] = (DiskMinute){now-1,4096};
    if (pwrite(disk_log,full,sizeof full,0) != (ssize_t)sizeof full || !disk_quota(0) ||
        ram_pages.quota != 16384 || !disk_quota(4096) || ram_pages.quota != 20480 ||
        pread(disk_log,full,sizeof full,0) != (ssize_t)sizeof full ||
        full[now%61].minute != now || full[now%61].bytes != 16384 || full[(now+2)%61].bytes) return 25;
    full[(now+1)%61] = (DiskMinute){now+1,disk_limit-20480};
    if (pwrite(disk_log,full,sizeof full,0) != (ssize_t)sizeof full ||
        disk_quota(1) || ram_pages.quota != disk_limit) return 40;
    test_time += 60*60;
    if (!disk_quota(1) || ram_pages.quota != 1) return 41;
    now = test_time/60;
    memset(full, 0, sizeof full);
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
