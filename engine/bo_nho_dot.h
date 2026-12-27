#include "ram_dot.h"
#include <sys/file.h>
#include <sys/stat.h>

RamWave ram_wave;
static char wave_path[1280];
static u64 wave_key;
static _Atomic bool wave_ready;
void ram_program(const char *root, u64 key) {
    if (strlen(root) > 1200 || atomic_load(&wave_ready)) return;
    char dir[1240];
    snprintf(dir, sizeof dir, "%s/.vigil", root);
    mkdir(dir, 0700);
    snprintf(wave_path, sizeof wave_path, "%s/dot.%016llx", dir, (unsigned long long)key);
    wave_key = key;
    atomic_store(&wave_ready, true);
}
static u64 wave_history(u64 total, u64 peak) {
    int fd = open(wave_path, O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK, 0600);
    if (fd < 0) return 0;
    struct stat st;
    u64 r[3], saved = 0;
    if (!flock(fd, LOCK_EX | LOCK_NB) && !fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_nlink == 1) {
        if (st.st_size == (off_t)sizeof r && pread(fd, r, sizeof r, 0) == (ssize_t)sizeof r &&
            wave_valid(wave_key, total, r)) saved = r[1];
        if (peak > saved && peak <= total) {
            r[0] = wave_key;
            r[1] = peak;
            r[2] = wave_check(wave_key, peak);
            if (pwrite(fd, r, sizeof r, 0) == (ssize_t)sizeof r && !ftruncate(fd, sizeof r)) saved = peak;
        }
    }
    close(fd);
    return saved;
}
static bool wave_read(int fd, char *buf, size_t size) {
    ssize_t n = fd < 0 ? -1 : pread(fd, buf, size - 1, 0);
    if (n <= 0) return false;
    buf[n] = 0;
    return true;
}
static u64 wave_faults(int fd, u64 last) {
    char buf[1024];
    if (!wave_read(fd, buf, sizeof buf)) return last;
    return wave_majflt(buf, last);
}
static u64 wave_diff(u64 a, u64 b) { return a > b ? a - b : 0; }
static void wave_tick(const RamInfo *s, i64 t, bool stats) {
    static int vm = -2, main_fd = -2, disk = -2, io = -2, worker_io = -2, status = -2;
    static i64 last, report, until, save_at, started_at;
    static u64 old_in, old_out, old_fault, old_main, old_disk, old_io, old_worker, prev_avail, saved;
    static u64 si, so, main_sum, disk_sum, prev_gpu;
    static bool have_vm, attempted, first_session;
    static WaveWindow w;
    bool prepare = opt_on(OPT_MEM_PREPARE);
    if (last && t - last < 200 && t - report < 1000) return;
    if (vm == -2) vm = open("/proc/vmstat", O_RDONLY | O_CLOEXEC);
    if (stats && main_fd == -2) {
        char name[80];
        snprintf(name, sizeof name, "/proc/self/task/%d/stat", getpid());
        main_fd = open(name, O_RDONLY | O_CLOEXEC);
    }
    if (disk == -2 && ram_wave.disk_tid) {
        char name[80];
        snprintf(name, sizeof name, "/proc/self/task/%d/stat", (int)ram_wave.disk_tid);
        disk = open(name, O_RDONLY | O_CLOEXEC);
        snprintf(name, sizeof name, "/proc/self/task/%d/io", (int)ram_wave.disk_tid);
        worker_io = open(name, O_RDONLY | O_CLOEXEC);
        old_disk = wave_faults(disk, 0);
    }
    char buf[8192];
    u64 in = 0, out = 0;
    bool valid = false;
    if (wave_read(vm, buf, sizeof buf)) {
        char *a = strstr(buf, "pswpin "), *b = strstr(buf, "pswpout ");
        if (a && b) {
            u64 x = strtoull(a + 7, NULL, 10), y = strtoull(b + 8, NULL, 10);
            if (have_vm) { in = wave_diff(x, old_in); out = wave_diff(y, old_out); }
            old_in = x; old_out = y; valid = true;
        }
    }
    have_vm = valid;
    u64 main_now = wave_faults(main_fd, old_main), disk_now = wave_faults(disk, old_disk);
    if (last) {
        si += in; so += out;
        main_sum += wave_diff(main_now, old_main);
        disk_sum += wave_diff(disk_now, old_disk);
        ram_wave.loss = wave_loss(prev_avail, s->avail, t - last);
        u64 faults = wave_diff(wave_diff(s->majflt, old_fault), wave_diff(disk_now, old_disk));
        if (wave_busy(s->total, page(), t - last, faults, in, out))
            until = t + 1000;
    } else report = t;
    prev_avail = s->avail;
    old_main = main_now; old_disk = disk_now; old_fault = s->majflt; last = t;
    ram_wave.busy = t < until;
    if (ram_wave.busy) ram_wave.quiet = false;
    if (prepare) {
        if (!started_at) started_at = t;
        if (status == -2) status = open("/proc/self/status", O_RDONLY | O_CLOEXEC);
        if (wave_read(status, buf, sizeof buf)) {
            RamInfo r = *s;
            r.anon = field(buf, "RssAnon") << 10;
            r.file = (field(buf, "RssFile") + field(buf, "RssShmem")) << 10;
            u64 used = ram_cpu(&r) + ram_gpu();
            if (used && used <= s->total) wave_sample(&w, t, used);
        }
        if (atomic_load(&wave_ready) && t >= save_at && (!attempted || w.peak > saved)) {
            saved = wave_history(s->total, attempted ? w.peak : 0);
            if (!attempted) first_session = !saved;
            attempted = true;
            save_at = t + 3000;
        }
        if (saved > w.peak) w.peak = saved;
        u64 goal = wave_goal(s->total, w.peak);
        if (first_session && t - started_at < 15000 && goal < s->total / 8) goal = s->total / 8;
        ram_wave.target = goal;
    }
    if (t - report < 1000) return;
    if (prepare || opt_on(OPT_MEM_PROTECT)) {
        if (io == -2) io = open("/proc/self/io", O_RDONLY | O_CLOEXEC);
        bool ok = wave_read(io, buf, sizeof buf);
        u64 bytes = ok ? field(buf, "read_bytes") + field(buf, "write_bytes") : 0;
        u64 worker = wave_read(worker_io, buf, sizeof buf) ?
            field(buf, "read_bytes") + field(buf, "write_bytes") : ram_pages.writes;
        u64 external = wave_diff(wave_diff(bytes, old_io), wave_diff(worker, old_worker));
        old_worker = worker;
        u64 gpu = atomic_exchange(&ram_wave.gpu_ns, 0);
        u64 allocated = prepare ? ram_gpu() : 0;
        int blocked = external >= s->total / 128 ? WAVE_IO :
            wave_diff(allocated, prev_gpu) >= s->total / 256 || gpu >= (u64)(t - report) * 500000 ? WAVE_GPU : WAVE_OK;
        ram_wave.blocked = blocked;
        ram_wave.quiet = !ram_wave.busy && !blocked;
        prev_gpu = allocated;
        old_io = bytes;
    }
    if (stats) {
        double mb = 1048576.;
        static const char *const reasons[] = {"ok","io","gpu","quota","age","empty","target","wait"};
        bool urgent = wave_urgent(s->total, s->avail, ram_room(s), ram_pressure());
        int reason = ram_pages.exhausted ? WAVE_QUOTA : atomic_exchange(&ram_wave.reason, WAVE_OK);
        double rate = atomic_exchange(&ram_wave.moved, 0) / mb * 1000 / (t - report);
        fprintf(stderr, "dot/s main=%llu odia=%llu si=%.2fMB so=%.2fMB vm=%d ram=%llu zram=%llu target=%.1fMB avail=%.1fMB moved=%.1fMB/s loss=%.1fMB/s state=%s reason=%s\n",
            (unsigned long long)main_sum, (unsigned long long)disk_sum, si * page()/mb, so * page()/mb, valid,
            (unsigned long long)atomic_exchange(&ram_wave.from_ram, 0),
            (unsigned long long)atomic_exchange(&ram_wave.from_swap, 0), ram_wave.target/mb, s->avail/mb,
            rate, ram_wave.loss/mb, urgent ? "gap" : ram_wave.busy ? "dot" : ram_wave.quiet ? "yen" : "load",
            reasons[reason]);
    }
    report = t;
    si = so = main_sum = disk_sum = 0;
}
