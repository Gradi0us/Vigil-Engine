// Phần còn thiếu của kernel32 và ntdll, và chỗ gom bảng của mọi tệp nt_them_nhan2_*.c thành api_nhan2.
#include "nt_them_nhan2.h"

enum { NHAN2_MAX = 4096 };
extern Api api_nhan2[NHAN2_MAX]; Api api_nhan2[NHAN2_MAX]; // đầy dần trước main; ô cuối luôn trống
void nhan2_add(const Api *a) { static int n; for (; a->name && n < NHAN2_MAX - 1; a++) api_nhan2[n++] = *a; }

static i64 real100(void) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return (i64)t.tv_sec * 10000000 + t.tv_nsec / 100 + 116444736000000000ll; }
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;

// Đối tượng chỉ có tên và kiểu: thư mục, liên kết tượng trưng, đối tượng gỡ lỗi, vật dành sẵn
enum { N_DIR = 1, N_LINK, N_DEBUG, N_RESERVE };
typedef struct NObj { Obj o; int kind; struct NObj *next; char *path, *target; } NObj;
static NObj *nobjs;
static void nobj_destroy(Obj *o) { NObj *n = (NObj *)o; pthread_mutex_lock(&mu); for (NObj **p = &nobjs; *p; p = &(*p)->next) if (*p == n) { *p = n->next; break; } pthread_mutex_unlock(&mu); free(n->path); free(n->target); free(n); }
static u64 nobj_new(int kind, const char *path, const char *target) { NObj *n = calloc(1, sizeof *n); if (!n) return 0; obj_init(&n->o, OBJ_OTHER, nobj_destroy); n->kind = kind; if (path) n->path = strdup(path); if (target) n->target = strdup(target); pthread_mutex_lock(&mu); n->next = nobjs; nobjs = n; pthread_mutex_unlock(&mu); u64 h = handle_new(&n->o); if (!h) nobj_destroy(&n->o); return h; }
static NObj *nobj_get(u64 h, int kind) { Obj *o = handle_get(h, OBJ_ANY); if (!o) return NULL; if (o->type != OBJ_OTHER || o->destroy != nobj_destroy || ((NObj *)o)->kind != kind) { obj_put(o); return NULL; } return (NObj *)o; }
static bool nobj_path(const char *path, char *target, size_t cap) { bool hit = false; pthread_mutex_lock(&mu); for (NObj *n = nobjs; n && !hit; n = n->next) if (n->path && !strcasecmp(n->path, path)) { hit = true; if (target) snprintf(target, cap, "%s", n->target ? n->target : ""); } pthread_mutex_unlock(&mu); return hit; }
static void oa_path(u64 oa, char *b, size_t cap) { *b = 0; if (oa) ustr_text(*(UStr **)(oa + 16), b, cap); }
// gọi bản W của kernel32 với tên lấy từ UNICODE_STRING hay OBJECT_ATTRIBUTES
static u16 *wide(const char *s, u16 *b, size_t cap) { a2w(s, -1, b, cap); return b; }

// ======== kernel32 ========
// @dll kernel32
F(BaseThreadInitThunk) { u64 r = guest_call(c, arg(c, 1), 1, (u64[]){ arg(c, 2) }); K32("ExitThread", r); return r; }
F(BaseGetNamedObjectDirectory) { u64 h = nobj_new(N_DIR, NULL, NULL); if (!h) return S_NOMEM; *P(u64, 0) = h; return 0; }
F(BaseFlushAppcompatCache) { return fail(c, 5); }
FAILS(CloseProfileUserMapping, 120) FAILS(OpenProfileUserMapping, 120)
F(CmdBatNotification) { return 0; }
FAILS2(CommConfigDialog, 1200) FAILS2(GetDefaultCommConfig, 1200) FAILS2(SetDefaultCommConfig, 1200) // ERROR_BAD_DEVICE: máy không có cổng COM
// băng từ: hàm trả thẳng mã lỗi. Không handle nào ở đây là ổ băng
static u64 tape(Cpu *c) { Obj *o = handle_get(arg(c, 0), OBJ_ANY); if (!o) return 6; obj_put(o); return 1; }
F(CreateTapePartition) { return tape(c); } F(EraseTape) { return tape(c); } F(GetTapeParameters) { return tape(c); } F(GetTapePosition) { return tape(c); } F(GetTapeStatus) { return tape(c); } F(PrepareTape) { return tape(c); }
F(SetTapeParameters) { return tape(c); } F(SetTapePosition) { return tape(c); } F(WriteTapemark) { return tape(c); }
// UMS: Windows 11 đã bỏ, mọi hàm báo không hỗ trợ
FAILS(CreateUmsCompletionList, 50) FAILS(CreateUmsThreadContext, 50) FAILS(DeleteUmsCompletionList, 50) FAILS(DeleteUmsThreadContext, 50) FAILS(DequeueUmsCompletionListItems, 50) FAILS(EnterUmsSchedulingMode, 50) FAILS(ExecuteUmsThread, 50)
FAILS(GetCurrentUmsThread, 50) FAILS(GetNextUmsListItem, 50) FAILS(GetUmsCompletionListEvent, 50) FAILS(QueryUmsThreadInformation, 50) FAILS(SetUmsThreadInformation, 50) FAILS(UmsThreadYield, 50)
F(CtrlRoutine) { K32("ExitProcess", U32(0) <= 1 ? 0xC000013Au : 0); return 0; }
F(DelayLoadFailureHook) { u64 ex[1] = { 0 }; (void)ex; char t[300]; snprintf(t, sizeof t, "Thiếu hàm nạp chậm %s\n", P(char, 0) ? P(char, 0) : "?"); K32("OutputDebugStringA", (u64)t); K32("RaiseException", arg(c, 1) >> 16 ? 0xC0000139u : 0xC0000138u, 0, 0, 0); return 0; }
E1(ExpungeConsoleCommandHistoryW, 0) E1(GetConsoleAliasExesLengthW, 0) E1(GetConsoleCommandHistoryLengthW, 0) E2(GetConsoleCommandHistory, 0) // không giữ lịch sử lệnh
static char exe_name[260] = "";
AW(GetConsoleInputExeName) { char t[260]; if (*exe_name) snprintf(t, sizeof t, "%s", exe_name); else { Module *m = main_module; snprintf(t, sizeof t, "%s", m ? m->name : ""); } u32 n = str_put(arg(c, 1), U32(0), t, w); if (n > U32(0)) { set_err(c, 122); return n; } return n - 1; }
AW(SetConsoleInputExeName) { SARG(s, 0, 260); if (!s || !*s) return fail(c, 87); snprintf(exe_name, sizeof exe_name, "%s", s); return 1; }
F(OpenConsoleW) { return K32("CreateFileW", arg(c, 0), U32(1), 3, 0, 3, 0, 0); }
F(GetDiskSpaceInformationA) { bool w = false; SARG(s, 0, 600); u16 t[600]; return K32("GetDiskSpaceInformationW", s ? (u64)wide(s, t, 600) : 0, arg(c, 1)); }
F(GetThreadSelectorEntry) { return fail(c, 50); }           // x64: ERROR_NOT_SUPPORTED, đúng như Windows 64 bit
F(Wow64GetThreadSelectorEntry) { // bộ mô tả phẳng của tiến trình 32 bit
    u32 s = U32(1) & ~3u; u8 *e = P(u8, 2); if (!s) { memset(e, 0, 8); return 1; }
    if (s != 0x20 && s != 0x28 && s != 0x50) return fail(c, 998);
    bool code = s == 0x20; memset(e, 0, 8); wr2(e, 0xffff); e[5] = (u8)(0xE0 | 0x10 | (code ? 0xB : 3) | 0x80); e[6] = 0xCF; return 1; }
F(LoadAppInitDlls) { return 0; }                             // không đăng ký AppInit_DLLs
F(RegisterWaitForInputIdle) { return 0; }
F(RequestDeviceWakeup) { return fail(c, 1); } F(RequestWakeupLatency) { return U32(0) <= 1 ? 1 : fail(c, 87); } F(SetSystemPowerState) { return fail(c, 1314); }
F(SetCPGlobal) { return fail(c, 5); } F(SetCachedSigningLevel) { return fail(c, 1314); }
F(SetUserGeoName) { bool w = true; SARG(s, 0, 16); if (!s || strlen(s) < 2 || strlen(s) > 3) return fail(c, 87); u64 k = 0; u16 a[64], b[16]; if (ADV("RegCreateKeyW", 0x80000001u, (u64)wide("Control Panel\\International\\Geo", a, 64), (u64)&k)) return fail(c, 5);
    u16 v[16]; wide(s, v, 16); ADV("RegSetValueExW", k, (u64)wide("Name", b, 16), 0, 1, (u64)v, (wlen(v) + 1) * 2); ADV("RegCloseKey", k); return 1; }
F(Wow64EnableWow64FsRedirection) { return 1; }               // tiến trình 64 bit: không có gì để đổi, thành công
FAILS(AllocateUserPhysicalPagesNuma, 1314)                   // cần SeLockMemoryPrivilege
// tên gói ứng dụng: Tên_Phiênbản_KiếnTrúc_TàiNguyên_MãNhàPhátHành
static const char *const archs[] = { "x86", "", "", "", "", "arm", "", "", "", "x64", "", "neutral", "arm64" };
F(PackageIdFromFullName) {
    bool w = true; SARG(s, 0, 300); u32 *len = P(u32, 2), cap; u8 *o = P(u8, 3); if (!s || !len) return 87; cap = *len; char *p[5] = { s }; int k = 1;
    for (char *q = s; *q && k < 5; q++) if (*q == '_') { *q = 0; p[k++] = q + 1; }
    if (k != 5 || !*p[0] || strlen(p[4]) != 13) return 87;
    int ar = -1; for (int i = 0; i < 13; i++) if (*archs[i] && !strcasecmp(archs[i], p[2])) ar = i;
    u32 v[4]; if (ar < 0 || sscanf(p[1], "%u.%u.%u.%u", v, v + 1, v + 2, v + 3) != 4) return 87;
    u32 need = 48 + 2 * (u32)(strlen(p[0]) + strlen(p[3]) + strlen(p[4]) + 3 + (*p[3] ? 0 : 0)); *len = need; if (!o || cap < need) return 122;
    memset(o, 0, need); wr4(o + 4, (u32)ar); for (int i = 0; i < 4; i++) wr2(o + 8 + 2 * i, (u16)v[3 - i]); u16 *t = (u16 *)(void *)(o + 48); // PACKAGE_ID: kiến trúc, phiên bản, tên, nhà phát hành, tài nguyên, mã
    int from[3] = { 0, 3, 4 }, slot[3] = { 16, 32, 40 }; for (int i = 0; i < 3; i++) { if (i == 1 && !*p[3]) continue; wr8(o + slot[i], (u64)t); t += a2w(p[from[i]], -1, t, 300) + 1; } return 0; }
F(PackageFullNameFromId) {
    u8 *id = P(u8, 0); u32 *len = P(u32, 1); if (!id || !len || !rd8(id + 16) || !rd8(id + 40)) return 87; u32 ar = rd4(id + 4); if (ar > 12 || !*archs[ar]) return 87;
    char n[80], r[40] = "", h[20], t[300]; w2a((u16 *)rd8(id + 16), -1, n, sizeof n); if (rd8(id + 32)) w2a((u16 *)rd8(id + 32), -1, r, sizeof r); w2a((u16 *)rd8(id + 40), -1, h, sizeof h);
    snprintf(t, sizeof t, "%s_%u.%u.%u.%u_%s_%s_%s", n, rd2(id + 14), rd2(id + 12), rd2(id + 10), rd2(id + 8), archs[ar], r, h); u32 need = (u32)strlen(t) + 1, cap = *len; *len = need; if (cap < need || !P(u16, 2)) return 122; a2w(t, -1, P(u16, 2), cap); return 0; }

// ======== ntdll: thread pool, đi qua thread pool của kernel32 ========
// @dll ntdll
#define TPNEW(n, k, m) F(n) { u64 a[5]; for (int i = 0; i < m; i++) a[i] = arg(c, i + 1); u64 h = call(c, "kernel32", #k, m, a); if (!h) return status_of(get_err(c)); *P(u64, 0) = h; return 0; }
// @also ntdll: TpAllocWork TpAllocTimer TpAllocWait TpAllocIoCompletion TpAllocPool TpAllocCleanupGroup
TPNEW(TpAllocWork, CreateThreadpoolWork, 3) TPNEW(TpAllocTimer, CreateThreadpoolTimer, 3) TPNEW(TpAllocWait, CreateThreadpoolWait, 3) TPNEW(TpAllocIoCompletion, CreateThreadpoolIo, 4) TPNEW(TpAllocPool, CreateThreadpool, 1) TPNEW(TpAllocCleanupGroup, CreateThreadpoolCleanupGroup, 0)
SAME(TpPostWork, "kernel32", SubmitThreadpoolWork, 1) SAME(TpReleaseWork, "kernel32", CloseThreadpoolWork, 1) SAME(TpReleaseTimer, "kernel32", CloseThreadpoolTimer, 1) SAME(TpReleaseWait, "kernel32", CloseThreadpoolWait, 1)
SAME(TpReleaseIoCompletion, "kernel32", CloseThreadpoolIo, 1) SAME(TpReleasePool, "kernel32", CloseThreadpool, 1) SAME(TpReleaseCleanupGroup, "kernel32", CloseThreadpoolCleanupGroup, 1) SAME(TpReleaseCleanupGroupMembers, "kernel32", CloseThreadpoolCleanupGroupMembers, 3)
SAME(TpWaitForWork, "kernel32", WaitForThreadpoolWorkCallbacks, 2) SAME(TpWaitForTimer, "kernel32", WaitForThreadpoolTimerCallbacks, 2) SAME(TpWaitForWait, "kernel32", WaitForThreadpoolWaitCallbacks, 2) SAME(TpWaitForIoCompletion, "kernel32", WaitForThreadpoolIoCallbacks, 2)
SAME(TpSetTimer, "kernel32", SetThreadpoolTimer, 4) SAME(TpSetTimerEx, "kernel32", SetThreadpoolTimerEx, 4) SAME(TpIsTimerSet, "kernel32", IsThreadpoolTimerSet, 1) SAME(TpSetWait, "kernel32", SetThreadpoolWait, 3)
NTS(TpSimpleTryPost, "kernel32", TrySubmitThreadpoolCallback, 3) SAME(TpSetPoolMaxThreads, "kernel32", SetThreadpoolThreadMaximum, 2) SAME(TpSetPoolMinThreads, "kernel32", SetThreadpoolThreadMinimum, 2)
SAME(TpStartAsyncIoOperation, "kernel32", StartThreadpoolIo, 1) SAME(TpCancelAsyncIoOperation, "kernel32", CancelThreadpoolIo, 1) NTS(TpCallbackMayRunLong, "kernel32", CallbackMayRunLong, 1) SAME(TpDisassociateCallback, "kernel32", DisassociateCurrentThreadFromCallback, 1)
SAME(TpCallbackLeaveCriticalSectionOnCompletion, "kernel32", LeaveCriticalSectionWhenCallbackReturns, 2) SAME(TpCallbackReleaseMutexOnCompletion, "kernel32", ReleaseMutexWhenCallbackReturns, 2) SAME(TpCallbackReleaseSemaphoreOnCompletion, "kernel32", ReleaseSemaphoreWhenCallbackReturns, 3)
SAME(TpCallbackSetEventOnCompletion, "kernel32", SetEventWhenCallbackReturns, 2) SAME(TpCallbackUnloadDllOnCompletion, "kernel32", FreeLibraryWhenCallbackReturns, 2)
NTS(TpQueryPoolStackInformation, "kernel32", QueryThreadpoolStackInformation, 2) NTS(TpSetPoolStackInformation, "kernel32", SetThreadpoolStackInformation, 2)
NTS(RtlSetIoCompletionCallback, "kernel32", BindIoCompletionCallback, 3)

// ======== ntdll: cây nhị phân ========
typedef struct Splay { struct Splay *up, *l, *r; } Splay; // RTL_SPLAY_LINKS: gốc có cha là chính nó
static void rot(Splay *x) { // đưa x lên thay cha
    Splay *p = x->up, *g = p->up; bool root = g == p;
    if (p->l == x) { p->l = x->r; if (x->r) x->r->up = p; x->r = p; } else { p->r = x->l; if (x->l) x->l->up = p; x->l = p; }
    p->up = x; if (root) x->up = x; else { x->up = g; if (g->l == p) g->l = x; else g->r = x; } }
static Splay *splay(Splay *x) { while (x->up != x) { Splay *p = x->up, *g = p->up; if (g == p) rot(x); else if ((g->l == p) == (p->l == x)) { rot(p); rot(x); } else { rot(x); rot(x); } } return x; }
static Splay *sub_min(Splay *x) { while (x && x->l) x = x->l; return x; } static Splay *sub_max(Splay *x) { while (x && x->r) x = x->r; return x; }
F(RtlSplay) { return (u64)splay(P(Splay, 0)); }
F(RtlSubtreeSuccessor) { return (u64)sub_min(P(Splay, 0)->r); } F(RtlSubtreePredecessor) { return (u64)sub_max(P(Splay, 0)->l); }
F(RtlRealSuccessor) { Splay *x = P(Splay, 0); if (x->r) return (u64)sub_min(x->r); while (x->up != x && x->up->r == x) x = x->up; return x->up != x ? (u64)x->up : 0; }
F(RtlRealPredecessor) { Splay *x = P(Splay, 0); if (x->l) return (u64)sub_max(x->l); while (x->up != x && x->up->l == x) x = x->up; return x->up != x ? (u64)x->up : 0; }
static Splay *unlink_node(Splay *x) { // bỏ x, trả về cha (hoặc nút thế chỗ nếu x là gốc)
    if (x->l && x->r) { Splay *s = sub_max(x->l), t; // đổi chỗ x với nút liền trước
        bool root = x->up == x; Splay *up = x->up, *su = s->up; t = *s;
        s->r = x->r; s->r->up = s; if (su == x) { x->up = s; s->l = x; } else { s->l = x->l; s->l->up = s; x->up = su; su->r = x; }
        x->l = t.l; if (x->l) x->l->up = x; x->r = NULL; if (root) s->up = s; else { s->up = up; if (up->l == x) up->l = s; else up->r = s; } }
    Splay *k = x->l ? x->l : x->r, *p = x->up; if (p == x) { if (k) k->up = k; return k; }
    if (p->l == x) p->l = k; else p->r = k;
    if (k) k->up = p;
    return p; }
F(RtlDelete) { Splay *p = unlink_node(P(Splay, 0)); return p ? (u64)splay(p) : 0; }
F(RtlDeleteNoSplay) { Splay **root = P(Splay *, 1), *x = P(Splay, 0); bool top = *root == x; Splay *p = unlink_node(x); if (top) { if (p) while (p->up != p) p = p->up; *root = p; } return 0; }
// cây đỏ đen của ntdll: { gốc, nhỏ nhất }, nút { trái, phải, cha | đỏ }
typedef struct Rb { struct Rb *k[2]; u64 up; } Rb; typedef struct { Rb *root, *min; } RbTree;
static Rb *rb_up(Rb *n) { return (Rb *)(n->up & ~7ull); } static bool rb_red(Rb *n) { return n && n->up & 1; } static void rb_link(Rb *n, Rb *p) { n->up = (u64)p | (n->up & 1); } static void rb_color(Rb *n, bool red) { n->up = (n->up & ~1ull) | red; }
static void rb_rot(RbTree *t, Rb *x, int d) { Rb *y = x->k[!d], *p = rb_up(x); x->k[!d] = y->k[d]; if (y->k[d]) rb_link(y->k[d], x); rb_link(y, p); if (!p) t->root = y; else p->k[p->k[1] == x] = y; y->k[d] = x; rb_link(x, y); }
F(RtlRbInsertNodeEx) {
    RbTree *t = P(RbTree, 0); Rb *p = P(Rb, 1), *n = P(Rb, 3); int right = U32(2) & 0xff ? 1 : 0; n->k[0] = n->k[1] = NULL; n->up = (u64)p | 1;
    if (!p) { t->root = t->min = n; rb_color(n, false); return 0; }
    p->k[right] = n; if (!right && (Rb *)((u64)t->min & ~7ull) == p) t->min = n;
    while ((p = rb_up(n)) && rb_red(p)) { Rb *g = rb_up(p); int d = g->k[1] == p; Rb *u = g->k[!d]; if (rb_red(u)) { rb_color(p, false); rb_color(u, false); rb_color(g, true); n = g; continue; }
        if (p->k[!d] == n) { rb_rot(t, p, d); n = p; p = rb_up(n); } rb_color(p, false); rb_color(g, true); rb_rot(t, g, !d); }
    rb_color(t->root, false); return 0; }
F(RtlRbRemoveNode) {
    RbTree *t = P(RbTree, 0); Rb *z = P(Rb, 1), *y = z, *x, *xp; if (t->min == z) { Rb *s = z->k[1]; if (s) while (s->k[0]) s = s->k[0]; t->min = s ? s : rb_up(z); }
    bool black = !rb_red(z);
    if (!z->k[0] || !z->k[1]) { x = z->k[0] ? z->k[0] : z->k[1]; xp = rb_up(z); if (x) rb_link(x, xp); if (!xp) t->root = x; else xp->k[xp->k[1] == z] = x; }
    else { y = z->k[1]; while (y->k[0]) y = y->k[0]; black = !rb_red(y); x = y->k[1]; if (rb_up(y) == z) xp = y; else { xp = rb_up(y); xp->k[0] = x; if (x) rb_link(x, xp); y->k[1] = z->k[1]; rb_link(y->k[1], y); }
        Rb *zp = rb_up(z); y->k[0] = z->k[0]; rb_link(y->k[0], y); y->up = z->up; if (!zp) t->root = y; else zp->k[zp->k[1] == z] = y; }
    if (black) { while (x != t->root && !rb_red(x) && xp) { int d = xp->k[1] == x; Rb *w = xp->k[!d]; if (!w) break; if (rb_red(w)) { rb_color(w, false); rb_color(xp, true); rb_rot(t, xp, d); w = xp->k[!d]; }
            if (!rb_red(w->k[0]) && !rb_red(w->k[1])) { rb_color(w, true); x = xp; xp = rb_up(x); continue; }
            if (!rb_red(w->k[!d])) { rb_color(w->k[d], false); rb_color(w, true); rb_rot(t, w, !d); w = xp->k[!d]; }
            rb_color(w, rb_red(xp)); rb_color(xp, false); if (w->k[!d]) rb_color(w->k[!d], false); rb_rot(t, xp, d); x = t->root; break; }
        if (x) rb_color(x, false); }
    return 0; }

// ======== ntdll: bảng nguyên tử riêng và bảng handle ========
typedef struct { char *name; u32 refs; bool pin; } AtomE; typedef struct { u32 magic, n; AtomE e[0x4000]; } AtomT; enum { ATOM_MAGIC = 0x6d6f7441 };
static AtomT *atom_t(u64 p) { AtomT *t = (AtomT *)p; return t && t->magic == ATOM_MAGIC ? t : NULL; }
static u32 atom_int(u64 name, char *b, size_t cap) { if (name < 0x10000) return (u32)name; w2a((u16 *)name, -1, b, cap); if (*b == '#') { u32 v = (u32)atoi(b + 1); if (v && v < 0xC000) return v; } return 0; }
F(RtlCreateAtomTable) { u64 *o = P(u64, 1); if (*o) return 0; AtomT *t = calloc(1, sizeof *t); if (!t) return S_NOMEM; t->magic = ATOM_MAGIC; *o = (u64)t; return 0; }
static int atom_find(AtomT *t, const char *s) { for (u32 i = 0; i < t->n; i++) if (t->e[i].name && !strcasecmp(t->e[i].name, s)) return (int)i; return -1; }
F(RtlAddAtomToAtomTable) { AtomT *t = atom_t(arg(c, 0)); char s[800]; if (!t) return S_PARAM; if (!arg(c, 1)) return 0xC0000033u; u32 v = atom_int(arg(c, 1), s, sizeof s); if (v) { if (v >= 0xC000) return S_PARAM; if (P(u16, 2)) *P(u16, 2) = (u16)v; return 0; }
    if (!*s) return 0xC0000033u; if (wlen(P(u16, 1)) > 255) return S_PARAM; pthread_mutex_lock(&mu); int i = atom_find(t, s); if (i < 0) { for (i = 0; (u32)i < t->n && t->e[i].name; ) i++; if (i == 0x4000 - 1) { pthread_mutex_unlock(&mu); return S_NOMEM; } if ((u32)i == t->n) t->n++; t->e[i] = (AtomE){ strdup(s), 0, false }; }
    t->e[i].refs++; pthread_mutex_unlock(&mu); if (P(u16, 2)) *P(u16, 2) = (u16)(0xC000 + i); return 0; }
F(RtlLookupAtomInAtomTable) { AtomT *t = atom_t(arg(c, 0)); char s[800]; if (!t) return S_PARAM; if (!arg(c, 1)) return 0xC0000033u; u32 v = atom_int(arg(c, 1), s, sizeof s); if (!v) { if (!*s) return 0xC0000033u; int i = atom_find(t, s); if (i < 0) return S_NONAME; v = 0xC000 + (u32)i; } if (P(u16, 2)) *P(u16, 2) = (u16)v; return 0; }
static AtomE *atom_e(AtomT *t, u32 a) { return t && a >= 0xC000 && a - 0xC000 < t->n && t->e[a - 0xC000].name ? &t->e[a - 0xC000] : NULL; }
F(RtlDeleteAtomFromAtomTable) { AtomT *t = atom_t(arg(c, 0)); u32 a = U32(1) & 0xffff; if (t && a && a < 0xC000) return 0; AtomE *e = atom_e(t, a); if (!e) return S_HANDLE; if (e->pin) return 0x40000019u; if (!--e->refs) { free(e->name); e->name = NULL; } return 0; }
F(RtlPinAtomInAtomTable) { AtomT *t = atom_t(arg(c, 0)); u32 a = U32(1) & 0xffff; if (t && a && a < 0xC000) return 0; AtomE *e = atom_e(t, a); if (!e) return S_HANDLE; e->pin = true; return 0; }
F(RtlQueryAtomInAtomTable) { // (bảng, số, *lượt, *ghim, tên, *cỡ byte)
    AtomT *t = atom_t(arg(c, 0)); u32 a = U32(1) & 0xffff; char s[800]; u32 refs = 1, pin = 1; if (!t) return S_PARAM; if (a < 0xC000) { if (!a) return S_PARAM; snprintf(s, sizeof s, "#%u", a); } else { AtomE *e = atom_e(t, a); if (!e) return S_HANDLE; snprintf(s, sizeof s, "%s", e->name); refs = e->refs; pin = e->pin; }
    if (P(u32, 2)) *P(u32, 2) = refs; if (P(u32, 3)) *P(u32, 3) = pin; u32 *len = P(u32, 5); if (!len) return 0; u32 need = str_put(0, 0, s, true) * 2, cap = *len; if (P(u16, 4) && cap >= need) str_put(arg(c, 4), cap / 2, s, true); *len = need - 2; return cap >= need || !P(u16, 4) ? 0 : S_SMALL; }
F(RtlEmptyAtomTable) { AtomT *t = atom_t(arg(c, 0)); if (!t) return S_PARAM; for (u32 i = 0; i < t->n; i++) if (t->e[i].name && (!t->e[i].pin || U32(1) & 0xff)) { free(t->e[i].name); t->e[i] = (AtomE){ 0 }; } return 0; }
F(RtlDestroyAtomTable) { AtomT *t = atom_t(arg(c, 0)); if (!t) return S_PARAM; for (u32 i = 0; i < t->n; i++) free(t->e[i].name); t->magic = 0; free(t); return 0; }
typedef struct { u32 max, size, res[2]; u64 *free_, base, uncommit, end; } HTab; // RTL_HANDLE_TABLE: ô rỗi nối nhau, ô đang dùng có bit 0 của từ đầu
F(RtlInitializeHandleTable) { HTab *t = P(HTab, 2); memset(t, 0, sizeof *t); t->max = U32(0); t->size = U32(1); return 0; }
F(RtlAllocateHandle) { HTab *t = P(HTab, 0); if (!t->base) { u64 n = (u64)t->max * t->size; if (!n || n > 1u << 30 || t->size < 8) return 0; void *m = vg_alloc(0, (n + 0xffff) & ~0xffffull, 3); if (!m) return 0; t->base = (u64)m; t->end = t->base + n; t->uncommit = t->base; }
    u64 *e = t->free_; if (e) t->free_ = (u64 *)*e; else { if (t->uncommit + t->size > t->end) return 0; e = (u64 *)t->uncommit; t->uncommit += t->size; } memset(e, 0, t->size); if (P(u32, 1)) *P(u32, 1) = (u32)(((u64)e - t->base) / t->size); return (u64)e; }
static bool h_valid(HTab *t, u64 e) { return t->base && e >= t->base && e < t->uncommit && !((e - t->base) % t->size) && *(u64 *)e & 1; }
F(RtlFreeHandle) { HTab *t = P(HTab, 0); u64 e = arg(c, 1); if (!h_valid(t, e)) return 0; memset((void *)e, 0, t->size); *(u64 *)e = (u64)t->free_; t->free_ = (u64 *)e; return 1; }
F(RtlIsValidHandle) { return h_valid(P(HTab, 0), arg(c, 1)); }
F(RtlIsValidIndexHandle) { HTab *t = P(HTab, 0); u64 e = t->base + (u64)U32(1) * t->size; if (!h_valid(t, e)) return 0; if (P(u64, 2)) *P(u64, 2) = e; return 1; }
F(RtlDestroyHandleTable) { HTab *t = P(HTab, 0); if (t->base) vg_unalloc((void *)t->base, ((u64)t->max * t->size + 0xffff) & ~0xffffull); t->base = t->uncommit = t->end = 0; t->free_ = NULL; return 0; }

// ======== ntdll: thông tin thanh ghi mở rộng ========
// CONTEXT (0x4D0) rồi CONTEXT_EX { tất cả, phần cũ, XSTATE } mỗi mục { lệch, cỡ }, rồi vùng XSTATE thẳng hàng 64
enum { CTX_SIZE = 0x4D0, XS_FLAG = 0x40, XS_SIZE = 64 + 256 };
F(RtlGetEnabledExtendedFeatures) { return arg(c, 0) & 7; }
static u32 ctx_len(u32 flags) { return flags & XS_FLAG ? CTX_SIZE + 32 + 63 + XS_SIZE + 15 : CTX_SIZE + 32 + 15; }
static bool ctx_flags(u32 f) { return (f & 0x00100000u) && !(f & 0x07EFFF00u & ~0x00100000u); }
F(RtlGetExtendedContextLength) { if (!ctx_flags(U32(0))) return S_PARAM; *P(u32, 1) = ctx_len(U32(0)); return 0; }
F(RtlGetExtendedContextLength2) { return f_RtlGetExtendedContextLength(c); }
F(RtlInitializeExtendedContext) { u64 b = (arg(c, 0) + 15) & ~15ull; u32 f = U32(1); if (!ctx_flags(f)) return S_PARAM; i32 *e = (i32 *)(b + CTX_SIZE); memset(e, 0, 32); wr4((void *)(b + 0x30), f); u64 xs = ((u64)e + 32 + 63) & ~63ull;
    e[0] = e[2] = -CTX_SIZE; e[3] = CTX_SIZE; if (f & XS_FLAG) { e[4] = (i32)(xs - (u64)e); e[5] = XS_SIZE; memset((void *)xs, 0, 64); e[1] = (i32)(xs + XS_SIZE - b); } else { e[4] = 32; e[1] = CTX_SIZE + 32; } *P(u64, 2) = (u64)e; return 0; }
F(RtlInitializeExtendedContext2) { return f_RtlInitializeExtendedContext(c); }
F(RtlLocateLegacyContext) { i32 *e = P(i32, 0); if (P(u32, 1)) *P(u32, 1) = (u32)e[3]; return (u64)e + (u64)(i64)e[2]; }
F(RtlLocateExtendedFeature) { i32 *e = P(i32, 0); u32 id = U32(1); if (id != 2 || (u32)e[5] < XS_SIZE) return 0; if (P(u32, 2)) *P(u32, 2) = 256; return (u64)e + (u64)(i64)e[4] + 64; }
F(RtlLocateExtendedFeature2) { u64 r = f_RtlLocateExtendedFeature(c); if (r && P(u32, 3)) *P(u32, 3) = 256; return r; }
F(RtlGetExtendedFeaturesMask) { i32 *e = P(i32, 0); return e[5] ? *(u64 *)((u64)e + (u64)(i64)e[4]) & ~3ull : 0; }
F(RtlSetExtendedFeaturesMask) { i32 *e = P(i32, 0); if (e[5]) *(u64 *)((u64)e + (u64)(i64)e[4]) = arg(c, 1) & 4; return 0; }
static void ctx_copy(u8 *d, u32 f, const u8 *s) { // các phần mà cờ của cả hai cùng có
    f &= rd4(s + 0x30) | 0x00100000u; if (f & 1) { memcpy(d + 0x38, s + 0x38, 2); memcpy(d + 0x42, s + 0x42, 6); memcpy(d + 0x98, s + 0x98, 8); memcpy(d + 0xF8, s + 0xF8, 8); } if (f & 2) { memcpy(d + 0x78, s + 0x78, 0x20); memcpy(d + 0xA0, s + 0xA0, 0x58); } if (f & 4) memcpy(d + 0x3A, s + 0x3A, 8);
    if (f & 8) { memcpy(d + 0x34, s + 0x34, 4); memcpy(d + 0x100, s + 0x100, 0x200); } if (f & 16) memcpy(d + 0x48, s + 0x48, 0x30); wr4(d + 0x30, rd4(d + 0x30) | f); }
F(RtlCopyContext) { if (!ctx_flags(U32(1))) return S_PARAM; ctx_copy(P(u8, 0), U32(1), P(u8, 2)); return 0; }
F(RtlCopyExtendedContext) { i32 *d = P(i32, 0), *s = P(i32, 2); u32 f = U32(1); if (!ctx_flags(f)) return S_PARAM; ctx_copy((u8 *)d + d[2], f, (u8 *)s + s[2]); if (f & XS_FLAG && d[5] && s[5]) memcpy((u8 *)d + d[4], (u8 *)s + s[4], (size_t)(d[5] < s[5] ? d[5] : s[5])); return 0; }

// ======== ntdll: SID, ACL, mô tả bảo mật ========
static u32 upper_name(const UStr *u, u16 *o) { u32 n = u->len / 2u; if (n > 1024) n = 1024; for (u32 i = 0; i < n; i++) o[i] = upper16(UW(u)[i]); return n * 2; }
static bool hash_of(Cpu *c, const char *alg, const void *d, u32 n, u8 *out, u32 outn) { u16 a[16]; u64 h = 0; if (CALL("bcrypt", "BCryptOpenAlgorithmProvider", (u64)&h, (u64)wide(alg, a, 16), 0, 0)) return false; bool ok = !(u32)CALL("bcrypt", "BCryptHash", h, 0, 0, (u64)d, n, (u64)out, outn); CALL("bcrypt", "BCryptCloseAlgorithmProvider", h, 0); return ok; }
static void sid_make(u8 *s, u32 auth, u32 first, i64 second, const void *sub, u32 n) { s[0] = 1; memset(s + 2, 0, 5); s[7] = (u8)auth; u32 k = 0; wr4(s + 8 + 4 * k++, first); if (second >= 0) wr4(s + 8 + 4 * k++, (u32)second); memcpy(s + 8 + 4 * k, sub, n); s[1] = (u8)(k + n / 4); }
F(RtlCreateServiceSid) { u16 t[1024]; u8 h[20]; u32 *len = P(u32, 2), cap = *len; *len = 32; if (cap < 32 || !P(u8, 1)) return S_SMALL; if (!hash_of(c, "SHA1", t, upper_name(US(0), t), h, 20)) return S_NOTSUP; sid_make(P(u8, 1), 5, 80, -1, h, 20); return 0; }
F(RtlDeriveCapabilitySidsFromName) { u16 t[1024]; u8 h[32]; if (!hash_of(c, "SHA256", t, upper_name(US(0), t), h, 32)) return S_NOTSUP; if (P(u8, 1)) sid_make(P(u8, 1), 5, 32, -1, h, 32); if (P(u8, 2)) sid_make(P(u8, 2), 15, 3, 1024, h, 32); return 0; }
static u32 ace_add(u8 *acl, u32 rev, const u8 *head, u32 hn, const u8 *extra, u32 en, const u8 *sid) { // nối một ACE, tự kiểm chỗ
    if (!sid || sid[0] != 1) return 0xC0000078u; if (!acl || acl[0] < 1 || acl[0] > 4 || rev > 4) return 0xC0000077u; u32 sn = 8 + 4u * sid[1], n = 4 + hn + en + sn, at = 8; for (u32 i = 0; i < rd2(acl + 4); i++) { at += rd2(acl + at + 2); if (at > rd2(acl + 2)) return 0xC0000077u; }
    if (at + n > rd2(acl + 2)) return 0xC0000099u; u8 *a = acl + at; memcpy(a, head, 2); wr2(a + 2, (u16)n); memcpy(a + 4, head + 2, hn); if (en) memcpy(a + 4 + hn, extra, en); memcpy(a + 4 + hn + en, sid, sn); if (rev > acl[0]) acl[0] = (u8)rev; wr2(acl + 4, (u16)(rd2(acl + 4) + 1)); return 0; }
static u32 obj_ace(Cpu *c, u8 type, u32 flags, u32 mask, u64 ot, u64 it, u64 sid) { u8 h[10] = { type, (u8)flags }, ex[32]; u32 en = 0, fl = 0; wr4(h + 2, mask); if (ot) { memcpy(ex, (void *)ot, 16); en = 16; fl |= 1; } if (it) { memcpy(ex + en, (void *)it, 16); en += 16; fl |= 2; } wr4(h + 6, fl); return ace_add(P(u8, 0), U32(1), h, 8, ex, en, (u8 *)sid); }
F(RtlAddAccessAllowedObjectAce) { return obj_ace(c, 5, U32(2), U32(3), arg(c, 4), arg(c, 5), arg(c, 6)); } F(RtlAddAccessDeniedObjectAce) { return obj_ace(c, 6, U32(2), U32(3), arg(c, 4), arg(c, 5), arg(c, 6)); }
F(RtlAddAuditAccessObjectAce) { return obj_ace(c, 7, U32(2) | (U32(7) & 0xff ? 0x40 : 0) | (U32(8) & 0xff ? 0x80 : 0), U32(3), arg(c, 4), arg(c, 5), arg(c, 6)); }
F(RtlAddAuditAccessAceEx) { u8 h[6] = { 2, (u8)(U32(2) | (U32(5) & 0xff ? 0x40 : 0) | (U32(6) & 0xff ? 0x80 : 0)) }; wr4(h + 2, U32(3)); return ace_add(P(u8, 0), U32(1), h, 4, NULL, 0, P(u8, 4)); }
F(RtlAddProcessTrustLabelAce) { u8 h[6] = { (u8)U32(4), (u8)U32(2) }; if (h[0] != 0x14) return S_PARAM; wr4(h + 2, U32(5)); return ace_add(P(u8, 0), U32(1), h, 4, NULL, 0, P(u8, 3)); }
F(RtlDefaultNpAcl) { // quyền mặc định của ống có tên: SYSTEM, quản trị và chủ toàn quyền, còn lại chỉ đọc
    u8 *a = proc_alloc(128, true); if (!a) return S_NOMEM; a[0] = 2; wr2(a + 2, 128); static const struct { u32 mask; u8 auth, sub1; u16 sub2; } e[] = { { 0x1F01FF, 5, 18, 0 }, { 0x1F01FF, 5, 32, 544 }, { 0x1F01FF, 3, 0, 0 }, { 0x120089, 1, 0, 0 }, { 0x120089, 5, 7, 0 } };
    for (int i = 0; i < 5; i++) { u8 s[16], h[6] = { 0 }; u32 s2 = e[i].sub2; sid_make(s, e[i].auth, e[i].sub1, s2 ? (i64)s2 : -1, "", 0); wr4(h + 2, e[i].mask); ace_add(a, 2, h, 4, NULL, 0, s); } *P(u64, 0) = (u64)a; return 0; }
NTS(RtlNewSecurityObject, "advapi32", CreatePrivateObjectSecurity, 6) NTS(RtlNewSecurityObjectEx, "advapi32", CreatePrivateObjectSecurityEx, 8) NTS(RtlNewSecurityObjectWithMultipleInheritance, "advapi32", CreatePrivateObjectSecurityWithMultipleInheritance, 9) NTS(RtlConvertToAutoInheritSecurityObject, "advapi32", ConvertToAutoInheritPrivateObjectSecurity, 6)
static bool sid_in(const u8 *b, u32 n, u32 at) { return at >= 20 && at < n && n - at >= 8 && b[at] == 1 && b[at + 1] <= 15 && n - at >= 8 + 4u * b[at + 1]; }
static bool acl_in(const u8 *b, u32 n, u32 at) { if (at < 20 || at >= n || n - at < 8) return false; const u8 *a = b + at; u32 sz = rd2(a + 2), k = 8; if (a[0] < 1 || a[0] > 4 || sz < 8 || sz > n - at) return false; for (u32 i = 0; i < rd2(a + 4); i++) { if (k + 4 > sz) return false; u32 e = rd2(a + k + 2); if (e < 4 || e & 3 || k + e > sz) return false; k += e; } return true; }
F(RtlValidRelativeSecurityDescriptor) { u8 *b = P(u8, 0); u32 n = U32(1), need = U32(2); if (!b || n < 20 || b[0] != 1 || !(rd2(b + 2) & 0x8000)) return 0; u32 o = rd4(b + 4), g = rd4(b + 8), s = rd4(b + 12), d = rd4(b + 16); if (o ? !sid_in(b, n, o) : need & 1) return 0; if (g ? !sid_in(b, n, g) : need & 2) return 0; if (rd2(b + 2) & 4 && d ? !acl_in(b, n, d) : need & 4 && !(rd2(b + 2) & 4)) return 0; if (rd2(b + 2) & 16 && s ? !acl_in(b, n, s) : need & 8 && !(rd2(b + 2) & 16)) return 0; return 1; }

// ======== ntdll: cổng LPC và ALPC ========
static const struct { u32 bit, size; } alpc_attr[] = { { 0x80000000u, 24 }, { 0x40000000u, 32 }, { 0x20000000u, 32 }, { 0x10000000u, 24 }, { 0x08000000u, 24 }, { 0x04000000u, 8 }, { 0x02000000u, 8 } }; // bảo mật, vùng nhìn, ngữ cảnh, handle, token, trực tiếp, việc thay mặt
static u32 alpc_size(u32 f) { u32 n = 8; for (int i = 0; i < 7; i++) if (f & alpc_attr[i].bit) n += alpc_attr[i].size; return n; }
F(AlpcGetHeaderSize) { return alpc_size(U32(0)); }
F(AlpcInitializeMessageAttribute) { u32 n = alpc_size(U32(0)); if (P(u64, 3)) *P(u64, 3) = n; if (arg(c, 2) < n) return S_SMALL; if (P(u32, 1)) { P(u32, 1)[0] = U32(0); P(u32, 1)[1] = 0; } return 0; }
F(AlpcGetMessageAttribute) { u32 have = *P(u32, 0), want = U32(1), at = 8; for (int i = 0; i < 7; i++) if (have & alpc_attr[i].bit) { if (want == alpc_attr[i].bit) return arg(c, 0) + at; at += alpc_attr[i].size; } return 0; }
// không có máy chủ cổng nào trong engine nên không handle nào là cổng
E1(NtAcceptConnectPort, S_HANDLE) E1(NtAlpcAcceptConnectPort, S_HANDLE) E1(NtAlpcImpersonateClientOfPort, S_HANDLE) E1(NtCompleteConnectPort, S_HANDLE) E1(NtImpersonateClientOfPort, S_HANDLE) E1(NtListenPort, S_HANDLE) E1(NtReadRequestData, S_HANDLE)
E1(NtWriteRequestData, S_HANDLE) E1(NtRegisterThreadTerminatePort, S_HANDLE) E1(NtReplyPort, S_HANDLE) E1(NtReplyWaitReceivePort, S_HANDLE) E1(NtReplyWaitReceivePortEx, S_HANDLE) E1(NtWorkerFactoryWorkerReady, S_HANDLE)

// ======== ntdll: trình gỡ lỗi. Đối tượng gỡ lỗi có thật nhưng không tiến trình nào gắn vào ========
enum { TEB_DBG = 0x16A8, TEB_TXN = 0x17B8 };
F(NtCreateDebugObject) { if (U32(3) & ~1u) return S_PARAM; u64 h = nobj_new(N_DEBUG, NULL, NULL); if (!h) return S_NOMEM; *P(u64, 0) = h; return 0; }
static u32 dbg_h(u64 h) { NObj *n = nobj_get(h, N_DEBUG); if (!n) return S_HANDLE; obj_put(&n->o); return 0; }
F(NtWaitForDebugEvent) { u32 e = dbg_h(arg(c, 0)); if (e) return e; i64 *t = P(i64, 2); if (!t || *t) { u32 ms = !t ? ~0u : *t < 0 ? (u32)(-*t / 10000) : 0; K32("SleepEx", ms, U32(1) & 0xff); } return 0x102; }
F(NtDebugContinue) { u32 e = dbg_h(arg(c, 0)); return e ? e : S_PARAM; } F(NtRemoveProcessDebug) { u32 e = dbg_h(arg(c, 1)); return e ? e : 0xC0000353u; }
F(NtSetInformationDebugObject) { u32 e = dbg_h(arg(c, 0)); return e ? e : U32(1) != 1 ? S_PARAM : U32(3) != 4 ? S_LEN : 0; }
F(DbgUiGetThreadDebugObject) { return *(u64 *)(c->gs + TEB_DBG); } F(DbgUiSetThreadDebugObject) { *(u64 *)(c->gs + TEB_DBG) = arg(c, 0); return 0; }
F(DbgUiContinue) { return dbg_h(*(u64 *)(c->gs + TEB_DBG)) ? S_HANDLE : S_PARAM; } F(DbgUiWaitStateChange) { return NTD("NtWaitForDebugEvent", *(u64 *)(c->gs + TEB_DBG), 1, arg(c, 1), arg(c, 0)); }
F(DbgUiStopDebugging) { return NTD("NtRemoveProcessDebug", arg(c, 0), *(u64 *)(c->gs + TEB_DBG)); } F(DbgUiDebugActiveProcess) { return dbg_h(*(u64 *)(c->gs + TEB_DBG)) ? S_HANDLE : S_NOTSUP; }
F(DbgUiRemoteBreakin) { K32("ExitThread", 0); return 0; } F(DbgUiIssueRemoteBreakin) { return S_NOTSUP; }
F(DbgUiConvertStateChangeStructure) { // DBGUI_WAIT_STATE_CHANGE { trạng thái, tiến trình, luồng, nội dung } -> DEBUG_EVENT
    u32 *s = P(u32, 0); u8 *d = P(u8, 1), *u = (u8 *)s + 24; u32 st = s[0]; memset(d, 0, 176); wr4(d + 4, s[2]); wr4(d + 8, s[4]); static const u8 code[] = { 0, 0, 2, 3, 4, 5, 1, 1, 1, 6, 7 }; if (st < 2 || st > 10) return 0xC0000001u; wr4(d, code[st]);
    if (code[st] == 1) memcpy(d + 16, u, 156); else if (st == 4 || st == 5) wr4(d + 16, rd4(u)); else if (st == 10) memcpy(d + 16, u, 8); else if (st == 2) { memcpy(d + 16, u, 8); memcpy(d + 32, u + 16, 8); } else if (st == 9) { memcpy(d + 16, u, 24); } else return S_NOTSUP; return 0; }

// ======== ntdll: Nt* ========
F(ApiSetQueryApiSetPresence) { char s[200]; ustr_text(US(0), s, sizeof s); *P(u8, 1) = K32("IsApiSetImplemented", (u64)s) & 1; return 0; }
F(ApiSetQueryApiSetPresenceEx) { char s[200]; ustr_text(US(0), s, sizeof s); u8 y = K32("IsApiSetImplemented", (u64)s) & 1; if (P(u8, 1)) *P(u8, 1) = y; if (P(u8, 2)) *P(u8, 2) = y; return 0; }
F(NtAreMappedFilesTheSame) { u16 a[600], b[600]; u32 n = (u32)K32("GetMappedFileNameW", ~0ull, arg(c, 0), (u64)a, 600), m = (u32)K32("GetMappedFileNameW", ~0ull, arg(c, 1), (u64)b, 600); if (!n) n = (u32)K32("K32GetMappedFileNameW", ~0ull, arg(c, 0), (u64)a, 600), m = (u32)K32("K32GetMappedFileNameW", ~0ull, arg(c, 1), (u64)b, 600);
    if (!n || !m) return 0xC0000141u; return n == m && !memcmp(a, b, n * 2) ? 0 : 0xC00000D4u; }
F(NtCompareTokens) { if (!arg(c, 0) || !arg(c, 1)) return S_HANDLE; *P(u8, 2) = 1; return 0; } // mọi token ở đây là của cùng một người
E1(NtCallbackReturn, 0xC0000258u) F(NtCancelSynchronousIoFile) { set_err(c, 0); u64 r = K32("CancelSynchronousIo", arg(c, 0)); u32 s = (u32)nts(c, r); if (P(u64, 2)) { P(u64, 2)[0] = s; P(u64, 2)[1] = 0; } return s; }
SAME(NtContinueEx, "ntdll", NtContinue, 2) E1(NtConvertBetweenAuxiliaryCounterAndPerformanceCounter, S_NOTSUP) E1(NtCreateThread, S_NOTSUP) E1(NtCreateLowBoxToken, S_NOTSUP) E1(NtCreatePagingFile, S_PRIV) E1(NtLoadKey2, S_PRIV) E1(NtReplaceKey, S_PRIV) E1(NtSetIntervalProfile, S_PRIV)
E1(NtSetLdtEntries, S_NOTIMPL) E1(NtAccessCheckAndAuditAlarm, S_PRIV) E1(NtAccessCheckByTypeAndAuditAlarm, S_PRIV) E1(NtCloseObjectAuditAlarm, S_PRIV) E1(NtSetDefaultUILanguage, S_DENIED) E1(NtSetDefaultLocale, S_DENIED) E1(NtTraceControl, S_PARAM)
E1(NtGetNlsSectionPtr, S_NONAME) E1(NtInitializeNlsFiles, S_NOTSUP) E1(NtOpenPrivateNamespace, S_NONAME) E1(NtSetVolumeInformationFile, S_DENIED) NTS(NtImpersonateAnonymousToken, "advapi32", ImpersonateAnonymousToken, 1)
F(NtAllocateReserveObject) { if (U32(2) > 1) return S_PARAM; u64 h = nobj_new(N_RESERVE, NULL, NULL); if (!h) return S_NOMEM; *P(u64, 0) = h; return 0; }
F(NtCreateDirectoryObject) { char s[600]; oa_path(arg(c, 2), s, sizeof s); if (*s && nobj_path(s, NULL, 0)) return 0xC0000035u; u64 h = nobj_new(N_DIR, *s ? s : NULL, NULL); if (!h) return S_NOMEM; *P(u64, 0) = h; return 0; }
F(NtCreateSymbolicLinkObject) { char s[600], t[600]; oa_path(arg(c, 2), s, sizeof s); ustr_text(US(3), t, sizeof t); if (!*t) return S_PARAM; if (*s && nobj_path(s, NULL, 0)) return 0xC0000035u; u64 h = nobj_new(N_LINK, *s ? s : NULL, t); if (!h) return S_NOMEM; *P(u64, 0) = h; return 0; }
F(NtQuerySymbolicLinkObject) { NObj *n = nobj_get(arg(c, 0), N_LINK); if (!n) return S_HANDLE; UStr *u = US(1); u32 k = (u32)a2w(n->target, -1, NULL, 0) * 2, r = 0; if (P(u32, 2)) *P(u32, 2) = k + 2; if (u->max < k) r = S_SMALL; else { u16 *t = malloc(k + 2); a2w(n->target, -1, t, k / 2 + 1); memcpy(UW(u), t, k); free(t); u->len = (u16)k; } obj_put(&n->o); return r; }
F(NtQueryDirectoryObject) { // (handle, bộ đệm, cỡ, một mục, từ đầu, *số thứ tự, *cỡ trả)
    NObj *d = nobj_get(arg(c, 0), N_DIR); u32 *ctx = P(u32, 5), cap = U32(2), n = 0, i = 0, first; if (!d) return S_HANDLE; if (!ctx) { obj_put(&d->o); return S_PARAM; } if (U32(4) & 0xff) *ctx = 0; first = *ctx; char pre[600]; snprintf(pre, sizeof pre, "%s", d->path ? d->path : "?"); size_t pn = strlen(pre);
    struct { char name[200]; int kind; } hit[64]; pthread_mutex_lock(&mu); for (NObj *o = nobjs; o && n < 64; o = o->next) if (o->path && !strncasecmp(o->path, pre, pn) && o->path[pn] == '\\' && !strchr(o->path + pn + 1, '\\') && i++ >= first) { snprintf(hit[n].name, 200, "%s", o->path + pn + 1); hit[n++].kind = o->kind; } pthread_mutex_unlock(&mu); obj_put(&d->o);
    if (!n) return 0x8000001Au; if (U32(3) & 0xff) n = 1; u32 need = 32 * (n + 1); for (u32 k = 0; k < n; k++) need += 2 * ((u32)a2w(hit[k].name, -1, NULL, 0) + 1) + (hit[k].kind == N_DIR ? 20 : 26); if (P(u32, 6)) *P(u32, 6) = need; if (cap < need) return S_SMALL;
    UStr *u = US(1); memset(u, 0, 32ull * (n + 1)); u16 *t = (u16 *)(u + 2 * (n + 1)); for (u32 k = 0; k < n; k++) for (int j = 0; j < 2; j++) { u32 m = (u32)a2w(j ? hit[k].kind == N_DIR ? "Directory" : "SymbolicLink" : hit[k].name, -1, t, 300); u[2 * k + (u32)j] = (UStr){ (u16)(m * 2), (u16)(m * 2 + 2), 0, (u64)t }; t += m + 1; } *ctx += n; return 0; }
F(NtCreateKeyTransacted) { return NTD("NtCreateKey", arg(c, 0), U32(1), arg(c, 2), U32(3), arg(c, 4), U32(5), arg(c, 7)); } SAME(NtOpenKeyTransacted, "ntdll", NtOpenKey, 3) SAME(NtOpenKeyTransactedEx, "ntdll", NtOpenKeyEx, 4)
F(NtCreateMailslotFile) { char s[600]; oa_path(arg(c, 2), s, sizeof s); char *p = s; if (!strncmp(p, "\\??\\", 4)) p += 4; char t[640]; u16 w[640]; snprintf(t, sizeof t, "\\\\.\\%s", p); i64 *to = P(i64, 7); set_err(c, 0); u64 h = K32("CreateMailslotW", (u64)wide(t, w, 640), U32(6), !to || *to == INT64_MIN ? ~0u : (u32)(-*to / 10000), 0); u32 st = h == ~0ull ? status_of(get_err(c)) : 0; if (!st) *P(u64, 0) = h; if (P(u64, 3)) P(u64, 3)[0] = st; return st; }
F(NtFilterToken) { u32 nd = 0, nr = 0, np = 0; u8 *d = P(u8, 2), *p = P(u8, 3), *r = P(u8, 4); if (d) nd = rd4(d); if (p) np = rd4(p); if (r) nr = rd4(r); set_err(c, 0); return nts(c, ADV("CreateRestrictedToken", arg(c, 0), U32(1), nd, d ? (u64)d + 8 : 0, np, p ? (u64)p + 4 : 0, nr, r ? (u64)r + 8 : 0, arg(c, 5))); }
F(NtAdjustGroupsToken) { set_err(c, 0); u64 r = ADV("AdjustTokenGroups", arg(c, 0), U32(1) & 0xff, arg(c, 2), U32(3), arg(c, 4), arg(c, 5)); return r && get_err(c) == 1300 ? 0x107 : nts(c, r); }
F(NtSetInformationToken) { set_err(c, 0); return nts(c, ADV("SetTokenInformation", arg(c, 0), U32(1), arg(c, 2), U32(3))); }
F(NtNotifyChangeDirectoryFile) { if (arg(c, 1) || arg(c, 2)) return S_NOTSUP; u32 got = 0; set_err(c, 0); u64 r = K32("ReadDirectoryChangesW", arg(c, 0), arg(c, 5), U32(6), U32(8) & 0xff, U32(7), (u64)&got, 0, 0); u32 st = (u32)nts(c, r); if (P(u64, 4)) { P(u64, 4)[0] = st; P(u64, 4)[1] = got; } return st; } // chỉ kiểu chờ tại chỗ
F(NtNotifyChangeMultipleKeys) { if (U32(1) > 1) return S_PARAM; return NTD("NtNotifyChangeKey", arg(c, 0), arg(c, 3), arg(c, 4), arg(c, 5), arg(c, 6), U32(7), U32(8) & 0xff, arg(c, 9), U32(10), U32(11) & 0xff); }
E1(NtOpenIoCompletion, S_NONAME) // tạo cổng hoàn tất có tên không được hỗ trợ nên không có tên nào để mở
static u64 open_by(Cpu *c, const char *f) { char s[300]; u16 w[300]; oa_name(arg(c, 2), s, sizeof s); if (!*s) return 0xC0000033u; set_err(c, 0); u64 h = K32(f, U32(1), 0, (u64)wide(s, w, 300)); if (!h) return status_of(get_err(c)); *P(u64, 0) = h; return 0; }
F(NtOpenTimer) { return open_by(c, "OpenWaitableTimerW"); } F(NtOpenJobObject) { return open_by(c, "OpenJobObjectW"); }
// Bố cục đầu của đối tượng chờ trong nt_thread.c: Obj rồi hai con trỏ hàng đợi
typedef struct { Obj o; void *q[2]; bool manual, set; } XEvent; typedef struct { Obj o; void *q[2]; i32 count, max; } XSem; typedef struct { Obj o; void *q[2]; void *owner; u32 depth; bool left; } XMutex; typedef struct { Obj o; void *q[2]; bool manual, set; i64 due; } XTimer;
#define QOBJ(T, type, n) if (U32(1)) return S_CLASS; if (U32(3) != n) return S_LEN; T *x = (T *)handle_get(arg(c, 0), type); if (!x) { x = (T *)handle_get(arg(c, 0), OBJ_ANY); if (!x) return S_HANDLE; obj_put(&x->o); return 0xC0000024u; } u32 *o UNUSED = P(u32, 2); if (P(u32, 4)) *P(u32, 4) = n;
F(NtQueryEvent) { QOBJ(XEvent, OBJ_EVENT, 8) o[0] = !x->manual; o[1] = x->set; obj_put(&x->o); return 0; }
F(NtQuerySemaphore) { QOBJ(XSem, OBJ_SEMAPHORE, 8) o[0] = (u32)x->count; o[1] = (u32)x->max; obj_put(&x->o); return 0; }
F(NtQueryMutant) { QOBJ(XMutex, OBJ_MUTEX, 8) o[0] = 1 - x->depth; o[1] = (x->owner && x->owner == self->obj) | (x->left ? 256u : 0); obj_put(&x->o); return 0; }
F(NtQueryTimer) { QOBJ(XTimer, OBJ_TIMER, 16) struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); i64 left = x->due < 0 ? 0 : (x->due - ((i64)t.tv_sec * 1000000000 + t.tv_nsec)) / 100; wr8(o, (u64)left); o[2] = x->set; o[3] = 0; obj_put(&x->o); return 0; }
F(NtQueryIoCompletion) { if (U32(1)) return S_CLASS; if (U32(3) != 4) return S_LEN; Obj *o = handle_get(arg(c, 0), OBJ_ANY); if (!o) return S_HANDLE; obj_put(o); return S_NOTSUP; }
F(NtQueryMultipleValueKey) { // KEY_VALUE_ENTRY { tên, cỡ, lệch, kiểu }
    u8 *e = P(u8, 1); u32 n = U32(2), at = 0, *len = P(u32, 4), cap = *len, st = 0; for (u32 i = 0; i < n; i++, e += 24) { char s[300]; u16 w[300]; ustr_text((UStr *)rd8(e), s, sizeof s); u32 type = 0, sz = 0; if ((u32)ADV("RegQueryValueExW", arg(c, 0), (u64)wide(s, w, 300), 0, (u64)&type, 0, (u64)&sz)) return S_NONAME;
        at = (at + 7) & ~7u; wr4(e + 8, sz); wr4(e + 12, at); wr4(e + 16, type); if (at + sz > cap) st = S_OVERFLOW; else { u32 k = sz; ADV("RegQueryValueExW", arg(c, 0), (u64)w, 0, 0, arg(c, 3) + at, (u64)&k); } at += sz; } *len = at; if (P(u32, 5)) *P(u32, 5) = at; return st; }
static u64 scatter(Cpu *c, bool wr) { u64 *seg = P(u64, 5); u32 left = U32(6), done = 0, st = 0; i64 off = P(i64, 7) ? *P(i64, 7) : -1; u64 io[2] = { 0 };
    while (left) { u32 n = left < 4096 ? left : 4096; i64 at = off + done; st = (u32)NTD(wr ? "NtWriteFile" : "NtReadFile", arg(c, 0), 0, 0, 0, (u64)io, *seg++, n, off >= 0 ? (u64)&at : 0, arg(c, 8)); if (st) break; done += (u32)io[1]; left -= n; if (io[1] < n) break; }
    if (st == 0xC0000011u && done) st = 0; if (P(u64, 4)) { P(u64, 4)[0] = st; P(u64, 4)[1] = done; } if (!st && arg(c, 1)) NTD("NtSetEvent", arg(c, 1), 0); return st; }
F(NtReadFileScatter) { return scatter(c, false); } F(NtWriteFileGather) { return scatter(c, true); }
F(NtSetEventBoostPriority) { return NTD("NtSetEvent", arg(c, 0), 0); } F(NtSetIoCompletionEx) { return NTD("NtSetIoCompletion", arg(c, 0), arg(c, 2), arg(c, 3), U32(4), arg(c, 5)); }
F(NtSetInformationKey) { if (U32(1) > 5) return S_CLASS; if (!U32(1) && U32(3) != 8) return S_LEN; if (U32(1) && U32(3) != 4) return S_LEN; Obj *o = handle_get(arg(c, 0), OBJ_ANY); if (!o) return S_HANDLE; obj_put(o); return U32(1) == 0 || U32(1) == 5 ? 0 : S_PRIV; }

// ======== ntdll: Ldr* ========
F(LdrAddDllDirectory) { char s[600]; u16 w[600]; ustr_text(US(0), s, sizeof s); set_err(c, 0); u64 k = K32("AddDllDirectory", (u64)wide(s, w, 600)); if (!k) return status_of(get_err(c)); if (P(u64, 1)) *P(u64, 1) = k; return 0; }
NTS(LdrRemoveDllDirectory, "kernel32", RemoveDllDirectory, 1) NTS(LdrSetDefaultDllDirectories, "kernel32", SetDefaultDllDirectories, 1)
F(LdrGetDllFullName) { u16 t[1024]; UStr *u = US(1); u32 n = (u32)K32("GetModuleFileNameW", arg(c, 0), (u64)t, 1024) * 2; if (!n) return 0xC0000135u; u32 k = n < u->max ? n : u->max; memcpy(UW(u), t, k); u->len = (u16)k; if (n + 2 <= u->max) UW(u)[n / 2] = 0; return n > u->max ? S_SMALL : 0; }
F(LdrGetDllPath) { char dir[1100], cwd[700]; Module *m = main_module; snprintf(dir, sizeof dir, "%s", m ? m->path : "C:\\"); char *e = strrchr(dir, '\\'); if (e) *e = 0; cwd_get(cwd, sizeof cwd); char *path = env_dup("PATH"); size_t n = strlen(dir) + strlen(cwd) + (path ? strlen(path) : 0) + 80; char *t = malloc(n); snprintf(t, n, "%s;C:\\Windows\\system32;C:\\Windows\\system;C:\\Windows;%s;%s", dir, cwd, path ? path : ""); *P(u64, 2) = str_heap(t, true); if (P(u64, 3)) *P(u64, 3) = 0; free(t); free(path); return 0; }
F(LdrProcessRelocationBlock) { u64 page = arg(c, 0), d = arg(c, 3); u32 n = U32(1); u16 *r = P(u16, 2); for (; n--; r++) { u64 at = page + (*r & 0xfff); switch (*r >> 12) { case 0: break; case 1: *(u16 *)at = (u16)(*(u16 *)at + (d >> 16)); break; case 2: *(u16 *)at = (u16)(*(u16 *)at + d); break; case 3: *(u32 *)at += (u32)d; break; case 10: *(u64 *)at += d; break; default: return 0; } } return (u64)r; }
F(LdrQueryProcessModuleInformation) { u32 n = 0; for (Module *m = modules; m; m = m->next) n++; u32 need = 8 + 296 * n; if (P(u32, 2)) *P(u32, 2) = need; u8 *o = P(u8, 0); if (!o || U32(1) < need) return S_LEN; memset(o, 0, need); wr4(o, n); u32 i = 0; for (Module *m = modules; m && i < n; m = m->next, i++) { u8 *e = o + 8 + 296 * i; wr8(e + 16, m->base); wr4(e + 24, (u32)m->size); wr2(e + 32, (u16)i); wr2(e + 36, 1); snprintf((char *)e + 40, 256, "%s", m->path); char *b = strrchr((char *)e + 40, '\\'); wr2(e + 38, b ? (u16)(b + 1 - (char *)e - 40) : 0); } return 0; }
static u32 res_dir(Module *m, const u64 *id, u32 level, u8 **out, bool data) { // đi xuống cây tài nguyên: kiểu, tên, ngôn ngữ
    u32 size; u8 *r = pe_dir(m, 2, &size); if (!r) return 0xC0000089u; u32 at = 0; static const u32 miss[] = { 0xC000008Au, 0xC000008Bu, 0xC0000204u };
    for (u32 k = 0; k < level; k++) { if (at + 16 > size) return S_PARAM; u32 n = rd2(r + at + 12) + rd2(r + at + 14), hit = 0; for (u32 i = 0; i < n && at + 24 + 8 * i <= size; i++) { u8 *e = r + at + 16 + 8 * i; u32 nm = rd4(e); bool ok = false; if (nm >> 31) { if (id[k] > 0xffff && (nm & 0x7fffffff) + 2 < size) { u8 *s = r + (nm & 0x7fffffff); u32 l = rd2(s); u16 *q = (u16 *)id[k]; ok = wlen(q) == l; for (u32 j = 0; ok && j < l; j++) ok = upper16(q[j]) == upper16(rd2(s + 2 + 2 * j)); } } else ok = nm == id[k] || (k == 2 && !id[2]); if (ok) { hit = rd4(e + 4); break; } }
        if (!hit) return miss[k > 2 ? 2 : k]; at = hit & 0x7fffffff; if (!(hit >> 31)) { if (data && k == level - 1) break; return S_PARAM; } }
    *out = r + at; return 0; }
F(LdrFindResourceDirectory_U) { Module *m = module_at(arg(c, 0) & ~3ull); u8 *d; if (!m) return S_PARAM; u32 e = res_dir(m, P(u64, 1), U32(2), &d, false); if (!e) *P(u64, 3) = (u64)d; return e; }
F(LdrShutdownThread) { modules_attach(self, 3); return 0; } F(LdrShutdownProcess) { modules_attach(self, 0); return 0; } F(LdrInitializeThunk) { return 0; }
static u16 nls_acp = 65001; static u8 nls_mb = 1, nls_oem = 1; static u8 init_block[0x128] = { 0x28, 1 };
// @data NlsAnsiCodePage &nls_acp
// @data NlsMbCodePageTag &nls_mb
// @data NlsMbOemCodePageTag &nls_oem
// @data LdrSystemDllInitBlock init_block

// ======== ntdll: cửa vào của nhân. Chương trình chỉ lấy địa chỉ; gọi thẳng thì báo lỗi ========
static u64 ki_bad(Cpu *c) { NTD("RtlRaiseStatus", S_NOTSUP); return 0; }
F(KiUserApcDispatcher) { return ki_bad(c); } F(KiUserCallbackDispatcher) { return ki_bad(c); } F(KiUserExceptionDispatcher) { return ki_bad(c); }
F(KiRaiseUserExceptionDispatcher) { u32 e = *(u32 *)(c->gs + 0x2C0); NTD("RtlRaiseStatus", e ? e : S_HANDLE); return 0; }
F(RtlUserThreadStart) { u64 r = guest_call(c, arg(c, 0), 1, (u64[]){ arg(c, 1) }); K32("ExitThread", r); return r; }
SAME(NtdllDefWindowProc_A, "user32", DefWindowProcA, 4) SAME(NtdllDefWindowProc_W, "user32", DefWindowProcW, 4) SAME(NtdllDialogWndProc_A, "user32", DefDlgProcA, 4) SAME(NtdllDialogWndProc_W, "user32", DefDlgProcW, 4)

// ======== ntdll: ngữ cảnh kích hoạt ========
F(RtlActivateActivationContextEx) { set_err(c, 0); return nts(c, K32("ActivateActCtx", arg(c, 2), arg(c, 3))); }
F(RtlActivateActivationContextUnsafeFast) { u64 *f = P(u64, 0); u64 ck = 0; K32("ActivateActCtx", arg(c, 1), (u64)&ck); if (f && f[0] >= 40) f[3] = ck; return arg(c, 0); } F(RtlDeactivateActivationContextUnsafeFast) { u64 *f = P(u64, 0); if (f && f[0] >= 40) K32("DeactivateActCtx", 1, f[3]); return 0; }
E1(RtlCreateActivationContext, S_NOTSUP) E1(RtlFreeActivationContextStack, 0) E1(RtlQueryActivationContextApplicationSettings, 0xC0150008u)
F(RtlQueryInformationActivationContext) { set_err(c, 0); u32 e = K32("QueryActCtxW", U32(0), arg(c, 1), arg(c, 2), U32(3), arg(c, 4), arg(c, 5), arg(c, 6)) ? 0 : get_err(c); return !e ? 0 : e == 122 ? S_SMALL : status_of(e); }
F(RtlQueryInformationActiveActivationContext) { set_err(c, 0); u32 e = K32("QueryActCtxW", 4, 0, 0, U32(0), arg(c, 1), arg(c, 2), arg(c, 3)) ? 0 : get_err(c); return !e ? 0 : status_of(e); }

// ======== ntdll: chữ, mạng, bảng mã ========
SAME(VerSetConditionMask, "kernel32", VerSetConditionMask, 3) SAME(RtlEncodeSystemPointer, "kernel32", EncodeSystemPointer, 1) SAME(RtlDecodeSystemPointer, "kernel32", DecodeSystemPointer, 1)
SAME(RtlSetSearchPathMode, "kernel32", SetSearchPathMode, 1) SAME(RtlQueryRegistryValuesEx, "ntdll", RtlQueryRegistryValues, 5) SAME(RtlInterlockedPushListSList, "kernel32", InterlockedPushListSList, 4) SAME(RtlEnumerateGenericTableWithoutSplayingAvl, "ntdll", RtlEnumerateGenericTableWithoutSplaying, 2)
F(RtlIdnToNameprepUnicode) { i32 k = (i32)K32("IdnToNameprepUnicode", U32(0), arg(c, 1), U32(2), arg(c, 3), *P(u32, 4)); if (k <= 0) return get_err(c) == 122 ? S_SMALL : 0xC0000716u; *P(u32, 4) = (u32)k; return 0; }
F(vDbgPrintEx) { char t[1024]; u64 va = arg(c, 3); CALL("crt", "_vsnprintf", (u64)t, sizeof t - 1, arg(c, 2), va); t[sizeof t - 1] = 0; K32("OutputDebugStringA", (u64)t); return 0; }
F(vDbgPrintExWithPrefix) { char t[1200]; size_t n = P(char, 0) ? (size_t)snprintf(t, 160, "%.150s", P(char, 0)) : 0; CALL("crt", "_vsnprintf", (u64)(t + n), 1000, arg(c, 3), arg(c, 4)); t[n + 1000] = 0; K32("OutputDebugStringA", (u64)t); return 0; }
F(RtlAssert) { char t[900]; snprintf(t, sizeof t, "Assertion failed: %.300s, file %.300s, line %u. %.200s\n", P(char, 0), P(char, 1), U32(2), P(char, 3) ? P(char, 3) : ""); K32("OutputDebugStringA", (u64)t); return 0; }
E1(WinSqmEndSession, 0) E1(WinSqmIncrementDWORD, 0) E1(WinSqmIsOptedIn, 0) E1(WinSqmSetDWORD, 0) E1(WinSqmSetIfMaxDWORD, 0) E1(WinSqmStartSession, 0) // chương trình góp ý khách hàng: chưa tham gia
static u64 ip4_out(Cpu *c, bool w) { u8 *a = P(u8, 0); u32 *n = P(u32, 3); char t[32]; if (!a || !n || (!arg(c, 2) && *n)) return S_PARAM; int k = snprintf(t, sizeof t, "%u.%u.%u.%u", a[0], a[1], a[2], a[3]); u32 p = U32(1) & 0xffff; if (p) snprintf(t + k, 8, ":%u", (p >> 8 | p << 8) & 0xffff); u32 need = str_put(arg(c, 2), *n, t, w); bool ok = need <= *n; *n = need; return ok ? 0 : S_PARAM; }
F(RtlIpv4AddressToStringExA) { return ip4_out(c, false); } F(RtlIpv4AddressToStringExW) { return ip4_out(c, true); }
static u64 ip6_out(Cpu *c, bool w) { char t[128], b[80] = ""; u32 *n = P(u32, 4), sc = U32(1), p = U32(2) & 0xffff; if (!P(u8, 0) || !n || (!arg(c, 3) && *n)) return S_PARAM; NTD("RtlIpv6AddressToStringA", arg(c, 0), (u64)b); int k = snprintf(t, sizeof t, "%s%s", p ? "[" : "", b); if (sc) k += snprintf(t + k, 16, "%%%u", sc); if (p) snprintf(t + k, 16, "]:%u", (p >> 8 | p << 8) & 0xffff); u32 need = str_put(arg(c, 3), *n, t, w); bool ok = need <= *n; *n = need; return ok ? 0 : S_PARAM; }
F(RtlIpv6AddressToStringExA) { return ip6_out(c, false); } F(RtlIpv6AddressToStringExW) { return ip6_out(c, true); }
static bool port_in(const char *s, u16 *o) { char *e; if (!*s) return false; unsigned long v = strtoul(s, &e, s[0] == '0' ? s[1] == 'x' || s[1] == 'X' ? 16 : 8 : 10); if (*e || v > 65535) return false; *o = (u16)(v >> 8 | v << 8); return true; }
static u64 ip4_in(Cpu *c, bool w) { SARG(s, 0, 80); u16 port = 0; u64 end = 0; u32 ad = 0; if (!s || !P(u32, 2) || !P(u16, 3)) return S_PARAM; char *q = strchr(s, ':'); if (q) { *q = 0; if (!port_in(q + 1, &port)) return S_PARAM; } if ((u32)NTD("RtlIpv4StringToAddressA", (u64)s, U32(1) & 0xff, (u64)&end, (u64)&ad) || *(char *)end) return S_PARAM; *P(u32, 2) = ad; *P(u16, 3) = port; return 0; }
F(RtlIpv4StringToAddressExA) { return ip4_in(c, false); } F(RtlIpv4StringToAddressExW) { return ip4_in(c, true); }
static u64 ip6_in(Cpu *c, bool w) { SARG(s, 0, 120); u16 port = 0; u32 scope = 0; u64 end = 0; u8 ad[16]; if (!s || !P(u8, 1) || !P(u32, 2) || !P(u16, 3)) return S_PARAM; if (*s == '[') { char *q = strchr(++s, ']'); if (!q) return S_PARAM; *q = 0; if (q[1] == ':') { if (!port_in(q + 2, &port)) return S_PARAM; } else if (q[1]) return S_PARAM; }
    char *z = strchr(s, '%'), *e; if (z) { *z = 0; scope = (u32)strtoul(z + 1, &e, 10); if (*e || !z[1]) return S_PARAM; } if ((u32)NTD("RtlIpv6StringToAddressA", (u64)s, (u64)&end, (u64)ad) || *(char *)end) return S_PARAM; memcpy(P(u8, 1), ad, 16); *P(u32, 2) = scope; *P(u16, 3) = port; return 0; }
F(RtlIpv6StringToAddressExA) { return ip6_in(c, false); } F(RtlIpv6StringToAddressExW) { return ip6_in(c, true); }
F(RtlIsNameLegalDOS8Dot3) { char s[600]; ustr_text(US(0), s, sizeof s); bool sp = strchr(s, ' ') != NULL; if (P(u8, 2)) *P(u8, 2) = sp; if (!strcmp(s, ".") || !strcmp(s, "..")) return 1; char *d = strchr(s, '.'); size_t b = d ? (size_t)(d - s) : strlen(s), x = d ? strlen(d + 1) : 0; if (!b || b > 8 || x > 3 || (d && (strchr(d + 1, '.') || !x)) || strpbrk(s, "\"*+,/:;<=>?[\\]|")) return 0; if (b && s[b - 1] == ' ') return 0; for (char *p = s; *p; p++) if ((u8)*p < 32) return 0;
    UStr *o = US(1); if (o && o->buf && strlen(s) <= o->max) { for (u32 i = 0; s[i]; i++) ((u8 *)o->buf)[i] = s[i] >= 'a' && s[i] <= 'z' ? (u8)(s[i] - 32) : (u8)s[i]; o->len = (u16)strlen(s); } return 1; }
F(RtlInitCodePageTable) { u16 *t = P(u16, 0); u8 *o = P(u8, 1); if (!t || !o) return 0; memset(o, 0, 64); wr2(o, t[1]); wr2(o + 2, t[2]); wr2(o + 4, t[3]); wr2(o + 6, t[4]); wr2(o + 8, t[5]); wr2(o + 10, t[6]); memcpy(o + 14, t + 7, 12); u16 *body = t + t[0]; wr8(o + 32, (u64)(body + 1)); wr8(o + 40, (u64)(body + 1 + body[0])); u16 *g = body + 1 + 256; wr2(o + 12, 0); if (*g) g += 257; else g++; if (*g) { wr2(o + 12, 1); wr8(o + 48, (u64)(g + 1)); } wr8(o + 40, (u64)(body + body[0] + 1)); return 0; }
F(RtlInitNlsTables) { u64 save[2] = { c->r[RCX], c->r[RDX] }; u64 t = arg(c, 3), oem = save[1], cs = arg(c, 2); c->r[RDX] = t; f_RtlInitCodePageTable(c); c->r[RCX] = oem; c->r[RDX] = t + 64; f_RtlInitCodePageTable(c); c->r[RCX] = save[0]; c->r[RDX] = save[1]; if (cs) { wr8((void *)(t + 128), cs + 4); wr8((void *)(t + 136), cs + 4 + 2ull * *(u16 *)(cs + 2)); } return 0; }
E1(RtlResetRtlTranslations, 0)
F(RtlCustomCPToUnicodeN) { u32 cp = rd2(P(u8, 0)), n = (u32)K32("MultiByteToWideChar", cp, 0, arg(c, 4), U32(5), 0, 0); u16 *t = malloc(n * 2ull + 2); if (!t) return S_NOMEM; K32("MultiByteToWideChar", cp, 0, arg(c, 4), U32(5), (u64)t, n); u32 k = n * 2 < U32(2) ? n * 2 : U32(2); memcpy(P(void, 1), t, k); free(t); if (P(u32, 3)) *P(u32, 3) = k; return 0; }
static u64 to_cp(Cpu *c, bool up) { u32 cp = rd2(P(u8, 0)), m = U32(5) / 2; u16 *s = malloc(m * 2ull + 2); if (!s) return S_NOMEM; for (u32 i = 0; i < m; i++) s[i] = up ? upper16(P(u16, 4)[i]) : P(u16, 4)[i]; u32 n = (u32)K32("WideCharToMultiByte", cp, 0, (u64)s, m, 0, 0, 0, 0); u8 *t = malloc(n + 1ull); K32("WideCharToMultiByte", cp, 0, (u64)s, m, (u64)t, n, 0, 0); u32 k = n < U32(2) ? n : U32(2); memcpy(P(void, 1), t, k); free(t); free(s); if (P(u32, 3)) *P(u32, 3) = k; return 0; }
F(RtlUnicodeToCustomCPN) { return to_cp(c, false); } F(RtlUpcaseUnicodeToCustomCPN) { return to_cp(c, true); }
F(RtlConvertDeviceFamilyInfoToString) { const char *a = "Windows.Desktop", *b = "Unknown"; u32 *n = P(u32, 0), *m = P(u32, 1); u32 x = str_put(arg(c, 2), *n / 2, a, true) * 2, y = str_put(arg(c, 3), *m / 2, b, true) * 2; bool ok = x <= *n && y <= *m; *n = x; *m = y; return ok ? 0 : S_SMALL; }
F(RtlGetFullPathName_UEx) { u64 part = 0; u32 n = (u32)K32("GetFullPathNameW", arg(c, 0), U32(1) / 2, arg(c, 2), (u64)&part); if (P(u64, 3)) *P(u64, 3) = part; if (P(u32, 4)) *P(u32, 4) = n * 2; return n ? 0 : 0xC0000033u; }
E1(RtlGetLongestNtPathLength, 269) E1(RtlGetLocaleFileMappingAddress, S_NOTSUP) E1(RtlIsEcCode, 0) E1(RtlQueryProcessPlaceholderCompatibilityMode, 1) E1(RtlpQueryDefaultUILanguage, S_NOTSUP)
F(RtlDecompressFragment) { u32 off = U32(5), n = U32(2) + off, got = 0; if (n < off || n > 1u << 28) return S_PARAM; u8 *t = malloc(n + 1ull); if (!t) return S_NOMEM; u32 st = (u32)NTD("RtlDecompressBuffer", U32(0), (u64)t, n, arg(c, 3), U32(4), (u64)&got); u32 k = got > off ? got - off : 0; if (k > U32(2)) k = U32(2); if (!st) memcpy(P(void, 1), t + off, k); free(t); if (P(u32, 6)) *P(u32, 6) = st ? 0 : k; return st; }
F(RtlFindMessage) { // RT_MESSAGETABLE = 11
    Module *m = module_at(arg(c, 0) & ~3ull); u8 *d; if (!m) return S_PARAM; u64 id[3] = { U32(1), 1, U32(2) }; u32 e = res_dir(m, id, 3, &d, true); if (e && id[2]) { id[2] = 0; e = res_dir(m, id, 3, &d, true); } if (e) return e; u32 rva = rd4(d), size = rd4(d + 4), want = U32(3); if (rva >= m->size || size > m->size - rva || size < 4) return 0xC0000109u;
    u8 *b = (u8 *)m->base + rva; u32 n = rd4(b); for (u32 i = 0; i < n && 16 + 12ull * i <= size; i++) { u32 lo = rd4(b + 4 + 12 * i), hi = rd4(b + 8 + 12 * i), at = rd4(b + 12 + 12 * i); if (want < lo || want > hi) continue; for (u32 k = lo; k < want && at + 4 <= size; k++) { u32 l = rd2(b + at); if (!l) return 0xC0000109u; at += l; } if (at + 4 > size) break; *P(u64, 4) = (u64)(b + at); return 0; } return 0xC0000109u; }
static u64 fmt_msg(Cpu *c, bool ex) { (void)ex; u32 f = 0x400 | (U32(1) & 0xff) | (U32(2) & 0xff ? 0x200 : 0) | (U32(4) & 0xff ? 0x2000 : 0); set_err(c, 0); u32 cap = U32(7), n; if (U32(3) & 0xff) return S_NOTSUP; n = (u32)K32("FormatMessageW", f, arg(c, 0), 0, 0, arg(c, 6), cap / 2, arg(c, 5)); if (!n) return get_err(c) == 122 ? S_OVERFLOW : status_of(get_err(c)); if (P(u32, 8)) *P(u32, 8) = (n + 1) * 2; return 0; }
F(RtlFormatMessage) { return fmt_msg(c, false); } F(RtlFormatMessageEx) { return fmt_msg(c, true); }

// ======== ntdll: tiến trình ========
F(RtlGetCurrentTransaction) { return *(u64 *)(c->gs + TEB_TXN); } F(RtlSetCurrentTransaction) { *(u64 *)(c->gs + TEB_TXN) = arg(c, 0); return 1; }
F(RtlSetCurrentEnvironment) { if (P(u64, 1)) *P(u64, 1) = K32("GetEnvironmentStringsW", 0); K32("SetEnvironmentStringsW", arg(c, 0)); return 0; }
F(RtlLookupFunctionTable) { Module *m = module_at(arg(c, 0)); u32 n = 0; void *p = m ? pe_dir(m, 3, &n) : NULL; *P(u64, 1) = m ? m->base : 0; *P(u32, 2) = p ? n : 0; return (u64)p; }
F(RtlVirtualUnwind2) { // (loại, gốc, rip, hàm, ngữ cảnh, *khung máy, **dữ liệu, *khung, con trỏ, *thấp, *cao, **xử lý, cờ)
    u64 hd = 0, est = 0; u64 h = NTD("RtlVirtualUnwind", U32(0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), P(u64, 6) ? arg(c, 6) : (u64)&hd, P(u64, 7) ? arg(c, 7) : (u64)&est, arg(c, 8)); if (P(u8, 5)) *P(u8, 5) = 0; if (P(u64, 11)) *P(u64, 11) = h; return 0; }
static void params_fix(u8 *p, i64 d) { static const u16 at[] = { 0x40, 0x58, 0x68, 0x78, 0xB8, 0xC8, 0xD8, 0xE8 }; for (int i = 0; i < 8; i++) if (rd8(p + at[i])) wr8(p + at[i], rd8(p + at[i]) + (u64)d); }
F(RtlNormalizeProcessParams) { u8 *p = P(u8, 0); if (p && !(rd4(p + 8) & 1)) { params_fix(p, (i64)(u64)p); wr4(p + 8, rd4(p + 8) | 1); } return (u64)p; }
F(RtlDeNormalizeProcessParams) { u8 *p = P(u8, 0); if (p && rd4(p + 8) & 1) { params_fix(p, -(i64)(u64)p); wr4(p + 8, rd4(p + 8) & ~1u); } return (u64)p; }
static u64 params_new(Cpu *c, u32 flags) { // (*ra, ảnh, đường DLL, thư mục, dòng lệnh, môi trường, tên cửa sổ, desktop, vỏ, dữ liệu)
    enum { HEAD = 0x440 }; static const u16 at[] = { 0x60, 0x50, 0x38, 0x70, 0, 0xB0, 0xC0, 0xD0, 0xE0 }; u8 *peb = (u8 *)*(u64 *)(c->gs + TEB_PEB), *cur = (u8 *)rd8(peb + 0x20); u32 n = HEAD; UStr *s[9]; for (int i = 0; i < 9; i++) { s[i] = i == 4 ? NULL : US(i + 1); if (!s[i] && cur && (i == 1 || i == 2)) s[i] = (UStr *)(cur + at[i]); if (i == 3 && !s[i]) s[i] = s[0]; if (s[i]) n += (s[i]->max > s[i]->len ? s[i]->max : s[i]->len + 2u) + 8; else n += 8; }
    n += 528; u16 *env = P(u16, 5); u32 en = 0; if (!env && cur) env = (u16 *)rd8(cur + 0x80); if (env) { while (env[en] || env[en + 1]) en++; en = (en + 2) * 2; } u8 *p = proc_alloc(n + en + 16ull, true); if (!p) return S_NOMEM; wr4(p, n); wr4(p + 4, n); u32 k = HEAD;
    for (int i = 0; i < 9; i++) { if (i == 4) continue; u32 l = s[i] ? s[i]->len : 0, mx = i == 2 ? 520 : l + 2; if (s[i] && s[i]->buf) memcpy(p + k, UW(s[i]), l); wr2(p + at[i], (u16)l); wr2(p + at[i] + 2, (u16)mx); wr8(p + at[i] + 8, (u64)k); k = (k + mx + 7) & ~7u; }
    if (en) { memcpy(p + n, env, en); wr8(p + 0x80, (u64)(p + n)); wr8(p + 0x3F0, en); } if (cur) memcpy(p + 0x20, cur + 0x20, 24); if (flags & 1) { params_fix(p, (i64)(u64)p); wr4(p + 8, 1); } *P(u64, 0) = (u64)p; return 0; }
F(RtlCreateProcessParameters) { return params_new(c, 0); } F(RtlCreateProcessParametersEx) { return params_new(c, U32(10)); } F(RtlDestroyProcessParameters) { proc_free(P(void, 0)); return 0; }
F(RtlCreateUserProcess) { // (ảnh, thuộc tính, tham số, ..., mẹ, thừa kế, gỡ lỗi, lỗi, *thông tin): luôn mở ở trạng thái chờ
    u8 *p = P(u8, 2), *o = P(u8, 9); char img[1100], line[4100], dir[700]; u16 *wi = malloc(12000), *wl = wi + 1200, *wd = wi + 5400; if (!wi) return S_NOMEM; ustr_text(US(0), img, sizeof img); bool nm = rd4(p + 8) & 1; UStr l = *(UStr *)(void *)(p + 0x70), d = *(UStr *)(void *)(p + 0x38); if (!nm) { l.buf += (u64)p; d.buf += (u64)p; } ustr_text(&l, line, sizeof line); ustr_text(&d, dir, sizeof dir);
    u64 si[13] = { 104 }, pi[3] = { 0 }; set_err(c, 0); u64 ok = K32("CreateProcessW", (u64)wide(!strncmp(img, "\\??\\", 4) ? img + 4 : img, wi, 1200), (u64)wide(line, wl, 4100), 0, 0, U32(6) & 0xff, 0x404, rd8(p + 0x80), *dir ? (u64)wide(dir, wd, 600) : 0, (u64)si, (u64)pi); u32 e = get_err(c); free(wi); if (!ok) return status_of(e);
    memset(o, 0, 0x68); wr4(o, 0x68); wr8(o + 8, pi[0]); wr8(o + 16, pi[1]); wr8(o + 24, (u32)pi[2]); wr8(o + 32, pi[2] >> 32); NTD("NtQueryInformationProcess", pi[0], 37, (u64)(o + 40), 64, 0); return 0; }
F(RtlCreateQueryDebugBuffer) { u32 n = U32(0) < 0x100000 ? 0x100000 : U32(0); u8 *b = vg_alloc(0, n, 3); if (!b) return 0; wr8(b + 32, (u64)b); wr8(b + 104, 208); wr8(b + 112, n); return (u64)b; } F(RtlDestroyQueryDebugBuffer) { u8 *b = P(u8, 0); if (b) vg_unalloc(b, rd8(b + 112)); return 0; }
F(RtlQueryProcessDebugInformation) { u8 *b = P(u8, 2); u32 f = U32(1); if (arg(c, 0) != *(u32 *)(c->gs + TEB_PID)) return S_NOTSUP; wr4(b + 48, U32(0)); wr4(b + 64, f); u32 got = 0, st = 0; if (f & 1) { st = (u32)NTD("LdrQueryProcessModuleInformation", (u64)(b + 208), (u32)rd8(b + 112) - 208, (u64)&got); if (!st) { wr8(b + 96, (u64)(b + 208)); wr8(b + 104, 208 + got); } } return st ? st : f & ~1u ? S_NOTSUP : 0; }
F(RtlQueryProcessHeapInformation) { return S_NOTSUP; } E1(RtlDumpResource, 0) E1(RtlProcessFlsData, 0) E1(RtlSetUserFlagsHeap, 0) E1(RtlSetUserValueHeap, 0)
static u8 user_pfn[3][0x140]; static u32 user_pfn_n[3]; // user32 đưa bảng thủ tục cửa sổ cho ntdll giữ hộ
F(RtlInitializeNtUserPfn) { if (user_pfn_n[0]) return S_PARAM; for (int i = 0; i < 3; i++) { u64 n = arg(c, 2 * i + 1); if (n > sizeof user_pfn[0]) return S_PARAM; } for (int i = 0; i < 3; i++) { memcpy(user_pfn[i], P(void, 2 * i), arg(c, 2 * i + 1)); user_pfn_n[i] = U32(2 * i + 1) | 1; } return 0; }
F(RtlRetrieveNtUserPfn) { if (!user_pfn_n[0]) return S_PARAM; for (int i = 0; i < 3; i++) *P(u64, i) = (u64)user_pfn[i]; return 0; } F(RtlResetNtUserPfn) { if (!user_pfn_n[0]) return S_PARAM; memset(user_pfn_n, 0, sizeof user_pfn_n); return 0; }

// ======== ntdll: WOW64 nhìn từ tiến trình 64 bit ========
NTS(RtlWow64GetThreadContext, "kernel32", Wow64GetThreadContext, 2) NTS(RtlWow64SetThreadContext, "kernel32", Wow64SetThreadContext, 2) F(RtlWow64SuspendThread) { set_err(c, 0); u32 n = (u32)K32("Wow64SuspendThread", arg(c, 0)); if (n == ~0u) return status_of(get_err(c)); if (P(u32, 1)) *P(u32, 1) = n; return 0; }
F(RtlWow64GetThreadSelectorEntry) { if (U32(2) < 12) return S_LEN; u32 *p = P(u32, 1); if (P(u32, 3)) *P(u32, 3) = 12; set_err(c, 0); return nts(c, K32("Wow64GetThreadSelectorEntry", arg(c, 0), p[0], (u64)(p + 1))); }
E1(RtlOpenCrossProcessEmulatorWorkConnection, 0) E1(RtlWow64GetCpuAreaInfo, S_PARAM) E1(RtlWow64GetCurrentCpuArea, S_NOTSUP) E1(RtlWow64GetSharedInfoProcess, S_NOTSUP) E1(RtlWow64PopAllCrossProcessWorkFromWorkList, 0) E1(RtlWow64PopCrossProcessWorkFromFreeList, 0)
E1(RtlWow64PushCrossProcessWorkOntoFreeList, 0) E1(RtlWow64PushCrossProcessWorkOntoWorkList, 0) E1(RtlWow64RequestCrossProcessHeavyFlush, 0)

// ======== ntdll: RtlpNt* registry ========
F(RtlpNtCreateKey) { return NTD("NtCreateKey", arg(c, 0), U32(1), arg(c, 2), 0, 0, 0, arg(c, 5)); } F(RtlpNtOpenKey) { return NTD("NtOpenKey", arg(c, 0), U32(1), arg(c, 2)); } SAME(RtlpNtMakeTemporaryKey, "ntdll", NtDeleteKey, 1)
F(RtlpNtEnumerateSubKey) { UStr *u = US(1); u8 b[1100]; u32 got = 0; u32 st = (u32)NTD("NtEnumerateKey", arg(c, 0), U32(2), 0, (u64)b, sizeof b, (u64)&got); if (st) return st; u32 n = rd4(b + 12); if (n > u->max) return S_OVERFLOW; memcpy(UW(u), b + 16, n); u->len = (u16)n; return 0; }
F(RtlpNtQueryValueKey) { u16 z = 0; u32 type = 0, *n = P(u32, 3), k = n ? *n : 0; u32 e = (u32)ADV("RegQueryValueExW", arg(c, 0), (u64)&z, 0, (u64)&type, arg(c, 2), (u64)&k); if (P(u32, 1)) *P(u32, 1) = type; if (n) *n = k; return !e ? 0 : e == 234 ? S_OVERFLOW : status_of(e); }
F(RtlpNtSetValueKey) { u16 z = 0; u32 e = (u32)ADV("RegSetValueExW", arg(c, 0), (u64)&z, 0, U32(1), arg(c, 2), U32(3)); return e ? status_of(e) : 0; }
F(EtwRegisterTraceGuidsA) { *P(u64, 7) = (u64)real100(); return 0; } // không phiên theo dõi nào bật: đăng ký xong, hàm báo không bao giờ được gọi
// ==== bảng ====
static const Api api_n2_ntdll[] = {
    { "kernel32", "BaseThreadInitThunk", f_BaseThreadInitThunk, NULL }, { "kernel32", "BaseGetNamedObjectDirectory", f_BaseGetNamedObjectDirectory, NULL },
    { "kernel32", "BaseFlushAppcompatCache", f_BaseFlushAppcompatCache, NULL }, { "kernel32", "CloseProfileUserMapping", f_CloseProfileUserMapping, NULL }, { "kernel32", "OpenProfileUserMapping", f_OpenProfileUserMapping, NULL },
    { "kernel32", "CmdBatNotification", f_CmdBatNotification, NULL }, { "kernel32", "CommConfigDialogA", f_CommConfigDialogA, NULL }, { "kernel32", "CommConfigDialogW", f_CommConfigDialogW, NULL },
    { "kernel32", "GetDefaultCommConfigA", f_GetDefaultCommConfigA, NULL }, { "kernel32", "GetDefaultCommConfigW", f_GetDefaultCommConfigW, NULL }, { "kernel32", "SetDefaultCommConfigA", f_SetDefaultCommConfigA, NULL },
    { "kernel32", "SetDefaultCommConfigW", f_SetDefaultCommConfigW, NULL }, { "kernel32", "CreateTapePartition", f_CreateTapePartition, NULL }, { "kernel32", "EraseTape", f_EraseTape, NULL },
    { "kernel32", "GetTapeParameters", f_GetTapeParameters, NULL }, { "kernel32", "GetTapePosition", f_GetTapePosition, NULL }, { "kernel32", "GetTapeStatus", f_GetTapeStatus, NULL },
    { "kernel32", "PrepareTape", f_PrepareTape, NULL }, { "kernel32", "SetTapeParameters", f_SetTapeParameters, NULL }, { "kernel32", "SetTapePosition", f_SetTapePosition, NULL },
    { "kernel32", "WriteTapemark", f_WriteTapemark, NULL }, { "kernel32", "CreateUmsCompletionList", f_CreateUmsCompletionList, NULL }, { "kernel32", "CreateUmsThreadContext", f_CreateUmsThreadContext, NULL },
    { "kernel32", "DeleteUmsCompletionList", f_DeleteUmsCompletionList, NULL }, { "kernel32", "DeleteUmsThreadContext", f_DeleteUmsThreadContext, NULL },
    { "kernel32", "DequeueUmsCompletionListItems", f_DequeueUmsCompletionListItems, NULL }, { "kernel32", "EnterUmsSchedulingMode", f_EnterUmsSchedulingMode, NULL }, { "kernel32", "ExecuteUmsThread", f_ExecuteUmsThread, NULL },
    { "kernel32", "GetCurrentUmsThread", f_GetCurrentUmsThread, NULL }, { "kernel32", "GetNextUmsListItem", f_GetNextUmsListItem, NULL }, { "kernel32", "GetUmsCompletionListEvent", f_GetUmsCompletionListEvent, NULL },
    { "kernel32", "QueryUmsThreadInformation", f_QueryUmsThreadInformation, NULL }, { "kernel32", "SetUmsThreadInformation", f_SetUmsThreadInformation, NULL }, { "kernel32", "UmsThreadYield", f_UmsThreadYield, NULL },
    { "kernel32", "CtrlRoutine", f_CtrlRoutine, NULL }, { "kernel32", "DelayLoadFailureHook", f_DelayLoadFailureHook, NULL }, { "kernel32", "ExpungeConsoleCommandHistoryW", f_ExpungeConsoleCommandHistoryW, NULL },
    { "kernel32", "GetConsoleAliasExesLengthW", f_GetConsoleAliasExesLengthW, NULL }, { "kernel32", "GetConsoleCommandHistoryLengthW", f_GetConsoleCommandHistoryLengthW, NULL },
    { "kernel32", "GetConsoleCommandHistoryA", f_GetConsoleCommandHistoryA, NULL }, { "kernel32", "GetConsoleCommandHistoryW", f_GetConsoleCommandHistoryW, NULL },
    { "kernel32", "GetConsoleInputExeNameA", f_GetConsoleInputExeNameA, NULL }, { "kernel32", "GetConsoleInputExeNameW", f_GetConsoleInputExeNameW, NULL },
    { "kernel32", "SetConsoleInputExeNameA", f_SetConsoleInputExeNameA, NULL }, { "kernel32", "SetConsoleInputExeNameW", f_SetConsoleInputExeNameW, NULL }, { "kernel32", "OpenConsoleW", f_OpenConsoleW, NULL },
    { "kernel32", "GetDiskSpaceInformationA", f_GetDiskSpaceInformationA, NULL }, { "kernel32", "GetThreadSelectorEntry", f_GetThreadSelectorEntry, NULL },
    { "kernel32", "Wow64GetThreadSelectorEntry", f_Wow64GetThreadSelectorEntry, NULL }, { "kernel32", "LoadAppInitDlls", f_LoadAppInitDlls, NULL }, { "kernel32", "RegisterWaitForInputIdle", f_RegisterWaitForInputIdle, NULL },
    { "kernel32", "RequestDeviceWakeup", f_RequestDeviceWakeup, NULL }, { "kernel32", "RequestWakeupLatency", f_RequestWakeupLatency, NULL }, { "kernel32", "SetSystemPowerState", f_SetSystemPowerState, NULL },
    { "kernel32", "SetCPGlobal", f_SetCPGlobal, NULL }, { "kernel32", "SetCachedSigningLevel", f_SetCachedSigningLevel, NULL }, { "kernel32", "SetUserGeoName", f_SetUserGeoName, NULL },
    { "kernel32", "Wow64EnableWow64FsRedirection", f_Wow64EnableWow64FsRedirection, NULL }, { "kernel32", "AllocateUserPhysicalPagesNuma", f_AllocateUserPhysicalPagesNuma, NULL },
    { "kernel32", "PackageIdFromFullName", f_PackageIdFromFullName, NULL }, { "kernel32", "PackageFullNameFromId", f_PackageFullNameFromId, NULL }, { "ntdll", "TpAllocWork", f_TpAllocWork, NULL },
    { "ntdll", "TpAllocTimer", f_TpAllocTimer, NULL }, { "ntdll", "TpAllocWait", f_TpAllocWait, NULL }, { "ntdll", "TpAllocIoCompletion", f_TpAllocIoCompletion, NULL }, { "ntdll", "TpAllocPool", f_TpAllocPool, NULL },
    { "ntdll", "TpAllocCleanupGroup", f_TpAllocCleanupGroup, NULL }, { "ntdll", "TpPostWork", f_TpPostWork, NULL }, { "ntdll", "TpReleaseWork", f_TpReleaseWork, NULL }, { "ntdll", "TpReleaseTimer", f_TpReleaseTimer, NULL },
    { "ntdll", "TpReleaseWait", f_TpReleaseWait, NULL }, { "ntdll", "TpReleaseIoCompletion", f_TpReleaseIoCompletion, NULL }, { "ntdll", "TpReleasePool", f_TpReleasePool, NULL },
    { "ntdll", "TpReleaseCleanupGroup", f_TpReleaseCleanupGroup, NULL }, { "ntdll", "TpReleaseCleanupGroupMembers", f_TpReleaseCleanupGroupMembers, NULL }, { "ntdll", "TpWaitForWork", f_TpWaitForWork, NULL },
    { "ntdll", "TpWaitForTimer", f_TpWaitForTimer, NULL }, { "ntdll", "TpWaitForWait", f_TpWaitForWait, NULL }, { "ntdll", "TpWaitForIoCompletion", f_TpWaitForIoCompletion, NULL }, { "ntdll", "TpSetTimer", f_TpSetTimer, NULL },
    { "ntdll", "TpSetTimerEx", f_TpSetTimerEx, NULL }, { "ntdll", "TpIsTimerSet", f_TpIsTimerSet, NULL }, { "ntdll", "TpSetWait", f_TpSetWait, NULL }, { "ntdll", "TpSimpleTryPost", f_TpSimpleTryPost, NULL },
    { "ntdll", "TpSetPoolMaxThreads", f_TpSetPoolMaxThreads, NULL }, { "ntdll", "TpSetPoolMinThreads", f_TpSetPoolMinThreads, NULL }, { "ntdll", "TpStartAsyncIoOperation", f_TpStartAsyncIoOperation, NULL },
    { "ntdll", "TpCancelAsyncIoOperation", f_TpCancelAsyncIoOperation, NULL }, { "ntdll", "TpCallbackMayRunLong", f_TpCallbackMayRunLong, NULL }, { "ntdll", "TpDisassociateCallback", f_TpDisassociateCallback, NULL },
    { "ntdll", "TpCallbackLeaveCriticalSectionOnCompletion", f_TpCallbackLeaveCriticalSectionOnCompletion, NULL }, { "ntdll", "TpCallbackReleaseMutexOnCompletion", f_TpCallbackReleaseMutexOnCompletion, NULL },
    { "ntdll", "TpCallbackReleaseSemaphoreOnCompletion", f_TpCallbackReleaseSemaphoreOnCompletion, NULL }, { "ntdll", "TpCallbackSetEventOnCompletion", f_TpCallbackSetEventOnCompletion, NULL },
    { "ntdll", "TpCallbackUnloadDllOnCompletion", f_TpCallbackUnloadDllOnCompletion, NULL }, { "ntdll", "TpQueryPoolStackInformation", f_TpQueryPoolStackInformation, NULL },
    { "ntdll", "TpSetPoolStackInformation", f_TpSetPoolStackInformation, NULL }, { "ntdll", "RtlSetIoCompletionCallback", f_RtlSetIoCompletionCallback, NULL }, { "ntdll", "RtlSplay", f_RtlSplay, NULL },
    { "ntdll", "RtlSubtreeSuccessor", f_RtlSubtreeSuccessor, NULL }, { "ntdll", "RtlSubtreePredecessor", f_RtlSubtreePredecessor, NULL }, { "ntdll", "RtlRealSuccessor", f_RtlRealSuccessor, NULL },
    { "ntdll", "RtlRealPredecessor", f_RtlRealPredecessor, NULL }, { "ntdll", "RtlDelete", f_RtlDelete, NULL }, { "ntdll", "RtlDeleteNoSplay", f_RtlDeleteNoSplay, NULL },
    { "ntdll", "RtlRbInsertNodeEx", f_RtlRbInsertNodeEx, NULL }, { "ntdll", "RtlRbRemoveNode", f_RtlRbRemoveNode, NULL }, { "ntdll", "RtlCreateAtomTable", f_RtlCreateAtomTable, NULL },
    { "ntdll", "RtlAddAtomToAtomTable", f_RtlAddAtomToAtomTable, NULL }, { "ntdll", "RtlLookupAtomInAtomTable", f_RtlLookupAtomInAtomTable, NULL }, { "ntdll", "RtlDeleteAtomFromAtomTable", f_RtlDeleteAtomFromAtomTable, NULL },
    { "ntdll", "RtlPinAtomInAtomTable", f_RtlPinAtomInAtomTable, NULL }, { "ntdll", "RtlQueryAtomInAtomTable", f_RtlQueryAtomInAtomTable, NULL }, { "ntdll", "RtlEmptyAtomTable", f_RtlEmptyAtomTable, NULL },
    { "ntdll", "RtlDestroyAtomTable", f_RtlDestroyAtomTable, NULL }, { "ntdll", "RtlInitializeHandleTable", f_RtlInitializeHandleTable, NULL }, { "ntdll", "RtlAllocateHandle", f_RtlAllocateHandle, NULL },
    { "ntdll", "RtlFreeHandle", f_RtlFreeHandle, NULL }, { "ntdll", "RtlIsValidHandle", f_RtlIsValidHandle, NULL }, { "ntdll", "RtlIsValidIndexHandle", f_RtlIsValidIndexHandle, NULL },
    { "ntdll", "RtlDestroyHandleTable", f_RtlDestroyHandleTable, NULL }, { "ntdll", "RtlGetEnabledExtendedFeatures", f_RtlGetEnabledExtendedFeatures, NULL },
    { "ntdll", "RtlGetExtendedContextLength", f_RtlGetExtendedContextLength, NULL }, { "ntdll", "RtlGetExtendedContextLength2", f_RtlGetExtendedContextLength2, NULL },
    { "ntdll", "RtlInitializeExtendedContext", f_RtlInitializeExtendedContext, NULL }, { "ntdll", "RtlInitializeExtendedContext2", f_RtlInitializeExtendedContext2, NULL },
    { "ntdll", "RtlLocateLegacyContext", f_RtlLocateLegacyContext, NULL }, { "ntdll", "RtlLocateExtendedFeature", f_RtlLocateExtendedFeature, NULL }, { "ntdll", "RtlLocateExtendedFeature2", f_RtlLocateExtendedFeature2, NULL },
    { "ntdll", "RtlGetExtendedFeaturesMask", f_RtlGetExtendedFeaturesMask, NULL }, { "ntdll", "RtlSetExtendedFeaturesMask", f_RtlSetExtendedFeaturesMask, NULL }, { "ntdll", "RtlCopyContext", f_RtlCopyContext, NULL },
    { "ntdll", "RtlCopyExtendedContext", f_RtlCopyExtendedContext, NULL }, { "ntdll", "RtlCreateServiceSid", f_RtlCreateServiceSid, NULL }, { "ntdll", "RtlDeriveCapabilitySidsFromName", f_RtlDeriveCapabilitySidsFromName, NULL },
    { "ntdll", "RtlAddAccessAllowedObjectAce", f_RtlAddAccessAllowedObjectAce, NULL }, { "ntdll", "RtlAddAccessDeniedObjectAce", f_RtlAddAccessDeniedObjectAce, NULL },
    { "ntdll", "RtlAddAuditAccessObjectAce", f_RtlAddAuditAccessObjectAce, NULL }, { "ntdll", "RtlAddAuditAccessAceEx", f_RtlAddAuditAccessAceEx, NULL },
    { "ntdll", "RtlAddProcessTrustLabelAce", f_RtlAddProcessTrustLabelAce, NULL }, { "ntdll", "RtlDefaultNpAcl", f_RtlDefaultNpAcl, NULL }, { "ntdll", "RtlNewSecurityObject", f_RtlNewSecurityObject, NULL },
    { "ntdll", "RtlNewSecurityObjectEx", f_RtlNewSecurityObjectEx, NULL }, { "ntdll", "RtlNewSecurityObjectWithMultipleInheritance", f_RtlNewSecurityObjectWithMultipleInheritance, NULL },
    { "ntdll", "RtlConvertToAutoInheritSecurityObject", f_RtlConvertToAutoInheritSecurityObject, NULL }, { "ntdll", "RtlValidRelativeSecurityDescriptor", f_RtlValidRelativeSecurityDescriptor, NULL },
    { "ntdll", "AlpcGetHeaderSize", f_AlpcGetHeaderSize, NULL }, { "ntdll", "AlpcInitializeMessageAttribute", f_AlpcInitializeMessageAttribute, NULL }, { "ntdll", "AlpcGetMessageAttribute", f_AlpcGetMessageAttribute, NULL },
    { "ntdll", "NtAcceptConnectPort", f_NtAcceptConnectPort, NULL }, { "ntdll", "NtAlpcAcceptConnectPort", f_NtAlpcAcceptConnectPort, NULL }, { "ntdll", "NtAlpcImpersonateClientOfPort", f_NtAlpcImpersonateClientOfPort, NULL },
    { "ntdll", "NtCompleteConnectPort", f_NtCompleteConnectPort, NULL }, { "ntdll", "NtImpersonateClientOfPort", f_NtImpersonateClientOfPort, NULL }, { "ntdll", "NtListenPort", f_NtListenPort, NULL },
    { "ntdll", "NtReadRequestData", f_NtReadRequestData, NULL }, { "ntdll", "NtWriteRequestData", f_NtWriteRequestData, NULL }, { "ntdll", "NtRegisterThreadTerminatePort", f_NtRegisterThreadTerminatePort, NULL },
    { "ntdll", "NtReplyPort", f_NtReplyPort, NULL }, { "ntdll", "NtReplyWaitReceivePort", f_NtReplyWaitReceivePort, NULL }, { "ntdll", "NtReplyWaitReceivePortEx", f_NtReplyWaitReceivePortEx, NULL },
    { "ntdll", "NtWorkerFactoryWorkerReady", f_NtWorkerFactoryWorkerReady, NULL }, { "ntdll", "NtCreateDebugObject", f_NtCreateDebugObject, NULL }, { "ntdll", "NtWaitForDebugEvent", f_NtWaitForDebugEvent, NULL },
    { "ntdll", "NtDebugContinue", f_NtDebugContinue, NULL }, { "ntdll", "NtRemoveProcessDebug", f_NtRemoveProcessDebug, NULL }, { "ntdll", "NtSetInformationDebugObject", f_NtSetInformationDebugObject, NULL },
    { "ntdll", "DbgUiGetThreadDebugObject", f_DbgUiGetThreadDebugObject, NULL }, { "ntdll", "DbgUiSetThreadDebugObject", f_DbgUiSetThreadDebugObject, NULL }, { "ntdll", "DbgUiContinue", f_DbgUiContinue, NULL },
    { "ntdll", "DbgUiWaitStateChange", f_DbgUiWaitStateChange, NULL }, { "ntdll", "DbgUiStopDebugging", f_DbgUiStopDebugging, NULL }, { "ntdll", "DbgUiDebugActiveProcess", f_DbgUiDebugActiveProcess, NULL },
    { "ntdll", "DbgUiRemoteBreakin", f_DbgUiRemoteBreakin, NULL }, { "ntdll", "DbgUiIssueRemoteBreakin", f_DbgUiIssueRemoteBreakin, NULL }, { "ntdll", "DbgUiConvertStateChangeStructure", f_DbgUiConvertStateChangeStructure, NULL },
    { "ntdll", "ApiSetQueryApiSetPresence", f_ApiSetQueryApiSetPresence, NULL }, { "ntdll", "ApiSetQueryApiSetPresenceEx", f_ApiSetQueryApiSetPresenceEx, NULL },
    { "ntdll", "NtAreMappedFilesTheSame", f_NtAreMappedFilesTheSame, NULL }, { "ntdll", "NtCompareTokens", f_NtCompareTokens, NULL }, { "ntdll", "NtCallbackReturn", f_NtCallbackReturn, NULL },
    { "ntdll", "NtCancelSynchronousIoFile", f_NtCancelSynchronousIoFile, NULL }, { "ntdll", "NtContinueEx", f_NtContinueEx, NULL },
    { "ntdll", "NtConvertBetweenAuxiliaryCounterAndPerformanceCounter", f_NtConvertBetweenAuxiliaryCounterAndPerformanceCounter, NULL }, { "ntdll", "NtCreateThread", f_NtCreateThread, NULL },
    { "ntdll", "NtCreateLowBoxToken", f_NtCreateLowBoxToken, NULL }, { "ntdll", "NtCreatePagingFile", f_NtCreatePagingFile, NULL }, { "ntdll", "NtLoadKey2", f_NtLoadKey2, NULL }, { "ntdll", "NtReplaceKey", f_NtReplaceKey, NULL },
    { "ntdll", "NtSetIntervalProfile", f_NtSetIntervalProfile, NULL }, { "ntdll", "NtSetLdtEntries", f_NtSetLdtEntries, NULL }, { "ntdll", "NtAccessCheckAndAuditAlarm", f_NtAccessCheckAndAuditAlarm, NULL },
    { "ntdll", "NtAccessCheckByTypeAndAuditAlarm", f_NtAccessCheckByTypeAndAuditAlarm, NULL }, { "ntdll", "NtCloseObjectAuditAlarm", f_NtCloseObjectAuditAlarm, NULL },
    { "ntdll", "NtSetDefaultUILanguage", f_NtSetDefaultUILanguage, NULL }, { "ntdll", "NtSetDefaultLocale", f_NtSetDefaultLocale, NULL }, { "ntdll", "NtTraceControl", f_NtTraceControl, NULL },
    { "ntdll", "NtGetNlsSectionPtr", f_NtGetNlsSectionPtr, NULL }, { "ntdll", "NtInitializeNlsFiles", f_NtInitializeNlsFiles, NULL }, { "ntdll", "NtOpenPrivateNamespace", f_NtOpenPrivateNamespace, NULL },
    { "ntdll", "NtSetVolumeInformationFile", f_NtSetVolumeInformationFile, NULL }, { "ntdll", "NtImpersonateAnonymousToken", f_NtImpersonateAnonymousToken, NULL },
    { "ntdll", "NtAllocateReserveObject", f_NtAllocateReserveObject, NULL }, { "ntdll", "NtCreateDirectoryObject", f_NtCreateDirectoryObject, NULL }, { "ntdll", "NtCreateSymbolicLinkObject", f_NtCreateSymbolicLinkObject, NULL },
    { "ntdll", "NtQuerySymbolicLinkObject", f_NtQuerySymbolicLinkObject, NULL }, { "ntdll", "NtQueryDirectoryObject", f_NtQueryDirectoryObject, NULL }, { "ntdll", "NtCreateKeyTransacted", f_NtCreateKeyTransacted, NULL },
    { "ntdll", "NtOpenKeyTransacted", f_NtOpenKeyTransacted, NULL }, { "ntdll", "NtOpenKeyTransactedEx", f_NtOpenKeyTransactedEx, NULL }, { "ntdll", "NtCreateMailslotFile", f_NtCreateMailslotFile, NULL },
    { "ntdll", "NtFilterToken", f_NtFilterToken, NULL }, { "ntdll", "NtAdjustGroupsToken", f_NtAdjustGroupsToken, NULL }, { "ntdll", "NtSetInformationToken", f_NtSetInformationToken, NULL },
    { "ntdll", "NtNotifyChangeDirectoryFile", f_NtNotifyChangeDirectoryFile, NULL }, { "ntdll", "NtNotifyChangeMultipleKeys", f_NtNotifyChangeMultipleKeys, NULL }, { "ntdll", "NtOpenIoCompletion", f_NtOpenIoCompletion, NULL },
    { "ntdll", "NtOpenTimer", f_NtOpenTimer, NULL }, { "ntdll", "NtOpenJobObject", f_NtOpenJobObject, NULL }, { "ntdll", "NtQueryEvent", f_NtQueryEvent, NULL }, { "ntdll", "NtQuerySemaphore", f_NtQuerySemaphore, NULL },
    { "ntdll", "NtQueryMutant", f_NtQueryMutant, NULL }, { "ntdll", "NtQueryTimer", f_NtQueryTimer, NULL }, { "ntdll", "NtQueryIoCompletion", f_NtQueryIoCompletion, NULL },
    { "ntdll", "NtQueryMultipleValueKey", f_NtQueryMultipleValueKey, NULL }, { "ntdll", "NtReadFileScatter", f_NtReadFileScatter, NULL }, { "ntdll", "NtWriteFileGather", f_NtWriteFileGather, NULL },
    { "ntdll", "NtSetEventBoostPriority", f_NtSetEventBoostPriority, NULL }, { "ntdll", "NtSetIoCompletionEx", f_NtSetIoCompletionEx, NULL }, { "ntdll", "NtSetInformationKey", f_NtSetInformationKey, NULL },
    { "ntdll", "LdrAddDllDirectory", f_LdrAddDllDirectory, NULL }, { "ntdll", "LdrRemoveDllDirectory", f_LdrRemoveDllDirectory, NULL }, { "ntdll", "LdrSetDefaultDllDirectories", f_LdrSetDefaultDllDirectories, NULL },
    { "ntdll", "LdrGetDllFullName", f_LdrGetDllFullName, NULL }, { "ntdll", "LdrGetDllPath", f_LdrGetDllPath, NULL }, { "ntdll", "LdrProcessRelocationBlock", f_LdrProcessRelocationBlock, NULL },
    { "ntdll", "LdrQueryProcessModuleInformation", f_LdrQueryProcessModuleInformation, NULL }, { "ntdll", "LdrFindResourceDirectory_U", f_LdrFindResourceDirectory_U, NULL },
    { "ntdll", "LdrShutdownThread", f_LdrShutdownThread, NULL }, { "ntdll", "LdrShutdownProcess", f_LdrShutdownProcess, NULL }, { "ntdll", "LdrInitializeThunk", f_LdrInitializeThunk, NULL },
    { "ntdll", "NlsAnsiCodePage", NULL, &nls_acp }, { "ntdll", "NlsMbCodePageTag", NULL, &nls_mb }, { "ntdll", "NlsMbOemCodePageTag", NULL, &nls_oem }, { "ntdll", "LdrSystemDllInitBlock", NULL, init_block },
    { "ntdll", "KiUserApcDispatcher", f_KiUserApcDispatcher, NULL }, { "ntdll", "KiUserCallbackDispatcher", f_KiUserCallbackDispatcher, NULL }, { "ntdll", "KiUserExceptionDispatcher", f_KiUserExceptionDispatcher, NULL },
    { "ntdll", "KiRaiseUserExceptionDispatcher", f_KiRaiseUserExceptionDispatcher, NULL }, { "ntdll", "RtlUserThreadStart", f_RtlUserThreadStart, NULL }, { "ntdll", "NtdllDefWindowProc_A", f_NtdllDefWindowProc_A, NULL },
    { "ntdll", "NtdllDefWindowProc_W", f_NtdllDefWindowProc_W, NULL }, { "ntdll", "NtdllDialogWndProc_A", f_NtdllDialogWndProc_A, NULL }, { "ntdll", "NtdllDialogWndProc_W", f_NtdllDialogWndProc_W, NULL },
    { "ntdll", "RtlActivateActivationContextEx", f_RtlActivateActivationContextEx, NULL }, { "ntdll", "RtlActivateActivationContextUnsafeFast", f_RtlActivateActivationContextUnsafeFast, NULL },
    { "ntdll", "RtlDeactivateActivationContextUnsafeFast", f_RtlDeactivateActivationContextUnsafeFast, NULL }, { "ntdll", "RtlCreateActivationContext", f_RtlCreateActivationContext, NULL },
    { "ntdll", "RtlFreeActivationContextStack", f_RtlFreeActivationContextStack, NULL }, { "ntdll", "RtlQueryActivationContextApplicationSettings", f_RtlQueryActivationContextApplicationSettings, NULL },
    { "ntdll", "RtlQueryInformationActivationContext", f_RtlQueryInformationActivationContext, NULL }, { "ntdll", "RtlQueryInformationActiveActivationContext", f_RtlQueryInformationActiveActivationContext, NULL },
    { "ntdll", "VerSetConditionMask", f_VerSetConditionMask, NULL }, { "ntdll", "RtlEncodeSystemPointer", f_RtlEncodeSystemPointer, NULL }, { "ntdll", "RtlDecodeSystemPointer", f_RtlDecodeSystemPointer, NULL },
    { "ntdll", "RtlSetSearchPathMode", f_RtlSetSearchPathMode, NULL }, { "ntdll", "RtlQueryRegistryValuesEx", f_RtlQueryRegistryValuesEx, NULL }, { "ntdll", "RtlInterlockedPushListSList", f_RtlInterlockedPushListSList, NULL },
    { "ntdll", "RtlEnumerateGenericTableWithoutSplayingAvl", f_RtlEnumerateGenericTableWithoutSplayingAvl, NULL }, { "ntdll", "RtlIdnToNameprepUnicode", f_RtlIdnToNameprepUnicode, NULL },
    { "ntdll", "vDbgPrintEx", f_vDbgPrintEx, NULL }, { "ntdll", "vDbgPrintExWithPrefix", f_vDbgPrintExWithPrefix, NULL }, { "ntdll", "RtlAssert", f_RtlAssert, NULL }, { "ntdll", "WinSqmEndSession", f_WinSqmEndSession, NULL },
    { "ntdll", "WinSqmIncrementDWORD", f_WinSqmIncrementDWORD, NULL }, { "ntdll", "WinSqmIsOptedIn", f_WinSqmIsOptedIn, NULL }, { "ntdll", "WinSqmSetDWORD", f_WinSqmSetDWORD, NULL },
    { "ntdll", "WinSqmSetIfMaxDWORD", f_WinSqmSetIfMaxDWORD, NULL }, { "ntdll", "WinSqmStartSession", f_WinSqmStartSession, NULL }, { "ntdll", "RtlIpv4AddressToStringExA", f_RtlIpv4AddressToStringExA, NULL },
    { "ntdll", "RtlIpv4AddressToStringExW", f_RtlIpv4AddressToStringExW, NULL }, { "ntdll", "RtlIpv6AddressToStringExA", f_RtlIpv6AddressToStringExA, NULL },
    { "ntdll", "RtlIpv6AddressToStringExW", f_RtlIpv6AddressToStringExW, NULL }, { "ntdll", "RtlIpv4StringToAddressExA", f_RtlIpv4StringToAddressExA, NULL },
    { "ntdll", "RtlIpv4StringToAddressExW", f_RtlIpv4StringToAddressExW, NULL }, { "ntdll", "RtlIpv6StringToAddressExA", f_RtlIpv6StringToAddressExA, NULL },
    { "ntdll", "RtlIpv6StringToAddressExW", f_RtlIpv6StringToAddressExW, NULL }, { "ntdll", "RtlIsNameLegalDOS8Dot3", f_RtlIsNameLegalDOS8Dot3, NULL }, { "ntdll", "RtlInitCodePageTable", f_RtlInitCodePageTable, NULL },
    { "ntdll", "RtlInitNlsTables", f_RtlInitNlsTables, NULL }, { "ntdll", "RtlResetRtlTranslations", f_RtlResetRtlTranslations, NULL }, { "ntdll", "RtlCustomCPToUnicodeN", f_RtlCustomCPToUnicodeN, NULL },
    { "ntdll", "RtlUnicodeToCustomCPN", f_RtlUnicodeToCustomCPN, NULL }, { "ntdll", "RtlUpcaseUnicodeToCustomCPN", f_RtlUpcaseUnicodeToCustomCPN, NULL },
    { "ntdll", "RtlConvertDeviceFamilyInfoToString", f_RtlConvertDeviceFamilyInfoToString, NULL }, { "ntdll", "RtlGetFullPathName_UEx", f_RtlGetFullPathName_UEx, NULL },
    { "ntdll", "RtlGetLongestNtPathLength", f_RtlGetLongestNtPathLength, NULL }, { "ntdll", "RtlGetLocaleFileMappingAddress", f_RtlGetLocaleFileMappingAddress, NULL }, { "ntdll", "RtlIsEcCode", f_RtlIsEcCode, NULL },
    { "ntdll", "RtlQueryProcessPlaceholderCompatibilityMode", f_RtlQueryProcessPlaceholderCompatibilityMode, NULL }, { "ntdll", "RtlpQueryDefaultUILanguage", f_RtlpQueryDefaultUILanguage, NULL },
    { "ntdll", "RtlDecompressFragment", f_RtlDecompressFragment, NULL }, { "ntdll", "RtlFindMessage", f_RtlFindMessage, NULL }, { "ntdll", "RtlFormatMessage", f_RtlFormatMessage, NULL },
    { "ntdll", "RtlFormatMessageEx", f_RtlFormatMessageEx, NULL }, { "ntdll", "RtlGetCurrentTransaction", f_RtlGetCurrentTransaction, NULL }, { "ntdll", "RtlSetCurrentTransaction", f_RtlSetCurrentTransaction, NULL },
    { "ntdll", "RtlSetCurrentEnvironment", f_RtlSetCurrentEnvironment, NULL }, { "ntdll", "RtlLookupFunctionTable", f_RtlLookupFunctionTable, NULL }, { "ntdll", "RtlVirtualUnwind2", f_RtlVirtualUnwind2, NULL },
    { "ntdll", "RtlNormalizeProcessParams", f_RtlNormalizeProcessParams, NULL }, { "ntdll", "RtlDeNormalizeProcessParams", f_RtlDeNormalizeProcessParams, NULL },
    { "ntdll", "RtlCreateProcessParameters", f_RtlCreateProcessParameters, NULL }, { "ntdll", "RtlCreateProcessParametersEx", f_RtlCreateProcessParametersEx, NULL },
    { "ntdll", "RtlDestroyProcessParameters", f_RtlDestroyProcessParameters, NULL }, { "ntdll", "RtlCreateUserProcess", f_RtlCreateUserProcess, NULL }, { "ntdll", "RtlCreateQueryDebugBuffer", f_RtlCreateQueryDebugBuffer, NULL },
    { "ntdll", "RtlDestroyQueryDebugBuffer", f_RtlDestroyQueryDebugBuffer, NULL }, { "ntdll", "RtlQueryProcessDebugInformation", f_RtlQueryProcessDebugInformation, NULL },
    { "ntdll", "RtlQueryProcessHeapInformation", f_RtlQueryProcessHeapInformation, NULL }, { "ntdll", "RtlDumpResource", f_RtlDumpResource, NULL }, { "ntdll", "RtlProcessFlsData", f_RtlProcessFlsData, NULL },
    { "ntdll", "RtlSetUserFlagsHeap", f_RtlSetUserFlagsHeap, NULL }, { "ntdll", "RtlSetUserValueHeap", f_RtlSetUserValueHeap, NULL }, { "ntdll", "RtlInitializeNtUserPfn", f_RtlInitializeNtUserPfn, NULL },
    { "ntdll", "RtlRetrieveNtUserPfn", f_RtlRetrieveNtUserPfn, NULL }, { "ntdll", "RtlResetNtUserPfn", f_RtlResetNtUserPfn, NULL }, { "ntdll", "RtlWow64GetThreadContext", f_RtlWow64GetThreadContext, NULL },
    { "ntdll", "RtlWow64SetThreadContext", f_RtlWow64SetThreadContext, NULL }, { "ntdll", "RtlWow64SuspendThread", f_RtlWow64SuspendThread, NULL },
    { "ntdll", "RtlWow64GetThreadSelectorEntry", f_RtlWow64GetThreadSelectorEntry, NULL }, { "ntdll", "RtlOpenCrossProcessEmulatorWorkConnection", f_RtlOpenCrossProcessEmulatorWorkConnection, NULL },
    { "ntdll", "RtlWow64GetCpuAreaInfo", f_RtlWow64GetCpuAreaInfo, NULL }, { "ntdll", "RtlWow64GetCurrentCpuArea", f_RtlWow64GetCurrentCpuArea, NULL },
    { "ntdll", "RtlWow64GetSharedInfoProcess", f_RtlWow64GetSharedInfoProcess, NULL }, { "ntdll", "RtlWow64PopAllCrossProcessWorkFromWorkList", f_RtlWow64PopAllCrossProcessWorkFromWorkList, NULL },
    { "ntdll", "RtlWow64PopCrossProcessWorkFromFreeList", f_RtlWow64PopCrossProcessWorkFromFreeList, NULL }, { "ntdll", "RtlWow64PushCrossProcessWorkOntoFreeList", f_RtlWow64PushCrossProcessWorkOntoFreeList, NULL },
    { "ntdll", "RtlWow64PushCrossProcessWorkOntoWorkList", f_RtlWow64PushCrossProcessWorkOntoWorkList, NULL }, { "ntdll", "RtlWow64RequestCrossProcessHeavyFlush", f_RtlWow64RequestCrossProcessHeavyFlush, NULL },
    { "ntdll", "RtlpNtCreateKey", f_RtlpNtCreateKey, NULL }, { "ntdll", "RtlpNtOpenKey", f_RtlpNtOpenKey, NULL }, { "ntdll", "RtlpNtMakeTemporaryKey", f_RtlpNtMakeTemporaryKey, NULL },
    { "ntdll", "RtlpNtEnumerateSubKey", f_RtlpNtEnumerateSubKey, NULL }, { "ntdll", "RtlpNtQueryValueKey", f_RtlpNtQueryValueKey, NULL }, { "ntdll", "RtlpNtSetValueKey", f_RtlpNtSetValueKey, NULL },
    { "ntdll", "EtwRegisterTraceGuidsA", f_EtwRegisterTraceGuidsA, NULL },
    { NULL, NULL, NULL, NULL }
};
JOIN(api_n2_ntdll)
