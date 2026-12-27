// Chỉ vg-odia lấy token. Không can thiệp lỗi trang hoặc đường đọc của game.
typedef struct { u64 at; double tokens; } DiskBucket;
static DiskBucket disk_bucket;
static int disk_speed;
static bool disk_fast;
static u64 disk_limit = 32ull << 30;
static double disk_ns_mb;
static u64 disk_loss;
static u64 disk_clock(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC,&ts);
    return (u64)ts.tv_sec * 1000000000 + ts.tv_nsec;
}
static u64 disk_guard(int gb) {
    if (gb == -1) return UINT64_MAX;
    return (u64)(gb == 16 || gb == 64 || gb == 120 ? gb : 32) << 30;
}
static int disk_rate(int speed, double ns_mb, u64 loss) {
    if (speed) return speed;
    double rate = ns_mb > 0 ? 750000000. / ns_mb : 128;
    if (loss > 64ull << 20) rate *= 1.5;
    return rate < 32 ? 32 : rate > 256 ? 256 : (int)rate;
}
static u64 disk_delay(DiskBucket *bucket, int rate, u64 bytes, u64 now) {
    if (rate <= 0 || !bytes) return 0;
    double per_ns = rate * 1048576. / 1e9;
    double burst = per_ns * 50000000.;
    if (burst < DISK_CHUNK) burst = DISK_CHUNK;
    if (bucket->at) bucket->tokens += (now - bucket->at) * per_ns;
    else bucket->tokens = burst;
    bucket->at = now;
    if (bucket->tokens > burst) bucket->tokens = burst;
    if (bucket->tokens < bytes) return (u64)((bytes - bucket->tokens) / per_ns) + 1;
    bucket->tokens -= bytes;
    return 0;
}
static void disk_take(u64 bytes) {
    // Khi dọn liên tục, pwrite trực tiếp hoặc từng đợt fdatasync
    // tự giới hạn theo ổ. Vẫn giữ trần do người dùng đặt.
    if (disk_fast && !disk_speed) return;
    int rate = disk_rate(disk_speed,disk_ns_mb,disk_loss);
    u64 wait;
    while ((wait = disk_delay(&disk_bucket,rate,bytes,disk_clock()))) {
        struct timespec ts = {wait / 1000000000, wait % 1000000000};
        nanosleep(&ts,NULL);
    }
}
static void disk_latency(u64 start, u64 bytes) {
    if (!bytes) return;
    double cost = (disk_clock()-start)*1048576./bytes;
    disk_ns_mb = disk_ns_mb ? (disk_ns_mb*7+cost)/8 : cost;
}
