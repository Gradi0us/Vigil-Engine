// user32, gdi32, comctl32, uxtheme, dwmapi, imm32, usp10, msimg32: phần còn thiếu của lớp cửa sổ.
#define _GNU_SOURCE
#include "nt_them_cuaso2.h"
#include "nt_winver.h"
u64 native_stub(const char *dll, const char *name, ApiFn fn);
#define G32(fn, ...) WIN("gdi32", fn, __VA_ARGS__)
#define CC32(fn, ...) WIN("comctl32", fn, __VA_ARGS__)
#define BAD(e) (set_err(c, e), 0)

// ======== DDE trong cùng tiến trình: chủ và khách là hai lượt DdeInitialize, giao dịch gọi thẳng hàm của chủ ========
typedef struct { bool on, uni; u64 fn; u32 filter, err, tid; u64 names[16]; int nn; } DdeInst;
typedef struct { bool on; int inst, peer; u64 svc, topic, user, user_peer; } DdeConv;  // peer: lượt của phía kia
typedef struct { u8 *p; u32 n; u64 item; u32 fmt, flags; int locks; bool on; } DdeData;
typedef struct { u16 *s; int ref; } DdeStr;
static DdeInst di[32]; static DdeConv dv[128]; static DdeData dd[512]; static DdeStr ds[1024]; static pthread_mutex_t dde_mu = PTHREAD_MUTEX_INITIALIZER;
enum { DMLERR_BUSY = 0x4001, DMLERR_DLL_NOT_INITIALIZED = 0x4003, DMLERR_INVALIDPARAMETER = 0x4006, DMLERR_NO_CONV = 0x400a, DMLERR_NOTPROCESSED = 0x4009 };
static DdeInst *dinst(u32 id) { return id && id <= 32 && di[id - 1].on ? &di[id - 1] : NULL; }
static u64 derr(u32 id, u32 e) { DdeInst *d = dinst(id); if (d) d->err = e; return 0; }
static DdeConv *dconv(u64 h) { h -= 0xDC01; return h < 256 && dv[h / 2].on ? &dv[h / 2] : NULL; }
static DdeData *ddata(u64 h) { h -= 0xDD0001; return h < 512 && dd[h].on ? &dd[h] : NULL; }
static u64 dde_cb(int inst, u32 type, u32 fmt, u64 conv, u64 h1, u64 h2, u64 data, u64 x1, u64 x2) { return di[inst].fn ? guest_call(&self->cpu, di[inst].fn, 8, (u64[]){ type, fmt, conv, h1, h2, data, x1, x2 }) : 0; }
static u32 dde_init(Cpu *c, bool uni) { u32 *id = P(u32, 0); if (!id) return DMLERR_INVALIDPARAMETER; if (dinst(*id)) { dinst(*id)->filter = U32(2); return 0; } pthread_mutex_lock(&dde_mu); int i = 0; while (i < 32 && di[i].on) i++; if (i < 32) di[i] = (DdeInst){ .on = true, .uni = uni, .fn = arg(c, 1), .filter = U32(2), .tid = self->id }; pthread_mutex_unlock(&dde_mu); if (i == 32) return 0x4008; *id = (u32)i + 1; return 0; }
W(user32, DdeInitializeA) { return dde_init(c, false); }
W(user32, DdeInitializeW) { return dde_init(c, true); }
W(user32, DdeGetLastError) { DdeInst *d = dinst(U32(0)); if (!d) return DMLERR_DLL_NOT_INITIALIZED; const u32 e = d->err; d->err = 0; return e; }
static u64 dde_str(const u16 *s) { if (!s || !*s) return 0; pthread_mutex_lock(&dde_mu); int f = -1; for (int i = 0; i < 1024; i++) { if (!ds[i].s) { if (f < 0) f = i; continue; } char *a = txt(ds[i].s), *b = txt(s); const bool same = !strcasecmp(a, b); free(a); free(b); if (same) { ds[i].ref++; pthread_mutex_unlock(&dde_mu); return 0xD5001 + (u64)i; } } if (f >= 0) { const size_t n = wlen(s) + 1; ds[f].s = malloc(n * 2); memcpy(ds[f].s, s, n * 2); ds[f].ref = 1; } pthread_mutex_unlock(&dde_mu); return f < 0 ? 0 : 0xD5001 + (u64)f; }
static DdeStr *dstr(u64 h) { h -= 0xD5001; return h < 1024 && ds[h].s ? &ds[h] : NULL; }
W(user32, DdeCreateStringHandleW) { if (!dinst(U32(0))) return 0; return dde_str(P(u16, 1)); }
W(user32, DdeCreateStringHandleA) { if (!dinst(U32(0)) || !P(char, 1)) return 0; u16 *w = task_w(P(char, 1)); const u64 h = dde_str(w); proc_free(w); return h; }
W(user32, DdeFreeStringHandle) { DdeStr *s = dstr(arg(c, 1)); if (!s) return 0; if (!--s->ref) free(s->s), s->s = NULL; return 1; }
W(user32, DdeKeepStringHandle) { DdeStr *s = dstr(arg(c, 1)); if (!s) return 0; s->ref++; return 1; }
W(user32, DdeCmpStringHandles) { return arg(c, 0) == arg(c, 1) ? 0 : !arg(c, 0) ? ~0u : !arg(c, 1) ? 1 : arg(c, 0) < arg(c, 1) ? ~0u : 1; }
static u64 dde_query(Cpu *c, bool w) { DdeStr *s = dstr(arg(c, 1)); if (!s) return 0; char *t = txt(s->s); const u32 n = w ? (u32)wlen(s->s) : (u32)strlen(t); if (P(void, 2)) { out_aw(P(void, 2), U32(3), t, w); free(t); return U32(3) ? MIN(n, U32(3) - 1) : 0; } free(t); return n; }
W(user32, DdeQueryStringW) { return dde_query(c, true); }
W(user32, DdeQueryStringA) { return dde_query(c, false); }
W(user32, DdeNameService) { DdeInst *d = dinst(U32(0)); if (!d) return 0; const u64 h = arg(c, 1); const u32 op = U32(3); if (op & 1) { if (!h || d->nn == 16) return derr(U32(0), DMLERR_INVALIDPARAMETER); d->names[d->nn++] = h; } else if (op & 2) { for (int i = 0; i < d->nn; i++) if (!h || d->names[i] == h) d->names[i--] = d->names[--d->nn]; } return 1; } // DNS_REGISTER 1, UNREGISTER 2
W(user32, DdeConnect) { DdeInst *d = dinst(U32(0)); if (!d) return 0; const int me = (int)U32(0) - 1; for (int i = 0; i < 32; i++) { if (!di[i].on || (i == me && di[i].filter & 0x1000)) continue; bool has = !di[i].nn && !arg(c, 1); for (int k = 0; k < di[i].nn; k++) has |= !arg(c, 1) || di[i].names[k] == arg(c, 1); if (!has || !(u32)dde_cb(i, 0x1062, 0, 0, arg(c, 2), arg(c, 1), 0, 0, i == me)) continue; // XTYP_CONNECT
        pthread_mutex_lock(&dde_mu); int k = 0; while (k < 128 && dv[k].on) k++; if (k < 128) dv[k] = (DdeConv){ .on = true, .inst = me, .peer = i, .svc = arg(c, 1), .topic = arg(c, 2) }; pthread_mutex_unlock(&dde_mu); if (k == 128) break; dde_cb(i, 0x8072, 0, 0xDC02 + 2 * (u64)k, arg(c, 2), arg(c, 1), 0, 0, i == me); return 0xDC01 + 2 * (u64)k; } return derr(U32(0), DMLERR_NO_CONV); } // XTYP_CONNECT_CONFIRM
W(user32, DdeReconnect) { return 0; } // chủ cũ đã đóng: DDEML trả 0
W(user32, DdeDisconnect) { DdeConv *v = dconv(arg(c, 0)); if (!v) return 0; const bool server = !(arg(c, 0) & 1); const int to = server ? v->inst : v->peer; v->on = false; dde_cb(to, 0x80C2, 0, server ? arg(c, 0) - 1 : arg(c, 0) + 1, 0, 0, 0, 0, v->inst == v->peer); return 1; }
W(user32, DdeConnectList) { return derr(U32(0), DMLERR_NO_CONV); }
W(user32, DdeDisconnectList) { return 0; }
W(user32, DdeQueryNextServer) { return 0; }
W(user32, DdeSetUserHandle) { DdeConv *v = dconv(arg(c, 0)); if (!v) return 0; if (arg(c, 0) & 1) v->user = arg(c, 2); else v->user_peer = arg(c, 2); return 1; }
W(user32, DdeQueryConvInfo) { DdeConv *v = dconv(arg(c, 0)); u8 *o = P(u8, 2); if (!v || !o) return 0; const u32 cb = *(u32 *)(void *)o; if (cb < 96) return 0; memset(o + 4, 0, MIN(cb, 144u) - 4); const bool cl = arg(c, 0) & 1; *(u64 *)(void *)(o + 8) = cl ? v->user : v->user_peer; *(u64 *)(void *)(o + 16) = cl ? arg(c, 0) + 1 : arg(c, 0) - 1; *(u64 *)(void *)(o + 24) = v->svc; *(u64 *)(void *)(o + 32) = v->svc; *(u64 *)(void *)(o + 40) = v->topic; *(u32 *)(void *)(o + 64) = (cl ? 0x10 : 0x8) | 0x1 | 0x4; return cb; }
static u64 dde_data(const void *p, u32 n, u32 off, u64 item, u32 fmt, u32 fl) { pthread_mutex_lock(&dde_mu); int i = 0; while (i < 512 && dd[i].on) i++; if (i < 512) { dd[i] = (DdeData){ .p = proc_alloc((u64)off + n + 1, true), .n = off + n, .item = item, .fmt = fmt, .flags = fl, .on = true }; if (p && n) memcpy(dd[i].p + off, p, n); } pthread_mutex_unlock(&dde_mu); return i < 512 ? 0xDD0001 + (u64)i : 0; }
W(user32, DdeCreateDataHandle) { return dinst(U32(0)) ? dde_data(P(void, 1), U32(2), U32(3), arg(c, 4), U32(5), U32(6)) : 0; }
W(user32, DdeAddData) { DdeData *d = ddata(arg(c, 0)); if (!d) return 0; const u32 end = U32(2) + U32(3); if (end > d->n) { u8 *q = proc_realloc(d->p, (u64)end + 1); if (!q) return 0; memset(q + d->n, 0, end - d->n + 1); d->p = q; d->n = end; } memcpy(d->p + U32(3), P(void, 1), U32(2)); return arg(c, 0); }
W(user32, DdeGetData) { DdeData *d = ddata(arg(c, 0)); if (!d) return 0; if (!P(void, 1)) return d->n; const u32 off = U32(3), n = off < d->n ? MIN(d->n - off, U32(2)) : 0; memcpy(P(void, 1), d->p + off, n); return n; }
W(user32, DdeAccessData) { DdeData *d = ddata(arg(c, 0)); if (!d) return 0; d->locks++; if (P(u32, 1)) *P(u32, 1) = d->n; return (u64)d->p; }
W(user32, DdeUnaccessData) { DdeData *d = ddata(arg(c, 0)); if (!d || !d->locks) return 0; d->locks--; return 1; }
W(user32, DdeFreeDataHandle) { DdeData *d = ddata(arg(c, 0)); if (!d) return 0; proc_free(d->p); d->on = false; return 1; }
W(user32, DdeClientTransaction) { // (dữ liệu, cỡ, cuộc, mục, dạng, loại, hạn, *kết quả)
    DdeConv *v = dconv(arg(c, 2)); if (!v || !(arg(c, 2) & 1)) return 0; const u32 t = U32(5); if (P(u32, 7)) *P(u32, 7) = 0; u64 in = 0; const bool own = P(void, 0) && U32(1) != ~0u; if (own) in = dde_data(P(void, 0), U32(1), 0, arg(c, 3), U32(4), 0); else if (P(void, 0)) in = arg(c, 0);
    const u64 r = dde_cb(v->peer, t, U32(4), arg(c, 2) + 1, v->topic, arg(c, 3), in, 0, 0); if (in && own) WIN("user32", "DdeFreeDataHandle", in); if (P(u32, 7)) *P(u32, 7) = (u32)r; if (t & 0x2000) { if (!ddata(r)) return derr((u32)v->inst + 1, DMLERR_NOTPROCESSED); return r; } if (t & 0x4000 && !(r & 0x8000)) return derr((u32)v->inst + 1, r & 0x4000 ? DMLERR_BUSY : DMLERR_NOTPROCESSED); return (u32)r != 0 || t & 0x8000; } // XCLASS_DATA 0x2000, XCLASS_FLAGS 0x4000
W(user32, DdePostAdvise) { DdeInst *d = dinst(U32(0)); if (!d) return 0; const int me = (int)U32(0) - 1; for (int i = 0; i < 128; i++) if (dv[i].on && dv[i].peer == me && (!arg(c, 1) || dv[i].topic == arg(c, 1))) { const u64 h = dde_cb(me, 0x2022, 1, 0xDC02 + 2 * (u64)i, dv[i].topic, arg(c, 2), 0, 0, 0); if (h) dde_cb(dv[i].inst, 0x4010, 1, 0xDC01 + 2 * (u64)i, dv[i].topic, arg(c, 2), h, 0, 0); } return 1; } // XTYP_ADVREQ rồi XTYP_ADVDATA
W(user32, DdeAbandonTransaction) { return dinst(U32(0)) != NULL; }
W(user32, DdeEnableCallback) { return dinst(U32(0)) != NULL; }
W(user32, DdeImpersonateClient) { return dconv(arg(c, 0)) != NULL; }
W(user32, DdeSetQualityOfService) { return 1; }
W(user32, ImpersonateDdeClientWindow) { return 1; }
W(user32, DdeUninitialize) { DdeInst *d = dinst(U32(0)); if (!d) return 0; for (int i = 0; i < 128; i++) if (dv[i].on && (dv[i].inst == (int)U32(0) - 1 || dv[i].peer == (int)U32(0) - 1)) dv[i].on = false; d->on = false; return 1; }
typedef struct { u64 lo, hi; } DdePair; // lParam của WM_DDE_*: khối nhớ hai số
W(user32, PackDDElParam) { const u32 m = U32(0); if (m == 0x3e2 || m == 0x3e5 || m == 0x3e7 || m == 0x3e4) { DdePair *p = proc_alloc(sizeof *p, false); if (!p) return 0; p->lo = arg(c, 1); p->hi = arg(c, 2); return (u64)p; } return m == 0x3e8 ? arg(c, 2) : (arg(c, 1) & 0xffff) | (arg(c, 2) & 0xffff) << 16; }
W(user32, UnpackDDElParam) { const u32 m = U32(0); u64 lo = arg(c, 1) & 0xffff, hi = arg(c, 1) >> 16 & 0xffff; if (m == 0x3e2 || m == 0x3e5 || m == 0x3e7 || m == 0x3e4) { const DdePair *p = P(DdePair, 1); if (!p) return 0; lo = p->lo; hi = p->hi; } else if (m == 0x3e8) lo = 0, hi = arg(c, 1); if (P(u64, 2)) *P(u64, 2) = lo; if (P(u64, 3)) *P(u64, 3) = hi; return 1; }
W(user32, FreeDDElParam) { const u32 m = U32(0); if (m == 0x3e2 || m == 0x3e5 || m == 0x3e7 || m == 0x3e4) proc_free(P(void, 1)); return 1; }
W(user32, ReuseDDElParam) { WIN("user32", "FreeDDElParam", U32(1), arg(c, 0)); return WIN("user32", "PackDDElParam", U32(2), arg(c, 3), arg(c, 4)); }

// ======== cửa sổ, thuộc tính, xếp ngói ========
static u64 props(Cpu *c) { if (!U32W("IsWindow", arg(c, 0))) set_err(c, 1400); return ~0u; } // -1: không liệt kê được thuộc tính nào
W(user32, EnumPropsA) { return props(c); }
W(user32, EnumPropsW) { return props(c); }
W(user32, EnumPropsExA) { return props(c); }
W(user32, EnumPropsExW) { return props(c); }
static int kids(u64 parent, const u64 *list, u32 nl, u64 *o, int cap) { int n = 0; if (list) { for (u32 i = 0; i < nl && n < cap; i++) o[n++] = list[i]; return n; } for (u64 h = U32W("GetWindow", parent ? parent : U32W("GetDesktopWindow", 0), 5); h && n < cap; h = U32W("GetWindow", h, 2)) if (U32W("IsWindowVisible", h) && !U32W("IsIconic", h)) o[n++] = h; return n; }
static Rect area_of(u64 parent, const Rect *r) { Rect a = { 0 }; if (r) return *r; if (parent) U32W("GetClientRect", parent, (u64)&a); else U32W("SystemParametersInfoW", 0x30, 0, (u64)&a, 0); return a; }
static u64 tile(u64 parent, u32 how, const Rect *r, const u64 *list, u32 nl) { u64 h[256]; const int n = kids(parent, list, nl, h, 256); if (!n) return 0; const Rect a = area_of(parent, r); int cols = (int)ceil(sqrt(n)); if (how & 1) cols = n / (int)ceil(sqrt(n)); if (n < 4) cols = how & 1 ? 1 : n; cols = MAX(cols, 1); int i = 0; for (int x = 0; x < cols; x++) { const int rows = (n - i + cols - x - 1) / (cols - x), w = (a.r - a.l) / cols; for (int y = 0; y < rows; y++, i++) { const int hh = (a.b - a.t) / rows; U32W("SetWindowPos", h[i], 0, (u64)(i64)(a.l + x * w), (u64)(i64)(a.t + y * hh), (u64)w, (u64)hh, 0x14); } } return (u64)n; }
W(user32, TileWindows) { return tile(arg(c, 0), U32(1), P(Rect, 2), P(u64, 4), U32(3)); }
W(user32, TileChildWindows) { return tile(arg(c, 0), U32(1), NULL, NULL, 0); }
static u64 cascade(u64 parent, const Rect *r, const u64 *list, u32 nl) { u64 h[256]; const int n = kids(parent, list, nl, h, 256); const Rect a = area_of(parent, r); const int step = 26, w = (a.r - a.l) * 3 / 4, hh = (a.b - a.t) * 3 / 4, room = MAX(2, ((a.b - a.t) - hh) / step); for (int i = 0; i < n; i++) { const int k = (n - 1 - i) % room; U32W("SetWindowPos", h[i], 0, (u64)(i64)(a.l + k * step), (u64)(i64)(a.t + k * step), (u64)w, (u64)hh, 0x14); } return (u64)n; }
W(user32, CascadeWindows) { return cascade(arg(c, 0), P(Rect, 2), P(u64, 4), U32(3)); }
W(user32, CascadeChildWindows) { return cascade(arg(c, 0), NULL, NULL, 0); }
W(user32, ArrangeIconicWindows) { u64 h[1]; if (!U32W("IsWindow", arg(c, 0))) return BAD(1400); (void)h; int n = 0; Rect a = area_of(arg(c, 0), NULL); for (u64 k = U32W("GetWindow", arg(c, 0), 5); k; k = U32W("GetWindow", k, 2)) if (U32W("IsIconic", k)) { U32W("SetWindowPos", k, 0, (u64)(n * 160), (u64)(i64)(a.b - 31), 0, 0, 0x15); n++; } return n ? 31 : 0; }
W(user32, AnyPopup) { for (u64 h = U32W("GetWindow", U32W("GetDesktopWindow", 0), 5); h; h = U32W("GetWindow", h, 2)) if (U32W("IsWindowVisible", h) && U32W("GetWindow", h, 4)) return 1; return 0; }
static u64 mdi_new(Cpu *c, bool w) { // (lớp, tên, kiểu, x, y, w, h, cha, inst, lParam)
    return WIN("user32", w ? "CreateWindowExW" : "CreateWindowExA", 0x40, arg(c, 0), arg(c, 1), U32(2) | 0x50CF0000u, arg(c, 3), arg(c, 4), arg(c, 5), arg(c, 6), arg(c, 7), 0, arg(c, 8), arg(c, 9)); }
W(user32, CreateMDIWindowW) { return mdi_new(c, true); }
W(user32, CreateMDIWindowA) { return mdi_new(c, false); }
FWD(user32, RealGetWindowClassA, "user32", GetClassNameA, 3)
FWD(user32, RealGetWindowClassW, "user32", GetClassNameW, 3)
FWD(user32, RealGetWindowClass, "user32", GetClassNameA, 3)
FWD(user32, GetWindowModuleFileName, "user32", GetWindowModuleFileNameA, 3)
FWD(user32, TranslateAccelerator, "user32", TranslateAcceleratorA, 3)
FWD(user32, GetAltTabInfoA, "user32", GetAltTabInfoW, 5)
FWD(user32, GetAltTabInfo, "user32", GetAltTabInfoW, 5)
FWD(user32, EditWndProc, "user32", DefWindowProcA, 4)
FWD(user32, EnumDesktopsA, "user32", EnumDesktopsW, 3)
FWD(user32, EnumWindowStationsA, "user32", EnumWindowStationsW, 2)
W(user32, CreateWindowStationA) { u16 *w = P(char, 0) ? task_w(P(char, 0)) : NULL; const u64 r = U32W("CreateWindowStationW", (u64)w, arg(c, 1), arg(c, 2), arg(c, 3)); proc_free(w); return r; }
W(user32, SetWindowWord) { const i32 i = I32(1); if (i < 0) return BAD(1413); u64 v = U32W("GetWindowLongW", arg(c, 0), (u64)(i64)(i & ~3)); const int sh = i & 2 ? 16 : 0; const u32 n = ((u32)v & ~(0xffffu << sh)) | (U32(2) & 0xffff) << sh; U32W("SetWindowLongW", arg(c, 0), (u64)(i64)(i & ~3), n); return (u32)v >> sh & 0xffff; }
W(user32, SetClassWord) { return U32W("SetClassLongW", arg(c, 0), arg(c, 1), U32(2) & 0xffff) & 0xffff; }
W(user32, SetLastErrorEx) { set_err(c, U32(0)); return 0; }
W(user32, SetDebugErrorLevel) { return 0; }
W(user32, GetInternalWindowPos) { u8 wp[44] = { 44 }; if (!U32W("GetWindowPlacement", arg(c, 0), (u64)wp)) return 0; if (P(Rect, 1)) memcpy(P(Rect, 1), wp + 28, 16); if (P(Pt, 2)) memcpy(P(Pt, 2), wp + 12, 8); return *(u32 *)(void *)(wp + 8); }
W(user32, SetInternalWindowPos) { u8 wp[44] = { 44 }; if (!U32W("GetWindowPlacement", arg(c, 0), (u64)wp)) return 0; *(u32 *)(void *)(wp + 8) = U32(1); if (P(Rect, 2)) memcpy(wp + 28, P(Rect, 2), 16); return U32W("SetWindowPlacement", arg(c, 0), (u64)wp); }
W(user32, ScrollChildren) { return U32W("DefWindowProcW", arg(c, 0), U32(1), arg(c, 2), arg(c, 3)); }
W(user32, CalcMenuBar) { return U32W("GetMenu", arg(c, 0)) ? U32W("GetSystemMetrics", 15) : 0; }
W(user32, DrawMenuBarTemp) { return U32W("GetSystemMetrics", 15); }
W(user32, InternalGetWindowIcon) { const u64 h = U32W("SendMessageW", arg(c, 0), 0x7f, U32(1), 0); return h ? h : U32W("GetClassLongPtrW", arg(c, 0), U32(1) == 1 ? (u64)-14 : (u64)-34); }
W(user32, IsWindowRedirectedForPrint) { return 0; }
W(user32, IsWinEventHookInstalled) { return 1; } // có thể có: tài liệu cho phép trả lời thừa
static u64 g_shell[3];
W(user32, GetProgmanWindow) { return g_shell[0]; }
W(user32, SetProgmanWindow) { g_shell[0] = arg(c, 0); return arg(c, 0); }
W(user32, GetTaskmanWindow) { return g_shell[1]; }
W(user32, SetTaskmanWindow) { g_shell[1] = arg(c, 0); return arg(c, 0); }
W(user32, SetShellWindowEx) { return U32W("SetShellWindow", arg(c, 0)); }
W(user32, SetSystemTimer) { return U32W("SetTimer", arg(c, 0), arg(c, 1), U32(2), arg(c, 3)); }
W(user32, KillSystemTimer) { return U32W("KillTimer", arg(c, 0), arg(c, 1)); }
W(user32, SetSystemMenu) { return U32W("IsWindow", arg(c, 0)) != 0 && U32W("IsMenu", arg(c, 1)) != 0; }
W(user32, SetSysColorsTemp) { return 0; }
W(user32, SetDeskWallpaper) { return U32W("SystemParametersInfoW", 20, 0, arg(c, 0), 0); }
W(user32, PaintDesktop) { const u64 h = WIN("user32", "WindowFromDC", arg(c, 0)); Rect r = { 0 }; if (!h) return BAD(6); U32W("GetClientRect", h, (u64)&r); return U32W("FillRect", arg(c, 0), (u64)&r, U32W("GetSysColorBrush", 1)) != 0; }
W(user32, DrawAnimatedRects) { return U32W("IsWindow", arg(c, 0)) != 0; }
W(user32, DrawCaptionTempW) { const Rect *r = P(Rect, 2); if (!r) return 0; const u32 f = U32(6); U32W("FillRect", arg(c, 1), (u64)r, U32W("GetSysColorBrush", f & 1 ? 2 : 3)); const u16 *t = P(u16, 5); u16 b[256] = { 0 }; if (!t && arg(c, 0)) U32W("GetWindowTextW", arg(c, 0), (u64)b, 256), t = b; if (t) { Rect q = { r->l + 4, r->t, r->r, r->b }; const u64 old = arg(c, 3) ? G32("SelectObject", arg(c, 1), arg(c, 3)) : 0; const u64 col = G32("SetTextColor", arg(c, 1), U32W("GetSysColor", f & 1 ? 9 : 19)), bk = G32("SetBkMode", arg(c, 1), 1); U32W("DrawTextW", arg(c, 1), (u64)t, ~0ull, (u64)&q, 0x8824); G32("SetTextColor", arg(c, 1), col); G32("SetBkMode", arg(c, 1), bk); if (old) G32("SelectObject", arg(c, 1), old); } return 1; }
W(user32, DrawCaptionTempA) { u16 *t = P(char, 5) ? task_w(P(char, 5)) : NULL; const u64 r = U32W("DrawCaptionTempW", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), (u64)t, U32(6)); proc_free(t); return r; }
W(user32, DrawStateA) { if ((U32(9) & 15) == 1 || (U32(9) & 15) == 2) { const char *s = P(char, 3); u16 *t = s ? task_w(s) : NULL; const u64 r = U32W("DrawStateW", arg(c, 0), arg(c, 1), arg(c, 2), (u64)t, 0, arg(c, 5), arg(c, 6), arg(c, 7), arg(c, 8), U32(9)); proc_free(t); return r; } return c2_pass(c, "user32", "DrawStateW", 10); }
static u64 gray(Cpu *c, bool w) { // (dc, cọ, hàm vẽ, chữ, số, x, y, w, h)
    if (arg(c, 2)) return guest_call(c, arg(c, 2), 3, (u64[]){ arg(c, 0), arg(c, 3), U32(4) }) != 0; char *t = txt_aw(P(void, 3), w); if (!t) return 0; u16 *u = task_w(t); free(t); const u64 col = G32("SetTextColor", arg(c, 0), U32W("GetSysColor", 17)); const u64 r = G32("TextOutW", arg(c, 0), arg(c, 5), arg(c, 6), (u64)u, U32(4) ? U32(4) : wlen(u)); G32("SetTextColor", arg(c, 0), col); proc_free(u); return r; }
W(user32, GrayStringW) { return gray(c, true); }
W(user32, GrayStringA) { return gray(c, false); }
W(user32, DragObject) { return 0; }
W(user32, AlignRects) { return 1; }

// ======== menu cũ, bảng phím tắt ========
static u64 menu_change(Cpu *c, bool w) { const u32 f = U32(4); const u64 a[5] = { arg(c, 0), U32(1), f & 0x1000 ? U32(3) : f & ~0x1380u, arg(c, 3), arg(c, 2) }; if (f & 0x100) return U32W(w ? "AppendMenuW" : "AppendMenuA", arg(c, 0), f & ~0x1380u, arg(c, 3), arg(c, 2)); if (f & 0x200) return U32W("DeleteMenu", arg(c, 0), U32(1), f & 0x400); if (f & 0x80) return win("user32", w ? "ModifyMenuW" : "ModifyMenuA", 5, (u64[]){ a[0], a[1], f & ~0x1380u, a[3], a[4] }); if (f & 0x1000) return U32W("RemoveMenu", arg(c, 0), f & 0x400 ? U32(1) : U32(3), f & ~0x1000u); return win("user32", w ? "InsertMenuW" : "InsertMenuA", 5, (u64[]){ a[0], a[1], f, a[3], a[4] }); }
W(user32, ChangeMenuW) { return menu_change(c, true); }
W(user32, ChangeMenuA) { return menu_change(c, false); }
int gui_accel(u64 h, const u8 **e, int *step); // nt_gui.c
static u64 accel_copy(Cpu *c) { const u8 *e = NULL; int step = 6; const int n = gui_accel(arg(c, 0), &e, &step); if (n < 0) return BAD(1403); if (!P(u8, 1)) return (u64)n; const int k = MIN(n, I32(2)); for (int i = 0; i < k; i++) memcpy(P(u8, 1) + 6 * i, e + (size_t)step * (size_t)i, 6), P(u8, 1)[6 * i] &= 0x7f; return (u64)MAX(k, 0); }
W(user32, CopyAcceleratorTableW) { return accel_copy(c); }
W(user32, CopyAcceleratorTableA) { return accel_copy(c); }
W(user32, CharToOemBuffW) { for (u32 i = 0; i < U32(2); i++) P(u8, 1)[i] = P(u16, 0)[i] < 128 ? (u8)P(u16, 0)[i] : '?'; return 1; }
W(user32, OemToCharBuffA) { memmove(P(u8, 1), P(u8, 0), U32(2)); return 1; }
W(user32, OemToCharBuffW) { for (u32 i = U32(2); i--;) P(u16, 1)[i] = P(u8, 0)[i]; return 1; }
W(user32, OemKeyScan) { const u32 v = (u32)U32W("VkKeyScanW", U32(0) & 0xff); if ((i16)v == -1) return ~0u; const u32 s = (u32)U32W("MapVirtualKeyW", v & 0xff, 0); return s ? s | (v >> 8 & 0xff) << 16 : ~0u; }
W(user32, LoadCursorFromFileW) { return U32W("LoadImageW", 0, arg(c, 0), 2, 0, 0, 0x10); }
W(user32, LoadKeyboardLayoutEx) { return U32W("LoadKeyboardLayoutW", arg(c, 1), U32(2)); }
W(user32, LoadLocalFonts) { return 0; }
W(user32, LockWorkStation) { return BAD(5); }
W(user32, GetCursorFrameInfo) { if (P(u32, 3)) *P(u32, 3) = 0; if (P(u32, 4)) *P(u32, 4) = 1; return arg(c, 0); }

// ---- danh sách tệp trong hộp thoại ----
static u64 dir_list(Cpu *c, bool w, bool combo) { // (hộp, *mẫu, số danh sách, số nhãn, loại)
    char *t = txt_aw(P(void, 1), w); u16 *m = task_w(t && *t ? t : "*.*"); const u64 lb = U32W("GetDlgItem", arg(c, 0), U32(2)); if (lb) { U32W("SendMessageW", lb, combo ? 0x14b : 0x184, 0, 0); U32W("SendMessageW", lb, combo ? 0x145 : 0x18d, U32(4), (u64)m); } if (U32(3)) { u16 d[520]; WIN("kernel32", "GetCurrentDirectoryW", 520, (u64)d); U32W("SetDlgItemTextW", arg(c, 0), U32(3), (u64)d); } proc_free(m); free(t); return lb != 0 || !U32(2); }
W(user32, DlgDirListComboBoxW) { return dir_list(c, true, true); }
W(user32, DlgDirListComboBoxA) { return dir_list(c, false, true); }
static u64 dir_sel(Cpu *c, bool w, bool combo) { const u64 lb = U32W("GetDlgItem", arg(c, 0), U32(3)); u16 b[600] = { 0 }; const i32 i = (i32)U32W("SendMessageW", lb, combo ? 0x147 : 0x188, 0, 0); if (i < 0) return 0; U32W("SendMessageW", lb, combo ? 0x148 : 0x189, (u64)i, (u64)b); char *t = txt(b), *s = t; bool dir = false; if (*s == '[') { dir = true; s++; char *e = strrchr(s, ']'); if (e) *e = 0; if (*s == '-' && s[1] && s[2] == '-') { s[2] = 0; s++; strcpy(s + 1, ":"); } else strcat(s, "\\"); } out_aw(P(void, 1), U32(2), s, w); free(t); return dir; }
W(user32, DlgDirSelectComboBoxExW) { return dir_sel(c, true, true); }
W(user32, DlgDirSelectComboBoxExA) { return dir_sel(c, false, true); }
W(user32, DlgDirSelectExW) { return dir_sel(c, true, false); }
W(user32, DlgDirSelectExA) { return dir_sel(c, false, false); }
W(user32, CreateDialogIndirectParamAorW) { return c2_pass(c, "user32", "CreateDialogIndirectParamW", 5); }
W(user32, DialogBoxIndirectParamAorW) { return c2_pass(c, "user32", "DialogBoxIndirectParamW", 5); }

// ======== con trỏ, bút, cảm ứng: không có thiết bị cảm ứng riêng; chuột là con trỏ số 1 ========
W(user32, GetPointerFrameInfoHistory) { u32 *e = P(u32, 1), *p = P(u32, 2); if (U32(0) != 1 || !e || !p) return BAD(87); if (P(void, 3) && (!*e || !*p)) return BAD(87); *e = *p = 1; return P(void, 3) ? U32W("GetPointerInfo", 1, arg(c, 3)) : 1; }
W(user32, GetPointerFramePenInfo) { return BAD(U32(0) == 1 ? 1629 : 87); } // chuột không phải bút hay ngón tay: ERROR_DATATYPE_MISMATCH
W(user32, GetPointerFramePenInfoHistory) { return BAD(U32(0) == 1 ? 1629 : 87); }
W(user32, GetPointerFrameTouchInfo) { return BAD(U32(0) == 1 ? 1629 : 87); }
W(user32, GetPointerFrameTouchInfoHistory) { return BAD(U32(0) == 1 ? 1629 : 87); }
W(user32, GetPointerPenInfoHistory) { return BAD(U32(0) == 1 ? 1629 : 87); }
W(user32, GetPointerTouchInfoHistory) { return BAD(U32(0) == 1 ? 1629 : 87); }
W(user32, GetPointerDeviceProperties) { return BAD(87); }
W(user32, GetPointerDeviceRects) { return BAD(87); }
W(user32, GetRawPointerDeviceData) { return BAD(87); }
W(user32, RegisterTouchHitTestingWindow) { if (U32(1) > 2) return BAD(87); return U32W("IsWindow", arg(c, 0)) ? 1 : BAD(1400); }
W(user32, EvaluateProximityToRect) { const Rect *r = P(Rect, 0); const i32 *in = P(i32, 1); u32 *o = P(u32, 2); if (!r || !in || !o) return BAD(87); const int x = MAX(r->l, MIN(in[1], r->r)), y = MAX(r->t, MIN(in[2], r->b)); const double dx = x - in[1], dy = y - in[2]; ((u16 *)o)[0] = (u16)MIN(0xfff, (int)(sqrt(dx * dx + dy * dy) * 16)); ((i32 *)o)[1] = x; ((i32 *)o)[2] = y; return 1; }
W(user32, PackTouchHitTestingProximityEvaluation) { const u32 *p = P(u32, 1); return p ? (*p & 0xffff) << 16 : 0; }
W(user32, GetGestureConfig) { u32 *n = P(u32, 3); if (!n || !P(u32, 4) || U32(5) != 12) return BAD(87); for (u32 i = 0; i < *n; i++) P(u32, 4)[3 * i + 1] = P(u32, 4)[3 * i] ? 1 : 0, P(u32, 4)[3 * i + 2] = 0; return U32W("IsWindow", arg(c, 0)) ? 1 : BAD(1400); }
W(user32, GetGestureExtraArgs) { return BAD(6); }
W(user32, GetDpiForMonitorInternal) { u32 *x = P(u32, 2), *y = P(u32, 3); if (!x || !y) return BAD(87); *x = *y = (u32)U32W("GetDpiForSystem", 0); return 1; }
W(user32, GetProcessDpiAwarenessInternal) { if (P(u32, 1)) *P(u32, 1) = 2; return P(u32, 1) != NULL; }
W(user32, SetProcessDpiAwarenessInternal) { return U32(0) <= 2 ? 1 : BAD(87); }
W(user32, LogicalToPhysicalPointForPerMonitorDPI) { return U32W("IsWindow", arg(c, 0)) ? 1 : BAD(1400); }
W(user32, PhysicalToLogicalPointForPerMonitorDPI) { return U32W("IsWindow", arg(c, 0)) ? 1 : BAD(1400); }
W(user32, DisplayConfigSetDeviceInfo) { const u32 *p = P(u32, 0); return p && p[1] >= 20 ? 50 : 87; } // ERROR_NOT_SUPPORTED: màn hình của máy do hệ điều hành giữ
W(user32, GetUpdatedClipboardFormats) { u32 *o = P(u32, 0), n = 0, f = 0; if (!P(u32, 2)) return BAD(87); const u32 had = (u32)U32W("CountClipboardFormats", 0); *P(u32, 2) = had; if (had > U32(1)) return BAD(122); if (!had) return 1; if (!U32W("OpenClipboard", 0)) return 1; while ((f = (u32)U32W("EnumClipboardFormats", f)) && n < U32(1)) o[n++] = f; U32W("CloseClipboard", 0); return 1; }
W(user32, UpdateLayeredWindowIndirect) {
    // Win64 includes the final prcDirty pointer at offset 72. WOW expands
    // the 40-byte input to the same 80-byte layout before dispatch.
    const u64 *q = P(u64, 1);
    if (!q || *(const u32 *)(const void *)q != 80) return BAD(87);
    return U32W("UpdateLayeredWindow", arg(c, 0), q[1], q[2], q[3], q[4], q[5],
                (u32)q[6], q[7], (u32)q[8]);
}
static u64 obj_info(Cpu *c) { return U32(1) == 1 && U32(3) >= 12 ? 1 : BAD(87); }
W(user32, SetUserObjectInformationW) { return obj_info(c); }
W(user32, SetUserObjectInformationA) { return obj_info(c); }
W(user32, SetWindowStationUser) { return BAD(5); }
W(user32, UserHandleGrantAccess) { return arg(c, 1) ? 1 : BAD(87); }
W(user32, UserRealizePalette) { return G32("RealizePalette", arg(c, 0)); }
W(user32, GetAppCompatFlags) { return 0; }
W(user32, GetAppCompatFlags2) { return 0; }
W(user32, BroadcastSystemMessage) { return U32W("BroadcastSystemMessageW", U32(0), arg(c, 1), U32(2), arg(c, 3), arg(c, 4)); }
W(user32, BroadcastSystemMessageExW) { if (P(u8, 5)) memset(P(u8, 5) + 8, 0, 16); return U32W("BroadcastSystemMessageW", U32(0), arg(c, 1), U32(2), arg(c, 3), arg(c, 4)); }
W(user32, BroadcastSystemMessageExA) { if (P(u8, 5)) memset(P(u8, 5) + 8, 0, 16); return U32W("BroadcastSystemMessageA", U32(0), arg(c, 1), U32(2), arg(c, 3), arg(c, 4)); }
W(user32, WinHelpW) { return U32(2) == 2 ? 1 : BAD(2); }                                          // HELP_QUIT luôn được; trình xem .hlp không có trên Windows 10
W(user32, WinHelpA) { return U32(2) == 2 ? 1 : BAD(2); }
W(user32, SendIMEMessageExW) { return 0; }
W(user32, SendIMEMessageExA) { return 0; }
W(user32, WINNLSEnableIME) { return 0; }
W(user32, WINNLSGetEnableStatus) { return 0; }
W(user32, WINNLSGetIMEHotkey) { return 0; }
W(user32, RegisterLogonProcess) { return BAD(1314); }                                              // thiếu quyền SeTcbPrivilege
W(user32, RegisterServicesProcess) { return BAD(5); }
W(user32, RegisterSystemThread) { return 0; }
W(user32, RegisterTasklist) { return U32W("IsWindow", arg(c, 0)); }
W(user32, SetLogonNotifyWindow) { return BAD(5); }
W(user32, RegisterUserApiHook) { return BAD(5); }
W(user32, UnregisterUserApiHook) { return 1; }
W(user32, UserRegisterWowHandlers) { return 0; }
W(user32, User32InitializeImmEntryTable) { return 1; }
W(user32, UserClientDllInitialize) { return 1; }

// ======== gdi32 ========
static u64 file_copy_meta(Cpu *c, bool w, bool enh) { if (!arg(c, 0)) return BAD(6); const char *gb = enh ? "GetEnhMetaFileBits" : "GetMetaFileBitsEx", *sb = enh ? "SetEnhMetaFileBits" : "SetMetaFileBitsEx"; const u32 n = (u32)G32(gb, arg(c, 0), 0, 0); if (!n) return BAD(6); u8 *b = malloc(n); if (!b) return BAD(8); G32(gb, arg(c, 0), n, (u64)b); if (P(void, 1)) { char *p = txt_aw(P(void, 1), w); u16 *q = task_w(p); free(p); const u64 h = WIN("kernel32", "CreateFileW", (u64)q, 0x40000000u, 0, 0, 2, 0x80, 0); proc_free(q); if (h == ~0ull) { free(b); return 0; } u32 k = 0; WIN("kernel32", "WriteFile", h, (u64)b, n, (u64)&k, 0); WIN("kernel32", "CloseHandle", h); } const u64 r = G32(sb, n, (u64)b); free(b); return r; }
W(gdi32, CopyEnhMetaFileW) { return file_copy_meta(c, true, true); }
W(gdi32, CopyEnhMetaFileA) { return file_copy_meta(c, false, true); }
W(gdi32, CopyMetaFileW) { return file_copy_meta(c, true, false); }
W(gdi32, CopyMetaFileA) { return file_copy_meta(c, false, false); }
static u32 emh(u64 h, u8 *o) { return (u32)G32("GetEnhMetaFileHeader", h, 100, (u64)o); }
static u64 meta_desc(Cpu *c, bool w) { u8 hd[108] = { 0 }; if (!arg(c, 0) || !emh(arg(c, 0), hd)) return BAD(6); const u32 n = *(u32 *)(void *)(hd + 60), at = *(u32 *)(void *)(hd + 64); if (!n || !at) return 0; const u32 z = (u32)G32("GetEnhMetaFileBits", arg(c, 0), 0, 0); u8 *b = malloc(z + 2ull); if (!b) return 0; G32("GetEnhMetaFileBits", arg(c, 0), z, (u64)b); u32 r = 0; if ((u64)at + n * 2ull <= z) { r = n; if (P(void, 2)) { r = MIN(n, U32(1)); if (w) memcpy(P(void, 2), b + at, r * 2); else for (u32 i = 0; i < r; i++) P(u8, 2)[i] = b[at + 2 * i + 1] ? '?' : b[at + 2 * i]; } } free(b); return r; }
W(gdi32, GetEnhMetaFileDescriptionW) { return meta_desc(c, true); }
W(gdi32, GetEnhMetaFileDescriptionA) { return meta_desc(c, false); }
W(gdi32, GetEnhMetaFilePaletteEntries) { u8 hd[108] = { 0 }; if (!emh(arg(c, 0), hd)) return ~0u; return *(u32 *)(void *)(hd + 68); }
W(gdi32, GetEnhMetaFilePixelFormat) { return 0; }
u64 gdi32_SetROP2(Cpu *), gdi32_GetROP2(Cpu *);
W(gdi32, SetROP2) { return gdi32_SetROP2(c); }
W(gdi32, GetROP2) { return gdi32_GetROP2(c); }
W(gdi32, GetColorAdjustment) { static const u16 d[12] = { 24, 0, 0, 10000, 10000, 10000, 0, 10000, 0, 0, 0, 0 }; if (!P(void, 1) || !arg(c, 0)) return 0; memcpy(P(void, 1), d, 24); return 1; }
W(gdi32, SetColorAdjustment) { return arg(c, 0) && P(u16, 1) && *P(u16, 1) == 24; }
static u64 g_cs; // ICM: chỉ có sRGB
typedef struct { u8 log[588]; } ColorSpace;
static u64 cs_new(const void *p, u32 n) { if (!p || *(const u32 *)p != 0x50534F43) return 0; ColorSpace *s = calloc(1, sizeof *s); if (!s) return 0; memcpy(s, p, n); return (u64)s; } // 'PSOC'
W(gdi32, CreateColorSpaceA) { return cs_new(P(void, 0), 328); }
W(gdi32, CreateColorSpaceW) { return cs_new(P(void, 0), 588); }
W(gdi32, DeleteColorSpace) { if (!arg(c, 0) || arg(c, 0) == 20) return 0; if (g_cs == arg(c, 0)) return 0; free(P(void, 0)); return 1; }
W(gdi32, SetColorSpace) { if (!arg(c, 1)) return 0; const u64 o = g_cs ? g_cs : G32("GetStockObject", 20); g_cs = arg(c, 1); return o; }
W(gdi32, GetColorSpace) { return g_cs ? g_cs : G32("GetStockObject", 20); }
static u64 cs_log(Cpu *c, bool w) { u32 *o = P(u32, 1); const u32 n = w ? 588 : 328; if (!o || U32(2) < n) return 0; memset(o, 0, n); if (g_cs && arg(c, 0) == g_cs) { memcpy(o, (void *)g_cs, n); return 1; } o[0] = 0x50534F43; o[1] = 0x400; o[2] = n; o[3] = 0x73524742; o[4] = 4; return 1; } // LCS_sRGB, LCS_GM_IMAGES
W(gdi32, GetLogColorSpaceA) { return cs_log(c, false); }
W(gdi32, GetLogColorSpaceW) { return cs_log(c, true); }
W(gdi32, SetICMProfileA) { return P(char, 1) ? BAD(2) : 0; }
W(gdi32, SetICMProfileW) { return P(u16, 1) ? BAD(2) : 0; }
W(gdi32, EnumICMProfilesA) { return ~0u; }                                                         // không hồ sơ nào: hàm gọi lại không được gọi lần nào
W(gdi32, EnumICMProfilesW) { return ~0u; }
W(gdi32, UpdateICMRegKeyA) { return BAD(U32(3) == 0 ? 87 : 2); }
W(gdi32, UpdateICMRegKeyW) { return BAD(U32(3) == 0 ? 87 : 2); }
W(gdi32, CreateDIBPatternBrush) { const u64 p = WIN("kernel32", "GlobalLock", arg(c, 0)); const u64 r = p ? G32("CreateDIBPatternBrushPt", p, U32(1)) : 0; if (p) WIN("kernel32", "GlobalUnlock", arg(c, 0)); return r; }
FWD(gdi32, CreateDiscardableBitmap, "gdi32", CreateCompatibleBitmap, 3)
FWD(gdi32, FixBrushOrgEx, "gdi32", SetBrushOrgEx, 4)
FWD(gdi32, GetGlyphOutline, "gdi32", GetGlyphOutlineA, 7)
FWD(gdi32, GetKerningPairs, "gdi32", GetKerningPairsW, 3)
W(gdi32, GetTextExtentExPointI) { // (dc, số hình, số, bề rộng, *vừa mấy, *dồn, *cỡ)
    const u16 *g = P(u16, 1); const i32 n = I32(2); if (n < 0 || (n && !g)) return BAD(87); i32 fit = 0; Pt s = { 0 }; for (i32 i = 0; i < n; i++) { if (!G32("GetTextExtentPointI", arg(c, 0), (u64)g, (u64)(i + 1), (u64)&s)) return 0; if (P(i32, 4) && s.x > I32(3)) break; fit = i + 1; if (P(i32, 5)) P(i32, 5)[i] = s.x; } if (P(i32, 4)) *P(i32, 4) = fit; if (P(Pt, 6)) { if (n) G32("GetTextExtentPointI", arg(c, 0), (u64)g, (u64)n, (u64)&s); *P(Pt, 6) = s; } return 1; }
FWD(gdi32, GdiSwapBuffers, "gdi32", SwapBuffers, 1)
FWD(gdi32, GdiSetPixelFormat, "gdi32", SetPixelFormat, 3)
FWD(gdi32, GdiDescribePixelFormat, "gdi32", DescribePixelFormat, 4)
W(gdi32, GdiComment) { return arg(c, 0) != 0; }
W(gdi32, SetAbortProc) { return arg(c, 0) ? 1 : ~0u; }
W(gdi32, DrawEscape) { return 0; }
W(gdi32, NamedEscape) { return 0; }
W(gdi32, EnableEUDC) { return 0; }
W(gdi32, FontIsLinked) { return 0; }
W(gdi32, GdiGetCodePage) { return 1252; }
W(gdi32, GdiGetCharDimensions) { // bề rộng trung bình của 52 chữ cái, làm tròn: cách Windows tính đơn vị hộp thoại
    i32 tm[15] = { 0 }; if (!G32("GetTextMetricsW", arg(c, 0), (u64)tm)) return 0; if (P(void, 1)) memcpy(P(void, 1), tm, 60); if (P(i32, 2)) *P(i32, 2) = tm[0]; Pt s = { 0 }; G32("GetTextExtentPointW", arg(c, 0), (u64)u"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz", 52, (u64)&s); return (u64)((s.x / 26 + 1) / 2); }
W(gdi32, GetCharWidthInfo) { i32 *o = P(i32, 1); if (!o || !arg(c, 0)) return 0; o[0] = o[1] = o[2] = 0; return 1; }
W(gdi32, GdiRealizationInfo) { u32 *o = P(u32, 1); if (!o) return 0; o[0] = 3; o[1] = 0; o[2] = 1; return arg(c, 0) != 0; }
W(gdi32, GetFontRealizationInfo) { u32 *o = P(u32, 1); if (!o || (o[0] != 16 && o[0] != 24)) return 0; const u32 n = o[0]; memset(o, 0, n); o[0] = n; o[1] = 3; o[3] = 1; return arg(c, 0) != 0; }
W(gdi32, GetFontFileInfo) { return BAD(122); }
W(gdi32, GetFontFileData) { return BAD(87); }
W(gdi32, GetFontResourceInfoW) { return 0; }
W(gdi32, GdiGetDevmodeForPage) { return 0; }
W(gdi32, GdiConvertToDevmodeW) { return 0; }
W(gdi32, GdiGetSpoolFileHandle) { return 0; }                                                       // không máy in
W(gdi32, GdiDeleteSpoolFileHandle) { return 0; }
W(gdi32, GdiGetSpoolMessage) { return 0; }
W(gdi32, GdiInitSpool) { return 1; }
W(gdi32, GdiInitializeLanguagePack) { return 0; }
W(gdi32, GdiDllInitialize) { return 1; }
W(gdi32, GdiEntry13) { return 0; }
W(gdi32, GdiDrawStream) { return 0; }
W(gdi32, GdiIsMetaPrintDC) { return 0; }
W(gdi32, GdiIsPlayMetafileDC) { return 0; }
W(gdi32, GdiIsMetaFileDC) { const u32 t = (u32)G32("GetObjectType", arg(c, 0)); return t == 4 || t == 12; }
W(gdi32, SetMagicColors) { return 1; }
W(gdi32, SetVirtualResolution) { return 1; }
static struct { u64 dc; Rect r; bool on, any; } bounds[32];
W(gdi32, SetBoundsRect) { const u32 f = U32(2); int i = 0, e = -1; for (; i < 32 && bounds[i].dc != arg(c, 0); i++) if (e < 0 && !bounds[i].dc) e = i; if (i == 32) { i = MAX(e, 0); bounds[i].dc = arg(c, 0); bounds[i].on = bounds[i].any = false; } const u32 old = (bounds[i].on ? 4u : 8u) | (bounds[i].any ? 3 : 1); if (f & 1) bounds[i].any = false; if (f & 2 && P(Rect, 1)) bounds[i].r = bounds[i].any ? rect_or(bounds[i].r, *P(Rect, 1)) : *P(Rect, 1), bounds[i].any = true; if (f & 4) bounds[i].on = true; if (f & 8) bounds[i].on = false; return arg(c, 0) ? old : 0; } // DCB_RESET 1, ACCUMULATE 2, ENABLE 4, DISABLE 8
W(gdi32, GetBoundsRect) { for (int i = 0; i < 32; i++) if (bounds[i].dc == arg(c, 0) && bounds[i].any) { if (P(Rect, 1)) *P(Rect, 1) = bounds[i].r; if (U32(2) & 1) bounds[i].any = false; return 3; } if (P(Rect, 1)) memset(P(Rect, 1), 0, 16); return arg(c, 0) ? 1 : 0; }
W(gdi32, SetMetaRgn) { const u64 r = G32("CreateRectRgn", 0, 0, 0, 0); const u32 k = (u32)G32("GetClipRgn", arg(c, 0), r); const u32 v = k == 1 ? (u32)G32("GetRgnBox", r, (u64)(Rect[1]){ { 0 } }) : 2; G32("DeleteObject", r); return arg(c, 0) ? v : 0; } // vùng cắt vốn đã giữ mọi phép giao
W(gdi32, GetMetaRgn) { return 0; }
W(gdi32, MirrorRgn) { const u32 n = (u32)G32("GetRegionData", arg(c, 1), 0, 0); Rect w = { 0 }; if (!n) return 0; if (arg(c, 0)) U32W("GetWindowRect", arg(c, 0), (u64)&w); const int wd = w.r - w.l; u8 *b = malloc(n); if (!b) return 0; G32("GetRegionData", arg(c, 1), n, (u64)b); const u32 k = *(u32 *)(void *)(b + 8); const u64 z = G32("CreateRectRgn", 0, 0, 0, 0); for (u32 i = 0; i < k; i++) { Rect r; memcpy(&r, b + 32 + 16 * i, 16); const u64 q = G32("CreateRectRgn", (u64)(i64)(wd - r.r), (u64)(i64)r.t, (u64)(i64)(wd - r.l), (u64)(i64)r.b); G32("CombineRgn", z, z, q, 2); G32("DeleteObject", q); } G32("CombineRgn", arg(c, 1), z, 0, 5); G32("DeleteObject", z); free(b); return 1; }
W(gdi32, GetRelAbs) { return 1; }
W(gdi32, SetRelAbs) { return U32(1) == 1 || U32(1) == 2 ? 1 : 0; }
W(gdi32, GetTransform) { if (!P(float, 2)) return 0; return G32("GetWorldTransform", arg(c, 0), arg(c, 2)); }
W(gdi32, PlayMetaFileRecord) { return BAD(120); }
W(gdi32, PlayEnhMetaFileRecord) { return BAD(120); }
W(gdi32, EnumMetaFile) { return BAD(arg(c, 1) ? 120 : 6); }
W(gdi32, GetWinMetaFileBits) { return 0; }
W(gdi32, SetWinMetaFileBits) { const u64 m = G32("SetMetaFileBitsEx", U32(0), arg(c, 1)); if (!m) return 0; const u64 dc = G32("CreateEnhMetaFileW", arg(c, 2), 0, 0, 0); u64 e = 0; if (dc) { G32("PlayMetaFile", dc, m); e = G32("CloseEnhMetaFile", dc); } G32("DeleteMetaFile", m); return e; }
// ---- D3DKMT: không có trình điều khiển kiểu Windows. Liệt kê thì trả đúng "không có bộ nào", còn lại lỗi NTSTATUS ----
W(gdi32, D3DKMTEnumAdapters) { u32 *p = P(u32, 0); if (!p) return 0xC000000Du; p[0] = 0; return 0; }
W(gdi32, D3DKMTCheckOcclusion) { return arg(c, 0) ? 0 : 0xC000000Du; }
W(gdi32, D3DKMTCheckVidPnExclusiveOwnership) { return arg(c, 0) ? 0 : 0xC000000Du; }
W(gdi32, D3DKMTSetVidPnSourceOwner) { return arg(c, 0) ? 0 : 0xC000000Du; }
W(gdi32, D3DKMTSetQueuedLimit) { return arg(c, 0) ? 0 : 0xC000000Du; }
W(gdi32, D3DKMTOpenAdapterFromDeviceName) { return arg(c, 0) ? 0xC0000034u : 0xC000000Du; }         // STATUS_OBJECT_NAME_NOT_FOUND
W(gdi32, D3DKMTOpenNtHandleFromName) { return arg(c, 0) ? 0xC0000034u : 0xC000000Du; }
W(gdi32, D3DKMTOpenSyncObjectNtHandleFromName) { return arg(c, 0) ? 0xC0000034u : 0xC000000Du; }
W(gdi32, D3DKMTCreateAllocation2) { return arg(c, 0) ? 0xC0000008u : 0xC000000Du; }                  // STATUS_INVALID_HANDLE: chưa mở được thiết bị nào
W(gdi32, D3DKMTDestroyAllocation2) { return arg(c, 0) ? 0xC0000008u : 0xC000000Du; }
W(gdi32, D3DKMTCreateKeyedMutex) { return arg(c, 0) ? 0xC00000BBu : 0xC000000Du; }
W(gdi32, D3DKMTCreateKeyedMutex2) { return arg(c, 0) ? 0xC00000BBu : 0xC000000Du; }
W(gdi32, D3DKMTOpenKeyedMutex) { return arg(c, 0) ? 0xC0000008u : 0xC000000Du; }
W(gdi32, D3DKMTOpenKeyedMutex2) { return arg(c, 0) ? 0xC0000008u : 0xC000000Du; }
W(gdi32, D3DKMTOpenKeyedMutexFromNtHandle) { return arg(c, 0) ? 0xC0000008u : 0xC000000Du; }
W(gdi32, D3DKMTAcquireKeyedMutex) { return arg(c, 0) ? 0xC0000008u : 0xC000000Du; }
W(gdi32, D3DKMTAcquireKeyedMutex2) { return arg(c, 0) ? 0xC0000008u : 0xC000000Du; }
W(gdi32, D3DKMTReleaseKeyedMutex) { return arg(c, 0) ? 0xC0000008u : 0xC000000Du; }
W(gdi32, D3DKMTReleaseKeyedMutex2) { return arg(c, 0) ? 0xC0000008u : 0xC000000Du; }
W(gdi32, D3DKMTCreateSynchronizationObject) { return arg(c, 0) ? 0xC0000008u : 0xC000000Du; }
W(gdi32, D3DKMTCreateSynchronizationObject2) { return arg(c, 0) ? 0xC0000008u : 0xC000000Du; }
W(gdi32, D3DKMTOpenSynchronizationObject) { return arg(c, 0) ? 0xC0000008u : 0xC000000Du; }
W(gdi32, D3DKMTOpenSyncObjectFromNtHandle2) { return arg(c, 0) ? 0xC0000008u : 0xC000000Du; }
W(gdi32, D3DKMTSignalSynchronizationObjectFromCpu) { return arg(c, 0) ? 0xC0000008u : 0xC000000Du; }
W(gdi32, D3DKMTWaitForSynchronizationObjectFromCpu) { return arg(c, 0) ? 0xC0000008u : 0xC000000Du; }

// ======== comctl32: DPA, DSA, thanh cuộn phẳng, chuỗi MRU ========
typedef struct { i32 n, pad; u64 *p; u64 heap; i32 cap, grow; } Dpa;
typedef struct { i32 n, pad; u8 *p; i32 cap, size, grow; } Dsa;
W(comctl32, DPA_Create) { Dpa *d = calloc(1, sizeof *d); if (d) d->grow = MAX(I32(0), 8); return (u64)d; }
FWD(comctl32, DPA_CreateEx, "comctl32", DPA_Create, 1)
static bool dpa_room(Dpa *d, i32 n) { if (n <= d->cap) return true; const i32 k = MAX(n, d->cap + MAX(d->grow, d->cap / 2)); u64 *q = realloc(d->p, (size_t)k * 8); if (!q) return false; memset(q + d->cap, 0, (size_t)(k - d->cap) * 8); d->p = q; d->cap = k; return true; }
W(comctl32, DPA_Destroy) { Dpa *d = P(Dpa, 0); if (d) free(d->p), free(d); return 1; }
W(comctl32, DPA_Grow) { return P(Dpa, 0) && dpa_room(P(Dpa, 0), I32(1)); }
W(comctl32, DPA_GetPtr) { const Dpa *d = P(Dpa, 0); const i64 i = (i64)arg(c, 1); return d && i >= 0 && i < d->n ? d->p[i] : 0; }
W(comctl32, DPA_GetPtrIndex) { const Dpa *d = P(Dpa, 0); if (d) for (i32 i = 0; i < d->n; i++) if (d->p[i] == arg(c, 1)) return (u64)i; return ~0u; }
W(comctl32, DPA_InsertPtr) { Dpa *d = P(Dpa, 0); i32 i = I32(1); if (!d || i < 0) return ~0u; if (i > d->n) i = d->n; if (!dpa_room(d, d->n + 1)) return ~0u; memmove(d->p + i + 1, d->p + i, (size_t)(d->n - i) * 8); d->p[i] = arg(c, 2); d->n++; return (u64)i; }
W(comctl32, DPA_SetPtr) { Dpa *d = P(Dpa, 0); const i32 i = I32(1); if (!d || i < 0 || !dpa_room(d, i + 1)) return 0; if (i >= d->n) d->n = i + 1; d->p[i] = arg(c, 2); return 1; }
W(comctl32, DPA_DeletePtr) { Dpa *d = P(Dpa, 0); const i32 i = I32(1); if (!d || i < 0 || i >= d->n) return 0; const u64 r = d->p[i]; memmove(d->p + i, d->p + i + 1, (size_t)(d->n - i - 1) * 8); d->n--; return r; }
W(comctl32, DPA_DeleteAllPtrs) { Dpa *d = P(Dpa, 0); if (!d) return 0; free(d->p); d->p = NULL; d->n = d->cap = 0; return 1; }
W(comctl32, DPA_EnumCallback) { const Dpa *d = P(Dpa, 0); if (d) for (i32 i = 0; i < d->n; i++) if (!(u32)guest_call(c, arg(c, 1), 2, (u64[]){ d->p[i], arg(c, 2) })) break; return 0; }
W(comctl32, DPA_DestroyCallback) { WIN("comctl32", "DPA_EnumCallback", arg(c, 0), arg(c, 1), arg(c, 2)); return WIN("comctl32", "DPA_Destroy", arg(c, 0)); }
W(comctl32, DPA_Clone) { const Dpa *s = P(Dpa, 0); Dpa *d = P(Dpa, 1); if (!s) return 0; if (!d && (d = calloc(1, sizeof *d))) d->grow = s->grow; if (!d || !dpa_room(d, s->n)) return 0; if (s->n) memcpy(d->p, s->p, (size_t)s->n * 8); d->n = s->n; return (u64)d; }
static void dpa_sort(Cpu *c, u64 *a, u64 *t, i32 n, u64 fn, u64 lp) { if (n < 2) return; const i32 m = n / 2; dpa_sort(c, a, t, m, fn, lp); dpa_sort(c, a + m, t, n - m, fn, lp); i32 i = 0, j = m, k = 0; while (i < m && j < n) t[k++] = (i32)guest_call(c, fn, 3, (u64[]){ a[i], a[j], lp }) <= 0 ? a[i++] : a[j++]; while (i < m) t[k++] = a[i++]; while (j < n) t[k++] = a[j++]; memcpy(a, t, (size_t)n * 8); }
W(comctl32, DPA_Sort) { Dpa *d = P(Dpa, 0); if (!d || !arg(c, 1)) return 0; u64 *t = malloc((size_t)MAX(d->n, 1) * 8); if (!t) return 0; dpa_sort(c, d->p, t, d->n, arg(c, 1), arg(c, 2)); free(t); return 1; }
W(comctl32, DPA_Search) { // (dpa, tìm, từ, hàm so, lp, cờ): SORTED 1, INSERTBEFORE 2, INSERTAFTER 4
    const Dpa *d = P(Dpa, 0); if (!d) return ~0u; const u32 f = U32(5); if (f & 1) { i32 lo = 0, hi = d->n; while (lo < hi) { const i32 m = (lo + hi) / 2; const i32 k = (i32)guest_call(c, arg(c, 3), 3, (u64[]){ arg(c, 1), d->p[m], arg(c, 4) }); if (!k) return (u64)m; if (k < 0) hi = m; else lo = m + 1; } return f & 6 ? (u64)lo : ~0u; } for (i32 i = MAX(I32(2), 0); i < d->n; i++) if (!(i32)guest_call(c, arg(c, 3), 3, (u64[]){ arg(c, 1), d->p[i], arg(c, 4) })) return (u64)i; return ~0u; }
W(comctl32, DPA_Merge) { return 0; }
W(comctl32, DPA_LoadStream) { if (P(u64, 0)) *P(u64, 0) = 0; return E_NOTIMPL; }
W(comctl32, DPA_SaveStream) { return E_NOTIMPL; }
W(comctl32, DSA_Create) { if (I32(0) <= 0) return 0; Dsa *d = calloc(1, sizeof *d); if (d) d->size = I32(0), d->grow = MAX(I32(1), 1); return (u64)d; }
W(comctl32, DSA_Destroy) { Dsa *d = P(Dsa, 0); if (d) free(d->p), free(d); return 1; }
W(comctl32, DSA_GetItemPtr) { const Dsa *d = P(Dsa, 0); return d && I32(1) >= 0 && I32(1) < d->n ? (u64)(d->p + (size_t)I32(1) * (size_t)d->size) : 0; }
W(comctl32, DSA_GetItem) { const Dsa *d = P(Dsa, 0); if (!d || I32(1) < 0 || I32(1) >= d->n) return 0; memcpy(P(void, 2), d->p + (size_t)I32(1) * (size_t)d->size, (size_t)d->size); return 1; }
static bool dsa_room(Dsa *d, i32 n) { if (n <= d->cap) return true; const i32 k = n + d->grow; u8 *q = realloc(d->p, (size_t)k * (size_t)d->size); if (!q) return false; memset(q + (size_t)d->cap * (size_t)d->size, 0, (size_t)(k - d->cap) * (size_t)d->size); d->p = q; d->cap = k; return true; }
W(comctl32, DSA_SetItem) { Dsa *d = P(Dsa, 0); if (!d || I32(1) < 0 || !dsa_room(d, I32(1) + 1)) return 0; d->n = MAX(d->n, I32(1) + 1); memcpy(d->p + (size_t)I32(1) * (size_t)d->size, P(void, 2), (size_t)d->size); return 1; }
W(comctl32, DSA_InsertItem) { Dsa *d = P(Dsa, 0); i32 i = I32(1); if (!d || i < 0 || !dsa_room(d, d->n + 1)) return ~0u; i = MIN(i, d->n); u8 *at = d->p + (size_t)i * (size_t)d->size; memmove(at + d->size, at, (size_t)(d->n - i) * (size_t)d->size); memcpy(at, P(void, 2), (size_t)d->size); d->n++; return (u64)i; }
W(comctl32, DSA_DeleteItem) { Dsa *d = P(Dsa, 0); const i32 i = I32(1); if (!d || i < 0 || i >= d->n) return 0; u8 *at = d->p + (size_t)i * (size_t)d->size; memmove(at, at + d->size, (size_t)(d->n - i - 1) * (size_t)d->size); d->n--; return 1; }
W(comctl32, DSA_DeleteAllItems) { Dsa *d = P(Dsa, 0); if (!d) return 0; free(d->p); d->p = NULL; d->n = d->cap = 0; return 1; }
W(comctl32, DSA_EnumCallback) { const Dsa *d = P(Dsa, 0); if (d) for (i32 i = 0; i < d->n; i++) if (!(u32)guest_call(c, arg(c, 1), 2, (u64[]){ (u64)(d->p + (size_t)i * (size_t)d->size), arg(c, 2) })) break; return 0; }
W(comctl32, DSA_DestroyCallback) { WIN("comctl32", "DSA_EnumCallback", arg(c, 0), arg(c, 1), arg(c, 2)); return WIN("comctl32", "DSA_Destroy", arg(c, 0)); }
W(comctl32, Str_SetPtrW) { u16 **p = P(u16 *, 0); if (!p) return 0; if (*p) WIN("kernel32", "LocalFree", (u64)*p); *p = NULL; if (P(u16, 1)) { const u64 n = (wlen(P(u16, 1)) + 1) * 2; u16 *q = (u16 *)WIN("kernel32", "LocalAlloc", 0, n); if (!q) return 0; memcpy(q, P(u16, 1), n); *p = q; } return 1; }
W(comctl32, InitializeFlatSB) { return U32W("IsWindow", arg(c, 0)) != 0; }                          // giao diện mới của Windows cũng vẽ thanh cuộn thường
W(comctl32, UninitializeFlatSB) { return U32W("IsWindow", arg(c, 0)) ? 0 : E_FAIL; }
FWD(comctl32, FlatSB_EnableScrollBar, "user32", EnableScrollBar, 3)
FWD(comctl32, FlatSB_GetScrollInfo, "user32", GetScrollInfo, 3)
FWD(comctl32, FlatSB_GetScrollPos, "user32", GetScrollPos, 2)
FWD(comctl32, FlatSB_GetScrollRange, "user32", GetScrollRange, 4)
FWD(comctl32, FlatSB_SetScrollInfo, "user32", SetScrollInfo, 4)
FWD(comctl32, FlatSB_SetScrollPos, "user32", SetScrollPos, 4)
FWD(comctl32, FlatSB_SetScrollRange, "user32", SetScrollRange, 5)
FWD(comctl32, FlatSB_ShowScrollBar, "user32", ShowScrollBar, 3)
W(comctl32, FlatSB_GetScrollProp) { if (P(i32, 2)) *P(i32, 2) = 0; return 0; }
W(comctl32, FlatSB_SetScrollProp) { return 0; }
FWD(comctl32, DrawStatusText, "comctl32", DrawStatusTextA, 4)
FWD(comctl32, PropertySheet, "comctl32", PropertySheetA, 1)
FWD(comctl32, CreatePropertySheetPage, "comctl32", CreatePropertySheetPageA, 1)
FWD(comctl32, ImageList_LoadImage, "comctl32", ImageList_LoadImageA, 7)
W(comctl32, DllGetVersion) { u32 *v = P(u32, 0); if (!v || v[0] < 20) return E_INVALIDARG; v[1] = 6; v[2] = 16; v[3] = WIN_FILE_BUILD; v[4] = 2; if (v[0] >= 32) { v[5] = 0; *(u64 *)(void *)(v + 6) = 6ull << 48 | 16ull << 32 | (u64)WIN_FILE_BUILD << 16; } return 0; }
W(comctl32, GetMUILanguage) { return WIN("kernel32", "GetUserDefaultUILanguage", 0); }
W(comctl32, InitMUILanguage) { return 0; }
W(comctl32, RegisterClassNameW) { return 1; }                                                        // mọi lớp đã đăng ký sẵn
W(comctl32, GetEffectiveClientRect) { Rect *r = P(Rect, 1); const i32 *p = P(i32, 2); if (!r) return 0; U32W("GetClientRect", arg(c, 0), (u64)r); for (p += 2; p[0]; p += 2) { const u64 h = U32W("GetDlgItem", arg(c, 0), (u64)p[1]); Rect k; if (h && U32W("IsWindowVisible", h)) { U32W("GetWindowRect", h, (u64)&k); U32W("MapWindowPoints", 0, arg(c, 0), (u64)&k, 2); Rect o = *r; if (k.r - k.l >= r->r - r->l) { if (k.t <= r->t) o.t = k.b; else o.b = k.t; } else if (k.l <= r->l) o.l = k.r; else o.r = k.l; *r = o; } } return 0; }
W(comctl32, ShowHideMenuCtl) { const i32 *p = P(i32, 2); const u64 menu = U32W("GetMenu", arg(c, 0)); for (; p && p[0]; p += 2) if ((u32)p[0] == U32(1)) { const u32 st = (u32)U32W("GetMenuState", menu, U32(1), 0); const bool on = !(st & 8); U32W("CheckMenuItem", menu, U32(1), on ? 8 : 0); const u64 h = U32W("GetDlgItem", arg(c, 0), (u64)p[1]); if (h) U32W("ShowWindow", h, on ? 5 : 0); return 1; } return 0; }
W(comctl32, MenuHelp) { u16 b[256] = { 0 }; if (U32(0) == 0x11f && !((U32(1) >> 16) & 0x10)) U32W("LoadStringW", arg(c, 4), U32(1) & 0xffff, (u64)b, 256); if (arg(c, 5)) U32W("SendMessageW", arg(c, 5), 0x40b, 0xff, (u64)b); return 0; }
W(comctl32, MakeDragList) { return U32W("IsWindow", arg(c, 0)) != 0; }
W(comctl32, LBItemFromPt) { Pt p = { (i32)arg(c, 1), (i32)(arg(c, 1) >> 32) }; Rect r; U32W("ScreenToClient", arg(c, 0), (u64)&p); U32W("GetClientRect", arg(c, 0), (u64)&r); if (!rect_has(r, p.x, p.y)) return ~0u; const i32 n = (i32)U32W("SendMessageW", arg(c, 0), 0x18b, 0, 0); for (i32 i = (i32)U32W("SendMessageW", arg(c, 0), 0x18e, 0, 0); i < n; i++) { Rect k; if ((i32)U32W("SendMessageW", arg(c, 0), 0x198, (u64)i, (u64)&k) < 0) break; if (rect_has(k, p.x, p.y)) return (u64)i; } return ~0u; }
W(comctl32, DrawInsert) { return 0; }
typedef struct { u32 max, flags; u64 root; u16 key[260]; int n; u16 *it[64]; } Mru;
W(comctl32, CreateMRUListW) { const u8 *i = P(u8, 0); if (!i) return 0; Mru *m = calloc(1, sizeof *m); if (!m) return 0; m->max = MIN(*(const u32 *)(const void *)(i + 4), 64u); m->flags = *(const u32 *)(const void *)(i + 8); m->root = *(const u64 *)(const void *)(i + 16); const u16 *k = *(u16 *const *)(const void *)(i + 24); if (k) memcpy(m->key, k, MIN(wlen(k), (size_t)259) * 2); u64 h = 0; if (!WIN("advapi32", "RegCreateKeyExW", m->root, (u64)m->key, 0, 0, 0, 0x2001f, 0, (u64)&h, 0)) { for (u32 j = 0; j < m->max; j++) { u16 nm[2] = { (u16)('a' + j), 0 }, v[520] = { 0 }; u32 z = 1038; if (WIN("advapi32", "RegQueryValueExW", h, (u64)nm, 0, 0, (u64)v, (u64)&z)) break; const size_t q = wlen(v) + 1; m->it[m->n] = malloc(q * 2); memcpy(m->it[m->n++], v, q * 2); } WIN("advapi32", "RegCloseKey", h); } return (u64)m; }
W(comctl32, AddMRUStringW) { Mru *m = P(Mru, 0); const u16 *s = P(u16, 1); if (!m || !s) return ~0u; int at = 0; while (at < m->n && WIN("kernel32", "lstrcmpiW", (u64)m->it[at], (u64)s)) at++; u16 *n; if (at < m->n) n = m->it[at]; else { const size_t q = (wlen(s) + 1) * 2; n = malloc(q); memcpy(n, s, q); if (m->n < (int)m->max) at = m->n++; else free(m->it[at = m->n - 1]); } memmove(m->it + 1, m->it, (size_t)at * 8); m->it[0] = n; u64 h = 0; if (!WIN("advapi32", "RegCreateKeyExW", m->root, (u64)m->key, 0, 0, 0, 0x2001f, 0, (u64)&h, 0)) { for (int j = 0; j < m->n; j++) { u16 nm[2] = { (u16)('a' + j), 0 }; WIN("advapi32", "RegSetValueExW", h, (u64)nm, 0, 1, (u64)m->it[j], (wlen(m->it[j]) + 1) * 2); } WIN("advapi32", "RegCloseKey", h); } return 0; }
W(comctl32, EnumMRUListW) { const Mru *m = P(Mru, 0); const i32 i = I32(1); if (!m) return ~0u; if (i < 0 || !P(u16, 2)) return (u64)m->n; if (i >= m->n) return ~0u; const u32 n = (u32)wlen(m->it[i]), k = MIN(n, U32(3) ? U32(3) - 1 : 0); if (U32(3)) memcpy(P(u16, 2), m->it[i], k * 2), P(u16, 2)[k] = 0; return n; }
W(comctl32, FreeMRUList) { Mru *m = P(Mru, 0); if (m) { for (int i = 0; i < m->n; i++) free(m->it[i]); free(m); } return 1; }
static struct { u64 il, wnd; i32 i, hx, hy, x, y; bool on, show; } dragging;
W(comctl32, ImageList_BeginDrag) { if (dragging.on || !arg(c, 0)) return 0; dragging = (typeof(dragging)){ .il = arg(c, 0), .i = I32(1), .hx = I32(2), .hy = I32(3), .on = true }; return 1; }
W(comctl32, ImageList_EndDrag) { dragging.on = false; return 0; }
W(comctl32, ImageList_DragEnter) { if (!dragging.on) return 0; dragging.wnd = arg(c, 0); dragging.x = I32(1); dragging.y = I32(2); dragging.show = true; return 1; }
W(comctl32, ImageList_DragMove) { if (!dragging.on) return 0; dragging.x = I32(0); dragging.y = I32(1); return 1; }
W(comctl32, ImageList_DragLeave) { const bool y = dragging.on && dragging.wnd == arg(c, 0); dragging.show = false; return y; }
W(comctl32, ImageList_DragShowNolock) { dragging.show = U32(0) != 0; return dragging.on; }
W(comctl32, ImageList_GetDragImage) { if (P(Pt, 0)) *P(Pt, 0) = (Pt){ dragging.x, dragging.y }; if (P(Pt, 1)) *P(Pt, 1) = (Pt){ dragging.hx, dragging.hy }; return dragging.on ? dragging.il : 0; }
W(comctl32, ImageList_SetDragCursorImage) { return dragging.on; }
W(comctl32, ImageList_AddIcon) { return CC32("ImageList_ReplaceIcon", arg(c, 0), ~0ull, arg(c, 1)); }
W(comctl32, ImageList_GetImageRect) { i32 w = 0, h = 0; Rect *r = P(Rect, 2) ? P(Rect, 2) : NULL; u8 inf[40] = { 0 }; if (!r) return 0; return CC32("ImageList_GetIconSize", arg(c, 0), (u64)&w, (u64)&h) && CC32("ImageList_GetImageInfo", arg(c, 0), U32(1), (u64)inf) ? (memcpy(r, inf + 24, 16), 1) : 0; }
W(comctl32, ImageList_SetOverlayImage) { return arg(c, 0) && I32(1) >= 0 && I32(1) < (i32)CC32("ImageList_GetImageCount", arg(c, 0)) && I32(2) >= 1 && I32(2) <= 15; }
W(comctl32, ImageList_SetFilter) { return 0; }
W(comctl32, ImageList_GetFlags) { return arg(c, 0) ? 0x21 : 0; }
W(comctl32, ImageList_SetFlags) { return 0; }
W(comctl32, ImageList_Copy) { if (arg(c, 0) != arg(c, 2)) return 0; const i32 n = (i32)CC32("ImageList_GetImageCount", arg(c, 0)); if (I32(1) < 0 || I32(3) < 0 || I32(1) >= n || I32(3) >= n) return 0; const u64 a = CC32("ImageList_GetIcon", arg(c, 0), I32(3), 1), b = U32(4) & 1 ? CC32("ImageList_GetIcon", arg(c, 0), I32(1), 1) : 0; CC32("ImageList_ReplaceIcon", arg(c, 0), I32(1), a); if (b) CC32("ImageList_ReplaceIcon", arg(c, 0), I32(3), b); U32W("DestroyIcon", a); if (b) U32W("DestroyIcon", b); return 1; }
W(comctl32, ImageList_Merge) { i32 w = 0, h = 0, w2 = 0, h2 = 0; if (!CC32("ImageList_GetIconSize", arg(c, 0), (u64)&w, (u64)&h) || !CC32("ImageList_GetIconSize", arg(c, 2), (u64)&w2, (u64)&h2)) return 0; const i32 dx = I32(4), dy = I32(5), W_ = MAX(w, dx + w2) - MIN(0, dx), H = MAX(h, dy + h2) - MIN(0, dy); const u64 il = CC32("ImageList_Create", (u64)W_, (u64)H, 0x21, 1, 1), dc = G32("CreateCompatibleDC", 0); u8 bi[40] = { 40 }; ((i32 *)(void *)bi)[1] = W_; ((i32 *)(void *)bi)[2] = -H; bi[12] = 1; bi[14] = 32; u64 px = 0; const u64 bm = G32("CreateDIBSection", dc, (u64)bi, 0, (u64)&px, 0, 0), old = G32("SelectObject", dc, bm); CC32("ImageList_Draw", arg(c, 0), I32(1), dc, (u64)(i64)-MIN(0, dx), (u64)(i64)-MIN(0, dy), 1); CC32("ImageList_Draw", arg(c, 2), I32(3), dc, (u64)(i64)MAX(0, dx), (u64)(i64)MAX(0, dy), 1); G32("SelectObject", dc, old); CC32("ImageList_Add", il, bm, 0); G32("DeleteObject", bm); G32("DeleteDC", dc); return il; }
W(comctl32, ImageList_Read) { return 0; }
W(comctl32, ImageList_Write) { return 0; }
W(comctl32, HIMAGELIST_QueryInterface) { if (P(u64, 2)) *P(u64, 2) = 0; return arg(c, 0) ? E_NOINTERFACE : E_INVALIDARG; }
W(comctl32, CreateMappedBitmap) { return U32W("LoadImageW", arg(c, 0), arg(c, 1), 0, 0, 0, 0x2000 | 0x1000); } // LR_CREATEDIBSECTION, LR_LOADMAP3DCOLORS
W(comctl32, CreateToolbar) { return CC32("CreateToolbarEx", arg(c, 0), U32(1), U32(2), U32(3), arg(c, 4), U32(5), arg(c, 6), U32(7), 0, 0, 0, 0, 20); }

// ======== uxtheme: máy ở chế độ không theme. Mọi hàm nhận HTHEME trả E_HANDLE, hàm hệ thống trả giá trị cổ điển ========
W(uxtheme, GetThemeBool) { return E_HANDLE; }
W(uxtheme, GetThemeEnumValue) { return E_HANDLE; }
W(uxtheme, GetThemeFilename) { if (P(u16, 4) && U32(5)) *P(u16, 4) = 0; return E_HANDLE; }
W(uxtheme, GetThemeIntList) { return E_HANDLE; }
W(uxtheme, GetThemePosition) { return E_HANDLE; }
W(uxtheme, GetThemePropertyOrigin) { if (P(u32, 4)) *P(u32, 4) = 4; return E_HANDLE; }                 // PO_NOTFOUND
W(uxtheme, GetThemeRect) { return E_HANDLE; }
W(uxtheme, GetThemeStream) { if (P(u64, 4)) *P(u64, 4) = 0; return E_HANDLE; }
W(uxtheme, GetThemeString) { if (P(u16, 4) && U32(5)) *P(u16, 4) = 0; return E_HANDLE; }
W(uxtheme, GetThemeBitmap) { if (P(u64, 5)) *P(u64, 5) = 0; return E_HANDLE; }
W(uxtheme, GetThemeTextMetrics) { return E_HANDLE; }
W(uxtheme, GetThemeBackgroundRegion) { if (P(u64, 5)) *P(u64, 5) = 0; return E_HANDLE; }
W(uxtheme, HitTestThemeBackground) { return E_HANDLE; }
W(uxtheme, DrawThemeIcon) { return E_HANDLE; }
W(uxtheme, GetThemeDocumentationProperty) { if (P(u16, 2) && U32(3)) *P(u16, 2) = 0; return E_NOTFOUND; }
W(uxtheme, GetThemeSysBool) { return 0; } // TMT_FLATMENUS: kiểu cổ điển không phẳng
W(uxtheme, GetThemeSysColorBrush) { return U32W("GetSysColorBrush", U32(1)); }
W(uxtheme, GetThemeSysInt) { if (P(i32, 2)) *P(i32, 2) = 0; return E_HANDLE; }
W(uxtheme, GetThemeSysString) { if (P(u16, 2) && U32(3)) *P(u16, 2) = 0; return E_HANDLE; }
W(uxtheme, IsThemeDialogTextureEnabled) { return 0; }
W(uxtheme, GetBufferedPaintBits) { if (P(u64, 1)) *P(u64, 1) = 0; if (P(i32, 2)) *P(i32, 2) = 0; return E_HANDLE; }
W(uxtheme, GetBufferedPaintDC) { return 0; }
W(uxtheme, GetBufferedPaintTargetDC) { return 0; }
W(uxtheme, GetBufferedPaintTargetRect) { return E_HANDLE; }
W(uxtheme, BufferedPaintClear) { return E_HANDLE; }
W(uxtheme, BufferedPaintRenderAnimation) { return 0; }
W(uxtheme, BeginBufferedAnimation) { if (P(u64, 6)) *P(u64, 6) = 0; if (P(u64, 7)) *P(u64, 7) = 0; return 0; }
W(uxtheme, EndBufferedAnimation) { return E_HANDLE; }
W(uxtheme, GetImmersiveUserColorSetPreference) { return 0; }
W(uxtheme, GetImmersiveColorFromColorSetEx) { return 0xFFD77800u; }                                   // màu nhấn mặc định của Windows 10
W(dwmapi, DwmAttachMilContent) { return E_NOTIMPL; }
W(dwmapi, DwmDetachMilContent) { return E_NOTIMPL; }
W(dwmapi, DwmGetGraphicsStreamClient) { return E_NOTIMPL; }
W(dwmapi, DwmGetGraphicsStreamTransformHint) { return E_NOTIMPL; }
W(dwmapi, DwmGetTransportAttributes) { if (!P(u32, 0) || !P(u32, 1) || !P(u32, 2)) return E_INVALIDARG; *P(u32, 0) = 0; *P(u32, 1) = 0; *P(u32, 2) = 0; return 0; }
W(dwmapi, DwmSetPresentParameters) { return U32W("IsWindow", arg(c, 0)) ? 0 : E_HANDLE; }
W(dwmapi, DwmShowContact) { return 0; }
W(dwmapi, DwmModifyPreviousDxFrameDuration) { return E_NOTIMPL; } // Windows 8.1 trở đi luôn trả mã này
W(dwmapi, DwmSetDxFrameDuration) { return E_NOTIMPL; }
W(uxtheme, BeginPanningFeedback) { return U32W("IsWindow", arg(c, 0)) != 0; } // phản hồi kéo quá đà chỉ là hiệu ứng, cửa sổ không phải dời
W(uxtheme, UpdatePanningFeedback) { return U32W("IsWindow", arg(c, 0)) != 0; }
W(uxtheme, EndPanningFeedback) { return U32W("IsWindow", arg(c, 0)) != 0; }
W(msimg32, DllInitialize) { return 1; }
W(msimg32, vSetDdrawflag) { return 0; }

// ======== imm32: khối IMCC và các hàm quanh bộ gõ. Chữ từ bàn phím mềm đã ghép dấu xong mới tới ========
typedef struct { u32 magic, n, locks, pad; } Imcc;
static Imcc *imcc(u64 h) { Imcc *p = h ? (Imcc *)h - 1 : NULL; return p && proc_size(p) != ~0ull && p->magic == 0x43434d49 ? p : NULL; }
W(imm32, ImmCreateIMCC) { const u32 n = MAX(U32(0), 4u); Imcc *p = proc_alloc(sizeof *p + n, true); if (!p) return 0; p->magic = 0x43434d49; p->n = n; return (u64)(p + 1); }
W(imm32, ImmDestroyIMCC) { Imcc *p = imcc(arg(c, 0)); if (p) p->magic = 0, proc_free(p); return p ? 0 : arg(c, 0); }
W(imm32, ImmReSizeIMCC) { Imcc *p = imcc(arg(c, 0)); if (!p || p->locks) return 0; const u32 old = p->n, n = U32(1); Imcc *q = proc_realloc(p, sizeof *p + (u64)n); if (!q) return 0; if (n > old) memset((u8 *)(q + 1) + old, 0, n - old); q->n = n; return (u64)(q + 1); }
W(imm32, ImmGetIMCCSize) { const Imcc *p = imcc(arg(c, 0)); return p ? p->n : 0; }
W(imm32, ImmGetIMCCLockCount) { const Imcc *p = imcc(arg(c, 0)); return p ? p->locks : 0; }
W(imm32, ImmGetIMCLockCount) { return 0; }
W(imm32, ImmDisableIme) { return 1; }
W(imm32, ImmDisableLegacyIME) { return 1; }
W(imm32, ImmEnumInputContext) { return 1; }
W(imm32, ImmActivateLayout) { return U32W("ActivateKeyboardLayout", arg(c, 0), 0) != 0; }
W(imm32, ImmFreeLayout) { return 1; }
W(imm32, ImmLoadIME) { return 0; }                                                                    // bàn phím này không có tệp IME
W(imm32, ImmConfigureIMEW) { return 0; }
W(imm32, ImmConfigureIMEA) { return 0; }
W(imm32, ImmInstallIMEW) { return BAD(2); }
W(imm32, ImmInstallIMEA) { return BAD(2); }
W(imm32, ImmEnumRegisterWordW) { return 0; }
W(imm32, ImmEnumRegisterWordA) { return 0; }
W(imm32, ImmRegisterWordW) { return 0; }
W(imm32, ImmRegisterWordA) { return 0; }
W(imm32, ImmUnregisterWordW) { return 0; }
W(imm32, ImmUnregisterWordA) { return 0; }
W(imm32, ImmGetRegisterWordStyleW) { return 0; }
W(imm32, ImmGetRegisterWordStyleA) { return 0; }
W(imm32, ImmGetConversionListW) { return 0; }
W(imm32, ImmGetConversionListA) { return 0; }
W(imm32, ImmGetCandidateListCountA) { if (P(u32, 1)) *P(u32, 1) = 0; return 0; }
W(imm32, ImmGetGuideLineA) { return 0; }
W(imm32, ImmGetImeMenuItemsW) { return 0; }
W(imm32, ImmGetImeMenuItemsA) { return 0; }
W(imm32, ImmGetHotKey) { return 0; }
W(imm32, ImmGenerateMessage) { return arg(c, 0) != 0; }
W(imm32, ImmProcessKey) { return 0; }
W(imm32, ImmTranslateMessage) { return 0; }
W(imm32, ImmSetActiveContext) { return U32W("IsWindow", arg(c, 0)) != 0; }
W(imm32, ImmRequestMessageW) { return 0; }
W(imm32, ImmRequestMessageA) { return 0; }
W(imm32, ImmCreateSoftKeyboard) { return 0; }
W(imm32, ImmDestroySoftKeyboard) { return 0; }
W(imm32, ImmShowSoftKeyboard) { return 0; }
static Pt imm_status; static bool imm_status_set;
W(imm32, ImmSetStatusWindowPos) { if (!arg(c, 0) || !P(Pt, 1)) return 0; imm_status = *P(Pt, 1); imm_status_set = true; return 1; }
W(imm32, ImmGetStatusWindowPos) { if (!arg(c, 0) || !P(Pt, 1) || !imm_status_set) return 0; *P(Pt, 1) = imm_status; return 1; }
static u64 imm_font(Cpu *c, bool w) { if (!arg(c, 0) || !P(void, 1)) return 0; return G32(w ? "GetObjectW" : "GetObjectA", G32("GetStockObject", 17), w ? 92 : 60, arg(c, 1)) != 0; }
W(imm32, ImmGetCompositionFontW) { return imm_font(c, true); }
W(imm32, ImmGetCompositionFontA) { return imm_font(c, false); }
W(imm32, CtfImmIsCiceroEnabled) { return 0; }
W(imm32, CtfImmHideToolbarWnd) { return 0; }
W(imm32, CtfImmRestoreToolbarWnd) { return 0; }

// ======== usp10 và bản cùng tên trong gdi32: lớp OpenType rút gọn, một kịch bản "DFLT" ========
#define T4(a, b, c_, d) ((u32)(a) | (u32)(b) << 8 | (u32)(c_) << 16 | (u32)(d) << 24)
static u32 tags(u32 *o, u32 cap, u32 *n, u32 tag) { if (!o || !n) return E_INVALIDARG; *n = 1; if (!cap) return E_OUTOFMEMORY; o[0] = tag; return 0; }
W(usp10, ScriptGetFontScriptTags) { return tags(P(u32, 4), U32(3), P(u32, 5), T4('D', 'F', 'L', 'T')); }
W(usp10, ScriptGetFontLanguageTags) { return tags(P(u32, 5), U32(4), P(u32, 6), T4('d', 'f', 'l', 't')); }
W(usp10, ScriptGetFontFeatureTags) { if (!P(u32, 7)) return E_INVALIDARG; *P(u32, 7) = 0; return 0; }
W(usp10, ScriptGetFontAlternateGlyphs) { if (!P(u32, 8)) return E_INVALIDARG; *P(u32, 8) = 0; return 0; }
W(usp10, ScriptItemizeOpenType) { const u32 r = (u32)WIN("usp10", "ScriptItemize", arg(c, 0), U32(1), U32(2), arg(c, 3), arg(c, 4), arg(c, 5), arg(c, 7)); if (!r && P(u32, 6) && P(u32, 7)) for (i32 i = 0; i < *P(i32, 7); i++) P(u32, 6)[i] = T4('D', 'F', 'L', 'T'); return r; }
W(usp10, ScriptJustify) { // (va, bề rộng, số, thêm bao nhiêu, khoảng nối nhỏ nhất, ra): chia đều vào khoảng trắng, không có thì vào mọi chữ
    const u16 *va = P(u16, 0); const i32 *ad = P(i32, 1); i32 *o = P(i32, 5); const i32 n = I32(2); i32 d = I32(3), k = 0; if (!va || !ad || !o || n < 0) return E_INVALIDARG; for (i32 i = 0; i < n; i++) { o[i] = ad[i]; k += (va[i] & 15) == 4 || (va[i] & 15) == 2; } const bool sp = k > 0; if (!sp) k = MAX(n - 1, 1); for (i32 i = 0; i < n && k > 0; i++) if (sp ? (va[i] & 15) == 4 || (va[i] & 15) == 2 : i < n - 1) { const i32 s = d / k; o[i] += s; d -= s; k--; } return 0; }
W(usp10, ScriptApplyLogicalWidth) { // (dx, số chữ, số hình, cụm, va, bề rộng, sa, *abc, ra)
    const i32 *dx = P(i32, 0); const u16 *cl = P(u16, 3); const i32 nc = I32(1), ng = I32(2); i32 *o = P(i32, 8); if (!dx || !cl || !o || nc < 0 || ng < 0) return E_INVALIDARG; memset(o, 0, (size_t)ng * 4); for (i32 i = 0; i < nc; i++) if (cl[i] < ng) o[cl[i]] += dx[i]; if (P(i32, 7)) { i32 s = 0; for (i32 i = 0; i < ng; i++) s += o[i] - (P(i32, 5) ? P(i32, 5)[i] : 0); P(i32, 7)[1] += s; } return 0; }
W(usp10, ScriptShapeOpenType) { // bỏ lớp thẻ rồi dùng ScriptShape
    const u32 n = U32(9), cap = U32(10); u16 *va = calloc(cap + 1, 2); if (!va) return E_OUTOFMEMORY; const u32 r = (u32)WIN("usp10", "ScriptShape", arg(c, 0), arg(c, 1), arg(c, 8), n, cap, arg(c, 2), arg(c, 13), arg(c, 11), (u64)va, arg(c, 15)); if (!r) { if (P(u16, 12)) memset(P(u16, 12), 0, n * 2ull); if (P(u32, 14) && P(i32, 15)) for (i32 i = 0; i < *P(i32, 15); i++) P(u32, 14)[i] = va[i]; } free(va); return r; }
W(usp10, ScriptPlaceOpenType) { const u32 n = U32(14 - 1); u16 *va = calloc(n + 1, 2); if (!va) return E_OUTOFMEMORY; const u32 *gp = P(u32, 12); for (u32 i = 0; gp && i < n; i++) va[i] = (u16)gp[i]; const u32 r = (u32)WIN("usp10", "ScriptPlace", arg(c, 0), arg(c, 1), arg(c, 11), n, (u64)va, arg(c, 2), arg(c, 14), arg(c, 15), arg(c, 16)); free(va); return r; }
FWD(gdi32, ScriptApplyLogicalWidth, "usp10", ScriptApplyLogicalWidth, 9)
FWD(gdi32, ScriptGetFontAlternateGlyphs, "usp10", ScriptGetFontAlternateGlyphs, 9)
FWD(gdi32, ScriptGetFontFeatureTags, "usp10", ScriptGetFontFeatureTags, 8)
FWD(gdi32, ScriptGetFontLanguageTags, "usp10", ScriptGetFontLanguageTags, 7)
FWD(gdi32, ScriptGetFontScriptTags, "usp10", ScriptGetFontScriptTags, 6)
FWD(gdi32, ScriptItemizeOpenType, "usp10", ScriptItemizeOpenType, 8)
FWD(gdi32, ScriptJustify, "usp10", ScriptJustify, 6)
W(gdi32, ScriptShapeOpenType) { return c2_usp10_ScriptShapeOpenType(c); }
W(gdi32, ScriptPlaceOpenType) { return c2_usp10_ScriptPlaceOpenType(c); }
