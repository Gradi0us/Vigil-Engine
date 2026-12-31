// dbghelp: tên lấy ở bảng xuất, không có PDB. Dùng ModView nên chạy như nhau cho EXE 32 và 64 bit.
#include "nt_ten.h"
enum { E_NOMOD = 126 };
static u32 sym_opts = 2;
static u64 sym_users[16];                     // các HANDLE đã SymInitialize
static bool sym_on(u64 h) { for (int i = 0; i < 16; i++) if (sym_users[i] == h) return true; return false; }
F(SymInitializeW) {
    u64 h = arg(c, 0);
    if (sym_on(h)) { set_err(c, E_HANDLE); return 1; } // gọi lần hai vẫn được
    for (int i = 0; i < 16; i++) if (!sym_users[i]) { sym_users[i] = h; return 1; }
    return fail(c, E_MEMORY);
}
#define f_SymInitialize f_SymInitializeW
F(SymCleanup) { for (int i = 0; i < 16; i++) if (sym_users[i] == arg(c, 0)) sym_users[i] = 0; return 1; }
F(SymSetOptions) { return sym_opts = U32(0); }
F(SymGetOptions) { return sym_opts; }
F(SymSetSearchPathW) { return 1; }
#define f_SymSetSearchPath f_SymSetSearchPathW
F(SymRefreshModuleList) { return 1; }
F(SymLoadModuleExW) { return arg(c, 4); }
#define f_SymLoadModuleEx f_SymLoadModuleExW
#define f_SymLoadModule64 f_SymLoadModuleExW
F(SymUnloadModule64) { return 1; }
F(SymGetModuleBase64) { ModView v; return ldr_view_at(arg(c, 1), &v) ? v.base : 0; }
F(SymFunctionTableAccess64) { // x64: RUNTIME_FUNCTION. i386: không có FPO_DATA cho module nào
    u64 base = 0;
    return WOW_ON ? 0 : WIN("RtlLookupFunctionEntry", arg(c, 1), (u64)&base, 0);
}
static void short_name(const ModView *m, char *out, size_t cap) { // "kernel32.dll" -> "kernel32"
    const char *dot = strrchr(m->name, '.');
    snprintf(out, cap, "%.*s", dot ? (int)(dot - m->name) : (int)strlen(m->name), m->name);
}
F(SymGetModuleInfo64) { // IMAGEHLP_MODULE64
    ModView m; u32 *o = P(u32, 2), size = o ? o[0] : 0;
    if (size < 584) return fail(c, E_PARAM);
    if (!sym_on(arg(c, 0))) return fail(c, E_HANDLE);
    if (!ldr_view_at(arg(c, 1), &m)) return fail(c, E_NOMOD);
    memset(o + 1, 0, size - 4);
    *(u64 *)(o + 2) = m.base; o[4] = (u32)m.size; o[5] = m.stamp; o[8] = 4; // SymExport
    char *t = (char *)(o + 9);
    short_name(&m, t, 32); snprintf(t + 32, 256, "%.255s", m.path);
    if (size > 36 + 32 + 512) snprintf(t + 288, 256, "%.255s", m.path);
    return 1;
}
// Hàm xuất đứng trước at gần nhất. Trỏ vào bảng tên trong ảnh, NULL nếu không có
static const char *near_export(const ModView *m, u64 at, u64 *base) {
    u32 size, best = 0, rva = (u32)(at - m->base); const u8 *e = ldr_dir(m->base, m->size, 0, &size), *b = (const u8 *)m->base; const char *hit = NULL;
    if (!e || size < 40) return NULL;
    u32 h[10]; memcpy(h, e, 40);
    const u32 count = h[5], names = h[6], fn = h[7], nm = h[8], od = h[9];
    if ((u64)nm + 4ull * names > m->size || (u64)od + 2ull * names > m->size || (u64)fn + 4ull * count > m->size) return NULL;
    for (u32 i = 0; i < names; i++) {
        u16 k; u32 f, n;
        memcpy(&k, b + od + 2 * i, 2);
        if (k >= count) continue;
        memcpy(&f, b + fn + 4 * k, 4); memcpy(&n, b + nm + 4 * i, 4);
        if (f <= rva && f > best && n < m->size) { best = f; hit = (const char *)b + n; }
    }
    *base = m->base + best;
    return hit;
}
static void sym_put(u8 *o, const ModView *m, const char *n, u64 at, bool w) { // SYMBOL_INFO: khung như nhau ở hai kiến trúc
    size_t cap = *(u32 *)(void *)(o + 80); char *shown = *n == '?' && sym_opts & 2 ? undecorate_name(n, UND_NAME_ONLY) : NULL;
    if (shown) n = shown;
    *(u64 *)(void *)(o + 32) = m->base; *(u32 *)(void *)(o + 40) = 0x200; *(u64 *)(void *)(o + 56) = at; *(u32 *)(void *)(o + 72) = 10; // SymTagPublicSymbol
    *(u32 *)(void *)(o + 76) = (u32)strlen(n);
    if (cap) str_out(o + 84, (u32)cap, n, w);
    free(shown);
}
static u64 sym_from(Cpu *c, bool w) {
    ModView m; u64 at = arg(c, 1), b; u8 *o = P(u8, 3);
    if (!sym_on(arg(c, 0))) return fail(c, E_HANDLE);
    if (!o) return fail(c, E_PARAM);
    if (!ldr_view_at(at, &m)) return fail(c, E_NOMOD);
    const char *n = near_export(&m, at, &b);
    if (!n) return fail(c, E_BADADDR);
    if (P(u64, 2)) *P(u64, 2) = at - b;
    sym_put(o, &m, n, b, w);
    return 1;
}
F(SymFromAddr) { return sym_from(c, false); }
F(SymFromAddrW) { return sym_from(c, true); }
F(SymGetSymFromAddr64) {
    ModView m; u64 b; u8 *o = P(u8, 3);
    if (!sym_on(arg(c, 0))) return fail(c, E_HANDLE);
    const char *n = o && ldr_view_at(arg(c, 1), &m) ? near_export(&m, arg(c, 1), &b) : NULL;
    if (!n) return fail(c, E_BADADDR);
    if (P(u64, 2)) *P(u64, 2) = arg(c, 1) - b;
    *(u64 *)(void *)(o + 8) = b; snprintf((char *)o + 28, *(u32 *)(void *)(o + 24), "%s", n);
    return 1;
}
F(SymGetLineFromAddr64) { return fail(c, E_BADADDR); }
F(SymGetLineFromAddrW64) { return fail(c, E_BADADDR); }
F(SymFromName) { // "module!tên" hoặc tên
    const char *q = P(char, 1), *bang = q ? strchr(q, '!') : NULL; char mod[64] = "", own[64]; ModView *v; u64 r = 0;
    if (!q || !P(u8, 2)) return fail(c, E_PARAM);
    if (!sym_on(arg(c, 0))) return fail(c, E_HANDLE);
    if (bang) { snprintf(mod, sizeof mod, "%.*s", (int)(bang - q), q); q = bang + 1; }
    for (int i = 0, n = ldr_views(&v); i < n && !r; i++) {
        short_name(&v[i], own, sizeof own);
        if (*mod && strcasecmp(own, mod) && strcasecmp(v[i].name, mod)) continue;
        u64 at = ldr_proc(&v[i], q);
        if (at) { sym_put(P(u8, 2), &v[i], q, at, false); r = 1; }
    }
    free(v);
    return r ? 1 : fail(c, 1168);
}
F(SymEnumSymbols) { // (tiến trình, gốc module, mẫu, hàm gọi lại, tham số): mọi hàm xuất khớp mẫu
    ModView m; u32 size = 0, h[10]; const char *pat = P(char, 2); u64 fn = arg(c, 3), ctx = arg(c, 4);
    if (!sym_on(arg(c, 0))) return fail(c, E_HANDLE);
    const u8 *e = ldr_view_at(arg(c, 1), &m) ? ldr_dir(m.base, m.size, 0, &size) : NULL, *b = (const u8 *)m.base;
    if (!e || size < 40) return fail(c, E_NOMOD);
    if (pat && strchr(pat, '!')) pat = strchr(pat, '!') + 1;
    memcpy(h, e, 40);
    if ((u64)h[8] + 4ull * h[6] > m.size) return fail(c, E_BADDATA);
    for (u32 i = 0; i < h[6]; i++) {
        u32 n; u8 o[88 + 512] __attribute__((aligned(8))) = { 0 };
        memcpy(&n, b + h[8] + 4 * i, 4);
        const char *t = (const char *)b + n;
        if (n >= m.size || (pat && *pat && !wild_match(pat, t))) continue;
        u64 at = ldr_proc(&m, t);
        if (!at) continue;
        *(u32 *)(void *)o = 88; *(u32 *)(void *)(o + 80) = 512;
        sym_put(o, &m, t, at, false);
        if (!(u32)guest_call(c, fn, 3, (u64[]){ (u64)o, 0, ctx })) break;
    }
    return 1;
}
static bool walk32(u32 low, u32 *ebp, u32 *esp, u32 *eip) { // một khung của i386: [ebp] là ebp cũ, [ebp+4] là địa chỉ về
    u32 f = *ebp;
    if (f & 3 || f < low || f < self->stack_low || f + 8ull > self->stack_high) return false;
    const u32 *p = (const u32 *)(u64)f;
    *esp = f + 8; *ebp = p[0]; *eip = p[1];
    return p[1] >= 0x10000;
}
static u64 stack_walk32(Cpu *c, u8 *s, u8 *x) { // STACKFRAME64: AddrPC, AddrReturn, AddrFrame, AddrStack, mỗi cái 16 byte
    u64 *f = (u64 *)(void *)s; u32 eip = (u32)f[0], ebp = (u32)f[4], esp = (u32)f[6]; ModView m;
    if (f[17]) { if (!walk32(esp, &ebp, &esp, &eip)) return 0; }
    else if (!eip && x) { memcpy(&eip, x + 0xb8, 4); memcpy(&ebp, x + 0xb4, 4); memcpy(&esp, x + 0xc4, 4); }
    if (!eip || !ldr_view_at(eip, &m)) return 0;
    f[17]++; f[0] = eip; f[4] = ebp; f[6] = esp;
    for (int k = 0; k < 4; k++) ((u32 *)(void *)s)[4 * k + 3] = 3; // AddrModeFlat
    u32 b2 = ebp, s2 = esp, next = 0;
    f[2] = walk32(esp, &b2, &s2, &next) ? next : 0;
    if (f[2]) for (int k = 0; k < 4; k++) { u32 at = ebp + 8 + 4 * (u32)k; f[11 + k] = at + 4ull <= self->stack_high ? *(u32 *)(u64)at : 0; } // Params
    if (x) { memcpy(x + 0xb8, &eip, 4); memcpy(x + 0xb4, &ebp, 4); memcpy(x + 0xc4, &esp, 4); }
    (void)c;
    return 1;
}
F(StackWalk64) { // đi lùi một khung bằng bảng unwind
    u8 *s = P(u8, 3), *x = P(u8, 4); u64 pc, base = 0, fe, hd = 0, est = 0; ModView m;
    if (WOW_ON && U32(0) == 0x14c && s) return stack_walk32(c, s, x);
    if (U32(0) != 0x8664 || !s || !x) return fail(c, E_PARAM);
    u64 *f = (u64 *)(void *)s, *rip = (u64 *)(void *)(x + 0xF8), *rsp = (u64 *)(void *)(x + 0x98), *rbp = (u64 *)(void *)(x + 0xA0);
    if (f[17]) {
        pc = *rip; if (!pc) return 0;
        fe = WIN("RtlLookupFunctionEntry", pc, (u64)&base, 0);
        if (fe) WIN("RtlVirtualUnwind", 0, base, pc, fe, (u64)x, (u64)&hd, (u64)&est, 0);
        else { if (bad_ptr(*rsp, 8, false)) return 0; *rip = *(u64 *)*rsp; *rsp += 8; }
    }
    pc = *rip; if (!pc || !ldr_view_at(pc, &m)) return 0;
    f[17]++; f[0] = pc; ((u32 *)(void *)s)[3] = 3; f[4] = *rbp; ((u32 *)(void *)s)[11] = 3; f[6] = *rsp; ((u32 *)(void *)s)[15] = 3;
    fe = WIN("RtlLookupFunctionEntry", pc, (u64)&base, 0); f[10] = fe;
    u8 keep[1232] __attribute__((aligned(16))); memcpy(keep, x, sizeof keep); u64 t = 0;
    if (fe) { WIN("RtlVirtualUnwind", 0, base, pc, fe, (u64)keep, (u64)&hd, (u64)&est, 0); t = *(u64 *)(void *)(keep + 0xF8); }
    f[2] = t; ((u32 *)(void *)s)[7] = 3;
    return 1;
}
F(UnDecorateSymbolName) {
    const char *in = P(char, 0); u32 cap = U32(2);
    if (!in || !P(char, 1) || cap < 2) return fail(c, E_PARAM);
    char *t = *in == '?' ? undecorate_name(in, U32(3)) : NULL; const char *s = t ? t : *in ? in : " ?? ";
    size_t n = strlen(s); if (n >= cap) n = cap - 1;
    memcpy(P(char, 1), s, n); P(char, 1)[n] = 0;
    free(t);
    return n;
}
// Mọi hàm liệt kê module của dbghelp. wide: tên UTF-16. size: có cỡ và đường dẫn đầy đủ (EnumerateLoadedModules)
static u64 each_module(Cpu *c, bool wide, bool size) {
    ModView *v; u64 fn = arg(c, 1), ctx = arg(c, 2);
    for (int i = 0, n = ldr_views(&v); i < n; i++) {
        char own[64]; short_name(&v[i], own, sizeof own);
        const char *s = size ? v[i].path : own; u16 t[1024]; a2w(s, -1, t, 1024);
        u64 name = wide ? (u64)t : (u64)s;
        if (!(u32)(size ? guest_call(c, fn, 4, (u64[]){ name, v[i].base, (u32)v[i].size, ctx }) : guest_call(c, fn, 3, (u64[]){ name, v[i].base, ctx }))) break;
    }
    free(v);
    return 1;
}
F(EnumerateLoadedModules64) { return each_module(c, false, true); }
#define f_EnumerateLoadedModules f_EnumerateLoadedModules64
#define f_EnumerateLoadedModulesEx f_EnumerateLoadedModules64
F(EnumerateLoadedModulesW64) { return each_module(c, true, true); }
#define f_EnumerateLoadedModulesExW f_EnumerateLoadedModulesW64
F(SymEnumerateModules64) { if (!sym_on(arg(c, 0))) return fail(c, E_HANDLE); return each_module(c, false, false); }
#define f_SymEnumerateModules f_SymEnumerateModules64
F(SymEnumerateModulesW64) { if (!sym_on(arg(c, 0))) return fail(c, E_HANDLE); return each_module(c, true, false); }
