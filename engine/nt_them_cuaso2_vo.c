// shell32: thư mục, mục và mảng mục của vỏ, kho thuộc tính, IFileOperation, biểu tượng trong EXE, và các hàm nhỏ quanh chúng.
#define _GNU_SOURCE
#include "nt_them_cuaso2.h"
#include "nt_thieu.h"
u64 native_stub(const char *dll, const char *name, ApiFn fn); // run.c
u32 shell_item_new(const char *path, void **o); u32 shell_items_new(char **path, int n, void **o); const char *shell_item_path(void *item); // nt_themshell.c
u32 c2_shell32_SHCreateStreamFor(Cpu *c, const char *path, void **o); u32 shell_item_bind(const char *path, const Guid *bhid, const Guid *iid, void **o);
enum { PM = 4096 };
#define WERR(e) (0x80070000u | (u32)(e))
static const Guid ID_FOLDER[] = { { 0x214E6, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } }, { 0x93F2F68C, 0x1D1B, 0x11D3, { 0xA3, 0x0E, 0x00, 0xC0, 0x4F, 0x79, 0xAB, 0xD1 } } }, ID_ENUMID = { 0x214F2, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } },
    ID_STORE = { 0x886D8EEB, 0x8CF2, 0x4446, { 0x8D, 0x02, 0xCD, 0xBA, 0x1D, 0xBD, 0xCF, 0x99 } }, ID_STREAM = { 0x0C, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } }, ID_ITEM = { 0x43826d1e, 0xe718, 0x42ee, { 0xbc, 0x55, 0xa1, 0xe2, 0x61, 0xc3, 0x7b, 0xfe } },
    ID_ENUMITEMS = { 0x70629033, 0xe363, 0x4a28, { 0xa5, 0x67, 0x0d, 0xb7, 0x80, 0x06, 0xe6, 0xd7 } };

// ---- danh sách định danh: một mục là {cb, "VGPD", đường dẫn đầy đủ UTF-16}, cùng dạng với nt_core_shell.h ----
static bool id_path(const u8 *p, char *o, size_t cap) { // đường dẫn của mục cuối; danh sách rỗng là Desktop
    const u8 *last = NULL; u16 k; if (!p) return false; while (memcpy(&k, p, 2), k) { last = p; p += k; } if (!last) { u16 t[260] = { 0 }; WIN("shell32", "SHGetFolderPathW", 0, 0, 0, 0, (u64)t); w2a(t, -1, o, cap); return true; }
    memcpy(&k, last, 2); if (k < 8 || memcmp(last + 2, "VGPD", 4)) return false; u16 *t = malloc(k + 2u); if (!t) return false; memcpy(t, last + 6, k - 6u); t[(k - 6) / 2] = 0; w2a(t, -1, o, cap); free(t); return true; }
static u8 *id_new(const char *path) { const size_t n = a2w(path, -1, NULL, 0) * 2 + 2; if (n > 60000) return NULL; u8 *p = proc_alloc(n + 8, true); if (!p) return NULL; const u16 cb = (u16)(n + 6); memcpy(p, &cb, 2); memcpy(p + 2, "VGPD", 4); u16 *t = malloc(n); if (t) { a2w(path, -1, t, n / 2); memcpy(p + 6, t, n); free(t); } return p; }
static u32 attrs(const char *path) { u16 *w = task_w(path); const u32 a = (u32)WIN("kernel32", "GetFileAttributesW", (u64)w); proc_free(w); return a; }
static const char *tail(const char *p) { const char *s = strrchr(p, '\\'); return s && s[1] ? s + 1 : p; }
static void parent_of(const char *p, char *o, size_t cap) { snprintf(o, cap, "%s", p); char *s = strrchr(o, '\\'); if (s) s[s == o + 2 ? 1 : 0] = 0; }
static u32 sfgao(const char *p) { const u32 a = attrs(p); if (a == ~0u) return 0; return (a & 0x10 ? 0x70000177u | 0x80000000u : 0x40400177u) | (a & 1 ? 0x40000 : 0) | (a & 2 ? 0x80000 : 0); } // SFGAO_*
static u32 give(void *o, const Guid *iid, void **out) { const u32 r = com_qi(o, iid, out); com_release(o); return r; }
static u32 item_iid(const char *path, const Guid *iid, void **out) { void *o; if (out) *out = NULL; else return E_POINTER; const u32 r = shell_item_new(path, &o); return r ? r : give(o, iid, out); }

// ---- IEnumIDList, IEnumShellItems trên một thư mục ----
typedef struct { Ob o; char **path; int n, at; } Lst;
static void lst_fin(void *p) { Lst *l = p; for (int i = 0; i < l->n; i++) free(l->path[i]); free(l->path); }
static int cmp_name(const void *a, const void *b) { return strcasecmp(*(char *const *)a, *(char *const *)b); }
static void lst_fill(Lst *l, const char *dir, u32 flags) { // flags: SHCONTF_FOLDERS 0x20, NONFOLDERS 0x40, INCLUDEHIDDEN 0x80
    char pat[PM + 8]; snprintf(pat, sizeof pat, "%s%s*", dir, dir[0] && dir[strlen(dir) - 1] == '\\' ? "" : "\\"); u16 *w = task_w(pat); u8 fd[592]; int cap = 0; const u64 h = WIN("kernel32", "FindFirstFileW", (u64)w, (u64)fd); proc_free(w); if (h == ~0ull) return;
    do { char f[1024], full[PM + 1100]; w2a((u16 *)(void *)(fd + 44), -1, f, sizeof f); u32 a; memcpy(&a, fd, 4); if (!strcmp(f, ".") || !strcmp(f, "..") || !(flags & (a & 0x10 ? 0x20 : 0x40)) || (a & 2 && !(flags & 0x80))) continue;
        if (l->n == cap) { char **q = realloc(l->path, sizeof *q * (size_t)(cap = cap ? cap * 2 : 32)); if (!q) break; l->path = q; } pat[strlen(pat) - 1] = 0; snprintf(full, sizeof full, "%s%s", pat, f); strcat(pat, "*"); l->path[l->n++] = strdup(full);
    } while (WIN("kernel32", "FindNextFileW", h, (u64)fd)); WIN("kernel32", "FindClose", h); if (l->n) qsort(l->path, (size_t)l->n, sizeof *l->path, cmp_name);
}
#define LST Lst *l = P(Lst, 0)
M(eid, Next) { LST; u32 n = 0; u64 *o = P(u64, 2); if (!o) return E_POINTER; while (n < U32(1) && l->at < l->n) o[n++] = (u64)id_new(l->path[l->at++]); if (P(u32, 3)) *P(u32, 3) = n; return n == U32(1) ? 0 : S_FALSE; }
M(eit, Next) { LST; u32 n = 0; void **o = P(void *, 2); if (!o) return E_POINTER; while (n < U32(1) && l->at < l->n) if (!shell_item_new(l->path[l->at++], o + n)) n++; if (P(u32, 3)) *P(u32, 3) = n; return n == U32(1) ? 0 : S_FALSE; }
M(lst, Skip) { LST; const u32 k = U32(1); if (k > (u32)(l->n - l->at)) { l->at = l->n; return S_FALSE; } l->at += (int)k; return 0; }
M(lst, Reset) { LST; l->at = 0; return 0; }
M(lst, Clone) { if (P(u64, 1)) *P(u64, 1) = 0; return E_NOTIMPL; }
static const ApiFn vt_eid[] = { o_QueryInterface, o_AddRef, o_Release, eid_Next, lst_Skip, lst_Reset, lst_Clone }, vt_eit[] = { o_QueryInterface, o_AddRef, o_Release, eit_Next, lst_Skip, lst_Reset, lst_Clone };
static Lst *lst_new(bool items, const char *dir, u32 flags) { Lst *l = items ? ob_new(sizeof *l, VT(eit, "IEnumShellItems"), &ID_ENUMITEMS, 1, lst_fin) : ob_new(sizeof *l, VT(eid, "IEnumIDList"), &ID_ENUMID, 1, lst_fin); if (l && dir) lst_fill(l, dir, flags); return l; }

// ---- IShellFolder2 trên thư mục thật ----
typedef struct { Ob o; char *path; } Fol;
static void fol_fin(void *p) { free(((Fol *)p)->path); }
static u32 fol_new(const char *path, const Guid *iid, void **out);
#define FOL Fol *f = P(Fol, 0)
M(fol, Parse) { // (hwnd, bc, tên, *đã đọc, *ra, *thuộc tính)
    FOL; char *n = txt(P(u16, 3)), full[PM * 2]; if (!P(u64, 5)) { free(n); return E_INVALIDARG; } *P(u64, 5) = 0; if (!n) return E_INVALIDARG;
    if ((n[0] && n[1] == ':') || n[0] == '\\') snprintf(full, sizeof full, "%s", n); else snprintf(full, sizeof full, "%s%s%s", f->path, f->path[strlen(f->path) - 1] == '\\' ? "" : "\\", n);
    if (P(u32, 4)) *P(u32, 4) = (u32)wlen(P(u16, 3)); free(n); const u32 a = sfgao(full); if (!a) return WERR(2); if (P(u32, 6)) *P(u32, 6) &= a; return (*P(u64, 5) = (u64)id_new(full)) ? 0 : E_OUTOFMEMORY; }
M(fol, Enum) { FOL; OUT(3); GIVE(lst_new(false, f->path, U32(2))); }
M(fol, Bind) { char p[PM]; if (!P(void *, 4)) return E_POINTER; *P(void *, 4) = NULL; if (!id_path(P(u8, 1), p, sizeof p)) return E_INVALIDARG; const u32 a = attrs(p); if (a == ~0u) return WERR(2); if (!(a & 0x10)) return guid_eq(P(Guid, 3), &ID_STREAM) ? c2_shell32_SHCreateStreamFor(c, p, P(void *, 4)) : E_NOINTERFACE; return fol_new(p, P(Guid, 3), P(void *, 4)); }
M(fol, Compare) { char a[PM], b[PM]; if (!id_path(P(u8, 2), a, sizeof a) || !id_path(P(u8, 3), b, sizeof b)) return E_INVALIDARG; const bool da = (attrs(a) & 0x10) != 0, db = (attrs(b) & 0x10) != 0; const int k = da != db ? (da ? -1 : 1) : strcasecmp(a, b); return k < 0 ? 0xffff : k > 0; }
M(fol, View) { if (!P(void *, 3)) return E_POINTER; *P(void *, 3) = NULL; return E_NOINTERFACE; }
M(fol, Attr) { FOL; u32 v = ~0u; char p[PM]; if (!P(u32, 3)) return E_INVALIDARG; if (!U32(1)) v = sfgao(f->path); else for (u32 i = 0; i < U32(1); i++) { if (!id_path(P(u8 *, 2)[i], p, sizeof p)) return E_INVALIDARG; v &= sfgao(p); } *P(u32, 3) &= v; return 0; }
M(fol, UI) { if (!P(void *, 6)) return E_POINTER; *P(void *, 6) = NULL; return E_NOINTERFACE; }
M(fol, Name) { FOL; char p[PM]; u8 *r = P(u8, 3); if (!r) return E_INVALIDARG; const u8 *id = P(u8, 1); if (!id || !(id[0] | id[1])) snprintf(p, sizeof p, "%s", f->path); else if (!id_path(id, p, sizeof p)) return E_INVALIDARG; const u32 fl = U32(2); const bool parsing = fl & 0x8000, in = fl & 1; memset(r, 0, 16); *(u64 *)(void *)(r + 8) = (u64)task_w(parsing && !in ? p : tail(p)); return 0; } // STRRET_WSTR
M(fol, SetName) { char p[PM], d[PM], to[PM * 2]; char *n = txt(P(u16, 3)); if (!n || !id_path(P(u8, 2), p, sizeof p)) { free(n); return E_INVALIDARG; } parent_of(p, d, sizeof d); snprintf(to, sizeof to, "%s\\%s", d, n); free(n); const u32 e = fs_move(p, to, true); if (e) return WERR(e); if (P(u64, 5)) *P(u64, 5) = (u64)id_new(to); return 0; }
M(fol, no) { return E_NOTIMPL; }
M(fol, col) { if (P(u32, 2)) *P(u32, 2) = 0; if (P(u32, 3)) *P(u32, 3) = 0; return 0; }
M(fol, colstate) { if (!P(u32, 2)) return E_INVALIDARG; if (U32(1) > 3) return E_INVALIDARG; *P(u32, 2) = U32(1) == 1 ? 0x12 : 0x11; return 0; } // SHCOLSTATE: hiện sẵn, kiểu chữ hay số
M(fol, details) { // (pidl, cột, SHELLDETAILS*): tên, cỡ, loại, ngày sửa
    static const char *const head[] = { "Name", "Size", "Type", "Date modified" }; u8 *d = P(u8, 3); char p[PM], t[PM]; if (!d || U32(2) > 3) return E_FAIL; memset(d, 0, 24); ((i32 *)(void *)d)[1] = U32(2) ? 15 : 30;
    if (!P(u8, 1)) snprintf(t, sizeof t, "%s", head[U32(2)]); else { if (!id_path(P(u8, 1), p, sizeof p)) return E_INVALIDARG; u8 fa[36] = { 0 }; u16 *w = task_w(p); WIN("kernel32", "GetFileAttributesExW", (u64)w, 0, (u64)fa); proc_free(w); u32 v[9]; memcpy(v, fa, 36); const bool dir = v[0] & 0x10; t[0] = 0;
        if (U32(2) == 0) snprintf(t, sizeof t, "%s", tail(p)); else if (U32(2) == 1) { if (!dir) snprintf(t, sizeof t, "%llu KB", (unsigned long long)((((u64)v[7] << 32 | v[8]) + 1023) / 1024)); } else if (U32(2) == 2) snprintf(t, sizeof t, "%s", dir ? "File folder" : "File"); else { u16 st[8] = { 0 }; WIN("kernel32", "FileTimeToSystemTime", (u64)&v[5], (u64)st); snprintf(t, sizeof t, "%u/%u/%u %02u:%02u", st[1], st[3], st[0], st[4], st[5]); } }
    *(u64 *)(void *)(d + 16) = (u64)task_w(t); return 0; }
static const ApiFn vt_fol[] = { o_QueryInterface, o_AddRef, o_Release, fol_Parse, fol_Enum, fol_Bind, fol_Bind, fol_Compare, fol_View, fol_Attr, fol_UI, fol_Name, fol_SetName, fol_no, fol_no, fol_col, fol_colstate, fol_no, fol_details, fol_no };
static u32 fol_new(const char *path, const Guid *iid, void **out) { if (!out) return E_POINTER; *out = NULL; Fol *f = ob_new(sizeof *f, VT(fol, "IShellFolder2"), ID_FOLDER, 2, fol_fin); if (!f) return E_OUTOFMEMORY; f->path = strdup(path); return give(f, iid ? iid : &ID_FOLDER[0], out); }
static void desktop(char *o) { static const u8 none[2] = { 0, 0 }; id_path(none, o, PM); }
W(shell32, SHGetDesktopFolder) { char p[PM]; desktop(p); return fol_new(p, &ID_FOLDER[0], P(void *, 0)); }
W(shell32, SHBindToObject) { char p[PM]; if (!P(void *, 4)) return E_POINTER; *P(void *, 4) = NULL; if (!id_path(P(u8, 1), p, sizeof p)) return E_INVALIDARG; if (!(attrs(p) & 0x10)) return WERR(2); return fol_new(p, P(Guid, 3), P(void *, 4)); }
W(shell32, SHBindToParent) { char p[PM], d[PM]; if (!P(void *, 2)) return E_POINTER; *P(void *, 2) = NULL; if (!id_path(P(u8, 0), p, sizeof p)) return E_INVALIDARG; parent_of(p, d, sizeof d); if (P(u64, 3)) *P(u64, 3) = WIN("shell32", "ILFindLastID", arg(c, 0)); return fol_new(d, P(Guid, 1), P(void *, 2)); }
W(shell32, SHBindToFolderIDListParent) { char p[PM], d[PM]; if (!P(void *, 3)) return E_POINTER; *P(void *, 3) = NULL; if (!id_path(P(u8, 1), p, sizeof p)) return E_INVALIDARG; parent_of(p, d, sizeof d); if (P(u64, 4)) *P(u64, 4) = WIN("shell32", "ILFindLastID", arg(c, 1)); return fol_new(d, P(Guid, 2), P(void *, 3)); }
W(shell32, SHGetRealIDL) { return (*P(u64, 2) = WIN("shell32", "ILClone", arg(c, 1))) ? 0 : E_OUTOFMEMORY; }

// ---- IPropertyStore trong bộ nhớ ----
typedef struct { Guid g; u32 pid; } PKey;
typedef struct { Ob o; int n, cap; struct { PKey k; Var v; } *e; pthread_mutex_t mu; } Store;
static void st_fin(void *p) { Store *s = p; for (int i = 0; i < s->n; i++) WIN("ole32", "PropVariantClear", (u64)&s->e[i].v); free(s->e); }
static int st_find(const Store *s, const PKey *k) { for (int i = 0; i < s->n; i++) if (!memcmp(&s->e[i].k, k, 20)) return i; return -1; }
M(st, Count) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = (u32)P(Store, 0)->n; return 0; }
M(st, At) { Store *s = P(Store, 0); if (!P(PKey, 2)) return E_POINTER; if (U32(1) >= (u32)s->n) return E_INVALIDARG; memcpy(P(void, 2), &s->e[U32(1)].k, 20); return 0; }
M(st, Get) { Store *s = P(Store, 0); Var *v = P(Var, 2); if (!v || !P(PKey, 1)) return E_POINTER; memset(v, 0, 24); const int i = st_find(s, P(PKey, 1)); return i < 0 ? 0 : (u32)WIN("ole32", "PropVariantCopy", (u64)v, (u64)&s->e[i].v); } // không có: VT_EMPTY và S_OK
M(st, Set) { Store *s = P(Store, 0); if (!P(Var, 2) || !P(PKey, 1)) return E_POINTER; Var t = { 0 }; const u32 r = (u32)WIN("ole32", "PropVariantCopy", (u64)&t, arg(c, 2)); if (r) return r; pthread_mutex_lock(&s->mu); int i = st_find(s, P(PKey, 1));
    if (i < 0) { if (s->n == s->cap) { void *q = realloc(s->e, sizeof *s->e * (size_t)(s->cap = s->cap ? s->cap * 2 : 8)); if (!q) { pthread_mutex_unlock(&s->mu); return E_OUTOFMEMORY; } s->e = q; } i = s->n++; memcpy(&s->e[i].k, P(void, 1), 20); memset(&s->e[i].v, 0, 24); }
    WIN("ole32", "PropVariantClear", (u64)&s->e[i].v); s->e[i].v = t; pthread_mutex_unlock(&s->mu); return 0; }
M(st, Commit) { return 0; }
static const ApiFn vt_st[] = { o_QueryInterface, o_AddRef, o_Release, st_Count, st_At, st_Get, st_Set, st_Commit };
static Store *st_new(void) { Store *s = ob_new(sizeof *s, VT(st, "IPropertyStore"), &ID_STORE, 1, st_fin); if (s) pthread_mutex_init(&s->mu, NULL); return s; }
W(propsys, PSCreateMemoryPropertyStore) { if (!P(void *, 1)) return E_POINTER; *P(void *, 1) = NULL; Store *s = st_new(); return s ? give(s, P(Guid, 0), P(void *, 1)) : E_OUTOFMEMORY; }
static struct { u64 h; Store *s; } winst[64]; static pthread_mutex_t win_mu = PTHREAD_MUTEX_INITIALIZER;
W(shell32, SHGetPropertyStoreForWindow) { // mỗi cửa sổ một kho: chương trình đặt AppUserModel.ID ở đây
    void **o = P(void *, 2); if (!o) return E_POINTER; *o = NULL; if (!U32W("IsWindow", arg(c, 0))) return E_INVALIDARG; pthread_mutex_lock(&win_mu); int i = 0, f = -1; for (; i < 64 && winst[i].h != arg(c, 0); i++) if (f < 0 && !winst[i].s) f = i;
    if (i == 64) { i = f < 0 ? 0 : f; if (winst[i].s) ob_put(winst[i].s); winst[i].h = arg(c, 0); winst[i].s = st_new(); } Store *s = ob_keep(winst[i].s); pthread_mutex_unlock(&win_mu); return s ? give(s, P(Guid, 1), o) : E_OUTOFMEMORY; }
static u32 path_store(const char *path, const Guid *iid, void **o) { // System.ItemNameDisplay, System.ItemPathDisplay, System.Size
    static const PKey name = { { 0xB725F130, 0x47EF, 0x101A, { 0xA5, 0xF1, 0x02, 0x60, 0x8C, 0x9E, 0xEB, 0xAC } }, 10 }, size = { { 0xB725F130, 0x47EF, 0x101A, { 0xA5, 0xF1, 0x02, 0x60, 0x8C, 0x9E, 0xEB, 0xAC } }, 12 }, full = { { 0xE3E0584C, 0xB788, 0x4A5A, { 0xBB, 0x20, 0x7F, 0x5A, 0x44, 0xC9, 0xAC, 0xDD } }, 7 };
    if (!o) return E_POINTER; *o = NULL; if (attrs(path) == ~0u) return WERR(2); Store *s = st_new(); if (!s || !(s->e = calloc(3, sizeof *s->e))) return E_OUTOFMEMORY; s->cap = 3; u8 fa[36] = { 0 }; u16 *w = task_w(path); WIN("kernel32", "GetFileAttributesExW", (u64)w, 0, (u64)fa); proc_free(w); u32 v[9]; memcpy(v, fa, 36);
    s->e[0].k = name; s->e[0].v.vt = 31; s->e[0].v.p = task_w(tail(path)); s->e[1].k = full; s->e[1].v.vt = 31; s->e[1].v.p = task_w(path); s->e[2].k = size; s->e[2].v.vt = 21; s->e[2].v.q = (u64)v[7] << 32 | v[8]; s->n = v[0] & 0x10 ? 2 : 3; return give(s, iid, o); }
W(shell32, SHGetPropertyStoreFromParsingName) { char *p = txt(P(u16, 0)); if (!p) return E_INVALIDARG; const u32 r = path_store(p, P(Guid, 3), P(void *, 4)); free(p); return r; }
W(shell32, SHPropStgCreate) { if (P(u64, 7)) *P(u64, 7) = 0; return E_NOTIMPL; }
W(shell32, SHPropStgReadMultiple) { if (!arg(c, 0)) return E_INVALIDARG; const u64 a[3] = { U32(2), arg(c, 3), arg(c, 4) }; return com_call(P(void, 0), 3, 3, a); }
W(shell32, SHPropStgWriteMultiple) { if (!arg(c, 0)) return E_INVALIDARG; const u64 a[4] = { U32(2), arg(c, 3), arg(c, 4), U32(5) }; return com_call(P(void, 0), 4, 4, a); }

// ---- mục của vỏ ----
u32 c2_shell32_SHCreateStreamFor(Cpu *c, const char *path, void **o) { (void)c; u16 *w = task_w(path); const u32 r = (u32)WIN("shlwapi", "SHCreateStreamOnFileW", (u64)w, 0x20, (u64)o); proc_free(w); return r; }
u32 shell_item_bind(const char *path, const Guid *bhid, const Guid *iid, void **o) { // IShellItem::BindToHandler
    if (!o) return E_POINTER; *o = NULL; const u32 k = bhid ? bhid->a : 0;
    if (k == 0x3981e224) return attrs(path) & 0x10 ? fol_new(path, iid, o) : E_NOINTERFACE;        // BHID_SFObject
    if (k == 0x1cebb3ab) return c2_shell32_SHCreateStreamFor(&self->cpu, path, o);                    // BHID_Stream
    if (k == 0x0384e1a4) return path_store(path, iid, o);                                             // BHID_PropertyStore
    if (k == 0x4621a4e3 || k == 0x94f60519) { Lst *l = lst_new(true, path, 0xe0); return l ? give(l, iid, o) : E_OUTOFMEMORY; } // BHID_StorageEnum, BHID_EnumItems
    return E_NOINTERFACE; }
W(shell32, SHCreateItemFromParsingName) { char *p = txt(P(u16, 0)), f[PM]; if (P(void *, 3)) *P(void *, 3) = NULL; if (!p || !*p) { free(p); return E_INVALIDARG; } if (!strncasecmp(p, "shell:", 6)) { free(p); return WERR(2); } const bool ok = path_full(p, f, sizeof f); free(p); if (!ok || attrs(f) == ~0u) return WERR(2); return item_iid(f, P(Guid, 2), P(void *, 3)); }
W(shell32, SHCreateItemFromIDList) { char p[PM]; if (P(void *, 2)) *P(void *, 2) = NULL; return id_path(P(u8, 0), p, sizeof p) ? item_iid(p, P(Guid, 1), P(void *, 2)) : E_INVALIDARG; }
W(shell32, SHCreateShellItem) { char p[PM]; if (P(void *, 3)) *P(void *, 3) = NULL; return id_path(P(u8, 2), p, sizeof p) ? item_iid(p, &ID_ITEM, P(void *, 3)) : E_INVALIDARG; }
W(shell32, SHCreateItemWithParent) { char p[PM]; if (P(void *, 4)) *P(void *, 4) = NULL; return id_path(P(u8, 2), p, sizeof p) ? item_iid(p, P(Guid, 3), P(void *, 4)) : E_INVALIDARG; }
static char *item_text(void *item) { u64 w = 0; const u64 a[2] = { 0x80058000u, (u64)&w }; if (!item || com_call(item, 5, 2, a) || !w) return NULL; char *t = txt((u16 *)w); proc_free((void *)w); return t; } // SIGDN_FILESYSPATH
static u32 item_under(const char *dir, const u16 *name, const Guid *iid, void **o) { char *n = txt(name), f[PM * 2]; if (o) *o = NULL; if (!n) return E_INVALIDARG; snprintf(f, sizeof f, "%s%s%s", dir, *n ? "\\" : "", n); free(n); return attrs(f) == ~0u ? WERR(2) : item_iid(f, iid, o); }
W(shell32, SHCreateItemFromRelativeName) { char *d = item_text(P(void, 0)); if (!d) return E_INVALIDARG; const u32 r = item_under(d, P(u16, 1), P(Guid, 3), P(void *, 4)); free(d); return r; }
static char *known(u64 id) { u64 w = 0; if ((u32)WIN("shell32", "SHGetKnownFolderPath", id, 0, 0, (u64)&w) || !w) return NULL; char *t = txt((u16 *)w); proc_free((void *)w); return t; }
W(shell32, SHCreateItemInKnownFolder) { if (P(void *, 4)) *P(void *, 4) = NULL; char *d = known(arg(c, 0)); if (!d) return WERR(2); const u32 r = item_under(d, P(u16, 2) ? P(u16, 2) : u"", P(Guid, 3), P(void *, 4)); free(d); return r; }
W(shell32, SHGetKnownFolderItem) { if (P(void *, 4)) *P(void *, 4) = NULL; char *d = known(arg(c, 0)); if (!d) return WERR(2); const u32 r = item_iid(d, P(Guid, 3), P(void *, 4)); free(d); return r; }
W(shell32, SHGetNameFromIDList) { char p[PM]; void *it; if (!P(u64, 2)) return E_POINTER; *P(u64, 2) = 0; if (!id_path(P(u8, 0), p, sizeof p)) return E_INVALIDARG; u32 r = shell_item_new(p, &it); if (r) return r; const u64 a[2] = { U32(1), arg(c, 2) }; r = com_call(it, 5, 2, a); com_release(it); return r; }
W(shell32, SHGetIDListFromObject) { if (!P(u64, 1)) return E_POINTER; *P(u64, 1) = 0; void *it = NULL; if (!P(void, 0)) return E_NOINTERFACE; Ob *o = P(Ob, 0); if (o->ids == ID_FOLDER) return (*P(u64, 1) = (u64)id_new(((Fol *)o)->path)) ? 0 : E_OUTOFMEMORY; if (com_qi(o, &ID_ITEM, &it)) return E_NOINTERFACE; char *p = item_text(it); com_release(it); if (!p) return E_FAIL; *P(u64, 1) = (u64)id_new(p); free(p); return 0; }
W(shell32, SHGetItemFromObject) { u64 id = 0; if (P(void *, 2)) *P(void *, 2) = NULL; const u32 r = (u32)WIN("shell32", "SHGetIDListFromObject", arg(c, 0), (u64)&id); if (r) return r; char p[PM]; const bool ok = id_path((u8 *)id, p, sizeof p); proc_free((void *)id); return ok ? item_iid(p, P(Guid, 1), P(void *, 2)) : E_FAIL; }
static u32 items_ids(u32 n, u8 **id, const Guid *iid, void **o) { if (!o) return E_POINTER; *o = NULL; if (!n || n > 65536 || !id) return E_INVALIDARG; char **p = calloc(n, 8), t[PM]; if (!p) return E_OUTOFMEMORY; u32 k = 0; for (; k < n && id_path(id[k], t, sizeof t); k++) p[k] = strdup(t); void *a; u32 r = k < n ? E_INVALIDARG : shell_items_new(p, (int)n, &a); while (k--) free(p[k]); free(p); if (r) return r; if (!iid) { *o = a; return 0; } return give(a, iid, o); }
W(shell32, SHCreateShellItemArrayFromIDLists) { return items_ids(U32(0), P(u8 *, 1), NULL, P(void *, 2)); }
W(shell32, SHCreateShellItemArray) { return items_ids(U32(2), P(u8 *, 3), NULL, P(void *, 4)); }
W(shell32, SHCreateShellItemArrayFromShellItem) { void **o = P(void *, 2), *a; if (!o) return E_POINTER; *o = NULL; char *p = item_text(P(void, 0)); if (!p) return E_INVALIDARG; const u32 r = shell_items_new(&p, 1, &a); free(p); return r ? r : give(a, P(Guid, 1), o); }
W(shell32, SHCreateShellItemArrayFromDataObject) { if (P(void *, 2)) *P(void *, 2) = NULL; return arg(c, 0) ? E_NOINTERFACE : E_INVALIDARG; }
W(shell32, SHGetItemFromDataObject) { if (P(void *, 3)) *P(void *, 3) = NULL; return arg(c, 0) ? E_NOINTERFACE : E_INVALIDARG; }

// ---- IFileOperation ----
typedef struct { int what; char *from, *to; } Job; // 0 đổi tên, 1 dời, 2 chép, 3 xóa, 4 tạo
typedef struct { Ob o; Job *j; int n, cap; bool aborted; } FileOp;
static const Guid ID_FOP = { 0x947aab5f, 0x0a5c, 0x4c13, { 0xb4, 0xd6, 0x4b, 0xf7, 0x83, 0x6f, 0xc9, 0xf8 } };
static void fo_wipe(void *p) { FileOp *f = p; for (int i = 0; i < f->n; i++) free(f->j[i].from), free(f->j[i].to); free(f->j); f->j = NULL; f->n = f->cap = 0; }
static u32 fo_add(FileOp *f, int what, char *from, const char *dir, const u16 *name) { // nhận luôn from
    if (!from) return E_INVALIDARG; char to[PM * 2] = "", *n = txt(name); if (what == 0) { char d[PM]; parent_of(from, d, sizeof d); snprintf(to, sizeof to, "%s\\%s", d, n ? n : ""); } else if (what < 3) snprintf(to, sizeof to, "%s\\%s", dir, n && *n ? n : tail(from)); free(n);
    if (f->n == f->cap) { Job *q = realloc(f->j, sizeof *q * (size_t)(f->cap = f->cap ? f->cap * 2 : 8)); if (!q) { free(from); return E_OUTOFMEMORY; } f->j = q; } f->j[f->n++] = (Job){ what, from, strdup(to) }; return 0; }
static u32 fo_many(FileOp *f, int what, void *unk, const char *dir, const u16 *name) { // một IShellItem hoặc một IShellItemArray
    void *a = NULL; static const Guid arr = { 0xb63ea76d, 0x1f85, 0x456f, { 0xa1, 0x9c, 0x48, 0x15, 0x9e, 0xfa, 0x85, 0x8b } }; if (!unk) return E_INVALIDARG;
    if (com_qi(unk, &arr, &a)) { if (com_qi(unk, &ID_ITEM, &a)) return E_NOINTERFACE; char *p = item_text(a); com_release(a); return fo_add(f, what, p, dir, name); }
    u32 n = 0, r = 0; const u64 k[1] = { (u64)&n }; com_call(a, 7, 1, k); for (u32 i = 0; i < n && !r; i++) { void *it = NULL; const u64 g[2] = { i, (u64)&it }; if (com_call(a, 8, 2, g) || !it) continue; r = fo_add(f, what, item_text(it), dir, name); com_release(it); } com_release(a); return r; }
#define FOP FileOp *f = P(FileOp, 0)
M(fo, ok) { return 0; }
M(fo, advise) { if (P(u32, 2)) *P(u32, 2) = 1; return 0; }
M(fo, rename) { FOP; return fo_many(f, 0, P(void, 1), "", P(u16, 2)); }
static u32 fo_to(FileOp *f, int what, void *it, void *dir, const u16 *name) { char *d = item_text(dir); if (!d) return E_INVALIDARG; const u32 r = fo_many(f, what, it, d, name); free(d); return r; }
M(fo, move) { FOP; return fo_to(f, 1, P(void, 1), P(void, 2), P(u16, 3)); }
M(fo, moves) { FOP; return fo_to(f, 1, P(void, 1), P(void, 2), NULL); }
M(fo, copy) { FOP; return fo_to(f, 2, P(void, 1), P(void, 2), P(u16, 3)); }
M(fo, copies) { FOP; return fo_to(f, 2, P(void, 1), P(void, 2), NULL); }
M(fo, del) { FOP; return fo_many(f, 3, P(void, 1), "", NULL); }
M(fo, create) { FOP; char *d = item_text(P(void, 1)), *n = txt(P(u16, 3)), t[PM * 2]; if (!d || !n) { free(d); free(n); return E_INVALIDARG; } snprintf(t, sizeof t, "%s\\%s", d, n); free(d); free(n); return fo_add(f, U32(2) & 0x10 ? 4 : 5, strdup(t), "", NULL); }
M(fo, perform) { FOP; if (!f->n) return E_UNEXPECTED; u32 bad = 0; for (int i = 0; i < f->n; i++) { const Job *j = f->j + i; u32 e = 0; const bool dir = attrs(j->from) != ~0u && attrs(j->from) & 0x10;
        if (j->what == 2 && dir) { u8 op[56] = { 0 }; u16 a[PM] = { 0 }, b[PM] = { 0 }; a2w(j->from, -1, a, PM - 2); a2w(j->to, -1, b, PM - 2); *(u32 *)(void *)(op + 8) = 2; *(u64 *)(void *)(op + 16) = (u64)a; *(u64 *)(void *)(op + 24) = (u64)b; *(u16 *)(void *)(op + 32) = 0x614; e = (u32)WIN("shell32", "SHFileOperationW", (u64)op); }
        else switch (j->what) { case 0: e = fs_move(j->from, j->to, true); break; case 1: e = fs_move(j->from, j->to, false); break; case 2: e = fs_copy(j->from, j->to); break; case 3: e = fs_delete(j->from, dir, true); break; case 4: e = fs_mkdir(j->from); break; default: { u16 *w = task_w(j->from); const u64 h = WIN("kernel32", "CreateFileW", (u64)w, 0x40000000u, 0, 0, 1, 0x80, 0); proc_free(w); if (h == ~0ull) e = get_err(c); else WIN("kernel32", "CloseHandle", h); } }
        if (e && !bad) bad = e; } f->aborted = bad != 0; fo_wipe(f); return bad ? WERR(bad) : 0; }
M(fo, aborted) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = P(FileOp, 0)->aborted; return 0; }
static const ApiFn vt_fo[] = { o_QueryInterface, o_AddRef, o_Release, fo_advise, fo_ok, fo_ok, fo_ok, fo_ok, fo_ok, fo_ok, fo_ok, fo_ok, fo_rename, fo_rename, fo_move, fo_moves, fo_copy, fo_copies, fo_del, fo_del, fo_create, fo_perform, fo_aborted };
static u32 fo_make(const Guid *iid, void **o) { FileOp *f = ob_new(sizeof *f, VT(fo, "IFileOperation"), &ID_FOP, 1, fo_wipe); return f ? give(f, iid, o) : E_OUTOFMEMORY; }
__attribute__((constructor)) static void vo_classes(void) { static const Guid fop = { 0x3ad05575, 0x8857, 0x4850, { 0x92, 0x77, 0x11, 0xb8, 0x5b, 0xdb, 0x8e, 0x09 } }; com_register(&fop, fo_make); }

// ---- biểu tượng nằm trong EXE, DLL, ICO ----
typedef struct { int want, n; u16 id; u16 name[128]; bool hit; } IconFind;
static u64 icon_enum(Cpu *c) { IconFind *f = P(IconFind, 3); const u64 nm = arg(c, 2); const bool num = nm < 65536; if (f->want < 0 ? num && (int)nm == -f->want : f->n == f->want) { f->hit = true; if (num) f->id = (u16)nm, f->name[0] = 0; else { const size_t k = MIN(wlen((u16 *)nm), (size_t)127); memcpy(f->name, (u16 *)nm, k * 2); f->name[k] = 0; } } f->n++; return 1; }
static u32 icon_count(const u16 *file) { char *t = txt(file); const size_t n = t ? strlen(t) : 0; const bool ico = n > 4 && !strcasecmp(t + n - 4, ".ico"); free(t); if (ico) return WIN("kernel32", "GetFileAttributesW", (u64)file) != 0xffffffffu; const u64 m = WIN("kernel32", "LoadLibraryExW", (u64)file, 0, 0x22); if (!m) return 0; IconFind f = { .want = 1 << 30 }; WIN("kernel32", "EnumResourceNamesW", m, 14, native_stub("shell32", "icon_enum", icon_enum), (u64)&f); WIN("kernel32", "FreeLibrary", m); return (u32)f.n; }
static u64 icon_load(const u16 *file, int index, int w, int h, u32 *id) { // index < 0: số hiệu tài nguyên
    char *t = txt(file); const size_t n = t ? strlen(t) : 0; const bool ico = n > 4 && !strcasecmp(t + n - 4, ".ico"); free(t); if (id) *id = 0; if (!n) return 0; if (ico) return index ? 0 : U32W("LoadImageW", 0, (u64)file, 1, (u64)w, (u64)h, 0x10);
    const u64 m = WIN("kernel32", "LoadLibraryExW", (u64)file, 0, 0x22); if (!m) return 0; IconFind f = { .want = index }; WIN("kernel32", "EnumResourceNamesW", m, 14, native_stub("shell32", "icon_enum", icon_enum), (u64)&f); u64 out = 0;
    const u64 r = f.hit ? WIN("kernel32", "FindResourceW", m, f.name[0] ? (u64)f.name : f.id, 14) : 0, d = r ? WIN("kernel32", "LoadResource", m, r) : 0, p = d ? WIN("kernel32", "LockResource", d) : 0;
    const u32 k = p ? (u32)U32W("LookupIconIdFromDirectoryEx", p, 1, (u64)w, (u64)h, 0) : 0; const u64 r2 = k ? WIN("kernel32", "FindResourceW", m, k, 3) : 0, d2 = r2 ? WIN("kernel32", "LoadResource", m, r2) : 0, p2 = d2 ? WIN("kernel32", "LockResource", d2) : 0;
    if (p2) out = U32W("CreateIconFromResourceEx", p2, WIN("kernel32", "SizeofResource", m, r2), 1, 0x30000, (u64)w, (u64)h, 0); if (id) *id = k; WIN("kernel32", "FreeLibrary", m); return out; }
static u64 icon_ex(Cpu *c, bool w) { // (tệp, chỉ số, *lớn, *nhỏ, số): chỉ số -1 với hai con trỏ rỗng là đếm
    char *t = txt_aw(P(void, 0), w); if (!t) return 0; u16 *f = task_w(t); free(t); u64 *big = P(u64, 2), *small = P(u64, 3), n = 0; if (I32(1) == -1 || (!big && !small)) { n = icon_count(f); if (I32(1) == -1 && (big || small)) n = 0; proc_free(f); return n; }
    if (WIN("kernel32", "GetFileAttributesW", (u64)f) == 0xffffffffu) { proc_free(f); set_err(c, 2); return 0xffffffffu; } for (u32 i = 0; i < U32(4); i++) { const int at = I32(1) < 0 ? I32(1) - (int)i : I32(1) + (int)i; const u64 b = big ? big[i] = icon_load(f, at, 32, 32, NULL) : 0, s = small ? small[i] = icon_load(f, at, 16, 16, NULL) : 0; n += b || s; } proc_free(f); return n; }
W(shell32, ExtractIconExW) { return icon_ex(c, true); }
W(shell32, ExtractIconExA) { return icon_ex(c, false); }
FWD(shell32, ExtractIconEx, "shell32", ExtractIconExA, 5)
static u64 icon_one(Cpu *c, bool w) { char *t = txt_aw(P(void, 1), w); if (!t) return 0; u16 *f = task_w(t); free(t); u64 r = I32(2) == -1 ? icon_count(f) : icon_load(f, I32(2), 32, 32, NULL); proc_free(f); return r; }
W(shell32, ExtractIconW) { return icon_one(c, true); }
W(shell32, ExtractIconA) { return icon_one(c, false); }
static u64 assoc_icon(Cpu *c, bool w) { if (P(u16, 3)) *P(u16, 3) = 0; char *t = txt_aw(P(void, 1), w); u64 h = 0; if (t) { u16 *f = task_w(t); h = icon_load(f, P(u16, 2) ? *P(u16, 2) : 0, 32, 32, NULL); proc_free(f); free(t); } return h ? h : U32W("LoadIconW", 0, 32512); }
W(shell32, ExtractAssociatedIconExW) { return assoc_icon(c, true); }
W(shell32, ExtractAssociatedIconExA) { return assoc_icon(c, false); }
static u64 priv_icons(Cpu *c, bool w) { // (tệp, chỉ số, cx, cy, *hình, *số hiệu, số, cờ)
    char *t = txt_aw(P(void, 0), w); if (!t) return 0; u16 *f = task_w(t); free(t); u64 *o = P(u64, 4), n = 0; if (!o) n = icon_count(f); else if (WIN("kernel32", "GetFileAttributesW", (u64)f) == 0xffffffffu) n = 0xffffffffu; else for (u32 i = 0; i < U32(6); i++) { o[i] = icon_load(f, I32(1) + (int)i, I32(2) & 0xffff ? I32(2) & 0xffff : 32, I32(3) & 0xffff ? I32(3) & 0xffff : 32, P(u32, 5) ? P(u32, 5) + i : NULL); n += o[i] != 0; } proc_free(f); return n; }
W(user32, PrivateExtractIconsW) { return priv_icons(c, true); }
W(user32, PrivateExtractIconsA) { return priv_icons(c, false); }
FWD(user32, PrivateExtractIconExW, "shell32", ExtractIconExW, 5)
FWD(user32, PrivateExtractIconExA, "shell32", ExtractIconExA, 5)
FWD(shell32, SHExtractIconsW, "user32", PrivateExtractIconsW, 8)
W(shell32, PickIconDlg) { return 0; } // không có bảng chọn: như người dùng bấm Hủy
W(shell32, FreeIconList) { return 0; }

// ---- hàm nhỏ của shell32 ----
W(shell32, ILCreateFromPath) { return WIN("shell32", "ILCreateFromPathW", arg(c, 0)); }
W(shell32, SHCloneSpecialIDList) { u64 p = 0; WIN("shell32", "SHGetSpecialFolderLocation", arg(c, 0), U32(1), (u64)&p); return p; }
W(shell32, ILSaveToStream) { const u8 *p = P(u8, 1); u32 n = 0; u16 k; if (!arg(c, 0)) return E_INVALIDARG; if (p) while (memcpy(&k, p + n, 2), k) n += k; if (p) n += 2; const u64 a[3] = { (u64)&n, 4, 0 }, b[3] = { (u64)p, n, 0 }; const u32 r = com_call(P(void, 0), 4, 3, a); return r || !n ? r : com_call(P(void, 0), 4, 3, b); }
W(shell32, ILLoadFromStream) { if (!P(u64, 1) || !arg(c, 0)) return E_INVALIDARG; if (*P(u64, 1)) proc_free((void *)*P(u64, 1)); *P(u64, 1) = 0; u32 n = 0, got = 0; const u64 a[3] = { (u64)&n, 4, (u64)&got }; u32 r = com_call(P(void, 0), 3, 3, a); if (r || got != 4) return E_FAIL; if (!n) return 0; if (n > 1 << 20 || n < 2) return E_FAIL; u8 *p = proc_alloc(n + 2, true); if (!p) return E_OUTOFMEMORY; const u64 b[3] = { (u64)p, n, (u64)&got }; r = com_call(P(void, 0), 3, 3, b); u32 at = 0; u16 k = 0; while (at + 2 <= n && (memcpy(&k, p + at, 2), k)) at += k; if (r || got != n || at + 2 > n || k) { proc_free(p); return E_FAIL; } *P(u64, 1) = (u64)p; return 0; }
FWD(shell32, SHFileOperation, "shell32", SHFileOperationA, 1)
FWD(shell32, SHGetFileInfo, "shell32", SHGetFileInfoA, 5)
FWD(shell32, SHBrowseForFolder, "shell32", SHBrowseForFolderA, 1)
FWD(shell32, SHGetPathFromIDList, "shell32", SHGetPathFromIDListA, 2)
FWD(shell32, Shell_NotifyIcon, "shell32", Shell_NotifyIconA, 2)
FWD(shell32, ShellExecuteEx, "shell32", ShellExecuteExA, 1)
FWD(shell32, SHGetNewLinkInfo, "shell32", SHGetNewLinkInfoA, 5)
FWD(shell32, SHGetDiskFreeSpaceA, "shell32", SHGetDiskFreeSpaceExA, 4)
FWD(shell32, StrChrIA, "shlwapi", StrChrIA, 2)
FWD(shell32, StrChrIW, "shlwapi", StrChrIW, 2)
FWD(shell32, StrNCmpA, "shlwapi", StrCmpNA, 3)
FWD(shell32, StrNCmpW, "shlwapi", StrCmpNW, 3)
FWD(shell32, StrNCmpIA, "shlwapi", StrCmpNIA, 3)
FWD(shell32, StrNCmpIW, "shlwapi", StrCmpNIW, 3)
FWD(shell32, StrCpyNA, "kernel32", lstrcpynA, 3)
FWD(shell32, StrCpyNW, "kernel32", lstrcpynW, 3)
FWD(shell32, StrNCpyA, "kernel32", lstrcpynA, 3)
FWD(shell32, StrNCpyW, "kernel32", lstrcpynW, 3)
FWD(shell32, StrRChrA, "shlwapi", StrRChrA, 3)
FWD(shell32, StrRChrIA, "shlwapi", StrRChrIA, 3)
FWD(shell32, StrRChrIW, "shlwapi", StrRChrIW, 3)
FWD(shell32, StrRStrIA, "shlwapi", StrRStrIA, 3)
FWD(shell32, StrRStrIW, "shlwapi", StrRStrIW, 3)
FWD(shell32, SHCLSIDFromString, "ole32", CLSIDFromString, 2)
FWD(shell32, SHAllocShared, "shlwapi", SHAllocShared, 3)
FWD(shell32, SHLockShared, "shlwapi", SHLockShared, 2)
FWD(shell32, SHUnlockShared, "shlwapi", SHUnlockShared, 1)
FWD(shell32, SHFreeShared, "shlwapi", SHFreeShared, 2)
W(shell32, SHILCreateFromPath) { if (P(u32, 2)) *P(u32, 2) &= 0x40400177u; return (u32)WIN("shell32", "SHParseDisplayName", arg(c, 0), 0, arg(c, 1), 0, arg(c, 2)); }
FWD(shell32, DriveType, "shell32", RealDriveType, 2)
W(shell32, IsLFNDriveA) { return 1; }                  // hệ tệp ở đây luôn nhận tên dài
W(shell32, IsLFNDriveW) { return 1; }
W(shell32, IsLFNDrive) { return 1; }
W(shell32, Win32DeleteFile) { const u16 *p = P(u16, 0); return WIN("kernel32", "DeleteFileW", (u64)p) || WIN("kernel32", "RemoveDirectoryW", (u64)p); }
static u64 mk_unique(const u16 *dir, const u16 *spec, u16 *o, u32 cap, bool paren) { // tên.đuôi, tên (2).đuôi, ...
    char *d = txt(dir), *s = txt(spec), t[PM * 2]; if (!d || !s) { free(d); free(s); return 0; } const char *dot = strrchr(s, '.'); const int n = dot ? (int)(dot - s) : (int)strlen(s); u64 r = 0; for (int i = 1; i < 10000 && !r; i++) { if (i == 1) snprintf(t, sizeof t, "%s\\%s", d, s); else snprintf(t, sizeof t, paren ? "%s\\%.*s (%d)%s" : "%s\\%.*s%d%s", d, n, s, i, dot ? dot : ""); if (attrs(t) == ~0u) { r = a2w(t, -1, NULL, 0) < cap; if (r) a2w(t, -1, o, cap); break; } } free(d); free(s); return r; }
W(shell32, PathYetAnotherMakeUniqueName) { return mk_unique(P(u16, 1), P(u16, 3) ? P(u16, 3) : P(u16, 2), P(u16, 0), 260, true); }
W(shell32, PathMakeUniqueName) { return mk_unique(P(u16, 4), P(u16, 3) ? P(u16, 3) : P(u16, 2), P(u16, 0), U32(1), true); }
W(shell32, PathGetShortPath) { u16 *p = P(u16, 0); WIN("kernel32", "GetShortPathNameW", (u64)p, (u64)p, 260); return 0; }
W(shell32, PathQualify) { u16 *p = P(u16, 0), t[260]; if (WIN("kernel32", "GetFullPathNameW", (u64)p, 260, (u64)t, 0)) memcpy(p, t, 520); return 0; }
W(shell32, PathResolve) { u16 *p = P(u16, 0), t[260]; if (WIN("kernel32", "SearchPathW", 0, (u64)p, U32(2) & 1 ? (u64)u".exe" : 0, 260, (u64)t, 0)) { memcpy(p, t, 520); return 1; } if (WIN("kernel32", "GetFullPathNameW", (u64)p, 260, (u64)t, 0)) memcpy(p, t, 520); return !(U32(2) & 1) || WIN("kernel32", "GetFileAttributesW", (u64)p) != 0xffffffffu; }
W(shell32, PathProcessCommand) { const u16 *p = P(u16, 0); const u32 n = (u32)wlen(p) + 1; if (!P(u16, 1)) return n; if (n > U32(2)) return ~0u; memcpy(P(u16, 1), p, n * 2); return n; }
static u64 dq(Cpu *c, bool w) { char *t = txt_aw(P(void, 0), w); if (!t) return 0; const bool q = strchr(t, ' ') != NULL; const u32 n = (u32)strlen(t); if (q && n + 3 <= U32(1)) { char *b = malloc(n + 3); if (b) { snprintf(b, n + 3, "\"%s\"", t); out_aw(P(void, 0), U32(1), b, w); free(b); } } free(t); return q ? (u64)(n + 2) | 1ull << 16 : n | 1ull << 16; }
W(shell32, CheckEscapesA) { return dq(c, false); }
W(shell32, CheckEscapesW) { return dq(c, true); }
W(shell32, SHPathPrepareForWriteW) { const u16 *p = P(u16, 2); if (!p) return E_INVALIDARG; char *t = txt(p), d[PM]; snprintf(d, sizeof d, "%s", t); free(t); if (U32(3) & 2) { char q[PM]; parent_of(d, q, sizeof q); snprintf(d, sizeof d, "%s", q); } if (attrs(d) != ~0u) return 0; if (!(U32(3) & 1)) return WERR(3); u16 *w = task_w(d); const u32 e = (u32)WIN("shell32", "SHCreateDirectoryExW", 0, (u64)w, 0); proc_free(w); return e ? WERR(e) : 0; } // SHPPFW_DIRCREATE, IGNOREFILENAME
W(shell32, SHPathPrepareForWriteA) { u16 *w = P(char, 2) ? task_w(P(char, 2)) : NULL; const u32 r = (u32)WIN("shell32", "SHPathPrepareForWriteW", arg(c, 0), arg(c, 1), (u64)w, U32(3)); proc_free(w); return r; }
W(shell32, SHOpenWithDialog) { return WERR(1155); }                                               // ERROR_NO_ASSOCIATION
W(shell32, SHAssocEnumHandlersForProtocolByApplication) { if (P(void *, 2)) *P(void *, 2) = NULL; return E_NOTFOUND; }
M(ah, Next) { if (P(u64, 2)) *P(u64, 2) = 0; if (P(u32, 3)) *P(u32, 3) = 0; return S_FALSE; }
static const Guid ID_EAH = { 0x973810ae, 0x9599, 0x4b88, { 0x9e, 0x4d, 0x6e, 0xe9, 0x8c, 0x95, 0x52, 0xda } };
static const ApiFn vt_ah[] = { o_QueryInterface, o_AddRef, o_Release, ah_Next };
W(shell32, SHAssocEnumHandlers) { OUT(2); GIVE(ob_new(sizeof(Ob), VT(ah, "IEnumAssocHandlers"), &ID_EAH, 1, NULL)); } // không ứng dụng nào đăng ký
W(shell32, SHEvaluateSystemCommandTemplate) { // tách "EXE" tham số, đòi EXE có thật
    char *t = txt(P(u16, 0)); if (!t || !P(u64, 1)) { free(t); return E_INVALIDARG; } char *e = t, *a; if (*t == '"') { e++; a = strchr(e, '"'); if (a) *a++ = 0; else a = t + strlen(t); } else { a = strchr(t, ' '); if (a) *a++ = 0; else a = t + strlen(t); } while (*a == ' ') a++;
    u16 *w = task_w(e), f[PM]; const bool ok = WIN("kernel32", "SearchPathW", 0, (u64)w, (u64)u".exe", PM, (u64)f, 0) != 0; proc_free(w); if (!ok) { free(t); return WERR(2); } *P(u64, 1) = (u64)task_dup(f); if (P(u64, 2)) { char *l = malloc(PM * 3 + strlen(a) + 8), *fa = txt(f); sprintf(l, "\"%s\" %s", fa, a); *P(u64, 2) = (u64)task_w(l); free(l); free(fa); } if (P(u64, 3)) *P(u64, 3) = (u64)task_w(a); free(t); return 0; }
W(shell32, SHGetLocalizedName) { if (P(u16, 1) && U32(2)) *P(u16, 1) = 0; if (P(u32, 3)) *P(u32, 3) = 0; return E_FAIL; }
W(shell32, SHRemoveLocalizedName) { return 0; }
W(shell32, SHIsFileAvailableOffline) { return E_INVALIDARG; }
W(shell32, SHSetTemporaryPropertyForItem) { return E_NOTIMPL; }
W(shell32, SHFlushClipboard) { return (u32)WIN("ole32", "OleFlushClipboard", 0); }
W(shell32, SHLoadInProc) { return E_NOTIMPL; }
W(shell32, SHLoadNonloadedIconOverlayIdentifiers) { return 0; }
W(shell32, SHGetIconOverlayIndexA) { return P(char, 0) ? ~0u : U32(1) < 4 ? U32(1) : ~0u; }
W(shell32, SHGetIconOverlayIndexW) { return P(u16, 0) ? ~0u : U32(1) < 4 ? U32(1) : ~0u; }
W(shell32, SHEnumerateUnreadMailAccountsW) { return S_FALSE; }
W(shell32, SHSetUnreadMailCountW) { return P(u16, 0) && P(u16, 2) ? 0 : E_INVALIDARG; }
W(shell32, SHMultiFileProperties) { return E_FAIL; }
W(shell32, SHObjectProperties) { return 0; }
W(shell32, SHFormatDrive) { return 0xfffffffdu; }                                                 // SHFMT_NOFORMAT
W(shell32, SHFindFiles) { return 0; }
W(shell32, SHCreateQueryCancelAutoPlayMoniker) { if (P(void *, 0)) *P(void *, 0) = NULL; return E_NOTIMPL; }
W(shell32, SHCreateAssociationRegistration) { if (P(void *, 1)) *P(void *, 1) = NULL; return E_NOINTERFACE; }
W(shell32, SHCreateDefaultContextMenu) { if (P(void *, 2)) *P(void *, 2) = NULL; return E_NOTIMPL; }
W(shell32, SHCreateShellFolderView) { if (P(void *, 1)) *P(void *, 1) = NULL; return E_NOTIMPL; }
W(shell32, SHCreateShellFolderViewEx) { if (P(void *, 1)) *P(void *, 1) = NULL; return E_NOTIMPL; }
W(shell32, CDefFolderMenu_Create2) {
    if (P(void *, 8)) *P(void *, 8) = NULL;
    if (opt_on(OPT_MISSING)) missing_event(c,"import","shell32.dll!CDefFolderMenu_Create2");
    return E_NOTIMPL;
}
W(shell32, SHCreateFileExtractIconW) { if (P(void *, 3)) *P(void *, 3) = NULL; return E_NOTIMPL; }
W(shell32, SHShellFolderView_Message) { return 0; }
W(shell32, SHGetInstanceExplorer) { if (P(void *, 0)) *P(void *, 0) = NULL; return E_FAIL; }
W(shell32, SHSetInstanceExplorer) { return 0; }
W(shell32, SHGetSetFolderCustomSettings) { return E_FAIL; }
W(shell32, SHMapPIDLToSystemImageListIndex) { if (P(i32, 2)) *P(i32, 2) = -1; char p[PM]; return id_path(P(u8, 1), p, sizeof p) ? attrs(p) & 0x10 ? 3 : 0 : ~0u; }
W(shell32, SHMapIDListToImageListIndexAsync) { if (P(i32, 6)) *P(i32, 6) = 0; if (P(i32, 7)) *P(i32, 7) = 0; return 0; }
W(shell32, SHUpdateImageW) { return 0; }
W(shell32, SHUpdateImageA) { return 0; }
W(shell32, SHUpdateRecycleBinIcon) { return 0; }
W(shell32, SHHandleUpdateImage) { return ~0u; }
W(shell32, SHChangeNotification_Lock) { static u8 none[16]; if (P(u64, 2)) *P(u64, 2) = (u64)none; if (P(u32, 3)) *P(u32, 3) = 0; return 0; }
W(shell32, SHChangeNotification_Unlock) { return 1; }
W(shell32, SHLimitInputEdit) { return S_FALSE; }
W(shell32, SHRunControlPanel) { return 0; }
W(shell32, Control_RunDLLW) { return 0; }
W(shell32, Control_RunDLLA) { return 0; }
W(shell32, Control_RunDLL) { return 0; }
static u64 run_line(Cpu *c, bool w) { char *t = txt_aw(P(void, 2), w); if (!t) return 0; char *f = t, *a; if (*t == '"') { f++; a = strchr(f, '"'); if (a) *a++ = 0; } else { a = strchr(t, ' '); if (a) *a++ = 0; } u16 *wf = task_w(f), *wa = a ? task_w(a + strspn(a, " ")) : NULL; WIN("shell32", "ShellExecuteW", arg(c, 0), 0, (u64)wf, (u64)wa, 0, U32(3)); proc_free(wf); proc_free(wa); free(t); return 0; }
W(shell32, ShellExec_RunDLLW) { return run_line(c, true); }
W(shell32, ShellExec_RunDLLA) { return run_line(c, false); }
W(shell32, ShellExec_RunDLL) { return run_line(c, false); }
W(shell32, OpenAs_RunDLLW) { return 0; }
W(shell32, OpenAs_RunDLLA) { return 0; }
W(shell32, OpenAs_RunDLL) { return 0; }
W(shell32, RegenerateUserEnvironment) { const u64 e = WIN("kernel32", "GetEnvironmentStringsW", 0); if (P(u64, 0)) *P(u64, 0) = e; return e != 0; }
W(shell32, RestartDialog) { return U32W("MessageBoxW", arg(c, 0), P(u16, 1) ? arg(c, 1) : (u64)u"Restart your computer?", (u64)u"Restart", 0x24); }
W(shell32, RestartDialogEx) { return U32W("MessageBoxW", arg(c, 0), P(u16, 1) ? arg(c, 1) : (u64)u"Restart your computer?", (u64)u"Restart", 0x24); }
W(shell32, ReadCabinetState) { u8 *p = P(u8, 0); if (!p || U32(1) < 12) return 0; memset(p, 0, 12); p[0] = 12; p[2] = 2; p[4] = 9; return 1; } // CABINETSTATE mặc định
W(shell32, WriteCabinetState) { return P(u16, 0) && *P(u16, 0) >= 12; }
W(shell32, OpenRegStream) { return WIN("shlwapi", "SHOpenRegStream2W", arg(c, 0), arg(c, 1), arg(c, 2), U32(3)); }
W(shell32, SheGetDirA) { return WIN("kernel32", "GetCurrentDirectoryA", 260, arg(c, 1)) == 0; }
W(shell32, SheGetDirW) { return WIN("kernel32", "GetCurrentDirectoryW", 260, arg(c, 1)) == 0; }
W(shell32, SheChangeDirA) { return WIN("kernel32", "SetCurrentDirectoryA", arg(c, 0)) ? 0 : get_err(c); }
W(shell32, SheChangeDirW) { return WIN("kernel32", "SetCurrentDirectoryW", arg(c, 0)) ? 0 : get_err(c); }
static u64 new_link(Cpu *c, bool w) { // (đích, thư mục, *tên ra, *chép?, cờ): "Shortcut to X.lnk"
    char *t = U32(4) & 1 ? NULL : txt_aw(P(void, 0), w), *d = txt_aw(P(void, 1), w), b[PM]; if (U32(4) & 1) { if (!id_path(P(u8, 0), b, sizeof b)) { free(d); return 0; } t = strdup(b); } if (!t || !d) { free(t); free(d); return 0; }
    char nm[1024]; snprintf(nm, sizeof nm, "%.1000s", tail(t)); char *dot = strrchr(nm, '.'); if (dot) *dot = 0; strcat(nm, ".lnk"); u16 *wd = task_w(d), *wn = task_w(nm), o[PM] = { 0 }; const u64 r = mk_unique(wd, wn, o, PM, true); if (r) { char *s = txt(o); out_aw(P(void, 2), 260, s, w); free(s); } if (P(u32, 3)) *P(u32, 3) = 0; proc_free(wd); proc_free(wn); free(t); free(d); return r; }
W(shell32, SHGetNewLinkInfoW) { return new_link(c, true); }
W(shell32, SHGetNewLinkInfoA) { return new_link(c, false); }
static u32 find_data(Cpu *c, bool w) { char p[PM]; if (U32(2) != 1) return E_INVALIDARG; if (!id_path(P(u8, 1), p, sizeof p) || !P(void, 3)) return E_INVALIDARG; if (U32(4) < (w ? 592u : 320u)) return E_INVALIDARG; u16 *t = task_w(p); char *a = strdup(p); const u64 h = w ? WIN("kernel32", "FindFirstFileW", (u64)t, arg(c, 3)) : WIN("kernel32", "FindFirstFileA", (u64)a, arg(c, 3)); proc_free(t); free(a); if (h == ~0ull) return WERR(2); WIN("kernel32", "FindClose", h); return 0; } // SHGDFIL_FINDDATA
W(shell32, SHGetDataFromIDListW) { return find_data(c, true); }
W(shell32, SHGetDataFromIDListA) { return find_data(c, false); }
W(shell32, DAD_SetDragImage) { return 0; }
W(shell32, DAD_ShowDragImage) { return 0; }
W(shell32, DAD_DragEnterEx) { return 0; }
W(shell32, DAD_DragMove) { return 0; }
W(shell32, DAD_DragLeave) { return 0; }
W(shell32, DAD_AutoScroll) { return 0; }
W(shell32, SHDoDragDrop) { return (u32)WIN("ole32", "DoDragDrop", arg(c, 1), arg(c, 2), U32(3), arg(c, 4)); }
W(shell32, Shell_GetImageLists) { if (P(u64, 0)) *P(u64, 0) = 0; if (P(u64, 1)) *P(u64, 1) = 0; return 0; }
W(shell32, Shell_GetCachedImageIndexW) { return ~0u; }
W(shell32, Shell_GetCachedImageIndexA) { return ~0u; }
W(shell32, Shell_GetCachedImageIndex) { return ~0u; }
W(shell32, Shell_MergeMenus) { // (đích, nguồn, chỗ chèn, cộng số, số lớn nhất, cờ)
    u64 max = U32(3); const int n = (int)U32W("GetMenuItemCount", arg(c, 1)); u32 at = U32(2); for (int i = 0; i < n; i++) { u16 b[256] = { 0 }; u8 mi[80] = { 80 }; *(u32 *)(void *)(mi + 4) = 0x1 | 0x2 | 0x40 | 0x100; *(u64 *)(void *)(mi + 56) = (u64)b; *(u32 *)(void *)(mi + 64) = 256; if (!U32W("GetMenuItemInfoW", arg(c, 1), (u64)i, 1, (u64)mi)) continue; u32 *id = (u32 *)(void *)(mi + 16); if (!(*(u32 *)(void *)(mi + 8) & 0x800)) { const u32 k = *id + U32(3); if (k > U32(4)) continue; *id = k; if (k + 1 > max) max = k + 1; } U32W("InsertMenuItemW", arg(c, 0), at++, 1, (u64)mi); } return max; }
W(shell32, SignalFileOpen) { return 1; }
W(shell32, ShellHookProc) { return 0; }
W(shell32, SHFlushSFCache) { return 0; }
W(shell32, SHFind_InitMenuPopup) { return 0; }
W(shell32, SHAddFromPropSheetExtArray) { return 0; }
W(shell32, SHReplaceFromPropSheetExtArray) { return 0; }
W(shell32, SHCreatePropSheetExtArray) { return 0; }
W(shell32, SHDestroyPropSheetExtArray) { return 0; }
W(shell32, GetFileNameFromBrowse) { return 0; }
W(shell32, InitNetworkAddressControl) { return 0; }
W(shell32, ExtractVersionResource16W) { return 0; }
W(shell32, CallCPLEntry16) { return 0; }
W(shell32, WOWShellExecute) { return WIN("shell32", "ShellExecuteA", arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), U32(5)); }
FWD(shell32, ShellMessageBoxW, "shlwapi", ShellMessageBoxW, 12)
FWD(shell32, ShellMessageBoxA, "shlwapi", ShellMessageBoxA, 12)
W(shell32, SHCreateStdEnumFmtEtc) { if (P(void *, 2)) *P(void *, 2) = NULL; return E_NOTIMPL; }
W(shell32, SHCreateDataObject) { if (P(void *, 5)) *P(void *, 5) = NULL; return E_NOTIMPL; }
W(shell32, CIDLData_CreateFromIDArray) { if (P(void *, 3)) *P(void *, 3) = NULL; return E_NOTIMPL; }
W(shell32, SHHelpShortcuts_RunDLLW) { return 0; }
W(shell32, SHHelpShortcuts_RunDLLA) { return 0; }
W(shell32, SHHelpShortcuts_RunDLL) { return 0; }
W(shell32, Control_FillCache_RunDLLW) { return 0; }
W(shell32, Control_FillCache_RunDLLA) { return 0; }
W(shell32, Control_FillCache_RunDLL) { return 0; }
FWD(shell32, ILLoadFromStreamEx, "shell32", ILLoadFromStream, 2)
