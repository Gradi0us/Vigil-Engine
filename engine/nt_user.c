// Lõi user32: cửa sổ, hàng đợi thông điệp, nhập liệu, vẽ lại, điều khiển dựng sẵn.
// Mỗi cửa sổ cấp cao nhất có mặt ảnh riêng, màn hình được ghép lúc trình, nên cửa sổ đè nhau không bắt chương trình vẽ lại.
// Mọi WndProc được gọi khi không giữ khoá nào, vì nó có thể quay lại đây hoặc nhảy thẳng ra ngoài.
#define GUI_INTERNAL
#include "screen.h"
#include <errno.h>
#include <stdarg.h>
#include <time.h>

enum {
    WM_CREATE = 1, WM_DESTROY, WM_MOVE, WM_SIZE = 5, WM_ACTIVATE, WM_SETFOCUS, WM_KILLFOCUS, WM_ENABLE = 0xa, WM_SETTEXT = 0xc, WM_GETTEXT, WM_GETTEXTLENGTH, WM_PAINT, WM_CLOSE,
    WM_QUERYENDSESSION, WM_QUIT, WM_QUERYOPEN, WM_ERASEBKGND, WM_SHOWWINDOW = 0x18, WM_ACTIVATEAPP = 0x1c, WM_SETCURSOR = 0x20, WM_MOUSEACTIVATE, WM_GETMINMAXINFO = 0x24,
    WM_DRAWITEM = 0x2b, WM_SETFONT = 0x30, WM_GETFONT, WM_WINDOWPOSCHANGING = 0x46, WM_WINDOWPOSCHANGED, WM_NOTIFYFORMAT = 0x55, WM_STYLECHANGING = 0x7c, WM_STYLECHANGED, WM_DISPLAYCHANGE, WM_GETICON, WM_SETICON,
    WM_NCCREATE = 0x81, WM_NCDESTROY, WM_NCCALCSIZE, WM_NCHITTEST, WM_NCPAINT, WM_NCACTIVATE, WM_GETDLGCODE,
    WM_NCMOUSEMOVE = 0xa0, WM_NCLBUTTONDOWN, WM_NCLBUTTONUP, WM_NCLBUTTONDBLCLK, WM_INPUT = 0xff, WM_KEYDOWN = 0x100, WM_KEYUP, WM_CHAR, WM_DEADCHAR, WM_SYSKEYDOWN, WM_SYSKEYUP, WM_SYSCHAR,
    WM_COMMAND = 0x111, WM_SYSCOMMAND, WM_TIMER, WM_CTLCOLORMSGBOX = 0x132, WM_CTLCOLOREDIT, WM_CTLCOLORLISTBOX, WM_CTLCOLORBTN, WM_CTLCOLORDLG, WM_CTLCOLORSCROLLBAR, WM_CTLCOLORSTATIC,
    WM_MOUSEMOVE = 0x200, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_LBUTTONDBLCLK, WM_RBUTTONDOWN, WM_MBUTTONDOWN = 0x207, WM_MOUSEWHEEL = 0x20a, WM_XBUTTONDOWN, WM_XBUTTONUP, WM_XBUTTONDBLCLK, WM_MOUSEHWHEEL,
    WM_PARENTNOTIFY = 0x210, WM_CAPTURECHANGED = 0x215, WM_ENTERSIZEMOVE = 0x231, WM_EXITSIZEMOVE, WM_MOUSELEAVE = 0x2a3, WM_CUT = 0x300, WM_COPY, WM_PASTE, WM_CLEAR, WM_PRINT = 0x317,
    BM_GETCHECK = 0xf0, BM_SETCHECK, BM_GETSTATE, BM_SETSTATE, BM_SETSTYLE, BM_CLICK, STM_SETIMAGE = 0x172, STM_GETIMAGE,
    EM_GETSEL = 0xb0, EM_SETSEL, EM_GETMODIFY = 0xb8, EM_SETMODIFY, EM_GETLINECOUNT, EM_REPLACESEL = 0xc2, EM_SETLIMITTEXT = 0xc5, EM_SETREADONLY = 0xcf,
};
#define WS_POPUP 0x80000000u
enum { WS_CHILD = 0x40000000, WS_MINIMIZE = 0x20000000, WS_VISIBLE = 0x10000000, WS_DISABLED = 0x8000000, WS_CLIPSIBLINGS = 0x4000000, WS_CLIPCHILDREN = 0x2000000, WS_MAXIMIZE = 0x1000000,
       WS_CAPTION = 0xc00000, WS_BORDER = 0x800000, WS_DLGFRAME = 0x400000, WS_SYSMENU = 0x80000, WS_THICKFRAME = 0x40000, WS_GROUP = 0x20000, WS_MINIMIZEBOX = 0x20000, WS_MAXIMIZEBOX = 0x10000 };
enum { EX_DLGFRAME = 1, EX_NOPARENTNOTIFY = 4, EX_TOPMOST = 8, EX_TRANSPARENT = 0x20, EX_TOOL = 0x80, EX_CLIENTEDGE = 0x200, EX_STATICEDGE = 0x20000, EX_LAYERED = 0x80000, EX_NOACTIVATE = 0x8000000 };
enum { NOSIZE = 1, NOMOVE = 2, NOZORDER = 4, NOREDRAW = 8, NOACTIVATE = 16, FRAMECHANGED = 32, SHOWWINDOW = 64, HIDEWINDOW = 128, NOSENDCHANGING = 1024 };
enum { CAPTION_H = 23, MENU_H = 20 };
enum { RAW_NONE, RAW_MOUSE, RAW_KEY, RAW_CALLBACK }; // Msg.raw & 255, chỉ dùng bên trong

typedef struct { u64 hwnd; u32 message, raw; u64 wp, lp; u32 time; Pt pt; u32 priv; } Msg;                 // MSG
typedef struct { u64 hwnd, after; i32 x, y, cx, cy; u32 flags; } WinPos;                                   // WINDOWPOS
typedef struct { u64 param, inst, menu, parent; i32 cy, cx, y, x, style; u64 name, cls; u32 ex; } Create;  // CREATESTRUCT
typedef struct { Pt reserved, max_size, max_pos, min_track, max_track; } MinMax;                           // MINMAXINFO
typedef struct { u64 dc; u32 erase; Rect r; u32 restore, update; u8 rest[32]; } Paint;                     // PAINTSTRUCT
_Static_assert(sizeof(Msg) == 48 && sizeof(WinPos) == 40 && sizeof(Create) == 80 && sizeof(Paint) == 72, "bố cục Win32");

typedef u64 (*Native)(u32 h, u32 msg, u64 wp, u64 lp, bool uni);
typedef struct Class {
    u16 *name; u32 style; u64 proc, inst, icon, cursor, brush, menu, small; int cls_extra, wnd_extra; u8 *extra; bool uni, system; Native native;
} Class;
typedef struct { Msg *m; int n, cap; } List;
typedef struct Queue Queue;
typedef struct Sent { struct Sent *next; u32 h, msg; u64 wp, lp, result, callback, data; bool uni, done, lost, nowait; Queue *from; } Sent;
struct Queue {
    Queue *next; Thread *t; u32 tid; pthread_cond_t cv; bool woken, quit; int quit_code;
    List posted, input; Sent *sent, *cur; u8 keys[256]; u32 time; Pt pt; u64 extra;
};
typedef struct Prop { struct Prop *next; u16 *name; u64 value; } Prop;
typedef struct Sub { struct Sub *next; u64 proc, id, data; bool dead; } Sub; // SetWindowSubclass
typedef struct Win Win;
struct Win {
    u32 h, idx; bool dying, uni, msgonly, lit, has_update, erase, nc_dirty;
    Win *parent, *child, *next, *owner, *free_next; // child: con trên cùng; next: cửa sổ ngay bên dưới
    Class *cls; Queue *q; u64 proc, id, user, inst, icon, small, menu; u32 style, ex; u16 *title;
    Rect wr, cr, normal, update;                    // wr, cr theo toạ độ client của cha, hoặc của màn hình
    Surf *surf; Rgn shape; bool shaped, per_pixel, keyed; u32 key; u8 alpha;
    u8 *extra; u64 owndc; Prop *props; Sub *subs, *sub_cur; u64 base;
    int scroll[2][4];                               // min, max, trang, vị trí
    u64 font, image; int check, limit, sel0, sel1; bool pushed, inside, modified; // trạng thái của điều khiển dựng sẵn
};

u32 win_gen = 1;
static Win *wins[8192]; static u32 win_n; static u16 win_ver[8192]; static Win *win_free;
static Win *tops;                                   // cửa sổ cấp cao nhất, trên cùng đứng đầu
static Win *focus, *active, *capture;
static Queue *queues;
static Class *classes[1024]; static int class_n;
static u8 async_keys[256];
static Pt cursor; static Rect cursor_clip; static bool clipped; static int cursor_show; static u64 cursor_now;
static Surf *desk; static bool desk_stale = true;
static struct { bool dirty, big, blit; u64 dc; } pend; // việc vẽ chưa lên màn hình
static double last_show;

// ==== gọi qua lại ====
static u64 call_list(u64 fn, int n, va_list v) {
    u64 a[12];
    for (int i = 0; i < n && i < 12; i++) a[i] = va_arg(v, u64);
    return fn ? guest_call(&self->cpu, fn, n, a) : 0;
}
u64 gcall(u64 fn, int n, ...) { va_list v; va_start(v, n); u64 r = call_list(fn, n, v); va_end(v); return r; }
u64 kcall(const char *name, int n, ...) { va_list v; va_start(v, n); u64 r = call_list(api_address("kernel32", name), n, v); va_end(v); return r; }

// ==== chữ ====
static const u16 empty_text[1];
u16 *wdup(const u16 *s) { if (!s) s = empty_text; size_t n = wlen(s); u16 *o = malloc((n + 1) * 2); if (o) memcpy(o, s, n * 2), o[n] = 0; return o; }
u16 *a2wdup(const char *s) { size_t n = s ? a2w(s, -1, NULL, 0) : 0; u16 *o = malloc((n + 1) * 2); if (o) { o[0] = 0; if (n) a2w(s, -1, o, n + 1); } return o; }
char *w2adup(const u16 *s) { size_t n = s ? w2a(s, -1, NULL, 0) : 0; char *o = malloc(n + 1); if (o) { o[0] = 0; if (n) w2a(s, -1, o, n + 1); } return o; }
u16 wlow(u16 c) { return (c >= 'A' && c <= 'Z') || (c >= 0xc0 && c <= 0xde && c != 0xd7) ? c + 32 : c; }
u16 wup(u16 c) { return (c >= 'a' && c <= 'z') || (c >= 0xe0 && c <= 0xfe && c != 0xf7) ? c - 32 : c; }
bool wsame(const u16 *a, const u16 *b) { while (*a && wlow(*a) == wlow(*b)) a++, b++; return wlow(*a) == wlow(*b); }
u16 *text_arg(u64 p, bool wide) { return !p ? NULL : wide ? wdup((const u16 *)p) : a2wdup((const char *)p); }
u64 text_give(const u16 *s, u64 out, int cap, bool wide) {
    if (!out || cap <= 0) return 0;
    if (!s) s = empty_text;
    if (wide) { int n = MIN((int)wlen(s), cap - 1); memcpy((void *)out, s, (size_t)n * 2); ((u16 *)out)[n] = 0; return (u64)n; }
    char *a = w2adup(s);
    int n = a ? MIN((int)strlen(a), cap - 1) : 0;
    if (a) memcpy((void *)out, a, (size_t)n);
    ((char *)out)[n] = 0;
    free(a);
    return (u64)n;
}

// ==== cửa sổ ====
static Win *win_get(u64 h) {
    u32 i = (((u32)h & 0xffff) - 0x100) / 2;
    return (u32)h && i < win_n && wins[i]->h == (u32)h ? wins[i] : NULL;
}
static Win *win_new(void) {
    Win *w = win_free;
    if (w && w->free_next) win_free = w->free_next; // luôn chừa lại một ô, nên số vừa huỷ không dùng lại ngay
    else {
        if (win_n >= 8192 || !(w = calloc(1, sizeof(*w)))) return NULL;
        w->idx = win_n;
        wins[win_n++] = w;
    }
    u32 i = w->idx;
    *w = (Win){ .idx = i, .h = (u32)(++win_ver[i] & 0x7fff) << 16 | (0x100 + i * 2), .alpha = 255, .limit = 30000 };
    return w;
}
static Win **siblings(Win *w) { return w->parent ? &w->parent->child : &tops; }
static void unlink_win(Win *w) { for (Win **p = siblings(w); *p; p = &(*p)->next) if (*p == w) { *p = w->next; w->next = NULL; return; } }
static void link_win(Win *w, u64 after) { // after: 0 trên cùng, 1 dưới cùng, -1 luôn trên, -2 bỏ luôn trên, hoặc một HWND
    Win **p = siblings(w), *a = after > 1 && after < (u64)-2 ? win_get(after) : NULL;
    if (after == (u64)-1) w->ex |= EX_TOPMOST;
    else if (after == (u64)-2 || after == 1) w->ex &= ~(u32)EX_TOPMOST;
    if (a && a != w && a->parent == w->parent) p = &a->next;
    else if (after == 1) while (*p) p = &(*p)->next;
    else if (!w->parent && !(w->ex & EX_TOPMOST)) while (*p && (*p)->ex & EX_TOPMOST) p = &(*p)->next;
    w->next = *p;
    *p = w;
}
static Win *root_of(Win *w) { while (w->parent) w = w->parent; return w; }
static bool vis_style(const Win *w) { for (; w; w = w->parent) if (!(w->style & WS_VISIBLE)) return false; return true; }
static bool shown(const Win *w) { for (; w; w = w->parent) if (!(w->style & WS_VISIBLE) || w->style & WS_MINIMIZE || w->msgonly) return false; return true; }
static Pt client_org(const Win *w) { Pt p = { 0, 0 }; for (; w; w = w->parent) p.x += w->cr.l, p.y += w->cr.t; return p; }
static Rect screen_rect(const Win *w) { Pt p = client_org(w->parent); return rect_move(w->wr, p.x, p.y); }
static int width(Rect r) { return r.r - r.l; }
static int height(Rect r) { return r.b - r.t; }
static Rect client_box(const Win *w) { return (Rect){ 0, 0, width(w->cr), height(w->cr) }; }
static Rect screen_box(void) { return (Rect){ 0, 0, screen_w, screen_h }; }
bool win_rects(u64 h, Rect *window, Rect *client) {
    gui_lock();
    Win *w = win_get(h);
    if (w) { Pt o = client_org(w); *window = screen_rect(w); *client = rect_move(client_box(w), o.x, o.y); }
    gui_unlock();
    return w != NULL;
}
static void changed(void) { win_gen++; desk_stale = true; pend.dirty = true; }

static bool has_surf(Win *w) { // chỉ cho cửa sổ gốc
    int W = width(w->wr), H = height(w->wr);
    if (W <= 0 || H <= 0) return false;
    if (w->surf && w->surf->w == W && w->surf->h == H) return true;
    Surf *s = surf_new(W, H);
    if (!s) return false;
    for (int y = 0; w->surf && y < MIN(H, w->surf->h); y++)
        memcpy(s->top + (ptrdiff_t)y * s->pitch, w->surf->top + (ptrdiff_t)y * w->surf->pitch, (size_t)MIN(W, w->surf->w) * 4);
    surf_unref(w->surf);
    w->surf = s;
    return true;
}

static void compose_desk(void);
bool win_target(u32 h, bool whole, Surf **s, Pt *org, Pt *size, Rgn *vis) {
    if (!h || h == DESKTOP) {
        if (!desk || desk_stale) compose_desk();
        *s = desk; *org = (Pt){ 0, 0 }; *size = (Pt){ screen_w, screen_h };
        rgn_set(vis, screen_box());
        return desk != NULL;
    }
    Win *w = win_get(h);
    if (!w) return false;
    Win *top = root_of(w);
    Pt o = client_org(w), base = client_org(w->parent);
    Rect r = rect_move(whole ? w->wr : w->cr, base.x, base.y);
    *org = (Pt){ r.l - top->wr.l, r.t - top->wr.t };
    *size = (Pt){ width(r), height(r) };
    vis->n = 0;
    if (!shown(w) || !has_surf(top)) return false;
    *s = top->surf;
    rgn_set(vis, r);
    for (Win *a = w; a; a = a->parent) {
        Pt p = client_org(a->parent);
        if (a != w) rgn_and_rect(vis, rect_move(a->cr, p.x, p.y));
        if (a->parent && a->style & WS_CLIPSIBLINGS)
            for (Win *b = a->parent->child; b && b != a; b = b->next) if (b->style & WS_VISIBLE) rgn_sub_rect(vis, rect_move(b->wr, p.x, p.y));
    }
    if (w->style & WS_CLIPCHILDREN && !whole) for (Win *b = w->child; b; b = b->next) if (b->style & WS_VISIBLE) rgn_sub_rect(vis, rect_move(b->wr, o.x, o.y));
    rgn_offset(vis, -top->wr.l, -top->wr.t);
    return true;
}

// ==== ghép và trình ====
static bool opaque(const Win *w) { return !w->shaped && !w->per_pixel && !w->keyed && w->alpha == 255; }
static bool covers(const Win *w) { return opaque(w) && w->wr.l <= 0 && w->wr.t <= 0 && w->wr.r >= screen_w && w->wr.b >= screen_h; }

static void blend_row(u32 *restrict d, const u32 *restrict p, int n, const Win *w) {
    for (int x = 0; x < n; x++) {
        u32 a = w->alpha, own = w->per_pixel ? (p[x] >> 24) * a / 255 : w->keyed && (p[x] & 0xffffff) == w->key ? 0 : a;
        u32 m = w->per_pixel ? a : own, k = 255 - own, v = 0; // per_pixel: màu đã nhân sẵn alpha
        for (int s = 16; s >= 0; s -= 8) { u32 q = ((p[x] >> s & 255) * m + (d[x] >> s & 255) * k) / 255; v = v << 8 | MIN(q, 255u); }
        d[x] = v;
    }
}
static void compose_win(const Win *w) {
    Rgn g = { 0 };
    const Surf *s = w->surf;
    rgn_set(&g, (Rect){ 0, 0, s->w, s->h });
    if (w->shaped) rgn_and(&g, &w->shape);
    rgn_offset(&g, w->wr.l, w->wr.t);
    rgn_and_rect(&g, (Rect){ 0, 0, desk->w, desk->h });
    bool plain = !w->per_pixel && !w->keyed && w->alpha == 255;
    for (int i = 0; i < g.n; i++) for (int y = g.r[i].t; y < g.r[i].b; y++) {
        u32 *d = (u32 *)(void *)(desk->top + (ptrdiff_t)y * desk->pitch) + g.r[i].l;
        const u32 *p = (const u32 *)(const void *)(s->top + (ptrdiff_t)(y - w->wr.t) * s->pitch) + (g.r[i].l - w->wr.l);
        if (plain) memcpy(d, p, (size_t)width(g.r[i]) * 4); else blend_row(d, p, width(g.r[i]), w);
    }
    rgn_free(&g);
}
static void compose_desk(void) {
    if (!desk || desk->w != screen_w || desk->h != screen_h) { surf_unref(desk); desk = surf_new(screen_w, screen_h); }
    if (!desk) return;
    Win *order[256];
    int n = 0;
    bool full = false;
    for (Win *w = tops; w && n < 256 && !full; w = w->next) {
        if (!shown(w) || !has_surf(w) || rect_empty(rect_and(w->wr, screen_box()))) continue;
        order[n++] = w;
        full = covers(w);
    }
    if (!full) for (size_t i = 0, k = (size_t)desk->w * (size_t)desk->h; i < k; i++) ((u32 *)(void *)desk->top)[i] = 0x1d2733;
    while (n) compose_win(order[--n]);
    desk_stale = false;
}
static void draw_arrow(void) { // con trỏ chuột vẽ mềm, bật bằng VIGIL_CURSOR=1
    for (int y = 0; y < 17; y++) for (int x = 0; x <= y && x < 12; x++) { // tam giác vuông, viền đen ruột trắng
        int X = cursor.x + x, Y = cursor.y + y;
        if (y > 11 && x > 16 - y) continue;
        if (X < desk->w && Y < desk->h) ((u32 *)(void *)(desk->top + (ptrdiff_t)Y * desk->pitch))[X] = x == 0 || x == y || x == 11 || (y > 11 && x == 16 - y) ? 0 : 0xffffff;
    }
}
static void present(void) {
    static int soft_cursor = -1;
    if (soft_cursor < 0) { const char *e = getenv("VIGIL_CURSOR"); soft_cursor = e && *e == '1'; }
    gui_lock();
    if (!pend.dirty) { gui_unlock(); return; }
    pend.dirty = pend.big = pend.blit = false;
    Surf *s = NULL;
    const u32 *px = NULL;
    for (Win *w = soft_cursor ? NULL : tops; w; w = w->next) { // cửa sổ trên cùng phủ kín thì đưa thẳng mặt ảnh của nó, khỏi chép
        if (!shown(w) || rect_empty(rect_and(w->wr, screen_box()))) continue;
        if (covers(w) && has_surf(w)) {
            s = w->surf;
            px = (const u32 *)(const void *)(s->top + (ptrdiff_t)-w->wr.t * s->pitch) - w->wr.l;
            desk_stale = true; // GetDC(0) phải ghép lại khi cần đọc
        }
        break;
    }
    if (!s) {
        if (desk_stale) compose_desk();
        if (soft_cursor && desk && cursor_show >= 0 && cursor_now) draw_arrow(), desk_stale = true;
        s = desk;
        px = s ? (const u32 *)(const void *)s->top : NULL;
    }
    surf_ref(s);
    int w = screen_w, h = screen_h;
    gui_unlock();
    if (s) screen_show(px, w, h, s->pitch);
    last_show = screen_ms();
    surf_unref(s);
}
void win_flush(bool all) { if (pend.dirty && (all || pend.big)) present(); }

static i64 root_area(u32 h) { Win *w = win_get(h); if (w) w = root_of(w); return w ? (i64)width(w->cr) * height(w->cr) : (i64)screen_w * screen_h; }
void win_blit_begin(u32 h, u64 dc, i64 area) {
    gui_lock();
    bool again = pend.blit && pend.dc == dc && area * 2 >= root_area(h);
    gui_unlock();
    if (again) present(); // chương trình giữ DC mãi và chép khung mới đè khung cũ
}
void win_drawn(u32 h, u64 dc, i64 area, bool blit) {
    screen_touch();
    pend.dirty = true;
    if (h) desk_stale = true;
    if (area * 2 < root_area(h)) return;
    pend.big = true;
    if (blit) pend.blit = true, pend.dc = dc;
}
// Nét vẽ nhỏ được gom tới lúc rảnh hoặc 16 ms, để một loạt nút bấm vẽ lại không thành một loạt khung.
static void released(void) { if (pend.dirty && (pend.big || screen_ms() - last_show > 16)) present(); }

bool gui_present_image(u64 hwnd, const u32 *px, int w, int h, int pitch) {
    gui_lock();
    Surf *t = NULL; Pt org, size; Rgn vis = { 0 };
    bool ok = win_target((u32)hwnd, false, &t, &org, &size, &vis) && w > 0 && h > 0;
    if (ok) {
        Surf in = { .ref = 1, .w = w, .h = h, .pitch = pitch, .top = (u8 *)(uintptr_t)px, .fmt = F32, .bpp = 32 };
        surf_stretch(t, (Rect){ org.x, org.y, org.x + size.x, org.y + size.y }, &in, w != size.x || h != size.y);
        win_drawn((u32)hwnd, 0, (i64)size.x * size.y, false);
        pend.big = true;
    }
    rgn_free(&vis);
    gui_unlock();
    if (ok) present();
    return ok;
}

bool gui_client_size(u64 hwnd, int *w, int *h);
bool gui_client_size(u64 hwnd, int *w, int *h) {
    gui_lock();
    Win *v = win_get(hwnd);
    if (v) { Pt o, s; Surf *t = NULL; Rgn vis = { 0 }; if (win_target((u32)hwnd, false, &t, &o, &s, &vis)) { *w = s.x; *h = s.y; } else *w = *h = 0; rgn_free(&vis); }
    gui_unlock();
    return v != NULL;
}

// ==== hàng đợi ====
static Queue *queue(void) {
    if (self->gui) return self->gui;
    screen_init();
    Queue *q = calloc(1, sizeof(*q));
    if (!q) die("hết bộ nhớ");
    pthread_condattr_t a;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(&q->cv, &a);
    q->t = self; q->tid = self->id;
    gui_lock();
    if (!queues) cursor = (Pt){ screen_w / 2, screen_h / 2 };
    q->next = queues; queues = q;
    self->gui = q;
    gui_unlock();
    return q;
}
const u8 *gui_keys(void) { return queue()->keys; }
static void wake(Queue *q) { q->woken = true; pthread_cond_signal(&q->cv); }
void gui_wake_all(void) { gui_lock(); for (Queue *q = queues; q; q = q->next) wake(q); gui_unlock(); }
static void wait_q(Queue *q, double ms) { // đang giữ khoá đúng một lần
    if (!q->woken && ms > 0) {
        u64 ns = (u64)((screen_ms() + MIN(ms, 1e9)) * 1e6);
        struct timespec t = { (time_t)(ns / 1000000000u), (long)(ns % 1000000000u) };
        pthread_cond_timedwait(&q->cv, gui_mutex(), &t);
    }
    q->woken = false;
}
static u32 now32(void) { return (u32)(u64)screen_ms(); } // cùng gốc với GetTickCount
static bool push(List *l, Msg m) {
    if (l->n >= 10000) return false;
    if (l->n == l->cap) { int cap = l->cap ? l->cap * 2 : 32; Msg *p = realloc(l->m, (size_t)cap * sizeof(Msg)); if (!p) return false; l->m = p; l->cap = cap; }
    l->m[l->n++] = m;
    return true;
}
static void drop(List *l, int i) { l->n--; memmove(l->m + i, l->m + i + 1, (size_t)(l->n - i) * sizeof(Msg)); }
static bool post(Queue *q, u64 h, u32 msg, u64 wp, u64 lp) {
    bool ok = push(&q->posted, (Msg){ .hwnd = h, .message = msg, .wp = wp, .lp = lp, .time = now32(), .pt = cursor });
    wake(q);
    return ok;
}
bool gui_post(u64 h, u32 msg, u64 wp, u64 lp) { gui_lock(); Win *w = win_get(h); bool ok = w && post(w->q, h, msg, wp, lp); gui_unlock(); return ok; }
bool gui_post_thread(u32 tid, u32 msg, u64 wp, u64 lp) {
    gui_lock();
    bool ok = false;
    for (Queue *q = queues; q && !ok; q = q->next) if (q->tid == tid) ok = post(q, 0, msg, wp, lp);
    gui_unlock();
    return ok;
}

// ==== gọi WndProc ====
static u64 def_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni);
static u64 call_raw(u64 proc, u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    static u64 da, dw;
    if (!dw) da = api_address("user32", "DefWindowProcA"), dw = api_address("user32", "DefWindowProcW");
    if (proc && (proc == dw || proc == da)) return def_proc(h, msg, wp, lp, proc == dw);
    for (int i = 0; i < class_n && classes[i] && classes[i]->system; i++) if (classes[i]->proc == proc) return classes[i]->native(h, msg, wp, lp, uni);
    return gcall(proc, 4, (u64)h, (u64)msg, wp, lp);
}
// uni: chuỗi trong lp đang là UTF-16. proc_uni: WndProc muốn UTF-16.
static u64 call_proc(u64 proc, bool proc_uni, u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    if (!proc) return 0;
    if (proc_uni == uni || (msg != WM_SETTEXT && msg != WM_GETTEXT)) return call_raw(proc, h, msg, wp, lp, proc_uni);
    if (msg == WM_SETTEXT) {
        void *t = !lp ? NULL : uni ? (void *)w2adup((const u16 *)lp) : (void *)a2wdup((const char *)lp);
        u64 r = call_raw(proc, h, msg, wp, (u64)t, proc_uni);
        free(t);
        return r;
    }
    u8 *t = calloc(1, (size_t)MIN(wp, 0x1000000) * 4 + 4);
    if (!t) return 0;
    call_raw(proc, h, msg, proc_uni ? wp : wp * 3, (u64)t, proc_uni);
    u16 *w = proc_uni ? wdup((u16 *)(void *)t) : a2wdup((char *)t);
    u64 r = text_give(w, lp, (int)wp, uni);
    free(w); free(t);
    return r;
}

static void run_sent(Queue *q) { // không giữ khoá
    for (;;) {
        gui_lock();
        Sent *s = q->sent;
        if (!s) { gui_unlock(); return; }
        q->sent = s->next;
        Win *w = win_get(s->h);
        u64 proc = w ? w->proc : 0; bool pu = w && w->uni;
        Sent *up = q->cur;
        q->cur = s;
        gui_unlock();
        u64 r = call_proc(proc, pu, s->h, s->msg, s->wp, s->lp, s->uni);
        gui_lock();
        q->cur = up;
        if (!s->done) s->result = r;
        s->done = true;
        bool mine = s->nowait || s->lost;
        if (s->callback && s->from) { // SendMessageCallback: gọi về trên luồng gửi, qua một thông điệp nội bộ
            push(&s->from->posted, (Msg){ .raw = RAW_CALLBACK, .wp = (u64)s });
            mine = false;
        }
        if (s->from && !s->lost) wake(s->from);
        gui_unlock();
        if (mine) free(s);
    }
}
static void enqueue_sent(Queue *to, Sent *s) { Sent **p = &to->sent; while (*p) p = &(*p)->next; *p = s; wake(to); }
static u64 send_cross(Queue *to, u32 h, u32 msg, u64 wp, u64 lp, bool uni, double limit, bool *ok) { // vào với khoá đang giữ, ra thì đã nhả
    Queue *me = queue();
    Sent *s = calloc(1, sizeof(*s));
    if (!s) { gui_unlock(); return 0; }
    *s = (Sent){ .h = h, .msg = msg, .wp = wp, .lp = lp, .uni = uni, .from = me };
    enqueue_sent(to, s);
    double end = screen_ms() + limit;
    while (!s->done) {
        if (me->sent) { gui_unlock(); run_sent(me); gui_lock(); continue; } // trả lời luồng khác trong lúc chờ, nếu không hai bên khoá nhau
        double left = end - screen_ms();
        if (left <= 0) break;
        wait_q(me, left);
    }
    u64 r = s->result;
    bool done = s->done;
    if (!done) s->lost = true;
    me->woken = true; // có thể đã nuốt mất tín hiệu của thông điệp khác
    gui_unlock();
    if (done && !s->lost) free(s);
    if (ok) *ok = done;
    return r;
}
u64 gui_send(u64 h, u32 msg, u64 wp, u64 lp, bool uni) {
    Queue *me = queue();
    gui_lock();
    Win *w = win_get(h);
    if (!w) { gui_unlock(); return 0; }
    if (w->q != me) return send_cross(w->q, (u32)h, msg, wp, lp, uni, 1e15, NULL);
    u64 proc = w->proc; bool pu = w->uni;
    gui_unlock();
    return call_proc(proc, pu, (u32)h, msg, wp, lp, uni);
}
#define send(h, msg, wp, lp) gui_send((h), (msg), (u64)(wp), (u64)(lp), true)
// Báo đổi kích hoạt, tiêu điểm cho cửa sổ của luồng khác thì không chờ: luồng ấy có thể đang ngủ đợi chính luồng này.
static void tell(u64 h, u32 msg, u64 wp, u64 lp) {
    Queue *me = queue();
    gui_lock();
    Win *w = win_get(h);
    bool far = w && w->q != me;
    Sent *s = far ? calloc(1, sizeof(*s)) : NULL;
    if (s) { *s = (Sent){ .h = (u32)h, .msg = msg, .wp = wp, .lp = lp, .uni = true, .nowait = true }; enqueue_sent(w->q, s); }
    gui_unlock();
    if (!far) send(h, msg, wp, lp);
}
static u64 pack(int x, int y) { return ((u32)x & 0xffff) | (u64)((u32)y & 0xffff) << 16; }

// ==== khung viền ====
static Rect frame_of(u32 style, u32 ex, bool menu) { // độ nở ra mỗi phía, theo số của Windows 10
    int b = style & WS_THICKFRAME ? 8 : style & WS_DLGFRAME ? 3 : style & WS_BORDER ? 1 : 0;
    if (ex & EX_DLGFRAME && b < 3) b = 3;
    if (ex & EX_CLIENTEDGE) b += 2;
    if (ex & EX_STATICEDGE) b += 1;
    int cap = (style & WS_CAPTION) == WS_CAPTION ? CAPTION_H : 0;
    return (Rect){ b, b + cap + (menu && !(style & WS_CHILD) ? MENU_H : 0), b, b };
}
static Rect win_frame(const Win *w) { return frame_of(w->style, w->ex, w->menu != 0); }
static Rect button_box(const Win *w, int i) { // 0 đóng, 1 phóng, 2 thu; theo toạ độ cửa sổ
    int b = win_frame(w).l, right = width(w->wr) - b - i * 34;
    return (Rect){ right - 34, w->style & WS_THICKFRAME ? 4 : b, right, b + CAPTION_H - 1 };
}
static int button_count(const Win *w) { return !(w->style & WS_SYSMENU) ? 0 : w->style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX) ? 3 : 1; }
static void outline(u64 dc, Rect r, u32 color) {
    gdi_fill_color(dc, (Rect){ r.l, r.t, r.r, r.t + 1 }, color); gdi_fill_color(dc, (Rect){ r.l, r.b - 1, r.r, r.b }, color);
    gdi_fill_color(dc, (Rect){ r.l, r.t, r.l + 1, r.b }, color); gdi_fill_color(dc, (Rect){ r.r - 1, r.t, r.r, r.b }, color);
}
static void nc_paint(u32 h) {
    gui_lock();
    Win *w = win_get(h);
    Rect f = w ? win_frame(w) : (Rect){ 0 };
    if (!w || (!f.l && !f.t)) { gui_unlock(); return; }
    int W = width(w->wr), H = height(w->wr), n = button_count(w);
    bool cap = (w->style & WS_CAPTION) == WS_CAPTION && !w->parent;
    u16 *title = wdup(w->title);
    Rect box[3] = { button_box(w, 0), button_box(w, 1), button_box(w, 2) };
    u32 edge = cap ? (w->lit ? 0x5a3d22 : 0x9a9a9a) : 0xa0a0a0;
    u64 dc = gdi_window_dc(h, true, NULL);
    gui_unlock();
    gdi_fill_color(dc, (Rect){ 0, 0, W, f.t }, edge);
    gdi_fill_color(dc, (Rect){ 0, H - f.b, W, H }, edge);
    gdi_fill_color(dc, (Rect){ 0, f.t, f.l, H - f.b }, edge);
    gdi_fill_color(dc, (Rect){ W - f.r, f.t, W, H - f.b }, edge);
    if (cap) {
        int room = (W - f.l * 2 - 8 - n * 34) / 8;
        if (title && room > 0) gdi_text(dc, f.l + 6, f.l + (CAPTION_H - 16) / 2, title, MIN((int)wlen(title), room), 0xffffff);
        for (int i = 0; i < n; i++) {
            int x = (box[i].l + box[i].r) / 2, y = (box[i].t + box[i].b) / 2;
            if (i == 0) for (int k = -4; k <= 4; k++) { gdi_fill_color(dc, (Rect){ x + k, y + k, x + k + 1, y + k + 1 }, 0xffffff); gdi_fill_color(dc, (Rect){ x + k, y - k, x + k + 1, y - k + 1 }, 0xffffff); }
            else if (i == 1) outline(dc, (Rect){ x - 4, y - 4, x + 5, y + 5 }, 0xffffff);
            else gdi_fill_color(dc, (Rect){ x - 4, y, x + 5, y + 1 }, 0xffffff);
        }
    }
    free(title);
    gdi_free_dc(dc);
}
static u32 hit_test(const Win *w, int x, int y) { // toạ độ màn hình -> HT*
    Pt o = client_org(w);
    if (rect_has(rect_move(client_box(w), o.x, o.y), x, y)) return 1;
    Rect s = screen_rect(w), f = win_frame(w);
    if (!rect_has(s, x, y)) return 0;
    x -= s.l; y -= s.t;
    static const u8 code[3] = { 20, 9, 8 };
    for (int i = 0; i < button_count(w) && f.t >= CAPTION_H; i++) if (rect_has(button_box(w, i), x, y)) return code[i];
    int W = width(s), H = height(s);
    if (w->style & WS_THICKFRAME) {
        int col = x < 8 ? 0 : x >= W - 8 ? 2 : 1;
        if (y < 4) return (u32[]){ 13, 12, 14 }[col];
        if (y >= H - 8) return (u32[]){ 16, 15, 17 }[col];
        if (col != 1) return col ? 11 : 10;
    }
    return f.t >= CAPTION_H && y < f.l + CAPTION_H ? 2 : y < f.t ? 5 : 18;
}

// ==== vô hiệu và vẽ lại ====
static void invalidate(Win *w, const Rect *r, bool erase, bool kids) { // r theo toạ độ client
    Rect k = r ? rect_and(*r, client_box(w)) : client_box(w);
    if (rect_empty(k)) return;
    w->update = w->has_update ? rect_or(w->update, k) : k;
    w->has_update = true;
    w->erase |= erase;
    wake(w->q);
    if (!kids || w->style & WS_CLIPCHILDREN) return; // cha không chừa chỗ cho con thì con cũng phải vẽ lại
    for (Win *c = w->child; c; c = c->next) {
        if (!(c->style & WS_VISIBLE) || rect_empty(rect_and(c->wr, k))) continue;
        Rect in = rect_move(k, -c->cr.l, -c->cr.t);
        c->nc_dirty = true;
        invalidate(c, &in, true, true);
    }
}
static void invalidate_all(Win *w) { w->nc_dirty = true; invalidate(w, NULL, true, false); for (Win *c = w->child; c; c = c->next) if (c->style & WS_VISIBLE) invalidate_all(c); }
static Win *find_paint(Win *w, const Queue *q, bool frame) {
    for (; w; w = w->next) {
        if (!(w->style & WS_VISIBLE) || w->style & WS_MINIMIZE || w->msgonly || w->dying) continue;
        if (w->q == q && (frame ? w->nc_dirty && !w->has_update : w->has_update)) return w; // còn chờ vẽ client thì khung đi cùng BeginPaint
        Win *c = find_paint(w->child, q, frame);
        if (c) return c;
    }
    return NULL;
}
static void paint_frames(Queue *q) {
    for (int guard = 0; guard < 512; guard++) {
        gui_lock();
        Win *w = find_paint(tops, q, true);
        u32 h = w ? w->h : 0;
        if (w) w->nc_dirty = false;
        Rect f = w ? win_frame(w) : (Rect){ 0 };
        gui_unlock();
        if (!h) return;
        if (f.l || f.t) send(h, WM_NCPAINT, 1, 0);
    }
}
static void update_now(u32 h) {
    gui_lock();
    Win *w = win_get(h);
    bool go = w && shown(w) && w->has_update;
    gui_unlock();
    if (go) { paint_frames(queue()); send(h, WM_PAINT, 0, 0); }
}

// ==== tiêu điểm, kích hoạt ====
static void set_focus(u32 h) {
    gui_lock();
    Win *w = win_get(h), *old = focus;
    u32 oh = old ? old->h : 0;
    bool same = old == w;
    focus = w;
    gui_unlock();
    if (same) return;
    if (oh) tell(oh, WM_KILLFOCUS, h, 0);
    if (h && focus == w) tell(h, WM_SETFOCUS, oh, 0);
}
static bool holds_focus(const Win *w) { for (Win *f = focus; f; f = f->parent) if (f == w) return true; return false; }
static void activate(u32 h, bool mouse) {
    gui_lock();
    Win *w = win_get(h), *old = active;
    if (w) w = root_of(w);
    if (w == old || (w && (w->style & WS_DISABLED || w->msgonly || w->dying))) { gui_unlock(); return; }
    u32 nh = w ? w->h : 0, oh = old ? old->h : 0, tid = old ? old->q->tid : 0;
    active = w;
    if (old) old->lit = false, old->nc_dirty = true;
    if (w) { w->lit = w->nc_dirty = true; if (tops != w) { unlink_win(w); link_win(w, 0); changed(); } }
    gui_unlock();
    if (oh) { tell(oh, WM_NCACTIVATE, 0, nh); tell(oh, WM_ACTIVATE, 0, nh); if (!nh) tell(oh, WM_ACTIVATEAPP, 0, 0); }
    if (!nh) { set_focus(0); return; }
    if (!oh) tell(nh, WM_ACTIVATEAPP, 1, tid);
    tell(nh, WM_NCACTIVATE, 1, oh);
    tell(nh, WM_ACTIVATE, mouse ? 2 : 1, oh);
    gui_lock();
    bool go = win_get(nh) == w && active == w && !holds_focus(w) && !(w->style & WS_MINIMIZE);
    gui_unlock();
    if (go) set_focus(nh); // chương trình tự xử lý WM_ACTIVATE thì vẫn phải có tiêu điểm
}
static void activate_next(const Win *gone) {
    gui_lock();
    Win *n = gone && gone->owner && shown(gone->owner) ? gone->owner : NULL;
    for (Win *w = tops; w && !n; w = w->next) if (w != gone && shown(w) && !(w->style & WS_DISABLED) && !(w->ex & (EX_NOACTIVATE | EX_TOOL)) && !w->dying) n = w;
    u32 h = n ? n->h : 0;
    gui_unlock();
    activate(h, false);
}

// ==== vị trí ====
static void nc_calc(u32 h, bool first) { // hỏi chương trình vùng client, vì nhiều cửa sổ tự bỏ khung
    struct { Rect r[3]; u64 pos; } p = { 0 };
    WinPos wp = { .hwnd = h };
    gui_lock();
    Win *w = win_get(h);
    if (!w) { gui_unlock(); return; }
    Rect wr = p.r[0] = p.r[1] = w->wr;
    p.r[2] = w->cr;
    wp.x = wr.l; wp.y = wr.t; wp.cx = width(wr); wp.cy = height(wr);
    p.pos = (u64)&wp;
    gui_unlock();
    send(h, WM_NCCALCSIZE, !first, &p);
    gui_lock();
    if ((w = win_get(h))) {
        Rect k = rect_and(p.r[0], wr);
        k.r = MAX(k.r, k.l); k.b = MAX(k.b, k.t);
        w->cr = k;
        win_gen++;
    }
    gui_unlock();
}
static bool set_pos(u32 h, u64 after, int x, int y, int cx, int cy, u32 fl) {
    gui_lock();
    Win *w = win_get(h);
    if (!w) { gui_unlock(); return false; }
    WinPos p = { h, after, x, y, cx, cy, fl };
    if (fl & NOMOVE) p.x = w->wr.l, p.y = w->wr.t;
    if (fl & NOSIZE) p.cx = width(w->wr), p.cy = height(w->wr);
    p.cx = MIN(MAX(p.cx, 0), (int)MAXW); p.cy = MIN(MAX(p.cy, 0), (int)MAXW);
    gui_unlock();
    if (!(fl & NOSENDCHANGING)) send(h, WM_WINDOWPOSCHANGING, 0, &p);
    gui_lock();
    if (!(w = win_get(h))) { gui_unlock(); return false; }
    fl = p.flags;
    Rect old = w->wr, nr;
    nr.l = fl & NOMOVE ? old.l : p.x; nr.t = fl & NOMOVE ? old.t : p.y;
    nr.r = nr.l + (fl & NOSIZE ? width(old) : p.cx); nr.b = nr.t + (fl & NOSIZE ? height(old) : p.cy);
    bool moved = nr.l != old.l || nr.t != old.t, sized = width(nr) != width(old) || height(nr) != height(old), was = w->style & WS_VISIBLE, z = !(fl & NOZORDER);
    if (z) {
        Win *next = w->next, *top = *siblings(w);
        unlink_win(w); link_win(w, p.after);
        if (w->next == next && *siblings(w) == top) z = false;
    }
    w->wr = nr;
    w->cr = rect_move(w->cr, nr.l - old.l, nr.t - old.t);
    if (fl & SHOWWINDOW) w->style |= WS_VISIBLE;
    if (fl & HIDEWINDOW) w->style &= ~(u32)WS_VISIBLE;
    bool vis = w->style & WS_VISIBLE, tell = moved || sized || z || vis != was || fl & FRAMECHANGED;
    if (tell) changed();
    if (w->parent && (moved || sized || vis != was || z)) { // phần cha lộ ra phải được vẽ lại
        Rect dirty = rect_or(was ? old : (Rect){ 0 }, vis ? nr : (Rect){ 0 });
        invalidate(w->parent, &dirty, true, false);
    }
    if (!moved) p.flags |= NOMOVE;
    if (!sized) p.flags |= NOSIZE;
    if (!z) p.flags |= NOZORDER;
    gui_unlock();
    if (sized || fl & FRAMECHANGED) nc_calc(h, false);
    gui_lock();
    if (!(w = win_get(h))) { gui_unlock(); return true; }
    p.x = w->wr.l; p.y = w->wr.t; p.cx = width(w->wr); p.cy = height(w->wr);
    if (vis && !(fl & NOREDRAW) && (sized || !was || fl & FRAMECHANGED || ((moved || z) && w->parent))) invalidate_all(w);
    bool act = vis && !(fl & NOACTIVATE) && !w->parent;
    gui_unlock();
    if (tell) send(h, WM_WINDOWPOSCHANGED, 0, &p);
    if (act) activate(h, false);
    return true;
}
static u64 size_lp(const Win *w) { return pack(width(w->cr), height(w->cr)); }

static MinMax min_max(u32 h) {
    gui_lock();
    Win *w = win_get(h);
    int f = w && (w->style & WS_CAPTION) == WS_CAPTION ? win_frame(w).l : 0;
    gui_unlock();
    // max_track rộng hơn Windows thật: game trên điện thoại hay xin vùng client đúng bằng màn hình rồi cộng thêm khung.
    MinMax m = { .max_size = { screen_w + 2 * f, screen_h + 2 * f }, .max_pos = { -f, -f }, .min_track = { 136, 39 }, .max_track = { screen_w * 2 + 64, screen_h * 2 + 64 } };
    send(h, WM_GETMINMAXINFO, 0, &m);
    return m;
}
static bool show_window(u32 h, int cmd) {
    gui_lock();
    Win *w = win_get(h);
    if (!w) { gui_unlock(); return false; }
    const bool was = w->style & WS_VISIBLE, min = w->style & WS_MINIMIZE, max = w->style & WS_MAXIMIZE, child = w->parent != NULL;
    const Rect normal = w->normal, now = w->wr;
    gui_unlock();
    if (cmd == 0) { // SW_HIDE
        if (!was) return false;
        send(h, WM_SHOWWINDOW, 0, 0);
        set_pos(h, 0, 0, 0, 0, 0, NOSIZE | NOMOVE | NOZORDER | NOACTIVATE | HIDEWINDOW);
        gui_lock();
        bool alive = win_get(h) == w, lost = alive && active == w, held = alive && holds_focus(w);
        gui_unlock();
        if (lost) activate_next(w); else if (held) set_focus(0);
        return true;
    }
    const bool to_min = cmd == 2 || cmd == 6 || cmd == 7 || cmd == 11, to_max = cmd == 3 || (cmd == 9 && min && max), act = !to_min && cmd != 4 && cmd != 8;
    const bool restore = !to_min && !to_max && (cmd == 9 || cmd == 1 || cmd == 4) && (min || max);
    u32 fl = NOACTIVATE | SHOWWINDOW | (act && !child ? 0 : NOZORDER);
    if (!was) send(h, WM_SHOWWINDOW, 1, 0);
    if (to_min) {
        gui_lock();
        if ((w = win_get(h))) { if (!max && !min) w->normal = now; w->style |= WS_MINIMIZE; changed(); }
        gui_unlock();
        if (!was) set_pos(h, 0, 0, 0, 0, 0, fl | NOSIZE | NOMOVE);
        if (!min) send(h, WM_SIZE, 1, 0);
        if (active == w) activate_next(w);
        return was;
    }
    if (to_max && (!max || min)) {
        MinMax m = min_max(h);
        gui_lock();
        if ((w = win_get(h))) { if (!max && !min) w->normal = now; w->style = (w->style | WS_MAXIMIZE) & ~(u32)WS_MINIMIZE; }
        gui_unlock();
        set_pos(h, 0, m.max_pos.x, m.max_pos.y, m.max_size.x, m.max_size.y, fl | FRAMECHANGED);
    } else if (restore) {
        gui_lock();
        if ((w = win_get(h))) w->style &= ~(u32)(WS_MAXIMIZE | WS_MINIMIZE);
        gui_unlock();
        set_pos(h, 0, normal.l, normal.t, width(normal), height(normal), fl | FRAMECHANGED);
    } else set_pos(h, 0, 0, 0, 0, 0, fl | NOSIZE | NOMOVE);
    if (act && !child) activate(h, false);
    return was;
}

// ==== hủy ====
static void free_win(Win *w) { // giữ khoá; w đã rời danh sách
    if (capture == w) capture = NULL;
    if (focus == w) focus = NULL;
    if (active == w) active = NULL;
    surf_unref(w->surf); w->surf = NULL;
    rgn_free(&w->shape);
    free(w->title); w->title = NULL;
    free(w->extra); w->extra = NULL;
    while (w->props) { Prop *p = w->props; w->props = p->next; free(p->name); free(p); }
    while (w->subs) { Sub *s = w->subs; w->subs = s->next; free(s); }
    if (w->owndc) gdi_free_dc(w->owndc);
    for (Win *o = tops; o; o = o->next) if (o->owner == w) o->owner = NULL;
    for (Win *k = w->child; k; k = k->next) k->parent = NULL;
    w->h = 0; w->child = w->parent = w->owner = NULL; w->free_next = NULL;
    Win **p = &win_free;
    while (*p) p = &(*p)->free_next;
    *p = w;
    win_gen++;
}
static void kill_timers(u32 h, const Queue *q);
static void destroy_tree(u32 h) {
    send(h, WM_DESTROY, 0, 0);
    for (;;) {
        gui_lock();
        Win *w = win_get(h), *c = w ? w->child : NULL;
        while (c && c->dying) c = c->next;
        u32 ch = c ? c->h : 0;
        if (c) c->dying = true;
        gui_unlock();
        if (!ch) break;
        destroy_tree(ch);
    }
    send(h, WM_NCDESTROY, 0, 0);
    kill_timers(h, NULL);
    gui_lock();
    Win *w = win_get(h);
    if (w) {
        List *l[2] = { &w->q->posted, &w->q->input };
        for (int k = 0; k < 2; k++) for (int i = 0; i < l[k]->n;) if (l[k]->m[i].hwnd == h) drop(l[k], i); else i++;
        if (!w->parent && !w->msgonly) changed();
        unlink_win(w);
        free_win(w);
    }
    gui_unlock();
}
static bool destroy_window(u32 h) {
    gui_lock();
    Win *w = win_get(h);
    if (!w || w->dying) { gui_unlock(); return false; }
    w->dying = true;
    bool vis = w->style & WS_VISIBLE;
    u32 ph = w->parent && !(w->ex & EX_NOPARENTNOTIFY) ? w->parent->h : 0;
    u64 id = w->id;
    gui_unlock();
    if (ph) send(ph, WM_PARENTNOTIFY, WM_DESTROY | (id & 0xffff) << 16, h);
    for (;;) { // cửa sổ do nó làm chủ đi theo
        gui_lock();
        Win *o = tops;
        while (o && (o->owner != w || o->dying)) o = o->next;
        u32 oh = o ? o->h : 0;
        gui_unlock();
        if (!oh) break;
        destroy_window(oh);
    }
    if (vis) set_pos(h, 0, 0, 0, 0, 0, NOSIZE | NOMOVE | NOZORDER | NOACTIVATE | HIDEWINDOW);
    if (active == w) activate_next(w);
    destroy_tree(h);
    return true;
}

// ==== hẹn giờ ====
typedef struct Timer { struct Timer *next; u32 h; u64 id, proc; u32 period; double due; Queue *q; } Timer;
static Timer *timers;
static void kill_timers(u32 h, const Queue *q) {
    gui_lock();
    for (Timer **p = &timers; *p;) { Timer *t = *p; if (q ? t->q == q : t->h == h) { *p = t->next; free(t); } else p = &t->next; }
    gui_unlock();
}
static u64 set_timer(Cpu *c) {
    static u64 ids = 0x100;
    u32 h = U32(0), ms = U32(2); u64 id = arg(c, 1), proc = arg(c, 3);
    Queue *q = queue();
    gui_lock();
    Win *w = win_get(h);
    Timer *t = timers;
    if (w) q = w->q;
    while (t && !(t->q == q && t->h == h && t->id == id)) t = t->next;
    if ((h && !w) || (!t && !(t = calloc(1, sizeof(*t))))) { gui_unlock(); set_err(c, 1400); return 0; }
    if (!t->q) { // mới
        if (!h) id = ++ids;
        t->next = timers; timers = t;
        t->h = h; t->id = id; t->q = q;
    }
    t->period = MIN(MAX(ms, 10u), 0x7fffffffu); t->proc = proc; t->due = screen_ms() + t->period;
    wake(q);
    gui_unlock();
    return h && !id ? 1 : id;
}
API(user32_SetTimer) { return set_timer(c); }
API(user32_KillTimer) {
    u32 h = U32(0); u64 id = arg(c, 1); bool hit = false;
    Queue *q = queue();
    gui_lock();
    for (Timer **p = &timers; *p; p = &(*p)->next) if ((*p)->h == h && (*p)->id == id && (h || (*p)->q == q)) { Timer *t = *p; *p = t->next; free(t); hit = true; break; }
    gui_unlock();
    return hit;
}
static bool in_filter(u64 mh, u64 h) { // h: 0 mọi cửa sổ, -1 chỉ thông điệp của luồng
    if (!h) return true;
    if ((u32)h == ~0u) return !mh;
    for (Win *w = win_get(mh); w; w = w->parent) if (w->h == (u32)h) return true;
    return false;
}
static Timer *due_timer(const Queue *q, u64 h, double now) {
    Timer *best = NULL;
    for (Timer *t = timers; t; t = t->next) if (t->q == q && t->due <= now && in_filter(t->h, h) && (!best || t->due < best->due)) best = t;
    return best;
}
static double next_due(const Queue *q) { double d = 1e18; for (Timer *t = timers; t; t = t->next) if (t->q == q && t->due < d) d = t->due; return d; }

// ==== nhập liệu ====
typedef struct { u16 page, usage; u32 flags; u64 target; } RawDev; // RAWINPUTDEVICE
static RawDev raw_dev[16]; static int raw_n;
static u8 raw_ring[256][48]; static u32 raw_at;
static u32 track_win;

static Win *at_point(Win *w, int x, int y, bool input) { // toạ độ trong không gian của danh sách anh em
    for (; w; w = w->next) {
        if (!(w->style & WS_VISIBLE) || w->style & WS_MINIMIZE || w->msgonly || !rect_has(w->wr, x, y) || (w->ex & EX_TRANSPARENT && w->ex & EX_LAYERED)) continue;
        if (input && w->parent && w->style & WS_DISABLED) continue;
        bool in = !w->shaped;
        for (int i = 0; i < w->shape.n && !in; i++) in = rect_has(w->shape.r[i], x - w->wr.l, y - w->wr.t);
        if (!in) continue;
        Win *c = rect_has(w->cr, x, y) ? at_point(w->child, x - w->cr.l, y - w->cr.t, input) : NULL;
        return c ? c : w;
    }
    return NULL;
}
static Win *key_target(void) { return focus ? focus : active; }
static bool raw_only(u16 usage) { for (int i = 0; i < raw_n; i++) if (raw_dev[i].usage == usage && (raw_dev[i].flags & 0x30) == 0x30) return true; return false; } // RIDEV_NOLEGACY
static void raw_post(const void *rec, u32 size, u16 usage) {
    for (int i = 0; i < raw_n; i++) {
        if (raw_dev[i].page != 1 || raw_dev[i].usage != usage) continue;
        Win *w = raw_dev[i].target ? win_get(raw_dev[i].target) : key_target();
        if (!w) continue;
        u32 at = raw_at++ & 255;
        memcpy(raw_ring[at], rec, size);
        push(&w->q->input, (Msg){ .hwnd = w->h, .message = WM_INPUT, .lp = 0x52000000u | at, .time = now32(), .pt = cursor });
        wake(w->q);
        return;
    }
}
static void raw_mouse(int dx, int dy, u16 buttons, i16 data) {
    struct { u32 type, size; u64 dev, wp; u16 flags, pad, btn; i16 data; u32 raw; i32 x, y; u32 extra; } r = { 0, 48, 0x10001, 0, 0, 0, buttons, data, 0, dx, dy, 0 };
    _Static_assert(sizeof(r) == 48, "RAWINPUT chuột");
    raw_post(&r, 48, 2);
}
static const u8 vk_scan[256] = { // mã phím ảo -> mã quét bộ 1, bàn phím Mỹ
    [8] = 0x0e, 0x0f, [13] = 0x1c, [16] = 0x2a, 0x1d, 0x38, 0x45, 0x3a, [27] = 1, [32] = 0x39, 0x49, 0x51, 0x4f, 0x47, 0x4b, 0x48, 0x4d, 0x50, [0x2c] = 0x37, 0x52, 0x53,
    ['0'] = 0x0b, 2, 3, 4, 5, 6, 7, 8, 9, 10, ['A'] = 0x1e, 0x30, 0x2e, 0x20, 0x12, 0x21, 0x22, 0x23, 0x17, 0x24, 0x25, 0x26, 0x32, 0x31, 0x18, 0x19, 0x10, 0x13, 0x1f, 0x14, 0x16, 0x2f, 0x11, 0x2d, 0x15, 0x2c,
    [0x5b] = 0x5b, 0x5c, 0x5d, [0x60] = 0x52, 0x4f, 0x50, 0x51, 0x4b, 0x4c, 0x4d, 0x47, 0x48, 0x49, 0x37, 0x4e, 0, 0x4a, 0x53, 0x35,
    [0x70] = 0x3b, 0x3c, 0x3d, 0x3e, 0x3f, 0x40, 0x41, 0x42, 0x43, 0x44, 0x57, 0x58, [0x90] = 0x45, 0x46, [0xa0] = 0x2a, 0x36, 0x1d, 0x1d, 0x38, 0x38,
    [0xba] = 0x27, 0x0d, 0x33, 0x0c, 0x34, 0x35, 0x29, [0xdb] = 0x1a, 0x2b, 0x1b, 0x28, [0xe2] = 0x56 };
static bool vk_ext(int vk) { return (vk >= 0x21 && vk <= 0x28) || (vk >= 0x2c && vk <= 0x2e) || (vk >= 0x5b && vk <= 0x5d) || vk == 0x6f || vk == 0xa3 || vk == 0xa5; }

static u32 mouse_keys(const u8 *k) { return (k[1] >> 7) | (k[2] >> 7) << 1 | (k[0x10] >> 7) << 2 | (k[0x11] >> 7) << 3 | (k[4] >> 7) << 4 | (u32)(k[5] >> 7) << 5 | (u32)(k[6] >> 7) << 6; }
static void mouse_msg(u32 msg, u32 hi) {
    if (raw_only(2)) return;
    Win *w = capture ? capture : at_point(tops, cursor.x, cursor.y, true);
    if (track_win && (!w || w->h != track_win)) { Win *t = win_get(track_win); if (t) post(t->q, t->h, WM_MOUSELEAVE, 0, 0); track_win = 0; }
    if (!w) return;
    Pt o = client_org(w);
    Msg m = { .hwnd = w->h, .message = msg, .raw = RAW_MOUSE, .wp = mouse_keys(async_keys) | (u64)hi << 16, .lp = pack(cursor.x - o.x, cursor.y - o.y), .time = now32(), .pt = cursor };
    List *l = &w->q->input;
    Msg *tail = l->n ? &l->m[l->n - 1] : NULL;
    if (msg == WM_MOUSEMOVE && tail && tail->message == msg && tail->raw == RAW_MOUSE && tail->hwnd == w->h) *tail = m; else push(l, m); // gộp các lần dời liên tiếp
    wake(w->q);
}
static void move_cursor(int x, int y) {
    Rect r = clipped ? rect_and(cursor_clip, screen_box()) : screen_box();
    if (rect_empty(r)) r = screen_box();
    cursor = (Pt){ MIN(MAX(x, r.l), r.r - 1), MIN(MAX(y, r.t), r.b - 1) };
}
static void press(u8 *k, bool down) { if (down) { if (!(*k & 0x80)) *k ^= 1; *k |= 0x80; } else *k &= 0x7f; } // bit 7 đang giữ, bit 0 bật tắt
static void input_event(const ScreenEvent *e) { // giữ khoá
    static const u8 button_vk[5] = { 1, 2, 4, 5, 6 };
    static const u32 button_msg[5] = { WM_LBUTTONDOWN, WM_RBUTTONDOWN, WM_MBUTTONDOWN, WM_XBUTTONDOWN, WM_XBUTTONDOWN };
    Win *w = key_target();
    switch (e->type) {
    case SE_KEY: {
        int vk = e->key & 255;
        if (vk >= 0x10 && vk <= 0x12) vk = 0xa0 + (vk - 0x10) * 2;
        int both = vk >= 0xa0 && vk <= 0xa5 ? 0x10 + (vk - 0xa0) / 2 : vk; // Shift, Ctrl, Alt chung cho hai bên
        bool was = async_keys[vk] & 0x80;
        press(&async_keys[vk], e->down);
        if (both != vk) press(&async_keys[both], e->down || (async_keys[vk ^ 1] & 0x80));
        if (e->down) async_keys[vk] |= 2, async_keys[both] |= 2; // bit 1: đã nhấn kể từ lần hỏi trước
        u32 scan = vk_scan[vk], ext = vk_ext(vk);
        bool alt = async_keys[0x12] & 0x80, sys = (alt && !(async_keys[0x11] & 0x80)) || both == 0x12 || vk == 0x79;
        u32 msg = (sys ? WM_SYSKEYDOWN : WM_KEYDOWN) + !e->down;
        struct { u32 type, size; u64 dev, wp; u16 make, flags, res, vk; u32 msg, extra; } r = { 1, 40, 0x10003, 0, (u16)scan, (u16)((e->down ? 0 : 1) | ext << 1), 0, (u16)both, msg, 0 };
        raw_post(&r, 40, 6);
        if (!w || raw_only(6)) break;
        push(&w->q->input, (Msg){ .hwnd = w->h, .message = msg, .raw = RAW_KEY | (u32)vk << 8, .wp = (u64)both, .lp = 1 | scan << 16 | ext << 24 | (u32)alt << 29 | (u32)was << 30 | (u32)!e->down << 31, .time = now32(), .pt = cursor });
        wake(w->q);
        break; }
    case SE_MOVE: { Pt old = cursor; move_cursor(e->x, e->y); raw_mouse(e->x - old.x, e->y - old.y, 0, 0); mouse_msg(WM_MOUSEMOVE, 0); break; }
    case SE_RELATIVE: raw_mouse(e->x, e->y, 0, 0); move_cursor(cursor.x + e->x, cursor.y + e->y); mouse_msg(WM_MOUSEMOVE, 0); break;
    case SE_BUTTON: {
        int b = MIN(e->button, 4);
        press(&async_keys[button_vk[b]], e->down);
        if (e->down) async_keys[button_vk[b]] |= 2;
        raw_mouse(0, 0, (u16)((e->down ? 1 : 2) << b * 2), 0);
        mouse_msg(button_msg[b] + !e->down, b >= 3 ? (u32)b - 2 : 0);
        break; }
    case SE_WHEEL:
        raw_mouse(0, 0, 0x400, (i16)e->wheel);
        if (!w || raw_only(2)) break;
        push(&w->q->input, (Msg){ .hwnd = w->h, .message = WM_MOUSEWHEEL, .wp = mouse_keys(async_keys) | (u64)((u32)e->wheel & 0xffff) << 16, .lp = pack(cursor.x, cursor.y), .time = now32(), .pt = cursor });
        wake(w->q);
        break;
    case SE_TEXT: {
        if (!w) break;
        u32 ch = e->ch;
        if (ch > 0xffff) push(&w->q->input, (Msg){ .hwnd = w->h, .message = WM_CHAR, .wp = 0xd7c0 + (ch >> 10), .lp = 1, .time = now32(), .pt = cursor }), ch = 0xdc00 | (ch & 0x3ff);
        push(&w->q->input, (Msg){ .hwnd = w->h, .message = WM_CHAR, .wp = ch, .lp = 1, .time = now32(), .pt = cursor });
        wake(w->q);
        break; }
    case SE_CLOSE:
        w = active;
        for (Win *t = tops; t && !w; t = t->next) if (shown(t)) w = t;
        if (w) post(w->q, w->h, WM_SYSCOMMAND, 0xf060, 0);
        break;
    default: break;
    }
}
static void pump_input(void) { ScreenEvent e; while (screen_backend->poll(&e)) input_event(&e); }

// Thông điệp chuột chỉ thành hình lúc chương trình lấy ra: khi đó mới hỏi WM_NCHITTEST được. false: bỏ thông điệp này.
static bool finish_mouse(Msg *m) {
    static struct { u32 h, msg, time; Pt at; } last;
    gui_lock();
    Win *w = win_get(m->hwnd);
    if (!w) { gui_unlock(); return false; }
    const u32 msg = m->message, h = w->h, top = root_of(w)->h;
    const bool grabbed = capture != NULL, down = msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN || msg == WM_XBUTTONDOWN;
    const bool dbl = w->cls && w->cls->style & 8, inactive = active != root_of(w);
    u32 hit = hit_test(w, m->pt.x, m->pt.y);
    gui_unlock();
    if (!grabbed) {
        if (hit != 1 || msg != WM_MOUSEMOVE) hit = (u32)send(h, WM_NCHITTEST, 0, pack(m->pt.x, m->pt.y));
        if ((i32)hit == -1 || !hit) { // HTTRANSPARENT: chuyển cho cha
            gui_lock();
            w = win_get(h);
            Win *p = w && w->parent && w->parent->q == w->q ? w->parent : NULL;
            if (p) { Pt o = client_org(p); m->hwnd = p->h; m->lp = pack(m->pt.x - o.x, m->pt.y - o.y); }
            gui_unlock();
            return p && finish_mouse(m);
        }
        if (down && inactive) {
            u64 a = send(h, WM_MOUSEACTIVATE, top, hit | (u64)msg << 16);
            if (a != 3 && a != 4) activate(top, true);
            if (a == 2 || a == 4) return false;
        }
        send(h, WM_SETCURSOR, h, hit | (u64)msg << 16);
    }
    if (down) {
        if (dbl && last.h == h && last.msg == msg && m->time - last.time < 500 && abs(last.at.x - m->pt.x) <= 4 && abs(last.at.y - m->pt.y) <= 4) m->message += 2, last.h = 0;
        else last.h = h, last.msg = msg, last.time = m->time, last.at = m->pt;
    }
    if (!grabbed && hit != 1) { // ngoài vùng client
        m->message = m->message - WM_MOUSEMOVE + WM_NCMOUSEMOVE;
        m->wp = hit;
        m->lp = pack(m->pt.x, m->pt.y);
    }
    gui_lock();
    bool alive = win_get(m->hwnd) != NULL;
    gui_unlock();
    return alive;
}
static void note_key(Queue *q, const Msg *m) { // GetKeyState đi theo thông điệp đã lấy, không theo phím thật
    if ((m->raw & 255) == RAW_KEY) {
        int vk = m->raw >> 8 & 255, both = (int)m->wp & 255;
        press(&q->keys[vk], !(m->lp >> 31 & 1));
        if (both != vk) press(&q->keys[both], !(m->lp >> 31 & 1));
    } else if (m->message >= WM_MOUSEMOVE && m->message <= WM_XBUTTONDBLCLK) {
        static const struct { u8 bit, vk; } k[5] = { { 0, 1 }, { 1, 2 }, { 4, 4 }, { 5, 5 }, { 6, 6 } };
        for (int i = 0; i < 5; i++) press(&q->keys[k[i].vk], m->wp >> k[i].bit & 1);
    }
}

// ==== lấy thông điệp: thư gửi thẳng, thư đặt, WM_QUIT, nhập liệu, vẽ, hẹn giờ ====
static bool in_range(u32 msg, u32 lo, u32 hi) { return (!lo && !hi) || (msg >= lo && msg <= hi); }
static bool peek(Queue *q, Msg *out, u64 h, u32 lo, u32 hi, bool take) {
    if (pend.big) present();
again:
    run_sent(q);
    gui_lock();
    pump_input();
    if (q->sent) { gui_unlock(); goto again; }
    for (int i = 0; i < q->posted.n; i++) {
        Msg m = q->posted.m[i];
        if (m.raw == RAW_CALLBACK) {
            Sent *s = (Sent *)m.wp;
            drop(&q->posted, i);
            gui_unlock();
            gcall(s->callback, 4, (u64)s->h, (u64)s->msg, s->data, s->result);
            free(s);
            goto again;
        }
        if (!in_filter(m.hwnd, h) || !in_range(m.message, lo, hi)) continue;
        if (take) drop(&q->posted, i);
        *out = m;
        goto found;
    }
    if (q->quit && !q->posted.n) {
        if (take) q->quit = false;
        *out = (Msg){ .message = WM_QUIT, .wp = (u64)(i64)q->quit_code, .time = now32(), .pt = cursor };
        goto found;
    }
    for (int i = 0; i < q->input.n; i++) {
        Msg m = q->input.m[i];
        if (!in_filter(m.hwnd, h)) continue;
        if (m.raw == RAW_MOUSE) { // làm xong thông điệp chuột rồi quét lại, vì vừa gọi mã Windows
            drop(&q->input, i);
            gui_unlock();
            bool ok = finish_mouse(&m);
            m.raw = RAW_NONE;
            gui_lock();
            i = MIN(i, q->input.n);
            if (ok && push(&q->input, m)) { memmove(q->input.m + i + 1, q->input.m + i, (size_t)(q->input.n - 1 - i) * sizeof(Msg)); q->input.m[i] = m; }
            gui_unlock();
            goto again;
        }
        if (!in_range(m.message, lo, hi)) continue;
        if (take) { drop(&q->input, i); note_key(q, &m); }
        *out = m;
        goto found;
    }
    if (find_paint(tops, q, true)) { gui_unlock(); paint_frames(q); gui_lock(); }
    if (in_range(WM_PAINT, lo, hi)) {
        Win *w = find_paint(tops, q, false);
        if (w && in_filter(w->h, h)) { *out = (Msg){ .hwnd = w->h, .message = WM_PAINT, .time = now32(), .pt = cursor }; goto found; }
    }
    if (in_range(WM_TIMER, lo, hi)) {
        double now = screen_ms();
        Timer *t = due_timer(q, h, now);
        if (t) {
            *out = (Msg){ .hwnd = t->h, .message = WM_TIMER, .wp = t->id, .lp = t->proc, .time = now32(), .pt = cursor };
            if (take) t->due = t->due + t->period > now ? t->due + t->period : now + t->period; // trễ thì không dồn
            goto found;
        }
    }
    gui_unlock();
    win_flush(true); // rảnh rồi: đưa nốt các thay đổi nhỏ lên màn hình
    return false;
found:
    q->time = out->time; q->pt = out->pt;
    out->raw = 0; out->priv = 0;
    gui_unlock();
    screen_touch();
    return true;
}
static void sleep_q(Queue *q, double limit) { // chờ tới khi có việc hoặc hết hạn (ms từ bây giờ)
    gui_lock();
    if (!q->sent && !q->woken) {
        double t = next_due(q) - screen_ms();
        wait_q(q, MIN(MIN(limit, (double)screen_poll_ms), MAX(t, 0)));
        screen_idle();
    }
    q->woken = false;
    gui_unlock();
}
API(user32_GetMessageW) {
    Msg *m = P(Msg, 0); u64 h = arg(c, 1); u32 lo = U32(2), hi = U32(3);
    Queue *q = queue();
    if (!m || (h && (u32)h != ~0u && !win_get(h))) { set_err(c, m ? 1400 : 998); return (u32)-1; }
    while (!peek(q, m, h, lo, hi, true)) sleep_q(q, 1e9);
    return m->message != WM_QUIT;
}
API(user32_PeekMessageW) { return peek(queue(), P(Msg, 0), arg(c, 1), U32(2), U32(3), U32(4) & 1); }
API(user32_WaitMessage) { Queue *q = queue(); Msg m; while (!peek(q, &m, 0, 0, 0, false)) sleep_q(q, 1e9); return 1; }

static u64 msg_wait(u32 n, u64 handles, bool all, u32 ms, bool alertable) {
    Queue *q = queue();
    double end = ms == ~0u ? 1e18 : screen_ms() + ms;
    for (Msg m;;) {
        double left = end - screen_ms();
        if (n) { // xen kẽ: chờ handle từng mili giây rồi ngó hàng đợi
            u64 r = kcall("WaitForMultipleObjectsEx", 5, (u64)n, handles, (u64)all, (u64)0, (u64)alertable) & 0xffffffffu;
            if (r != 258) return r;
        }
        if (q->sent || peek(q, &m, 0, 0, 0, false)) return n;
        if (left <= 0) return 258;
        if (!n) { sleep_q(q, left); continue; }
        u64 r = kcall("WaitForMultipleObjectsEx", 5, (u64)n, handles, (u64)all, (u64)(left >= 1), (u64)alertable) & 0xffffffffu;
        if (r != 258) return r;
        gui_lock(); screen_idle(); gui_unlock();
    }
}
API(user32_MsgWaitForMultipleObjects) { return msg_wait(U32(0), arg(c, 1), U32(2), U32(3), false); }
API(user32_MsgWaitForMultipleObjectsEx) { u32 f = U32(4); return msg_wait(U32(0), arg(c, 1), f & 1, U32(2), f & 2); }
API(user32_GetQueueStatus) { Msg m; u64 f = U32(0); return peek(queue(), &m, 0, 0, 0, false) ? f << 16 | f : 0; }
API(user32_GetInputState) { Queue *q = queue(); gui_lock(); pump_input(); int n = q->input.n; gui_unlock(); return n > 0; }

static u64 dispatch(Cpu *c, bool uni) {
    const Msg m = *P(Msg, 0);
    if (m.message == WM_TIMER && m.lp) return gcall(m.lp, 4, m.hwnd, (u64)WM_TIMER, m.wp, (u64)now32());
    return m.hwnd ? gui_send(m.hwnd, m.message, m.wp, m.lp, uni) : 0;
}
API(user32_DispatchMessageW) { return dispatch(c, true); }
API(user32_DispatchMessageA) { return dispatch(c, false); }

// ---- gửi, đặt ----
static u64 send_message(Cpu *c, bool uni) { return (u32)arg(c, 0) == 0xffff ? 1 : gui_send(arg(c, 0), U32(1), arg(c, 2), arg(c, 3), uni); }
API(user32_SendMessageW) { return send_message(c, true); }
API(user32_SendMessageA) { return send_message(c, false); }
API(user32_PostMessageW) {
    u64 h = arg(c, 0);
    Queue *q = queue();
    bool ok = true;
    gui_lock();
    if (!h) ok = post(q, 0, U32(1), arg(c, 2), arg(c, 3));
    else if (h == 0xffff) for (Win *w = tops; w; w = w->next) post(w->q, w->h, U32(1), arg(c, 2), arg(c, 3));
    else ok = gui_post(h, U32(1), arg(c, 2), arg(c, 3));
    gui_unlock();
    if (!ok) set_err(c, 1400);
    return ok;
}
API(user32_PostThreadMessageW) {
    if (U32(0) == self->id) queue();
    bool ok = gui_post_thread(U32(0), U32(1), arg(c, 2), arg(c, 3));
    if (!ok) set_err(c, 1444);
    return ok;
}
API(user32_PostQuitMessage) { Queue *q = queue(); gui_lock(); q->quit = true; q->quit_code = I32(0); wake(q); gui_unlock(); return 0; }
static u64 send_timeout(Cpu *c, bool uni) { // (hwnd, msg, wp, lp, cờ, ms, *kết quả)
    u64 h = arg(c, 0), wp = arg(c, 2), lp = arg(c, 3), *out = P(u64, 6), r; u32 msg = U32(1), ms = U32(5);
    Queue *me = queue();
    if (out) *out = 0;
    gui_lock();
    Win *w = win_get(h);
    if (!w) { gui_unlock(); return h == 0xffff; }
    bool ok = true;
    if (w->q == me) { gui_unlock(); r = gui_send(h, msg, wp, lp, uni); } else r = send_cross(w->q, (u32)h, msg, wp, lp, uni, ms, &ok);
    if (out) *out = r;
    if (!ok) set_err(c, 1460);
    return ok;
}
API(user32_SendMessageTimeoutW) { return send_timeout(c, true); }
API(user32_SendMessageTimeoutA) { return send_timeout(c, false); }
static u64 send_notify(Cpu *c, bool uni, u64 callback, u64 data) {
    u64 h = arg(c, 0), wp = arg(c, 2), lp = arg(c, 3); u32 msg = U32(1);
    Queue *me = queue();
    gui_lock();
    Win *w = win_get(h);
    if (!w) { gui_unlock(); return 0; }
    if (w->q == me) { gui_unlock(); u64 r = gui_send(h, msg, wp, lp, uni); if (callback) gcall(callback, 4, h, (u64)msg, data, r); return 1; }
    Sent *s = calloc(1, sizeof(*s));
    if (s) { *s = (Sent){ .h = (u32)h, .msg = msg, .wp = wp, .lp = lp, .uni = uni, .nowait = true, .callback = callback, .data = data, .from = callback ? me : NULL }; enqueue_sent(w->q, s); }
    gui_unlock();
    return s != NULL;
}
API(user32_SendNotifyMessageW) { return send_notify(c, true, 0, 0); }
API(user32_SendNotifyMessageA) { return send_notify(c, false, 0, 0); }
API(user32_SendMessageCallbackW) { return send_notify(c, true, arg(c, 4), arg(c, 5)); }
API(user32_SendMessageCallbackA) { return send_notify(c, false, arg(c, 4), arg(c, 5)); }
API(user32_InSendMessage) { return queue()->cur != NULL; }
API(user32_InSendMessageEx) { Sent *s = queue()->cur; return s ? (s->nowait ? 2 : 1) | (s->done ? 8 : 0) : 0; }
API(user32_ReplyMessage) { // người gửi được đi tiếp ngay, còn run_sent dọn thư
    Queue *q = queue();
    gui_lock();
    Sent *s = q->cur;
    bool ok = s && !s->done && !s->nowait;
    if (ok) {
        s->result = arg(c, 0);
        s->done = s->lost = true; // lost: send_cross không giải phóng, run_sent sẽ làm
        if (s->from) wake(s->from);
    }
    gui_unlock();
    return ok;
}
API(user32_GetMessageTime) { return queue()->time; }
API(user32_GetMessagePos) { Pt p = queue()->pt; return pack(p.x, p.y); }
API(user32_GetMessageExtraInfo) { return queue()->extra; }
API(user32_SetMessageExtraInfo) { Queue *q = queue(); u64 old = q->extra; q->extra = arg(c, 0); return old; }
API(user32_CallWindowProcW) { return call_raw(arg(c, 0), U32(1), U32(2), arg(c, 3), arg(c, 4), true); }
API(user32_CallWindowProcA) { return call_raw(arg(c, 0), U32(1), U32(2), arg(c, 3), arg(c, 4), false); }

// ==== lớp cửa sổ ====
static u64 button_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni), static_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni), edit_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni);
// Địa chỉ để chương trình lấy được bằng GetWindowLongPtr rồi gọi lại qua CallWindowProc
API(user32_vg_button) { return button_proc(U32(0), U32(1), arg(c, 2), arg(c, 3), true); }
API(user32_vg_static) { return static_proc(U32(0), U32(1), arg(c, 2), arg(c, 3), true); }
API(user32_vg_edit) { return edit_proc(U32(0), U32(1), arg(c, 2), arg(c, 3), true); }
API(user32_vg_plain) { return def_proc(U32(0), U32(1), arg(c, 2), arg(c, 3), true); }
static void sys_classes(void) {
    if (class_n) return;
    static const struct { const char *name, *proc; Native fn; int brush; } k[] = {
        { "Button", "vg_button", button_proc, 16 }, { "Static", "vg_static", static_proc, 16 }, { "Edit", "vg_edit", edit_proc, 6 }, { "RichEdit20W", "vg_edit", edit_proc, 6 }, { "RICHEDIT50W", "vg_edit", edit_proc, 6 },
        // Các lớp dưới đây tạo được nhưng trơ: chỉ có nền
        { "ListBox", "vg_plain", def_proc, 6 }, { "ComboBox", "vg_plain", def_proc, 6 }, { "ScrollBar", "vg_plain", def_proc, 16 }, { "#32770", "vg_plain", def_proc, 16 }, { "MDIClient", "vg_plain", def_proc, 13 },
        { "msctls_progress32", "vg_plain", def_proc, 16 }, { "msctls_trackbar32", "vg_plain", def_proc, 16 }, { "msctls_statusbar32", "vg_plain", def_proc, 16 }, { "msctls_updown32", "vg_plain", def_proc, 16 },
        { "SysTabControl32", "vg_plain", def_proc, 16 }, { "SysListView32", "vg_plain", def_proc, 6 }, { "SysTreeView32", "vg_plain", def_proc, 6 }, { "SysLink", "vg_plain", def_proc, 16 },
        { "ToolbarWindow32", "vg_plain", def_proc, 16 }, { "tooltips_class32", "vg_plain", def_proc, 25 } };
    for (size_t i = 0; i < sizeof(k) / sizeof(*k); i++) {
        Class *n = calloc(1, sizeof(*n));
        if (!n) die("hết bộ nhớ");
        *n = (Class){ .name = a2wdup(k[i].name), .style = 8 | 3, .proc = api_address("user32", k[i].proc), .cursor = STD_CURSOR + 32512, .brush = (u64)k[i].brush, .uni = true, .system = true, .native = k[i].fn, .wnd_extra = 32 };
        classes[class_n++] = n;
    }
}
static Class *class_find(u64 name, bool wide, int *at) { // tên hoặc atom; giữ khoá
    int i = -1;
    sys_classes();
    if (name && name < 0x10000) { if (name >= 0xc000 && (int)name - 0xc000 < class_n) i = (int)name - 0xc000; }
    else if (name) {
        u16 *w = text_arg(name, wide);
        for (i = w ? class_n - 1 : -1; i >= 0 && !(classes[i] && wsame(classes[i]->name, w)); i--) {} // lớp đăng ký sau che lớp dựng sẵn
        free(w);
    }
    if (at) *at = i;
    return i >= 0 ? classes[i] : NULL;
}
static u64 class_add(Cpu *c, const u8 *p, bool ex, bool wide) {
    const u64 *t = (const u64 *)(const void *)(p + 8); // WNDCLASSEX chỉ thêm cbSize ở đầu và hIconSm ở cuối
    Class *k = calloc(1, sizeof(*k));
    gui_lock();
    Class *old = p && t[7] ? class_find(t[7], wide, NULL) : NULL;
    int i = 0;
    while (i < class_n && classes[i]) i++;
    if (!k || !p || t[7] < 0x10000 || (old && !old->system) || i >= 1024) { gui_unlock(); free(k); set_err(c, old ? 1410 : 87); return 0; }
    *k = (Class){ .name = text_arg(t[7], wide), .style = *(const u32 *)(const void *)(ex ? p + 4 : p), .proc = t[0], .cls_extra = (i32)(u32)t[1], .wnd_extra = (i32)(t[1] >> 32), .inst = t[2], .icon = t[3], .cursor = t[4], .brush = t[5],
                  .menu = t[6], .small = ex ? t[8] : 0, .uni = wide, .extra = calloc(1, (size_t)MAX((i32)(u32)t[1], 0) + 8) };
    classes[i] = k;
    class_n = MAX(class_n, i + 1);
    gui_unlock();
    return 0xc000 + (u64)i;
}
API(user32_RegisterClassA) { return class_add(c, P(u8, 0), false, false); }
API(user32_RegisterClassW) { return class_add(c, P(u8, 0), false, true); }
API(user32_RegisterClassExA) { return class_add(c, P(u8, 0), true, false); }
API(user32_RegisterClassExW) { return class_add(c, P(u8, 0), true, true); }
static u64 class_drop(Cpu *c, bool wide) {
    gui_lock();
    int at;
    Class *k = class_find(arg(c, 0), wide, &at);
    bool used = !k || k->system;
    for (u32 i = 0; i < win_n && !used; i++) used = wins[i]->h && wins[i]->cls == k;
    if (!used) { classes[at] = NULL; free(k->name); free(k->extra); free(k); }
    gui_unlock();
    if (used) set_err(c, k ? 1412 : 1411);
    return !used;
}
API(user32_UnregisterClassA) { return class_drop(c, false); }
API(user32_UnregisterClassW) { return class_drop(c, true); }
static u64 class_info(Cpu *c, bool ex, bool wide) {
    gui_lock();
    int at;
    Class *k = class_find(arg(c, 1), wide, &at);
    u8 *o = P(u8, 2);
    if (k && o) {
        u64 v[9] = { k->proc, (u32)k->cls_extra | (u64)(u32)k->wnd_extra << 32, arg(c, 0), k->icon, k->cursor, k->brush, k->menu, arg(c, 1), k->small };
        *(u32 *)(void *)(ex ? o + 4 : o) = k->style;
        memcpy(o + 8, v, ex ? 72 : 64);
    }
    gui_unlock();
    if (!k) set_err(c, 1411);
    return k ? 0xc000 + (u64)at : 0;
}
API(user32_GetClassInfoA) { return class_info(c, false, false); }
API(user32_GetClassInfoW) { return class_info(c, false, true); }
API(user32_GetClassInfoExA) { return class_info(c, true, false); }
API(user32_GetClassInfoExW) { return class_info(c, true, true); }
static u64 bytes_at(u8 *base, int cap, int i, u64 v, bool set, bool q) { // ô 4 hay 8 byte trong vùng thêm của cửa sổ, của lớp
    u64 old = 0; size_t n = q ? 8 : 4;
    if (!base || i < 0 || i + (int)n > cap) return 0;
    memcpy(&old, base + i, n);
    if (set) memcpy(base + i, &v, n);
    return q ? old : (u64)(i64)(i32)old;
}
static u64 class_long(Cpu *c, bool set, bool q) {
    gui_lock();
    Win *w = win_get(arg(c, 0));
    Class *k = w ? w->cls : NULL;
    int i = I32(1); u64 v = arg(c, 2), old = 0, *f = NULL;
    if (k) switch (i) {
        case -24: f = &k->proc; break; case -14: f = &k->icon; break; case -34: f = &k->small; break; case -12: f = &k->cursor; break; case -10: f = &k->brush; break; case -16: f = &k->inst; break; case -8: f = &k->menu; break;
        case -26: old = k->style; if (set) k->style = (u32)v; break;
        case -20: old = (u64)k->cls_extra; break; case -18: old = (u64)k->wnd_extra; break;
        case -32: for (int n = 0; n < class_n; n++) if (classes[n] == k) old = 0xc000 + (u64)n; break;
        default: old = bytes_at(k->extra, k->cls_extra, i, v, set, q);
    }
    if (f) { old = *f; if (set) *f = v; }
    gui_unlock();
    return old;
}
API(user32_GetClassLongPtrW) { return class_long(c, false, true); }
API(user32_SetClassLongPtrW) { return class_long(c, true, true); }
API(user32_GetClassLongW) { return (u32)class_long(c, false, false); }
API(user32_SetClassLongW) { return (u32)class_long(c, true, false); }
static u64 class_name(Cpu *c, bool wide) { gui_lock(); Win *w = win_get(arg(c, 0)); u64 r = w && w->cls ? text_give(w->cls->name, arg(c, 1), I32(2), wide) : 0; gui_unlock(); return r; }
API(user32_GetClassNameA) { return class_name(c, false); }
API(user32_GetClassNameW) { return class_name(c, true); }

// ==== tạo cửa sổ ====
static u64 create_window(Cpu *c, bool wide) {
    u32 ex = U32(0), style = U32(3); const u64 cname = arg(c, 1), title = arg(c, 2), parent = arg(c, 8), menu = arg(c, 9), inst = arg(c, 10), param = arg(c, 11);
    int x = I32(4), y = I32(5), cx = I32(6), cy = I32(7), show = 5;
    enum { DEFAULT = (int)0x80000000 }; // CW_USEDEFAULT
    const bool child = (style & (WS_CHILD | WS_POPUP)) == WS_CHILD, message = (u32)parent == (u32)-3;
    Queue *q = queue();
    gui_lock();
    Class *k = class_find(cname, wide, NULL);
    Win *p = message ? NULL : win_get(parent), *w = NULL;
    u32 err = !k ? 1407 : child && !p ? 1406 : parent && !p && !message && parent != DESKTOP ? 1400 : !(w = win_new()) ? 1158 : 0;
    if (err) { gui_unlock(); set_err(c, err); return 0; }
    if (!child && !(style & WS_POPUP)) style |= WS_CAPTION;
    if (!child) style |= WS_CLIPSIBLINGS;
    if (!child && (style & WS_CAPTION) == WS_CAPTION) ex |= 0x100; // WS_EX_WINDOWEDGE
    if (cx == DEFAULT) cx = child ? 0 : screen_w * 3 / 4, cy = child ? 0 : screen_h * 3 / 4;
    cx = MIN(MAX(cx, 0), (int)MAXW); cy = MIN(MAX(cy, 0), (int)MAXW);
    if (x == DEFAULT) {
        if (y != DEFAULT && !child) show = y;
        x = y = 0;
        if (!child && !(style & WS_POPUP)) { // giữa màn hình; to quá thì canh cho vùng client khít góc trên trái
            Rect f = frame_of(style, ex, menu != 0);
            x = cx > screen_w ? -f.l : (screen_w - cx) / 2;
            y = cy > screen_h ? -f.t : (screen_h - cy) / 2;
        }
    }
    const u32 h = w->h;
    w->cls = k; w->q = q; w->proc = k->proc; w->uni = k->uni; w->style = style & ~(u32)(WS_VISIBLE | WS_MAXIMIZE | WS_MINIMIZE); w->ex = ex & ~(u32)EX_TOPMOST; w->inst = inst; w->icon = k->icon; w->small = k->small;
    if (child) w->id = menu, w->parent = p; else w->menu = menu ? menu : k->menu ? 0x50001 : 0, w->owner = p ? root_of(p) : NULL;
    w->msgonly = message;
    w->wr = w->cr = w->normal = (Rect){ x, y, x + cx, y + cy };
    w->extra = calloc(1, (size_t)MAX(k->wnd_extra, 0) + 8);
    link_win(w, ex & EX_TOPMOST ? (u64)-1 : child ? 1 : 0); // con tạo sau nằm dưới con tạo trước
    const bool uni = w->uni; const u64 proc = w->proc;
    gui_unlock();

    void *t2 = NULL, *n2 = NULL; // chuỗi trong CREATESTRUCT theo bộ mã của WndProc
    if (uni != wide && title) t2 = wide ? (void *)w2adup((const u16 *)title) : (void *)a2wdup((const char *)title);
    if (uni != wide && cname >= 0x10000) n2 = wide ? (void *)w2adup((const u16 *)cname) : (void *)a2wdup((const char *)cname);
    Create cs = { param, inst, menu, parent, cy, cx, y, x, (i32)style, t2 ? (u64)t2 : title, n2 ? (u64)n2 : cname, ex };
    if (!child && style & (WS_CAPTION | WS_THICKFRAME)) {
        MinMax m = min_max(h);
        if (style & WS_THICKFRAME) cs.cx = MAX(cs.cx, m.min_track.x), cs.cy = MAX(cs.cy, m.min_track.y);
        cs.cx = MAX(MIN(cs.cx, m.max_track.x), 0); cs.cy = MAX(MIN(cs.cy, m.max_track.y), 0);
        gui_lock();
        w->wr.r = w->wr.l + cs.cx; w->wr.b = w->wr.t + cs.cy; w->cr = w->normal = w->wr;
        gui_unlock();
    }
    bool ok = call_raw(proc, h, WM_NCCREATE, 0, (u64)&cs, uni) != 0;
    if (ok) {
        nc_calc(h, true);
        ok = (i32)call_raw(w->proc, h, WM_CREATE, 0, (u64)&cs, w->uni) != -1;
        if (!ok) destroy_tree(h);
    }
    free(t2); free(n2);
    gui_lock();
    if (win_get(h) != w) ok = false;
    else if (!ok) unlink_win(w), free_win(w);
    u64 size = ok ? size_lp(w) : 0, at = ok ? pack(w->cr.l, w->cr.t) : 0;
    u32 ph = ok && child && !(ex & EX_NOPARENTNOTIFY) ? w->parent->h : 0;
    if (ok) win_gen++;
    gui_unlock();
    if (!ok) { set_err(c, 1400); return 0; }
    send(h, WM_SIZE, 0, size);
    send(h, WM_MOVE, 0, at);
    if (ph) send(ph, WM_PARENTNOTIFY, WM_CREATE | (menu & 0xffff) << 16, h);
    if (style & WS_VISIBLE) show_window(h, style & WS_MAXIMIZE ? 3 : style & WS_MINIMIZE ? 2 : child ? 8 : show);
    gui_lock();
    ok = win_get(h) == w;
    gui_unlock();
    return ok ? h : 0;
}
API(user32_CreateWindowExA) { return create_window(c, false); }
API(user32_CreateWindowExW) { return create_window(c, true); }
API(user32_DestroyWindow) {
    Queue *q = queue();
    u32 h = U32(0);
    gui_lock();
    Win *w = win_get(h);
    bool mine = w && w->q == q;
    gui_unlock();
    if (!mine) { set_err(c, w ? 5 : 1400); return 0; }
    return destroy_window(h);
}
void gui_thread_exit(Thread *t) {
    Queue *q = t ? t->gui : NULL;
    if (!q) return;
    for (;;) {
        gui_lock();
        u32 h = 0;
        for (u32 i = 0; i < win_n && !h; i++) if (wins[i]->h && wins[i]->q == q && !wins[i]->dying && !(wins[i]->parent && wins[i]->parent->q == q)) h = wins[i]->h;
        gui_unlock();
        if (!h) break;
        destroy_window(h);
    }
    kill_timers(0, q);
    gui_lock();
    for (u32 i = 0; i < win_n; i++) if (wins[i]->h && wins[i]->q == q) unlink_win(wins[i]), free_win(wins[i]); // cửa sổ đang huỷ dở khi luồng tắt
    for (Queue **p = &queues; *p; p = &(*p)->next) if (*p == q) { *p = q->next; break; }
    for (Sent *s = q->sent, *n; s; s = n) { n = s->next; s->done = true; if (s->from && !s->lost && !s->nowait) wake(s->from); else free(s); }
    for (Queue *o = queues; o; o = o->next) for (Sent *s = o->sent; s; s = s->next) if (s->from == q) s->from = NULL, s->lost = true, s->callback = 0;
    t->gui = NULL;
    gui_unlock();
    free(q->posted.m); free(q->input.m);
    pthread_cond_destroy(&q->cv);
    free(q);
}

// ==== hỏi và đổi cửa sổ ====
API(user32_ShowWindow) { return show_window(U32(0), I32(1)); }
API(user32_CloseWindow) { show_window(U32(0), 6); return 1; }
API(user32_OpenIcon) { show_window(U32(0), 9); return 1; }
API(user32_UpdateWindow) { update_now(U32(0)); return 1; }
static u64 z_arg(u64 v) { i32 k = (i32)(u32)v; return k < 0 && k >= -2 ? (u64)(i64)k : v; } // HWND_TOPMOST có khi chỉ truyền 32 bit thấp
static u64 pos_result(Cpu *c, bool ok) { if (!ok) set_err(c, 1400); return ok; }
API(user32_SetWindowPos) { return pos_result(c, set_pos(U32(0), z_arg(arg(c, 1)), I32(2), I32(3), I32(4), I32(5), U32(6))); }
API(user32_MoveWindow) { return pos_result(c, set_pos(U32(0), 0, I32(1), I32(2), I32(3), I32(4), NOZORDER | NOACTIVATE | (U32(5) ? 0 : NOREDRAW))); }
API(user32_DeferWindowPos) { u64 h = arg(c, 0); set_pos(U32(1), z_arg(arg(c, 2)), I32(3), I32(4), I32(5), I32(6), U32(7)); return h; }
API(user32_BringWindowToTop) { return pos_result(c, set_pos(U32(0), 0, 0, 0, 0, 0, NOSIZE | NOMOVE)); }
API(user32_SetForegroundWindow) { u32 h = U32(0); if (!win_get(h)) return 0; activate(h, false); return 1; }
API(user32_SetActiveWindow) { u32 h = U32(0); Win *o = active; u32 old = o ? o->h : 0; activate(h, false); return old; }
API(user32_GetForegroundWindow) { gui_lock(); u64 h = active ? active->h : 0; gui_unlock(); return h; }
API(user32_GetActiveWindow) { Queue *q = queue(); gui_lock(); u64 h = active && active->q == q ? active->h : 0; gui_unlock(); return h; }
API(user32_GetFocus) { Queue *q = queue(); gui_lock(); u64 h = focus && focus->q == q ? focus->h : 0; gui_unlock(); return h; }
API(user32_SetFocus) {
    u32 h = U32(0);
    gui_lock();
    Win *w = win_get(h);
    u32 old = focus ? focus->h : 0, top = w && active != root_of(w) ? root_of(w)->h : 0;
    bool ok = !h || (w && !(w->style & WS_DISABLED));
    gui_unlock();
    if (!ok) return 0;
    if (top) activate(top, false);
    set_focus(h);
    return old;
}
API(user32_GetDesktopWindow) { return DESKTOP; }
API(user32_IsWindow) { gui_lock(); bool ok = win_get(arg(c, 0)) || (u32)arg(c, 0) == DESKTOP; gui_unlock(); return ok; }
#define WINGET(name, expr) API(user32_##name) { gui_lock(); Win *w = win_get(arg(c, 0)); u64 r = w ? (u64)(expr) : 0; if (!w) set_err(c, 1400); gui_unlock(); return r; }
WINGET(IsWindowVisible, vis_style(w))
WINGET(IsWindowEnabled, !(w->style & WS_DISABLED))
WINGET(IsWindowUnicode, w->uni)
WINGET(IsIconic, (w->style & WS_MINIMIZE) != 0)
WINGET(IsZoomed, (w->style & WS_MAXIMIZE) != 0)
WINGET(GetParent, w->parent ? w->parent->h : w->owner && w->style & WS_POPUP ? w->owner->h : 0)
WINGET(GetDlgCtrlID, (u32)w->id)
WINGET(GetMenu, w->menu)
WINGET(GetLastActivePopup, w->h)
WINGET(GetTopWindow, w->child ? w->child->h : 0)
API(user32_IsChild) { gui_lock(); Win *p = win_get(arg(c, 0)), *w = win_get(arg(c, 1)); bool r = false; if (w && p) for (w = w->parent; w; w = w->parent) r |= w == p; gui_unlock(); return r; }
API(user32_GetAncestor) {
    gui_lock();
    Win *w = win_get(arg(c, 0)); u64 r = 0; u32 k = U32(1);
    if (w && k == 1) r = w->parent ? w->parent->h : DESKTOP;
    else if (w) { w = root_of(w); while (k == 3 && w->owner) w = root_of(w->owner); r = w->h; }
    gui_unlock();
    return r;
}
API(user32_GetWindow) {
    gui_lock();
    Win *w = win_get(arg(c, 0)), *r = NULL; u32 k = U32(1);
    if ((u32)arg(c, 0) == DESKTOP && k == 5) r = tops;
    else if (w) switch (k) {
        case 0: r = *siblings(w); break;
        case 1: for (r = w; r->next;) r = r->next; break;
        case 2: r = w->next; break;
        case 3: for (r = *siblings(w); r && r->next != w;) r = r->next; break;
        case 4: r = w->owner; break;
        case 5: r = w->child; break;
        default: break;
    }
    u64 o = r ? r->h : 0;
    gui_unlock();
    return o;
}
API(user32_GetWindowThreadProcessId) { gui_lock(); Win *w = win_get(arg(c, 0)); u32 tid = w ? w->q->tid : 0, *pid = P(u32, 1); gui_unlock(); if (pid) *pid = tid ? *(u32 *)(void *)(self->teb + TEB_PID) : 0; return tid; }
API(user32_SetParent) {
    gui_lock();
    Win *w = win_get(arg(c, 0)), *p = win_get(arg(c, 1));
    u64 old = 0;
    bool loop = false;
    for (Win *a = p; a; a = a->parent) loop |= a == w;
    if (w && !loop) { old = w->parent ? w->parent->h : DESKTOP; unlink_win(w); w->parent = p; w->owner = NULL; link_win(w, 0); surf_unref(w->surf); w->surf = NULL; changed(); if (w->style & WS_VISIBLE) invalidate_all(w); }
    gui_unlock();
    return old;
}
API(user32_EnableWindow) {
    u32 h = U32(0); bool on = U32(1), was = false, held = false;
    gui_lock();
    Win *w = win_get(h);
    if (w) { was = w->style & WS_DISABLED; w->style = on ? w->style & ~(u32)WS_DISABLED : w->style | WS_DISABLED; held = !on && focus == w; }
    gui_unlock();
    if (held) set_focus(0);
    if (w && was == on) send(h, WM_ENABLE, on, 0);
    return was;
}
static u64 win_long(Cpu *c, bool set, bool q, bool uni) {
    u32 h = U32(0); int i = I32(1); u64 v = arg(c, 2), old = 0;
    struct { u32 old, now; } st = { 0, (u32)v };
    const bool style = i == -16 || i == -20;
    gui_lock();
    Win *w = win_get(h);
    if (w && style) st.old = i == -16 ? w->style : w->ex;
    gui_unlock();
    if (!w) { set_err(c, 1400); return 0; }
    if (set && style) { send(h, WM_STYLECHANGING, (i64)i, &st); v = st.now; }
    gui_lock();
    if (!(w = win_get(h))) { gui_unlock(); return 0; }
    switch (i) {
    case -4: old = w->proc; if (set) w->proc = v, w->uni = uni; break;
    case -6: old = w->inst; if (set) w->inst = v; break;
    case -8: old = w->parent ? w->parent->h : w->owner ? w->owner->h : 0; if (set && !w->parent) { Win *o = win_get(v); w->owner = o && root_of(o) != w ? root_of(o) : NULL; } break;
    case -12: old = w->id; if (set) w->id = v; break;
    case -16: old = w->style; if (set) { bool flip = (w->style ^ (u32)v) & WS_VISIBLE; w->style = (u32)v; win_gen++; if (flip) { changed(); if (v & WS_VISIBLE) invalidate_all(w); } } break;
    case -20: old = w->ex; if (set) w->ex = (u32)v, win_gen++; break;
    case -21: old = w->user; if (set) w->user = v; break;
    default: old = bytes_at(w->extra, w->cls ? w->cls->wnd_extra : 0, i, v, set, q);
    }
    gui_unlock();
    if (set && style) send(h, WM_STYLECHANGED, (i64)i, &st);
    return old;
}
API(user32_GetWindowLongPtrW) { return win_long(c, false, true, true); }
API(user32_SetWindowLongPtrW) { return win_long(c, true, true, true); }
API(user32_SetWindowLongPtrA) { return win_long(c, true, true, false); }
API(user32_GetWindowLongW) { return (u32)win_long(c, false, false, true); }
API(user32_SetWindowLongW) { return (u32)win_long(c, true, false, true); }
API(user32_SetWindowLongA) { return (u32)win_long(c, true, false, false); }

static u64 set_text(Cpu *c, bool uni) { return pos_result(c, gui_send(arg(c, 0), WM_SETTEXT, 0, arg(c, 1), uni) != 0); }
API(user32_SetWindowTextA) { return set_text(c, false); }
API(user32_SetWindowTextW) { return set_text(c, true); }
static u64 get_text(Cpu *c, bool uni) { u64 out = arg(c, 1); int cap = I32(2); if (!out || cap <= 0) return 0; memset((void *)out, 0, uni ? 2 : 1); return (u32)gui_send(arg(c, 0), WM_GETTEXT, (u64)cap, out, uni); }
API(user32_GetWindowTextA) { return get_text(c, false); }
API(user32_GetWindowTextW) { return get_text(c, true); }
API(user32_InternalGetWindowText) { gui_lock(); Win *w = win_get(arg(c, 0)); u64 r = w ? text_give(w->title, arg(c, 1), I32(2), true) : 0; gui_unlock(); return r; }
API(user32_GetWindowTextLengthW) { return (u32)gui_send(arg(c, 0), WM_GETTEXTLENGTH, 0, 0, true); }

static u64 get_rect(Cpu *c, bool client) {
    Rect *o = P(Rect, 1), r = { 0 };
    screen_init();
    gui_lock();
    Win *w = win_get(arg(c, 0));
    bool ok = w || (u32)arg(c, 0) == DESKTOP;
    if (ok) r = !w ? screen_box() : client ? client_box(w) : screen_rect(w);
    gui_unlock();
    if (!ok || !o) { set_err(c, 1400); return 0; }
    *o = r;
    return 1;
}
API(user32_GetClientRect) { return get_rect(c, true); }
API(user32_GetWindowRect) { return get_rect(c, false); }
static u64 adjust(Rect *r, u32 style, bool menu, u32 ex) { if (!r) return 0; Rect f = frame_of(style, ex, menu); *r = (Rect){ r->l - f.l, r->t - f.t, r->r + f.r, r->b + f.b }; return 1; }
API(user32_AdjustWindowRect) { return adjust(P(Rect, 0), U32(1), U32(2), 0); }
API(user32_AdjustWindowRectEx) { return adjust(P(Rect, 0), U32(1), U32(2), U32(3)); }
static u64 map_points(u64 from, u64 to, Pt *p, u32 n) {
    gui_lock();
    Pt a = client_org(win_get(from)), b = client_org(win_get(to));
    gui_unlock();
    for (u32 i = 0; i < n; i++) p[i].x += a.x - b.x, p[i].y += a.y - b.y;
    return pack(a.x - b.x, a.y - b.y);
}
API(user32_ClientToScreen) { map_points(arg(c, 0), 0, P(Pt, 1), 1); return 1; }
API(user32_ScreenToClient) { map_points(0, arg(c, 0), P(Pt, 1), 1); return 1; }
API(user32_MapWindowPoints) { return map_points(arg(c, 0), arg(c, 1), P(Pt, 2), U32(3)); }
API(user32_WindowFromPoint) { Pt p = { (i32)U32(0), (i32)(arg(c, 0) >> 32) }; gui_lock(); Win *w = at_point(tops, p.x, p.y, false); u64 h = w ? w->h : 0; gui_unlock(); return h; }
static u64 child_at(Cpu *c, u32 skip) {
    Pt p = { (i32)U32(1), (i32)(arg(c, 1) >> 32) };
    gui_lock();
    Win *w = win_get(arg(c, 0)); u64 r = 0;
    if (w && rect_has(client_box(w), p.x, p.y)) {
        Win *k = w->child;
        while (k && (!rect_has(k->wr, p.x, p.y) || (skip & 1 && !(k->style & WS_VISIBLE)) || (skip & 2 && k->style & WS_DISABLED))) k = k->next;
        r = k ? k->h : w->h;
    }
    gui_unlock();
    return r;
}
API(user32_ChildWindowFromPoint) { return child_at(c, 0); }
API(user32_RealChildWindowFromPoint) { return child_at(c, 1); }
API(user32_ChildWindowFromPointEx) { return child_at(c, U32(2)); }

typedef struct { u32 length, flags, show; Pt min, max; Rect normal; } Placement; // WINDOWPLACEMENT
API(user32_GetWindowPlacement) {
    gui_lock();
    Win *w = win_get(arg(c, 0)); Placement *p = P(Placement, 1);
    if (w && p) *p = (Placement){ 44, 0, w->style & WS_MINIMIZE ? 2 : w->style & WS_MAXIMIZE ? 3 : 1, { -1, -1 }, { -1, -1 }, w->style & (WS_MINIMIZE | WS_MAXIMIZE) ? w->normal : w->wr };
    gui_unlock();
    return w && p;
}
API(user32_SetWindowPlacement) {
    const Placement p = *P(Placement, 1); u32 h = U32(0);
    gui_lock();
    Win *w = win_get(h);
    bool big = w && w->style & (WS_MAXIMIZE | WS_MINIMIZE);
    if (w) w->normal = p.normal;
    gui_unlock();
    if (!w) return 0;
    if (!big) set_pos(h, 0, p.normal.l, p.normal.t, width(p.normal), height(p.normal), NOZORDER | NOACTIVATE);
    show_window(h, (int)p.show);
    return 1;
}
static u64 find_window(u64 parent, u64 after, u64 cls, u64 title, bool wide) {
    u16 *t = text_arg(title, wide);
    gui_lock();
    Win *p = win_get(parent), *w = win_get(after);
    Class *k = cls ? class_find(cls, wide, NULL) : NULL;
    u64 r = 0;
    for (w = w ? w->next : p ? p->child : tops; w && !r; w = w->next) if ((!cls || (k && w->cls == k)) && (!t || wsame(w->title ? w->title : empty_text, t))) r = w->h;
    gui_unlock();
    free(t);
    return r;
}
API(user32_FindWindowA) { return find_window(0, 0, arg(c, 0), arg(c, 1), false); }
API(user32_FindWindowW) { return find_window(0, 0, arg(c, 0), arg(c, 1), true); }
API(user32_FindWindowExA) { return find_window(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), false); }
API(user32_FindWindowExW) { return find_window(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), true); }
static int collect(Win *w, u32 *out, int n, bool deep, u32 tid) {
    for (; w && n < 4096; w = w->next) { if (!w->msgonly && (!tid || w->q->tid == tid)) out[n++] = w->h; if (deep) n = collect(w->child, out, n, true, tid); }
    return n;
}
static u64 enum_windows(u64 parent, u32 tid, u64 proc, u64 lp) {
    u32 *l = malloc(4096 * 4);
    if (!l) return 0;
    gui_lock();
    Win *w = win_get(parent);
    int n = collect(w ? w->child : tops, l, 0, w != NULL, tid);
    gui_unlock();
    u64 ok = 1;
    for (int i = 0; i < n && ok; i++) if (win_get(l[i])) ok = (u32)gcall(proc, 2, (u64)l[i], lp);
    free(l);
    return ok;
}
API(user32_EnumWindows) { return enum_windows(0, 0, arg(c, 0), arg(c, 1)); }
API(user32_EnumThreadWindows) { return enum_windows(0, U32(0), arg(c, 1), arg(c, 2)); }
API(user32_EnumChildWindows) { return enum_windows(arg(c, 0), 0, arg(c, 1), arg(c, 2)); }

static u64 prop(Cpu *c, bool wide, int op) { // 0 đọc, 1 đặt, 2 gỡ
    u64 n = arg(c, 1), v = arg(c, 2), old = 0;
    u16 atom[3] = { '#', (u16)n, 0 }, *k = n >= 0x10000 ? text_arg(n, wide) : wdup(atom);
    gui_lock();
    Win *w = win_get(arg(c, 0));
    Prop **p = w && k ? &w->props : NULL;
    while (p && *p && !wsame((*p)->name, k)) p = &(*p)->next;
    if (p && *p) old = (*p)->value;
    if (p && op == 1) {
        if (!*p && (*p = calloc(1, sizeof(Prop)))) (*p)->name = k, k = NULL;
        if (*p) (*p)->value = v, old = 1;
    } else if (p && op == 2 && *p) { Prop *x = *p; *p = x->next; free(x->name); free(x); }
    gui_unlock();
    free(k);
    return old;
}
API(user32_GetPropA) { return prop(c, false, 0); }
API(user32_GetPropW) { return prop(c, true, 0); }
API(user32_SetPropA) { return prop(c, false, 1); }
API(user32_SetPropW) { return prop(c, true, 1); }
API(user32_RemovePropA) { return prop(c, false, 2); }
API(user32_RemovePropW) { return prop(c, true, 2); }

// ---- lớp mờ, hình dạng ----
API(user32_SetLayeredWindowAttributes) {
    gui_lock();
    Win *w = win_get(arg(c, 0)); u32 f = U32(3);
    if (w) { w->keyed = f & 1; w->key = rgb_pix(U32(1) & 0xffffff); w->alpha = f & 2 ? (u8)arg(c, 2) : 255; w->per_pixel = false; changed(); }
    gui_unlock();
    return w != NULL;
}
API(user32_GetLayeredWindowAttributes) { gui_lock(); Win *w = win_get(arg(c, 0)); if (w) { if (P(u32, 1)) *P(u32, 1) = rgb_pix(w->key); if (P(u8, 2)) *P(u8, 2) = w->alpha; if (P(u32, 3)) *P(u32, 3) = (u32)w->keyed | 2; } gui_unlock(); return w != NULL; }
API(user32_UpdateLayeredWindow) { // (hwnd, dcDst, *vị trí, *cỡ, dcSrc, *gốc nguồn, key, *BLENDFUNCTION, cờ)
    u32 h = U32(0), key = U32(6), f = U32(8); const Pt *at = P(Pt, 2), *size = P(Pt, 3), *src = P(Pt, 5); const u8 *blend = P(u8, 7); u64 sdc = arg(c, 4);
    if (at || size) set_pos(h, 0, at ? at->x : 0, at ? at->y : 0, size ? size->x : 0, size ? size->y : 0, NOZORDER | NOACTIVATE | NOREDRAW | (at ? 0 : NOMOVE) | (size ? 0 : NOSIZE));
    gui_lock();
    Win *w = win_get(h);
    if (w && has_surf(w)) {
        Surf *t = NULL; Pt o = { 0, 0 };
        w->per_pixel = f & 2 && blend && blend[3] & 1; w->alpha = f & 2 && blend ? blend[2] : 255; w->keyed = f & 1; w->key = rgb_pix(key & 0xffffff);
        w->has_update = w->nc_dirty = false;
        if (sdc && gdi_dc_surf(sdc, &t, &o) && t->fmt == F32) {
            int sx = o.x + (src ? src->x : 0), sy = o.y + (src ? src->y : 0), n = MIN(w->surf->w, t->w - sx);
            for (int y = 0; y < w->surf->h && y + sy < t->h && n > 0 && sx >= 0 && sy >= 0; y++) memcpy(w->surf->top + (ptrdiff_t)y * w->surf->pitch, t->top + (ptrdiff_t)(y + sy) * t->pitch + (ptrdiff_t)sx * 4, (size_t)n * 4);
        }
        changed();
    }
    gui_unlock();
    released();
    return w != NULL;
}
API(user32_SetWindowRgn) { gui_lock(); Win *w = win_get(arg(c, 0)); if (w) { w->shaped = arg(c, 1) && gdi_rgn_copy(arg(c, 1), &w->shape); if (!w->shaped) rgn_free(&w->shape); changed(); } gui_unlock(); return w != NULL; }

// ==== DC của cửa sổ ====
static u64 get_dc(u32 h, bool whole) {
    screen_init();
    if (h == DESKTOP) h = 0;
    gui_lock();
    Win *w = win_get(h);
    u64 dc = 0;
    if (w && !whole && w->cls && w->cls->style & 0x60) dc = w->owndc ? w->owndc : (w->owndc = gdi_window_dc(h, false, NULL)); // CS_OWNDC, CS_CLASSDC
    else if (w || !h) dc = gdi_window_dc(h, whole, NULL);
    gui_unlock();
    return dc;
}
static void close_dc(u64 dc) {
    gui_lock();
    Win *w = win_get(gdi_dc_window(dc));
    bool own = w && w->owndc == dc, touched = gdi_dc_reset(dc);
    if (own) gdi_paint_clip(dc, NULL); else gdi_free_dc(dc);
    gui_unlock();
    if (touched) released();
}
API(user32_GetDC) { u64 d = get_dc(U32(0), false); if (!d) set_err(c, 1400); return d; }
API(user32_GetWindowDC) { return get_dc(U32(0), true); }
API(user32_GetDCEx) { return get_dc(U32(0), U32(2) & 1); }
API(user32_ReleaseDC) { close_dc(arg(c, 1)); return 1; }
API(user32_WindowFromDC) { return gdi_dc_window(arg(c, 0)); }

static u64 begin_paint(u32 h, Paint *p) {
    gui_lock();
    Win *w = win_get(h);
    if (!w || !p) { gui_unlock(); return 0; }
    Rect r = w->has_update ? rect_and(w->update, client_box(w)) : (Rect){ 0 };
    bool erase = w->erase && w->has_update, frame = w->nc_dirty;
    w->has_update = w->erase = w->nc_dirty = false;
    Rgn clip = { 0 };
    rgn_set(&clip, r);
    u64 dc = get_dc(h, false);
    gdi_paint_clip(dc, &clip);
    rgn_free(&clip);
    gui_unlock();
    *p = (Paint){ .dc = dc, .r = r };
    if (frame) send(h, WM_NCPAINT, 1, 0);
    if (erase) p->erase = send(h, WM_ERASEBKGND, dc, 0) == 0;
    return dc;
}
API(user32_BeginPaint) { u64 d = begin_paint(U32(0), P(Paint, 1)); if (!d) set_err(c, 1400); return d; }
API(user32_EndPaint) { Paint *p = P(Paint, 1); if (p) close_dc(p->dc); return 1; }
static void validate(Win *w, const Rect *r) {
    if (!w->has_update) return;
    Rgn g = { 0 };
    rgn_set(&g, w->update);
    rgn_sub_rect(&g, r ? *r : w->update);
    w->update = rgn_box(&g);
    if (!g.n) w->has_update = w->erase = false;
    rgn_free(&g);
}
API(user32_InvalidateRect) {
    gui_lock();
    Win *w = win_get(arg(c, 0));
    if (w && vis_style(w)) invalidate(w, P(Rect, 1), U32(2), true);
    if (!arg(c, 0)) for (Win *t = tops; t; t = t->next) if (t->style & WS_VISIBLE) invalidate_all(t);
    gui_unlock();
    return w || !arg(c, 0);
}
API(user32_ValidateRect) { gui_lock(); Win *w = win_get(arg(c, 0)); if (w) validate(w, P(Rect, 1)); gui_unlock(); return w != NULL; }
API(user32_InvalidateRgn) {
    gui_lock();
    Win *w = win_get(arg(c, 0)); Rgn g = { 0 };
    bool has = arg(c, 1) && gdi_rgn_copy(arg(c, 1), &g);
    Rect b = rgn_box(&g);
    if (w && vis_style(w)) invalidate(w, has ? &b : NULL, U32(2), true);
    rgn_free(&g);
    gui_unlock();
    return 1;
}
API(user32_ValidateRgn) { gui_lock(); Win *w = win_get(arg(c, 0)); if (w) validate(w, NULL); gui_unlock(); return w != NULL; }
API(user32_RedrawWindow) { // (hwnd, *rect, rgn, cờ RDW_*)
    enum { INVALIDATE = 1, ERASE = 4, VALIDATE = 8, NOERASE = 0x20, NOCHILDREN = 0x40, ALLCHILDREN = 0x80, UPDATENOW = 0x100, FRAME = 0x400 };
    u32 h = U32(0), f = U32(3);
    gui_lock();
    Win *w = win_get(h);
    if (w && f & INVALIDATE && vis_style(w)) {
        invalidate(w, P(Rect, 1), f & ERASE, !(f & NOCHILDREN));
        if (f & FRAME) w->nc_dirty = true;
        if (f & ALLCHILDREN) for (Win *k = w->child; k; k = k->next) if (k->style & WS_VISIBLE) invalidate_all(k);
    }
    if (w && f & VALIDATE) validate(w, P(Rect, 1));
    if (w && f & NOERASE) w->erase = false;
    gui_unlock();
    if (!w || !(f & UPDATENOW)) return 1;
    update_now(h);
    for (int i = 0; i < 256 && !(f & NOCHILDREN); i++) {
        gui_lock();
        w = win_get(h);
        Win *k = w ? find_paint(w->child, queue(), false) : NULL;
        u32 kh = k ? k->h : 0;
        gui_unlock();
        if (!kh) break;
        update_now(kh);
    }
    return 1;
}
API(user32_GetUpdateRect) { gui_lock(); Win *w = win_get(arg(c, 0)); bool any = w && w->has_update; if (P(Rect, 1)) *P(Rect, 1) = any ? w->update : (Rect){ 0 }; gui_unlock(); return any; }
API(user32_GetUpdateRgn) { gui_lock(); Win *w = win_get(arg(c, 0)); bool any = w && w->has_update; gdi_rgn_store(arg(c, 1), any ? w->update : (Rect){ 0 }); gui_unlock(); return any ? 2 : 1; }
API(user32_ScrollWindowEx) { gui_lock(); Win *w = win_get(arg(c, 0)); if (w) invalidate(w, NULL, true, true); gui_unlock(); return w ? 2 : 0; } // vẽ lại hết thay vì dời điểm ảnh
API(user32_ScrollWindow) { return user32_ScrollWindowEx(c) != 0; }
API(user32_PrintWindow) { send(arg(c, 0), WM_PRINT, arg(c, 1), 4 | 8); return 1; }

// ==== DefWindowProc ====
static void move_loop(u32 h, Pt grab) { // kéo tiêu đề, grab: chỗ bấm chuột
    Queue *q = queue();
    gui_lock();
    Win *w = win_get(h);
    const Pt at = w ? (Pt){ w->wr.l, w->wr.t } : (Pt){ 0, 0 };
    capture = w;
    gui_unlock();
    send(h, WM_ENTERSIZEMOVE, 0, 0);
    while (win_get(h)) {
        Msg m;
        if (!peek(q, &m, 0, 0, 0, true)) { if (!(async_keys[1] & 0x80)) break; sleep_q(q, 100); continue; }
        if (m.message == WM_QUIT) { gui_lock(); q->quit = true; q->quit_code = (int)m.wp; gui_unlock(); break; }
        if (m.message == WM_LBUTTONUP) break;
        if (m.message == WM_MOUSEMOVE) set_pos(h, 0, at.x + m.pt.x - grab.x, at.y + m.pt.y - grab.y, 0, 0, NOSIZE | NOZORDER | NOACTIVATE);
        else if (m.hwnd) send(m.hwnd, m.message, m.wp, m.lp);
    }
    gui_lock(); if (capture == w) capture = NULL; gui_unlock();
    send(h, WM_EXITSIZEMOVE, 0, 0);
}
static u64 def_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    gui_lock();
    Win *w = win_get(h);
    if (!w) { gui_unlock(); return 0; }
    const u32 style = w->style, parent = w->parent ? w->parent->h : 0; const u64 brush = w->cls->brush, arrow = w->cls->cursor;
    const Rect client = client_box(w);
    u64 r = 0;
    switch (msg) { // những việc chỉ đọc hay ghi trạng thái, làm luôn dưới khoá
    case WM_NCCREATE: { const Create *k = (const Create *)lp; free(w->title); w->title = k ? text_arg(k->name, uni) : NULL; r = 1; goto done; }
    case WM_SETTEXT: free(w->title); w->title = text_arg(lp, uni); w->nc_dirty |= !w->parent; wake(w->q); r = 1; goto done;
    case WM_GETTEXT: r = text_give(w->title, lp, (int)wp, uni); goto done;
    case WM_GETTEXTLENGTH: r = !w->title ? 0 : uni ? wlen(w->title) : w2a(w->title, -1, NULL, 0); goto done;
    case WM_NCCALCSIZE: { Rect *k = (Rect *)lp, f = win_frame(w); if (k) *k = (Rect){ k->l + f.l, k->t + f.t, k->r - f.r, k->b - f.b }; goto done; }
    case WM_NCHITTEST: r = hit_test(w, (i16)lp, (i16)(lp >> 16)); goto done;
    case WM_NCACTIVATE: w->lit = wp; w->nc_dirty = true; r = 1; goto done;
    case WM_GETICON: r = wp == 1 ? w->icon : w->small; goto done;
    case WM_SETICON: { u64 *k = wp == 1 ? &w->icon : &w->small; r = *k; *k = lp; goto done; }
    case WM_NOTIFYFORMAT: r = w->uni ? 2 : 1; goto done;
    case WM_MOUSEACTIVATE: case WM_QUERYOPEN: case WM_QUERYENDSESSION: r = 1; goto done;
    default: break;
    }
    gui_unlock();
    switch (msg) {
    case WM_NCPAINT: nc_paint(h); return 0;
    case WM_ERASEBKGND: if (!brush) return 0; gdi_fill(wp, client, brush); return 1;
    case WM_PAINT: { Paint ps; if (begin_paint(h, &ps)) close_dc(ps.dc); return 0; }
    case WM_CLOSE: destroy_window(h); return 0;
    case WM_ACTIVATE: if (wp & 0xffff && !(style & WS_MINIMIZE)) set_focus(h); return 0;
    case WM_WINDOWPOSCHANGED: {
        const WinPos *p = (const WinPos *)lp;
        if (!(p->flags & NOMOVE)) { gui_lock(); u64 at = win_get(h) ? pack(w->cr.l, w->cr.t) : 0; gui_unlock(); gui_send(h, WM_MOVE, 0, at, uni); }
        if (!(p->flags & NOSIZE) || p->flags & FRAMECHANGED) gui_send(h, WM_SIZE, style & WS_MAXIMIZE ? 2 : 0, pack(client.r, client.b), uni);
        return 0; }
    case WM_SETCURSOR: {
        u32 hit = lp & 0xffff;
        if (parent && hit == 1 && gui_send(parent, msg, wp, lp, uni)) return 1;
        if (hit == 1 && !arrow) return 0;
        cursor_now = hit == 1 ? arrow : STD_CURSOR + 32512;
        return hit != 1; }
    case WM_NCLBUTTONDOWN:
        if (wp == 2) { activate(h, true); move_loop(h, (Pt){ (i16)lp, (i16)(lp >> 16) }); }
        else if (wp == 20 || wp == 8 || wp == 9) gui_send(h, WM_SYSCOMMAND, wp == 20 ? 0xf060 : wp == 8 ? 0xf020 : style & WS_MAXIMIZE ? 0xf120 : 0xf030, lp, uni);
        return 0;
    case WM_NCLBUTTONDBLCLK: if (wp == 2 && style & WS_MAXIMIZEBOX) gui_send(h, WM_SYSCOMMAND, style & WS_MAXIMIZE ? 0xf120 : 0xf030, lp, uni); return 0;
    case WM_SYSCOMMAND:
        switch (wp & 0xfff0) { case 0xf060: gui_send(h, WM_CLOSE, 0, 0, uni); break; case 0xf020: show_window(h, 6); break; case 0xf030: show_window(h, 3); break; case 0xf120: show_window(h, 9); break; default: break; }
        return 0;
    case WM_SYSKEYDOWN: if (wp == 0x73 && lp >> 29 & 1) { gui_lock(); if (win_get(h)) post(w->q, root_of(w)->h, WM_SYSCOMMAND, 0xf060, 0); gui_unlock(); } return 0; // Alt+F4
    case WM_CTLCOLORMSGBOX: case WM_CTLCOLORBTN: case WM_CTLCOLORDLG: case WM_CTLCOLORSTATIC: case WM_CTLCOLORSCROLLBAR: return gdi_sys_brush(15);
    case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: return gdi_sys_brush(5);
    case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL: return parent ? gui_send(parent, msg, wp, lp, uni) : 0;
    default: return 0;
    }
done:
    gui_unlock();
    return r;
}
API(user32_DefWindowProcW) { return def_proc(U32(0), U32(1), arg(c, 2), arg(c, 3), true); }
API(user32_DefWindowProcA) { return def_proc(U32(0), U32(1), arg(c, 2), arg(c, 3), false); }

// ---- SetWindowSubclass của comctl32: chuỗi các hàm chen trước WndProc ----
static u64 run_sub(u32 h, u32 msg, u64 wp, u64 lp, bool next) {
    gui_lock();
    Win *w = win_get(h);
    if (!w) { gui_unlock(); return 0; }
    Sub *keep = w->sub_cur, *s = next ? (keep ? keep->next : NULL) : w->subs;
    while (s && s->dead) s = s->next;
    u64 base = w->base; bool uni = w->uni;
    if (s) w->sub_cur = s;
    gui_unlock();
    u64 r = s ? gcall(s->proc, 6, (u64)h, (u64)msg, wp, lp, s->id, s->data) : call_raw(base, h, msg, wp, lp, uni);
    gui_lock();
    if (win_get(h) == w) w->sub_cur = keep;
    gui_unlock();
    return r;
}
API(user32_vg_subclass) { return run_sub(U32(0), U32(1), arg(c, 2), arg(c, 3), false); }
API(comctl32_DefSubclassProc) { return run_sub(U32(0), U32(1), arg(c, 2), arg(c, 3), true); }
static Sub *sub_find(Win *w, u64 proc, u64 id) { Sub *s = w ? w->subs : NULL; while (s && (s->dead || s->proc != proc || s->id != id)) s = s->next; return s; }
API(comctl32_SetWindowSubclass) {
    u64 master = api_address("user32", "vg_subclass");
    gui_lock();
    Win *w = win_get(arg(c, 0));
    Sub *s = sub_find(w, arg(c, 1), arg(c, 2));
    if (w && !s && (s = calloc(1, sizeof(*s)))) {
        *s = (Sub){ .proc = arg(c, 1), .id = arg(c, 2), .next = w->subs };
        w->subs = s;
        if (w->proc != master) w->base = w->proc, w->proc = master;
    }
    if (s) s->data = arg(c, 3);
    gui_unlock();
    return s != NULL;
}
API(comctl32_GetWindowSubclass) { gui_lock(); Sub *s = sub_find(win_get(arg(c, 0)), arg(c, 1), arg(c, 2)); if (s && P(u64, 3)) *P(u64, 3) = s->data; gui_unlock(); return s != NULL; }
API(comctl32_RemoveWindowSubclass) { gui_lock(); Sub *s = sub_find(win_get(arg(c, 0)), arg(c, 1), arg(c, 2)); if (s) s->dead = true; gui_unlock(); return s != NULL; } // giữ ô lại vì có thể đang chạy trong nó

// ==== điều khiển dựng sẵn ====
static void notify(u32 h, u32 code) { // WM_COMMAND cho cha
    gui_lock(); Win *w = win_get(h); u32 p = w && w->parent ? w->parent->h : 0; u64 id = w ? w->id : 0; gui_unlock();
    if (p) send(p, WM_COMMAND, (id & 0xffff) | (u64)code << 16, h);
}
static void redraw(u32 h) { gui_lock(); Win *w = win_get(h); if (w && vis_style(w)) invalidate(w, NULL, true, false); gui_unlock(); }
static bool font_msg(u32 h, Win *w, u32 msg, u64 wp, u64 lp, u64 *r) {
    if (msg == WM_SETFONT) { w->font = wp; if (lp & 1) redraw(h); *r = 0; return true; }
    if (msg == WM_GETFONT) { *r = w->font; return true; }
    return false;
}
static u64 owner_color(const Win *w, u32 msg, u64 dc) { u32 p = w->parent ? w->parent->h : 0; u64 b = p ? send(p, msg, dc, w->h) : 0; return b ? b : gdi_sys_brush(msg == WM_CTLCOLOREDIT ? 5 : 15); }
enum { L_CENTER = 1, L_RIGHT = 2, L_VCENTER = 4, L_WRAP = 16, L_SINGLE = 32, L_NOPREFIX = 0x800 }; // DT_*

static void button_paint(u32 h, Win *w, u32 kind, bool tick) {
    Paint ps;
    u64 dc = begin_paint(h, &ps);
    if (!dc) return;
    const Rect r = client_box(w);
    const bool off = w->style & WS_DISABLED, down = w->pushed && w->inside, lit = focus == w;
    u16 *text = wdup(w->title);
    if (kind == 11) { // BS_OWNERDRAW
        struct { u32 type, id, item, action, state, pad; u64 hwnd, dc; Rect r; u64 data; } di = { 4, (u32)w->id, 0, 1, (down ? 1u : 0) | (lit ? 16u : 0) | (off ? 4u : 0), 0, h, dc, r, 0 };
        _Static_assert(sizeof(di) == 64, "DRAWITEMSTRUCT");
        if (w->parent) send(w->parent->h, WM_DRAWITEM, w->id, &di);
    } else {
        u64 bg = owner_color(w, tick || kind == 7 ? WM_CTLCOLORSTATIC : WM_CTLCOLORBTN, dc);
        const u32 ink = off ? 0x808080 : 0;
        if (w->font) gdi_select(dc, w->font);
        gdi_fill(dc, r, bg);
        if (kind == 7) { // BS_GROUPBOX
            outline(dc, (Rect){ 0, 8, r.r, r.b }, 0xc0c0c0);
            Pt z = gdi_text_size(dc, text, -1);
            if (z.x) { gdi_fill(dc, (Rect){ 6, 0, 10 + z.x, z.y }, bg); gdi_label(dc, text, (Rect){ 8, 0, r.r, z.y }, L_SINGLE, ink); }
        } else if (tick) {
            const int y = (r.b - 13) / 2; const bool radio = kind == 4 || kind == 9;
            gdi_fill_color(dc, (Rect){ 0, y, 13, y + 13 }, 0xffffff);
            outline(dc, (Rect){ 0, y, 13, y + 13 }, down ? 0xd77800 : 0x606060);
            if (w->check && radio) gdi_fill_color(dc, (Rect){ 4, y + 4, 9, y + 9 }, 0xa05000);
            else if (w->check) for (int i = 0; i < 9; i++) { int d = i < 3 ? i : 5 - i; gdi_fill_color(dc, (Rect){ 2 + i, y + 5 + d, 3 + i, y + 8 + d }, 0xa05000); }
            gdi_label(dc, text, (Rect){ 18, 0, r.r, r.b }, L_VCENTER | L_SINGLE, ink);
        } else {
            gdi_fill_color(dc, r, down ? 0xf7e4cc : off ? 0xcccccc : 0xe1e1e1);
            outline(dc, r, down ? 0x995400 : lit || kind == 1 ? 0xd77800 : 0xadadad);
            gdi_label(dc, text, r, L_CENTER | L_VCENTER | L_SINGLE, ink);
        }
    }
    free(text);
    close_dc(dc);
}
static void button_click(u32 h, Win *w, u32 kind) {
    gui_lock();
    if (kind == 3) w->check = !w->check;
    else if (kind == 6) w->check = (w->check + 1) % 3;
    else if (kind == 9) { // nhóm radio: từ nút có WS_GROUP gần nhất phía trước tới nút có WS_GROUP kế tiếp
        Win *s = w->parent ? w->parent->child : NULL;
        for (Win *x = s; x; x = x->next) { if (x->style & WS_GROUP) s = x; if (x == w) break; }
        for (Win *x = s; x && (x == s || !(x->style & WS_GROUP)); x = x->next) if (x != w && x->cls == w->cls && (x->style & 15) == 9 && x->check) { x->check = 0; if (vis_style(x)) invalidate(x, NULL, true, false); }
        w->check = 1;
    }
    gui_unlock();
    redraw(h);
    notify(h, 0);
}
static u64 button_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    u64 r;
    Win *w = win_get(h);
    if (!w || font_msg(h, w, msg, wp, lp, &r)) return w ? r : 0;
    const u32 kind = w->style & 15;
    const bool tick = (kind >= 2 && kind <= 6) || kind == 9;
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: button_paint(h, w, kind, tick); return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        if (kind == 7) return 0;
        gui_lock(); capture = w; w->pushed = w->inside = true; gui_unlock();
        set_focus(h);
        redraw(h);
        return 0;
    case WM_MOUSEMOVE: {
        bool in = rect_has(client_box(w), (i16)lp, (i16)(lp >> 16)), flip = w->pushed && in != w->inside;
        if (w->pushed) w->inside = in;
        if (flip) redraw(h);
        return 0; }
    case WM_KEYDOWN: if (wp == ' ') { w->pushed = w->inside = true; redraw(h); } return 0;
    case WM_KEYUP: if (wp != ' ') return 0; // fall through
    case WM_LBUTTONUP: {
        gui_lock();
        bool click = w->pushed && w->inside;
        w->pushed = false;
        if (capture == w) capture = NULL;
        gui_unlock();
        redraw(h);
        if (click) button_click(h, w, kind);
        return 0; }
    case BM_CLICK: button_click(h, w, kind); return 0;
    case WM_SETFOCUS: case WM_KILLFOCUS: case WM_ENABLE: redraw(h); return 0;
    case WM_SETTEXT: r = def_proc(h, msg, wp, lp, uni); redraw(h); return r;
    case WM_GETDLGCODE: return kind == 1 ? 0x10 : tick ? 0x2000 : 0x20;
    case BM_GETCHECK: return (u64)w->check;
    case BM_SETCHECK: w->check = (int)wp; redraw(h); return 0;
    case BM_GETSTATE: return (u64)w->check | (w->pushed ? 4 : 0) | (focus == w ? 8 : 0);
    case BM_SETSTATE: w->pushed = w->inside = wp; redraw(h); return 0;
    case BM_SETSTYLE: w->style = (w->style & ~15u) | ((u32)wp & 15); redraw(h); return 0;
    default: return def_proc(h, msg, wp, lp, uni);
    }
}
static u64 static_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    u64 r;
    Win *w = win_get(h);
    if (!w || font_msg(h, w, msg, wp, lp, &r)) return w ? r : 0;
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: {
        Paint ps;
        u64 dc = begin_paint(h, &ps);
        const u32 kind = w->style & 31; const Rect box = client_box(w);
        if (w->font) gdi_select(dc, w->font);
        u64 bg = owner_color(w, WM_CTLCOLORSTATIC, dc);
        gdi_fill(dc, box, kind == 4 ? gdi_stock(4) : kind == 5 ? gdi_stock(2) : kind == 6 ? gdi_stock(0) : bg);
        u16 *text = wdup(w->title);
        if (kind == 14 && w->image) { Surf *s = surf_from_bitmap(w->image); if (s) gdi_blit_bitmap(dc, w->image, (Rect){ 0, 0, s->w, s->h }); }
        else if (kind <= 2 || kind == 11 || kind == 12)
            gdi_label(dc, text, box, (kind == 1 ? L_CENTER : kind == 2 ? L_RIGHT : 0) | (kind == 11 || w->style & 0x200 ? L_SINGLE | L_VCENTER : L_WRAP) | (w->style & 0x80 ? L_NOPREFIX : 0), w->style & WS_DISABLED ? 0x808080 : ~0u);
        else if (kind >= 7 && kind <= 9) outline(dc, box, kind == 7 ? 0 : kind == 8 ? 0x808080 : 0xffffff);
        free(text);
        close_dc(dc);
        return 0; }
    case WM_NCHITTEST: return w->style & 0x100 ? 1 : (u32)-1; // SS_NOTIFY, nếu không thì chuột đi xuyên
    case WM_LBUTTONDOWN: notify(h, 0); return 0;
    case WM_SETTEXT: r = def_proc(h, msg, wp, lp, uni); redraw(h); return r;
    case STM_SETIMAGE: r = w->image; w->image = lp; redraw(h); return r;
    case STM_GETIMAGE: return w->image;
    default: return def_proc(h, msg, wp, lp, uni);
    }
}
static void edit_insert(Win *w, const u16 *s, int n) { // thay đoạn đang chọn. Giữ khoá
    int len = w->title ? (int)wlen(w->title) : 0, a = MIN(MIN(w->sel0, w->sel1), len), b = MIN(MAX(w->sel0, w->sel1), len);
    n = MIN(n, MAX(w->limit - (len - (b - a)), 0));
    u16 *t = malloc((size_t)(len + n + 1) * 2);
    if (!t) return;
    if (a) memcpy(t, w->title, (size_t)a * 2);
    if (n) memcpy(t + a, s, (size_t)n * 2);
    if (len - b) memcpy(t + a + n, w->title + b, (size_t)(len - b) * 2);
    t[len - (b - a) + n] = 0;
    free(w->title);
    w->title = t; w->sel0 = w->sel1 = a + n; w->modified = true;
}
static void edit_paint(u32 h, Win *w, int len) {
    Paint ps;
    u64 dc = begin_paint(h, &ps);
    const Rect r = client_box(w); const u32 st = w->style; const bool multi = st & 4, lit = focus == w;
    if (w->font) gdi_select(dc, w->font);
    gdi_fill(dc, r, owner_color(w, st & (0x800 | WS_DISABLED) ? WM_CTLCOLORSTATIC : WM_CTLCOLOREDIT, dc));
    u16 *text = wdup(w->title);
    if (st & 0x20 && text) for (u16 *p = text; *p; p++) *p = '*'; // ES_PASSWORD
    const Pt z = gdi_text_size(dc, (const u16[1]){ 'x' }, 1);
    const int a = MIN(w->sel0, w->sel1), b = MAX(w->sel0, w->sel1), fit = MAX((r.r - 4) / z.x, 1), from = !multi && w->sel1 > fit - 1 ? w->sel1 - fit + 1 : 0;
    if (!multi && b > a && lit) gdi_fill_color(dc, (Rect){ MAX(2 + (a - from) * z.x, 2), 2, 2 + (b - from) * z.x, 2 + z.y }, 0xffd7a8);
    if (text) gdi_label(dc, text + MIN(from, len), (Rect){ 2, 2, r.r - 2, r.b }, (multi ? L_WRAP : L_SINGLE) | L_NOPREFIX | (st & 1 ? L_CENTER : st & 2 ? L_RIGHT : 0), st & WS_DISABLED ? 0x808080 : ~0u);
    if (lit && !multi) gdi_fill_color(dc, (Rect){ 2 + (w->sel1 - from) * z.x, 2, 3 + (w->sel1 - from) * z.x, 2 + z.y }, 0);
    free(text);
    close_dc(dc);
}
static u64 edit_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    u64 r = 0;
    Win *w = win_get(h);
    if (!w || font_msg(h, w, msg, wp, lp, &r)) return r;
    const int len = w->title ? (int)wlen(w->title) : 0;
    const bool multi = w->style & 4, locked = w->style & 0x800;
    bool edited = false;
    if (msg == WM_CHAR) msg = wp == 3 ? WM_COPY : wp == 24 ? WM_CUT : wp == 22 ? WM_PASTE : msg; // Ctrl+C, X, V
    if (locked && (msg == WM_CHAR || msg == WM_PASTE || msg == WM_CLEAR)) return 0;
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: edit_paint(h, w, len); return 0;
    case WM_LBUTTONDOWN: w->sel0 = w->sel1 = MIN(MAX(((i16)lp + 2) / 8, 0), len); set_focus(h); break;
    case WM_SETFOCUS: redraw(h); notify(h, 0x100); return 0;
    case WM_KILLFOCUS: redraw(h); notify(h, 0x200); return 0;
    case WM_CHAR: {
        const u16 ch = (u16)wp;
        gui_lock();
        if (ch == 1) w->sel0 = 0, w->sel1 = len; // Ctrl+A
        else if (ch == 8) { if (w->sel0 == w->sel1 && w->sel1 > 0) w->sel0 = w->sel1 - 1; if ((edited = w->sel0 != w->sel1)) edit_insert(w, NULL, 0); }
        else if (ch == '\r') { if ((edited = multi)) edit_insert(w, (const u16[2]){ '\r', '\n' }, 2); }
        else if ((edited = (ch >= 32 || ch == '\t') && (!(w->style & 0x2000) || (ch >= '0' && ch <= '9')))) edit_insert(w, &ch, 1); // ES_NUMBER
        gui_unlock();
        break; }
    case WM_KEYDOWN: {
        int at = w->sel1;
        gui_lock();
        if (wp == 0x25) at--; else if (wp == 0x27) at++; else if (wp == 0x24) at = 0; else if (wp == 0x23) at = len;
        else if (wp == 0x2e && !locked) { if (w->sel0 == at) w->sel0 = MIN(at + 1, len); if ((edited = w->sel0 != at)) edit_insert(w, NULL, 0); at = w->sel1; }
        else { gui_unlock(); return 0; }
        w->sel1 = MIN(MAX(at, 0), len);
        if (edited || !(w->q->keys[0x10] & 0x80)) w->sel0 = w->sel1;
        gui_unlock();
        break; }
    case WM_SETTEXT: r = def_proc(h, msg, wp, lp, uni); w->sel0 = w->sel1 = 0; w->modified = false; edited = true; break;
    case WM_COPY: case WM_CUT: {
        gui_lock();
        int a = MIN(w->sel0, w->sel1), b = MAX(w->sel0, w->sel1);
        if (b > a) clip_put(w->title + a, b - a);
        if ((edited = msg == WM_CUT && b > a && !locked)) edit_insert(w, NULL, 0);
        gui_unlock();
        break; }
    case WM_CLEAR: gui_lock(); edit_insert(w, NULL, 0); gui_unlock(); edited = true; break;
    case WM_PASTE: { u16 *t = NULL; if ((edited = clip_text(&t))) { gui_lock(); edit_insert(w, t, (int)wlen(t)); gui_unlock(); } free(t); break; }
    case EM_REPLACESEL: { u16 *t = text_arg(lp, uni); gui_lock(); edit_insert(w, t, t ? (int)wlen(t) : 0); gui_unlock(); free(t); edited = true; break; }
    case EM_GETSEL: { u32 a = (u32)MIN(w->sel0, w->sel1), b = (u32)MAX(w->sel0, w->sel1); if (wp) *(u32 *)wp = a; if (lp) *(u32 *)lp = b; return pack((int)a, (int)b); }
    case EM_SETSEL: w->sel1 = (i32)lp < 0 ? len : MIN((i32)lp, len); w->sel0 = (i32)wp < 0 ? w->sel1 : MIN((i32)wp, len); r = 1; break;
    case WM_GETDLGCODE: return 0x89 | (multi ? 4 : 0);
    case EM_GETMODIFY: return w->modified;
    case EM_SETMODIFY: w->modified = wp; return 0;
    case EM_GETLINECOUNT: r = 1; for (int i = 0; i < len; i++) r += w->title[i] == '\n'; return r;
    case EM_SETLIMITTEXT: w->limit = wp ? (int)MIN(wp, 0x7ffffffeu) : 0x7ffffffe; return 0;
    case EM_SETREADONLY: w->style = wp ? w->style | 0x800 : w->style & ~0x800u; r = 1; break;
    default: return def_proc(h, msg, wp, lp, uni);
    }
    redraw(h);
    if (edited) { notify(h, 0x400); notify(h, 0x300); } // EN_UPDATE, EN_CHANGE
    return r;
}

// ==== bàn phím và chuột ====
API(user32_GetKeyState) { u8 k = queue()->keys[arg(c, 0) & 255]; return (u16)((k & 0x80 ? 0xff80 : 0) | (k & 1)); }
API(user32_GetAsyncKeyState) {
    queue();
    gui_lock();
    pump_input();
    u8 *k = &async_keys[arg(c, 0) & 255];
    u16 r = (u16)((*k & 0x80 ? 0x8000 : 0) | (*k >> 1 & 1));
    *k &= ~2;
    gui_unlock();
    return r;
}
API(user32_GetKeyboardState) { const u8 *k = gui_keys(); for (int i = 0; i < 256; i++) P(u8, 0)[i] = k[i] & 0x81; return 1; }
API(user32_SetKeyboardState) { memcpy(queue()->keys, P(u8, 0), 256); return 1; }
static u32 vk_char(int vk, bool shift, bool caps, bool ctrl) { // bàn phím Mỹ; 0 nếu phím không ra chữ
    static const struct { u8 vk, lo, hi, ctl; } k[] = { { 0x6a, '*', '*', 0 }, { 0x6b, '+', '+', 0 }, { 0x6d, '-', '-', 0 }, { 0x6e, '.', '.', 0 }, { 0x6f, '/', '/', 0 }, { 8, 8, 8, 127 }, { 9, 9, 9, 0 }, { 13, 13, 13, 10 }, { 27, 27, 27, 27 }, { 32, 32, 32, 32 },
        { 0xba, ';', ':', 0 }, { 0xbb, '=', '+', 0 }, { 0xbc, ',', '<', 0 }, { 0xbd, '-', '_', 31 }, { 0xbe, '.', '>', 0 }, { 0xbf, '/', '?', 0 }, { 0xc0, '`', '~', 0 }, { 0xdb, '[', '{', 27 }, { 0xdc, '\\', '|', 28 }, { 0xdd, ']', '}', 29 }, { 0xde, '\'', '"', 0 }, { 0xe2, '\\', '|', 28 } };
    if (vk >= 'A' && vk <= 'Z') return ctrl ? (u32)vk - 64 : (u32)vk + (shift != caps ? 0 : 32);
    if (vk >= '0' && vk <= '9') return ctrl ? 0 : shift ? (u8)")!@#$%^&*("[vk - '0'] : (u32)vk;
    if (vk >= 0x60 && vk <= 0x69) return (u32)vk - 0x60 + '0';
    for (size_t i = 0; i < sizeof(k) / sizeof(*k); i++) if (k[i].vk == vk) return ctrl ? k[i].ctl : shift ? k[i].hi : k[i].lo;
    return 0;
}
static u32 state_char(int vk, const u8 *k) { return vk_char(vk, k[0x10] & 0x80, k[0x14] & 1, k[0x11] & 0x80 && !(k[0x12] & 0x80)); }
API(user32_TranslateMessage) {
    const Msg m = *P(Msg, 0);
    if (m.message != WM_KEYDOWN && m.message != WM_SYSKEYDOWN) return m.message == WM_KEYUP || m.message == WM_SYSKEYUP;
    Queue *q = queue();
    u32 ch = state_char((int)m.wp & 255, q->keys);
    if (ch) { gui_lock(); push(&q->posted, (Msg){ .hwnd = m.hwnd, .message = m.message == WM_KEYDOWN ? WM_CHAR : WM_SYSCHAR, .wp = ch, .lp = m.lp, .time = m.time, .pt = m.pt }); gui_unlock(); }
    return 1;
}
static u64 map_key(u32 v, u32 type) { // MAPVK_*
    if (type == 0) return v < 256 ? vk_scan[v] : 0;
    if (type == 4) return v < 256 && vk_scan[v] ? vk_scan[v] | (vk_ext((int)v) ? 0xe000u : 0) : 0;
    if (type == 2) return v < 256 ? (v >= 'A' && v <= 'Z' ? v : vk_char((int)v, false, false, false)) : 0;
    if (type != 1 && type != 3) return 0;
    const bool ext = v & 0xe000;
    v &= 0xff;
    if (type == 3 && (v == 0x2a || v == 0x36)) return v == 0x2a ? 0xa0 : 0xa1;
    if (type == 3 && (v == 0x1d || v == 0x38)) return (v == 0x1d ? 0xa2u : 0xa4u) + ext;
    if (v == 0x36) return 0x10;
    for (int pass = 0; pass < 2; pass++) for (int i = 8; i < 256; i++) if (vk_scan[i] == v && (pass || i < 0x60 || i > 0x69) && (type == 1 || pass || vk_ext(i) == ext)) return (u64)i;
    return 0;
}
API(user32_MapVirtualKeyW) { return map_key(U32(0), U32(1)); }
static u64 key_scan(u32 ch) { for (int s = 0; s < 2; s++) for (int v = 8; v < 256; v++) if (!(v >= 0x60 && v <= 0x6f) && vk_char(v, s, false, false) == ch) return (u64)(v | s << 8); return 0xffff; }
API(user32_VkKeyScanW) { return key_scan((u16)arg(c, 0)); }
API(user32_VkKeyScanA) { return key_scan((u8)arg(c, 0)); }
static u32 to_char(Cpu *c) { return U32(1) & 0x8000 ? 0 : state_char((int)arg(c, 0) & 255, P(u8, 2) ? P(u8, 2) : gui_keys()); }
API(user32_ToUnicode) { u32 ch = to_char(c); u16 *o = P(u16, 3); int cap = I32(4); if (!ch || !o || cap < 1) return 0; o[0] = (u16)ch; if (cap > 1) o[1] = 0; return 1; } // (vk, scan, *trạng thái, *ra, cỡ, cờ)
API(user32_ToAscii) { u32 ch = to_char(c); if (!ch) return 0; *P(u16, 3) = (u16)ch; return 1; }
static u64 key_name(Cpu *c, bool wide) {
    static const struct { u8 vk; const char *name; } k[] = { { 8, "Backspace" }, { 9, "Tab" }, { 13, "Enter" }, { 27, "Esc" }, { 32, "Space" }, { 0x14, "Caps Lock" }, { 0x21, "Page Up" }, { 0x22, "Page Down" }, { 0x23, "End" }, { 0x24, "Home" }, { 0x25, "Left" }, { 0x26, "Up" }, { 0x27, "Right" }, { 0x28, "Down" },
        { 0x2d, "Insert" }, { 0x2e, "Delete" }, { 0xa0, "Shift" }, { 0xa1, "Right Shift" }, { 0xa2, "Ctrl" }, { 0xa3, "Right Ctrl" }, { 0xa4, "Alt" }, { 0xa5, "Right Alt" }, { 0x90, "Num Lock" }, { 0x91, "Scroll Lock" } };
    u32 lp = U32(0); int vk = (int)map_key((lp >> 16 & 0xff) | (lp >> 24 & 1 ? 0xe000 : 0), 3);
    char s[16] = "";
    for (size_t i = 0; i < sizeof(k) / sizeof(*k); i++) if (k[i].vk == vk) snprintf(s, sizeof(s), "%s", k[i].name);
    if (vk >= 0x70 && vk <= 0x7b) snprintf(s, sizeof(s), "F%d", vk - 0x6f);
    if (!*s) { u32 ch = (u32)map_key((u32)vk, 2); if (ch > 32) s[0] = (char)ch, s[1] = 0; }
    u16 *w = a2wdup(s);
    u64 r = text_give(w, arg(c, 1), I32(2), wide);
    free(w);
    return r;
}
API(user32_GetKeyNameTextA) { return key_name(c, false); }
API(user32_GetKeyNameTextW) { return key_name(c, true); }

API(user32_GetCursorPos) { queue(); gui_lock(); pump_input(); *P(Pt, 0) = cursor; gui_unlock(); return 1; }
API(user32_SetCursorPos) { queue(); gui_lock(); Pt old = cursor; move_cursor(I32(0), I32(1)); if (old.x != cursor.x || old.y != cursor.y) mouse_msg(WM_MOUSEMOVE, 0); gui_unlock(); return 1; }
API(user32_ClipCursor) { screen_init(); gui_lock(); const Rect *r = P(Rect, 0); clipped = r != NULL; if (r) cursor_clip = *r; move_cursor(cursor.x, cursor.y); gui_unlock(); return 1; }
API(user32_GetClipCursor) { screen_init(); *P(Rect, 0) = clipped ? cursor_clip : screen_box(); return 1; }
API(user32_ShowCursor) { gui_lock(); int n = U32(0) ? ++cursor_show : --cursor_show; gui_unlock(); return (u32)n; }
API(user32_SetCursor) { gui_lock(); u64 old = cursor_now; cursor_now = arg(c, 0); gui_unlock(); return old; }
API(user32_GetCursor) { return cursor_now; }
API(user32_GetCursorInfo) { u8 *p = P(u8, 0); *(u32 *)(void *)(p + 4) = cursor_show >= 0 && cursor_now; *(u64 *)(void *)(p + 8) = cursor_now; *(Pt *)(void *)(p + 16) = cursor; return 1; }
static u64 set_capture(u32 h) {
    gui_lock(); u32 old = capture ? capture->h : 0; capture = win_get(h); gui_unlock();
    if (old && old != h) tell(old, WM_CAPTURECHANGED, 0, h);
    return old;
}
API(user32_SetCapture) { return set_capture(U32(0)); }
API(user32_ReleaseCapture) { set_capture(0); return 1; }
API(user32_GetCapture) { gui_lock(); u64 h = capture ? capture->h : 0; gui_unlock(); return h; }
API(user32_TrackMouseEvent) { const u8 *p = P(u8, 0); u32 f = *(const u32 *)(const void *)(p + 4); if (f & 0x80000000u) track_win = 0; else if (f & 2) track_win = *(const u32 *)(const void *)(p + 8); return 1; }
static void inject(ScreenEvent e) { queue(); gui_lock(); input_event(&e); gui_unlock(); }
static void inject_mouse(u32 f, int x, int y, i32 data) { // MOUSEEVENTF_*
    if (f & 1) inject(f & 0x8000 ? (ScreenEvent){ .type = SE_MOVE, .x = (i32)((i64)x * screen_w / 65536), .y = (i32)((i64)y * screen_h / 65536) } : (ScreenEvent){ .type = SE_RELATIVE, .x = x, .y = y });
    for (int k = 0; k < 8; k++) if (f >> (1 + k) & 1) inject((ScreenEvent){ .type = SE_BUTTON, .button = (u8)(k / 2 == 3 && data == 2 ? 4 : k / 2), .down = !(k & 1) });
    if (f & 0x800) inject((ScreenEvent){ .type = SE_WHEEL, .wheel = data });
}
API(user32_SendInput) { // INPUT: loại, rồi hợp 32 byte
    u32 n = U32(0), size = U32(2); const u8 *p = P(u8, 1);
    for (u32 i = 0; i < n; i++, p += size) {
        const u32 type = *(const u32 *)(const void *)p; const i32 *v = (const i32 *)(const void *)(p + 8);
        if (type == 0) { inject_mouse((u32)v[3], v[0], v[1], v[2]); continue; }
        if (type != 1) continue;
        const u16 vk = (u16)v[0], scan = (u16)((u32)v[0] >> 16); const u32 f = (u32)v[1];
        if (f & 4) { if (!(f & 2)) inject((ScreenEvent){ .type = SE_TEXT, .ch = scan }); } // KEYEVENTF_UNICODE
        else inject((ScreenEvent){ .type = SE_KEY, .key = f & 8 ? (u16)map_key(scan | (f & 1 ? 0xe000u : 0), 3) : vk, .down = !(f & 2) });
    }
    return n;
}
API(user32_keybd_event) { inject((ScreenEvent){ .type = SE_KEY, .key = (u8)arg(c, 0), .down = !(U32(2) & 2) }); return 0; }
API(user32_mouse_event) { inject_mouse(U32(0), I32(1), I32(2), I32(3)); return 0; }

// ---- nhập thô ----
API(user32_RegisterRawInputDevices) {
    const RawDev *d = P(RawDev, 0);
    gui_lock();
    for (u32 i = 0; i < U32(1); i++) {
        int k = 0;
        while (k < raw_n && (raw_dev[k].page != d[i].page || raw_dev[k].usage != d[i].usage)) k++;
        if (d[i].flags & 1) { if (k < raw_n) raw_dev[k] = raw_dev[--raw_n]; } // RIDEV_REMOVE
        else if (k < 16) { raw_dev[k] = d[i]; raw_n = MAX(raw_n, k + 1); }
    }
    gui_unlock();
    return 1;
}
API(user32_GetRegisteredRawInputDevices) { u32 *n = P(u32, 1), k = (u32)raw_n; if (!P(RawDev, 0)) { *n = k; return 0; } k = MIN(k, *n); memcpy(P(RawDev, 0), raw_dev, k * sizeof(RawDev)); return k; }
API(user32_GetRawInputData) { // (handle, lệnh, *ra, *cỡ, cỡ đầu)
    u32 h = U32(0), *size = P(u32, 3);
    if (h >> 24 != 0x52 || !size) return ~0u;
    const u8 *r = raw_ring[h & 255];
    u32 need = U32(1) == 0x10000005 ? 24 : *(const u32 *)(const void *)(r + 4);
    if (!P(u8, 2)) { *size = need; return 0; }
    if (*size < need) { *size = need; set_err(c, 122); return ~0u; }
    memcpy(P(u8, 2), r, need);
    return need;
}

// ==== con của hộp thoại ====
static u64 item(u64 parent, u32 id) { gui_lock(); Win *w = win_get(parent), *k = w ? w->child : NULL; while (k && (u32)k->id != id) k = k->next; u64 r = k ? k->h : 0; gui_unlock(); return r; }
API(user32_GetDlgItem) { u64 r = item(arg(c, 0), U32(1)); if (!r) set_err(c, 1421); return r; }
API(user32_SetDlgItemTextA) { return gui_send(item(arg(c, 0), U32(1)), WM_SETTEXT, 0, arg(c, 2), false); }
API(user32_SetDlgItemTextW) { return gui_send(item(arg(c, 0), U32(1)), WM_SETTEXT, 0, arg(c, 2), true); }
API(user32_GetDlgItemTextA) { return gui_send(item(arg(c, 0), U32(1)), WM_GETTEXT, U32(3), arg(c, 2), false); }
API(user32_GetDlgItemTextW) { return gui_send(item(arg(c, 0), U32(1)), WM_GETTEXT, U32(3), arg(c, 2), true); }
API(user32_SetDlgItemInt) { char s[16]; if (U32(3)) snprintf(s, sizeof(s), "%d", I32(2)); else snprintf(s, sizeof(s), "%u", U32(2)); return gui_send(item(arg(c, 0), U32(1)), WM_SETTEXT, 0, (u64)s, false); }
API(user32_GetDlgItemInt) { char s[32] = "", *e; u32 *ok = P(u32, 2); gui_send(item(arg(c, 0), U32(1)), WM_GETTEXT, sizeof(s), (u64)s, false); long v = strtol(s, &e, 10); if (ok) *ok = e != s; return (u32)v; }
API(user32_SendDlgItemMessageA) { return gui_send(item(arg(c, 0), U32(1)), U32(2), arg(c, 3), arg(c, 4), false); }
API(user32_SendDlgItemMessageW) { return gui_send(item(arg(c, 0), U32(1)), U32(2), arg(c, 3), arg(c, 4), true); }
API(user32_CheckDlgButton) { send(item(arg(c, 0), U32(1)), BM_SETCHECK, U32(2), 0); return 1; }
API(user32_IsDlgButtonChecked) { return send(item(arg(c, 0), U32(1)), BM_GETCHECK, 0, 0); }

// ==== thanh cuộn: chỉ nhớ số, chưa vẽ ====
typedef struct { u32 size, mask; i32 min, max; u32 page; i32 pos, track; } ScrollInfo; // SCROLLINFO
static int *bar(Cpu *c) { Win *w = win_get(arg(c, 0)); return w ? w->scroll[U32(1) == 1] : NULL; }
API(user32_SetScrollInfo) { gui_lock(); int *s = bar(c), r = 0; const ScrollInfo *i = P(ScrollInfo, 2); if (s) { if (i->mask & 1) s[0] = i->min, s[1] = i->max; if (i->mask & 2) s[2] = (int)i->page; if (i->mask & 4) s[3] = i->pos; r = s[3] = MAX(MIN(s[3], s[1] - MAX(s[2] - 1, 0)), s[0]); } gui_unlock(); return (u32)r; }
API(user32_GetScrollInfo) { gui_lock(); int *s = bar(c); ScrollInfo *i = P(ScrollInfo, 2); if (s) { if (i->mask & 1) i->min = s[0], i->max = s[1]; if (i->mask & 2) i->page = (u32)s[2]; if (i->mask & 4) i->pos = s[3]; if (i->mask & 16) i->track = s[3]; } gui_unlock(); return s != NULL; }
API(user32_SetScrollPos) { gui_lock(); int *s = bar(c), old = s ? s[3] : 0; if (s) s[3] = I32(2); gui_unlock(); return (u32)old; }
API(user32_GetScrollPos) { gui_lock(); int *s = bar(c), r = s ? s[3] : 0; gui_unlock(); return (u32)r; }
API(user32_SetScrollRange) { gui_lock(); int *s = bar(c); if (s) s[0] = I32(2), s[1] = I32(3); gui_unlock(); return s != NULL; }
API(user32_GetScrollRange) { gui_lock(); int *s = bar(c); if (s) *P(i32, 2) = s[0], *P(i32, 3) = s[1]; gui_unlock(); return s != NULL; }

// ==== cửa cho nt_gui.c ====
void gui_set_mode(int w, int h) { // đổi độ phân giải là đổi cỡ màn hình ảo, backend tự co giãn
    u32 list[256]; int n = 0;
    gui_lock();
    if (w == screen_w && h == screen_h) { gui_unlock(); return; }
    screen_w = w; screen_h = h;
    changed();
    move_cursor(cursor.x, cursor.y);
    for (Win *t = tops; t && n < 256; t = t->next) list[n++] = t->h;
    gui_unlock();
    for (int i = 0; i < n; i++) tell(list[i], WM_DISPLAYCHANGE, 32, pack(w, h));
}
API(user32_SetMenu) { u32 h = U32(0); gui_lock(); Win *w = win_get(h); if (w) w->menu = arg(c, 1); gui_unlock(); return w && set_pos(h, 0, 0, 0, 0, 0, NOSIZE | NOMOVE | NOZORDER | NOACTIVATE | FRAMECHANGED); }
API(user32_GetWindowInfo) { // WINDOWINFO
    gui_lock();
    Win *w = win_get(arg(c, 0)); u8 *o = P(u8, 1);
    if (w && o) {
        Pt p = client_org(w); Rect r[2] = { screen_rect(w), rect_move(client_box(w), p.x, p.y) };
        u32 b = (u32)win_frame(w).l, v[6] = { w->style, w->ex, active == w, b, b, 0x0a000000 };
        memcpy(o + 4, r, 32); memcpy(o + 36, v, 24);
    }
    gui_unlock();
    return w && o;
}
API(user32_GetGUIThreadInfo) { u8 *o = P(u8, 1); gui_lock(); u64 v[3] = { active ? active->h : 0, focus ? focus->h : 0, capture ? capture->h : 0 }; gui_unlock(); memset(o + 4, 0, 68); memcpy(o + 8, v, 24); return 1; }
