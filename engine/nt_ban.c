// Vùng chung của mặt bàn: xem nt_ban.h. Mọi thứ ở đây sống được khi một tiến trình chết ngang bất cứ lúc nào:
// khoá có tên người giữ, ô của tiến trình chết được dọn, người đang chờ nó được trả lời.
#define _GNU_SOURCE
#include "nt_ban.h"
#include "toi_uu.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/futex.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

enum { MAGIC = 0x314e4142, POSTS = 1024, EVENTS = 256, CALLS = 64, PICS = 2, BACK = 0x1d2733 };
enum { C_FREE, C_FILL, C_SENT, C_TAKEN, C_DONE };
typedef struct {
    _Atomic i32 pid; _Atomic u32 bell, post_put, post_get, ev_put, ev_get;
    BanPost post[POSTS]; ScreenEvent ev[EVENTS];
} BanProc;
typedef struct {
    BanWin w;
    struct { i32 w, h; } size[PICS]; u32 front; bool drawn; // front: ảnh đang dùng. drawn: đã có ảnh nào chưa
    _Atomic i32 reading[PICS];                       // số người đang đọc ảnh này
} Slot;
typedef struct { _Atomic u32 state; _Atomic bool left; i32 from, to; u32 h, msg; bool uni, wait; u64 wp, lp, r; i32 len; } Call; // left: người gửi không chờ nữa
typedef struct {
    u32 magic; bool auto_answer; _Atomic i32 lock;                     // pid đang giữ, 0 là trống
    _Atomic i32 host; _Atomic u32 change, poke;      // change: đếm lần đổi. poke: chủ chờ ở đây
    i32 base_w, base_h, w, h, mode_pid;
    u32 active; Pt cursor;
    i32 order_n; u16 order[BAN_WINS];
    BanProc proc[BAN_PROCS]; Slot win[BAN_WINS]; Call call[CALLS];
} Share;
#define HEAD ((sizeof(Share) + 65535) & ~(size_t)65535)
#define PIC ((size_t)BAN_MAX_W * BAN_MAX_H * 4)
#define TOTAL (HEAD + (size_t)CALLS * BAN_DATA + (size_t)BAN_WINS * PICS * PIC) // tệp thưa: chỉ phần đã ghi mới tốn RAM

bool ban_on; int ban_slot;
static Share *sh; static int sh_fd = -1; static u8 *calls;
static u8 *pics[BAN_WINS];                           // ánh xạ khi cần tới
static pthread_mutex_t pics_mu = PTHREAD_MUTEX_INITIALIZER;
static pid_t me;
static const ScreenBackend *base;                    // màn hình thật, chỉ chủ dùng

static void fwait(void *a, u32 v, long ms) { syscall(SYS_futex, a, FUTEX_WAIT, v, &(struct timespec){ ms / 1000, ms % 1000 * 1000000 }, NULL, 0); }
static void fwake(void *a) { syscall(SYS_futex, a, FUTEX_WAKE, 0x7fffffff, NULL, NULL, 0); }
static bool gone(i32 pid) { // đã chết, kể cả khi chưa ai nhận mã thoát
    if (pid <= 0) return true;
    if (kill(pid, 0)) return errno == ESRCH;
    char p[64], b[256]; snprintf(p, sizeof p, "/proc/%d/stat", pid);
    const int fd = open(p, O_RDONLY | O_CLOEXEC); if (fd < 0) return errno == ENOENT;
    const ssize_t n = read(fd, b, sizeof b - 1); close(fd); if (n <= 0) return true;
    b[n] = 0; const char *s = strrchr(b, ')'); return s && s[1] && (s[2] == 'Z' || s[2] == 'X');
}
// Khoá giữa các tiến trình. Hai luồng của cùng tiến trình cũng dùng chung nó, nên có thêm khoá trong nhà.
static pthread_mutex_t home = PTHREAD_MUTEX_INITIALIZER;
static void lock(void) {
    pthread_mutex_lock(&home);
    for (int n = 0;; n++) {
        i32 was = 0;
        if (atomic_compare_exchange_strong(&sh->lock, &was, me)) return;
        if (n < 100) continue;
        fwait(&sh->lock, (u32)was, 20);
        if (n % 8 == 0 && was && gone(was) && atomic_compare_exchange_strong(&sh->lock, &was, me)) return; // người giữ đã chết: lấy lại
    }
}
static void unlock(void) { atomic_store(&sh->lock, 0); fwake(&sh->lock); pthread_mutex_unlock(&home); }
static void ring(int p) { atomic_fetch_add(&sh->proc[p].bell, 1); fwake(&sh->proc[p].bell); }
static void poke(void) { atomic_fetch_add(&sh->poke, 1); fwake(&sh->poke); }
void ban_changed(void) { atomic_fetch_add(&sh->change, 1); poke(); }

static u8 *pic(int s, int i) {
    pthread_mutex_lock(&pics_mu);
    if (!pics[s]) {
        void *p = mmap(NULL, PICS * PIC, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_NORESERVE, sh_fd, (off_t)(HEAD + (size_t)CALLS * BAN_DATA + (size_t)s * PICS * PIC));
        pics[s] = p == MAP_FAILED ? NULL : p;
    }
    u8 *p = pics[s];
    pthread_mutex_unlock(&pics_mu);
    return p ? p + (size_t)i * PIC : NULL;
}
static int find(u32 h) { if (h) for (int i = 0; i < sh->order_n; i++) if (sh->win[sh->order[i]].w.h == h) return sh->order[i]; return -1; }
static int owner_slot(i32 pid) { for (int i = 0; i < BAN_PROCS; i++) if (atomic_load(&sh->proc[i].pid) == pid) return i; return -1; }
static void drop_at(int k) { // giữ khoá
    const int s = sh->order[k];
    sh->order_n--; memmove(sh->order + k, sh->order + k + 1, (size_t)(sh->order_n - k) * sizeof(sh->order[0]));
    if (sh->active == sh->win[s].w.h) sh->active = 0;
    sh->win[s].w.h = 0; sh->win[s].drawn = false; sh->win[s].size[0].w = sh->win[s].size[1].w = 0;
    fallocate(sh_fd, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, (off_t)(HEAD + (size_t)CALLS * BAN_DATA + (size_t)s * PICS * PIC), (off_t)(PICS * PIC)); // trả RAM của ảnh
}

// ---- cửa sổ ----
bool ban_get(u32 h, BanWin *o) { lock(); const int s = find(h); if (s >= 0) *o = sh->win[s].w; unlock(); return s >= 0; }
void ban_put(const BanWin *w) {
    lock();
    int s = find(w->h);
    if (s < 0) {
        for (s = 0; s < BAN_WINS && sh->win[s].w.h; s++) {}
        if (s < BAN_WINS) {
            int k = 0; // cửa sổ mới lên trước, nhưng vẫn sau nhóm luôn trên
            if (!(w->flags & BAN_TOP)) while (k < sh->order_n && sh->win[sh->order[k]].w.flags & BAN_TOP) k++;
            memmove(sh->order + k + 1, sh->order + k, (size_t)(sh->order_n - k) * sizeof(sh->order[0])); sh->order[k] = (u16)s; sh->order_n++;
        }
    }
    if (s < BAN_WINS) sh->win[s].w = *w;
    unlock();
}
void ban_drop(u32 h) { lock(); for (int i = 0; i < sh->order_n; i++) if (sh->win[sh->order[i]].w.h == h) { drop_at(i); break; } unlock(); ban_changed(); }
void ban_order(const u32 *mine, int n, u32 raised) {
    lock();
    u16 at[BAN_WINS]; int m = 0;
    for (int i = 0; i < n && m < BAN_WINS; i++) { const int s = find(mine[i]); if (s >= 0) at[m++] = (u16)s; }
    for (int i = 0, k = 0; i < sh->order_n && k < m; i++) { // chỗ nào đang là của mình thì vẫn là của mình, chỉ xếp lại bên trong
        bool own = false; for (int j = 0; j < m; j++) own |= at[j] == sh->order[i];
        if (own) sh->order[i] = at[k++];
    }
    for (int pass = 0; pass < 2 && raised; pass++) { // cửa sổ được đưa lên, rồi mọi cửa sổ của mình đang nằm trên nó
        u16 up[BAN_WINS], rest[BAN_WINS]; int a = 0, b = 0; bool past = false;
        for (int i = 0; i < sh->order_n; i++) {
            const u16 s = sh->order[i]; bool own = false; for (int j = 0; j < m; j++) own |= at[j] == s;
            if (own && !past) up[a++] = s; else rest[b++] = s;
            if (sh->win[s].w.h == raised) past = true;
        }
        if (!past) break;
        int o = 0, r = 0;
        for (int i = 0; i < a; i++) if (sh->win[up[i]].w.flags & BAN_TOP) sh->order[o++] = up[i];
        while (r < b && sh->win[rest[r]].w.flags & BAN_TOP) sh->order[o++] = rest[r++];
        for (int i = 0; i < a; i++) if (!(sh->win[up[i]].w.flags & BAN_TOP)) sh->order[o++] = up[i];
        while (r < b) sh->order[o++] = rest[r++];
        break;
    }
    unlock();
    ban_changed();
}
int ban_list(u32 *o, int max) { lock(); int n = 0; for (; n < sh->order_n && n < max; n++) o[n] = sh->win[sh->order[n]].w.h; unlock(); return n; }
static bool hit(const BanWin *w, int x, int y) {
    if (!(w->flags & BAN_SHOWN) || !rect_has(w->wr, x, y) || (w->ex & 0x80020) == 0x80020) return false; // trong suốt với chuột
    if (w->flags & BAN_SHAPED) { bool in = false; for (int i = 0; i < w->shape_n; i++) in |= rect_has(w->shape[i], x - w->wr.l, y - w->wr.t); return in; }
    return true;
}
u32 ban_at(int x, int y) { lock(); u32 h = 0; for (int i = 0; i < sh->order_n && !h; i++) if (hit(&sh->win[sh->order[i]].w, x, y)) h = sh->win[sh->order[i]].w.h; unlock(); return h; }
u32 ban_active(void) { lock(); const u32 h = sh->active; unlock(); return h; }
u32 ban_set_active(u32 h, u32 from) { lock(); const u32 was = sh->active; if (!from || from == was) sh->active = h; unlock(); return was; }
Pt ban_cursor(void) { lock(); const Pt p = sh->cursor; unlock(); return p; }
void ban_set_cursor(Pt p) { lock(); sh->cursor = p; unlock(); }
u32 ban_count(void) { return atomic_load(&sh->change); }
bool ban_auto(void) { return sh->auto_answer; }
void ban_mode(int w, int h) { lock(); sh->w = w; sh->h = h; sh->mode_pid = me; unlock(); for (int i = 0; i < BAN_PROCS; i++) if (atomic_load(&sh->proc[i].pid)) ring(i); ban_changed(); }

// ---- ảnh ----
void ban_picture(u32 h, const u32 *px, int w, int h_, int pitch, const Rect *caret) {
    if (w <= 0 || h_ <= 0) return;
    const int cw = MIN(w, (int)BAN_MAX_W), ch = MIN(h_, (int)BAN_MAX_H);
    lock();
    const int s = find(h);
    const int i = s < 0 ? 0 : (int)(sh->win[s].front ^ 1u);
    unlock();
    u32 *d = s < 0 ? NULL : (u32 *)(void *)pic(s, i);
    if (!d) return;
    for (int n = 0; atomic_load(&sh->win[s].reading[i]) > 0 && n < 50; n++) usleep(200); // người đọc chết giữa chừng thì cũng chỉ chờ 10 ms
    for (int y = 0; y < ch; y++) memcpy(d + (size_t)y * (size_t)cw, (const u8 *)px + (ptrdiff_t)y * pitch, (size_t)cw * 4);
    if (caret) { const Rect c = rect_and(*caret, (Rect){ 0, 0, cw, ch }); for (int y = c.t; y < c.b; y++) for (int x = c.l; x < c.r; x++) d[(size_t)y * (size_t)cw + (size_t)x] ^= 0xffffff; }
    lock();
    if (sh->win[s].w.h == h) { sh->win[s].size[i].w = cw; sh->win[s].size[i].h = ch; sh->win[s].front = (u32)i; sh->win[s].drawn = true; }
    unlock();
    opt_count(OPT_DESK_SHARE, (u64)cw * (u64)ch * 4);
}
static void blend(u32 *restrict d, const u32 *restrict p, int n, const BanWin *w) {
    for (int x = 0; x < n; x++) {
        const u32 a = w->alpha, own = w->flags & BAN_PIXEL ? (p[x] >> 24) * a / 255 : w->flags & BAN_KEYED && (p[x] & 0xffffff) == w->key ? 0 : a;
        const u32 m = w->flags & BAN_PIXEL ? a : own, k = 255 - own; u32 v = 0;
        for (int s = 16; s >= 0; s -= 8) { const u32 q = ((p[x] >> s & 255) * m + (d[x] >> s & 255) * k) / 255; v = v << 8 | MIN(q, 255u); }
        d[x] = v;
    }
}
typedef struct { BanWin w; int s, i, pw, ph; } Layer;
static int layers(Layer *l, int max, int w, int h) { // chép danh sách rồi nhả khoá; ảnh được giữ bằng reading
    int n = 0; bool full = false;
    lock();
    for (int k = 0; k < sh->order_n && n < max && !full; k++) {
        const int s = sh->order[k]; Slot *t = &sh->win[s];
        if (!(t->w.flags & BAN_SHOWN) || !t->drawn || rect_empty(rect_and(t->w.wr, (Rect){ 0, 0, w, h }))) continue;
        const int i = (int)t->front;
        l[n++] = (Layer){ t->w, s, i, t->size[i].w, t->size[i].h };
        atomic_fetch_add(&t->reading[i], 1);
        full = t->w.alpha == 255 && !(t->w.flags & (BAN_KEYED | BAN_PIXEL | BAN_SHAPED)) && t->w.wr.l <= 0 && t->w.wr.t <= 0 && t->w.wr.r >= w && t->w.wr.b >= h && t->size[i].w >= t->w.wr.r - t->w.wr.l && t->size[i].h >= t->w.wr.b - t->w.wr.t;
    }
    unlock();
    return n;
}
static void layers_free(const Layer *l, int n) { while (n--) atomic_fetch_sub(&sh->win[l[n].s].reading[l[n].i], 1); }
static void paint(u32 *px, int w, int h, const Layer *l, int n) {
    for (size_t i = 0, k = (size_t)w * (size_t)h; i < k; i++) px[i] = BACK;
    while (n--) {
        const Layer *t = &l[n]; const u32 *p = (const u32 *)(const void *)pic(t->s, t->i); if (!p) continue;
        const Rect all = { 0, 0, t->pw, t->ph }; const bool shaped = t->w.flags & BAN_SHAPED, plain = t->w.alpha == 255 && !(t->w.flags & (BAN_KEYED | BAN_PIXEL));
        for (int i = 0; i < (shaped ? t->w.shape_n : 1); i++) {
            const Rect r = rect_and(rect_move(rect_and(shaped ? t->w.shape[i] : all, all), t->w.wr.l, t->w.wr.t), (Rect){ 0, 0, w, h });
            for (int y = r.t; y < r.b && r.l < r.r; y++) {
                u32 *d = px + (size_t)y * (size_t)w + r.l; const u32 *s = p + (size_t)(y - t->w.wr.t) * (size_t)t->pw + (r.l - t->w.wr.l);
                if (plain) memcpy(d, s, (size_t)(r.r - r.l) * 4); else blend(d, s, r.r - r.l, &t->w);
            }
        }
    }
}
void ban_compose(u32 *px, int w, int h) { static __thread Layer l[64]; const int n = layers(l, 64, w, h); paint(px, w, h, l, n); layers_free(l, n); }

// ---- thư ----
static bool to_proc(int p, const BanPost *m) { // giữ khoá
    BanProc *t = &sh->proc[p]; const u32 at = atomic_load(&t->post_put);
    if (at - atomic_load(&t->post_get) >= POSTS) return false;
    t->post[at % POSTS] = *m; atomic_store(&t->post_put, at + 1);
    return true;
}
bool ban_post(const BanPost *m) {
    int p = -1; bool ok = false;
    lock();
    if (m->h) { if (atomic_load(&sh->proc[m->h >> 26].pid)) p = (int)(m->h >> 26); } // ô nằm ngay trong số hiệu, nên tới được cả cửa sổ con
    else for (int i = 0; i < sh->order_n && p < 0; i++) { const BanWin *w = &sh->win[sh->order[i]].w; if (w->tid == m->tid && w->pid != (u32)me) p = owner_slot((i32)w->pid); }
    if (p >= 0) ok = to_proc(p, m);
    unlock();
    if (ok) ring(p);
    return ok;
}
static u8 *data_of(int c) { return calls + (size_t)c * BAN_DATA; }
int ban_call(u32 h, u32 msg, u64 wp, u64 lp, bool uni, bool wait, const void *data, int len) {
    if (len < 0 || len > BAN_DATA) return -1;
    int c = -1, p = -1;
    lock();
    if (atomic_load(&sh->proc[h >> 26].pid)) p = (int)(h >> 26);
    for (int i = 0; p >= 0 && i < CALLS && c < 0; i++) if (atomic_load(&sh->call[i].state) == C_FREE) c = i;
    if (c >= 0) atomic_store(&sh->call[c].state, C_FILL), sh->call[c].from = me;
    unlock();
    if (c < 0) return -1;
    if (len) memcpy(data_of(c), data, (size_t)len);
    Call *k = &sh->call[c];
    k->to = p; k->h = h; k->msg = msg; k->uni = uni; k->wait = wait; k->wp = wp; k->lp = lp; k->r = 0; k->len = len; atomic_store(&k->left, !wait);
    atomic_store(&k->state, C_SENT);
    ring(p);
    return c;
}
static void call_empty(int c) { // cả hai bên đã xong
    if (sh->call[c].len > 65536) fallocate(sh_fd, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, (off_t)(HEAD + (size_t)c * BAN_DATA), BAN_DATA);
    atomic_store(&sh->call[c].state, C_FREE);
}
int ban_poll(int c, u64 *r) {
    Call *k = &sh->call[c];
    if (atomic_load(&k->state) == C_DONE) { *r = k->r; return 1; }
    return gone(atomic_load(&sh->proc[k->to].pid)) ? -1 : 0;
}
const u8 *ban_data(int c) { return data_of(c); }
void ban_free(int c) { lock(); atomic_store(&sh->call[c].left, true); if (atomic_load(&sh->call[c].state) == C_DONE) call_empty(c); unlock(); }
void ban_view(int c, BanCall *o) { const Call *k = &sh->call[c]; *o = (BanCall){ k->h, k->msg, k->uni, k->wait, k->wp, k->lp, k->len, data_of(c) }; }
void ban_reply(int c, u64 r) {
    Call *k = &sh->call[c];
    lock();
    const bool taken = atomic_load(&k->state) == C_TAKEN; const i32 from = k->from;
    if (taken) { k->r = r; if (atomic_load(&k->left)) call_empty(c); else atomic_store(&k->state, C_DONE); }
    const int p = taken ? owner_slot(from) : -1;
    unlock();
    if (p >= 0) ring(p);
}

// ---- luồng nghe của mỗi tiến trình ----
static void *listen_main(void *arg) {
    (void)arg; BanProc *p = &sh->proc[ban_slot];
    for (;;) {
        const u32 v = atomic_load(&p->bell);
        for (;;) {
            lock(); const u32 at = atomic_load(&p->post_get); const bool any = at != atomic_load(&p->post_put); BanPost m = { 0 };
            if (any) m = p->post[at % POSTS], atomic_store(&p->post_get, at + 1);
            unlock();
            if (!any) break;
            ban_on_post(&m);
        }
        for (int i = 0; i < CALLS; i++) { u32 s = C_SENT; if (sh->call[i].to == ban_slot && atomic_compare_exchange_strong(&sh->call[i].state, &s, C_TAKEN)) ban_on_call(i); }
        lock(); const int w = sh->w, h = sh->h; unlock(); if (w != screen_w || h != screen_h) ban_on_mode(w, h);
        gui_wake_all(); // có thao tác mới, hoặc có trả lời
        fwait(&p->bell, v, 5000);
    }
    return NULL;
}
static bool kid_open(int w, int h) { (void)w; (void)h; return true; }
static void kid_present(const u32 *px, int w, int h, int pitch, u64 frame) { (void)px; (void)w; (void)h; (void)pitch; (void)frame; ban_changed(); } // ảnh đã nằm trong vùng chung
static bool kid_poll(ScreenEvent *e) {
    BanProc *p = &sh->proc[ban_slot]; const u32 at = atomic_load(&p->ev_get); if (at == atomic_load(&p->ev_put)) return false;
    *e = p->ev[at % EVENTS]; atomic_store(&p->ev_get, at + 1); return true;
}
static const ScreenBackend screen_ban = { kid_open, kid_present, kid_poll };

// ---- chủ: ghép lên màn hình, chia thao tác, dọn tiến trình chết ----
static void to_events(int p, const ScreenEvent *e) {
    if (p < 0) return;
    BanProc *t = &sh->proc[p]; const u32 at = atomic_load(&t->ev_put);
    if (at - atomic_load(&t->ev_get) >= (e->type == SE_MOVE || e->type == SE_RELATIVE ? EVENTS - 64u : (u32)EVENTS)) return; // đầy thì bỏ bước dời chuột trước
    t->ev[at % EVENTS] = *e; atomic_store(&t->ev_put, at + 1); ring(p);
}
static int proc_of(u32 h) { lock(); const int s = find(h), p = s < 0 ? -1 : owner_slot((i32)sh->win[s].w.pid); unlock(); return p; }
static void route(const ScreenEvent *e) {
    static u32 held; static int grab = -1; static struct { int p; } key[256]; // phím nhả phải về đúng nơi đã nhấn
    const int act = proc_of(ban_active());
    if (e->type == SE_MOVE) {
        ban_set_cursor((Pt){ e->x, e->y });
        const int p = held && grab >= 0 ? grab : proc_of(ban_at(e->x, e->y));
        to_events(p >= 0 ? p : act, e);
    } else if (e->type == SE_BUTTON) {
        const u32 bit = 1u << MIN(e->button, 4); const Pt c = ban_cursor();
        if (e->down && !held) grab = proc_of(ban_at(c.x, c.y));
        held = e->down ? held | bit : held & ~bit;
        to_events(grab, e);
    } else if (e->type == SE_KEY) {
        const int k = e->key & 255;
        if (e->down) key[k].p = act + 1;
        to_events(!e->down && key[k].p ? key[k].p - 1 : act, e);
        if (!e->down) key[k].p = 0;
    } else to_events(act, e);
}
static void sweep(void) { // dọn những gì tiến trình chết để lại
    static struct { i32 pid; } dead[BAN_PROCS]; int n = 0; bool lost = false;
    for (int i = 0; i < BAN_PROCS; i++) { const i32 p = atomic_load(&sh->proc[i].pid); if (p && gone(p)) dead[n++].pid = p; }
    if (!n) return;
    lock();
    const u32 was = sh->active;
    for (int d = 0; d < n; d++) {
        const i32 pid = dead[d].pid; const int slot = owner_slot(pid);
        for (int i = 0; i < sh->order_n;) if (sh->win[sh->order[i]].w.pid == (u32)pid) drop_at(i); else i++;
        for (int i = 0; i < CALLS; i++) {
            Call *k = &sh->call[i]; const u32 s = atomic_load(&k->state);
            if (s == C_FREE) continue;
            if (k->from == pid) { atomic_store(&k->left, true); if (s == C_DONE || s == C_FILL) call_empty(i); }
            else if (k->to == slot && s != C_DONE) { k->r = 0; if (atomic_load(&k->left)) call_empty(i); else atomic_store(&k->state, C_DONE); }
        }
        if (sh->mode_pid == pid) { sh->w = sh->base_w; sh->h = sh->base_h; sh->mode_pid = 0; }
        if (slot >= 0) { BanProc *p = &sh->proc[slot]; atomic_store(&p->post_get, atomic_load(&p->post_put)); atomic_store(&p->ev_get, atomic_load(&p->ev_put)); atomic_store(&p->pid, 0); }
    }
    lost = was && !sh->active;
    u32 next = 0;
    for (int i = 0; i < sh->order_n && lost && !next; i++) { const BanWin *w = &sh->win[sh->order[i]].w; if (w->flags & BAN_SHOWN && !(w->style & 0x28000000) && !(w->ex & 0x8000080)) next = w->h; }
    unlock();
    if (next) ban_call(next, BAN_ACTIVATE, 0, 0, true, false, NULL, 0);
    for (int i = 0; i < BAN_PROCS; i++) if (atomic_load(&sh->proc[i].pid)) ring(i); // ai đang chờ tiến trình chết thì xem lại
    ban_changed();
}
static void *host_main(void *arg) {
    (void)arg; u32 *px = NULL, seen = 0; int w = 0, h = 0; u64 frame = 0; double swept = 0;
    if (!base->open(sh->w, sh->h)) fprintf(stderr, "vigil: mặt bàn không mở được màn hình\n");
    for (;;) {
        const u32 bell = atomic_load(&sh->poke);
        for (ScreenEvent e; base->poll(&e);) route(&e);
        const u32 now = atomic_load(&sh->change);
        if (now != seen) {
            static Layer l[64];
            seen = now;
            if (sh->w != w || sh->h != h || !px) { w = sh->w; h = sh->h; free(px); px = malloc((size_t)w * (size_t)h * 4); if (!px) { w = 0; usleep(100000); continue; } }
            const int n = layers(l, 64, w, h);
            const Layer *t = n == 1 ? l : NULL;
            const u32 *only = t && t->w.alpha == 255 && !(t->w.flags & (BAN_KEYED | BAN_PIXEL | BAN_SHAPED)) && t->w.wr.l <= 0 && t->w.wr.t <= 0 && t->w.wr.l + t->pw >= w && t->w.wr.t + t->ph >= h ? (const u32 *)(const void *)pic(t->s, t->i) : NULL;
            if (only) base->present(only - (ptrdiff_t)t->w.wr.t * t->pw - t->w.wr.l, w, h, t->pw * 4, ++frame); // game phủ kín: đưa thẳng, khỏi ghép
            else { paint(px, w, h, l, n); base->present(px, w, h, w * 4, ++frame); }
            layers_free(l, n);
        }
        if (screen_ms() - swept > 250) swept = screen_ms(), sweep();
        fwait(&sh->poke, bell, screen_poll_ms > 0 && screen_poll_ms < 250 ? screen_poll_ms : 250);
    }
    return NULL;
}
void ban_input(void) { if (ban_on && base) poke(); }

static bool run(void *(*fn)(void *), size_t stack) {
    pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, stack);
    const int r = pthread_create(&t, &a, fn, NULL); pthread_attr_destroy(&a); return r == 0;
}
static bool map(int fd) {
    void *p = mmap(NULL, HEAD + (size_t)CALLS * BAN_DATA, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_NORESERVE, fd, 0);
    if (p == MAP_FAILED) return false;
    sh = p; calls = (u8 *)p + HEAD; sh_fd = fd; return true;
}
static void init_once(void) {
    const char *e = getenv("VIGIL_BAN"); bool host = false;
    me = getpid();
    if (e && *e) { const int fd = atoi(e); if (!map(fd) || sh->magic != MAGIC) { if (sh) munmap(sh, HEAD + (size_t)CALLS * BAN_DATA); sh = NULL; } }
    if (!sh) {
        if (!opt_on(OPT_DESK_SHARE)) return;
        const int fd = (int)syscall(SYS_memfd_create, "vigil-ban", 0), up = fd < 0 ? -1 : fcntl(fd, F_DUPFD, 210); char n[16]; // số cao, không đóng khi exec
        if (fd >= 0) close(fd);
        if (up < 0 || ftruncate(up, (off_t)TOTAL) || !map(up)) { fprintf(stderr, "vigil: không mở được mặt bàn chung: %s\n", strerror(errno)); if (up >= 0) close(up); sh = NULL; return; }
        sh->base_w = sh->w = screen_w; sh->base_h = sh->h = screen_h; sh->cursor = (Pt){ screen_w / 2, screen_h / 2 }; sh->auto_answer = screen_auto(); atomic_store(&sh->host, me); sh->magic = MAGIC;
        snprintf(n, sizeof n, "%d", up); setenv("VIGIL_BAN", n, 1);
        host = true;
    }
    if (!host) screen_w = sh->w, screen_h = sh->h;
    lock();
    int s = -1;
    for (int i = 0; i < BAN_PROCS && s < 0; i++) if (!atomic_load(&sh->proc[i].pid)) s = i;
    if (s >= 0) atomic_store(&sh->proc[s].pid, me);
    unlock();
    if (s < 0) { fprintf(stderr, "vigil: mặt bàn đã đủ %d tiến trình\n", BAN_PROCS); return; }
    ban_slot = s;
    if (host) base = screen_backend;
    screen_backend = &screen_ban;
    ban_on = true;
    if (!run(listen_main, 256 << 10) || (host && !run(host_main, 512 << 10))) { ban_on = false; atomic_store(&sh->proc[s].pid, 0); if (host) screen_backend = base; }
}
void ban_init(void) { screen_init(); static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, init_once); }
static _Atomic i32 kids[64];
void ban_kid(int pid) { for (int i = 0; i < 64; i++) { i32 k = atomic_load(&kids[i]); if ((!k || gone(k)) && atomic_compare_exchange_strong(&kids[i], &k, pid)) return; } }
bool ban_linger(bool cut) {
    if (!ban_on || !base || me != getpid()) return false; // bản fork đang chờ exec không phải chủ
    int n = 0;
    lock();
    for (int i = 0; i < sh->order_n;) if (sh->win[sh->order[i]].w.pid == (u32)me) drop_at(i); else i++;
    unlock();
    for (int i = 0; i < BAN_PROCS; i++) { const i32 p = atomic_load(&sh->proc[i].pid); if (p && p != me && !gone(p)) { n++; if (cut) kill(p, SIGKILL); } }
    for (int i = 0; i < 64; i++) { const i32 p = atomic_load(&kids[i]); if (p && !gone(p)) { n++; if (cut) kill(p, SIGKILL); } } // vừa fork, chưa kịp vào mặt bàn
    ban_changed();
    return n > 0;
}
