// Sổ 61 ngăn tương thích bản cũ. Cộng phút hiện tại và 59 phút trước.
typedef struct { u64 minute, bytes; } DiskMinute;
static void disk_account(u64 sum, bool blocked) {
    if (!opt_on(OPT_MEM_QUOTA) && !opt_on(OPT_MEM_WASTE)) return;
    atomic_store(&ram_pages.quota, sum);
    if (!atomic_exchange(&ram_pages.exhausted, blocked) && blocked)
        fprintf(stderr, "mem.odia: hết hạn mức ghi quota=%.3f/%.0f MB\n", sum / 1048576., disk_limit / 1048576.);
}
static bool disk_busy, disk_quota_blocked;
static void disk_unlock(void) {
    while (flock(disk_log, LOCK_UN) < 0 && errno == EINTR) {}
}
// Giữ khóa qua lần ghi thật để nhiều tiến trình không cùng tiêu phần trống cuối.
static bool disk_charge_locked(u64 n) {
    DiskMinute m[61] = { 0 }; u64 sum = 0; struct statvfs v;
    time_t current = time(NULL);
    if (current < 0) return false;
    const u64 now = (u64)current / 60;
    if (n) {
        u64 reserve = (disk_buffered ? 2ull : 3ull) << 30;
        if (n > UINT64_MAX - reserve || fstatvfs(disk_fd, &v) || !v.f_frsize) return false;
        u64 need = reserve + n;
        if (v.f_bavail < need / v.f_frsize + (need % v.f_frsize != 0)) return false;
    }
    struct stat st;
    if (fstat(disk_log, &st)) return false;
    bool broken = st.st_size && st.st_size != (off_t)sizeof m;
    if (!broken && st.st_size && pread(disk_log, m, sizeof m, 0) != (ssize_t)sizeof m) return false;
    u64 future = 0;
    for (unsigned i = 0; i < 61 && !broken; i++) {
        if (!m[i].bytes) continue;
        if (m[i].minute % 61 != i || m[i].bytes > UINT64_MAX / 64) {
            broken = true;
        } else if (m[i].minute > now) {
            future += m[i].bytes;
            m[i] = (DiskMinute){0};
        } else if (now - m[i].minute < 60) sum += m[i].bytes;
    }
    DiskMinute *k = &m[now % 61];
    if (k->minute != now) *k = (DiskMinute){now, 0};
    // Gộp cả ngăn trùng chỉ số khi đồng hồ lùi đúng bội số 61 phút.
    if (broken || future > UINT64_MAX / 64 - k->bytes) {
        memset(m, 0, sizeof m);
        sum = disk_limit == UINT64_MAX ? disk_guard(120) : disk_limit;
        *k = (DiskMinute){now, sum};
        broken = true;
    } else {
        k->bytes += future;
        sum += future;
    }
    bool allowed = !n || (sum < disk_limit && n <= disk_limit - sum && n <= UINT64_MAX / 64 - k->bytes);
    if (allowed) { k->bytes += n; sum += n; }
    // Kể cả khi chỉ xem hoặc đã hết hạn mức, phải lưu mốc mới để nó tự hết hạn.
    if (broken || future || (allowed && n)) {
        if (pwrite(disk_log, m, sizeof m, 0) != (ssize_t)sizeof m) return false;
        if (st.st_size > (off_t)sizeof m && ftruncate(disk_log, sizeof m)) return false;
    }
    disk_quota_blocked = !allowed || sum >= disk_limit;
    disk_account(sum, !allowed || sum >= disk_limit ||
        (!n && ram_pages.exhausted && ram_pages.quota == sum));
    return allowed;
}
static bool disk_reserve(u64 n) {
    disk_busy = false;
    disk_quota_blocked = false;
    if (flock(disk_log, LOCK_EX | LOCK_NB)) {
        disk_busy = errno == EWOULDBLOCK || errno == EINTR;
        return false;
    }
    if (disk_charge_locked(n)) return true;
    disk_unlock();
    return false;
}
static bool disk_quota(u64 n) {
    if (!disk_reserve(n)) return false;
    disk_unlock();
    return true;
}
// Ô trống mới dùng lại có thể còn dữ liệu lần trước. Đục lỗ trước khi bỏ qua trang 0.
static u32 disk_batch;
static bool disk_dirty[DISK_SLOTS];
static bool disk_store(int slot, const u8 *copy) {
    disk_busy = false;
    off_t offset = (off_t)slot * DISK_CHUNK;
    if (!disk_buffered) {
        disk_take(DISK_CHUNK);
        u64 start = disk_clock();
        if (!disk_reserve(DISK_CHUNK)) return false;
        ssize_t wrote = pwrite(disk_fd, copy, DISK_CHUNK, offset);
        disk_unlock();
        if (wrote != DISK_CHUNK) return false;
        disk_latency(start,DISK_CHUNK);
        atomic_fetch_add(&disk_wrote, DISK_CHUNK);
        atomic_fetch_add(&ram_pages.writes, DISK_CHUNK);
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
    if (bytes && !disk_reserve(bytes)) return false;
    if (bytes < DISK_CHUNK && disk_dirty[slot] &&
        fallocate(disk_fd, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, offset, DISK_CHUNK)) goto failed;
    disk_dirty[slot] = true;
    for (u64 i = 0; i < DISK_CHUNK;) {
        if (!data[i/hp]) { i += hp; continue; }
        u64 start = i;
        do { i += hp; } while (i < DISK_CHUNK && data[i/hp]);
        if (pwrite(disk_fd, copy + start, i - start, offset + start) != (ssize_t)(i - start)) goto failed;
    }
    if (bytes) disk_unlock();
    disk_latency(began,bytes);
    atomic_fetch_add(&disk_wrote, bytes);
    atomic_fetch_add(&ram_pages.writes, bytes);
    disk_batch++;
    return true;
failed:
    if (bytes) disk_unlock();
    return false;
}
