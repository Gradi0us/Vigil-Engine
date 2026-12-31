// d3d8.dll: SDK hiện nay không còn d3d8.h nên gọi thẳng theo số thứ tự trong bảng hàm (thứ tự công bố của DirectX 8.1).
#include "probe.h"
#include <objbase.h>
#pragma comment(lib, "user32.lib")
#define VT(o, k) ((*(void ***)(o))[k])
#define F0(o, k) (((ULONG (WINAPI *)(void *))VT(o, k))(o))
#define F1(o, k, a) (((HRESULT (WINAPI *)(void *, ULONG_PTR))VT(o, k))(o, (ULONG_PTR)(a)))
#define F2(o, k, a, b) (((HRESULT (WINAPI *)(void *, ULONG_PTR, ULONG_PTR))VT(o, k))(o, (ULONG_PTR)(a), (ULONG_PTR)(b)))
#define F3(o, k, a, b, c) (((HRESULT (WINAPI *)(void *, ULONG_PTR, ULONG_PTR, ULONG_PTR))VT(o, k))(o, (ULONG_PTR)(a), (ULONG_PTR)(b), (ULONG_PTR)(c)))
#define F4(o, k, a, b, c, d) (((HRESULT (WINAPI *)(void *, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR))VT(o, k))(o, (ULONG_PTR)(a), (ULONG_PTR)(b), (ULONG_PTR)(c), (ULONG_PTR)(d)))
#define F5(o, k, a, b, c, d, e) (((HRESULT (WINAPI *)(void *, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR))VT(o, k))(o, (ULONG_PTR)(a), (ULONG_PTR)(b), (ULONG_PTR)(c), (ULONG_PTR)(d), (ULONG_PTR)(e)))
#define F6(o, k, a, b, c, d, e, f) (((HRESULT (WINAPI *)(void *, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR))VT(o, k))(o, (ULONG_PTR)(a), (ULONG_PTR)(b), (ULONG_PTR)(c), (ULONG_PTR)(d), (ULONG_PTR)(e), (ULONG_PTR)(f)))
#define F7(o, k, a, b, c, d, e, f, g) (((HRESULT (WINAPI *)(void *, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR, ULONG_PTR))VT(o, k))(o, (ULONG_PTR)(a), (ULONG_PTR)(b), (ULONG_PTR)(c), (ULONG_PTR)(d), (ULONG_PTR)(e), (ULONG_PTR)(f), (ULONG_PTR)(g)))
// Clear có một số thực (Z) ở giữa
#define CLEAR(o, n, r, fl, col, z, st) (((HRESULT (WINAPI *)(void *, DWORD, const void *, DWORD, DWORD, float, DWORD))VT(o, 36))(o, n, r, fl, col, z, st))
#define REL(o) do { if (o) { F0(o, 2); (o) = NULL; } } while (0)
typedef struct { UINT w, h, fmt, count, ms, swap; HWND wnd; BOOL windowed, autods; UINT dsfmt; DWORD flags; UINT hz, interval; } PP8;
typedef struct { INT pitch; void *bits; } LR8;
typedef struct { UINT fmt, type, usage, pool, size, ms, w, h; } SD8;
typedef struct { UINT w, h, hz, fmt; } DM8;
enum { X8 = 22, A8 = 21, R565 = 23 };
static void *o8, *dv; static HWND wnd;

static void *d3d8_new(UINT v) { HMODULE m = LoadLibraryA("d3d8.dll"); void *(WINAPI *f)(UINT); if (!m) return NULL; *(FARPROC *)&f = GetProcAddress(m, "Direct3DCreate8"); return f ? f(v) : NULL; }
static void pp8(PP8 *p) { memset(p, 0, sizeof *p); p->w = p->h = 64; p->fmt = X8; p->count = 1; p->swap = 1; p->wnd = wnd; p->windowed = TRUE; p->flags = 1; }
static int open8(const char *sec) { PP8 p; WNDCLASSA wc; o8 = d3d8_new(220); dv = NULL; if (!o8) { P_SKIP(sec); return 0; } memset(&wc, 0, sizeof wc); wc.lpfnWndProc = DefWindowProcA; wc.hInstance = GetModuleHandleA(NULL); wc.lpszClassName = "VigilProbeD8"; RegisterClassA(&wc); wnd = CreateWindowA("VigilProbeD8", "p", WS_POPUP | WS_VISIBLE, 10, 10, 64, 64, NULL, NULL, wc.hInstance, NULL); pp8(&p); if (F6(o8, 15, 0, 1, wnd, 0x40, &p, &dv) < 0) { pp8(&p); if (F6(o8, 15, 0, 1, wnd, 0x20, &p, &dv) < 0) { P_SKIP(sec); dv = NULL; REL(o8); DestroyWindow(wnd); return 0; } } return 1; }
static void close8(void) { REL(dv); REL(o8); DestroyWindow(wnd); }
static DWORD bb(int x, int y) { void *b = NULL, *s = NULL; LR8 l; DWORD v = 0xdeadbeef; if (F3(dv, 16, 0, 0, &b) < 0) return v; if (F4(dv, 27, 64, 64, X8, &s) >= 0) { if (F5(dv, 28, b, 0, 0, s, 0) >= 0 && F3(s, 9, &l, 0, 0x10) >= 0) { v = ((DWORD *)((BYTE *)l.bits + (size_t)l.pitch * y))[x] & 0xffffff; F0(s, 10); } REL(s); } REL(b); return v; }
static void P_C(const char *n, DWORD got, DWORD ideal) { int k, ok = 1; for (k = 0; k < 24; k += 8) { int d = (int)(got >> k & 255) - (int)(ideal >> k & 255); if (d > 2 || d < -2) ok = 0; } printf("%s = %06lx\n", n, (unsigned long)(ok ? ideal : got)); }

static void object(void) {
    static const UINT v[] = { 0, 120, 219, 220, 221, 32 }; int k; char n[32]; void *o; DM8 m; BYTE id[1200]; UINT cnt; static const GUID iid8 = { 0x1DD9E8DA, 0x1C77, 0x4D40, { 0xB0, 0xCF, 0x98, 0xFE, 0xFD, 0xFF, 0x95, 0x12 } }, iid9 = { 0x81BDCBCA, 0x64D4, 0x426D, { 0xAE, 0x8D, 0xAD, 0x01, 0x47, 0xF4, 0x27, 0x5C } }; void *q; if (!LoadLibraryA("d3d8.dll")) { P_SKIP("object"); return; }
    for (k = 0; k < 6; k++) { o = d3d8_new(v[k]); sprintf(n, "create_%u", v[k]); P_NUM(n, o != NULL); REL(o); } if (!(o = d3d8_new(220))) return; P_NUM("addref", F0(o, 1)); P_NUM("release", F0(o, 2)); q = NULL; P_HR("qi_8", F2(o, 0, &iid8, &q)); REL(q); P_HR("qi_9", F2(o, 0, &iid9, &q)); REL(q); if (F0(o, 4) > 0) { memset(id, 0, sizeof id); P_HR("ident", F3(o, 5, 0, 2, id)); P_NUM("ident_text", id[512] != 0); cnt = F1(o, 6, 0); P_NUM("modes_some", cnt > 0); P_HR("mode0", F3(o, 7, 0, 0, &m)); P_NUM("mode0_ok", m.w >= 320 && m.h >= 200); P_HR("mode_past_end", F3(o, 7, 0, cnt, &m)); P_HR("display_mode", F2(o, 8, 0, &m)); P_NUM("display_format", m.fmt); P_HR("display_bad_adapter", F2(o, 8, 77, &m)); } else P_SKIP("adapter"); P_NUM("final", F0(o, 2));
}

static void basics(void) {
    void *t = NULL, *s = NULL, *q = NULL, *a = NULL, *b = NULL; LR8 l; SD8 d; DWORD v, tok; PP8 p; RECT r = { 0, 0, 8, 8 }; POINT pt = { 4, 4 }; UINT vh = 0, st = 9; void *vb = NULL; if (!open8("basics")) return;
    P_HR("tcl", F0(dv, 3)); P_NUM("texmem_positive", F0(dv, 4) > 0); P_HR("clear", CLEAR(dv, 0, NULL, 1, 0xff336699, 1.0f, 0)); P_C("clear_px", bb(5, 5), 0x336699); P_HR("present", F4(dv, 15, 0, 0, 0, 0)); P_HR("texture", F7(dv, 20, 16, 16, 0, 0, A8, 1, &t)); if (t) { P_NUM("texture_levels", F0(t, 13)); P_HR("level_desc", F2(t, 14, 1, &d)); P_NUM("level_desc_w", d.w); P_NUM("level_desc_size", d.size); P_HR("lock", F4(t, 16, 0, &l, 0, 0)); P_NUM("pitch", l.pitch); P_HR("unlock", F1(t, 17, 0)); P_HR("surface", F2(t, 15, 0, &s)); if (s) { P_HR("surface_desc", F1(s, 8, &d)); P_NUM("surface_size", d.size); REL(s); } P_HR("settexture", F2(dv, 61, 0, t)); P_HR("gettexture", F2(dv, 60, 0, &q)); P_NUM("gettexture_same", q == t); REL(q); F2(dv, 61, 0, 0); REL(t); }
    P_HR("image_surface", F4(dv, 27, 16, 16, A8, &a)); F4(dv, 27, 16, 16, A8, &b); if (a && b) { F1(a, 8, &d); P_NUM("image_pool", d.pool); F3(a, 9, &l, 0, 0); *(DWORD *)l.bits = 0x12345678; F0(a, 10); P_HR("copyrects", F5(dv, 28, a, &r, 1, b, &pt)); F3(b, 9, &l, 0, 0x10); P_NUM("copyrects_px", ((DWORD *)((BYTE *)l.bits + (size_t)l.pitch * 4))[4]); F0(b, 10); P_HR("copyrects_self", F5(dv, 28, a, &r, 1, a, &pt)); } REL(a); REL(b); F4(dv, 27, 16, 16, R565, &a); F4(dv, 27, 16, 16, A8, &b); if (a && b) P_HR("copyrects_format", F5(dv, 28, a, 0, 0, b, 0)); REL(a); REL(b);
    P_HR("rs_set", F2(dv, 50, 137, 0)); v = 5; P_HR("rs_get", F2(dv, 51, 137, &v)); P_NUM("rs_value", v); F2(dv, 50, 47, 3); F2(dv, 51, 47, &v); P_NUM("rs_zbias", v); F3(dv, 62, 0, 16, &v); P_NUM("tss_magfilter_default", v); F3(dv, 62, 0, 13, &v); P_NUM("tss_addressu_default", v); F3(dv, 62, 0, 21, &v); P_NUM("tss_aniso_default", v); P_HR("block_begin", F0(dv, 52)); F2(dv, 50, 34, 0x777); tok = 0; P_HR("block_end", F1(dv, 53, &tok)); P_NUM("block_token", tok != 0); F2(dv, 50, 34, 0); P_HR("block_apply", F1(dv, 54, tok)); F2(dv, 51, 34, &v); P_NUM("block_applied", v); P_HR("block_delete", F1(dv, 56, tok)); P_HR("block_apply_deleted", F1(dv, 54, tok + 100)); P_HR("block_create", F2(dv, 57, 1, &tok)); F1(dv, 56, tok);
    { static const DWORD decl[] = { 0x20000000, 0x40020000, 0xffffffff }, code[] = { 0xfffe0101, 0x00000001, 0xc00f0000, 0x90e40000, 0x0000ffff }, pc[] = { 0xffff0101, 0x00000001, 0x800f0000, 0x90e40000, 0x0000ffff }; DWORD h = 0, g = 0, n = 0; P_HR("vs_create", F4(dv, 75, decl, code, &h, 0)); P_NUM("vs_handle_odd", h & 1); P_HR("vs_set", F1(dv, 76, h)); F1(dv, 77, &g); P_NUM("vs_get_same", g == h); P_HR("vs_decl_size", F3(dv, 81, h, 0, &n)); P_NUM("vs_decl_bytes", n); P_HR("vs_set_fvf", F1(dv, 76, 0x44)); P_HR("vs_delete", F1(dv, 78, h)); P_HR("vs_set_bad", F1(dv, 76, 0x12345671)); h = 0; P_HR("ps_create", F2(dv, 87, pc, &h)); P_HR("ps_set", F1(dv, 88, h)); P_HR("ps_set_0", F1(dv, 88, 0)); P_HR("ps_delete", F1(dv, 90, h)); }
    P_HR("vb", F5(dv, 23, 64, 0, 0, 1, &vb)); if (vb) { P_HR("stream", F3(dv, 83, 0, vb, 16)); q = NULL; F3(dv, 84, 0, &q, &st); P_NUM("stream_stride", st); REL(q); F3(dv, 83, 0, 0, 0); REL(vb); } (void)vh; P_HR("rt_lockable", F6(dv, 25, 16, 16, X8, 0, 1, &a)); if (a) { P_HR("rt_lock", F3(a, 9, &l, 0, 0)); F0(a, 10); REL(a); } { void *u = NULL; if (F3(dv, 16, 0, 0, &u) >= 0) { P_HR("setrt_null_keeps", F2(dv, 31, 0, 0)); REL(u); } }
    pp8(&p); p.w = 80; P_HR("reset", F1(dv, 14, &p)); F7(dv, 20, 8, 8, 1, 0, A8, 0, &t); pp8(&p); P_HR("reset_with_default", F1(dv, 14, &p)); P_HR("tcl_not_reset", F0(dv, 3)); REL(t); pp8(&p); P_HR("reset_ok", F1(dv, 14, &p)); close8();
}

static void drawing(void) {
    struct { float x, y, z, w; DWORD c; } v[4]; int k; float z = 0; if (!open8("drawing")) return; for (k = 0; k < 4; k++) { v[k].x = (k & 1 ? 40.0f : 8.0f) - .5f; v[k].y = (k & 2 ? 40.0f : 8.0f) - .5f; v[k].z = 0; v[k].w = 1; v[k].c = 0x80ff8000; } (void)z; F2(dv, 50, 137, 0); F2(dv, 50, 22, 1); F2(dv, 50, 7, 0); P_HR("fvf", F1(dv, 76, 0x44)); CLEAR(dv, 0, NULL, 1, 0xff000040, 1.0f, 0); P_HR("begin", F0(dv, 34)); P_HR("draw", F4(dv, 72, 5, 2, v, 20)); P_HR("end", F0(dv, 35)); P_C("draw_in", bb(20, 20), 0xff8000); P_C("draw_out", bb(50, 50), 0x000040); F2(dv, 50, 27, 1); F2(dv, 50, 19, 5); F2(dv, 50, 20, 6); CLEAR(dv, 0, NULL, 1, 0xff0000ff, 1.0f, 0); F0(dv, 34); F4(dv, 72, 5, 2, v, 20); F0(dv, 35); P_C("blend", bb(20, 20), 0x80407f); F2(dv, 50, 27, 0);
    { static const WORD ix[6] = { 0, 1, 2, 2, 1, 3 }; HRESULT (WINAPI *dip)(void *, UINT, UINT, UINT, UINT, const void *, UINT, const void *, UINT); *(void **)&dip = VT(dv, 73); CLEAR(dv, 0, NULL, 1, 0xff000000, 1.0f, 0); F0(dv, 34); P_HR("draw_indexed_up", dip(dv, 4, 0, 4, 2, ix, 101, v, 20)); F0(dv, 35); P_C("draw_indexed_px", bb(20, 20), 0xff8000); } close8();
}

PROBE_MAIN({ "object", object }, { "basics", basics }, { "drawing", drawing })
