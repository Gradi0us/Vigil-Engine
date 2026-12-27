// Lưu khối mã đã dịch ra đĩa. jit.c gọi, luôn trong lúc giữ khóa của nó.
#pragma once
#include "vg.h"

// Khóa theo lượt dịch, không lấy lại khi tra từng trang.
void vm_jit_pin(bool enter);
bool vm_jit_try_pin(void);
int vm_jit_page(u64 at);
u64 *pe_jit_sealed(u64 at);
u32 pe_jit_prot(u64 at);
void vm_jit_forget(void);
extern bool jit_pinned;
typedef struct { u64 at; u32 len, pad; } CacheSpan;          // đoạn byte x86 mà bộ dịch đã đọc khi dựng khối (kể cả phần nhìn trước để xét cờ)
enum { FIX_IN = 1 << 30 };                                     // `to` là chỗ trong chính khối: lệnh trỏ từ đường chính sang phần nguội hay ngược lại (cpu.tach)
#define FIX_CELL (1u << 31)                                   // `to` là số thứ tự chỗ nối: 8 byte ở `at` là đích đọc từ ô nhớ của nó
typedef struct { u32 at, to; } CacheFix;                      // lệnh ARM ở byte `at` của khối nhảy tới đoạn dùng chung ở byte `to` của dải mã
typedef struct { u64 rip; u32 at, site, loop, pad; u64 cell; } CacheLink; // chỗ nối sang khối khác, tính từ đầu khối. cell: đích lấy từ ô nhớ này (bảng nhập), phải đọc lại
typedef struct {
    u64 rip;
    int fd; u32 offset; // vị trí mã đã kiểm trong tệp
    const u8 *code, *cold; u32 hot;                           // cpu.tach: `hot` byte đầu ở code, phần còn lại ở cold khi ghi; khi đọc thì liền nhau. hot = 0: tất cả ở code
    u32 bytes, slots, nslot;                  // từ ngay sau đầu khối tới hết bảng Slot
    const CacheSpan *span; const CacheFix *fix; const CacheLink *link;
    u16 nspan, nfix, nlink, tso;
    u32 odd;                                                  // số lệnh đọc ghi lệch hàng mà bộ dịch đã biết lúc dựng khối
} Cached;
void cache_start(u64 options);                                // options: băm của mọi lựa chọn làm mã sinh ra khác đi
bool cache_find(u64 rip, u32 tso, bool (*readable)(u64), Cached *out); // chỉ trả về khối mà mọi byte x86 đang nằm trong bộ nhớ khớp với lúc dịch
void cache_add(const Cached *c);
void cache_odd(u64 rip);                                      // lệnh ở rip hay đọc ghi lệch hàng: nhớ cho lần chạy sau
void jit_odd(u64 rip);                                        // jit.c: nghe lại những chỗ đã nhớ, lúc mở tệp
u64 cache_hash(u64 h, const void *p, size_t n);
extern _Atomic u64 cache_hits, cache_saved;
