// Sổ 61 ngăn tương thích bản cũ. Cộng phút hiện tại và 59 phút trước.
typedef struct { u64 minute, bytes; } DiskMinute;
static void disk_account(u64 sum, bool blocked) {
    if (!opt_on(OPT_MEM_QUOTA)) return;
    atomic_store(&ram_pages.quota, sum);
    if (!atomic_exchange(&ram_pages.exhausted, blocked) && blocked)
        fprintf(stderr, "mem.odia: hết hạn mức ghi quota=%.3f/%.0f MB\n", sum / 1048576., disk_limit / 1048576.);
}
static bool disk_quota(u64 n) {
    DiskMinute m[61] = { 0 }; const u64 now = (u64)time(NULL) / 60; u64 sum = 0; bool ok = false; struct statvfs v;
    if (n && (fstatvfs(disk_fd, &v) || (u64)v.f_bavail * v.f_frsize < ((disk_buffered ? 2ull : 3ull) << 30) + n)) return false;
    if (flock(disk_log, LOCK_EX | LOCK_NB)) return false;
    if (pread(disk_log, m, sizeof m, 0) < 0) goto out;
    for (int i = 0; i < 61; i++) { if (m[i].minute > now || m[i].bytes > UINT64_MAX / 64) m[i] = (DiskMinute){ 0 }; if (now - m[i].minute < 60) sum += m[i].bytes; }
    if (!n || sum + n > disk_limit) {
        disk_account(sum, sum + n > disk_limit || sum >= disk_limit ||
            (!n && ram_pages.exhausted && ram_pages.quota == sum));
        ok = !n;
        goto out;
    }
    DiskMinute *k = &m[now % 61]; if (k->minute != now) *k = (DiskMinute){ now, 0 };
    k->bytes += n; ok = pwrite(disk_log, m, sizeof m, 0) == (ssize_t)sizeof m;
    if (ok) disk_account(sum + n, sum + n == disk_limit);
out: flock(disk_log, LOCK_UN); return ok;
}
// Ô trống mới dùng lại có thể còn dữ liệu lần trước. Đục lỗ trước khi bỏ qua trang 0.
static u32 disk_batch;
static bool disk_store(int slot, const u8 *copy) {
    off_t offset = (off_t)slot * DISK_CHUNK;
    if (!disk_buffered) {
        disk_take(DISK_CHUNK);
        u64 start = disk_clock();
        if (!disk_quota(DISK_CHUNK) || pwrite(disk_fd, copy, DISK_CHUNK, offset) != DISK_CHUNK) return false;
        disk_latency(start,DISK_CHUNK);
        atomic_fetch_add(&disk_wrote, DISK_CHUNK);
        return true;
    }
    const u64 hp = 4096; // Trang Windows, kể cả khi trang máy lớn hơn.
    u8 data[DISK_CHUNK / 4096];
    u64 bytes = 0;
    for (u64 i = 0; i < DISK_CHUNK; i += hp) {
        data[i/hp] = copy[i] || memcmp(copy + i, copy + i + 1, hp - 1);
        if (data[i/hp]) bytes += hp;
    }
    disk_take(bytes);
    u64 began = disk_clock();
    if (bytes && !disk_quota(bytes)) return false;
    static bool dirty[DISK_SLOTS];
    if (bytes < DISK_CHUNK && dirty[slot] &&
        fallocate(disk_fd, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, offset, DISK_CHUNK)) return false;
    dirty[slot] = true;
    for (u64 i = 0; i < DISK_CHUNK;) {
        if (!data[i/hp]) { i += hp; continue; }
        u64 start = i;
        do { i += hp; } while (i < DISK_CHUNK && data[i/hp]);
        if (pwrite(disk_fd, copy + start, i - start, offset + start) != (ssize_t)(i - start)) return false;
    }
    disk_latency(began,bytes);
    atomic_fetch_add(&disk_wrote, bytes);
    atomic_fetch_add(&ram_pages.writes, bytes);
    disk_batch++;
    return true;
}
