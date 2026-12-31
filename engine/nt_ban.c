// Vùng chung của mặt bàn: xem nt_ban.h. Mọi thứ ở đây sống được khi một tiến trình chết ngang bất cứ lúc nào:
// khoá có tên người giữ, ô của tiến trình chết được dọn, người đang chờ nó được trả lời.
#define _GNU_SOURCE
#include "nt_ban.h"
#include "nt_obj.h"
#include "frame_probe.h"
#include "toi_uu.h"
#include <errno.h>
#include <fcntl.h>
#include <linux/futex.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

enum { MAGIC = 0x334e4142, POSTS = 1024, EVENTS = 256, CALLS = 64, PICS = 2, BACK = 0x1d2733 };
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
    u32 pid, h, id, msg, version, cookie;
    u8 guid[16];
    bool hidden;
    u16 label[128];
} TrayIcon;
typedef struct { u32 serial; TrayIcon icons[32]; } Tray;
typedef struct { u32 code, elapsed_ms; bool restore; } LaunchNotice;
enum { NOTICE_CAP = 16 };
typedef struct {
    u32 magic; bool auto_answer; _Atomic i32 lock;                     // pid đang giữ, 0 là trống
    _Atomic i32 host; _Atomic u32 change, poke, table; // change: đếm lần đổi. poke: chủ chờ ở đây. table: danh sách cửa sổ đổi, thanh dưới của app chờ ở đây
    i32 base_w, base_h, w, h, mode_pid;
    u32 active; Pt cursor;
    i32 order_n; u16 order[BAN_WINS];
    BanProc proc[BAN_PROCS]; Slot win[BAN_WINS]; BanWin children[BAN_WINS]; Call call[CALLS];
    struct Binding { u32 child,parent,root,source_pid,target_pid; } bindings[BAN_PROCS];
    Tray tray;
    // Fixed-size metadata only. Guest stderr can belong to an installer
    // or launcher pipe. Only the compositor host writes its own session log.
    u32 notice_count, notice_lost;
    LaunchNotice notices[NOTICE_CAP];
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

// Local to the launcher process. Ticket validation and the empty desktop
// check run under the table lock, including a second check on the GUI thread.
static bool return_enabled;
static struct {
    u32 h, child_code;
    u64 serial, started, hidden, due, expires;
} back;
static void forget_launcher(void) {
    back.h = back.child_code = 0;
    back.started = back.hidden = back.due = back.expires = 0;
    ++back.serial;
}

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
static void table(void) { atomic_fetch_add(&sh->table, 1); fwake(&sh->table); }
void ban_changed(void) { atomic_fetch_add(&sh->change, 1); poke(); }

static u8 *pic(int s, int i) {
    pthread_mutex_lock(&pics_mu);
    if (!pics[s]) {
        // Native compositor storage is never exposed as a guest pointer.
        // Keep it outside the constrained WOW32 allocator on both ends.
        void *p = (mmap)(NULL, PICS * PIC, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_NORESERVE, sh_fd, (off_t)(HEAD + (size_t)CALLS * BAN_DATA + (size_t)s * PICS * PIC));
        if (p==MAP_FAILED && getenv("VIGIL_HISTORY")) {
            static unsigned failures;
            if (failures++<4) fprintf(stderr,"[B46] framebuffer mmap slot=%d errno=%d\n",s,errno);
        }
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
    if (back.h && back.h == sh->win[s].w.h) forget_launcher();
    sh->order_n--; memmove(sh->order + k, sh->order + k + 1, (size_t)(sh->order_n - k) * sizeof(sh->order[0]));
    if (sh->active == sh->win[s].w.h) sh->active = 0;
    table(); sh->win[s].w.h = 0; sh->win[s].drawn = false; sh->win[s].size[0].w = sh->win[s].size[1].w = 0;
    fallocate(sh_fd, FALLOC_FL_PUNCH_HOLE | FALLOC_FL_KEEP_SIZE, (off_t)(HEAD + (size_t)CALLS * BAN_DATA + (size_t)s * PICS * PIC), (off_t)(PICS * PIC)); // trả RAM của ảnh
}

// ---- cửa sổ ----
// Child HWNDs are addressable, but never enter desktop composition or Z order.
static BanWin *child_slot(u32 h, bool create) {
    BanWin *empty = NULL;
    for (int i = 0; i < BAN_WINS; i++) {
        BanWin *b = &sh->children[i];
        if (h && b->h == h) return b;
        if (!b->h && !empty) empty = b;
    }
    return create ? empty : NULL;
}
static void drop_children(u32 pid) {
    for (int i = 0; i < BAN_WINS; i++)
        if (sh->children[i].pid == pid) sh->children[i].h = 0;
    for (int i=0;i<BAN_PROCS;i++) {
        struct Binding *b=&sh->bindings[i];
        if (b->source_pid==pid || b->target_pid==pid) *b=(struct Binding){0};
    }
}
bool ban_child_put(const BanWin *w) {
    lock();
    BanWin *b = child_slot(w->h, true);
    if (b) *b = *w;
    unlock();
    return b != NULL;
}
static const BanWin *lookup_window(u32 h) {
    int s = find(h);
    return s >= 0 ? &sh->win[s].w : child_slot(h,false);
}
static int top_slot(u32 h) {
    for (int depth=0; depth<32 && h; ++depth) {
        int s=find(h);
        if (s>=0) return s;
        BanWin *b=child_slot(h,false);
        if (!b) break;
        h=b->owner;
    }
    return -1;
}
// Bind only an explicit cross-process SetParent inside this shared desktop.
bool ban_bind_visual(u32 child,u32 parent,u32 *old) {
    if (!ban_on || !ban_foreign(child)) return false;
    lock();
    const BanWin *c=lookup_window(child), *p=lookup_window(parent);
    int s=top_slot(parent);
    bool ok=c && p && p->pid==(u32)me && c->pid!=p->pid && s>=0;
    if (ok) {
        // One GPU process can own several independent browser views. Index
        // the fixed-size table by child window, not by process. Repeating
        // SetParent must not discard the last frame of a paused renderer.
        struct Binding *slot=NULL;
        for (int i=0;i<BAN_PROCS;i++) {
            struct Binding *b=&sh->bindings[i];
            if (b->child==child) { slot=b; break; }
            if (!b->child && !slot) slot=b;
        }
        if (!slot) ok=false;
        else {
            const bool same=slot->child==child && slot->source_pid==c->pid;
            const u32 frame=same && slot->target_pid==p->pid ? slot->root : 0;
            *old=same ? slot->parent : c->owner;
            *slot=(struct Binding){child,parent,frame,c->pid,p->pid};
        }
    }
    unlock();
    if (ok) ban_changed();
    return ok;
}
bool ban_publish_visual(u32 child,u32 root,const u32 *px,int w,int h,int pitch) {
    if (!ban_on || !child) return false;
    lock();
    int s=find(root);
    bool ok=false;
    if (s>=0 && sh->win[s].w.pid==(u32)me && !(sh->win[s].w.flags & BAN_SHOWN)) {
        for (int i=0;i<BAN_PROCS;i++) {
            struct Binding *b=&sh->bindings[i];
            if (b->child!=child || b->source_pid!=(u32)me) continue;
            const BanWin *c=lookup_window(child);
            if (c && c->pid==(u32)me) { b->root=root; ok=true; }
            break;
        }
    }
    unlock();
    if (ok) {
        ban_picture(root,px,w,h,pitch,NULL);
        ban_changed();
    }
    return ok;
}
bool ban_get(u32 h, BanWin *o) {
    lock();
    const int s = find(h);
    const BanWin *b = s >= 0 ? &sh->win[s].w : child_slot(h, false);
    if (b) *o = *b;
    unlock();
    return b != NULL;
}
static bool launch_window(const BanWin *w) {
    return w->pid == (u32)me && !w->owner && !(w->flags & BAN_MSG) &&
        !(w->style & 0x40000000u) && !(w->ex & 0x08000080u) && // child, noactivate, tool
        (i64)w->wr.r - w->wr.l >= 160 && (i64)w->wr.b - w->wr.t >= 100;
}
static void track_launcher(const BanWin *o, const BanWin *w) {
    if (w->h == back.h && (w->flags & BAN_SHOWN) && back.hidden) forget_launcher();
    if (o->h != w->h || !(o->flags & BAN_SHOWN) || (w->flags & BAN_SHOWN) ||
        !launch_window(o) || (sh->active != o->h && back.h != o->h)) return;
    if (back.h != o->h) { forget_launcher(); back.h = o->h; }
    back.hidden = (u64)screen_ms();
}
u64 ban_begin_launch(void) {
    if (!ban_on || !return_enabled) return 0;
    lock();
    u64 ticket = 0, now = (u64)screen_ms();
    const int s = find(sh->active);
    const BanWin *w = s >= 0 ? &sh->win[s].w : NULL;
    if (w && (w->flags & BAN_SHOWN) && launch_window(w)) {
        forget_launcher();
        back.h = w->h;
    } else if (!back.h || !back.hidden || now > back.hidden + 2000 || back.started) {
        unlock();
        return 0;
    }
    back.started = now;
    ticket = ++back.serial;
    unlock();
    return ticket;
}
// Called under the desktop table lock. Never do I/O under that lock.
static void launch_notice(u32 code, u64 now, bool restore) {
    const int host = owner_slot(atomic_load(&sh->host));
    if (host < 0) return;
    u32 n = sh->notice_count;
    if (n < NOTICE_CAP) {
        sh->notices[n] = (LaunchNotice){code, (u32)(now - back.started), restore};
        sh->notice_count = n + 1;
    } else sh->notice_lost++;
    ring(host);
}
void ban_end_launch(u64 ticket, u32 code) {
    if (!ticket || !code) return;
    const u64 now = (u64)screen_ms();
    lock();
    const bool arm = ticket == back.serial && now <= back.started + 60000;
    if (arm) {
        back.child_code = code;
        launch_notice(code, now, false);
        back.due = now + 1800; // let the launcher handle the exit first
        back.expires = back.due + 5000;
    }
    unlock();
    if (arm) ring(ban_slot);
}
static bool empty_for_return(u64 now) { // called under lock
    if (!back.h || !back.hidden || !back.expires || now > back.expires ||
        back.hidden + 2000 < back.started || back.hidden > back.started + 6000) return false;
    const int s = find(back.h);
    if (s < 0) return false;
    const BanWin *w = &sh->win[s].w;
    if (w->pid != (u32)me || w->owner || (w->style & 0x08000000u) || (w->ex & 0x08000080u)) return false;
    for (int i = 0; i < sh->order_n; i++) {
        const BanWin *b = &sh->win[sh->order[i]].w;
        if ((b->flags & BAN_SHOWN) && !(b->flags & BAN_MSG) && b->alpha &&
            b->wr.r > 0 && b->wr.b > 0 && b->wr.l < sh->w && b->wr.t < sh->h &&
            b->wr.l < b->wr.r && b->wr.t < b->wr.b) return false;
    }
    return true;
}
bool ban_take_return(u32 h, u64 ticket) {
    lock();
    const bool match = h == back.h && ticket == back.serial && !back.due;
    const u64 now = (u64)screen_ms();
    const bool ok = match && back.child_code && empty_for_return(now);
    if (ok) launch_notice(back.child_code, now, true);
    if (match) forget_launcher();
    unlock();
    return ok;
}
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
    if (s < BAN_WINS) {
        const BanWin *o = &sh->win[s].w;
        if (o->h != w->h || o->style != w->style || o->ex != w->ex || o->owner != w->owner || (o->flags ^ w->flags) & BAN_SHOWN || memcmp(o->title, w->title, sizeof w->title)) table();
        if (return_enabled) track_launcher(o, w);
        sh->win[s].w = *w;
    }
    unlock();
}
static void remove_window(u32 h, bool moving) {
    lock();
    BanWin *w=child_slot(h,false);
    if (w) w->h=0;
    for (int i=0;i<BAN_PROCS;i++) {
        struct Binding *b=&sh->bindings[i];
        if (!moving && (b->child==h || b->parent==h)) *b=(struct Binding){0};
        else if (b->root==h) b->root=0;
    }
    for (int i=0;i<sh->order_n;i++) if (sh->win[sh->order[i]].w.h==h) { drop_at(i); break; }
    unlock();
    ban_changed();
}
void ban_drop(u32 h) { remove_window(h,false); }
void ban_reparent(u32 h) { remove_window(h,true); }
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
        table();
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
u32 ban_set_active(u32 h, u32 from) { lock(); const u32 was = sh->active; if (!from || from == was) sh->active = h; if (sh->active != was) table(); unlock(); return was; }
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
    FRAME_PROBE("publish",h,px,w,h_,pitch);
    opt_count(OPT_DESK_SHARE, (u64)cw * (u64)ch * 4);
}
// Khung sáng (screen_top): viền để nắm kéo thì không vẽ, góc bo, bóng đổ mềm. Chỉ cho cửa sổ có tiêu đề.
enum { ROUND = 10, SHADE = 26 };
static bool soft_look(const BanWin *w) { return screen_top && (w->style & 0xc00000) == 0xc00000 && !(w->style & 0x40000000) && w->alpha == 255 && !(w->flags & (BAN_KEYED | BAN_PIXEL | BAN_SHAPED)); }
static Rect seen_of(const BanWin *w) { // phần thấy được, toạ độ màn hình
    if (!soft_look(w)) return w->wr;
    const int b = w->style & 0x1000000 ? 8 : w->style & 0x40000 ? 7 : 2; const Rect r = { w->wr.l + b, w->style & 0x1000000 ? MAX(w->wr.t, screen_top) : w->wr.t, w->wr.r - b, w->wr.b - b };
    return rect_empty(r) ? w->wr : r;
}
static u32 mix(u32 a, u32 b, u32 k) { return (((a & 0xff00ff) * (256 - k) + (b & 0xff00ff) * k) >> 8 & 0xff00ff) | (((a >> 8 & 0xff) * (256 - k) + (b >> 8 & 0xff) * k) >> 8) << 8 | 0xff000000; } // k: phần của b, 0..256
static int root(int v) { int r = 0; for (int b = 1 << 14; b; b >>= 1) if ((r + b) * (r + b) <= v) r += b; return r; }
static void shade(u32 *px, int w, int h, Rect r, bool lit) { // bóng: xa mép thì nhạt theo bình phương; ở góc dùng khoảng cách tròn
    static u8 fall[2][(SHADE + ROUND) * 16 + 1]; static bool made;
    if (!made) { for (int i = 0; i <= (SHADE + ROUND) * 16; i++) { const int d = MAX(0, (SHADE + ROUND) * 16 - i); for (int k = 0; k < 2; k++) fall[k][i] = (u8)((i64)d * d * (k ? 96 : 52) / ((i64)(SHADE + ROUND) * 16 * (SHADE + ROUND) * 16)); } made = true; }
    const Rect in = { r.l + ROUND, r.t + ROUND + 8, r.r - ROUND, r.b - ROUND + 8 }, out = rect_and((Rect){ r.l - SHADE, r.t - SHADE + 8, r.r + SHADE, r.b + SHADE + 8 }, (Rect){ 0, 0, w, h });
    for (int y = out.t; y < out.b; y++) {
        const int dy = y < in.t ? in.t - y : y >= in.b ? y - in.b + 1 : 0; u32 *d = px + (size_t)y * (size_t)w;
        for (int x = out.l; x < out.r; x++) {
            if (y >= r.t + ROUND && y < r.b - ROUND && x == MAX(r.l, out.l)) { x = r.r - 1; continue; } // dưới cửa sổ thì khỏi vẽ
            const int dx = x < in.l ? in.l - x : x >= in.r ? x - in.r + 1 : 0, at = dx && dy ? root((dx * dx + dy * dy) * 256) : (dx + dy) * 16;
            if (at <= (SHADE + ROUND) * 16) d[x] = mix(d[x], 0, fall[lit][at]);
        }
    }
}
static void soft_paint(u32 *px, int w, int h, const BanWin *b, const u32 *p, int pw, int ph) {
    const Rect v = seen_of(b), r = rect_and(v, rect_and((Rect){ b->wr.l, b->wr.t, b->wr.l + pw, b->wr.t + ph }, (Rect){ 0, 0, w, h })); const bool big = b->style & 0x1000000;
    if (!big) shade(px, w, h, v, b->h == sh->active);
    for (int y = r.t; y < r.b && r.l < r.r; y++) {
        const u32 *s = p + (ptrdiff_t)(y - b->wr.t) * pw - b->wr.l; u32 *d = px + (size_t)y * (size_t)w; const int e = big ? ROUND : MIN(y - v.t, v.b - 1 - y); int a = r.l, z = r.r;
        if (e < ROUND) { // hàng nằm trong góc bo: 16 phần mỗi điểm
            const int dy = 2 * (ROUND - e) - 1, off = ROUND * 16 - root(ROUND * ROUND * 256 - dy * dy * 64), n = off / 16; const u32 k = (u32)(16 - off % 16) * 16;
            if (v.l + n >= a) { a = v.l + n + 1; if (v.l + n < z) d[v.l + n] = mix(d[v.l + n], s[v.l + n], k); }
            if (v.r - 1 - n < z) { z = v.r - 1 - n; if (z >= a) d[z] = mix(d[z], s[z], k); }
        }
        if (z > a) memcpy(d + a, s + a, (size_t)(z - a) * 4);
    }
}
static _Atomic i32 held_pid[16]; // chương trình vừa mở: app đang bay tấm kính tới, cửa sổ hiện ra khi tấm kính tới nơi
static bool held(u32 pid) { for (int i = 0; i < 16; i++) if (atomic_load_explicit(&held_pid[i], memory_order_relaxed) == (i32)pid) return true; return false; }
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
        if (!(t->w.flags & BAN_SHOWN) || held(t->w.pid) || rect_empty(rect_and(t->w.wr, (Rect){ 0, 0, w, h }))) continue;
        const int i = (int)t->front;
        // A browser can move the child from a temporary hidden host to
        // its main window without issuing SetParent again in the GPU process.
        for (int jx=0;jx<BAN_PROCS && n+1<max;jx++) {
            const struct Binding *b=&sh->bindings[jx];
            if (!b->root || b->target_pid!=t->w.pid || top_slot(b->parent)!=s) continue;
            int src=find(b->root);
            const BanWin *p=lookup_window(b->parent), *c=lookup_window(b->child);
            if (src>=0 && p && c && c->pid==b->source_pid && p->pid==b->target_pid &&
                c->pid==sh->win[src].w.pid && sh->win[src].drawn &&
                (p->flags & BAN_SHOWN) && !(sh->win[src].w.flags & BAN_SHOWN)) {
                Slot *v=&sh->win[src];
                int j=(int)v->front;
                BanWin layer={.h=v->w.h,.alpha=255,.wr=rect_and(p->cr,t->w.cr)};
                if (!rect_empty(layer.wr)) {
                    layer.flags=BAN_SHAPED;
                    layer.shape_n=1;
                    layer.shape[0]=(Rect){0,0,layer.wr.r-layer.wr.l,layer.wr.b-layer.wr.t};
                    l[n++]=(Layer){layer,src,j,v->size[j].w,v->size[j].h};
                    atomic_fetch_add(&v->reading[j],1);
                }
            }
        }
        if (!t->drawn) continue;
        l[n++] = (Layer){ t->w, s, i, t->size[i].w, t->size[i].h };
        atomic_fetch_add(&t->reading[i], 1);
        full = t->w.alpha == 255 && !(t->w.flags & (BAN_KEYED | BAN_PIXEL | BAN_SHAPED)) && !soft_look(&t->w) && t->w.wr.l <= 0 && t->w.wr.t <= 0 && t->w.wr.r >= w && t->w.wr.b >= h && t->size[i].w >= t->w.wr.r - t->w.wr.l && t->size[i].h >= t->w.wr.b - t->w.wr.t;
    }
    unlock();
    return n;
}
static void layers_free(const Layer *l, int n) { while (n--) atomic_fetch_sub(&sh->win[l[n].s].reading[l[n].i], 1); }
static pthread_mutex_t wall_mu = PTHREAD_MUTEX_INITIALIZER; static u32 *wall; static int wall_w, wall_h; // hình nền, chỉ tiến trình chủ có
static void paint(u32 *px, int w, int h, const Layer *l, int n) {
    pthread_mutex_lock(&wall_mu);
    if (wall && wall_w == w && wall_h == h) memcpy(px, wall, (size_t)w * (size_t)h * 4);
    else for (size_t i = 0, k = (size_t)w * (size_t)h; i < k; i++) px[i] = BACK;
    pthread_mutex_unlock(&wall_mu);
    while (n--) {
        const Layer *t = &l[n]; const u32 *p = (const u32 *)(const void *)pic(t->s, t->i); if (!p) continue;
        FRAME_PROBE("layer",t->w.h,p,t->pw,t->ph,t->pw*4);
        if (soft_look(&t->w)) { soft_paint(px, w, h, &t->w, p, t->pw, t->ph); continue; }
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
    if (m->h && (m->h >> 26) >= BAN_PROCS) return false;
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
    if (len < 0 || len > BAN_DATA || (h >> 26) >= BAN_PROCS) return -1;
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

static int utf8(char *o, const u16 *s);
#include "ban_tray.inc"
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
        long wait_ms = 5000;
        u32 restore = 0;
        u64 ticket = 0;
        LaunchNotice notices[NOTICE_CAP];
        u32 count = 0, lost = 0;
        lock();
        const int w = sh->w, h = sh->h;
        if (base && sh->notice_count) {
            count = sh->notice_count > NOTICE_CAP ? NOTICE_CAP : sh->notice_count;
            lost = sh->notice_lost;
            memcpy(notices, sh->notices, count * sizeof *notices);
            sh->notice_count = sh->notice_lost = 0;
            // A console bootstrap may not create its own shared desktop.
            // In that case a redirected GUI child is itself the host.
            if (start_info.captured_stderr) count = lost = 0;
        }
        if (back.due) {
            const u64 now = (u64)screen_ms();
            if (now < back.due) wait_ms = (long)(back.due - now);
            else {
                back.due = 0;
                if (empty_for_return(now)) { restore = back.h; ticket = back.serial; }
                else forget_launcher();
            }
        }
        unlock();
        for (u32 i = 0; i < count; ++i) {
            LaunchNotice *n = &notices[i];
            fprintf(stderr, "%s child_exit=0x%08x elapsed_ms=%u\n",
                    n->restore ? "[R315RETURN] restore requested" : "[R315CHILD] foreground launch",
                    n->code, n->elapsed_ms);
        }
        if (lost) fprintf(stderr, "[R315CHILD] dropped=%u\n", lost);
        if (restore) ban_call(restore, BAN_RETURN, ticket, 0, true, false, NULL, 0);
        if (w != screen_w || h != screen_h) ban_on_mode(w, h);
        gui_wake_all(); // có thao tác mới, hoặc có trả lời
        fwait(&p->bell, v, wait_ms);
        if (atomic_load(&p->bell) == v && gone(atomic_load(&sh->host))) _exit(137); // chủ bị giết ngang: không còn màn hình nào để hiện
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
        tray_forget(&sh->tray, (u32)pid, 0);
        drop_children((u32)pid); for (int i = 0; i < sh->order_n;) if (sh->win[sh->order[i]].w.pid == (u32)pid) drop_at(i); else i++;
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
            if (screen_top) { static int had; lock(); int n = 0; for (int i = 0; i < sh->order_n; i++) { const BanWin *b = &sh->win[sh->order[i]].w; n += b->flags & BAN_SHOWN && soft_look(b); } unlock(); if (n < had) usleep(45000); had = n; } // có cửa sổ vừa biến mất: app kịp đặt ảnh thu về lên trước
            if (sh->w != w || sh->h != h || !px) { w = sh->w; h = sh->h; free(px); px = malloc((size_t)w * (size_t)h * 4); if (!px) { w = 0; usleep(100000); continue; } }
            const int n = layers(l, 64, w, h);
            const Layer *t = n == 1 ? l : NULL;
            const u32 *only = t && !soft_look(&t->w) && t->w.alpha == 255 && !(t->w.flags & (BAN_KEYED | BAN_PIXEL | BAN_SHAPED)) && t->w.wr.l <= 0 && t->w.wr.t <= 0 && t->w.wr.l + t->pw >= w && t->w.wr.t + t->ph >= h ? (const u32 *)(const void *)pic(t->s, t->i) : NULL;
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
    const char *mode = getenv("VIGIL_LAUNCH_RETURN");
    return_enabled = mode && (screen_top ? !strcmp(mode, "desktop") : !strcmp(mode, "1"));
    ban_on = true;
    if (!run(listen_main, 256 << 10) || (host && !run(host_main, 512 << 10))) { ban_on = false; atomic_store(&sh->proc[s].pid, 0); if (host) screen_backend = base; }
}
void ban_init(void) { screen_init(); static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, init_once); }
// ---- cho thanh dưới và bảng chuyển cửa sổ của app: chỉ gọi trong tiến trình chủ ----
u32 ban_wait(u32 seen, int ms) { if (!ban_on) return seen; if (atomic_load(&sh->table) == seen) fwait(&sh->table, seen, ms); return atomic_load(&sh->table); }
static int utf8(char *o, const u16 *s) {
    char *p = o;
    for (int i = 0; i < 255 && s[i]; i++) {
        u32 c = s[i];
        if (c >= 0xd800 && c < 0xdc00 && (s[i + 1] & 0xfc00) == 0xdc00) c = 0x10000 + ((c & 0x3ff) << 10 | (s[++i] & 0x3ff)); else if ((c & 0xf800) == 0xd800) c = 0xfffd;
        if (c < 0x20) c = ' ';
        if (c < 0x80) *p++ = (char)c; else if (c < 0x800) *p++ = (char)(0xc0 | c >> 6), *p++ = (char)(0x80 | (c & 63));
        else if (c < 0x10000) *p++ = (char)(0xe0 | c >> 12), *p++ = (char)(0x80 | (c >> 6 & 63)), *p++ = (char)(0x80 | (c & 63));
        else *p++ = (char)(0xf0 | c >> 18), *p++ = (char)(0x80 | (c >> 12 & 63)), *p++ = (char)(0x80 | (c >> 6 & 63)), *p++ = (char)(0x80 | (c & 63));
    }
    *p = 0; return (int)(p - o);
}
int ban_rows(char *out, int cap) { // mỗi dòng: số hiệu, tiến trình, trạng thái (1 đang chọn, 2 thu nhỏ, 4 phóng to, 8 đổi cỡ được), l, t, r, b, tiêu đề. Trên cùng đứng đầu
    int n = 0;
    if (!ban_on || cap <= 0) return 0;
    out[0] = 0; lock();
    u32 act = sh->active; // hộp thoại đang chọn thì cửa sổ mẹ sáng
    for (int i = 0; i < 16 && act; i++) { const int s = find(act); if (s < 0 || !sh->win[s].w.owner || find(sh->win[s].w.owner) < 0) break; act = sh->win[s].w.owner; }
    for (int i = 0; i < sh->order_n && n < cap - 1200; i++) {
        const BanWin *w = &sh->win[sh->order[i]].w; const bool app = w->ex & 0x40000;
        if (!(w->style & 0x10000000) || w->flags & BAN_MSG || (!app && (w->ex & 0x8000080 || (w->owner && find(w->owner) >= 0)))) continue; // như thanh tác vụ của Windows
        const Rect r = seen_of(w);
        n += snprintf(out + n, 200, "%u\t%u\t%d\t%d\t%d\t%d\t%d\t", w->h, w->pid, (w->h == act) | (w->style & 0x20000000 ? 2 : 0) | (w->style & 0x1000000 ? 4 : 0) | (w->style & 0x40000 ? 8 : 0), r.l, r.t, r.r, r.b);
        n += utf8(out + n, w->title); out[n++] = '\n'; out[n] = 0;
    }
    unlock();
    return n;
}
void ban_do_rect(u32 h, int what, int l, int t, int rr, int b) {
    BanWin w;
    if (what == BAN_DO_HOLD || what == BAN_DO_FREE) { for (int i = 0; i < 16; i++) { i32 was = what == BAN_DO_HOLD ? 0 : (i32)h; if (atomic_compare_exchange_strong(&held_pid[i], &was, what == BAN_DO_HOLD ? (i32)h : 0) && what == BAN_DO_HOLD) break; } if (ban_on) ban_changed(); return; }
    if (!ban_on || !ban_get(h, &w)) return;
    const bool small = w.style & 0x21000000;
    if (what == BAN_DO_FRONT) ban_call(h, BAN_ACTIVATE, 0, 0, true, false, NULL, 0);
    else if (what == BAN_DO_SMALL) ban_call(h, BAN_SHOW, 6, 0, true, false, NULL, 0);
    else if (what == BAN_DO_FULL) ban_call(h, BAN_SHOW, w.style & 0x1000000 ? 9 : 3, 0, true, false, NULL, 0);
    else if (what == BAN_DO_CLOSE) ban_post(&(BanPost){ h, 0, 0x112, 0xf060, 0 }); // WM_SYSCOMMAND, SC_CLOSE
    else if (what == BAN_DO_KILL) kill((pid_t)w.pid, SIGKILL);
    else if (what == BAN_DO_PLACE) {
        const Rect s = (w.style &= ~0x1000000u, seen_of(&w)), r = { l - (s.l - w.wr.l), MAX(t, screen_top), rr + (w.wr.r - s.r), b + (w.wr.b - s.b) }; // khung thấy được nằm khít chỗ được giao
        if (small) ban_call(h, BAN_SHOW, 9, 0, true, false, NULL, 0);
        const i32 v[5] = { r.l, r.t, r.r - r.l, r.b - r.t, w.style & 0x40000 ? 4 : 5 }; // SWP_NOZORDER; cửa sổ cỡ cố định thì chỉ dời chỗ
        ban_call(h, BAN_POS, 0, 0, true, false, v, sizeof v); ban_call(h, BAN_ACTIVATE, 0, 0, true, false, NULL, 0);
    }
}
bool ban_thumb(u32 h, u32 *px, int w, int k) { // ảnh nhỏ của một cửa sổ, vừa khít w × k, mỗi điểm là trung bình của 4 mẫu
    if (!ban_on || w <= 0 || k <= 0) return false;
    lock();
    const int s = find(h); int i = 0, sw = 0, sh_ = 0, ox = 0, oy = 0, cw = 0, ch = 0;
    if (s >= 0 && sh->win[s].drawn) { i = (int)sh->win[s].front; sw = sh->win[s].size[i].w; sh_ = sh->win[s].size[i].h; const Rect a = sh->win[s].w.wr, v = seen_of(&sh->win[s].w); ox = MIN(MAX(v.l - a.l, 0), sw - 1); oy = MIN(MAX(v.t - a.t, 0), sh_ - 1); cw = MIN(v.r - v.l, sw - ox); ch = MIN(v.b - v.t, sh_ - oy); atomic_fetch_add(&sh->win[s].reading[i], 1); }
    unlock();
    if (sw <= 0) return false;
    const u32 *p = (const u32 *)(const void *)pic(s, i);
    for (int y = 0; y < k && p; y++) for (int x = 0; x < w; x++) {
        const int x0 = ox + (4 * x + 1) * cw / (4 * w), x1 = ox + (4 * x + 3) * cw / (4 * w), y0 = oy + (4 * y + 1) * ch / (4 * k), y1 = oy + (4 * y + 3) * ch / (4 * k);
        const u32 a = p[(size_t)y0 * (size_t)sw + (size_t)x0], b = p[(size_t)y0 * (size_t)sw + (size_t)x1], c = p[(size_t)y1 * (size_t)sw + (size_t)x0], d = p[(size_t)y1 * (size_t)sw + (size_t)x1];
        const u32 rb = ((a & 0xff00ff) + (b & 0xff00ff) + (c & 0xff00ff) + (d & 0xff00ff)) >> 2 & 0xff00ff, g = ((a >> 8 & 0xff) + (b >> 8 & 0xff) + (c >> 8 & 0xff) + (d >> 8 & 0xff)) >> 2;
        px[y * w + x] = 0xff000000 | rb | g << 8;
    }
    atomic_fetch_sub(&sh->win[s].reading[i], 1);
    return p != NULL;
}
bool ban_wall(const u32 *px, int w, int h) {
    u32 *n = px && w > 0 && h > 0 && w <= BAN_MAX_W && h <= BAN_MAX_H ? malloc((size_t)w * (size_t)h * 4) : NULL;
    if (px && !n) return false;
    if (n) memcpy(n, px, (size_t)w * (size_t)h * 4);
    pthread_mutex_lock(&wall_mu); u32 *old = wall; wall = n; wall_w = w; wall_h = h; pthread_mutex_unlock(&wall_mu);
    free(old); if (ban_on) ban_changed();
    return true;
}
int ban_alive(void) { int n = 0; if (ban_on) for (int i = 0; i < BAN_PROCS; i++) { const i32 p = atomic_load(&sh->proc[i].pid); n += p && p != me && !gone(p); } return n; }

static _Atomic i32 kids[64];
void ban_kid(int pid) { for (int i = 0; i < 64; i++) { i32 k = atomic_load(&kids[i]); if ((!k || gone(k)) && atomic_compare_exchange_strong(&kids[i], &k, pid)) return; } }
bool ban_linger(bool cut) {
    if (!ban_on || !base || me != getpid()) return false; // bản fork đang chờ exec không phải chủ
    int n = 0;
    lock();
    drop_children((u32)me); for (int i = 0; i < sh->order_n;) if (sh->win[sh->order[i]].w.pid == (u32)me) drop_at(i); else i++;
    unlock();
    for (int i = 0; i < BAN_PROCS; i++) { const i32 p = atomic_load(&sh->proc[i].pid); if (p && p != me && !gone(p)) { n++; if (cut) kill(p, SIGKILL); } }
    for (int i = 0; i < 64; i++) { const i32 p = atomic_load(&kids[i]); if (p && !gone(p)) { n++; if (cut) kill(p, SIGKILL); } } // vừa fork, chưa kịp vào mặt bàn
    ban_changed();
    return n > 0;
}
