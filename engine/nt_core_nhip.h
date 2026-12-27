// Cửa sổ trượt theo lần thấy trang tệp được ánh xạ lại, không theo số trang.
typedef struct { u32 when[3], count; } DiskReads;
static bool disk_repeat(DiskReads *r, u32 now) {
    bool hot = r->count >= 3 && now - r->when[r->count % 3] <= 30;
    r->when[r->count++ % 3] = now;
    return hot;
}
static bool disk_stable(u32 out, u32 per, u32 age, bool pushing) {
    return age >= 2 && (out >= per * 3 / 4 || (pushing && age >= 3));
}
static bool disk_changed(u32 dirty, u32 per, bool pushing) {
    return dirty >= per / (pushing ? 4 : 2);
}
static u32 disk_age_bucket(u32 age) {
    return age < 5 ? 0 : age < 30 ? 1 : 2;
}
static u32 disk_min_age(bool enabled, int pressure, bool slight, bool churn, u64 used, u64 limit) {
    if (!enabled || pressure >= 2) return 0;
    u32 seconds = slight ? 10 : 5;
    if (churn) seconds += 20;
    if (limit && limit != UINT64_MAX && used > limit / 2) {
        // Tăng tuyến tính thêm tối đa một phút trong nửa sau hạn mức.
        seconds += used >= limit ? 60 : (u32)(60.0 * (used - limit / 2) / (limit - limit / 2));
    }
    return seconds;
}
// Ngân sách byte trong khoảng vừa qua, không tích lũy quá một giây.
static u64 disk_budget(u64 ms, u64 growth, u64 loss, bool rendering) {
    if (!ms) return 0;
    u64 rate = (64ull << 20) + growth * 1000 / ms;
    if (!rendering || loss * 1000 / ms >= (128ull << 20) || rate > (256ull << 20))
        rate = 256ull << 20;
    return rate * (ms > 1000 ? 1000 : ms) / 1000;
}
