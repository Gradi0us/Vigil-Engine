// Phần thêm của user32, gdi32, shell32, shlwapi, ole32, oleaut32, propsys: những hàm mà trình cài, công cụ và SDL hay gọi.
#define _GNU_SOURCE
#define GUI_INTERNAL
#include "nt_ext.h"
#include "vg_cpu_profile.h"
#include "gpu_profile.h"
#include "screen.h"
#include <strings.h>
#include <unistd.h>
#include "nt_winver.h"

#pragma GCC diagnostic ignored "-Wmisleading-indentation" // nhiều câu ngắn cùng một dòng
#define F(n) static u64 f_##n(__attribute__((unused)) Cpu *c)

// ======== shell32: thả tệp vào cửa sổ ========
// HDROP là khối nhớ chung bắt đầu bằng DROPFILES {chỗ danh sách, điểm thả, ngoài vùng khách, chữ rộng}, sau đó là các đường dẫn nối nhau, hai số 0 ở cuối
typedef struct { u32 at; i32 x, y; u32 outside, wide; } DropFiles; extern void *hglobal_ptr(u64 h); // nt_core.c
F(DragAcceptFiles) { // WS_EX_ACCEPTFILES
    const u64 h = arg(c, 0), get = api_address("user32", "GetWindowLongPtrW"), set = api_address("user32", "SetWindowLongPtrW"); if (!get || !set) return 0;
    const u64 a[2] = { h, (u64)(i64)-20 }; const u64 old = guest_call(c, get, 2, a), b[3] = { h, (u64)(i64)-20, U32(1) ? old | 0x10 : old & ~0x10ull }; guest_call(c, set, 3, b); return 0;
}
static bool drop_ok(const DropFiles *d, u64 *n) { if (!d) return false; *n = proc_size(d); return *n != ~0ull && *n >= sizeof *d && d->at >= sizeof *d && d->at < *n; }
static u64 drop_query(Cpu *c, bool wide) { // (hdrop, thứ tự, ra, cỡ): ~0 đếm số tệp; ra NULL thì trả về độ dài
    const DropFiles *d = hglobal_ptr(arg(c, 0)); u64 n; if (!drop_ok(d, &n)) return 0;
    const u8 *p = (const u8 *)d + d->at, *end = (const u8 *)d + n; u32 want = U32(1), i = 0;
    for (;; i++) {
        const u8 *s = p; if (d->wide) { while (p + 2 <= end && (p[0] | p[1])) p += 2; } else while (p < end && *p) p++;
        const size_t len = (size_t)(p - s); if (!len || p >= end) return want == ~0u ? i : 0;
        if (i == want) {
            u16 *t = malloc(len * 2 + 2); if (!t) return 0;
            if (d->wide) { memcpy(t, s, len); t[len / 2] = 0; } else { char *a = strndup((const char *)s, len); a2w(a ? a : "", -1, t, len + 1); free(a); }
            const u32 cap = U32(3); u64 r; void *o = P(void, 2);
            if (wide) { r = wlen(t); if (o && cap) { const size_t k = r < cap - 1 ? r : cap - 1; memcpy(o, t, k * 2); ((u16 *)o)[k] = 0; r = k; } }
            else { r = w2a(t, -1, NULL, 0); if (o && cap) { w2a(t, -1, o, cap); r = strlen(o); } }
            free(t); return r;
        }
        p += d->wide ? 2 : 1;
    }
}
F(DragQueryFileA) { return drop_query(c, false); }
F(DragQueryFileW) { return drop_query(c, true); }
F(DragQueryPoint) { const DropFiles *d = hglobal_ptr(arg(c, 0)); u64 n; if (!drop_ok(d, &n)) return 0; if (P(Pt, 1)) *P(Pt, 1) = (Pt){ d->x, d->y }; return !d->outside; }
F(DragFinish) { if (arg(c, 0)) { const u64 h = arg(c, 0); guest_call(c, api_address("kernel32", "GlobalFree"), 1, &h); } return 0; }


static u32 invoke(void *o, int slot, int n, const u64 *a) { return com_call(o, slot, n, a); }
static u64 win(const char *dll, const char *fn, int n, const u64 *a) { const u64 f = api_address(dll, fn); return f ? guest_call(&self->cpu, f, n, a) : 0; }
#define WINCALL(dll, fn, ...) win(dll, fn, (int)(sizeof((u64[]){ __VA_ARGS__ }) / 8), (u64[]){ __VA_ARGS__ })
static u16 *task_w(const char *s) { const size_t n = a2w(s, -1, NULL, 0); u16 *o = proc_alloc((n + 1) * 2, false); if (o) a2w(s, -1, o, n + 1); return o; }
enum { HR_NOTIMPL = (int)0x80004001, HR_NOITF = (int)0x80004002, HR_POINTER = (int)0x80004003, HR_FAIL = (int)0x80004005, HR_ARG = (int)0x80070057, HR_MEM = (int)0x8007000e };
#define HR(x) ((u32)(x))
static const Guid IID_Unk = { 0, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };

// ======== shell32: danh sách định danh ========
static u32 id_len(const u8 *p) { u32 n = 0; u16 k; if (!p) return 0; while (memcpy(&k, p + n, 2), k) n += k; return n; } // không kể mục rỗng ở cuối
static u64 id_join(const u8 *a, const u8 *b) { const u32 n = id_len(a), m = id_len(b); u8 *o = proc_alloc(n + m + 2, true); if (!o) return 0; if (n) memcpy(o, a, n); if (m) memcpy(o + n, b, m); return (u64)o; }
F(ILCombine) { return id_join(P(u8, 0), P(u8, 1)); }
F(ILAppendID) { u8 one[2050]; u16 k; const u8 *it = P(u8, 1); if (!it) return arg(c, 0); memcpy(&k, it, 2); if (k > 2048) return 0; memcpy(one, it, k); one[k] = one[k + 1] = 0; const u64 o = U32(2) ? id_join(P(u8, 0), one) : id_join(one, P(u8, 0)); if (o && arg(c, 0)) proc_free(P(void, 0)); return o; }
F(ILRemoveLastID) { u8 *p = P(u8, 0), *last = p; u16 k; if (!p) return 0; memcpy(&k, p, 2); if (!k) return 0; while (memcpy(&k, p, 2), k) { last = p; p += k; } last[0] = last[1] = 0; return 1; }
F(ILCloneFirst) { const u8 *p = P(u8, 0); u16 k; if (!p) return 0; memcpy(&k, p, 2); u8 *o = proc_alloc(k + 2u, true); if (o) memcpy(o, p, k); return (u64)o; }
F(ILFindChild) { const u8 *a = P(u8, 0), *b = P(u8, 1); if (!a || !b) return 0; const u32 n = id_len(a); return n <= id_len(b) && !memcmp(a, b, n) ? (u64)(b + n) : 0; }
F(ILIsParent) { const u8 *a = P(u8, 0), *b = P(u8, 1); if (!a || !b) return 0; const u32 n = id_len(a); if (n >= id_len(b) || memcmp(a, b, n)) return 0; u16 k; memcpy(&k, b + n, 2); return !U32(2) || n + k == id_len(b); }
F(IsNetDrive) { return 0; }
F(RealDriveType) { const u16 r[4] = { (u16)('A' + (U32(0) & 31)), ':', '\\', 0 }; return WINCALL("kernel32", "GetDriveTypeW", (u64)r); }
F(PathCleanupSpec) { const u16 *dir = P(u16, 0); u16 *s = P(u16, 1); u32 r = 0; (void)dir; if (!s) return 0x80000000u; u32 o = 0; for (u32 i = 0; s[i]; i++) { if (s[i] < 32 || (s[i] < 128 && strchr("\\/:*?\"<>|", s[i]))) { if (strchr("*?\"<>|", s[i] < 32 ? '*' : s[i])) { r |= 2; continue; } s[o++] = '-'; r |= 1; } else s[o++] = s[i]; } s[o] = 0; return r; }
F(PathIsExe) { char t[600]; w2a(P(u16, 0), -1, t, sizeof t); const char *e = strrchr(t, '.'); return e && (!strcasecmp(e, ".exe") || !strcasecmp(e, ".com") || !strcasecmp(e, ".bat") || !strcasecmp(e, ".cmd") || !strcasecmp(e, ".pif") || !strcasecmp(e, ".scr")); }
F(DuplicateIcon) { return WINCALL("user32", "CopyIcon", arg(c, 1)); }
F(ExtractAssociatedIconW) { const u64 h = WINCALL("shell32", "ExtractIconW", arg(c, 0), arg(c, 1), P(u16, 2) ? *P(u16, 2) : 0); return h > 1 ? h : WINCALL("user32", "LoadIconW", 0, 32512); }
F(ExtractAssociatedIconA) { const u64 h = WINCALL("shell32", "ExtractIconA", arg(c, 0), arg(c, 1), P(u16, 2) ? *P(u16, 2) : 0); return h > 1 ? h : WINCALL("user32", "LoadIconW", 0, 32512); }
static u64 def_icon(Cpu *c, bool w) { if (P(u64, 3)) *P(u64, 3) = 0; if (P(u64, 4)) *P(u64, 4) = 0; const u64 n = WINCALL("shell32", w ? "ExtractIconExW" : "ExtractIconExA", arg(c, 0), arg(c, 1), arg(c, 3), arg(c, 4), 1); return n && n != 0xffffffff ? 0 : 1; }
F(SHDefExtractIconW) { return def_icon(c, true); }
F(SHDefExtractIconA) { return def_icon(c, false); }
F(SHGetImageList) { if (P(u64, 2)) *P(u64, 2) = 0; return HR(HR_NOITF); }
F(SHChangeNotifyRegister) { static _Atomic u32 n; return atomic_fetch_add(&n, 1) + 1; } // không bao giờ có tin báo, nhưng đăng ký được
F(SHChangeNotifyDeregister) { return 1; }
F(Shell_NotifyIconGetRect) {
    if (!arg(c,0) || !arg(c,1)) return HR(0x80070057);
    return ban_icon_rect(P(void,0), P(void,1)) ? 0 : HR(HR_FAIL);
}
F(ShellAboutW) { return WINCALL("user32", "MessageBoxW", arg(c, 0), arg(c, 2), arg(c, 1), 0x40), 1; }
F(ShellAboutA) { return WINCALL("user32", "MessageBoxA", arg(c, 0), arg(c, 2), arg(c, 1), 0x40), 1; }
F(SHFreeNameMappings) { return 0; }
F(SHValidateUNC) { const u16 *p = P(u16, 1); return p && p[0] == '\\' && p[1] == '\\'; }
F(SHCoCreateInstance) { const Guid *id = P(Guid, 1); Guid g; if (!id) { if ((u32)WINCALL("ole32", "CLSIDFromString", arg(c, 0), (u64)&g)) return HR(HR_ARG); id = &g; } return (u32)WINCALL("ole32", "CoCreateInstance", (u64)id, arg(c, 2), 1, arg(c, 3), arg(c, 4)); }

// ======== IShellItem, IShellItemArray, hộp chọn tệp IFileDialog ========
static const Guid IID_ShellItem = { 0x43826d1e, 0xe718, 0x42ee, { 0xbc, 0x55, 0xa1, 0xe2, 0x61, 0xc3, 0x7b, 0xfe } }, IID_ShellItemArray = { 0xb63ea76d, 0x1f85, 0x456f, { 0xa1, 0x9c, 0x48, 0x15, 0x9e, 0xfa, 0x85, 0x8b } };
typedef struct { u64 vt; _Atomic u32 ref; char *path; } Item;
static u32 item_new(const char *path, Item **o);
#define COMMON(T, pre, ok_, drop) \
    F(pre##_qi) { u64 *o = P(u64, 2); const Guid *g = P(Guid, 1); if (!o) return HR(HR_POINTER); if (guid_eq(g, &IID_Unk) || (ok_)) { atomic_fetch_add(&P(T, 0)->ref, 1); *o = arg(c, 0); return 0; } *o = 0; return HR(HR_NOITF); } \
    F(pre##_add) { return atomic_fetch_add(&P(T, 0)->ref, 1) + 1; } \
    F(pre##_rel) { T *t = P(T, 0); const u32 n = atomic_fetch_sub(&t->ref, 1) - 1; if (!n) { drop; free(t); } return n; }
COMMON(Item, it, guid_eq(g, &IID_ShellItem), free(t->path))
u32 shell_item_bind(const char *path, const Guid *bhid, const Guid *iid, void **o) __attribute__((weak)); // nt_them_cuaso2_vo.c
F(it_bind) { if (P(u64, 4)) *P(u64, 4) = 0; return shell_item_bind ? shell_item_bind(P(Item, 0)->path, P(Guid, 2), P(Guid, 3), P(void *, 4)) : HR(HR_NOITF); }
F(it_parent) { const Item *t = P(Item, 0); char d[4096]; snprintf(d, sizeof d, "%s", t->path); char *s = strrchr(d, '\\'); if (!arg(c, 1)) return HR(HR_POINTER); *P(u64, 1) = 0; if (!s || !s[1]) return HR(HR_NOTIMPL); s[s == d + 2 ? 1 : 0] = 0; return item_new(d, P(Item *, 1)); }
F(it_name) { const Item *t = P(Item, 0); if (!arg(c, 2)) return HR(HR_POINTER); const u32 k = U32(1); const char *s = strrchr(t->path, '\\'); char u[4200]; const char *r = t->path; if (k == 0 || k == 0x80018001 || k == 0x80031001) r = s && s[1] ? s + 1 : t->path; else if (k == 0x80068000) { snprintf(u, sizeof u, "file:///%.4000s", t->path); for (char *q = u; *q; q++) if (*q == '\\') *q = '/'; r = u; } return (*P(u64, 2) = (u64)task_w(r)) ? 0 : HR(HR_MEM); }
F(it_attr) { char h[4096]; if (!arg(c, 2)) return HR(HR_POINTER); u16 *w = task_w(P(Item, 0)->path); const u32 a = (u32)WINCALL("kernel32", "GetFileAttributesW", (u64)w); proc_free(w); (void)h; u32 v = a == ~0u ? 0 : a & 0x10 ? 0x70000177 : 0x40400177; v &= U32(1); *P(u32, 2) = v; return v == U32(1) ? 0 : 1; }
F(it_cmp) { if (!arg(c, 1) || !arg(c, 3)) return HR(HR_POINTER); u64 w = 0; const u64 a[2] = { 0x80058000, (u64)&w }; if (invoke(P(void, 1), 5, 2, a) || !w) return HR(HR_FAIL); char t[4096]; w2a((u16 *)w, -1, t, sizeof t); proc_free((void *)w); const int k = strcasecmp(P(Item, 0)->path, t); *P(i32, 3) = k; return k ? 1 : 0; }
static u32 item_new(const char *path, Item **o) { static const ApiFn fn[] = { f_it_qi, f_it_add, f_it_rel, f_it_bind, f_it_parent, f_it_name, f_it_attr, f_it_cmp }; Item *t = calloc(1, sizeof *t); if (!t) return HR(HR_MEM); t->vt = com_vtable("IShellItem", fn, 8); atomic_init(&t->ref, 1); t->path = strdup(path); *o = t; return 0; }
typedef struct { u64 vt; _Atomic u32 ref; int n; Item **it; } Items;
COMMON(Items, ia, guid_eq(g, &IID_ShellItemArray), for (int i = 0; i < t->n; i++) invoke(t->it[i], 2, 0, NULL); free(t->it))
F(ia_count) { if (!arg(c, 1)) return HR(HR_POINTER); *P(u32, 1) = (u32)P(Items, 0)->n; return 0; }
F(ia_at) { const Items *t = P(Items, 0); if (!arg(c, 2)) return HR(HR_POINTER); *P(u64, 2) = 0; if (U32(1) >= (u32)t->n) return HR(HR_ARG); atomic_fetch_add(&t->it[U32(1)]->ref, 1); *P(Item *, 2) = t->it[U32(1)]; return 0; }
static u32 items_new(char **path, int n, Items **o) { static const ApiFn fn[] = { f_ia_qi, f_ia_add, f_ia_rel, NULL, NULL, NULL, NULL, f_ia_count, f_ia_at, NULL }; Items *t = calloc(1, sizeof *t); if (!t || !(t->it = calloc((size_t)n + 1, 8))) { free(t); return HR(HR_MEM); } t->vt = com_vtable("IShellItemArray", fn, 10); atomic_init(&t->ref, 1); for (int i = 0; i < n; i++) if (!item_new(path[i], &t->it[t->n])) t->n++; *o = t; return 0; }
// cho nt_them_cuaso2_vo.c
u32 shell_item_new(const char *path, void **o); u32 shell_items_new(char **path, int n, void **o); const char *shell_item_path(void *item);
u32 shell_item_new(const char *path, void **o) { Item *t = NULL; const u32 r = item_new(path, &t); *o = t; return r; }
u32 shell_items_new(char **path, int n, void **o) { Items *t = NULL; const u32 r = items_new(path, n, &t); *o = t; return r; }
const char *shell_item_path(void *item) { return ((Item *)item)->path; }
typedef struct DialogSink { struct DialogSink *next; void *client; u32 cookie; } DialogSink;
typedef struct {
    u64 vt; _Atomic u32 ref;
    bool save; u32 opt,type;
    u16 *title,*name,*ext,*dir,*filter; char **got; int n;
    DialogSink *events;
    u32 sequence;
} Dialog;
static void fd_dispose_events(Dialog *d) {
    while (d->events) {
        DialogSink *ev=d->events;
        d->events=ev->next;
        invoke(ev->client,2,0,NULL);
        free(ev);
    }
}
// A shell dialog lives on its owning STA. Sinks may unadvise themselves,
// unadvise a neighbour or subscribe again inside OnFileOk. Never keep a
// list cursor across a guest call or notify new subscriptions retroactively.
static u32 fd_notify(Dialog *d,int slot) {
    u32 until=d->sequence,after=0;
    while (after<until) {
        DialogSink *ev=d->events;
        while (ev && ev->cookie<=after) ev=ev->next;
        if (!ev || ev->cookie>until) break;
        void *client=ev->client;
        after=ev->cookie;
        invoke(client,1,0,NULL);
        u32 hr=invoke(client,slot,1,(u64[]){(u64)d});
        invoke(client,2,0,NULL);
        if (getenv("VIGIL_HISTORY") && slot==3)
            fprintf(stderr,"[R315DLG] event=FileOk items=%d hr=%08x\n",d->n,hr);
        if (slot==3 && (hr==1 || (hr&0x80000000u))) return hr;
    }
    return 0;
}
static void dlg_wipe(Dialog *t) { for (int i = 0; i < t->n; i++) free(t->got[i]); free(t->got); t->got = NULL; t->n = 0; }
static const Guid IID_ModalWindow = { 0xb4db1657, 0x70d7, 0x485e, { 0x8e, 0x3e, 0x6f, 0xcb, 0x5a, 0x5c, 0x18, 0x02 } }, IID_FileDialog = { 0x42f85136, 0xdb7e, 0x439c, { 0x85, 0xf1, 0xe4, 0x07, 0x5d, 0x13, 0x5f, 0xc8 } }, IID_OpenDialog = { 0xd57c7288, 0xd4ad, 0x4768, { 0xbe, 0x02, 0x9d, 0x96, 0x95, 0x32, 0xd9, 0x60 } }, IID_SaveDialog = { 0x84bccd23, 0x5fde, 0x4cdb, { 0xae, 0xa4, 0xaf, 0x64, 0xb8, 0x3d, 0x78, 0xab } };
COMMON(Dialog, fd, guid_eq(g, &IID_ModalWindow) || guid_eq(g, &IID_FileDialog) || guid_eq(g, P(Dialog, 0)->save ? &IID_SaveDialog : &IID_OpenDialog), fd_dispose_events(t); dlg_wipe(t); free(t->title); free(t->name); free(t->ext); free(t->dir); free(t->filter))
static void keep(u16 **d, const u16 *s) { free(*d); *d = s ? wdup(s) : NULL; }
F(fd_show) { // qua GetOpenFileNameW, GetSaveFileNameW
retry_pick: ;
    Dialog *t = P(Dialog, 0); dlg_wipe(t); struct { u32 size, pad; u64 owner, inst, filter, custom; u32 ncustom, index; u64 file; u32 nfile, pad2; u64 title; u32 ntitle, pad3; u64 dir, cap; u32 flags; u16 off, ext_at; u64 ext, data, hook, tmpl, r; u32 r2, more; } o = { .size = 152 }; const u32 cap = 32768; u16 *b = calloc(cap, 2); if (!b) return HR(HR_MEM);
    if (t->name) memcpy(b, t->name, MIN(wlen(t->name), (size_t)cap - 1) * 2);
    o.owner = arg(c, 1); o.filter = (u64)t->filter; o.index = t->type ? t->type : 1; o.file = (u64)b; o.nfile = cap; o.dir = (u64)t->dir; o.cap = (u64)t->title; o.ext = (u64)t->ext; o.flags = 0x80000 | (t->opt & 2 ? 2 : 0) | (t->opt & 0x200 ? 0x200 : 0) | (t->opt & 0x1000 ? 0x1000 : 0) | (t->opt & 0x800 ? 0x800 : 0) | 8;
    bool folders = !t->save && (t->opt & 0x20u); // FOS_PICKFOLDERS
    const u64 r = folders ? gui_pick_folder(&o) :
        WINCALL("comdlg32", t->save ? "GetSaveFileNameW" : "GetOpenFileNameW", (u64)&o);
    if (!r) { free(b); return 0x800704c7u; }
    t->type = o.index; char dir[4096]; w2a(b, -1, dir, sizeof dir); const u16 *p = b + wlen(b) + 1; t->got = calloc(1024, 8); if (!t->got) { free(b); return HR(HR_MEM); }
    if (!(o.flags & 0x200) || !*p) t->got[t->n++] = strdup(dir); else for (; *p && t->n < 1024; p += wlen(p) + 1) { char f[2048], full[6200]; w2a(p, -1, f, sizeof f); snprintf(full, sizeof full, "%s\\%s", dir, f); t->got[t->n++] = strdup(full); }
    free(b);
    if (!t->n || !t->got[0]) { dlg_wipe(t); return HR(HR_MEM); }
    if (folders) {
        u16 *selected=task_w(t->got[0]);
        if (selected) { keep(&t->dir,selected); proc_free(selected); }
    }
    if (getenv("VIGIL_HISTORY"))
        fprintf(stderr,"[R315DLG] chosen=%s items=%d sink=%d\n",folders?"folder":"file",t->n,t->events!=NULL);
    if (folders) fd_notify(t,5); // OnFolderChange
    fd_notify(t,6);             // OnSelectionChange
    u32 status=fd_notify(t,3);  // OnFileOk, GetResults is valid inside this callback
    if (status==1) goto retry_pick;
    if (status&0x80000000u) { dlg_wipe(t); return status; }
    return 0;
}
F(fd_types) { Dialog *t = P(Dialog, 0); const struct { const u16 *name, *spec; } *k = P(void, 2); size_t n = 1; if (U32(1) && !k) return HR(HR_ARG); for (u32 i = 0; i < U32(1); i++) n += wlen(k[i].name) + wlen(k[i].spec) + 2; u16 *b = calloc(n + 1, 2), *q = b; if (!b) return HR(HR_MEM); for (u32 i = 0; i < U32(1); i++) { memcpy(q, k[i].name, wlen(k[i].name) * 2); q += wlen(k[i].name) + 1; memcpy(q, k[i].spec, wlen(k[i].spec) * 2); q += wlen(k[i].spec) + 1; } free(t->filter); t->filter = b; return 0; }
F(fd_settype) { P(Dialog, 0)->type = U32(1); return 0; }
F(fd_gettype) { if (!arg(c, 1)) return HR(HR_POINTER); *P(u32, 1) = P(Dialog, 0)->type; return 0; }
F(fd_ok) { return 0; }
F(fd_advise) {
    Dialog *d=P(Dialog,0);
    void *client=P(void,1);
    u32 *cookie=P(u32,2);
    if (!cookie) return HR(HR_POINTER);
    *cookie=0;
    if (!client) return HR(HR_ARG);
    if (d->sequence==UINT32_MAX) return HR(HR_MEM);
    DialogSink *ev=calloc(1,sizeof *ev);
    if (!ev) return HR(HR_MEM);
    invoke(client,1,0,NULL);
    ev->client=client;
    ev->cookie=++d->sequence;
    DialogSink **link=&d->events;
    while (*link) link=&(*link)->next;
    *link=ev;
    *cookie=ev->cookie;
    return 0;
}
F(fd_unadvise) {
    Dialog *d=P(Dialog,0);
    for (DialogSink **link=&d->events;*link;link=&(*link)->next) {
        DialogSink *ev=*link;
        if (ev->cookie!=U32(1)) continue;
        *link=ev->next;
        invoke(ev->client,2,0,NULL);
        free(ev);
        return 0;
    }
    return HR(HR_ARG);
}
F(fd_setopt) { P(Dialog, 0)->opt = U32(1); return 0; }
F(fd_getopt) { if (!arg(c, 1)) return HR(HR_POINTER); *P(u32, 1) = P(Dialog, 0)->opt; return 0; }
F(fd_folder) { u64 w = 0; const u64 a[2] = { 0x80058000, (u64)&w }; if (arg(c, 1) && !invoke(P(void, 1), 5, 2, a) && w) { keep(&P(Dialog, 0)->dir, (u16 *)w); proc_free((void *)w); } return 0; }
F(fd_getfolder) { Dialog *t = P(Dialog, 0); char d[4096] = "C:\\"; if (!arg(c, 1)) return HR(HR_POINTER); if (t->dir) w2a(t->dir, -1, d, sizeof d); return item_new(d, P(Item *, 1)); }
F(fd_setname) { keep(&P(Dialog, 0)->name, P(u16, 1)); return 0; }
F(fd_getname) { const Dialog *t = P(Dialog, 0); if (!arg(c, 1)) return HR(HR_POINTER); const char *s = t->n ? strrchr(t->got[0], '\\') : NULL; char b[2048] = ""; if (t->name) w2a(t->name, -1, b, sizeof b); return (*P(u64, 1) = (u64)task_w(s ? s + 1 : b)) ? 0 : HR(HR_MEM); }
F(fd_title) { keep(&P(Dialog, 0)->title, P(u16, 1)); return 0; }
F(fd_ext) { keep(&P(Dialog, 0)->ext, P(u16, 1)); return 0; }
F(fd_result) { const Dialog *t = P(Dialog, 0); if (!arg(c, 1)) return HR(HR_POINTER); *P(u64, 1) = 0; return t->n ? item_new(t->got[0], P(Item *, 1)) : 0x8000ffffu; }
F(fd_results) { const Dialog *t = P(Dialog, 0); if (!arg(c, 1)) return HR(HR_POINTER); *P(u64, 1) = 0; if (t->save) return HR(HR_NOTIMPL); return t->n ? items_new(t->got, t->n, P(Items *, 1)) : 0x8000ffffu; }
static u32 dialog_make(bool save, const Guid *iid, void **out) {
    static const ApiFn fn[] = { f_fd_qi, f_fd_add, f_fd_rel, f_fd_show, f_fd_types, f_fd_settype, f_fd_gettype, f_fd_advise, f_fd_unadvise, f_fd_setopt, f_fd_getopt, f_fd_folder, f_fd_folder, f_fd_getfolder, f_fd_result, f_fd_setname, f_fd_getname, f_fd_title, f_fd_ok, f_fd_ok, f_fd_result, f_fd_ok, f_fd_ext, f_fd_ok, f_fd_ok, f_fd_ok, f_fd_ok, f_fd_results, f_fd_results, f_fd_ok, NULL, NULL };
    Dialog *t = calloc(1, sizeof *t); if (!t) return HR(HR_MEM); t->vt = com_vtable(save ? "IFileSaveDialog" : "IFileOpenDialog", fn, 32); atomic_init(&t->ref, 1); t->save = save; t->opt = save ? 0x80a : 0x1808; const u64 a[2] = { (u64)iid, (u64)out }; const u32 r = invoke(t, 0, 2, a); invoke(t, 2, 0, NULL); return r;
}
static u32 open_make(const Guid *iid, void **out) { return dialog_make(false, iid, out); }
static u32 save_make(const Guid *iid, void **out) { return dialog_make(true, iid, out); }

// ======== ITaskbarList4: nhận mọi lệnh, engine không có thanh tác vụ ========
typedef struct { u64 vt; _Atomic u32 ref; } Bar;
static bool bar_iid(const Guid *g) { return (g->a == 0x56fdf342 && g->b == 0xfd6d) || (g->a == 0x602d4995 && g->b == 0xb13a) || (g->a == 0xea1afb91 && g->b == 0x9e28) || (g->a == 0xc43dc798 && g->b == 0x95d1); }
COMMON(Bar, tb, bar_iid(g), (void)0)
static u32 bar_make(const Guid *iid, void **out) { static const ApiFn fn[] = { f_tb_qi, f_tb_add, f_tb_rel, f_fd_ok, f_fd_ok, f_fd_ok, f_fd_ok, f_fd_ok, f_fd_ok, f_fd_ok, f_fd_ok, f_fd_ok, f_fd_ok, f_fd_ok, f_fd_ok, f_fd_ok, f_fd_ok, f_fd_ok, f_fd_ok, f_fd_ok, f_fd_ok, f_fd_ok }; Bar *t = calloc(1, sizeof *t); if (!t) return HR(HR_MEM); t->vt = com_vtable("ITaskbarList4", fn, 22); atomic_init(&t->ref, 1); const u64 a[2] = { (u64)iid, (u64)out }; const u32 r = invoke(t, 0, 2, a); invoke(t, 2, 0, NULL); return r; }

// ======== WMI tối thiểu: vài lớp mà chương trình hay hỏi cấu hình máy ========
typedef struct { u64 vt; _Atomic u32 ref; int cls, at; char *where; } Wmi; // cls từ 100: lớp về thiết bị trong nt_them_thietbi.c, at là số dòng. cls: 0 card hình, 1 CPU, 2 hệ điều hành, 3 máy, 4 bo mạch, 5 BIOS, -1 không có dòng nào
static const char *const wmi_name[] = { "Win32_VideoController", "Win32_Processor", "Win32_OperatingSystem", "Win32_ComputerSystem", "Win32_BaseBoard", "Win32_BIOS" };
COMMON(Wmi, wm, g->a == 0xdc12a687 || g->a == 0x9556dc99 || g->a == 0x027947e1 || g->a == 0xdc12a681, free(t->where))
int nhan2_wmi_class(const char *q); bool nhan2_wmi_row(int k, int row); int nhan2_wmi_get(int k, int row, const char *n, char *t, size_t cap, u32 *num); // nt_them_thietbi.c
static u64 bstr_a(const char *s) { u16 t[256]; a2w(s, -1, t, 256); return WINCALL("oleaut32", "SysAllocString", (u64)t); }
F(wo_get) { // Get(tên, cờ, VARIANT*, kiểu*, nguồn*)
    const Wmi *t = P(Wmi, 0); char n[64]; if (!arg(c, 1)) return 0x80041008u; w2a(P(u16, 1), -1, n, sizeof n); u16 *v = P(u16, 3); u64 *q = (u64 *)(void *)(v ? v + 4 : NULL); const char *s = NULL; i64 num = -1; u32 cim = 8;
    if (t->cls >= 100) {
        char text[512]; u32 nv; const int kind = nhan2_wmi_get(t->cls - 100, t->at, n, text, sizeof text, &nv); if (!kind) return 0x80041002u;
        if (v) { memset(v, 0, 24); if (kind == 8 || kind == 21) v[0] = 8, *q = bstr_a(text); else if (kind == 11) v[0] = 11, *(i16 *)(void *)q = nv ? -1 : 0; else v[0] = 3, *(u32 *)(void *)q = nv; }
        if (P(u32, 4)) *P(u32, 4) = (u32)kind; if (P(u32, 5)) *P(u32, 5) = 0; return 0;
    }
    struct { u32 len, load; u64 phys, availp, page, availpage, virt, availv, ext; } ms = { .len = 64 }; WINCALL("kernel32", "GlobalMemoryStatusEx", (u64)&ms); u8 si[48] = { 0 }; WINCALL("kernel32", "GetSystemInfo", (u64)si); const u32 cpus = *(u32 *)(void *)(si + 32); char tmp[64];
#define IS(x) (!strcasecmp(n, x))
    if (IS("__CLASS")) s = t->cls >= 0 ? wmi_name[t->cls] : ""; else if (IS("Status")) s = "OK";
    else switch (t->cls) {
    case 0: { const VigilGpuProfile *gpu = vigil_gpu_profile(); if (IS("Name") || IS("Caption") || IS("Description") || IS("VideoProcessor")) s = gpu->name; else if (IS("DriverVersion")) s = VIGIL_DISPLAY_VERSION; else if (IS("AdapterCompatibility")) s = gpu->provider; else if (IS("DeviceID")) s = "VideoController1"; else if (IS("PNPDeviceID")) s = gpu->instance; else if (IS("AdapterRAM")) num = gpu->vram > 0xfff00000u ? 0xfff00000ll : (i64)(gpu->vram); else if (IS("CurrentHorizontalResolution")) num = (i64)WINCALL("user32", "GetSystemMetrics", 0); else if (IS("CurrentVerticalResolution")) num = (i64)WINCALL("user32", "GetSystemMetrics", 1); else if (IS("CurrentRefreshRate")) num = 60; else if (IS("CurrentBitsPerPixel")) num = 32; else if (IS("Availability")) num = 3; break; }
    case 1: if (IS("Name") || IS("Caption") || IS("Description")) s = VG_CPU_BRAND; else if (IS("Manufacturer")) s = VG_CPU_VENDOR; else if (IS("ProcessorId")) { snprintf(tmp, sizeof tmp, "%08X%08X", vg_cpu_features(), vg_cpu_signature()); s = tmp; } else if (IS("DeviceID")) s = "CPU0"; else if (IS("NumberOfCores") || IS("NumberOfLogicalProcessors") || IS("NumberOfEnabledCore")) num = cpus; else if (IS("MaxClockSpeed") || IS("CurrentClockSpeed")) num = VG_CPU_MHZ; else if (IS("Architecture")) num = 9; else if (IS("AddressWidth") || IS("DataWidth")) num = 64; break;
    case 2: if (IS("Name") || IS("Caption")) s = "Microsoft Windows 11 Pro"; else if (IS("Version")) s = "10.0." WIN_STR(WIN_BUILD); else if (IS("BuildNumber")) s = WIN_STR(WIN_BUILD); else if (IS("OSArchitecture")) s = "64-bit"; else if (IS("TotalVisibleMemorySize")) snprintf(tmp, sizeof tmp, "%llu", (unsigned long long)(ms.phys >> 10)), s = tmp; else if (IS("FreePhysicalMemory")) snprintf(tmp, sizeof tmp, "%llu", (unsigned long long)(ms.availp >> 10)), s = tmp; else if (IS("TotalVirtualMemorySize")) snprintf(tmp, sizeof tmp, "%llu", (unsigned long long)(ms.page >> 10)), s = tmp; else if (IS("FreeVirtualMemory")) snprintf(tmp, sizeof tmp, "%llu", (unsigned long long)(ms.availpage >> 10)), s = tmp; else if (IS("SizeStoredInPagingFiles")) snprintf(tmp, sizeof tmp, "%llu", (unsigned long long)((ms.page - ms.phys) >> 10)), s = tmp; else if (IS("OSLanguage")) num = 1033; else if (IS("ProductType")) num = 1; else if (IS("ServicePackMajorVersion")) num = 0; break;
    case 3: if (IS("Manufacturer")) s = "Vigil"; else if (IS("Model")) s = "Virtual"; else if (IS("TotalPhysicalMemory")) snprintf(tmp, sizeof tmp, "%llu", (unsigned long long)ms.phys), s = tmp; else if (IS("NumberOfLogicalProcessors")) num = cpus; else if (IS("NumberOfProcessors")) num = 1; else if (IS("SystemType")) s = "x64-based PC"; break;
    default: if (IS("Manufacturer")) s = "Vigil"; else if (IS("Product") || IS("Name") || IS("Caption")) s = "Virtual"; else if (IS("SerialNumber")) s = "0"; else if (IS("Version") || IS("SMBIOSBIOSVersion")) s = "1.0"; break;
    }
#undef IS
    if (!s && num < 0) return 0x80041002u; // WBEM_E_NOT_FOUND
    if (v) { memset(v, 0, 24); if (s) v[0] = 8, *q = bstr_a(s); else v[0] = 3, *(i32 *)(void *)q = (i32)num; } if (!s) cim = 19; if (P(u32, 4)) *P(u32, 4) = cim; if (P(u32, 5)) *P(u32, 5) = 0; return 0;
}
F(wm_fail) { return 0x80041024u; } // WBEM_E_PROVIDER_NOT_CAPABLE
static Wmi *wmi_new(const char *iface, const ApiFn *fn, int n, int cls) { Wmi *t = calloc(1, sizeof *t); if (t) t->vt = com_vtable(iface, fn, n), atomic_init(&t->ref, 1), t->cls = cls; return t; }
F(we_reset) { P(Wmi, 0)->at = 0; return 0; }
// WHERE: các điều kiện nối bằng AND, mỗi cái là thuộc tính = hoặc LIKE giá trị. Không hiểu thì ghi nhật ký và coi như khớp
static bool like(const char *s, const char *p) { for (; *p; p++, s++) { if (*p == '%') { while (*p == '%') p++; if (!*p) return true; for (; *s; s++) if (like(s, p)) return true; return false; } if (!*s || (*p != '_' && ((*s | 32) != (*p | 32)))) return false; } return !*s; }
static bool wmi_match(const Wmi *t, int row) {
    const char *p = t->where ? strcasestr(t->where, " where ") : NULL; if (!p) return true; p += 7;
    for (;;) {
        char n[64], op[8], v[256], have[512]; int used = 0; u32 num; if (sscanf(p, " %63[A-Za-z0-9_] %7[=<>!A-Za-z]%n", n, op, &used) != 2) break; p += used; while (*p == ' ') p++;
        const bool lk = !strcasecmp(op, "like"); if (!lk && strcmp(op, "=") && strcmp(op, "<>") && strcmp(op, "!=")) break;
        size_t k = 0; if (*p == '\'' || *p == '"') { const char q = *p++; while (*p && *p != q && k < 255) { if (*p == '\\' && p[1]) p++; v[k++] = *p++; } if (*p) p++; } else while (*p && *p != ' ' && k < 255) v[k++] = *p++; v[k] = 0;
        const int kind = nhan2_wmi_get(t->cls - 100, row, n, have, sizeof have, &num); if (kind == 19) snprintf(have, sizeof have, "%u", num); if (kind == 11) snprintf(have, sizeof have, "%s", num ? "TRUE" : "FALSE");
        const bool same = kind && (lk ? like(have, v) : !strcasecmp(have, v)); if (same == (*op == '<' || *op == '!')) return false;
        while (*p == ' ') p++; if (!*p) return true; if (strncasecmp(p, "and ", 4)) break; p += 4;
    }
    log_api("WMI: điều kiện chưa hiểu: %s", t->where); return true;
}
F(we_next) { // Next(ms, số, đối tượng*, *đã đưa)
    static const ApiFn fn[27] = { f_wm_qi, f_wm_add, f_wm_rel, f_wm_fail, f_wo_get, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail };
    Wmi *t = P(Wmi, 0); u32 n = 0; if (!arg(c, 3)) return 0x80041008u;
    if (t->cls >= 100) for (; n < U32(2) && nhan2_wmi_row(t->cls - 100, t->at); t->at++) { if (!wmi_match(t, t->at)) continue; Wmi *o = wmi_new("IWbemClassObject", fn, 27, t->cls); if (!o) return 0x80041006u; o->at = t->at; P(Wmi *, 3)[n++] = o; }
    else if (U32(2) && t->cls >= 0 && !t->at) { Wmi *o = wmi_new("IWbemClassObject", fn, 27, t->cls); if (o) *P(Wmi *, 3) = o, n = 1, t->at = 1; } if (P(u32, 4)) *P(u32, 4) = n; return n == U32(2) ? 0 : 1; // WBEM_S_FALSE
}
static u32 wmi_enum(const u16 *q, u64 *o) { static const ApiFn fn[] = { f_wm_qi, f_wm_add, f_wm_rel, f_we_reset, f_we_next, f_wm_fail, f_wm_fail, f_wm_fail }; char t[1024]; int cls = -1; if (!q || !o) return 0x80041008u; w2a(q, -1, t, sizeof t); for (int i = 0; i < 6; i++) if (strcasestr(t, wmi_name[i])) { cls = i; break; } { const int k = nhan2_wmi_class(t); if (k >= 0) cls = 100 + k; } if (cls < 0) log_api("WMI: %s chưa có", t); Wmi *e = wmi_new("IEnumWbemClassObject", fn, 8, cls); if (!e) return 0x80041006u; e->where = strdup(t); return *o = (u64)e, 0; }
F(ws_query) { return wmi_enum(P(u16, 2), P(u64, 5)); }        // ExecQuery(ngôn ngữ, câu hỏi, cờ, ngữ cảnh, *ra)
F(ws_enum) { return wmi_enum(P(u16, 1), P(u64, 4)); }         // CreateInstanceEnum(lớp, cờ, ngữ cảnh, *ra)
extern void svc_wmi_activity(void) __attribute__((weak));
static int wmi_registered;
int vigil_wmi_linked(void);
int vigil_wmi_linked(void) { return wmi_registered; }
// Only IWbemServices owns this secondary interface. Both share one lifetime.
typedef struct { Wmi base; u64 security; _Atomic u32 policy; } LocalWmi;
static LocalWmi *sec_owner(Cpu *c) {
    return (LocalWmi *)(arg(c,0)-__builtin_offsetof(LocalWmi,security));
}
static u32 local_qi(LocalWmi *t,const Guid *g,u64 *out) {
    static const Guid client={0x13d,0,0,{192,0,0,0,0,0,0,70}};
    static const Guid service={0x9556dc99,0x828c,0x11cf,{163,126,0,170,0,50,64,199}};
    if (!out || !g) return HR(HR_POINTER);
    *out=0;
    if (guid_eq(g,&client)) *out=(u64)&t->security;
    else if (guid_eq(g,&IID_Unk)||guid_eq(g,&service)) *out=(u64)t;
    else return HR(HR_NOITF);
    atomic_fetch_add(&t->base.ref,1);
    return 0;
}
F(local_qi) { return local_qi(P(LocalWmi,0),P(Guid,1),P(u64,2)); }
F(sec_qi) { return local_qi(sec_owner(c),P(Guid,1),P(u64,2)); }
F(sec_add) { return atomic_fetch_add(&sec_owner(c)->base.ref,1)+1; }
F(sec_rel) {
    LocalWmi *t=sec_owner(c);
    u32 n=atomic_fetch_sub(&t->base.ref,1)-1;
    if (!n) free(t);
    return n;
}
F(sec_set) {
    LocalWmi *t=sec_owner(c);
    if (arg(c,1)!=(u64)t) return HR(HR_ARG);
    // Local, same-process preferences only. No delegated identity or RPC.
    if (U32(2)!=10 || U32(3) || arg(c,4) || U32(5)!=3 ||
        U32(6)!=3 || arg(c,7) || U32(8)) return HR(HR_NOTIMPL);
    atomic_store(&t->policy,1);
    return 0;
}
F(sec_query) {
    LocalWmi *t=sec_owner(c);
    if (arg(c,1)!=(u64)t) return HR(HR_ARG);
    if (!atomic_load(&t->policy)) return HR(HR_NOTIMPL);
    if (arg(c,2)) *P(u32,2)=10;
    if (arg(c,3)) *P(u32,3)=0;
    if (arg(c,4)) *P(u64,4)=0;
    if (arg(c,5)) *P(u32,5)=3;
    if (arg(c,6)) *P(u32,6)=3;
    if (arg(c,7)) *P(u64,7)=0;
    if (arg(c,8)) *P(u32,8)=0;
    return 0;
}
F(wl_connect) { // ConnectServer(chỗ, người, mật khẩu, ngôn ngữ, cờ, quyền, ngữ cảnh, *ra)
    static const ApiFn fn[26] = { f_local_qi, f_wm_add, f_wm_rel, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_ws_enum, f_wm_fail, f_ws_query, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail, f_wm_fail };
    if (!arg(c,8)) return 0x80041008u;
    *P(u64,8)=0;
    char ns[512]={0};
    if (arg(c,1)) w2a(P(u16,1),-1,ns,sizeof ns);
    for (char *p=ns; *p; ++p) if (*p=='/') *p='\\';
    // This provider has no remote transport or credential handling.
    if (!strncmp(ns,"\\\\",2) && strncmp(ns,"\\\\.\\",4) &&
        strncasecmp(ns,"\\\\localhost\\",12)) return 0x80041015u;
    if (arg(c,2) || arg(c,3) || arg(c,6)) return 0x8004100eu;
    static const ApiFn secfn[]={f_sec_qi,f_sec_add,f_sec_rel,f_sec_query,f_sec_set,f_wm_fail};
    LocalWmi *t=calloc(1,sizeof *t);
    if (!t) return 0x80041006u;
    t->base.vt=com_vtable("IWbemServices",fn,26);
    atomic_init(&t->base.ref,1);
    t->security=com_vtable("IClientSecurity",secfn,6);
    atomic_init(&t->policy,0);
    *P(u64,8)=(u64)t;
    if (svc_wmi_activity) svc_wmi_activity();
    return 0;
}
static u32 wbem_make(const Guid *iid, void **out) { static const ApiFn fn[] = { f_wm_qi, f_wm_add, f_wm_rel, f_wl_connect }; Wmi *t = wmi_new("IWbemLocator", fn, 4, 0); if (!t) return HR(HR_MEM); const u64 a[2] = { (u64)iid, (u64)out }; const u32 r = invoke(t, 0, 2, a); invoke(t, 2, 0, NULL); return r; }

__attribute__((constructor)) static void them_classes(void) {
    static const Guid open = { 0xdc1c5a9c, 0xe88a, 0x4dde, { 0xa5, 0xa1, 0x60, 0xf8, 0x2a, 0x20, 0xae, 0xf7 } }, save = { 0xc0b4e2f3, 0xba21, 0x4773, { 0x8d, 0xba, 0x33, 0x5e, 0xc9, 0x46, 0xeb, 0x8b } }, bar = { 0x56fdf344, 0xfd6d, 0x11d0, { 0x95, 0x8a, 0, 0x60, 0x97, 0xc9, 0xa0, 0x90 } }, wbem = { 0x4590f811, 0x1d3a, 0x11d0, { 0x89, 0x1f, 0, 0xaa, 0, 0x4b, 0x2e, 0x24 } };
    com_register(&open, open_make); com_register(&save, save_make); com_register(&bar, bar_make); com_register(&wbem, wbem_make); wmi_registered = 1;
}

// ======== usp10: chữ Latinh, Việt, Hán. Mỗi ký tự một hình, không ghép chữ ========
typedef struct { i32 pos; u16 script, state; } SItem;           // SCRIPT_ITEM: SCRIPT_ANALYSIS 4 byte
static u32 usp_items(const u16 *s, int n, int max, SItem *o, i32 *count) { // tách theo loại: chữ thường, chữ số, chữ Hán, ký tự điều khiển
    if (!s || n < 1 || max < 2 || !o) return HR(HR_ARG); int k = 0, was = -1;
    for (int i = 0; i < n; i++) { const u16 ch = s[i]; int t = ch >= '0' && ch <= '9' ? 2 : ch < 32 ? 3 : ch >= 0x2e80 && ch < 0xfb00 && !(ch >= 0xd800 && ch < 0xe000) ? 4 : ch == ' ' && was >= 0 ? was : 1; if (t != was) { if (k + 1 >= max) return HR(HR_MEM); o[k++] = (SItem){ i, (u16)t, 0 }; was = t; } }
    o[k] = (SItem){ n, 0, 0 }; if (count) *count = k; return 0;
}
F(ScriptItemize) { return usp_items(P(u16, 0), I32(1), I32(2), P(SItem, 5), P(i32, 6)); }
F(ScriptIsComplex) { const u16 *s = P(u16, 0); for (int i = 0; i < I32(1); i++) if ((s[i] >= 0x590 && s[i] < 0x1100) || (s[i] >= 0x1780 && s[i] < 0x1800)) return 0; return 1; } // S_FALSE: không phức tạp
F(ScriptFreeCache) { if (P(u64, 0)) *P(u64, 0) = 0; return 0; }
F(ScriptGetProperties) { static const u32 props[5][2] = { { 0 }, { 0x0409 }, { 0x10409 }, { 0x0409 }, { 0x0411 } }; static u64 list[5]; for (int i = 0; i < 5; i++) list[i] = (u64)props[i]; if (P(u64, 0)) *P(u64, 0) = (u64)list; if (P(i32, 1)) *P(i32, 1) = 5; return 0; } // {ngôn ngữ, bit 16: chữ số}
F(ScriptLayout) { const int n = I32(0); const u8 *lv = P(u8, 1); if (n < 1 || !lv) return HR(HR_ARG); int *o = malloc((size_t)n * sizeof(int)); if (!o) return HR(HR_MEM); int top = 0; for (int i = 0; i < n; i++) o[i] = i, top = MAX(top, lv[i]); for (int l = top; l > 0; l--) for (int i = 0; i < n;) { if (lv[i] < l) { i++; continue; } int e = i; while (e < n && lv[e] >= l) e++; for (int a = i, b = e - 1; a < b; a++, b--) { const int t = o[a]; o[a] = o[b]; o[b] = t; } i = e; } for (int i = 0; i < n; i++) { if (P(i32, 2)) P(i32, 2)[i] = o[i]; if (P(i32, 3)) P(i32, 3)[o[i]] = i; } free(o); return 0; }
enum { E_PENDING = (int)0x8000000a };
F(ScriptGetCMap) { if (!arg(c, 0)) return HR(E_PENDING); const u64 r = WINCALL("gdi32", "GetGlyphIndicesW", arg(c, 0), arg(c, 2), U32(3), arg(c, 5), 1); if ((u32)r == ~0u) return HR(HR_FAIL); bool all = true; for (int i = 0; i < I32(3); i++) if (P(u16, 5)[i] == 0xffff) all = false, P(u16, 5)[i] = 0; return all ? 0 : 1; }
F(ScriptShape) { // (hdc, kho, chữ, n, tối đa, *SA, hình, cụm, thuộc tính, *số)
    const int n = I32(3); u16 *g = P(u16, 6), *cl = P(u16, 7), *va = P(u16, 8); if (!arg(c, 2) || !g || n < 1) return HR(HR_ARG); if (!arg(c, 0)) return HR(E_PENDING); if (I32(4) < n) return HR(HR_MEM);
    WINCALL("gdi32", "GetGlyphIndicesW", arg(c, 0), arg(c, 2), (u64)n, (u64)g, 1); bool miss = false; for (int i = 0; i < n; i++) { if (g[i] == 0xffff) g[i] = 0, miss |= P(u16, 2)[i] >= 32; if (cl) cl[i] = (u16)i; if (va) va[i] = P(u16, 2)[i] == ' ' ? 4 | 16 : 2 | 16; } if (P(i32, 9)) *P(i32, 9) = n; return miss && P(u16, 5) && *P(u16, 5) & 0x3ff ? 0x80040200u : 0; // USP_E_SCRIPT_NOT_IN_FONT
}
F(ScriptPlace) { // (hdc, kho, hình, n, thuộc tính, *SA, bước, lệch, *ABC)
    const int n = I32(3); if (!arg(c, 2) || n < 0) return HR(HR_ARG); if (!arg(c, 0)) return HR(E_PENDING); i32 *w = calloc((size_t)n + 1, 4); if (!w) return HR(HR_MEM); WINCALL("gdi32", "GetCharWidthI", arg(c, 0), 0, (u64)n, arg(c, 2), (u64)w); i32 all = 0; for (int i = 0; i < n; i++) { if (P(i32, 6)) P(i32, 6)[i] = w[i]; if (P(i32, 7)) P(i32, 7)[i * 2] = P(i32, 7)[i * 2 + 1] = 0; all += w[i]; } if (P(i32, 8)) P(i32, 8)[0] = P(i32, 8)[2] = 0, P(i32, 8)[1] = all; free(w); return 0;
}
F(ScriptTextOut) { return WINCALL("gdi32", "ExtTextOutW", arg(c, 0), (u64)(i64)I32(2), (u64)(i64)I32(3), (U32(4) & 6) | 0x10, arg(c, 5), arg(c, 9), U32(10), arg(c, 12) ? arg(c, 12) : arg(c, 11)) ? 0 : HR(HR_FAIL); }
F(ScriptCacheGetHeight) { u32 tm[15] = { 0 }; if (!arg(c, 0)) return HR(E_PENDING); WINCALL("gdi32", "GetTextMetricsW", arg(c, 0), (u64)tm); if (P(u32, 2)) *P(u32, 2) = tm[0]; return 0; }
F(ScriptGetFontProperties) { u16 *f = P(u16, 2); if (!arg(c, 0)) return HR(E_PENDING); if (!f || *(u32 *)(void *)f != 16) return HR(HR_ARG); const u16 sp = ' '; u16 g = 0; WINCALL("gdi32", "GetGlyphIndicesW", arg(c, 0), (u64)&sp, 1, (u64)&g, 1); f[2] = g; f[3] = 0; f[4] = 0xffff; f[5] = 0xffff; *(i32 *)(void *)(f + 6) = 0; return 0; }
F(ScriptGetGlyphABCWidth) { const u16 g = (u16)U32(2); if (!arg(c, 0)) return HR(E_PENDING); return WINCALL("gdi32", "GetCharABCWidthsI", arg(c, 0), 0, 1, (u64)&g, arg(c, 3)) ? 0 : HR(HR_FAIL); }
F(ScriptBreak) { const u16 *s = P(u16, 0); u8 *o = P(u8, 3); if (!s || !o || I32(1) < 1) return HR(HR_ARG); for (int i = 0; i < I32(1); i++) { const bool sp = s[i] == ' ' || s[i] == '\t', before = i && (s[i - 1] == ' ' || s[i - 1] == '\t' || s[i - 1] == '-'), han = s[i] >= 0x2e80 && s[i] < 0xfb00; o[i] = (u8)((!sp && (before || (han && i)) ? 1 : 0) | (sp ? 2 : 0) | (s[i] >= 0xdc00 && s[i] < 0xe000 ? 0 : 4) | (!sp && (before || !i) ? 8 : 0)); } return 0; }
F(ScriptCPtoX) { const int cp = I32(0), n = I32(2); const i32 *adv = P(i32, 6); if (!adv || !arg(c, 8)) return HR(HR_ARG); i32 x = 0; const u16 *cl = P(u16, 4); const int e = cp + (U32(1) ? 1 : 0); const int g = e <= 0 ? 0 : e >= n || !cl ? MIN(e, I32(3)) : cl[e]; for (int i = 0; i < g && i < I32(3); i++) x += adv[i]; *P(i32, 8) = x; return 0; }
F(ScriptXtoCP) { const i32 *adv = P(i32, 5); i32 x = I32(0); if (!adv || !arg(c, 7) || !arg(c, 8)) return HR(HR_ARG); const int n = MIN(I32(1), I32(2)); if (x < 0) { *P(i32, 7) = -1; *P(i32, 8) = 1; return 0; } int i = 0; while (i < n && x >= adv[i]) x -= adv[i++]; *P(i32, 7) = i; *P(i32, 8) = i < n && x > adv[i] / 2; return 0; }
F(ScriptApplyDigitSubstitution) { if (P(u32, 1)) *P(u32, 1) = 0; if (P(u32, 2)) *P(u32, 2) = 0; return 0; }
F(ScriptRecordDigitSubstitution) { if (!arg(c, 1)) return HR(HR_POINTER); memset(P(void, 1), 0, 8); return 0; }
F(ScriptGetLogicalWidths) { for (int i = 0; i < I32(1) && i < I32(2); i++) P(i32, 6)[i] = P(i32, 3)[i]; return 0; }
typedef struct { u64 hdc; i32 size[2]; int n; u16 *s; i32 *adv; i32 *order; u8 *attr; u32 fit; } SStr;
F(ScriptStringAnalyse) { // (hdc, chữ, n, số hình, bảng mã, cờ, bề rộng, điều khiển, trạng thái, bước, tab, lớp, *ra)
    const int n = I32(2); if (!arg(c, 1) || !arg(c, 12) || n < 1) return HR(HR_ARG); if (!arg(c, 0)) return HR(E_PENDING); SStr *t = calloc(1, sizeof *t); if (!t) return HR(HR_MEM); t->hdc = arg(c, 0); t->n = n; t->s = calloc((size_t)n + 1, 2); t->adv = calloc((size_t)n + 1, 4); t->order = calloc((size_t)n + 1, 4); t->attr = calloc((size_t)n + 1, 1); if (!t->s || !t->adv || !t->order || !t->attr) { free(t->s); free(t->adv); free(t->order); free(t->attr); free(t); return HR(HR_MEM); }
    if (I32(4) == -1) memcpy(t->s, P(void, 1), (size_t)n * 2); else { char *a = strndup(P(char, 1), (size_t)n); if (a) { a2w(a, -1, t->s, (size_t)n + 1); t->n = (int)wlen(t->s); free(a); } }
    i32 *sum = calloc((size_t)n + 1, 4); if (sum) { WINCALL("gdi32", "GetTextExtentExPointW", t->hdc, (u64)t->s, (u64)t->n, 0, 0, (u64)sum, (u64)t->size); for (int i = 0; i < t->n; i++) t->adv[i] = sum[i] - (i ? sum[i - 1] : 0); free(sum); } for (int i = 0; i < t->n; i++) t->order[i] = i, t->attr[i] = (u8)(4 | (t->s[i] == ' ' ? 2 : i && t->s[i - 1] == ' ' ? 9 : 0));
    if (U32(5) & 4 && I32(6) > 0) { i32 w = 0; int i = 0; while (i < t->n && w + t->adv[i] <= I32(6)) w += t->adv[i++]; t->n = i; t->size[0] = w; } t->fit = (u32)t->n; *P(SStr *, 12) = t; return 0;
}
F(ScriptStringFree) { SStr **p = P(SStr *, 0); if (!p) return HR(HR_POINTER); SStr *t = *p; if (t) { free(t->s); free(t->adv); free(t->order); free(t->attr); free(t); *p = NULL; } return 0; }
F(ScriptString_pSize) { return arg(c, 0) ? (u64)P(SStr, 0)->size : 0; }
F(ScriptString_pcOutChars) { return arg(c, 0) ? (u64)&P(SStr, 0)->fit : 0; }
F(ScriptString_pLogAttr) { return arg(c, 0) ? (u64)P(SStr, 0)->attr : 0; }
F(ScriptStringOut) { const SStr *t = P(SStr, 0); if (!t) return HR(HR_POINTER); return WINCALL("gdi32", "ExtTextOutW", t->hdc, (u64)(i64)I32(1), (u64)(i64)I32(2), U32(3) & 6, arg(c, 4), (u64)t->s, (u64)t->n, (u64)t->adv) ? 0 : HR(HR_FAIL); }
F(ScriptStringCPtoX) { const SStr *t = P(SStr, 0); if (!t || !arg(c, 3)) return HR(HR_POINTER); const int e = I32(1) + (U32(2) ? 1 : 0); if (e < 0 || e > t->n) return HR(HR_ARG); i32 x = 0; for (int i = 0; i < e; i++) x += t->adv[i]; *P(i32, 3) = x; return 0; }
F(ScriptStringXtoCP) { const SStr *t = P(SStr, 0); if (!t || !arg(c, 2) || !arg(c, 3)) return HR(HR_POINTER); i32 x = I32(1); if (x < 0) { *P(i32, 2) = -1; *P(i32, 3) = 1; return 0; } int i = 0; while (i < t->n && x >= t->adv[i]) x -= t->adv[i++]; *P(i32, 2) = i; *P(i32, 3) = i < t->n && x > t->adv[i] / 2; return 0; }
F(ScriptStringGetLogicalWidths) { const SStr *t = P(SStr, 0); if (!t || !arg(c, 1)) return HR(HR_POINTER); memcpy(P(void, 1), t->adv, (size_t)t->n * 4); return 0; }
F(ScriptStringGetOrder) { const SStr *t = P(SStr, 0); if (!t || !arg(c, 1)) return HR(HR_POINTER); memcpy(P(void, 1), t->order, (size_t)t->n * 4); return 0; }
F(ScriptStringValidate) { return arg(c, 0) ? 0 : HR(HR_POINTER); }

const Api api_cuaso[] = {
#define S(d, n) { #d, #n, f_##n, NULL },
#define SC(n) { "usp10", #n, f_##n, NULL }, { "gdi32", #n, f_##n, NULL },
    S(shell32, DragAcceptFiles) S(shell32, DragQueryFileA) S(shell32, DragQueryFileW) S(shell32, DragQueryPoint) S(shell32, DragFinish) { "shell32", "DragQueryFile", f_DragQueryFileA, NULL },
    S(shell32, ILCombine) S(shell32, ILAppendID) S(shell32, ILRemoveLastID) S(shell32, ILCloneFirst) S(shell32, ILFindChild) S(shell32, ILIsParent) S(shell32, IsNetDrive) S(shell32, RealDriveType) S(shell32, PathCleanupSpec) S(shell32, PathIsExe) S(shell32, DuplicateIcon) S(shell32, ExtractAssociatedIconW) S(shell32, ExtractAssociatedIconA)
    S(shell32, SHDefExtractIconW) S(shell32, SHDefExtractIconA) S(shell32, SHGetImageList) S(shell32, SHChangeNotifyRegister) S(shell32, SHChangeNotifyDeregister) S(shell32, Shell_NotifyIconGetRect) S(shell32, ShellAboutW) S(shell32, ShellAboutA) S(shell32, SHFreeNameMappings) S(shell32, SHValidateUNC) S(shell32, SHCoCreateInstance)
    SC(ScriptItemize) SC(ScriptIsComplex) SC(ScriptFreeCache) SC(ScriptGetProperties) SC(ScriptLayout) SC(ScriptGetCMap) SC(ScriptShape) SC(ScriptPlace) SC(ScriptTextOut) SC(ScriptCacheGetHeight) SC(ScriptGetFontProperties) SC(ScriptGetGlyphABCWidth) SC(ScriptBreak) SC(ScriptCPtoX) SC(ScriptXtoCP) SC(ScriptApplyDigitSubstitution) SC(ScriptRecordDigitSubstitution) SC(ScriptGetLogicalWidths)
    SC(ScriptStringAnalyse) SC(ScriptStringFree) SC(ScriptString_pSize) SC(ScriptString_pcOutChars) SC(ScriptString_pLogAttr) SC(ScriptStringOut) SC(ScriptStringCPtoX) SC(ScriptStringXtoCP) SC(ScriptStringGetLogicalWidths) SC(ScriptStringGetOrder) SC(ScriptStringValidate)
    { NULL, NULL, NULL, NULL } };
