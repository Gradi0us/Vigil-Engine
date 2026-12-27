#pragma once

// Mỗi mức chứa đủ các lớp. at[] của ảnh gốc tính theo một lớp.
static inline u64 stream_stride(const u64 *at, u64 one, u32 levels, u32 m) {
    return (m + 1 < levels ? at[m + 1] : one) - at[m];
}
static inline bool stream_split(bool disk, bool cold, bool volume, u32 levels, u64 bytes) {
    return !disk && !cold && !volume && levels > 1 && levels <= 16 && bytes >= 65536;
}
static inline bool stream_scratch(u64 width, u32 *plain, u32 *raw) {
    // BC6 mở thành 128 byte/khối. Nguồn UINT có thể rộng bằng cả ảnh.
    u64 a = ((width + 3) / 4) * 128, b = width * 16;
    if (!width || a > *plain || b > *raw) return false;
    if (a < (2u << 20)) a = 2u << 20;
    if (b < (1u << 19)) b = 1u << 19;
    a = (a + 255) & ~255ull;
    if (a > *plain || b > *raw || (a == *plain && b == *raw)) return false;
    *plain = (u32)a;
    *raw = (u32)b;
    return true;
}
