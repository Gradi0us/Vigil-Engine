// mem.odia: phần nguội của chương trình đi từ zram xuống ổ đĩa.
// zram nằm trong RAM: trang bị đẩy ra đó vẫn tốn chừng nửa chỗ. Ô 2 MB nào máy đã tự đẩy gần hết ra swap thì là ô nguội thật: ghi nó vào một tệp rồi đặt ánh xạ riêng
// của tệp ngay tại chỗ. Chương trình thấy y nguyên: đọc thì lấy từ tệp, ghi thì tự tách bản. Không dừng luồng nào: chỉ khóa ghi đúng ô ấy trong lúc so lại và đổi ánh xạ
// (dưới 1 ms), ai ghi vào thì vm_split_wait() giữ tới khi xong. Chỉ đụng vùng VirtualAlloc đọc ghi thường; mọi chỗ bỏ hay trả trang đã biết đường xử lý nhờ Region.filed.
// Ổ của điện thoại có hạn ghi: tối đa 16 GB mỗi giờ (cộng qua các lần chạy; một lần mở game nặng ghi chừng 2,5 GB), luôn chừa 3 GB trống cho người dùng.
enum { DISK_CHUNK = 2 << 20, DISK_SLOTS = 4096 };
#define DISK_HOUR (16ull << 30)
typedef struct { u64 at; u32 since, wait; } DiskSlot;           // at 0: trống. since, wait: giây; ô bị ghi lại thì lần sau phải nguội lâu hơn
static DiskSlot disk_slot[DISK_SLOTS]; static u32 disk_top;      // giữ vm_mu
static int disk_fd = -1, disk_log = -1; static u32 disk_max;
static _Atomic u64 disk_wrote, disk_back; static bool disk_try;  // disk_try: để thử, không đợi máy thiếu RAM

static void disk_forget(u64 a, u64 e) { // giữ vm_mu. Bỏ một phần ô thì phần kia vẫn đang nằm trên tệp: chưa cho dùng lại chỗ
    u32 top = 0;
    for (u32 i = 0; i < disk_top; i++) { DiskSlot *s = &disk_slot[i]; if (s->at && s->at >= a && s->at + DISK_CHUNK <= e) { s->at = 0; ram_note(LOG_ODIA, -(i64)DISK_CHUNK); } if (s->at) top = i + 1; }
    disk_top = top;
}
static u32 disk_sec(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u32)t.tv_sec; }
// Sổ ghi 61 phút gần nhất, dùng chung giữa các lần chạy
typedef struct { u64 minute, bytes; } DiskMinute;
static bool disk_quota(u64 n) {
    DiskMinute m[61] = { 0 }; const u64 now = (u64)time(NULL) / 60; u64 sum = 0; bool ok = false; struct statvfs v;
    if (fstatvfs(disk_fd, &v) || (u64)v.f_bavail * v.f_frsize < (3ull << 30) + n || flock(disk_log, LOCK_EX | LOCK_NB)) return false;
    if (pread(disk_log, m, sizeof m, 0) < 0) goto out;
    for (int i = 0; i < 61; i++) { if (m[i].minute > now || m[i].bytes > DISK_HOUR) m[i] = (DiskMinute){ 0 }; if (now - m[i].minute <= 60) sum += m[i].bytes; }
    if (sum + n > DISK_HOUR) goto out;
    DiskMinute *k = &m[now % 61]; if (k->minute != now) *k = (DiskMinute){ now, 0 };
    k->bytes += n; ok = pwrite(disk_log, m, sizeof m, 0) == (ssize_t)sizeof m;
out: flock(disk_log, LOCK_UN); return ok;
}
static Region *disk_fit(u64 at) { // giữ vm_mu. Cả ô nằm trong một vùng VirtualAlloc, mọi trang đều đọc ghi thường
    Region *r = region_at(at); if (!r || r->type != MEM_PRIVATE || at < r->base || at + DISK_CHUNK > r->base + r->size) return NULL;
    for (u64 i = (at - r->base) / PG, e = i + DISK_CHUNK / PG; i < e; i++) if (r->pg[i] != PAGE_READWRITE) return NULL;
    for (u32 i = 0; i < offer_n; i++) if (offers[i].at < at + DISK_CHUNK && offers[i].end > at) return NULL; // chương trình đã nói bỏ: để hàm dọn lo
    return r;
}
static bool disk_cold(int map, u64 at) {
    u64 e[DISK_CHUNK / 4096]; const u64 hp = host_page(), n = DISK_CHUNK / hp; u32 out = 0;
    if (pread(map, e, n * 8, (off_t)(at / hp * 8)) != (ssize_t)(n * 8)) return false;
    for (u64 i = 0; i < n; i++) out += disk_try ? e[i] >> 62 != 0 : e[i] >> 62 & 1;
    return out >= n * 3 / 4;
}
// Một ô. 1: đã xuống ổ, 0: bỏ qua, -1: hết chỗ hoặc hết hạn mức
static int disk_move(u64 at, u8 *copy) {
    struct iovec to = { copy, DISK_CHUNK }, from = { (void *)at, DISK_CHUNK }; int slot = -1, old = -1; const u32 t = disk_sec();
    LOCK(vm_mu); bool fit = disk_fit(at) != NULL;
    for (u32 i = 0; i < disk_max && fit; i++) { if (!disk_slot[i].at) { if (slot < 0) slot = (int)i; if (i >= disk_top) break; } else if (disk_slot[i].at == at) old = (int)i; }
    const u32 wait = old < 0 ? 0 : disk_slot[old].wait; if (old >= 0 && t - disk_slot[old].since < wait) fit = false;
    UNLOCK(vm_mu);
    if (!fit) return 0;
    if (slot < 0) return -1;
    if (syscall(SYS_process_vm_readv, getpid(), &to, 1, &from, 1, 0) != DISK_CHUNK) return 0; // không đọc thẳng: vùng có thể vừa bị trả
    const bool blank = !copy[0] && !memcmp(copy, copy + 1, DISK_CHUNK - 1);
    if (!blank) { if (!disk_quota(DISK_CHUNK) || pwrite(disk_fd, copy, DISK_CHUNK, (off_t)slot * DISK_CHUNK) != DISK_CHUNK) return -1; atomic_fetch_add(&disk_wrote, DISK_CHUNK); }
    int done = 0; LOCK(vm_mu); Region *r = disk_fit(at);
    if (r) {
        atomic_store(&split_lo, at); atomic_store(&split_hi, at + DISK_CHUNK); atomic_fetch_add(&split_turn, 1);
        if (!mprotect((void *)at, DISK_CHUNK, PROT_READ) && !memcmp((void *)at, copy, DISK_CHUNK)) {
            if (blank) { drop_pages(r, at, at + DISK_CHUNK); done = 1; }
            else if (mmap((void *)at, DISK_CHUNK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_FIXED | MAP_NORESERVE, disk_fd, (off_t)slot * DISK_CHUNK) != MAP_FAILED) {
                span_forget(at, at + DISK_CHUNK); // cũng trả ngăn cũ của chính ô này
                ram_note(LOG_ODIA, DISK_CHUNK);
                disk_slot[slot] = (DiskSlot){ at, t, disk_try ? 0 : old < 0 ? 30 : wait < 600 ? wait * 2 : wait }; if (disk_top <= (u32)slot) disk_top = (u32)slot + 1;
                r->filed = true; done = 1; if (old >= 0) atomic_fetch_add(&disk_back, 1);
            }
        }
        region_apply(r, (at - r->base) / PG, DISK_CHUNK / PG);
        atomic_store(&split_hi, 0); atomic_store(&split_lo, 0);
    }
    UNLOCK(vm_mu); if (done) opt_count(OPT_MEM_DISK, DISK_CHUNK); return done;
}
static u64 disk_next(u64 at) { // ô đáng xem kế tiếp từ at, 0 là hết
    LOCK(vm_mu); u64 best = 0;
    for (;;) {
        Region *r = region_at(at); if (!r) { int i = region_pos(at) + 1; if (i < region_n) r = regions[i]; }
        if (!r) break;
        u64 a = round_up(at > r->base ? at : r->base, DISK_CHUNK); if (r->type == MEM_PRIVATE && a + DISK_CHUNK <= r->base + r->size) { best = a; break; }
        at = r->base + r->size;
    }
    UNLOCK(vm_mu); return best;
}
static void *disk_main(void *unused UNUSED) {
    sigset_t all; sigfillset(&all); sigdelset(&all, SIGSEGV); sigdelset(&all, SIGBUS); pthread_sigmask(SIG_BLOCK, &all, NULL);
    extern void role_background(void) __attribute__((weak)); if (role_background) role_background();
    prctl(PR_SET_NAME, "vg-odia"); if (nice(5) == -1) { }
    char p[600]; int map = open("/proc/self/pagemap", O_RDONLY | O_CLOEXEC); u8 *copy = MAP_FAILED; RamInfo m;
    if (map < 0) return NULL;
    while (!disk_try) { ram_info(&m); if (opt_on(OPT_MEM_DISK) && m.swap > 256ull << 20) break; sleep(2); }
    snprintf(p, sizeof p, "%s/.vigil", vg_root); mkdir(p, 0700);
    snprintf(p, sizeof p, "%s/.vigil/odia.%d", vg_root, getpid()); unlink(p);
    disk_fd = open(p, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC | O_DIRECT, 0600); if (disk_fd < 0) disk_fd = open(p, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    unlink(p); // tiến trình chết kiểu gì thì tệp cũng tự mất
    snprintf(p, sizeof p, "%s/.vigil/odia.gio", vg_root); disk_log = open(p, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    const char *cap = getenv("VIGIL_ODIA_MB"); u64 mb = cap && *cap ? strtoull(cap, NULL, 10) : 8192; disk_max = mb / 2 < DISK_SLOTS ? (u32)(mb / 2) : DISK_SLOTS;
    if (disk_fd >= 0 && disk_log >= 0) copy = mmap(NULL, DISK_CHUNK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (copy == MAP_FAILED) { log_api("mem.odia: không mở được tệp trong %s/.vigil", vg_root); return NULL; }
    for (u32 rest = 250;;) {
        ram_info(&m); u32 got = 0; bool full = false;
        if (opt_on(OPT_MEM_DISK) && (disk_try || m.avail < m.total / 2)) for (u64 at = 0x10000; (at = disk_next(at)) && !full && opt_on(OPT_MEM_DISK); at += DISK_CHUNK)
            if (disk_cold(map, at)) { int k = disk_move(at, copy); full = k < 0; if (k > 0) { got++; usleep(disk_try ? 200 : m.avail < m.total / 4 ? 3000 : 20000); if (!(got & 63)) ram_info(&m); } }
        rest = full ? 10000 : got ? 250 : rest < 8000 ? rest * 2 : rest; usleep((disk_try ? 5 : rest) * 1000);
    }
    return NULL;
}
static void disk_start(void) {
    const char *t = getenv("VIGIL_ODIA_THU"); disk_try = t && *t == '1'; pthread_t h; pthread_attr_t a; opt_unit(OPT_MEM_DISK, "byte");
    pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 256 << 10); pthread_create(&h, &a, disk_main, NULL); pthread_attr_destroy(&a);
}
