// Lưu khối mã đã dịch ra đĩa. jit.c gọi, luôn trong lúc giữ khóa của nó.
#pragma once
#include "vg.h"

typedef struct { u64 at; u32 len, pad; } CacheSpan;          // đoạn byte x86 mà bộ dịch đã đọc khi dựng khối (kể cả phần nhìn trước để xét cờ)
typedef struct { u32 at, to; } CacheFix;                      // lệnh ARM ở byte `at` của khối nhảy tới đoạn dùng chung ở byte `to` của dải mã
typedef struct { u64 rip; u32 at, site, loop, pad; u64 cell; } CacheLink; // chỗ nối sang khối khác, tính từ đầu khối. cell: đích lấy từ ô nhớ này (bảng nhập), phải đọc lại
typedef struct {
    u64 rip;
    const u8 *code; u32 bytes, slots, nslot;                  // từ ngay sau đầu khối tới hết bảng Slot
    const CacheSpan *span; const CacheFix *fix; const CacheLink *link;
    u16 nspan, nfix, nlink, tso;
} Cached;
void cache_start(u64 options);                                // options: băm của mọi lựa chọn làm mã sinh ra khác đi
bool cache_find(u64 rip, bool tso, bool (*readable)(u64), Cached *out); // chỉ trả về khối mà mọi byte x86 đang nằm trong bộ nhớ khớp với lúc dịch
void cache_add(const Cached *c);
u64 cache_hash(u64 h, const void *p, size_t n);
extern _Atomic u64 cache_hits, cache_saved;
