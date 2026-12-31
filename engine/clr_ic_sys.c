// InternalCall của System.dll, System.Core.dll, System.Configuration.dll: tiến trình, phiên bản tệp, đồng hồ, socket, tên miền, ánh xạ tệp.
// Mọi việc đều đi qua API Windows của engine, nên mã lỗi và quy tắc giống Windows.
#include "clr.h"
#include <unistd.h>

#define K32(fn, ...) WIN("kernel32", fn, __VA_ARGS__)
#define WS(fn, ...) WIN("ws2_32", fn, __VA_ARGS__)
extern void cls_ready(Class *c);
static u32 fo(Object *o, const char *n) { return fld_off(o->cls, n); }
#define OF(o, n, T) FLD(o, fo((Object *)(o), n), T)
static Class *cls_in(Object *near_, const char *ns, const char *n) { Class *c = image_find(near_->cls->im, ns, n); if (!c) die("clr: không có %s.%s", ns, n); cls_ready(c); return c; }
static Class *sys_cls(ClrThread *t, const char *ns, const char *n) { Class *c = image_find(t->fr->m->im, ns, n); if (!c) die("clr: không có %s.%s", ns, n); cls_ready(c); return c; }
static String *wstr(ClrThread *t, const u16 *w) { return w ? str_u16(t, w, (i32)wlen(w)) : NULL; }

// ---- đồng hồ, tiến trình ----
IC(sw_now) { i64 v = 0; K32(QueryPerformanceCounter, (u64)&v); static i64 f; if (!f) K32(QueryPerformanceFrequency, (u64)&f); RET(i64, f == 10000000 || !f ? v : (i64)((__int128)v * 10000000 / f)); } // Stopwatch.Frequency của Mono cố định 10 MHz
IC(pr_cur) { RET(u64, K32(GetCurrentProcess, 0)); } IC(pr_pid) { RET(u32, (u32)K32(GetCurrentProcessId, 0)); }
IC(pr_exit) { RET(i32, (u32)K32(GetExitCodeProcess, A(u64, 0), A(u64, 1)) != 0); }
IC(pr_idof) { u32 *p = A(u32 *, 1); *p = (u32)K32(GetProcessId, A(u64, 0)); RET(i32, *p != 0); }
IC(pr_kill) { RET(i32, (u32)K32(TerminateProcess, A(u64, 0), A(u32, 1)) != 0); }
IC(pr_idle) { RET(u32, (u32)WIN("user32", WaitForInputIdle, A(u64, 0), A(u32, 1))); }
IC(pr_getws) { RET(i32, (u32)K32(GetProcessWorkingSetSize, A(u64, 0), A(u64, 1), A(u64, 2)) != 0); } IC(pr_setws) { RET(i32, (u32)K32(SetProcessWorkingSetSize, A(u64, 0), A(u64, 1), A(u64, 2)) != 0); }
IC(pr_times) { RET(i32, (u32)K32(GetProcessTimes, A(u64, 0), A(u64, 1), A(u64, 2), A(u64, 3), A(u64, 4)) != 0); }
IC(pr_getpc) { RET(u32, (u32)K32(GetPriorityClass, A(u64, 0))); } IC(pr_setpc) { RET(i32, (u32)K32(SetPriorityClass, A(u64, 0), A(u32, 1)) != 0); } IC(pr_close) { RET(i32, (u32)K32(CloseHandle, A(u64, 0)) != 0); }
IC(pr_open) { RET(u64, K32(OpenProcess, 0x1fffff, 1, A(u32, 0))); }
IC(pr_all) { u32 ids[1024], n = 0; WIN("psapi", EnumProcesses, (u64)ids, sizeof ids, (u64)&n); n /= 4; Array *v = arr_new(t, K.a_i4, n); memcpy(v->data, ids, 4 * n); RET(Array *, v); }
IC(pr_name) { u16 b[1024]; u32 n = 1024; if (!(u32)K32(QueryFullProcessImageNameW, A(u64, 0), 0, (u64)b, (u64)&n)) { RET(u64, 0); return; } const u16 *s = b; for (u32 i = 0; i < n; i++) if (b[i] == '\\' || b[i] == '/') s = b + i + 1; RET(String *, wstr(t, s)); }
IC(pr_window) { // cửa sổ ngoài cùng đầu tiên của tiến trình: hiện và không có chủ
    const u32 pid = A(u32, 0); u64 h = 0; while ((h = WIN("user32", FindWindowExW, 0, h, 0, 0))) { u32 p = 0; WIN("user32", GetWindowThreadProcessId, h, (u64)&p); if (p == pid && !WIN("user32", GetWindow, h, 4) && (u32)WIN("user32", IsWindowVisible, h)) break; } RET(u64, h);
}
IC(pr_data) { // MonoProcessData: 0 số luồng, 4 working set, 5 đỉnh, 6 private, 7 ảo, 8 đỉnh ảo, 12 paged, 13 phiên
    const u32 pid = A(u32, 0), k = A(u32, 1); i32 *e = A(i32 *, 2); *e = 0; u64 m[10] = { 80 }; const u64 h = K32(OpenProcess, 0x410, 0, pid); if (!h) { *e = 1; RET(i64, 0); return; }
    WIN("psapi", GetProcessMemoryInfo, h, (u64)m, 80); K32(CloseHandle, h); u32 ses = 0; if (k == 13) K32(ProcessIdToSessionId, pid, (u64)&ses);
    RET(i64, (i64)(k == 0 ? 1 : k == 4 ? m[2] : k == 5 ? m[1] : k == 6 || k == 12 ? m[9] : k == 7 || k == 8 ? m[7] : k == 9 ? m[0] >> 32 : k == 13 ? ses : 0));
}
static void set_str(ClrThread *t, Object *volatile o, const char *f, String *s) { (void)t; OF(o, f, String *) = s; }
static void file_version(ClrThread *t, Object *volatile o, const u16 *path) {
    static const char *const nm[][2] = { { "comments", "Comments" }, { "companyname", "CompanyName" }, { "filedescription", "FileDescription" }, { "fileversion", "FileVersion" }, { "internalname", "InternalName" }, { "legalcopyright", "LegalCopyright" }, { "legaltrademarks", "LegalTrademarks" }, { "originalfilename", "OriginalFilename" }, { "privatebuild", "PrivateBuild" }, { "productname", "ProductName" }, { "productversion", "ProductVersion" }, { "specialbuild", "SpecialBuild" } };
    set_str(t, o, "filename", wstr(t, path)); u32 h = 0; const u32 n = (u32)WIN("version", GetFileVersionInfoSizeW, (u64)path, (u64)&h); if (!n) return;
    u8 *d = calloc(1, n + 8); if (!(u32)WIN("version", GetFileVersionInfoW, (u64)path, 0, n, (u64)d)) { free(d); return; }
    u32 *fi = NULL, len = 0; if ((u32)WIN("version", VerQueryValueW, (u64)d, (u64)u"\\", (u64)&fi, (u64)&len) && len >= 52) {
        static const char *const p[] = { "filemajorpart", "fileminorpart", "filebuildpart", "fileprivatepart", "productmajorpart", "productminorpart", "productbuildpart", "productprivatepart" };
        for (int i = 0; i < 8; i++) OF(o, p[i], i32) = (i32)(i & 1 ? fi[2 + i / 2] & 0xffff : fi[2 + i / 2] >> 16);
        const u32 fl = fi[7] & fi[6]; OF(o, "isdebug", u8) = fl & 1; OF(o, "isprerelease", u8) = fl >> 1 & 1; OF(o, "ispatched", u8) = fl >> 2 & 1; OF(o, "isprivatebuild", u8) = fl >> 3 & 1; OF(o, "isspecialbuild", u8) = fl >> 5 & 1;
    }
    u16 *tr = NULL; u32 lang = 0x040904b0; if ((u32)WIN("version", VerQueryValueW, (u64)d, (u64)u"\\VarFileInfo\\Translation", (u64)&tr, (u64)&len) && len >= 4) lang = (u32)tr[0] << 16 | tr[1];
    for (size_t i = 0; i < sizeof nm / sizeof *nm; i++) { char q[80]; u16 w[80], *v = NULL; snprintf(q, sizeof q, "\\StringFileInfo\\%08x\\%s", lang, nm[i][1]); a2w(q, -1, w, 80); len = 0; if ((u32)WIN("version", VerQueryValueW, (u64)d, (u64)w, (u64)&v, (u64)&len) && len && v) set_str(t, o, nm[i][0], wstr(t, v)); else set_str(t, o, nm[i][0], str_alloc(t, 0)); }
    u16 ln[128] = { 0 }; WIN("version", VerLanguageNameW, lang >> 16, (u64)ln, 128); set_str(t, o, "language", wstr(t, ln)); free(d);
}
IC(fv_get) { Object *o = A(Object *, 0); const u16 *p = A(u16 *, 1); const i32 n = A(i32, 2); u16 b[2048]; const i32 k = n < 2047 ? n : 2047; memcpy(b, p, 2 * (size_t)k); b[k] = 0; file_version(t, o, b); }
IC(pr_mods) {
    Object *me = A(Object *, 0); u64 h = A(u64, 1), m[1024]; u32 n = 0; if (!h) h = ~0ull; if (!(u32)WIN("psapi", EnumProcessModules, h, (u64)m, sizeof m, (u64)&n)) n = 0; n /= 8; if (n > 1024) n = 1024; Class *c = cls_in(me, "System.Diagnostics", "ProcessModule"), *vc = cls_in(me, "System.Diagnostics", "FileVersionInfo"); Array *volatile v = arr_new(t, cls_array(c), n);
    for (u32 i = 0; i < n; i++) { Object *volatile o = obj_new(t, c); ARR(v, Object *)[i] = o; u16 b[1024]; u64 mi[3] = { 0 }; WIN("psapi", GetModuleInformation, h, m[i], (u64)mi, 24); OF(o, "baseaddr", u64) = mi[0]; OF(o, "memory_size", i32) = (i32)mi[1]; OF(o, "entryaddr", u64) = mi[2]; b[0] = 0; WIN("psapi", GetModuleBaseNameW, h, m[i], (u64)b, 1024); set_str(t, o, "modulename", wstr(t, b)); b[0] = 0; WIN("psapi", GetModuleFileNameExW, h, m[i], (u64)b, 1024); set_str(t, o, "filename", wstr(t, b)); Object *volatile f = obj_new(t, vc); file_version(t, f, b); OF(o, "version_info", Object *) = f; }
    if ((u32)K32(GetProcessId, h) == (u32)K32(GetCurrentProcessId)) { // như Mono: các assembly của AppDomain này đứng sau, tên "[In Memory] <assembly>"
        extern int dom_cur(void); const int dc = dom_cur(); i32 k = (i32)n; for (Image *i = clr_images; i; i = i->next) k += i->corlib || i->dom == dc; Array *volatile w = arr_new(t, cls_array(c), k); memcpy(w->data, v->data, 8ul * n); v = w; k = (i32)n;
        for (Image *i = clr_images; i && k < v->len; i = i->next) { if (!i->corlib && i->dom != dc) continue; Object *volatile o = obj_new(t, c); ARR(v, Object *)[k++] = o; char b[600]; snprintf(b, sizeof b, "[In Memory] %s", i->name ? i->name : ""); String *volatile s = str_utf8(t, b); set_str(t, o, "filename", s); String *mn = str_utf8(t, b + 12); set_str(t, o, "modulename", mn); OF(o, "baseaddr", u64) = (u64)i->file; OF(o, "memory_size", i32) = (i32)i->file_size; Object *volatile f = obj_new(t, vc); set_str(t, f, "filename", s); OF(f, "filemajorpart", i32) = i->ver[0]; OF(f, "fileminorpart", i32) = i->ver[1]; OF(f, "filebuildpart", i32) = i->ver[2]; OF(o, "version_info", Object *) = f; }
    }
    RET(Array *, v);
}
typedef struct { u64 handle; i32 pid; Array *env; String *user, *domain; u64 password; u8 profile; } ProcInfo;
static const u16 *zs(String *s) { return s && s->len ? s->ch : NULL; }
IC(pr_create) {
    Object *si = A(Object *, 0); const u64 in = A(u64, 1), out = A(u64, 2), er = A(u64, 3); ProcInfo *pi = A(ProcInfo *, 4); String *f = OF(si, "fileName", String *), *ar = OF(si, "arguments", String *), *dir = OF(si, "directory", String *);
    if (pi->user) clr_unsupported("Process.Start với tài khoản khác");
    const i32 fl = f ? f->len : 0, al = ar ? ar->len : 0; u16 *cmd = calloc((size_t)(fl + al) + 8, 2), *q = cmd; const bool quoted = fl && f->ch[0] == '"'; if (!quoted) *q++ = '"'; memcpy(q, f ? f->ch : u"", 2 * (size_t)fl); q += fl; if (!quoted) *q++ = '"'; if (al) { *q++ = ' '; memcpy(q, ar->ch, 2 * (size_t)al); q += al; } *q = 0;
    u16 *env = NULL; if (pi->env) { size_t n = 1; for (i32 i = 0; i < pi->env->len; i++) { String *s = ARR(pi->env, String *)[i]; if (s) n += (size_t)s->len + 1; } env = calloc(n + 1, 2); u16 *e = env; for (i32 i = 0; i < pi->env->len; i++) { String *s = ARR(pi->env, String *)[i]; if (!s) continue; memcpy(e, s->ch, 2 * (size_t)s->len); e += s->len + 1; } }
    u64 su[13] = { 104 }, res[3] = { 0 }; ((u32 *)su)[15] = 0x100; su[10] = in; su[11] = out; su[12] = er; // STARTUPINFOW: dwFlags ở 60, hStdInput ở 80
    const bool ok = (u32)K32(CreateProcessW, 0, (u64)cmd, 0, 0, 1, 0x400u | (OF(si, "createNoWindow", u8) ? 0x08000000u : 0), (u64)env, (u64)zs(dir), (u64)su, (u64)res) != 0; const i32 err = (i32)t->last_err;
    free(cmd); free(env); if (ok) { K32(CloseHandle, res[1]); pi->handle = res[0]; pi->pid = (i32)(u32)res[2]; } else pi->pid = -err; RET(i32, ok);
}
IC(pr_shell) {
    Object *si = A(Object *, 0); ProcInfo *pi = A(ProcInfo *, 1); u64 x[14] = { 0 }; u32 *w = (u32 *)x; w[0] = 112; w[1] = 0x100 | 0x40 | 0x4000; // SHELLEXECUTEINFOW
    const i32 ws = OF(si, "windowStyle", i32); if (OF(si, "errorDialog", u8)) x[1] = OF(si, "errorDialogParentHandle", u64); else w[1] |= 0x400; x[2] = (u64)zs(OF(si, "verb", String *)); x[3] = (u64)zs(OF(si, "fileName", String *)); x[4] = (u64)zs(OF(si, "arguments", String *)); x[5] = (u64)zs(OF(si, "directory", String *)); w[12] = ws == 0 ? 1 : ws == 1 ? 0 : (u32)ws;
    const bool ok = (u32)WIN("shell32", ShellExecuteExW, (u64)x) != 0; if (!ok) pi->pid = -(i32)t->last_err; else { pi->handle = x[13]; pi->pid = x[13] ? (i32)K32(GetProcessId, x[13]) : 0; } RET(i32, ok);
}
IC(dbg_out) { K32(OutputDebugStringW, A(u64, 0)); }
IC(sys_cfg) { RET(String *, str_utf8(t, "C:\\windows\\mono\\mono-2.0\\etc\\mono\\4.5\\machine.config")); } IC(sys_dir) { RET(String *, str_utf8(t, "C:\\windows\\mono\\mono-2.0")); } IC(sys_null) { RET(u64, 0); } IC(sys_one) { RET(i32, 1); }
IC(se_create) { i32 *e = A(i32 *, 4); const u64 h = K32(CreateSemaphoreW, 0, A(u32, 0), A(u32, 1), A(u64, 2)); *e = (i32)t->last_err; RET(u64, h); }
IC(se_open) { i32 *e = A(i32 *, 3); const u64 h = K32(OpenSemaphoreW, A(u32, 2), 0, A(u64, 0)); *e = h ? 0 : (i32)t->last_err; RET(u64, h); }
IC(se_release) { RET(i32, (u32)K32(ReleaseSemaphore, A(u64, 0), A(u32, 1), A(u64, 2)) != 0); }

// ---- socket ----
static void ws_start(ClrThread *t) { static _Atomic bool up; if (atomic_load(&up)) return; u8 d[512]; WS(WSAStartup, 0x202, (u64)d); atomic_store(&up, true); }
static i32 ws_err(ClrThread *t) { return (i32)t->last_err; } // win() đã cất mã lỗi của lời gọi vừa xong; Winsock dùng chung ô với GetLastError
#define SOCKERR(e, bad) (*(e) = (bad) ? ws_err(t) : 0)
typedef struct { u32 n, pad; u64 s[64]; } Fds;
// Chờ trước lời gọi chặn để Thread.Abort và Close từ luồng khác đánh thức được. 0: gọi tiếp; khác 0: mã lỗi Winsock.
static i32 so_wait(ClrThread *t, u64 s, i16 ev, bool blocking) {
    if (!blocking) return 0; i32 lim = 0, n = 4; WS(getsockopt, s, 0xffff, ev == 0x100 ? 0x1006 : 0x1005, (u64)&lim, (u64)&n); atomic_store(&t->sock_stop, false); t->in_sock = true; i32 rc = 0;
    for (i32 left = lim > 0 ? lim : -1;;) {
        struct { u64 s; i16 ev, re; u32 pad; } p = { s, ev, 0, 0 }; const i32 step = left >= 0 && left < 50 ? left : 50; const i32 k = (i32)WS(WSAPoll, (u64)&p, 1, (u32)step); if (k) break;
        if (atomic_load(&t->sock_stop)) { rc = 10004; break; } if (atomic_load(&t->pend)) { t->in_sock = false; clr_pend(t); t->in_sock = true; } if (left >= 0 && (left -= step) <= 0) { rc = 10060; break; }
    }
    t->in_sock = false; return rc;
}
#define SOWAIT(ev, bi, bad) do { const i32 w_ = so_wait(t, A(u64, 0), ev, A(u8, bi)); if (w_) { *e = w_; RET(u64, (u64)(i64)(bad)); return; } } while (0)
IC(so_new) { ws_start(t); i32 *e = A(i32 *, 3); i32 fam = A(i32, 0); const u64 s = WS(socket, (u32)fam, A(u32, 1), A(u32, 2)); SOCKERR(e, s == ~0ull); RET(u64, s); }
IC(so_close) { i32 *e = A(i32 *, 1); const i32 r_ = (i32)WS(closesocket, A(u64, 0)); SOCKERR(e, r_ != 0); }
IC(so_lasterr) { RET(i32, ws_err(t)); }
IC(so_avail) { i32 *e = A(i32 *, 1); u32 n = 0; const i32 k = (i32)WS(ioctlsocket, A(u64, 0), 0x4004667f, (u64)&n); SOCKERR(e, k); RET(i32, (i32)n); }
IC(so_block) { i32 *e = A(i32 *, 2); u32 v = !A(u8, 1); const i32 k = (i32)WS(ioctlsocket, A(u64, 0), 0x8004667e, (u64)&v); SOCKERR(e, k); }
IC(so_accept) { i32 *e = A(i32 *, 1); SOWAIT(0x100, 2, -1); const u64 s = WS(accept, A(u64, 0), 0, 0); SOCKERR(e, s == ~0ull); RET(u64, s); }
IC(so_listen) { i32 *e = A(i32 *, 2); const i32 k = (i32)WS(listen, A(u64, 0), A(u32, 1)); SOCKERR(e, k); }
static Object *sa_new(ClrThread *t, const u8 *d, i32 n) { Class *c = sys_cls(t, "System.Net", "SocketAddress"); Object *volatile o = obj_new(t, c); Array *b = arr_new(t, K.a_u1, n < 2 ? 2 : n); memcpy(b->data, d, (size_t)n); OF(o, "m_Size", i32) = n; OF(o, "m_Buffer", Array *) = b; OF(o, "m_changed", u8) = 1; return o; }
static u8 *sa_get(Object *o, i32 *n) { *n = OF(o, "m_Size", i32); return OF(o, "m_Buffer", Array *)->data; }
IC(so_local) { i32 *e = A(i32 *, 2); u8 b[128]; i32 n = sizeof b; const i32 k = (i32)WS(getsockname, A(u64, 0), (u64)b, (u64)&n); SOCKERR(e, k); RET(Object *, k ? NULL : sa_new(t, b, n)); }
IC(so_remote) { i32 *e = A(i32 *, 2); u8 b[128]; i32 n = sizeof b; const i32 k = (i32)WS(getpeername, A(u64, 0), (u64)b, (u64)&n); SOCKERR(e, k); RET(Object *, k ? NULL : sa_new(t, b, n)); }
IC(so_bind) { i32 *e = A(i32 *, 2), n; u8 *p = sa_get(A(Object *, 1), &n); const i32 k = (i32)WS(bind, A(u64, 0), (u64)p, (u32)n); SOCKERR(e, k); }
IC(so_connect) { i32 *e = A(i32 *, 2), n; u8 *p = sa_get(A(Object *, 1), &n); const i32 k = (i32)WS(connect, A(u64, 0), (u64)p, (u32)n); SOCKERR(e, k); }
IC(so_disc) { i32 *e = A(i32 *, 2); const i32 k = (i32)WS(shutdown, A(u64, 0), 2); SOCKERR(e, k); } IC(so_shut) { i32 *e = A(i32 *, 2); const i32 k = (i32)WS(shutdown, A(u64, 0), A(u32, 1)); SOCKERR(e, k); }
IC(so_recv) { i32 *e = A(i32 *, 4); SOWAIT(0x100, 5, 0); const i32 k = (i32)WS(recv, A(u64, 0), A(u64, 1), A(u32, 2), A(u32, 3)); SOCKERR(e, k < 0); RET(i32, k < 0 ? 0 : k); }
IC(so_send) { i32 *e = A(i32 *, 4); SOWAIT(0x10, 5, 0); const i32 k = (i32)WS(send, A(u64, 0), A(u64, 1), A(u32, 2), A(u32, 3)); SOCKERR(e, k < 0); RET(i32, k < 0 ? 0 : k); }
IC(so_recvv) { i32 *e = A(i32 *, 4); SOWAIT(0x100, 5, 0); u32 got = 0, fl = A(u32, 3); const i32 k = (i32)WS(WSARecv, A(u64, 0), A(u64, 1), A(u32, 2), (u64)&got, (u64)&fl, 0, 0); SOCKERR(e, k); RET(i32, (i32)got); }
IC(so_sendv) { i32 *e = A(i32 *, 4); SOWAIT(0x10, 5, 0); u32 got = 0; const i32 k = (i32)WS(WSASend, A(u64, 0), A(u64, 1), A(u32, 2), (u64)&got, A(u32, 3), 0, 0); SOCKERR(e, k); RET(i32, (i32)got); }
IC(so_recvfrom) { Object **sa = A(Object **, 4); i32 *e = A(i32 *, 5), n; SOWAIT(0x100, 6, 0); sa_get(*sa, &n); u8 b[128]; i32 bn = sizeof b; const i32 k = (i32)WS(recvfrom, A(u64, 0), A(u64, 1), A(u32, 2), A(u32, 3), (u64)b, (u64)&bn); SOCKERR(e, k < 0); if (k >= 0) { Object *o = bn ? sa_new(t, b, bn) : NULL; *sa = o; } RET(i32, k < 0 ? 0 : k); }
IC(so_sendto) { i32 *e = A(i32 *, 5), n; SOWAIT(0x10, 6, 0); u8 *p = sa_get(A(Object *, 4), &n); const i32 k = (i32)WS(sendto, A(u64, 0), A(u64, 1), A(u32, 2), A(u32, 3), (u64)p, (u32)n); SOCKERR(e, k < 0); RET(i32, k < 0 ? 0 : k); }
IC(so_poll) { const u64 s = A(u64, 0); const i32 mode = A(i32, 1), us = A(i32, 2); i32 *e = A(i32 *, 3); Fds f = { .n = 1, .s = { s } }; i32 tv[2] = { us / 1000000, us % 1000000 }; const i32 k = (i32)WS(select, 0, mode == 0 ? (u64)&f : 0, mode == 1 ? (u64)&f : 0, mode == 2 ? (u64)&f : 0, us < 0 ? 0 : (u64)tv); SOCKERR(e, k < 0); RET(i32, k > 0); }
static u64 so_handle(Object *s) { Object *h = OF(s, "m_Handle", Object *); return h ? OF(h, "handle", u64) : ~0ull; }
IC(so_select) { // mảng: đọc, null, ghi, null, lỗi
    Array **pa = A(Array **, 0); const i32 us = A(i32, 1); i32 *e = A(i32 *, 2); Array *in = *pa; Fds f[3] = { 0 }; int k = 0; for (i32 i = 0; i < in->len && k < 3; i++) { Object *s = ARR(in, Object *)[i]; if (!s) { k++; continue; } if (f[k].n < 64) f[k].s[f[k].n++] = so_handle(s); }
    i32 tv[2] = { us / 1000000, us % 1000000 }; const i32 rc = (i32)WS(select, 0, f[0].n ? (u64)&f[0] : 0, f[1].n ? (u64)&f[1] : 0, f[2].n ? (u64)&f[2] : 0, us < 0 ? 0 : (u64)tv); SOCKERR(e, rc < 0); if (rc < 0) { *pa = NULL; return; }
    Array *out = arr_new(t, in->o.cls, rc + 3); i32 z = 0; k = 0; for (i32 i = 0; i < in->len; i++) { Object *s = ARR(in, Object *)[i]; if (!s) { if (++k < 3) z++; continue; } if (k > 2) break; const u64 h = so_handle(s); for (u32 q = 0; q < f[k].n; q++) if (f[k].s[q] == h) { if (z < out->len) ARR(out, Object *)[z++] = s; break; } } *pa = out;
}
IC(so_ioctl) { Array *in = A(Array *, 2), *out = A(Array *, 3); i32 *e = A(i32 *, 4); u32 n = 0; const i32 k = (i32)WS(WSAIoctl, A(u64, 0), A(u32, 1), in ? (u64)in->data : 0, in ? (u32)in->len : 0, out ? (u64)out->data : 0, out ? (u32)out->len : 0, (u64)&n, 0, 0); SOCKERR(e, k); RET(i32, k ? -1 : (i32)n); }
IC(so_getarr) { Array **b = A(Array **, 3); i32 *e = A(i32 *, 4); i32 n = (*b)->len; const i32 k = (i32)WS(getsockopt, A(u64, 0), A(u32, 1), A(u32, 2), (u64)(*b)->data, (u64)&n); SOCKERR(e, k); }
IC(so_getobj) {
    Object **o = A(Object **, 3); i32 *e = A(i32 *, 4), n = 8; const u32 lv = A(u32, 1), nm = A(u32, 2); u16 v[8] = { 0 }; const i32 k = (i32)WS(getsockopt, A(u64, 0), lv, nm == 0xffffff7fu ? 0x80 : nm, (u64)v, (u64)&n); SOCKERR(e, k); if (k) { *o = NULL; return; }
    if (lv == 0xffff && nm == 0x80) { Class *c = sys_cls(t, "System.Net.Sockets", "LingerOption"); Object *q = obj_new(t, c); OF(q, "enabled", u8) = v[0] != 0; OF(q, "lingerTime", i32) = v[1]; *o = q; return; }
    i32 x; memcpy(&x, v, 4); if (nm == 0xffffff7fu) x = !v[0]; if (n == 1) x &= 0xff; cls_ready(K.i4); Object *q = obj_box(t, K.i4, &x); *o = q;
}
static u32 ip4(Object *a) { return a ? (u32)OF(a, "_addressOrScopeId", u32) : 0; }
IC(so_setopt) {
    const u64 s = A(u64, 0); u32 lv = A(u32, 1), nm = A(u32, 2); Object *o = A(Object *, 3); Array *b = A(Array *, 4); i32 v = A(i32, 5), *e = A(i32 *, 6), k; if (nm == 0xffffff7fu) { nm = 0x80; u16 l[2] = { (u16)!v, 0 }; k = (i32)WS(setsockopt, s, lv, nm, (u64)l, 4); SOCKERR(e, k); return; }
    if (o) { const char *c = o->cls->name; if (!strcmp(c, "LingerOption")) { u16 l[2] = { OF(o, "enabled", u8), (u16)OF(o, "lingerTime", i32) }; k = (i32)WS(setsockopt, s, lv, nm, (u64)l, 4); } else if (!strcmp(c, "MulticastOption")) { u32 m[2] = { ip4(OF(o, "group", Object *)), ip4(OF(o, "localAddress", Object *)) }; if (!m[1]) m[1] = __builtin_bswap32((u32)OF(o, "ifIndex", i32)); k = (i32)WS(setsockopt, s, lv, nm, (u64)m, 8); } else { clr_unsupported("SetSocketOption với %s", c); } }
    else if (b) k = (i32)WS(setsockopt, s, lv, nm, (u64)b->data, (u32)b->len); else k = (i32)WS(setsockopt, s, lv, nm, (u64)&v, 4); SOCKERR(e, k);
}
IC(so_sendfile) { // sock, tên tệp, trước, sau, cờ, lỗi, blocking
    String *f = A(String *, 1); Array *b[2] = { A(Array *, 2), A(Array *, 3) }; i32 *e = A(i32 *, 5); *e = 0; bool ok = true; u8 *buf = malloc(65536); u64 h = ~0ull;
    if (f && f->len) { h = K32(CreateFileW, (u64)f->ch, 0x80000000u, 3, 0, 3, 0x80, 0); if (h == ~0ull) { *e = (i32)t->last_err; free(buf); RET(i32, 0); return; } }
    for (int k = 0; k < 3 && ok; k++) for (u32 at = 0; ok;) {
        const u8 *p = buf; u32 n = 0; if (k == 1) { if (h == ~0ull || !(u32)K32(ReadFile, h, (u64)buf, 65536, (u64)&n, 0) || !n) break; } else { Array *v = b[k / 2]; if (!v || at >= (u32)v->len) break; p = v->data; n = (u32)v->len; }
        u32 z = k == 1 ? 0 : at; for (; z < n;) { const i32 w = (i32)WS(send, A(u64, 0), (u64)(p + z), n - z, 0); if (w < 0) { *e = ws_err(t); ok = false; break; } z += (u32)w; } at = z;
    }
    if (h != ~0ull) K32(CloseHandle, h); free(buf); if (ok && (A(u32, 4) & 3)) WS(shutdown, A(u64, 0), 2); RET(i32, ok);
} IC(so_dup) { (void)a; clr_unsupported("Socket.DuplicateAndClose"); }

// IOSelector: chờ socket sẵn sàng rồi đưa công việc vào bể luồng. Một luồng chờ chung, đánh thức qua một cặp UDP nội bộ.
typedef struct Job { struct Job *next; u64 s, gc; u32 ops; bool gone; } Job;
static Job *jobs; static pthread_mutex_t job_m = PTHREAD_MUTEX_INITIALIZER; static bool job_up; static u64 job_wake = ~0ull;
static void job_poke(ClrThread *t) { WS(send, job_wake, (u64)"x", 1, 0); }
static void job_loop(void *x) {
    (void)x; ClrThread *t = clr_attach(&self->cpu); FLD(t->internal, fld_off(K.ithread, "state"), u32) = 4; static Method *queue; queue = cls_method(cls_get("System.Threading", "ThreadPool"), "UnsafeQueueCustomWorkItem", 2);
    for (;;) {
        struct { u64 s; i16 ev, re; u32 pad; } p[1024]; Job *of[1024]; u32 n = 1; p[0].s = job_wake; p[0].ev = 0x100; p[0].re = 0;
        gc_leave(t); pthread_mutex_lock(&job_m); for (Job *j = jobs; j && n < 1024; j = j->next) { p[n].s = j->s; p[n].ev = (i16)((j->ops & 1 ? 0x100 : 0) | (j->ops & 2 ? 0x10 : 0)); p[n].re = 0; of[n++] = j; } pthread_mutex_unlock(&job_m); gc_enter(t);
        const i32 k = (i32)WS(WSAPoll, (u64)p, n, 0xffffffffu); if (k < 0) usleep(1000);
        if (p[0].re) { u8 b[64]; WS(recv, job_wake, (u64)b, 64, 0); }
        for (u32 i = 1; i < n; i++) if (p[i].re || k < 0) { // lỗi: cứ chạy, lời gọi socket sẽ báo đúng mã
            if (k < 0 && !of[i]->gone) { i32 v, l = 4; if (!(i32)WS(getsockopt, p[i].s, 0xffff, 0x1008, (u64)&v, (u64)&l)) continue; }
            gc_leave(t); pthread_mutex_lock(&job_m); Job **q = &jobs; while (*q && *q != of[i]) q = &(*q)->next; const bool mine = *q != NULL; if (mine) *q = of[i]->next; pthread_mutex_unlock(&job_m); gc_enter(t); if (!mine) continue;
            Object *volatile o = gch_get(of[i]->gc); gch_free(of[i]->gc); free(of[i]); clr_invoke(t, queue, (u64[]){ (u64)o, 0 }, NULL);
        }
    }
}
bool thread_start_host(void (*fn)(void *), void *arg); // nt_thread.c
IC(sel_add) {
    Job *j = calloc(1, sizeof *j); j->s = A(u64, 0); Object *o = A(Object *, 1); j->ops = OF(o, "operation", u32); j->gc = gch_new(o, 2); pthread_mutex_lock(&job_m); const bool first = !job_up; job_up = true; pthread_mutex_unlock(&job_m);
    if (first) { ws_start(t); const u64 s = WS(socket, 2, 2, 17); u32 ad[4] = { 2, 0x0100007f }; i32 n = 16; WS(bind, s, (u64)ad, 16); WS(getsockname, s, (u64)ad, (u64)&n); WS(connect, s, (u64)ad, 16); pthread_mutex_lock(&job_m); job_wake = s; j->next = jobs; jobs = j; pthread_mutex_unlock(&job_m); thread_start_host(job_loop, NULL); return; }
    pthread_mutex_lock(&job_m); j->next = jobs; jobs = j; pthread_mutex_unlock(&job_m); if (job_wake != ~0ull) job_poke(t);
}
IC(sel_del) { // socket sắp đóng: trả mọi việc đang chờ về bể luồng để chúng thấy socket đã đóng
    const u64 s = A(u64, 0); static Method *queue; if (!queue) queue = cls_method(cls_get("System.Threading", "ThreadPool"), "UnsafeQueueCustomWorkItem", 2);
    for (;;) { pthread_mutex_lock(&job_m); Job **q = &jobs; while (*q && (*q)->s != s) q = &(*q)->next; Job *j = *q; if (j) *q = j->next; pthread_mutex_unlock(&job_m); if (!j) break; Object *volatile o = gch_get(j->gc); gch_free(j->gc); free(j); clr_invoke(t, queue, (u64[]){ (u64)o, 0 }, NULL); } if (job_wake != ~0ull) job_poke(t);
}

// ---- tên miền ----
static String *ip_str(ClrThread *t, const u8 *sa) {
    char b[80]; if (*(u16 *)sa == 2) snprintf(b, sizeof b, "%u.%u.%u.%u", sa[4], sa[5], sa[6], sa[7]);
    else { u16 w[80]; if (!WS(InetNtopW, 23, (u64)(sa + 8), (u64)w, 80)) return NULL; const u32 sc = *(u32 *)(sa + 24); String *s = wstr(t, w); if (!sc) return s; char *c = str_c(s); snprintf(b, sizeof b, "%s%%%u", c, sc); free(c); }
    return str_utf8(t, b);
}
static bool host_fill(ClrThread *t, const u16 *host, i32 hint, u8 *a) { // name, aliases, addr_list ở ô 1, 2, 3
    ws_start(t); u32 h[12] = { 2, hint == 1 ? 2 : hint == 2 ? 23 : 0 }; u8 *res = NULL; if ((i32)WS(GetAddrInfoW, (u64)host, 0, (u64)h, (u64)&res)) return false; u32 n = 0; for (u8 *p = res; p; p = *(u8 **)(p + 40)) n++;
    Array *volatile v = arr_new(t, K.a_string, n); u32 k = 0; String *volatile cn = NULL;
    for (u8 *p = res; p; p = *(u8 **)(p + 40)) { if (*(u16 **)(p + 24) && !cn) cn = wstr(t, *(u16 **)(p + 24)); String *s = ip_str(t, *(u8 **)(p + 32)); bool dup = !s; for (u32 i = 0; i < k && !dup; i++) { String *q = ARR(v, String *)[i]; dup = q->len == s->len && !memcmp(q->ch, s->ch, 2 * (size_t)s->len); } if (!dup) ARR(v, String *)[k++] = s; }
    WS(FreeAddrInfoW, (u64)res); if (k < n) { Array *w = arr_new(t, K.a_string, k); memcpy(w->data, v->data, 8 * k); v = w; } if (!cn) cn = wstr(t, host); Array *al = arr_new(t, K.a_string, 0); *A(String **, 1) = cn; *A(Array **, 2) = al; *A(Array **, 3) = v; return true;
}
IC(dns_name) { String *s = A(String *, 0); u16 b[256] = { 0 }; if (s->len > 255) { RET(i32, 0); return; } memcpy(b, s->ch, 2 * (size_t)s->len); if (!b[0]) { ws_start(t); char c[256] = ""; WS(gethostname, (u64)c, 256); a2w(c, -1, b, 256); } RET(i32, host_fill(t, b, A(i32, 4), a)); }
IC(dns_addr) { String *s = A(String *, 0); u8 sa[32] = { 0 }; ws_start(t); u32 n = 16; if ((i32)WS(InetPtonW, 2, (u64)s->ch, (u64)(sa + 4)) == 1) *(u16 *)sa = 2; else if ((i32)WS(InetPtonW, 23, (u64)s->ch, (u64)(sa + 8)) == 1) { *(u16 *)sa = 23; n = 28; } else { RET(i32, 0); return; } u16 b[1025]; if ((i32)WS(GetNameInfoW, (u64)sa, n, (u64)b, 1025, 0, 0, 0)) { RET(i32, 0); return; } RET(i32, host_fill(t, b, A(i32, 4), a)); }
IC(dns_me) { ws_start(t); char c[256]; if ((i32)WS(gethostname, (u64)c, 256)) { RET(i32, 0); return; } String *s = str_utf8(t, c); *A(String **, 0) = s; RET(i32, 1); }

// ---- MemoryMappedFile ----
static u32 mm_page(i32 x) { static const u32 v[] = { 4, 2, 4, 8, 0x20, 0x40 }; return v[x < 6 && x >= 0 ? x : 0]; } static u32 mm_map(i32 x) { static const u32 v[] = { 6, 4, 2, 1, 0x24, 0x26 }; return v[x < 6 && x >= 0 ? x : 0]; }
static i32 mm_err(u32 e, i32 d) { return e == 2 ? 3 : e == 80 || e == 183 ? 4 : e == 5 ? 10 : d; }
static u64 mm_open(ClrThread *t, u64 h, u64 name, i32 mode, i64 *cap, i32 acc, i32 opt, i32 *e) {
    if (h == ~0ull) { if (*cap <= 0 && mode != 3) { *e = 7; return 0; } if (mode != 1 && mode != 4 && mode != 3) { *e = 8; return 0; } }
    else { i64 n = 0; if (!(u32)K32(GetFileSizeEx, h, (u64)&n)) { *e = mm_err(t->last_err, 6); return 0; } if (*cap ? *cap < n : !n) { *e = 2; return 0; } if (!*cap) *cap = n; }
    u64 m = 0; if (mode == 1 || h != ~0ull) { m = K32(CreateFileMappingW, h, 0, mm_page(acc) | (u32)opt, (u64)*cap >> 32, (u32)*cap, name); if (m && t->last_err == 183) { K32(CloseHandle, m); m = 0; *e = 4; } else if (!m) *e = mm_err(t->last_err, 6); }
    else if (mode == 3 || acc == 2) { m = K32(OpenFileMappingW, mm_map(acc), 0, name); if (!m) *e = mode == 4 && t->last_err == 2 ? 8 : mm_err(t->last_err, 6); }
    else { m = K32(CreateFileMappingW, h, 0, mm_page(acc) | (u32)opt, (u64)*cap >> 32, (u32)*cap, name); if (!m) m = K32(OpenFileMappingW, mm_map(acc), 0, name); if (!m) *e = mm_err(t->last_err, 6); }
    return m;
}
IC(mm_file) { // path, len, mode, mapName, len, out cap, access, options, out err
    const u64 path = A(u64, 0), name = A(u64, 3); const i32 mode = A(i32, 2), acc = A(i32, 6), opt = A(i32, 7); i64 *cap = A(i64 *, 5); i32 *e = A(i32 *, 8); *e = 0; u64 h = ~0ull; bool fresh = false;
    if (path) { fresh = (u32)K32(GetFileAttributesW, path) == ~0u; if (fresh && mode == 1 && !*cap) { *e = 2; RET(u64, 0); return; } const u32 ga = acc == 1 || acc == 4 || acc == 3 ? 0x80000000u : acc == 2 ? 0x40000000u : 0xC0000000u; h = K32(CreateFileW, path, ga | (acc >= 4 ? 0x20000000u : 0), 1, 0, (u32)mode, 0x80, 0); if (h == ~0ull) { *e = mm_err(t->last_err, 6); RET(u64, 0); return; } }
    const u64 m = mm_open(t, h, name, mode, cap, acc, opt, e); if (h != ~0ull) K32(CloseHandle, h); if (!m && fresh && path) K32(DeleteFileW, path); RET(u64, m);
}
IC(mm_handle) { i32 *e = A(i32 *, 6); *e = 0; RET(u64, mm_open(t, A(u64, 0), A(u64, 1), 3, A(i64 *, 3), A(i32, 4), A(i32, 5), e)); }
typedef struct { u64 at; } View;
IC(mm_view) { // handle, offset, ref size, access, out view, out base
    const u64 h = A(u64, 0); const i64 off = A(i64, 1); i64 *sz = A(i64 *, 2); const i32 acc = A(i32, 3); View **vw = A(View **, 4); u64 *base = A(u64 *, 5); const i64 ex = off & 0xffff, at = off - ex, n = *sz ? *sz + ex : 0;
    const u64 p = K32(MapViewOfFile, h, mm_map(acc), (u64)at >> 32, (u32)at, (u64)n); if (!p) { RET(i32, mm_err(t->last_err, 9)); return; } u64 mi[6] = { 0 }; K32(VirtualQuery, p, (u64)mi, 48);
    if (((u32)mi[4] & 0x2000) || (i64)mi[3] < n) { if (!K32(VirtualAlloc, p, n ? (u64)n : mi[3], 0x1000, mm_page(acc))) { RET(i32, mm_err(t->last_err, 9)); return; } K32(VirtualQuery, p, (u64)mi, 48); }
    if (!*sz) *sz = (i64)mi[3] - ex; View *v = calloc(1, sizeof *v); v->at = p; *vw = v; *base = p + (u64)ex; RET(i32, 0);
}
IC(mm_unmap) { View *v = A(View *, 0); const bool ok = (u32)K32(UnmapViewOfFile, v->at) != 0; free(v); RET(i32, ok); } IC(mm_flush) { View *v = A(View *, 0); if (v) K32(FlushViewOfFile, v->at, 0); } IC(mm_close) { K32(CloseHandle, A(u64, 0)); } IC(mm_inherit) { K32(SetHandleInformation, A(u64, 0), 1, A(u32, 1) & 1); }

#define NM(n) "Microsoft.Win32.NativeMethods::" n
// ---- kho chứng chỉ ----
// Bản X509Store dành cho Windows của Mono để trống Import, Remove, Clear (ném NotImplementedException): làm thay bằng crypt32
static u64 xs_handle(Object *me) { Object *h = OF(me, "_handle", Object *); return h ? OF(h, "handle", u64) : 0; }
_Noreturn static void xs_fail(ClrThread *t, u32 e) { clr_throw_new(t, "System.Security.Cryptography", "CryptographicException", "Certificate store error 0x%08x", e); }
IC(xs_import) {
    Object *me = A(Object *, 0), *x = A(Object *, 1); if (!x) clr_throw_new(t, "System", "ArgumentNullException", "certificate"); Array *d = OF(x, "m_encodedcert", Array *);
    if (!(u32)WIN("crypt32", CertAddEncodedCertificateToStore, xs_handle(me), 0x10001, (u64)d->data, (u64)d->len, 3, 0)) xs_fail(t, t->last_err); // 3: thay bản cũ
}
static bool xs_drop(ClrThread *t, u64 h, Array *d) { // d NULL: xoá hết
    bool any = false; for (u64 k = 0; (k = WIN("crypt32", CertEnumCertificatesInStore, h, k));) { const u8 *b = (const u8 *)k; u8 *p; u32 n; memcpy(&p, b + 8, 8); memcpy(&n, b + 16, 4); if (d && (n != (u32)d->len || memcmp(p, d->data, n))) continue; const u64 q = WIN("crypt32", CertDuplicateCertificateContext, k); if (!(u32)WIN("crypt32", CertDeleteCertificateFromStore, q)) { const u32 e = t->last_err; WIN("crypt32", CertFreeCertificateContext, k); xs_fail(t, e); } any = true; WIN("crypt32", CertFreeCertificateContext, k); if (d) break; k = 0; }
    return any;
}
IC(xs_remove) { Object *x = A(Object *, 1); if (!x) clr_throw_new(t, "System", "ArgumentNullException", "certificate"); xs_drop(t, xs_handle(A(Object *, 0)), OF(x, "m_encodedcert", Array *)); }
IC(xs_clear) { xs_drop(t, xs_handle(A(Object *, 0)), NULL); }
// Ping của Mono trên Windows tự mở ổ thô, chỉ biết IPv4 và hỏng khi gói báo lỗi dài hơn gói gửi: dùng IcmpSendEcho như .NET Framework
IC(pg_send) { // (IPAddress, hạn ms, dữ liệu, PingOptions)
    Object *volatile ad = A(Object *, 1), *volatile op = A(Object *, 4); const u32 lim = A(u32, 2); Array *volatile d = A(Array *, 3); Array *nums = OF(ad, "_numbers", Array *); const bool six = nums != NULL; const u32 n = (u32)d->len, cap = n + (six ? 36 : 40) + 64; u8 *b = calloc(1, cap), *data = malloc(n + 1ul); memcpy(data, d->data, n); u64 o[2] = { 128, 0 }; if (op) { ((u8 *)o)[0] = (u8)OF(op, "ttl", i32); ((u8 *)o)[2] = OF(op, "dontFragment", u8) ? 2 : 0; }
    const u64 h = six ? WIN("iphlpapi", Icmp6CreateFile) : WIN("iphlpapi", IcmpCreateFile); u32 k; u8 to[28] = { 23 }, from[28] = { 23 };
    if (six) { for (int i = 0; i < 8; i++) { const u16 v = ARR(nums, u16)[i]; to[8 + 2 * i] = (u8)(v >> 8); to[9 + 2 * i] = (u8)v; } const u32 sc = OF(ad, "_addressOrScopeId", u32); memcpy(to + 24, &sc, 4); k = (u32)WIN("iphlpapi", Icmp6SendEcho2, h, 0, 0, 0, (u64)from, (u64)to, (u64)data, n, (u64)o, (u64)b, cap, lim); }
    else k = (u32)WIN("iphlpapi", IcmpSendEcho, h, OF(ad, "_addressOrScopeId", u32), (u64)data, n, (u64)o, (u64)b, cap, lim);
    const u32 err = t->last_err; WIN("iphlpapi", IcmpCloseHandle, h); free(data); u32 st = err, rtt = 0; if (k) { memcpy(&st, b + (six ? 28 : 4), 4); memcpy(&rtt, b + (six ? 32 : 8), 4); }
    if (!k && (err < 11001 || err > 11050)) { free(b); if (err == 1231 || err == 1232) st = err == 1231 ? 11002 : 11003; else clr_throw_new(t, "System.Net.NetworkInformation", "PingException", "An exception occurred during a Ping request. (%u)", err); b = NULL; } // .NET: gói không đi được vì không có đường thì cũng là một trạng thái
    Object *volatile r_ = obj_new(t, cls_in(ad, "System.Net.NetworkInformation", "PingReply")); const u32 got = k && !st ? (six ? n : *(u16 *)(b + 12)) : 0; Array *a_ = arr_new(t, K.a_u1, (i32)got); if (got) memcpy(a_->data, b + (six ? 36 : 40), got); OF(r_, "buffer", Array *) = a_; OF(r_, "ipStatus", i32) = (i32)st; OF(r_, "rtt", i64) = st ? 0 : rtt; if (!st) OF(r_, "options", Object *) = op;
    if (k && !st) OF(r_, "address", Object *) = ad; else if (k && !six) { Object *q = obj_new(t, ad->cls); memcpy(&OF(q, "_addressOrScopeId", u32), b, 4); OF(r_, "address", Object *) = q; } // gói báo lỗi: địa chỉ nơi báo
    free(b); RET(Object *, r_);
}
#define PR(n) "System.Diagnostics.Process::" n
#define SO(n) "System.Net.Sockets.Socket::" n
#define MM(n) "System.IO.MemoryMappedFiles.MemoryMapImpl::" n
IC(kp_yes) { RET(i32, 1); } // tệp khoá nằm trong hồ sơ người dùng: coi như đã được bảo vệ
const IcEnt ic_sys[] = {
#define KP(n) "Mono.Security.Cryptography.KeyPairPersistence::" n
    { KP("_CanSecure"), kp_yes }, { KP("_ProtectUser"), kp_yes }, { KP("_ProtectMachine"), kp_yes }, { KP("_IsUserProtected"), kp_yes }, { KP("_IsMachineProtected"), kp_yes },
    { "System.Diagnostics.Stopwatch::GetTimestamp", sw_now }, { NM("GetCurrentProcess"), pr_cur }, { NM("GetExitCodeProcess"), pr_exit }, { NM("GetProcessIdFromHandle"), pr_idof }, { NM("TerminateProcess"), pr_kill }, { NM("WaitForInputIdle"), pr_idle }, { NM("GetProcessWorkingSetSize"), pr_getws }, { NM("SetProcessWorkingSetSize"), pr_setws }, { NM("GetProcessTimes"), pr_times }, { NM("GetCurrentProcessId"), pr_pid }, { NM("GetPriorityClass"), pr_getpc }, { NM("SetPriorityClass"), pr_setpc }, { NM("CloseProcess"), pr_close },
    { "+Mono.Security.X509.X509Store::Import(Mono.Security.X509.X509Certificate)", xs_import }, { "+Mono.Security.X509.X509Store::Remove(Mono.Security.X509.X509Certificate)", xs_remove }, { "+Mono.Security.X509.X509Store::Clear", xs_clear }, { "+System.Net.NetworkInformation.Ping::SendPrivileged", pg_send },
    { PR("MainWindowHandle_icall"), pr_window }, { PR("GetModules_icall"), pr_mods }, { PR("GetProcessData"), pr_data }, { PR("ProcessName_icall"), pr_name }, { PR("GetProcess_internal"), pr_open }, { PR("GetProcesses_internal"), pr_all }, { PR("ShellExecuteEx_internal"), pr_shell }, { PR("CreateProcess_internal"), pr_create },
    { "System.Diagnostics.DefaultTraceListener::WriteWindowsDebugString", dbg_out }, { "System.Diagnostics.FileVersionInfo::GetVersionInfo_icall", fv_get }, { "System.IO.FileSystemWatcher::InternalSupportsFSW", sys_one }, { "System.Configuration.DefaultConfig::get_bundled_machine_config", sys_null }, { "System.Configuration.DefaultConfig::get_machine_config_path", sys_cfg }, { "System.Web.Util.ICalls::GetMachineConfigPath", sys_cfg }, { "System.Web.Util.ICalls::GetMachineInstallDirectory", sys_dir }, { "System.Configuration.InternalConfigurationHost::get_bundled_machine_config", sys_null }, { "System.Configuration.InternalConfigurationHost::get_bundled_app_config", sys_null },
    { "System.Threading.Semaphore::CreateSemaphore_icall", se_create }, { "System.Threading.Semaphore::OpenSemaphore_icall", se_open }, { "System.Threading.Semaphore::ReleaseSemaphore_internal", se_release },
    { "System.IOSelector::Add", sel_add }, { "System.IOSelector::Remove", sel_del }, { "System.Net.Dns::GetHostByName_icall", dns_name }, { "System.Net.Dns::GetHostByAddr_icall", dns_addr }, { "System.Net.Dns::GetHostName_icall", dns_me }, { "System.Net.Sockets.SocketException::WSAGetLastError_icall", so_lasterr },
    { SO("Socket_icall"), so_new }, { SO("Available_icall"), so_avail }, { SO("LocalEndPoint_icall"), so_local }, { SO("Blocking_icall"), so_block }, { SO("RemoteEndPoint_icall"), so_remote }, { SO("Select_icall"), so_select }, { SO("Poll_icall"), so_poll }, { SO("Accept_icall"), so_accept }, { SO("Bind_icall"), so_bind }, { SO("Listen_icall"), so_listen }, { SO("Connect_icall"), so_connect }, { SO("Disconnect_icall"), so_disc }, { SO("Receive_array_icall"), so_recvv }, { SO("Receive_icall"), so_recv }, { SO("ReceiveFrom_icall"), so_recvfrom }, { SO("Send_array_icall"), so_sendv }, { SO("Send_icall"), so_send }, { SO("SendTo_icall"), so_sendto }, { SO("SendFile_icall"), so_sendfile }, { SO("Duplicate_icall"), so_dup }, { SO("GetSocketOption_arr_icall"), so_getarr }, { SO("GetSocketOption_obj_icall"), so_getobj }, { SO("SetSocketOption_icall"), so_setopt }, { SO("IOControl_icall"), so_ioctl }, { SO("Close_icall"), so_close }, { SO("Shutdown_icall"), so_shut },  { SO("SupportsPortReuse"), sys_null },
    { MM("OpenFileInternal"), mm_file }, { MM("OpenHandleInternal"), mm_handle }, { MM("CloseMapping"), mm_close }, { MM("Flush"), mm_flush }, { MM("ConfigureHandleInheritability"), mm_inherit }, { MM("Unmap"), mm_unmap }, { MM("MapInternal"), mm_view },
    { NULL, NULL } };
