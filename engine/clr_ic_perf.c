// InternalCall của System.Diagnostics.PerformanceCounter và PerformanceCounterCategory.
//
// Có hai loại bộ đếm:
//   - bộ đếm có sẵn (bảng `builtin`): giá trị lấy từ kernel32, psapi hoặc từ chính bộ chạy;
//   - loại do chương trình tạo bằng PerformanceCounterCategory.Create: cất trong bộ nhớ của tiến trình này,
//     tiến trình khác không thấy và mất khi thoát (Windows cất tên loại trong registry).
// Bộ đếm của Windows mà ta không đo được thì báo to, không trả số 0.
#include "clr.h"
#include <unistd.h>

#define K32(fn, ...) WIN("kernel32", fn, __VA_ARGS__)
extern i64 tp_done_count(void), tp_threads(void);

enum { CT_ITEMS32 = 0x10000, CT_ITEMS64 = 0x10100, CT_RATE32 = 0x10410400, CT_TIMER100 = 0x20510500, CT_TIMER100INV = 0x21510500 };
enum { PC_TOTAL = 1, PC_AVAIL, PC_AVAIL_KB, PC_AVAIL_MB, PC_CPU, PC_PCPU, PC_PRIVATE, PC_WORKSET, PC_HANDLES, PC_THREADS, PC_WORKITEMS, PC_POOL, PC_GCS, PC_HEAP, PC_ASPQ, PC_ASPN };
static const struct { const char *cat, *name; u8 k; u32 ty; } builtin[] = {
    { "Processor", "% Processor Time", PC_CPU, CT_TIMER100INV }, { "Processor Information", "% Processor Time", PC_CPU, CT_TIMER100INV },
    { "Process", "% Processor Time", PC_PCPU, CT_TIMER100 }, { "Process", "Private Bytes", PC_PRIVATE, CT_ITEMS64 }, { "Process", "Working Set", PC_WORKSET, CT_ITEMS64 }, { "Process", "Working Set - Private", PC_WORKSET, CT_ITEMS64 },
    { "Process", "Handle Count", PC_HANDLES, CT_ITEMS32 }, { "Process", "Thread Count", PC_THREADS, CT_ITEMS32 },
    { "Memory", "Available Bytes", PC_AVAIL, CT_ITEMS64 }, { "Memory", "Available KBytes", PC_AVAIL_KB, CT_ITEMS64 }, { "Memory", "Available MBytes", PC_AVAIL_MB, CT_ITEMS64 },
    { "Mono Memory", "Total Physical Memory", PC_TOTAL, CT_ITEMS64 }, { "Mono Memory", "Available Physical Memory", PC_AVAIL, CT_ITEMS64 },
    { ".NET CLR Memory", "# Gen 0 Collections", PC_GCS, CT_ITEMS32 }, { ".NET CLR Memory", "# Gen 1 Collections", PC_GCS, CT_ITEMS32 }, { ".NET CLR Memory", "# Gen 2 Collections", PC_GCS, CT_ITEMS32 }, { ".NET CLR Memory", "# Bytes in all Heaps", PC_HEAP, CT_ITEMS64 },
    { "Mono Threadpool", "Work Items Added", PC_WORKITEMS, CT_ITEMS64 }, { "Mono Threadpool", "# of Threads", PC_POOL, CT_ITEMS32 },
    { "ASP.NET", "Requests Queued", PC_ASPQ, CT_ITEMS64 }, { "ASP.NET", "Requests Total", PC_ASPN, CT_ITEMS32 }, { "ASP.NET", "Requests/Sec", PC_ASPN, CT_RATE32 }, // System.Web của chính tiến trình này ghi vào
};
enum { NBUILTIN = sizeof builtin / sizeof *builtin };
static const char *const windows_only[] = { "PhysicalDisk", "LogicalDisk", "Network Interface", "System", "Paging File", "Objects", "Thread", "Cache", "Server", "Redirector", "TCPv4", "TCPv6", "UDPv4", "UDPv6", "IPv4", "IPv6", "Job Object", "GPU Engine", "GPU Adapter Memory", "Thermal Zone Information" };
static _Atomic i64 aspnet[2]; // chờ, tổng

typedef struct Inst { struct Inst *next; _Atomic i64 *val; char name[]; } Inst;
typedef struct Cat { struct Cat *next; char *name, *help; bool multi, dead; u32 n; struct { char *name; u32 ty; } *c; Inst *inst; _Atomic i64 *val; _Atomic bool *used; } Cat;
typedef struct { u8 kind; u32 pid, ctype; _Atomic i64 *val, *base; } Perf;
static Cat *cats; static pthread_mutex_t cats_lock = PTHREAD_MUTEX_INITIALIZER;

static char *arg_str(u8 *a, int i) { // chữ và độ dài ở hai tham số liền nhau -> UTF-8, malloc; NULL nếu con trỏ rỗng
    const u16 *p = A(const u16 *, i); if (!p) return NULL;
    const i32 n = A(i32, i + 1); const size_t cap = (size_t)n * 3 + 4; char *s = calloc(1, cap); if (n) w2a(p, n, s, (int)cap); return s;
}
static bool same(const char *x, const char *y) { return !strcasecmp(x ? x : "", y ? y : ""); }
static bool cat_builtin(const char *c) { for (int i = 0; i < NBUILTIN; i++) if (same(builtin[i].cat, c)) return true; return false; }
static Cat *cat_find(const char *n) { for (Cat *c = cats; c; c = c->next) if (!c->dead && same(c->name, n)) return c; return NULL; } // đang giữ cats_lock
static i32 cat_counter(const Cat *c, const char *n) { for (u32 i = 0; i < c->n; i++) if (same(c->c[i].name, n)) return (i32)i; return -1; }
static bool is_base(u32 ty) { return ty == 0x40030401 || ty == 0x40030402 || ty == 0x40030403 || ty == 0x42030500; }

// ---- tên tiến trình như Windows đặt: bỏ .exe, các bản sau thêm #1, #2 ----
typedef struct { u32 pid; char name[300]; } Proc;
static bool proc_name(ClrThread *t, u64 h, char *out, int cap) {
    u16 b[600]; u32 n = 600; char e[1800] = ""; if (!(u32)K32(QueryFullProcessImageNameW, h, 0, (u64)b, (u64)&n)) return false;
    w2a(b, (i32)n, e, sizeof e); const char *q = strrchr(e, '\\'); q = q ? q + 1 : e; snprintf(out, (size_t)cap, "%.280s", q); const size_t l = strlen(out); if (l > 4 && !strcasecmp(out + l - 4, ".exe")) out[l - 4] = 0; return true;
}
static Proc *proc_list(ClrThread *t, u32 *n) {
    u32 ids[1024], got = 0; WIN("psapi", EnumProcesses, (u64)ids, sizeof ids, (u64)&got); got /= 4; Proc *v = calloc(got + 1, sizeof *v); u32 k = 0; char (*raw)[300] = calloc(got + 1, sizeof *raw);
    for (u32 i = 0; i < got; i++) { const u64 h = K32(OpenProcess, 0x1000, 0, ids[i]); if (!h) continue; const bool ok = proc_name(t, h, raw[k], sizeof raw[k]); K32(CloseHandle, h); if (!ok) continue;
        u32 dup = 0; for (u32 j = 0; j < k; j++) dup += same(raw[j], raw[k]); v[k].pid = ids[i]; if (dup) snprintf(v[k].name, sizeof v[k].name, "%.280s#%u", raw[k], dup); else snprintf(v[k].name, sizeof v[k].name, "%.280s", raw[k]); k++; }
    free(raw); *n = k; return v;
}
static u32 proc_find(ClrThread *t, const char *name) { // 0: không có. Tên trần của chính mình luôn là mình
    char me[300] = ""; if (proc_name(t, ~0ull, me, sizeof me) && same(me, name)) return (u32)K32(GetCurrentProcessId, 0);
    u32 n, pid = 0; Proc *v = proc_list(t, &n); for (u32 i = 0; i < n && !pid; i++) if (same(v[i].name, name)) pid = v[i].pid; free(v); return pid;
}

// ---- PerformanceCounter ----
static Perf *custom_get(const char *cn, const char *name, const char *in, bool *has_cat) { // NULL: không có bộ đếm đó
    Perf *p = NULL; pthread_mutex_lock(&cats_lock); Cat *c = cat_find(cn); *has_cat = c != NULL; const i32 i = c ? cat_counter(c, name) : -1;
    if (i >= 0) {
        _Atomic i64 *v = c->val; // loại một thực thể: giá trị theo bộ đếm, tên thực thể không phân biệt gì
        if (c->multi) { Inst *q = c->inst; while (q && !same(q->name, in)) q = q->next; if (!q) { q = calloc(1, sizeof *q + strlen(in) + 1); strcpy(q->name, in); q->val = calloc(c->n, sizeof *q->val); q->next = c->inst; c->inst = q; } v = q->val; }
        c->used[i] = true; p = calloc(1, sizeof *p); p->ctype = c->c[i].ty; p->val = v + i; if ((u32)i + 1 < c->n && is_base(c->c[i + 1].ty) && !is_base(p->ctype)) p->base = v + i + 1; // Windows bắt bộ đếm mẫu số đứng ngay sau
    }
    pthread_mutex_unlock(&cats_lock); return p;
}
IC(pc_get) {
    char *w[3]; for (int k = 0; k < 3; k++) { char *s = arg_str(a, 2 * k); w[k] = s ? s : strdup(""); }
    u32 *ty = A(u32 *, 6); u8 *custom = A(u8 *, 7); *custom = 0; Perf *p = NULL; const char *miss = NULL; char msg[400] = "";
    if (cat_builtin(w[0])) {
        int i = 0; while (i < NBUILTIN && !(same(builtin[i].cat, w[0]) && same(builtin[i].name, w[1]))) i++;
        if (i == NBUILTIN) miss = "bộ đếm";
        else {
            const u8 k = builtin[i].k; u32 pid = 0;
            if (k == PC_CPU) { if (*w[2] && strcmp(w[2], "_Total") && strcmp(w[2], "_Total,_Total")) miss = "từng nhân CPU"; }
            else if (k >= PC_PCPU && k <= PC_THREADS) { pid = proc_find(t, w[2]); if (!pid) snprintf(msg, sizeof msg, "Instance '%.200s' does not exist in the specified Category.", w[2]); else if (k == PC_THREADS && pid != (u32)K32(GetCurrentProcessId, 0)) miss = "số luồng của tiến trình khác"; }
            else if (k >= PC_THREADS && *w[2] && proc_find(t, w[2]) != (u32)K32(GetCurrentProcessId, 0)) miss = "số liệu .NET của tiến trình khác";
            if (!miss && !*msg) { p = calloc(1, sizeof *p); p->kind = k; p->pid = pid; p->ctype = builtin[i].ty; if (k == PC_ASPQ || k == PC_ASPN) { p->val = &aspnet[k == PC_ASPN]; *custom = 1; } }
        }
    } else {
        bool has; p = custom_get(w[0], w[1], w[2], &has); if (p) *custom = 1;
        else if (has) snprintf(msg, sizeof msg, "Counter does not exist.");
        else { for (size_t i = 0; i < sizeof windows_only / sizeof *windows_only; i++) if (same(windows_only[i], w[0])) miss = "loại bộ đếm"; if (!miss) snprintf(msg, sizeof msg, "Category does not exist."); }
    }
    char full[600]; snprintf(full, sizeof full, "%.180s / %.180s / %.180s", w[0], w[1], w[2]); for (int k = 0; k < 3; k++) free(w[k]);
    if (miss) clr_unsupported("PerformanceCounter: %s (%s)", miss, full);
    if (!p) clr_throw_new(t, "System", "InvalidOperationException", "%s", msg);
    *ty = p->ctype; RET(Perf *, p);
}
IC(pc_sample) {
    Perf *p = A(Perf *, 0); i64 *o = A(i64 *, 2); memset(o, 0, 64); if (!p) { RET(i32, 0); return; }
    u64 ft, qpc, qf; K32(GetSystemTimeAsFileTime, (u64)&ft); K32(QueryPerformanceCounter, (u64)&qpc); K32(QueryPerformanceFrequency, (u64)&qf); const u64 me = ~0ull; i64 v = 0;
    u64 h = me; if (p->pid && p->pid != (u32)K32(GetCurrentProcessId, 0)) { h = K32(OpenProcess, 0x410, 0, p->pid); if (!h) clr_throw_new(t, "System", "InvalidOperationException", "The instance does not exist in the specified Category."); }
    switch (p->kind) {
    case PC_TOTAL: case PC_AVAIL: case PC_AVAIL_KB: case PC_AVAIL_MB: { u64 m[8] = { 64 }; K32(GlobalMemoryStatusEx, (u64)m); v = (i64)(p->kind == PC_TOTAL ? m[1] : p->kind == PC_AVAIL ? m[2] : p->kind == PC_AVAIL_KB ? m[2] >> 10 : m[2] >> 20); break; }
    case PC_CPU: { u64 id = 0, kn, us; K32(GetSystemTimes, (u64)&id, (u64)&kn, (u64)&us); v = (i64)(id / (u64)sysconf(_SC_NPROCESSORS_ONLN)); break; }
    case PC_PCPU: { u64 c0, x, kn = 0, us = 0; K32(GetProcessTimes, h, (u64)&c0, (u64)&x, (u64)&kn, (u64)&us); v = (i64)(kn + us); break; }
    case PC_PRIVATE: case PC_WORKSET: { u64 m[10] = { 80 }; WIN("psapi", GetProcessMemoryInfo, h, (u64)m, 80); v = (i64)(p->kind == PC_WORKSET ? m[2] : m[9]); break; }
    case PC_THREADS: { pthread_mutex_lock(&threads_lock); for (ClrThread *q = clr_threads; q; q = q->next) v++; pthread_mutex_unlock(&threads_lock); break; }
    case PC_HANDLES: { u32 n = 0; K32(GetProcessHandleCount, h, (u64)&n); v = n; break; }
    case PC_WORKITEMS: v = tp_done_count(); break; case PC_POOL: v = tp_threads(); break;
    case PC_GCS: v = gc_count; break; case PC_HEAP: v = gc_total(); break;
    default: v = *p->val;
    }
    if (h != me) K32(CloseHandle, h);
    o[0] = v; o[1] = p->base ? *p->base : 1; o[2] = (i64)qf; o[3] = (i64)qf; o[4] = (i64)ft; o[5] = (i64)ft; o[6] = (i64)ft; *(u32 *)(o + 7) = p->ctype; RET(i32, 1);
}
IC(pc_free) { free(A(Perf *, 0)); }
IC(pc_update) { // impl, cộng thêm hay đặt hẳn, giá trị
    Perf *p = A(Perf *, 0); const bool add = A(u8, 1); const i64 v = A(i64, 2);
    if (!p || !p->val) clr_throw_new(t, "System", "InvalidOperationException", "Cannot update Performance Counter, this object has been initialized as ReadOnly.");
    if (add) RET(i64, atomic_fetch_add(p->val, v) + v); else { *p->val = v; RET(i64, v); }
}

// ---- PerformanceCounterCategory ----
typedef struct { char **v; u32 n, cap; } Names;
static void nm_add(Names *n, const char *s) { if (n->n == n->cap) n->v = realloc(n->v, (n->cap = n->cap ? n->cap * 2 : 16) * sizeof *n->v); n->v[n->n++] = strdup(s); }
static Array *nm_array(ClrThread *t, Names *n) { // xếp vào mảng rồi mới cấp chuỗi kế: mảng nằm trên ngăn xếp C nên GC thấy
    Array *volatile r = arr_new(t, K.a_string, n->n); for (u32 i = 0; i < n->n; i++) { String *s = str_utf8(t, n->v[i]); ARR(r, String *)[i] = s; free(n->v[i]); } free(n->v); return r;
}
static void inst_names(ClrThread *t, const char *cat, Names *n) {
    if (cat_builtin(cat)) {
        if (same(cat, "Processor") || same(cat, "Processor Information")) nm_add(n, "_Total");
        else if (same(cat, "Process")) { u32 k; Proc *v = proc_list(t, &k); for (u32 i = 0; i < k; i++) nm_add(n, v[i].name); free(v); }
        else if (!same(cat, "Memory") && !same(cat, "Mono Memory")) { char me[300]; if (proc_name(t, ~0ull, me, sizeof me)) nm_add(n, me); }
        return;
    }
    pthread_mutex_lock(&cats_lock); Cat *c = cat_find(cat);
    if (c && c->multi) for (Inst *q = c->inst; q; q = q->next) nm_add(n, q->name);
    else if (c) for (u32 i = 0; i < c->n; i++) if (c->used[i]) nm_add(n, c->c[i].name); // như Mono: loại một thực thể kể tên các bộ đếm đã mở
    pthread_mutex_unlock(&cats_lock);
}
IC(pk_delete) {
    char *n = arg_str(a, 0); bool ok = false; pthread_mutex_lock(&cats_lock); Cat *c = n ? cat_find(n) : NULL; if (c) ok = c->dead = true; // PerformanceCounter còn mở vẫn trỏ vào vùng số, nên không giải phóng
    pthread_mutex_unlock(&cats_lock); free(n); RET(i32, ok);
}
IC(pk_help) {
    char *n = arg_str(a, 0), *h = NULL; if (n && cat_builtin(n)) h = strdup(""); else if (n) { pthread_mutex_lock(&cats_lock); Cat *c = cat_find(n); if (c) h = strdup(c->help); pthread_mutex_unlock(&cats_lock); }
    free(n); String *s = h ? str_utf8(t, h) : NULL; free(h); RET(String *, s);
}
IC(pk_exists) { // tên bộ đếm rỗng: chỉ hỏi loại
    char *k = arg_str(a, 0), *n = arg_str(a, 2); bool ok = false;
    if (n && cat_builtin(n)) { ok = !k; for (int i = 0; i < NBUILTIN && !ok; i++) ok = same(builtin[i].cat, n) && same(builtin[i].name, k); }
    else if (n) { pthread_mutex_lock(&cats_lock); Cat *c = cat_find(n); ok = c && (!k || cat_counter(c, k) >= 0); pthread_mutex_unlock(&cats_lock); }
    free(k); free(n); RET(i32, ok);
}
IC(pk_create) { // tên, giúp đỡ, kiểu loại (1: nhiều thực thể), CounterCreationData[]
    const i32 kind = A(i32, 4); Array *items = A(Array *, 5); Cat *c = calloc(1, sizeof *c); c->name = arg_str(a, 0); c->help = arg_str(a, 2); if (!c->help) c->help = strdup("");
    c->multi = kind == 1; c->n = (u32)items->len; c->c = calloc(c->n + 1, sizeof *c->c); c->val = calloc(c->n + 1, sizeof *c->val); c->used = calloc(c->n + 1, sizeof *c->used);
    bool ok = true; for (u32 i = 0; i < c->n && ok; i++) { Object *d = ARR(items, Object *)[i]; String *s = d ? FLD(d, fld_off(d->cls, "name"), String *) : NULL; if (!s) { ok = false; break; } c->c[i].name = str_c(s); c->c[i].ty = FLD(d, fld_off(d->cls, "type"), u32); }
    pthread_mutex_lock(&cats_lock); if (ok && (cat_builtin(c->name) || cat_find(c->name))) ok = false; if (ok) c->next = cats, cats = c; pthread_mutex_unlock(&cats_lock);
    if (!ok) { for (u32 i = 0; i < c->n; i++) free(c->c[i].name); free(c->c); free(c->val); free(c->used); free(c->name); free(c->help); free(c); } RET(i32, ok);
}
IC(pk_has_inst) { char *i = arg_str(a, 0), *n = arg_str(a, 2); Names v = { 0 }; if (n) inst_names(t, n, &v); bool ok = false; for (u32 k = 0; k < v.n; k++) { ok |= same(v.v[k], i); free(v.v[k]); } free(v.v); free(i); free(n); RET(i32, ok); }
IC(pk_insts) { char *n = arg_str(a, 0); Names v = { 0 }; if (n) inst_names(t, n, &v); free(n); RET(Array *, nm_array(t, &v)); }
IC(pk_cats) {
    Names v = { 0 }; for (int i = 0; i < NBUILTIN; i++) { bool seen = false; for (int j = 0; j < i; j++) seen |= same(builtin[j].cat, builtin[i].cat); if (!seen) nm_add(&v, builtin[i].cat); }
    pthread_mutex_lock(&cats_lock); for (Cat *c = cats; c; c = c->next) if (!c->dead) nm_add(&v, c->name); pthread_mutex_unlock(&cats_lock); RET(Array *, nm_array(t, &v));
}
IC(pk_counters) {
    char *n = arg_str(a, 0); Names v = { 0 }; for (int i = 0; i < NBUILTIN; i++) if (same(builtin[i].cat, n)) nm_add(&v, builtin[i].name);
    if (!v.n && n) { pthread_mutex_lock(&cats_lock); Cat *c = cat_find(n); for (u32 i = 0; c && i < c->n; i++) nm_add(&v, c->c[i].name); pthread_mutex_unlock(&cats_lock); } free(n); RET(Array *, nm_array(t, &v));
}
#define PC(n) "System.Diagnostics.PerformanceCounter::" n
#define PK(n) "System.Diagnostics.PerformanceCounterCategory::" n
const IcEnt ic_perf[] = {
    { PC("GetImpl_icall"), pc_get }, { PC("GetSample"), pc_sample }, { PC("FreeData"), pc_free }, { PC("UpdateValue"), pc_update },
    { PK("CategoryDelete_icall"), pk_delete }, { PK("CategoryHelp_icall"), pk_help }, { PK("CounterCategoryExists_icall"), pk_exists }, { PK("Create_icall"), pk_create },
    { PK("InstanceExistsInternal_icall"), pk_has_inst }, { PK("GetCategoryNames"), pk_cats }, { PK("GetCounterNames_icall"), pk_counters }, { PK("GetInstanceNames_icall"), pk_insts },
    { NULL, NULL } };
