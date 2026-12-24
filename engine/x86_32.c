// Những lệnh chạy khác đi ở chế độ 32 bit: ngăn xếp 4 byte, BCD, PUSHA, BOUND. Mọi lệnh còn lại dùng chung execute() của interp.c:
// decode() đã cắt địa chỉ về 32 bit, còn thanh ghi cỡ 4 luôn được xoá nửa trên.
#include "exec.h"
#include <signal.h>

#pragma weak wow_native

static inline u32 pop(Cpu *c, int n) { u32 v = (u32)ld((u32)c->r[RSP], n); c->r[RSP] = (u32)(c->r[RSP] + n); return v; }
static inline void push(Cpu *c, int n, u32 v) { u32 sp = (u32)(c->r[RSP] - n); sto(sp, n, v); c->r[RSP] = sp; }
static void raise_at(Cpu *c, u64 at, u32 code) {
    c->rip = at; c->trap = code;
    raise(SIGILL);
    if (c->rip == at) die("ngoại lệ %08x tại eip %#llx mà không ai xử lý", code, (unsigned long long)at);
}

static bool bcd(Cpu *c, const Insn *i) { // false: chia cho 0
    u8 al = (u8)c->r[RAX], ah = (u8)(c->r[RAX] >> 8), old = al;
    bool cy = c->nzcv >> 29 & 1, af = c->af & 1, up = i->cond == 0 || i->cond == 2;
    switch (i->cond) {
    case 0: case 1: { // DAA, DAS
        bool lo = (old & 15) > 9 || af, hi = old > 0x99 || cy, borrow = !up && lo && old < 6;
        if (lo) al = (u8)(up ? al + 6 : al - 6);
        if (hi) al = (u8)(up ? al + 0x60 : al - 0x60);
        af = lo; cy = hi || (borrow && !hi);
        break;
    }
    case 2: case 3: // AAA, AAS: cộng trên cả AX
        af = cy = (al & 15) > 9 || af;
        if (af) { u16 ax = (u16)(up ? (ah << 8 | al) + 0x106 : (ah << 8 | al) - 6 - 0x100); al = (u8)ax; ah = (u8)(ax >> 8); }
        al &= 15;
        wr(c, K_R, RAX, 2, (u32)ah << 8 | al);
        c->af = af; c->nzcv = (c->nzcv & ~FC) | (cy ? FC : 0);
        return true;
    case 4: // AAM
        if (!i->imm) return false;
        ah = (u8)(al / i->imm); al = (u8)(al % i->imm); cy = af = false;
        break;
    case 5: al = (u8)(al + ah * i->imm); ah = 0; cy = af = false; break;
    default: wr(c, K_R, RAX, 1, cy ? 0xff : 0); return true; // SALC không đụng cờ
    }
    wr(c, K_R, RAX, 2, (u32)ah << 8 | al);
    put_flags(c, al >> 7, !al, cy, 0, al);
    c->af = af;
    return true;
}

bool execute32(Cpu *c, const Insn *i, u64 next) {
    const int n = i->size;
    u32 a, p;
#define EA() ((u32)(((i->a32 == 2 ? (u16)((i->base != NOREG ? c->r[i->base] : 0) + (i->index != NOREG ? c->r[i->index] : 0) + i->disp) \
    : (u32)((i->base != NOREG ? c->r[i->base] : 0) + (i->index != NOREG ? c->r[i->index] << i->scale : 0) + i->disp)) + (i->seg == SEG_FS ? c->fs : 0))))
#define SRC() (i->sk == K_I ? (u32)i->imm : i->sk == K_M ? (u32)ld(EA(), 4) : (u32)c->r[i->s])
    switch (i->op) {
    case O_ADD: case O_ADC: case O_SUB: case O_SBB: case O_CMP:
        if (n == 1 && i->dk == K_R && i->sk != K_M) {
            u32 x = (u32)c->r[i->d] & 15, y = (i->sk == K_I ? (u32)i->imm : (u32)(i->sk == K_H ? c->r[i->s] >> 8 : c->r[i->s])) & 15, k = (i->op == O_ADC || i->op == O_SBB) && c->nzcv & FC;
            c->af = i->op == O_ADD || i->op == O_ADC ? x + y + k > 15 : x < y + k;
        }
        return false;
    case O_CALL: a = SRC(); push(c, 4, (u32)next); c->rip = a; return true;
    case O_JMP: c->rip = SRC(); return true;
    case O_RET: a = pop(c, 4); c->r[RSP] = (u32)(c->r[RSP] + i->imm); c->rip = a; return true;
    case O_RETF: {
        u32 sp = (u32)c->r[RSP], to = (u32)ld(sp, 4), cs = (u32)ld((u32)(sp + 4), 4) & 0xffff;
        if (cs != 0x23) { raise_at(c, next - i->len, 0xC0000005); return true; }
        if (i->cond) { a = (u32)ld((u32)(sp + 8), 4); c->r[RSP] = (u32)(sp + 12); cpu_set_eflags(c, a); }
        else c->r[RSP] = (u32)(sp + 8 + i->imm);
        c->rip = to;
        return true;
    }
    case O_JRCXZ: a = i->a32 == 2 ? (u16)c->r[RCX] : (u32)c->r[RCX]; c->rip = a ? next : i->imm; return true;
    case O_LOOP: case O_LOOPE: case O_LOOPNE:
        if (i->a32 != 2) return false;
        a = (u16)(c->r[RCX] - 1); wr(c, K_R, RCX, 2, a);
        c->rip = a && (i->op == O_LOOP || !!(c->nzcv & FZ) == (i->op == O_LOOPE)) ? i->imm : next;
        return true;
    case O_PUSHA: {
        u32 sp = (u32)c->r[RSP];
        for (int k = 0; k < 8; k++) push(c, n, k == RSP ? sp : (u32)c->r[k]);
        break;
    }
    case O_POPA:
        for (int k = 7; k >= 0; k--) { a = pop(c, n); if (k != RSP) wr(c, K_R, k, n, a); }
        break;
    case O_BOUND: {
        p = EA();
        i64 v = sx(c->r[i->d], n), lo = sx(ld(p, n), n), hi = sx(ld((u32)(p + n), n), n);
        if (v < lo || v > hi) { raise_at(c, next - i->len, 0xC000008C); return true; }
        break;
    }
    case O_ARPL: { // chỉ đụng hai bit RPL
        u32 at = i->dk == K_M ? EA() : 0, d = i->dk == K_M ? (u32)ld(at, 2) : (u16)c->r[i->d], s = (u32)c->r[i->s] & 3;
        bool low = (d & 3) < s;
        if (low) { d = (d & ~3u) | s; if (i->dk == K_M) sto(at, 2, d); else wr(c, K_R, i->d, 2, d); }
        c->nzcv = (c->nzcv & ~FZ) | (low ? FZ : 0);
        break;
    }
    case O_BCD: if (!bcd(c, i)) { c->rip = next - i->len; raise(SIGFPE); return true; } break;
    case O_INTO: if (c->nzcv & FV) { raise_at(c, next, 0xC0000095); return true; } break;
    case O_NATIVE: if (!wow_native) die("cửa API ngoài chỗ"); wow_native(c, (u32)i->imm); return true;
    default: return false;
    }
    c->rip = next;
    return true;
}
