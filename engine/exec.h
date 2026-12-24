// Đọc ghi bộ nhớ khách và đặt cờ, dùng chung cho interp.c và x87.c.
#pragma once
#include "vg.h"
void native_call(Cpu *c, u32 index); // run.c

// ---------------------------------------------------------------- bộ nhớ

typedef volatile u16 __attribute__((aligned(1), may_alias)) M16;
typedef volatile u32 __attribute__((aligned(1), may_alias)) M32;
typedef volatile u64 __attribute__((aligned(1), may_alias)) M64;
typedef volatile u8 __attribute__((may_alias)) M8;

// x86 giữ thứ tự đọc-đọc, đọc-ghi, ghi-ghi. ARM thì không, nên khi có luồng thứ hai phải tự rào.
#ifdef __aarch64__
static inline void after_load(void) { if (__builtin_expect(tso, 0)) __asm__ volatile("dmb ishld" ::: "memory"); }
static inline void before_store(void) { if (__builtin_expect(tso, 0)) __asm__ volatile("dmb ishst" ::: "memory"); }
static inline void full_fence(void) { __asm__ volatile("dmb ish" ::: "memory"); }
#else
static inline void after_load(void) { __asm__ volatile("" ::: "memory"); }
static inline void before_store(void) { __asm__ volatile("" ::: "memory"); }
static inline void full_fence(void) { __sync_synchronize(); }
#endif

// Bộ xử lý lỗi đọc Cpu ngay lúc một lượt đọc ghi vấp trang cấm, nên trình biên dịch không được dời việc ghi Cpu qua lượt đó.
static inline void barrier(void) { __asm__ volatile("" ::: "memory"); }
static inline u64 ld(u64 p, int n) {
    u64 v;
    barrier();
    switch (n) { case 1: v = *(M8 *)p; break; case 2: v = *(M16 *)p; break; case 4: v = *(M32 *)p; break; default: v = *(M64 *)p; }
    barrier();
    after_load();
    return v;
}
static inline void sto(u64 p, int n, u64 v) {
    barrier();
    before_store();
    switch (n) { case 1: *(M8 *)p = v; break; case 2: *(M16 *)p = v; break; case 4: *(M32 *)p = v; break; default: *(M64 *)p = v; }
    barrier();
}
static inline V128 ld16(u64 p) { V128 v; barrier(); memcpy(&v, (void *)p, 16); barrier(); after_load(); return v; }
static inline void sto16(u64 p, const V128 *v) { barrier(); before_store(); memcpy((void *)p, v, 16); barrier(); }

static inline void put_flags(Cpu *c, bool n, bool z, bool cy, bool v, u8 pf) { c->nzcv = (u32)n << 31 | (u32)z << 30 | (u32)cy << 29 | (u32)v << 28; c->pf = pf; }

void x87_exec_reg(Cpu *c, const Insn *i);
void x87_exec_mem(Cpu *c, const Insn *i, u64 at);
static inline i64 sx(u64 v, int n) { int s = 64 - 8 * n; return (i64)(v << s) >> s; }
static inline u64 zx(u64 v, int n) { int s = 64 - 8 * n; return v << s >> s; }
static inline void wr(Cpu *c, int k, int r, int n, u64 v) { // cỡ 4 xoá nửa trên, cỡ 1 và 2 giữ phần còn lại
    u64 *q = &c->r[r];
    if (k == K_H) { *q = (*q & ~0xff00ull) | (u64)(u8)v << 8; return; }
    switch (n) { case 1: *q = (*q & ~0xffull) | (u8)v; break; case 2: *q = (*q & ~0xffffull) | (u16)v; break; case 4: *q = (u32)v; break; default: *q = v; }
}
static inline void comis(Cpu *c, bool lt, bool eq, bool un) { put_flags(c, 0, eq || un, lt || un, 0, !un); }

u32 get_mxcsr(Cpu *c);
void x87_fxsave(Cpu *c, u64 p);
void x87_fxrstor(Cpu *c, u64 p);
