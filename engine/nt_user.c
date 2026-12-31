// Lõi user32: cửa sổ, hàng đợi thông điệp, nhập liệu, vẽ lại, điều khiển dựng sẵn.
// Mỗi cửa sổ cấp cao nhất có mặt ảnh riêng, màn hình được ghép lúc trình, nên cửa sổ đè nhau không bắt chương trình vẽ lại.
// Mọi WndProc được gọi khi không giữ khoá nào, vì nó có thể quay lại đây hoặc nhảy thẳng ra ngoài.
#define GUI_INTERNAL
#include "nt_obj.h"
#include "screen.h"
#include "toi_uu.h"
#include "frame_log.h"
#include "tap.h"
#include "nt_ban.h"
#include "nt_thieu.h"
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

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
    BM_GETIMAGE = 0xf6, BM_SETIMAGE, WM_SETREDRAW = 0xb, WM_CONTEXTMENU = 0x7b, WM_NCRBUTTONDOWN = 0xa4, WM_NCRBUTTONUP, WM_INITDIALOG = 0x110, WM_HSCROLL = 0x114, WM_VSCROLL, WM_INITMENU, WM_INITMENUPOPUP,
    WM_MENUSELECT = 0x11f, WM_MENUCHAR, WM_ENTERIDLE, WM_MENUCOMMAND = 0x126, WM_UNINITMENUPOPUP = 0x125, WM_RBUTTONUP = 0x205, WM_ENTERMENULOOP = 0x211, WM_EXITMENULOOP, WM_NEXTDLGCTL = 0x28, WM_MEASUREITEM = 0x2c, WM_DELETEITEM, WM_VKEYTOITEM,
    WM_CHARTOITEM, WM_COMPAREITEM = 0x39, WM_NOTIFY = 0x4e, WM_UNDO = 0x304, WM_PRINTCLIENT = 0x318, WM_CANCELMODE = 0x1f, WM_USER_LIST = 0x3f7, // tin nội bộ giữa danh sách và hộp sổ xuống
    WM_COPYDATA = 0x4a, EM_GETSEL = 0xb0, EM_SETSEL, EM_GETMODIFY = 0xb8, EM_SETMODIFY, EM_GETLINECOUNT, EM_REPLACESEL = 0xc2, EM_SETLIMITTEXT = 0xc5, EM_SETREADONLY = 0xcf,
};
#define WS_POPUP 0x80000000u
enum { WS_CHILD = 0x40000000, WS_MINIMIZE = 0x20000000, WS_VISIBLE = 0x10000000, WS_DISABLED = 0x8000000, WS_CLIPSIBLINGS = 0x4000000, WS_CLIPCHILDREN = 0x2000000, WS_MAXIMIZE = 0x1000000,
       WS_VSCROLL = 0x200000, WS_HSCROLL = 0x100000, WS_TABSTOP = 0x10000, WS_CAPTION = 0xc00000, WS_BORDER = 0x800000, WS_DLGFRAME = 0x400000, WS_SYSMENU = 0x80000, WS_THICKFRAME = 0x40000, WS_GROUP = 0x20000, WS_MINIMIZEBOX = 0x20000, WS_MAXIMIZEBOX = 0x10000 };
enum { EX_DLGFRAME = 1, EX_NOPARENTNOTIFY = 4, EX_TOPMOST = 8, EX_TRANSPARENT = 0x20, EX_TOOL = 0x80, EX_CLIENTEDGE = 0x200, EX_STATICEDGE = 0x20000, EX_LAYERED = 0x80000, EX_NOACTIVATE = 0x8000000, EX_CONTROLPARENT = 0x10000, EX_LEFTSCROLL = 0x4000 };
enum { NOSIZE = 1, NOMOVE = 2, NOZORDER = 4, NOREDRAW = 8, NOACTIVATE = 16, FRAMECHANGED = 32, SHOWWINDOW = 64, HIDEWINDOW = 128, NOSENDCHANGING = 1024, NOCLIENTSIZE = 0x800, NOCLIENTMOVE = 0x1000, STATECHANGE = 0x8000, WILL_ACTIVATE = 0x10000 }; // ba cờ cuối: Windows tự ghi vào WM_WINDOWPOSCHANGED
#define CAPTION_H (screen_top ? 30 : 23)
enum { MENU_H = 20, BAR_W = 17 }; // BAR_W: bề dày thanh cuộn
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
typedef struct { Msg *m; int n, cap; u32 *fresh; bool hw; } List; // hw: hàng nhập liệu
typedef struct Queue Queue;
typedef struct Sent { struct Sent *next; int ban; u32 h, msg; u64 wp, lp, result, callback, data; bool uni, done, lost, nowait, busy; Queue *from; struct Sent *up; } Sent; // lost: người gửi đã đi, bên nhận giải phóng. busy: đã ReplyMessage nhưng bên nhận còn cầm. up: thư đang xử lý dở bên ngoài thư này. ban: số thư của tiến trình khác, cộng 1
struct Queue {
    Queue *next; Thread *t; u32 tid; pthread_cond_t cv; bool woken, quit; int quit_code;
    u32 fresh, clear, only;                         // QS_*: loại thông điệp mới tới từ lần ngó hàng đợi trước; bit phải xoá ở lần ngó này; PM_QS_* của lần ngó này
    List posted, input; Sent *sent, *cur; u8 keys[256]; u32 time; Pt pt; u64 extra;
    u32 hook_at;                                    // móc đang chạy, để CallNextHookEx biết đi tiếp từ đâu
    u64 event;                                      // có tín hiệu cùng lúc với cv, cho MsgWaitForMultipleObjects chờ chung với handle của chương trình
    double spin_from, spin_last;                    // luồng đang hỏi PeekMessage liên tục mà không làm gì khác, từ lúc nào
};
typedef struct Prop { struct Prop *next; u16 *name; u64 value; } Prop;
typedef struct Sub { struct Sub *next; u64 proc, id, data; bool dead; } Sub; // SetWindowSubclass
typedef struct Win Win;
typedef struct { int min, max, page, pos, track; bool dim[2], used; } Bar; // dim: mờ mũi tên đầu, cuối (EnableScrollBar). track: chỗ con trượt khi đang kéo
struct Win {
    bool composition, attached;
    bool owe_size, to_max, layered, themed; u32 affinity; i32 dpi; // themed: có thanh tiêu đề lúc tạo, Windows vẽ khung theo chủ đề và báo WM_UAHDESTROYWINDOW lúc hủy. owe_size: còn nợ WM_SIZE, WM_MOVE lúc hiện lần đầu. to_max: khôi phục về phóng to. dpi: ngữ cảnh DPI lúc tạo
    Surf *early_frame;
    u32 h, idx; bool dying, uni, msgonly, lit, erase, nc_dirty, frozen;   // frozen: WM_SETREDRAW tắt
    Win *parent, *child, *next, *owner, *free_next; // child: con trên cùng; next: cửa sổ ngay bên dưới
    Class *cls; Queue *q; u64 proc, id, user, inst, icon, small, menu, sysmenu; u32 style, ex; u16 *title;
    Rect wr, cr, normal; Rgn update;                // wr, cr theo toạ độ client của cha, hoặc của màn hình. update: phần chờ vẽ lại, toạ độ client
    Surf *surf; Rgn shape; bool shaped, per_pixel, keyed; u32 key; u8 alpha;
    u8 *extra; u64 owndc; Prop *props; Sub *subs, *sub_cur; u64 base;
    Bar bar[2]; u32 bars;                           // ngang, dọc; bit kiểu của những thanh đang chiếm chỗ trong khung
    u32 painted;                                    // present_no lúc BeginPaint gần nhất
    double first_draw;                              // lần hiện đầu tiên mà chương trình chưa vẽ gì; 0: đã vẽ
    u64 font, image; int check; bool pushed, inside; // trạng thái của nút và nhãn
    BanWin *pub; bool fresh;                        // bản đã đưa lên mặt bàn chung; fresh: ảnh đổi từ lần chép trước
    void *ctl, *dlg; void (*ctl_free)(Win *);       // dữ liệu riêng của điều khiển (nt_ctl.c), của hộp thoại (nt_dlg.c)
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
static struct { bool dirty, big, blit, hard; u64 dc; double since; } pend; // việc vẽ chưa lên màn hình. hard: có nét vẽ ngoài WM_PAINT. since: nét vẽ đầu tiên, 0 nếu chưa có
static u32 present_no = 1;                              // số lần trình, để biết cửa sổ nào đã vẽ từ lần trình trước
static double last_show;

// ==== gọi qua lại ====
static u64 call_list(u64 fn, int n, va_list v) {
    u64 a[16];
    for (int i = 0; i < n && i < 16; i++) a[i] = va_arg(v, u64);
    return fn ? guest_call(&self->cpu, fn, n, a) : 0;
}
u64 gcall(u64 fn, int n, ...) { va_list v; va_start(v, n); u64 r = call_list(fn, n, v); va_end(v); return r; }
u64 kcall(const char *name, int n, ...) { va_list v; va_start(v, n); u64 r = call_list(api_address("kernel32", name), n, v); va_end(v); return r; }

// ==== chữ ====
static const u16 empty_text[1];
u16 *wdup(const u16 *s) { if (!s) s = empty_text; size_t n = wlen(s); u16 *o = malloc((n + 1) * 2); if (o) memcpy(o, s, n * 2), o[n] = 0; return o; }
u16 *a2wdup(const char *s) { size_t n = s ? a2w(s, -1, NULL, 0) : 0; u16 *o = malloc((n + 1) * 2); if (o) { o[0] = 0; if (n) a2w(s, -1, o, n + 1); } return o; }
char *w2adup(const u16 *s) { size_t n = s ? w2a(s, -1, NULL, 0) : 0; char *o = malloc(n + 1); if (o) { o[0] = 0; if (n) w2a(s, -1, o, n + 1); } return o; }
u16 lower16(u16 u);
u16 wlow(u16 c) { return c < 128 ? (u16)(c >= 'A' && c <= 'Z' ? c + 32 : c) : lower16(c); }
u16 wup(u16 c) { return c < 128 ? (u16)(c >= 'a' && c <= 'z' ? c - 32 : c) : upper16(c); }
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
    if (!(++win_ver[i] & (ban_on ? 0x3ff : 0x7fff))) win_ver[i]++;
    *w = (Win){ .idx = i, .h = (ban_on ? (u32)ban_slot << 26 | (u32)(win_ver[i] & 0x3ff) << 16 : (u32)(win_ver[i] & 0x7fff) << 16) | (0x100 + i * 2), .alpha = 255, .bar = { { .max = 100 }, { .max = 100 } } };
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
static bool pending(const Win *w) { return w->update.n > 0; }
static void changed(void) { win_gen++; desk_stale = true; pend.dirty = true; }

// ==== mặt bàn chung (nt_ban.c) ====
static u32 ban_lift, ban_seen;                      // ban_lift: cửa sổ vừa được đưa lên trên mọi cửa sổ khác
static void ban_sync(void) { // giữ khoá: đưa những gì đổi ở cửa sổ cấp cao nhất lên bảng chung. Không đổi gì thì chỉ là vài phép so
    if (!ban_on) return;
    static u32 last[BAN_WINS]; static int last_n; static BanWin b; u32 mine[BAN_WINS]; int n = 0; bool any = false;
    for (Win *w = tops, *next; w; w = next) {
        next = w->child;
        if (!next) {
            Win *p = w;
            while (p && !p->next) p = p->parent;
            next = p ? p->next : NULL;
        }
        if (!w->h || w->dying) continue;
        memset(&b, 0, sizeof b);
        b.h = w->h; b.pid = (u32)getpid(); b.tid = w->q->tid; b.owner = w->owner ? w->owner->h : 0; b.style = w->style; b.ex = w->ex; b.key = w->key; b.alpha = w->alpha; b.wr = w->wr; b.cr = w->cr;
        b.flags = (shown(w) ? BAN_SHOWN : 0) | (w->keyed ? BAN_KEYED : 0) | (w->per_pixel ? BAN_PIXEL : 0) | (w->shaped ? BAN_SHAPED : 0) | (w->uni ? BAN_UNI : 0) | (w->ex & EX_TOPMOST ? BAN_TOP : 0) | (w->msgonly ? BAN_MSG : 0);
        if (w->shaped) { if (w->shape.n <= BAN_SHAPE) memcpy(b.shape, w->shape.r, (size_t)(b.shape_n = w->shape.n) * sizeof(Rect)); else b.shape_n = 1, b.shape[0] = rgn_box(&w->shape); }
        text_give(w->title, (u64)b.title, 256, true); if (w->cls) text_give(w->cls->name, (u64)b.cls, 128, true);
        if (w->parent) {
            Pt origin = client_org(w->parent);
            b.wr = screen_rect(w);
            b.cr = rect_move(w->cr, origin.x, origin.y);
            b.owner = w->parent->h;
            if (w->pub && !memcmp(w->pub, &b, sizeof b)) continue;
            if (!w->pub && !(w->pub = calloc(1, sizeof b))) continue;
            if (ban_child_put(&b)) { *w->pub = b; any = true; }
            continue;
        }
        if (n < BAN_WINS) mine[n++] = w->h;
        if (w->pub && !memcmp(w->pub, &b, sizeof b)) continue;
        if (!w->pub && !(w->pub = malloc(sizeof b))) continue;
        *w->pub = b; ban_put(&b); any = true;
    }
    if (ban_lift || n != last_n || memcmp(last, mine, (size_t)n * 4)) { memcpy(last, mine, (size_t)n * 4); last_n = n; ban_order(mine, n, ban_lift); ban_lift = 0; } else if (any) ban_changed();
}
static bool far_win(u64 h, BanWin *b) { return ban_foreign(h) && ban_get((u32)h, b); }

static bool has_surf(Win *w) { // chỉ cho cửa sổ gốc
    int W = width(w->wr), H = height(w->wr);
    if (W <= 0 || H <= 0) return false;
    if (w->surf && w->surf->w == W && w->surf->h == H) return true;
    Surf *s = surf_new(W, H);
    if (!s) return false;
    for (int y = 0; w->surf && y < MIN(H, w->surf->h); y++)
        memcpy(s->top + (ptrdiff_t)y * s->pitch, w->surf->top + (ptrdiff_t)y * w->surf->pitch, (size_t)MIN(W, w->surf->w) * 4);
    surf_unref(w->surf);
    w->surf = s; w->fresh = true;
    return true;
}

static void compose_desk(void);
Pt win_dc_screen(u32 h, bool whole); // nt_gdi.c: gốc của DC cửa sổ trên màn hình, giữ khoá
Pt win_dc_screen(u32 h, bool whole) { const Win *w = win_get(h); if (!w || h == DESKTOP) return (Pt){ 0, 0 }; if (!whole) return client_org(w); const Rect r = screen_rect(w); return (Pt){ r.l, r.t }; }
bool win_target(u32 h, bool whole, Surf **s, Pt *org, Pt *size, Rgn *vis) {
    if (!h || h == DESKTOP) {
        if (!desk || desk_stale || (ban_on && ban_seen != ban_count())) compose_desk();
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
// Con nháy nhập liệu được vẽ đè lúc ghép, không vào mặt ảnh của cửa sổ, nên chương trình vẽ lại dưới nó không để vết.
static struct { u32 h; Rect r; int hidden; double since; Surf *shape; } caret;
u32 gui_blink_ms(void);                             // nt_gui.c
static bool caret_phase(void) { return ((i64)((screen_ms() - caret.since) / gui_blink_ms()) & 1) == 0; }
static bool caret_live(void) { const Win *w = caret.h ? win_get(caret.h) : NULL; return w && caret.hidden <= 0 && shown(w) && focus == w; }
static bool caret_drawn;
static void compose_caret(void) {
    caret_drawn = caret_live() && caret_phase();
    if (!caret_drawn) return;
    Surf *t = NULL; Pt o, size; Rgn vis = { 0 }; Win *top = root_of(win_get(caret.h));
    if (win_target(caret.h, false, &t, &o, &size, &vis)) {
        rgn_and_rect(&vis, rect_move(caret.r, o.x, o.y));
        rgn_offset(&vis, top->wr.l, top->wr.t);
        for (Win *w = tops; w && w != top; w = w->next) if (shown(w)) rgn_sub_rect(&vis, w->wr);
        rgn_and_rect(&vis, (Rect){ 0, 0, desk->w, desk->h });
        for (int i = 0; i < vis.n; i++) for (int y = vis.r[i].t; y < vis.r[i].b; y++) for (int x = vis.r[i].l; x < vis.r[i].r; x++) ((u32 *)(void *)(desk->top + (ptrdiff_t)y * desk->pitch))[x] ^= 0xffffff;
    }
    rgn_free(&vis);
}
static void ban_pictures(void) { // giữ khoá: chép ảnh các cửa sổ vừa vẽ lên mặt bàn chung
    static u32 blink; Win *top = caret_live() && caret_phase() ? root_of(win_get(caret.h)) : NULL, *old = blink ? win_get(blink) : NULL;
    ban_sync();
    if (top != old) { if (top) top->fresh = true; if (old) old->fresh = true; }
    caret_drawn = top != NULL; blink = top ? top->h : 0;
    for (Win *w = tops; w; w = w->next) {
        if (!w->fresh || !shown(w) || !has_surf(w)) continue;
        Rect c = { 0 };
        if (w == top) { Surf *t; Pt o, size; Rgn vis = { 0 }; if (win_target(caret.h, false, &t, &o, &size, &vis)) c = rect_and(rect_move(caret.r, o.x, o.y), rgn_box(&vis)); rgn_free(&vis); }
        ban_picture(w->h, (const u32 *)(const void *)w->surf->top, w->surf->w, w->surf->h, w->surf->pitch, w == top && !rect_empty(c) ? &c : NULL);
        w->fresh = false;
    }
}
static void compose_desk(void) {
    if (!desk || desk->w != screen_w || desk->h != screen_h) { surf_unref(desk); desk = surf_new(screen_w, screen_h); }
    if (!desk) return;
    if (ban_on) { ban_pictures(); ban_seen = ban_count(); ban_compose((u32 *)(void *)desk->top, desk->w, desk->h); desk_stale = false; return; }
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
    compose_caret();
    desk_stale = false;
}
static void draw_cursor(void) { // con trỏ chuột vẽ mềm, bật bằng VIGIL_CURSOR=1
    Pt hot = { 0, 0 }; const Surf *s = gui_cursor_pic(cursor_now, &hot);
    if (!s) return;
    const Rect to = { cursor.x - hot.x, cursor.y - hot.y, cursor.x - hot.x + s->w, cursor.y - hot.y + s->h }, r = rect_and(to, (Rect){ 0, 0, desk->w, desk->h });
    for (int y = r.t; y < r.b; y++) for (int x = r.l; x < r.r; x++) {
        const u32 v = ((const u32 *)(const void *)(s->top + (ptrdiff_t)(y - to.t) * s->pitch))[x - to.l], k = 255 - (v >> 24); u32 *d = (u32 *)(void *)(desk->top + (ptrdiff_t)y * desk->pitch) + x; u32 o = 0;
        for (int q = 0; q < 24; q += 8) o |= MIN((v >> q & 255) + (*d >> q & 255) * k / 255, 255u) << q;
        *d = o;
    }
}
static void present(void) {
    static int soft_cursor = -1;
    if (soft_cursor < 0) { const char *e = getenv("VIGIL_CURSOR"); soft_cursor = e && *e == '1'; }
    gui_lock();
    if (!pend.dirty) { gui_unlock(); return; }
    pend.dirty = pend.big = pend.blit = pend.hard = false;
    pend.since = 0;
    present_no++;
    if (ban_on) {
        static const u32 none; const int w = screen_w, h = screen_h;
        ban_pictures(); desk_stale = true;
        gui_unlock();
        screen_show(&none, w, h, 0); // chủ mặt bàn ghép; ở đây chỉ giữ nhịp và sổ khung
        last_show = screen_ms();
        return;
    }
    Surf *s = NULL;
    const u32 *px = NULL;
    for (Win *w = soft_cursor || caret_live() ? NULL : tops; w; w = w->next) { // cửa sổ trên cùng phủ kín thì đưa thẳng mặt ảnh của nó, khỏi chép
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
        if (soft_cursor && desk && cursor_show >= 0 && cursor_now) draw_cursor(), desk_stale = true;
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
// Cửa sổ vừa hiện mà chương trình chưa vẽ gì thì chưa phải một khung: chờ nét vẽ đầu tiên, nhưng không quá FIRST_WAIT mili giây.
enum { FIRST_WAIT = 150 };
static double first_wait(void) { // còn phải chờ bao lâu, 0: trình được
    double left = 0;
    gui_lock();
    const double now = screen_ms();
    for (Win *w = tops; w; w = w->next) if (w->first_draw && shown(w)) { const double d = w->first_draw + FIRST_WAIT - now; if (d <= 0) w->first_draw = 0; else left = MAX(left, d); }
    gui_unlock();
    return left;
}
void win_flush(bool all) { if (pend.dirty && (all || pend.big) && (pend.big || first_wait() <= 0)) present(); }

static i64 root_area(u32 h) { Win *w = win_get(h); if (w) w = root_of(w); return w ? (i64)width(w->cr) * height(w->cr) : (i64)screen_w * screen_h; }
void win_blit_begin(u32 h, u64 dc, i64 area) {
    gui_lock();
    bool again = pend.blit && pend.dc == dc && area * 2 >= root_area(h);
    gui_unlock();
    if (again) present(); // chương trình giữ DC mãi và chép khung mới đè khung cũ
}
static __thread int own_paint;                      // engine đang tự vẽ khung hay nền: chưa tính là chương trình đã vẽ
void win_drawn(u32 h, u64 dc, i64 area, bool blit) {
    if (ban_on) { Win *w = win_get(h); if (w) root_of(w)->fresh = true; }
    if (!own_paint) { screen_touch(); Win *w = win_get(h); if (w && (w = root_of(w))->first_draw) w->first_draw = 0; }
    pend.dirty = true;
    if (!pend.since) pend.since = screen_ms();
    if (h) desk_stale = true;
    if (!own_paint && !gdi_dc_painting(dc)) pend.hard = true;
    if (area * 2 < root_area(h) || own_paint) return;
    pend.big = true;
    if (blit) pend.blit = true, pend.dc = dc;
}
// Nét vẽ nhỏ được gom tới lúc rảnh hoặc 16 ms, để một loạt nút bấm vẽ lại không thành một loạt khung.
// Hộp thoại nhiều điều khiển vẽ mỗi cửa sổ một lượt: chờ mọi cửa sổ còn nợ WM_PAINT vẽ xong rồi mới trình, để không lộ khung dở dang.
// Cửa sổ đã vẽ từ lần trình trước thì không chờ nữa, nên game tự làm bẩn cửa sổ liên tục vẫn trình từng khung.
static bool owes(const Win *w, const Queue *q) { for (; w; w = w->next) if (w->style & WS_VISIBLE && !(w->style & WS_MINIMIZE) && !w->msgonly && !w->dying && !w->frozen && ((w->q == q && pending(w) && w->painted != present_no) || owes(w->child, q))) return true; return false; }
static bool unfinished(void) {
    if (pend.hard || !pend.since || screen_ms() - pend.since > 250) return false;
    gui_lock(); const bool r = owes(tops, self->gui); gui_unlock();
    return r;
}
static void released(void) { if (pend.dirty && !unfinished() && (pend.big || (screen_ms() - last_show > 16 && first_wait() <= 0))) present(); }

#include "frame_probe.h"
void gui_composition_window(u64 hwnd) {
    gui_lock();
    Win *v = win_get(hwnd);
    if (v) v->composition = true;
    gui_unlock();
}

// The presenter can finish before the first visual commit. Hand off the
// newest image under the GUI lock, without another GPU submission.
static bool composition_blit(Win *v, Surf *src) {
    Win *top = root_of(v);
    if (ban_on && v->parent && !shown(top)) {
        ban_sync();
        if (ban_publish_visual(v->parent->h,top->h,(const u32 *)src->top,src->w,src->h,src->pitch)) {
            FRAME_PROBE("remote",top->h,src->top,src->w,src->h,src->pitch);
            return true;
        }
    }
    if (!v->parent || !has_surf(top)) return false;
    Pt org = client_org(v);
    int x = org.x - top->wr.l, y = org.y - top->wr.t;
    int w = width(v->cr), h = height(v->cr);
    if (w <= 0 || h <= 0) return false;
    surf_stretch(top->surf, (Rect){x,y,x+w,y+h}, src, w!=src->w || h!=src->h);
    FRAME_PROBE("commit",top->h,top->surf->top,top->surf->w,top->surf->h,top->surf->pitch);
    win_drawn(v->h,0,(i64)w*h,false);
    return true;
}
void gui_composition_commit(u64 hwnd) {
    gui_lock();
    Win *v = win_get(hwnd);
    bool dirty = false;
    if (v && v->composition && v->parent) {
        v->attached = true;
        Surf *src = v->early_frame;
        if (src) {
            dirty = composition_blit(v,src);
            surf_unref(src);
            v->early_frame = NULL;
        }
        history_graphics("dcomp_commit",dirty ? 1 : 0);
    }
    gui_unlock();
    if (dirty) present();
}

bool gui_present_image(u64 hwnd, const u32 *px, int w, int h, int pitch) {
    FRAME_PROBE("source",(u32)hwnd,px,w,h,pitch);
    gui_lock();
    Win *v = win_get(hwnd);
    if (v && v->composition && !v->attached && w > 0 && h > 0) {
        Surf *dst = v->early_frame;
        if (!dst || dst->w != w || dst->h != h) {
            surf_unref(dst);
            v->early_frame = dst = surf_new(w,h);
        }
        if (dst) for (int y=0;y<h;y++)
            memcpy(dst->top+(ptrdiff_t)y*dst->pitch,(const u8 *)px+(ptrdiff_t)y*pitch,(size_t)w*4);
        gui_unlock();
        return dst != NULL;
    }
    Surf *t = NULL; Pt org, size; Rgn vis = { 0 };
    bool ok = win_target((u32)hwnd, false, &t, &org, &size, &vis) && w > 0 && h > 0;
    if (!ok && v && v->composition && v->attached && w>0 && h>0) {
        Surf in = { .ref=1, .w=w, .h=h, .pitch=pitch, .top=(u8 *)(uintptr_t)px, .fmt=F32, .bpp=32 };
        ok = composition_blit(v,&in);
        rgn_free(&vis);
        gui_unlock();
        if (ok) present();
        return ok;
    }
    if (ok) {
        Surf in = { .ref = 1, .w = w, .h = h, .pitch = pitch, .top = (u8 *)(uintptr_t)px, .fmt = F32, .bpp = 32 };
        surf_stretch(t, (Rect){ org.x, org.y, org.x + size.x, org.y + size.y }, &in, w != size.x || h != size.y);
        win_drawn((u32)hwnd, 0, (i64)size.x * size.y, false);
        pend.dirty = pend.big = true;
    }
    rgn_free(&vis);
    gui_unlock();
    if (ok) present();
    return ok;
}

bool gui_client_size(u64 hwnd, int *w, int *h) {
    gui_lock();
    Win *v = win_get(hwnd);
    if (v && v->composition) {
        *w = width(v->cr); *h = height(v->cr);
        gui_unlock();
        return true;
    }
    if (v) { Pt o, s; Surf *t = NULL; Rgn vis = { 0 }; if (win_target((u32)hwnd, false, &t, &o, &s, &vis)) { *w = s.x; *h = s.y; } else *w = *h = 0; rgn_free(&vis); }
    gui_unlock();
    return v != NULL;
}

// ==== hàng đợi ====
static Queue *queue(void) {
    if (self->gui) return self->gui;
    ban_init();
    Queue *q = calloc(1, sizeof(*q));
    if (!q) die("hết bộ nhớ");
    pthread_condattr_t a;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(&q->cv, &a);
    q->t = self; q->tid = self->id; q->posted.fresh = q->input.fresh = &q->fresh; q->input.hw = true;
    gui_lock();
    if (!queues) cursor = ban_on ? ban_cursor() : (Pt){ screen_w / 2, screen_h / 2 };
    q->next = queues; queues = q;
    self->gui = q;
    gui_unlock();
    return q;
}
const u8 *gui_keys(void) { return queue()->keys; }
static void wake(Queue *q) { q->woken = true; pthread_cond_signal(&q->cv); if (q->event) signal_handle(q->event); }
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
enum { QS_KEY_ = 1, QS_MOVE_ = 2, QS_BUTTON_ = 4, QS_POST_ = 0x108, QS_TIMER_ = 0x10, QS_PAINT_ = 0x20, QS_SEND_ = 0x40, QS_HOTKEY_ = 0x80, QS_RAW_ = 0x400, QS_EVERY = 0x5ff };
static u32 msg_bit(const Msg *m, bool hw) {
    const u32 k = m->message;
    if (k == 0x312) return QS_HOTKEY_;
    if (!hw) return QS_POST_;
    return k == WM_INPUT ? QS_RAW_ : k == WM_MOUSEMOVE || k == WM_NCMOUSEMOVE ? QS_MOVE_ : (k > WM_MOUSEMOVE && k <= WM_MOUSEHWHEEL) || (k > WM_NCMOUSEMOVE && k <= 0xad) ? QS_BUTTON_ : QS_KEY_;
}
static u64 extra_ring[256]; static u32 extra_at; static u64 inject_extra; static bool injected; // GetMessageExtraInfo của sự kiện bơm vào; Msg.priv giữ số ô, cộng 1
static bool push(List *l, Msg m) {
    if (l->n >= 10000) return false;
    if (l->hw && inject_extra && !m.priv) { extra_ring[extra_at++ & 255] = inject_extra; m.priv = ((extra_at - 1) & 255) + 1; }
    if (l->fresh) *l->fresh |= msg_bit(&m, l->hw);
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
bool gui_post(u64 h, u32 msg, u64 wp, u64 lp) { gui_lock(); Win *w = win_get(h); bool ok = w ? post(w->q, h, msg, wp, lp) : ban_foreign(h) && ban_post(&(BanPost){ (u32)h, 0, msg, wp, lp }); gui_unlock(); return ok; }
bool gui_post_thread(u32 tid, u32 msg, u64 wp, u64 lp) {
    gui_lock();
    bool ok = false;
    for (Queue *q = queues; q && !ok; q = q->next) if (q->tid == tid) ok = post(q, 0, msg, wp, lp);
    gui_unlock();
    return ok || (ban_on && ban_post(&(BanPost){ 0, tid, msg, wp, lp }));
}

// ==== móc (SetWindowsHookEx), trong phạm vi tiến trình ====
enum { H_MSGFILTER = -1, H_KEYBOARD = 2, H_GETMESSAGE, H_CALLWNDPROC, H_CBT, H_SYSMSGFILTER, H_MOUSE, H_SHELL = 10, H_CALLWNDPROCRET = 12, H_KEYBOARD_LL, H_MOUSE_LL, H_KINDS = 16 };
enum { CBT_MOVESIZE, CBT_MINMAX, CBT_CREATEWND = 3, CBT_DESTROYWND, CBT_ACTIVATE, CBT_SYSCOMMAND = 8, CBT_SETFOCUS };
typedef struct Hook { struct Hook *next; u32 h, tid; int kind; u64 proc; Queue *q; bool dead; } Hook; // tid 0: mọi luồng
static Hook *hooks[H_KINDS]; static u32 hook_ids = 0x90001;
static Hook *hook_from(int kind, u32 after, u32 tid) { // móc kế tiếp sau `after` (0: từ đầu). Giữ khoá
    Hook *k = hooks[kind + 1];
    if (after) { while (k && k->h != after) k = k->next; if (k) k = k->next; }
    while (k && (k->dead || (k->tid && k->tid != tid))) k = k->next;
    return k;
}
static bool hooked(int kind) { return hooks[kind + 1] != NULL; }
static u64 hook_run(Hook *k, int code, u64 wp, u64 lp) { // vào khi giữ khoá, ra thì đã nhả
    Queue *q = queue(); const u32 keep = q->hook_at; const u64 proc = k->proc;
    q->hook_at = k->h;
    gui_unlock();
    const u64 r = gcall(proc, 3, (u64)(i64)code, wp, lp);
    q->hook_at = keep;
    return r;
}
static u64 hook_call(int kind, int code, u64 wp, u64 lp) {
    if (!hooked(kind)) return 0;
    gui_lock();
    Hook *k = hook_from(kind, 0, self->id);
    if (k) return hook_run(k, code, wp, lp);
    gui_unlock();
    return 0;
}

// ==== gọi WndProc ====
static u64 def_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni);
static const Class *native_class(u64 proc) { for (int i = 0; i < class_n && classes[i] && classes[i]->system; i++) if (classes[i]->proc == proc) return classes[i]; return NULL; }
static int text_kind(u32 h, u32 msg) { // 1: lp là chuỗi vào, 2: lp là bộ đệm ra cỡ wp, 3: bộ đệm ra không rõ cỡ
    if (msg == WM_SETTEXT || msg == 0xc2) return 1; // EM_REPLACESEL
    if (msg == WM_GETTEXT) return 2;
    const bool list = msg == 0x180 || msg == 0x181 || msg == 0x18c || msg == 0x18f || msg == 0x1a2, combo = msg == 0x143 || msg == 0x14a || msg == 0x14c || msg == 0x14d || msg == 0x158;
    if (!list && !combo && msg != 0x189 && msg != 0x148) return 0;
    const Win *w = win_get(h); const u32 st = w ? w->style : 0;
    if (st & 0x30 && !(st & (msg >= 0x180 ? 0x40u : 0x200u))) return 0; // tự vẽ và không giữ chuỗi: lp là dữ liệu riêng
    return list || combo ? 1 : 3;
}
// WM_PAINT kèm một DC, và WM_PRINTCLIENT: điều khiển vẽ vào DC đó chứ không vẽ lên cửa sổ (chương trình tự làm bộ đệm đôi)
static _Thread_local struct { u32 h; u64 dc, used; } lent;
static u64 native_call(Native fn, u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    if (!wp || (msg != WM_PAINT && msg != 0x318)) return fn(h, msg, wp, lp, uni);
    const typeof(lent) old = lent; lent.h = h; lent.dc = wp; lent.used = 0;
    const u64 level = gcall(api_address("gdi32", "SaveDC"), 1, wp);
    fn(h, WM_PAINT, wp, lp, uni);
    if (level) gcall(api_address("gdi32", "RestoreDC"), 2, wp, (u64)-1);
    lent = old; return 0;
}
static u64 call_raw(u64 proc, u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    static u64 da, dw;
    if (!dw) da = api_address("user32", "DefWindowProcA"), dw = api_address("user32", "DefWindowProcW");
    if (proc && (proc == dw || proc == da)) return def_proc(h, msg, wp, lp, proc == dw);
    const Class *nat = native_class(proc);
    if (nat) return native_call(nat->native, h, msg, wp, lp, uni);
    return gcall(proc, 4, (u64)h, (u64)msg, wp, lp);
}
// uni: chuỗi trong lp đang là UTF-16. proc_uni: WndProc muốn UTF-16.
static u64 call_proc(u64 proc, bool proc_uni, u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    if (!proc) return 0;
    const Class *nat = native_class(proc);
    if (nat) return native_call(nat->native, h, msg, wp, lp, uni); // điều khiển dựng sẵn tự hiểu cả hai bộ mã
    const int kind = proc_uni == uni ? 0 : text_kind(h, msg);
    if (!kind) return call_raw(proc, h, msg, wp, lp, proc_uni);
    if (kind == 1) {
        void *t = !lp ? NULL : uni ? (void *)w2adup((const u16 *)lp) : (void *)a2wdup((const char *)lp);
        u64 r = call_raw(proc, h, msg, wp, (u64)t, proc_uni);
        free(t);
        return r;
    }
    const u64 cap = kind == 2 ? MIN(wp, 0x1000000u) : MIN(call_raw(proc, h, msg == 0x189 ? 0x18a : 0x149, wp, 0, proc_uni), 0xffffffu) + 1; // LB_GETTEXT, CB_GETLBTEXT không cho biết cỡ bộ đệm
    u8 *t = calloc(1, (size_t)cap * 4 + 4);
    if (!t) return 0;
    if (kind == 2) call_raw(proc, h, msg, proc_uni ? wp : wp * 3, (u64)t, proc_uni); else call_raw(proc, h, msg, wp, (u64)t, proc_uni);
    u16 *w = proc_uni ? wdup((u16 *)(void *)t) : a2wdup((char *)t);
    u64 r = text_give(w, lp, kind == 2 ? (int)wp : (int)cap * 4, uni);
    free(w); free(t);
    return r;
}

static void enqueue_sent(Queue *to, Sent *s);
static u64 ban_run(Sent *s, Win *w);
static void ban_answer(Sent *s, u64 r) { if (s->ban) ban_reply(s->ban - 1, r), s->ban = 0; }
static void sent_free(Sent *s) { if (s->h == ~0u) free((void *)s->lp); free(s); }
static void run_sent(Queue *q) { // không giữ khoá
    for (;;) {
        gui_lock();
        Sent *s = q->sent;
        if (!s) { gui_unlock(); return; }
        q->sent = s->next;
        Win *w = win_get(s->h);
        s->up = q->cur;
        q->cur = s;
        gui_unlock();
        u64 r;
        if (s->h == ~0u) { // chạy hộ một móc mức thấp
            const struct { u64 wp, lp; u32 hook; } *box = (const void *)s->lp;
            gui_lock();
            Hook *k = hooks[H_KEYBOARD_LL + 1]; while (k && k->h != box->hook) k = k->next;
            if (!k) for (k = hooks[H_MOUSE_LL + 1]; k && k->h != box->hook;) k = k->next;
            if (k && !k->dead) r = hook_run(k, 0, box->wp, box->lp); else { gui_unlock(); r = 0; }
        } else if (s->ban) { r = ban_run(s, w); ban_answer(s, r); }
        else r = w ? gui_send(s->h, s->msg, s->wp, s->lp, s->uni) : 0;
        gui_lock();
        q->cur = s->up;
        if (!s->done) s->result = r;
        s->done = true; s->busy = false;
        bool mine = s->nowait || s->lost;
        if (s->callback && s->from) { // SendMessageCallback: gọi về trên luồng gửi, qua một thông điệp nội bộ
            push(&s->from->posted, (Msg){ .raw = RAW_CALLBACK, .wp = (u64)s });
            mine = false;
        }
        if (s->from && !s->lost) wake(s->from);
        gui_unlock();
        if (mine) sent_free(s);
    }
}
static void enqueue_sent(Queue *to, Sent *s) { to->fresh |= QS_SEND_; Sent **p = &to->sent; while (*p) p = &(*p)->next; *p = s; wake(to); }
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
    const bool done = s->done, mine = done && !s->busy;
    if (!mine) s->lost = true;
    me->woken = true; // có thể đã nuốt mất tín hiệu của thông điệp khác
    gui_unlock();
    if (mine) free(s);
    if (ok) *ok = done;
    return r;
}
// SendMessage sang tiến trình khác. Chuỗi và WM_COPYDATA được chép qua vùng chung; thông điệp khác đi nguyên số như Windows.
static u64 ban_send(u64 h, u32 msg, u64 wp, u64 lp, bool uni, double limit, bool wait, bool *ok) {
    Queue *me = queue(); const void *data = NULL; u8 *box = NULL; int len = 0; u64 r = 0;
    if (ok) *ok = false;
    if (msg == WM_SETTEXT && lp) { data = (const void *)lp; len = uni ? (int)(wlen((const u16 *)lp) + 1) * 2 : (int)strlen((const char *)lp) + 1; }
    else if (msg == WM_COPYDATA && lp) {
        const struct { u64 tag; u32 n, pad; u64 p; } *d = (const void *)lp; const u32 n = d->p ? d->n : 0;
        if (n > BAN_DATA - 16u || !(box = malloc(n + 16u))) return 0;
        memcpy(box, &d->tag, 8); memcpy(box + 8, &(u64){ n }, 8); if (n) memcpy(box + 16, (const void *)d->p, n);
        data = box; len = (int)n + 16;
    }
    if (len > BAN_DATA) { free(box); return 0; }
    const int k = ban_call((u32)h, msg, msg == WM_GETTEXT ? MIN(wp, (u64)BAN_DATA / 4) : wp, lp, uni, wait, data, len);
    free(box);
    if (k < 0) return 0;
    if (!wait) { if (ok) *ok = true; return 0; }
    const double end = screen_ms() + limit; int done;
    gui_lock();
    while (!(done = ban_poll(k, &r))) {
        if (me->sent) { gui_unlock(); run_sent(me); gui_lock(); continue; } // hai bên gửi cho nhau cùng lúc
        const double left = end - screen_ms();
        if (left <= 0) break;
        wait_q(me, MIN(left, 500)); // 500 ms: ngó lại xem bên kia còn sống không
    }
    me->woken = true;
    gui_unlock();
    if (done > 0 && msg == WM_GETTEXT && lp && wp) { const u64 n = MIN(r, wp - 1); memcpy((void *)lp, ban_data(k), (size_t)n * (uni ? 2 : 1)); if (uni) ((u16 *)lp)[n] = 0; else ((char *)lp)[n] = 0; r = n; }
    if (done <= 0) r = 0;
    ban_free(k);
    if (ok) *ok = done > 0;
    return r;
}
static u64 send_impl(u64 h, u32 msg, u64 wp, u64 lp, bool uni, Cpu *caller) {
    Queue *me = queue();
    gui_lock();
    Win *w = win_get(h);
    if (!w) {
        gui_unlock();
        if (ban_foreign(h)) return ban_send(h, msg, wp, lp, uni, 1e15, true, NULL);
        if (caller) set_err(caller, 1400);
        return 0;
    }
    if (w->q != me) return send_cross(w->q, (u32)h, msg, wp, lp, uni, 1e15, NULL);
    u64 proc = w->proc; bool pu = w->uni;
    gui_unlock();
    if (hooked(H_CALLWNDPROC)) { struct { u64 lp, wp; u32 msg, pad; u64 h; } k = { lp, wp, msg, 0, h }; hook_call(H_CALLWNDPROC, 0, 0, (u64)&k); }
    const u64 r = call_proc(proc, pu, (u32)h, msg, wp, lp, uni);
    if (hooked(H_CALLWNDPROCRET)) { struct { u64 r, lp, wp; u32 msg, pad; u64 h; } k = { r, lp, wp, msg, 0, h }; hook_call(H_CALLWNDPROCRET, 0, 0, (u64)&k); }
    return r;
}
u64 gui_send(u64 h, u32 msg, u64 wp, u64 lp, bool uni) { return send_impl(h, msg, wp, lp, uni, NULL); }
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
static u64 scrollbar_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni);
static bool holds_focus(const Win *w);
static u64 pack(int x, int y) { return ((u32)x & 0xffff) | (u64)((u32)y & 0xffff) << 16; }

// ==== khung viền ====
// EXE ghi phiên bản hệ con từ 6.0 (mọi bộ dịch từ VS2012) thì Windows cho khung có đệm: viền cố định của cửa sổ có tiêu đề cũng dày 8. EXE cũ hơn thấy số cũ.
bool gui_new_frames(void);
bool gui_new_frames(void) {
    static int known = -1;
    if (known < 0) { const u8 *b = main_module ? (const u8 *)main_module->base : NULL; u16 v = 6; u32 at; if (b && b[0] == 'M' && b[1] == 'Z') memcpy(&at, b + 0x3c, 4), memcpy(&v, b + at + 72, 2); known = v >= 6; }
    return known;
}
int gui_scaled(int v, int dpi);
int gui_scaled(int v, int dpi) { return (v * dpi + 48) / 96; }
static Rect frame_dpi(u32 style, u32 ex, bool menu, int dpi) { // độ nở ra mỗi phía
    const bool cap = (style & WS_CAPTION) == WS_CAPTION; int b;
    if (gui_new_frames()) { const int pad = gui_scaled(4, dpi), size = gui_scaled(1, dpi) + 2; b = style & WS_THICKFRAME ? size + pad + ((style & WS_BORDER) != 0) : cap ? size + pad + 1 : style & WS_DLGFRAME ? 3 : (style & WS_BORDER) != 0; }
    else b = style & WS_THICKFRAME ? 8 : style & WS_DLGFRAME ? 3 : (style & WS_BORDER) != 0;
    if (ex & EX_DLGFRAME && b < 3) b = 3;
    if (ex & EX_CLIENTEDGE) b += 2;
    if (ex & EX_STATICEDGE) b += 1;
    return (Rect){ b, b + (cap ? gui_scaled(CAPTION_H - 1, dpi) + 1 : 0) + (menu && !(style & WS_CHILD) ? gui_scaled(MENU_H - 1, dpi) + 1 : 0), b, b };
}
static Rect frame_of(u32 style, u32 ex, bool menu) { return frame_dpi(style, ex, menu, 96); }
static u32 edge_ex(u32 style, u32 ex) { return ex & EX_DLGFRAME || (!(ex & EX_STATICEDGE) && style & (WS_DLGFRAME | WS_THICKFRAME)) ? ex | 0x100 : ex & ~0x100u; } // WS_EX_WINDOWEDGE do Windows tự tính
static bool sizes_asked(u32 style) { return style & WS_THICKFRAME || !(style & (WS_POPUP | WS_CHILD)); } // cửa sổ được hỏi WM_GETMINMAXINFO
static bool menu_bar(u64 menu);                      // nt_menu.c: menu có thật và có mục
static void menu_bar_paint(u32 h, u64 dc, Rect r);
static Rect win_border(const Win *w) { return frame_of(w->style, w->ex, w->menu && !(w->style & WS_CHILD) && menu_bar(w->menu)); }
static bool nc_bars(const Win *w) { return !(w->cls && w->cls->system && w->cls->native == scrollbar_proc); } // lớp ScrollBar dùng cùng bit cho việc khác
static Rect win_frame(const Win *w) { // kể cả thanh cuộn
    Rect f = win_border(w);
    const int W = width(w->wr) - f.l - f.r, H = height(w->wr) - f.t - f.b;
    if (nc_bars(w) && w->style & WS_VSCROLL && W >= BAR_W) { if (w->ex & EX_LEFTSCROLL) f.l += BAR_W; else f.r += BAR_W; }
    if (nc_bars(w) && w->style & WS_HSCROLL && H >= BAR_W) f.b += BAR_W;
    return f;
}
static Rect bar_box(const Win *w, bool vert) { // khung của một thanh cuộn, toạ độ cửa sổ
    Win v = *w; v.style = (w->style & ~(u32)(WS_VSCROLL | WS_HSCROLL)) | w->bars; w = &v; // thanh có từ lần tính khung gần nhất: đổi bit kiểu mà chưa tính lại khung thì thanh vẫn còn đó
    const Rect b = win_border(w), f = win_frame(w); const int W = width(w->wr), H = height(w->wr);
    if (vert) return !(w->style & WS_VSCROLL) || f.l + f.r == b.l + b.r ? (Rect){ 0 } : w->ex & EX_LEFTSCROLL ? (Rect){ b.l, f.t, f.l, H - f.b } : (Rect){ W - f.r, f.t, W - b.r, H - f.b };
    return !(w->style & WS_HSCROLL) || f.b == b.b ? (Rect){ 0 } : (Rect){ f.l, H - f.b, W - f.r, H - b.b };
}
static Rect menu_box(const Win *w) { const Rect b = win_border(w); return b.t < MENU_H || !w->menu || w->style & WS_CHILD || !menu_bar(w->menu) ? (Rect){ 0 } : (Rect){ b.l, b.t - MENU_H, width(w->wr) - b.r, b.t }; }
static bool tool_window(const Win *w) { return w->ex & EX_TOOL; }
static Rect button_box(const Win *w, int i) { // 0 đóng, 1 phóng, 2 thu; theo toạ độ cửa sổ
    if (screen_top) { const int f = frame_of(w->style, w->ex, false).l, l = MAX(f - 1, 0) + 5 + (i == 0 ? 0 : i == 2 ? 30 : 60); return (Rect){ l, 0, l + 30, f + CAPTION_H }; } // đèn bên trái: đóng, thu, phóng
    int b = frame_of(w->style, w->ex, false).l, right = width(w->wr) - b - i * 34;
    return (Rect){ right - 34, w->style & WS_THICKFRAME || b >= 8 ? 4 : b, right, b + CAPTION_H - 1 };
}
static int button_count(const Win *w) { return !(w->style & WS_SYSMENU) ? 0 : w->style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX) && !tool_window(w) ? 3 : 1; }
static u64 nc_icon(const Win *w) { u64 k = w->small ? w->small : w->icon; return screen_top || tool_window(w) || w->ex & EX_DLGFRAME || !(w->style & WS_SYSMENU) || (k >= STD_ICON && k < STD_ICON + 0x10000) ? 0 : k; }
static void outline(u64 dc, Rect r, u32 color) {
    gdi_fill_color(dc, (Rect){ r.l, r.t, r.r, r.t + 1 }, color); gdi_fill_color(dc, (Rect){ r.l, r.b - 1, r.r, r.b }, color);
    gdi_fill_color(dc, (Rect){ r.l, r.t, r.l + 1, r.b }, color); gdi_fill_color(dc, (Rect){ r.r - 1, r.t, r.r, r.b }, color);
}

// ---- hình của thanh cuộn, dùng chung cho thanh của cửa sổ và lớp ScrollBar ----
typedef struct { Rect box; bool vert, on; int arrow, thumb, at; } BarGeo; // at: chỗ đầu con trượt, thumb: chiều dài, tính từ đầu thanh
static int bar_top(const Bar *b) { return b->max - MAX(b->page - 1, 0); } // vị trí lớn nhất
static BarGeo bar_geo(const Bar *b, Rect box, bool vert) {
    BarGeo g = { .box = box, .vert = vert }; const int len = vert ? height(box) : width(box), side = vert ? width(box) : height(box), span = bar_top(b) - b->min;
    g.arrow = MIN(MIN(side, BAR_W + 8), len / 2);
    const int track = len - g.arrow * 2; const i64 all = (i64)b->max - b->min + 1;
    g.on = span > 0 && !(b->dim[0] && b->dim[1]);
    g.thumb = b->page > 0 && all > 0 ? MAX((int)((i64)track * b->page / all), 9) : MIN(side, track);
    if (track < g.thumb || !g.on) g.thumb = 0;
    g.at = g.arrow + (g.thumb && span > 0 ? (int)(((i64)(MIN(MAX(b->pos, b->min), bar_top(b)) - b->min) * (track - g.thumb) + span / 2) / span) : 0);
    return g;
}
static Rect bar_part(const BarGeo *g, int from, int to) { return g->vert ? (Rect){ g->box.l, g->box.t + from, g->box.r, g->box.t + to } : (Rect){ g->box.l + from, g->box.t, g->box.l + to, g->box.b }; }
static void arrow_draw(u64 dc, Rect r, int dir, u32 color) { // 0 lên, 1 xuống, 2 trái, 3 phải
    const int cx = (r.l + r.r) / 2, cy = (r.t + r.b) / 2;
    for (int i = 0; i < 4; i++) { // tam giác cao 4, đáy 7
        const int k = dir & 1 ? 3 - i : i, p = i - 2;
        if (dir < 2) gdi_fill_color(dc, (Rect){ cx - k, cy + p, cx + k + 1, cy + p + 1 }, color); else gdi_fill_color(dc, (Rect){ cx + p, cy - k, cx + p + 1, cy + k + 1 }, color);
    }
}
static void bar_paint(u64 dc, const Bar *b, Rect box, bool vert, int hot) { // hot: phần đang bấm (1 mũi tên đầu, 2 mũi tên cuối, 5 con trượt)
    if (rect_empty(box)) return;
    const BarGeo g = bar_geo(b, box, vert); const int len = vert ? height(box) : width(box);
    gdi_fill_color(dc, box, 0xf0f0f0);
    const Rect a = bar_part(&g, 0, g.arrow), z = bar_part(&g, len - g.arrow, len);
    if (hot == 1) gdi_fill_color(dc, a, 0x606060);
    if (hot == 2) gdi_fill_color(dc, z, 0x606060);
    arrow_draw(dc, a, vert ? 0 : 2, hot == 1 ? 0xffffff : g.on && !b->dim[0] ? 0x505050 : 0xbfbfbf); arrow_draw(dc, z, vert ? 1 : 3, hot == 2 ? 0xffffff : g.on && !b->dim[1] ? 0x505050 : 0xbfbfbf);
    if (g.thumb) { Rect t = bar_part(&g, g.at, g.at + g.thumb); if (vert) t.l++, t.r--; else t.t++, t.b--; gdi_fill_color(dc, t, hot == 5 ? 0x606060 : 0xcdcdcd); }
}
static int bar_hit(const Bar *b, Rect box, bool vert, int x, int y) { // 0 ngoài, 1 mũi tên đầu, 2 mũi tên cuối, 3 trang trước, 4 trang sau, 5 con trượt
    if (!rect_has(box, x, y)) return 0;
    const BarGeo g = bar_geo(b, box, vert); const int at = vert ? y - box.t : x - box.l, len = vert ? height(box) : width(box);
    return at < g.arrow ? 1 : at >= len - g.arrow ? 2 : !g.thumb ? 0 : at < g.at ? 3 : at < g.at + g.thumb ? 5 : 4;
}

static void lamp(u64 dc, int X, int Y, u32 c, u32 back, int kind) { // chấm tròn đường kính 15, mép mịn; kind: hình nhỏ bên trong, -1 là tắt
    for (int y = -8; y <= 8; y++) for (int x = -8, from = -8; x <= 9; x++) {
        const int d2 = x * x + y * y; const bool in = d2 <= 44 && x <= 8;
        if (!in && x > from) gdi_fill_color(dc, (Rect){ X + from, Y + y, X + x, Y + y + 1 }, c);
        if (!in) from = x + 1;
        if (!in && x <= 8 && d2 <= 72) { const int k = d2 <= 50 ? 170 : d2 <= 58 ? 105 : 40; u32 v = 0; for (int s = 16; s >= 0; s -= 8) v = v << 8 | (((c >> s & 255) * (u32)k + (back >> s & 255) * (u32)(255 - k)) / 255); gdi_fill_color(dc, (Rect){ X + x, Y + y, X + x + 1, Y + y + 1 }, v); }
    }
    if (kind < 0) return;
    u32 ink = 0; for (int s = 16; s >= 0; s -= 8) ink = ink << 8 | (c >> s & 255) * 2 / 5;
    for (int k = -3; k <= 3; k++) {
        if (kind == 0) gdi_fill_color(dc, (Rect){ X + k, Y + k, X + k + 1, Y + k + 1 }, ink), gdi_fill_color(dc, (Rect){ X + k, Y - k, X + k + 1, Y - k + 1 }, ink);
        else { gdi_fill_color(dc, (Rect){ X + k, Y, X + k + 1, Y + 1 }, ink); if (kind == 1) gdi_fill_color(dc, (Rect){ X, Y + k, X + 1, Y + k + 1 }, ink); }
    }
}
static u64 caption_font(void) { static u64 f; if (!f) f = gdi_font_make("Segoe UI", -12, 400, false); return f; }
static void nc_paint(u32 h) {
    gui_lock();
    Win *w = win_get(h);
    const Rect f = w ? win_border(w) : (Rect){ 0 };
    const Rect vb = w ? bar_box(w, true) : f, hb = w ? bar_box(w, false) : f, mb = w ? menu_box(w) : f;
    if (!w || (!f.l && !f.t && rect_empty(vb) && rect_empty(hb))) { gui_unlock(); return; }
    const int W = width(w->wr), H = height(w->wr), n = button_count(w);
    const bool cap = (w->style & WS_CAPTION) == WS_CAPTION, lit = w->parent ? holds_focus(w) : w->lit; const u32 ex = w->ex, style = w->style;
    u16 *title = wdup(w->title);
    const Rect box[3] = { button_box(w, 0), button_box(w, 1), button_box(w, 2) }; const Bar bars[2] = { w->bar[0], w->bar[1] };
    const u32 edge = cap && screen_top ? (lit ? 0xf2eeec : 0xf8f7f6) : cap ? (lit ? 0x5a3d22 : 0x9a9a9a) : style & WS_THICKFRAME || style & WS_DLGFRAME ? 0xa0a0a0 : lit && ex & EX_CLIENTEDGE ? 0xd77800 : 0x8a8a8a; const u64 icon = cap ? nc_icon(w) : 0;
    const u64 dc = gdi_window_dc(h, true, NULL);
    gui_unlock();
    own_paint++;
    const int top = f.t - height(mb), in = !cap && ex & EX_CLIENTEDGE ? f.l - 1 : 0; // viền chìm: một nét đậm rồi một nét sáng
    gdi_fill_color(dc, (Rect){ 0, 0, W, top }, edge); gdi_fill_color(dc, (Rect){ 0, H - f.b, W, H }, edge);
    gdi_fill_color(dc, (Rect){ 0, top, f.l, H - f.b }, edge); gdi_fill_color(dc, (Rect){ W - f.r, top, W, H - f.b }, edge);
    if (in > 0) for (int k = 1; k <= in; k++) outline(dc, (Rect){ k, k, W - k, H - k }, 0xffffff);
    if (cap && screen_top) {
        const int crop = style & WS_MAXIMIZE ? f.l : 0, Y = (crop + top) / 2, side = n ? box[n == 3 ? 1 : 0].r + 6 : f.l + 8; static const u32 color[3] = { 0x575fff, 0x40c828, 0x2ebcfe };
        static u64 bold; if (!bold) bold = gdi_font_make("Segoe UI", -13, 600, false);
        for (int i = 0; i < n; i++) { const bool off = (i == 1 && !(style & WS_MAXIMIZEBOX)) || (i == 2 && !(style & WS_MINIMIZEBOX)); lamp(dc, (box[i].l + box[i].r) / 2, Y, lit && !off ? color[i] : 0xd2cecc, edge, lit && !off ? i : -1); }
        gdi_select(dc, bold); gdi_label(dc, title, (Rect){ side, crop, W - side, top }, 0x20 | 4 | 1 | 0x800 | 0x8000, lit ? 0x2e2826 : 0x9a9492);
        gdi_fill_color(dc, (Rect){ 0, top - 1, W, top }, 0xdedad8);
    } else if (cap) {
        int x = f.l + 6;
        const int y = f.l - (f.l > 3 ? 4 : 0), mid = (y + top) / 2;
        gdi_select(dc, caption_font());
        if (icon) gui_icon_draw(dc, icon, (Rect){ x - 2, mid - 8, x + 14, mid + 8 }), x += 19;
        gdi_label(dc, title, (Rect){ x, y, W - f.r - 4 - n * 34, top }, 0x20 | 4 | 0x800 | 0x8000, 0xffffff); // một dòng, giữa, không gạch chân, cắt bằng dấu ba chấm
        for (int i = 0; i < n; i++) {
            const int X = (box[i].l + box[i].r) / 2, Y = (box[i].t + box[i].b) / 2; const u32 ink = (i == 1 && !(style & WS_MAXIMIZEBOX)) || (i == 2 && !(style & WS_MINIMIZEBOX)) ? 0x9a8468 : 0xffffff;
            if (i == 0) for (int k = -4; k <= 4; k++) { gdi_fill_color(dc, (Rect){ X + k, Y + k, X + k + 1, Y + k + 1 }, ink); gdi_fill_color(dc, (Rect){ X + k, Y - k, X + k + 1, Y - k + 1 }, ink); }
            else if (i == 1 && style & WS_MAXIMIZE) { outline(dc, (Rect){ X - 2, Y - 4, X + 5, Y + 3 }, ink); gdi_fill_color(dc, (Rect){ X - 4, Y - 2, X + 3, Y + 5 }, edge); outline(dc, (Rect){ X - 4, Y - 2, X + 3, Y + 5 }, ink); }
            else if (i == 1) outline(dc, (Rect){ X - 4, Y - 4, X + 5, Y + 5 }, ink);
            else gdi_fill_color(dc, (Rect){ X - 4, Y, X + 5, Y + 1 }, ink);
        }
    }
    if (!rect_empty(mb)) menu_bar_paint(h, dc, mb);
    bar_paint(dc, &bars[1], vb, true, 0); bar_paint(dc, &bars[0], hb, false, 0);
    if (!rect_empty(vb) && !rect_empty(hb)) gdi_fill_color(dc, (Rect){ vb.l, hb.t, vb.r, hb.b }, 0xf0f0f0);
    own_paint--;
    free(title);
    gdi_free_dc(dc);
}
static u32 hit_test(const Win *w, int x, int y) { // toạ độ màn hình -> HT*
    Pt o = client_org(w);
    if (rect_has(rect_move(client_box(w), o.x, o.y), x, y)) return 1;
    const Rect s = screen_rect(w), f = win_border(w);
    if (!rect_has(s, x, y)) return 0;
    x -= s.l; y -= s.t;
    static const u8 code[3] = { 20, 9, 8 };
    if (rect_has(bar_box(w, true), x, y)) return 7;
    if (rect_has(bar_box(w, false), x, y)) return 6;
    if (rect_has(menu_box(w), x, y)) return 5;
    const bool cap = (w->style & WS_CAPTION) == WS_CAPTION; const int b = frame_of(w->style, w->ex, false).l;
    for (int i = 0; i < button_count(w) && cap; i++) if (rect_has(button_box(w, i), x, y)) return code[i];
    int W = width(s), H = height(s);
    if (w->style & WS_THICKFRAME && !(w->style & WS_MAXIMIZE)) {
        int col = x < 8 ? 0 : x >= W - 8 ? 2 : 1;
        if (y < 4) return (u32[]){ 13, 12, 14 }[col];
        if (y >= H - 8) return (u32[]){ 16, 15, 17 }[col];
        if (col != 1) return col ? 11 : 10;
    }
    if (cap && y < b + CAPTION_H) return x >= b && x < b + 22 && (nc_icon(w) || (!screen_top && w->style & WS_SYSMENU && !tool_window(w) && !(w->ex & EX_DLGFRAME))) ? 3 : 2;
    return y < f.t ? 5 : 18;
}

// ==== vô hiệu và vẽ lại ====
static void invalidate(Win *w, const Rect *r, bool erase, bool kids) { // r theo toạ độ client
    Rect k = r ? rect_and(*r, client_box(w)) : client_box(w);
    if (rect_empty(k) || w->frozen) return;
    if (w->update.n > 40) rgn_set(&w->update, rect_or(rgn_box(&w->update), k)); else { const Rgn one = { 1, 1, &k }; rgn_or(&w->update, &one); }
    w->erase |= erase;
    w->q->fresh |= QS_PAINT_;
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
        if (!(w->style & WS_VISIBLE) || w->style & WS_MINIMIZE || w->msgonly || w->dying || w->frozen) continue;
        if (w->q == q && (frame ? w->nc_dirty && !pending(w) : pending(w))) return w; // còn chờ vẽ client thì khung đi cùng BeginPaint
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
        if (f.l || f.t || f.r || f.b) send(h, WM_NCPAINT, 1, 0);
    }
}
static void update_now(u32 h) {
    gui_lock();
    Win *w = win_get(h);
    bool go = w && shown(w) && pending(w) && !w->frozen;
    gui_unlock();
    if (go) { paint_frames(queue()); send(h, WM_PAINT, 0, 0); }
}

// ==== tiêu điểm, kích hoạt ====
static void set_focus(u32 h) {
    if (hooked(H_CBT) && (!focus || focus->h != h) && hook_call(H_CBT, CBT_SETFOCUS, h, focus ? focus->h : 0)) return;
    gui_lock();
    Win *w = win_get(h), *old = focus;
    u32 oh = old ? old->h : 0;
    bool same = old == w;
    focus = w;
    gui_unlock();
    if (same) return;
    gui_lock(); // viền của ô nhập đổi màu theo tiêu điểm
    if ((old = win_get(oh)) && old->ex & EX_CLIENTEDGE) old->nc_dirty = true;
    if ((w = win_get(h)) && w->ex & EX_CLIENTEDGE) w->nc_dirty = true;
    gui_unlock();
    if (oh) tell(oh, WM_KILLFOCUS, h, 0);
    if (h && focus == w) tell(h, WM_SETFOCUS, oh, 0);
}
static bool holds_focus(const Win *w) { for (Win *f = focus; f; f = f->parent) if (f == w) return true; return false; }
static bool dialog_focus(u32 h);                     // nt_dlg.c: trả tiêu điểm về chỗ cũ trong hộp thoại
static bool owned_by(const Win *w, const Win *o) { for (w = w->owner; w; w = w->owner) if (w == o) return true; return false; }
static void raise_win(Win *w) { // đưa lên trên cùng, các cửa sổ mà nó làm chủ vẫn nằm trên nó
    u32 up[64]; int n = 0;
    for (Win *o = tops; o && n < 64; o = o->next) if (owned_by(o, w)) up[n++] = o->h;
    unlink_win(w); link_win(w, 0); ban_lift = w->h;
    while (n--) { Win *o = win_get(up[n]); if (o) unlink_win(o), link_win(o, 0); }
    changed();
}
static Win *top_popup(Win *w) { // hộp thoại đang mở của w, nếu có
    for (Win *o = tops; o; o = o->next) if (o != w && owned_by(o, w) && shown(o) && !(o->style & WS_DISABLED) && !o->dying && !(o->ex & (EX_NOACTIVATE | EX_TOOL))) return o;
    return NULL;
}
static void ban_swap(u32 nh, u32 oh) { // vừa đổi cửa sổ hoạt động: tiến trình đang giữ nó phải nhả ra. Không giữ khoá
    if (!ban_on) return;
    const u32 was = ban_set_active(nh, nh ? 0 : oh);
    if (nh && was != nh && ban_foreign(was)) ban_call(was, BAN_LEAVE, nh, 0, true, false, NULL, 0);
}
static void activate(u32 h, bool mouse) {
    if (ban_foreign(h)) { ban_call(h, BAN_ACTIVATE, 0, 0, true, false, NULL, 0); return; }
    gui_lock();
    Win *w = win_get(h), *old = active;
    if (w) w = root_of(w);
    if (w && w->style & WS_DISABLED) { Win *p = top_popup(w); if (p) raise_win(w), w = p; } // chủ đang bị khoá: tới hộp thoại của nó
    if (w && w == old && ban_on && ban_active() != w->h) { const u32 back = w->h; raise_win(w); ban_sync(); gui_unlock(); ban_swap(back, 0); return; } // tiến trình khác vừa giành, lời báo chưa tới
    if (w == old || (w && (w->style & WS_DISABLED || w->msgonly || w->dying))) { gui_unlock(); return; }
    if (hooked(H_CBT)) {
        struct { u32 mouse, pad; u64 active; } k = { mouse, 0, old ? old->h : 0 }; const u32 nh = w ? w->h : 0;
        gui_unlock();
        if (nh && hook_call(H_CBT, CBT_ACTIVATE, nh, (u64)&k)) return;
        gui_lock();
        w = win_get(nh); old = active;
        if (w == old) { gui_unlock(); return; }
    }
    u32 nh = w ? w->h : 0, oh = old ? old->h : 0, tid = old ? old->q->tid : 0;
    active = w;
    if (old) old->lit = false, old->nc_dirty = true;
    if (w) { w->lit = w->nc_dirty = true; if (tops != w || ban_on) raise_win(w); }
    ban_sync();
    gui_unlock();
    ban_swap(nh, oh);
    if (oh) { tell(oh, WM_NCACTIVATE, 0, nh); tell(oh, WM_ACTIVATE, 0, nh); if (!nh) tell(oh, WM_ACTIVATEAPP, 0, 0); }
    if (!nh) { set_focus(0); return; }
    if (!oh) tell(nh, WM_ACTIVATEAPP, 1, tid);
    tell(nh, WM_NCACTIVATE, 1, oh);
    tell(nh, WM_ACTIVATE, mouse ? 2 : 1, oh);
    gui_lock();
    bool go = win_get(nh) == w && active == w && !holds_focus(w) && !(w->style & WS_MINIMIZE);
    gui_unlock();
    if (go && !(w->dlg && dialog_focus(nh))) set_focus(nh); // chương trình tự xử lý WM_ACTIVATE thì vẫn phải có tiêu điểm
}
static void activate_next(const Win *gone) {
    gui_lock();
    Win *n = gone && gone->owner && shown(gone->owner) ? gone->owner : NULL;
    for (Win *w = tops; w && !n; w = w->next) if (w != gone && shown(w) && !(w->style & WS_DISABLED) && !(w->ex & (EX_NOACTIVATE | EX_TOOL)) && !w->dying) n = w;
    u32 h = n ? n->h : 0;
    gui_unlock();
    activate(h, false);
    if (h || !ban_on || (gone && ban_foreign(ban_active()))) return;
    u32 l[BAN_WINS]; BanWin b; const int k = ban_list(l, BAN_WINS); // tiến trình này hết cửa sổ: nhường cho cửa sổ kế tiếp trên mặt bàn
    for (int i = 0; i < k; i++) if (far_win(l[i], &b) && b.flags & BAN_SHOWN && !(b.style & WS_DISABLED) && !(b.ex & (EX_NOACTIVATE | EX_TOOL))) { activate(l[i], false); return; }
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
    if (ban_foreign(h)) { const i32 v[5] = { x, y, cx, cy, (i32)fl }; return ban_call(h, BAN_POS, after, 0, true, false, v, sizeof v) >= 0; }
    if (after < (u64)-2 && ban_foreign(after)) fl |= NOZORDER;
    gui_lock();
    Win *w = win_get(h);
    if (!w || (!(fl & NOZORDER) && after > 1 && after < (u64)-2 && !win_get(after))) { gui_unlock(); return false; }
    const Pt off = { w->cr.l, w->cr.t }, was_client = { width(w->cr), height(w->cr) }; const u32 state = fl & STATECHANGE; const bool will = fl & WILL_ACTIVATE || (!(fl & (NOACTIVATE | HIDEWINDOW)) && !w->parent && w->style & WS_VISIBLE);
    fl &= 0x67ff;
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
        if (!w->parent && (p.after == 0 || p.after == (u64)-1)) ban_lift = w->h;
        if (w->next == next && *siblings(w) == top) z = false;
    }
    w->wr = nr;
    w->cr = rect_move(w->cr, nr.l - old.l, nr.t - old.t);
    if (fl & SHOWWINDOW) { if (!(w->style & WS_VISIBLE) && !w->parent && !w->msgonly) w->first_draw = screen_ms(); w->style |= WS_VISIBLE; }
    if (fl & HIDEWINDOW) w->style &= ~(u32)WS_VISIBLE;
    bool vis = w->style & WS_VISIBLE, tell = moved || sized || z || vis != was || fl & FRAMECHANGED;
    if (vis && !was && !w->parent && !w->msgonly && opt_on(OPT_API_ERRORS)) api_stage(QA_TOP_SHOWN);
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
    if (will && active != w && !(fl & NOSENDCHANGING)) { WinPos up = { h, 0, 0, 0, 0, 0, NOSIZE | NOMOVE }; send(h, WM_WINDOWPOSCHANGING, 0, &up); } // lượt nâng cửa sổ lên của việc kích hoạt
    gui_lock();
    ban_sync();
    if (!(w = win_get(h))) { gui_unlock(); return true; }
    p.x = w->wr.l; p.y = w->wr.t; p.cx = width(w->wr); p.cy = height(w->wr);
    p.flags |= state | (width(w->cr) == was_client.x && height(w->cr) == was_client.y ? NOCLIENTSIZE : 0) | (w->cr.l == off.x && w->cr.t == off.y ? NOCLIENTMOVE : 0);
    if (vis && !(fl & NOREDRAW) && (sized || !was || fl & FRAMECHANGED || ((moved || z) && w->parent))) invalidate_all(w);
    bool act = vis && !(fl & NOACTIVATE) && !w->parent, mdi = vis && !(fl & NOACTIVATE) && z && w->parent && w->ex & 0x40;
    gui_unlock();
    if (tell || state) send(h, WM_WINDOWPOSCHANGED, 0, &p);
    if (act) activate(h, false); else if (mdi) send(h, 0x22, 0, 0); // WM_CHILDACTIVATE
    return true;
}
static u64 size_lp(const Win *w) { return pack(width(w->cr), height(w->cr)); }

static MinMax min_max(u32 h) {
    gui_lock();
    Win *w = win_get(h);
    int f = w && (w->style & WS_CAPTION) == WS_CAPTION ? win_frame(w).l : 0;
    const Rect edge = w ? win_border(w) : (Rect){ 0 }; const Pt least = f || !w ? (Pt){ 136, 39 } : (Pt){ edge.l + edge.r, edge.t + edge.b };
    const int area = f ? screen_top : 0; // cửa sổ có tiêu đề phóng to thì chừa thanh menu, game không viền thì phủ kín
    gui_unlock();
    // max_track rộng hơn Windows thật: game trên điện thoại hay xin vùng client đúng bằng màn hình rồi cộng thêm khung.
    MinMax m = { .max_size = { screen_w + 2 * f, screen_h - area + 2 * f }, .max_pos = { -f, area - f }, .min_track = { least.x, least.y }, .max_track = { screen_w * 2 + 64, screen_h * 2 + 64 } };
    send(h, WM_GETMINMAXINFO, 0, &m);
    return m;
}
static bool show_window(u32 h, int cmd) {
    BanWin far;
    if (ban_foreign(h)) return far_win(h, &far) && ban_call(h, BAN_SHOW, (u32)cmd, 0, true, false, NULL, 0) >= 0 && far.style & WS_VISIBLE;
    gui_lock();
    Win *w = win_get(h);
    if (!w) { gui_unlock(); return false; }
    const bool hidden_parent = w->parent && !vis_style(w->parent), to_max_was = w->to_max;
    const bool was = w->style & WS_VISIBLE, min = w->style & WS_MINIMIZE, max = w->style & WS_MAXIMIZE, child = w->parent != NULL;
    const Rect normal = w->normal, now = w->wr;
    gui_unlock();
    if (cmd == 0) { // SW_HIDE
        if (!was) return false;
        send(h, WM_SHOWWINDOW, 0, 0);
        if (hidden_parent) { gui_lock(); if (win_get(h) == w) w->style &= ~(u32)WS_VISIBLE, changed(), ban_sync(); gui_unlock(); } // cha đang ẩn: chỉ đổi bit
        else set_pos(h, 0, 0, 0, 0, 0, NOSIZE | NOMOVE | NOZORDER | NOACTIVATE | HIDEWINDOW);
        gui_lock();
        bool alive = win_get(h) == w, lost = alive && active == w, held = alive && holds_focus(w);
        gui_unlock();
        if (lost) activate_next(w); else if (held) set_focus(0);
        return true;
    }
    const bool to_min = cmd == 2 || cmd == 6 || cmd == 7 || cmd == 11, to_max = cmd == 3 || (cmd == 9 && min && (max || to_max_was)), act = !to_min && cmd != 4 && cmd != 8;
    const bool restore = !to_min && !to_max && (cmd == 9 || cmd == 1 || cmd == 4) && (min || max);
    u32 fl = NOACTIVATE | SHOWWINDOW | (act && !child ? WILL_ACTIVATE : NOZORDER);
    if (was && !min && !max && (cmd == 4 || cmd == 8)) return was; // đã hiện, lại không đòi kích hoạt
    if (min && (to_max || restore) && !send(h, WM_QUERYOPEN, 0, 0)) return was;
    if (!was) send(h, WM_SHOWWINDOW, 1, 0);
    if (!was && hidden_parent && !to_min && !to_max && !restore) { gui_lock(); if (win_get(h) == w) w->style |= WS_VISIBLE, changed(), ban_sync(); gui_unlock(); return was; }
    if (to_min) {
        gui_lock();
        const int low = child && (w = win_get(h)) && w->parent ? MAX(height(w->parent->cr) - 28, 0) : -32000;
        if ((w = win_get(h)) && !min) { if (!max) w->normal = now; w->to_max = max; w->style = (w->style | WS_MINIMIZE) & ~(u32)WS_MAXIMIZE; w->owe_size = false; changed(); ban_sync(); }
        gui_unlock();
        if (!min) set_pos(h, 0, child ? 0 : -32000, low, 160, 28, fl | FRAMECHANGED | STATECHANGE); // chỗ và cỡ Windows để cửa sổ thu nhỏ
        else if (!was) set_pos(h, 0, 0, 0, 0, 0, fl | NOSIZE | NOMOVE);
        if (active == w) activate_next(w);
        return was;
    }
    if (to_max && (!max || min)) {
        MinMax m = min_max(h);
        gui_lock();
        if ((w = win_get(h))) { if (!max && !min) w->normal = now; w->style = (w->style | WS_MAXIMIZE) & ~(u32)WS_MINIMIZE; w->to_max = true; w->owe_size = false; }
        gui_unlock();
        set_pos(h, 0, m.max_pos.x, m.max_pos.y, m.max_size.x, m.max_size.y, fl | FRAMECHANGED | STATECHANGE);
    } else if (restore) {
        gui_lock();
        if ((w = win_get(h))) w->style &= ~(u32)(WS_MAXIMIZE | WS_MINIMIZE), w->to_max = w->owe_size = false;
        gui_unlock();
        set_pos(h, 0, normal.l, normal.t, width(normal), height(normal), fl | FRAMECHANGED | STATECHANGE);
    } else set_pos(h, 0, 0, 0, 0, 0, fl | NOSIZE | NOMOVE);
    if (act && !child) activate(h, false); else if (act && w && w->ex & 0x40) send(h, 0x22, 0, 0); // WM_CHILDACTIVATE cho con của MDI
    gui_lock();
    const bool owe = (w = win_get(h)) && w->owe_size; const u64 size = owe ? size_lp(w) : 0, at = owe ? pack(w->cr.l, w->cr.t) : 0; const u32 kind = owe && w->style & WS_MAXIMIZE ? 2 : 0;
    if (owe) w->owe_size = false;
    gui_unlock();
    if (owe) { send(h, WM_SIZE, kind, size); send(h, WM_MOVE, 0, at); }
    return was;
}

// ==== hủy ====
static void free_win(Win *w) { // giữ khoá; w đã rời danh sách
    if (w->h) ban_tray_destroy(w->h);
    if (capture == w) capture = NULL;
    if (focus == w) focus = NULL;
    if (active == w) active = NULL;
    if (w->pub) ban_drop(w->h), free(w->pub), w->pub = NULL;
    surf_unref(w->surf); w->surf = NULL;
    surf_unref(w->early_frame); w->early_frame = NULL;
    rgn_free(&w->shape);
    free(w->title); w->title = NULL;
    free(w->extra); w->extra = NULL;
    while (w->props) { Prop *p = w->props; w->props = p->next; free(p->name); free(p); }
    while (w->subs) { Sub *s = w->subs; w->subs = s->next; free(s); }
    if (w->owndc) gdi_free_dc(w->owndc);
    rgn_free(&w->update);
    if (w->ctl_free) w->ctl_free(w);
    free(w->ctl); free(w->dlg); w->ctl = w->dlg = NULL;
    for (Win *o = tops; o; o = o->next) if (o->owner == w) o->owner = NULL;
    for (Win *k = w->child; k; k = k->next) k->parent = NULL;
    w->h = 0; w->child = w->parent = w->owner = NULL; w->free_next = NULL;
    Win **p = &win_free;
    while (*p) p = &(*p)->free_next;
    *p = w;
    win_gen++;
}
static void kill_timers(u32 h, const Queue *q);
static void menu_free(u64 menu);
static void hotkeys_drop(u32 h, const Queue *q);
static void destroy_tree(u32 h, bool created) {
    // WM_NCCREATE bị từ chối: chỉ gửi WM_NCDESTROY, vẫn dọn con, hẹn giờ và hàng đợi.
    if (created) send(h, WM_DESTROY, 0, 0);
    for (;;) {
        gui_lock();
        Win *w = win_get(h), *c = w ? w->child : NULL;
        while (c && c->dying) c = c->next;
        u32 ch = c ? c->h : 0;
        if (c) c->dying = true;
        gui_unlock();
        if (!ch) break;
        destroy_tree(ch, true);
    }
    send(h, WM_NCDESTROY, 0, 0);
    kill_timers(h, NULL);
    gui_lock();
    Win *w = win_get(h);
    const u64 menu = w && !(w->style & WS_CHILD) ? w->menu : 0, sysmenu = w ? w->sysmenu : 0;
    if (w) {
        List *l[2] = { &w->q->posted, &w->q->input };
        for (int k = 0; k < 2; k++) for (int i = 0; i < l[k]->n;) if (l[k]->m[i].hwnd == h) drop(l[k], i); else i++;
        if (!w->parent && !w->msgonly) changed();
        unlink_win(w);
        free_win(w);
    }
    if (caret.h == h) caret.h = 0;
    hotkeys_drop(h, NULL);
    gui_unlock();
    if (menu) menu_free(menu);
    if (sysmenu) menu_free(sysmenu);
}
static void mdi_gone(u32 h); // nt_mdi.inc
static bool destroy_window(u32 h) {
    if (hooked(H_CBT) && hook_call(H_CBT, CBT_DESTROYWND, h, 0)) return false;
    mdi_gone(h);
    gui_lock();
    Win *w = win_get(h);
    if (!w || w->dying) { gui_unlock(); return false; }
    w->dying = true;
    bool vis = w->style & WS_VISIBLE;
    const bool ph_child = w->parent != NULL;
    bool framed = !w->parent && w->themed;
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
    if (vis && ph_child) show_window(h, 0); // cửa sổ con được báo WM_SHOWWINDOW, cửa sổ gốc thì không
    else if (vis) set_pos(h, 0, 0, 0, 0, 0, NOSIZE | NOMOVE | NOZORDER | NOACTIVATE | HIDEWINDOW);
    if (active == w) activate_next(w);
    if (framed) send(h, 0x0090, 0, 0); // WM_UAHDESTROYWINDOW trước khi hủy khung
    destroy_tree(h, true);
    return true;
}

// ==== hẹn giờ ====
typedef struct Timer { struct Timer *next; u32 h; u64 id, proc; u32 period; double due; Queue *q; bool told; } Timer; // told: đã báo QS_TIMER cho lượt này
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
    t->period = MIN(MAX(ms, 10u), 0x7fffffffu); t->proc = proc; t->due = screen_ms() + t->period; t->told = false;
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
static double next_due(const Queue *q) {
    double d = 1e18; const Win *c = caret.h ? win_get(caret.h) : NULL;
    if (c && c->q == q && caret_live()) d = caret.since + (floor((screen_ms() - caret.since) / gui_blink_ms()) + 1) * gui_blink_ms();
    if (pend.dirty) for (Win *w = tops; w; w = w->next) if (w->first_draw && w->q == q) d = MIN(d, w->first_draw + FIRST_WAIT);
    for (Timer *t = timers; t; t = t->next) if (t->q == q && !t->told && t->due < d) d = t->due;
    return d;
}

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
static bool raw_off(u16 usage) { for (int i = 0; i < raw_n; i++) if (raw_dev[i].page == 1 && raw_dev[i].usage == usage && (raw_dev[i].flags & 0x30) == 0x10) return true; return false; } // RIDEV_EXCLUDE
static bool raw_only(u16 usage) { for (int i = 0; i < raw_n; i++) if (raw_dev[i].page == 1 && (raw_dev[i].usage == usage || (!raw_dev[i].usage && !raw_off(usage))) && (raw_dev[i].flags & 0x30) == 0x30) return true; return false; } // RIDEV_NOLEGACY
static void raw_post(const void *rec, u32 size, u16 usage) {
    for (int i = 0; i < raw_n; i++) {
        if (raw_dev[i].page != 1 || (raw_dev[i].usage != usage && (raw_dev[i].usage || raw_off(usage)))) continue;
        Win *w = raw_dev[i].target ? win_get(raw_dev[i].target) : key_target();
        const bool front = active != NULL && (!ban_on || !ban_foreign(ban_active()));
        if (!w || (!front && !(raw_dev[i].flags & 0x1100))) continue; // chỉ RIDEV_INPUTSINK, EXINPUTSINK nhận khi ở phía sau
        u32 at = raw_at++ & 255;
        memcpy(raw_ring[at], rec, size);
        push(&w->q->input, (Msg){ .hwnd = w->h, .message = WM_INPUT, .wp = !front, .lp = 0x52000000u | at, .time = now32(), .pt = cursor });
        wake(w->q);
        return;
    }
}
static void raw_mouse(int dx, int dy, u16 buttons, i16 data) {
    struct { u32 type, size; u64 dev, wp; u16 flags, pad, btn; i16 data; u32 raw; i32 x, y; u32 extra; } r = { 0, 48, injected ? 0 : 0x10001, 0, 0, 0, buttons, data, 0, dx, dy, (u32)inject_extra };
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
    if (ban_on) ban_set_cursor(cursor);
}
static void press(u8 *k, bool down) { if (down) { if (!(*k & 0x80)) *k ^= 1; *k |= 0x80; } else *k &= 0x7f; } // bit 7 đang giữ, bit 0 bật tắt
void dinput_tap(const ScreenEvent *e);               // nt_dinput.c
u32 gui_dik(int vk) { // mã DIK_* của DirectInput: mã quét, phím mở rộng thêm 0x80
    return vk == 0x13 ? 0xc5 : vk == 0x2c ? 0xb7 : vk == 0x90 ? 0x45 : vk < 0 || vk > 255 || !vk_scan[vk] ? 0 : vk_scan[vk] | (vk_ext(vk) ? 0x80u : 0);
}
const u8 *gui_async(void) { return async_keys; }
// ---- phím nóng (RegisterHotKey) ----
typedef struct { Queue *q; u32 h; i32 id; u32 mods, vk; } HotKey; // h 0: gửi cho luồng. mods: 1 Alt, 2 Ctrl, 4 Shift, 8 Win, 0x4000 không lặp
static HotKey hotkeys[64]; static int hotkey_n;
static void hotkeys_drop(u32 h, const Queue *q) { for (int i = 0; i < hotkey_n;) if (q ? hotkeys[i].q == q : h && hotkeys[i].h == h) hotkeys[i] = hotkeys[--hotkey_n]; else i++; } // giữ khoá
static bool hotkey_hit(u32 vk, bool repeat) { // giữ khoá; true: phím này không tới cửa sổ nào nữa
    for (int i = 0; i < raw_n; i++) if (raw_dev[i].page == 1 && raw_dev[i].usage == 6 && raw_dev[i].flags & 0x200) return false; // RIDEV_NOHOTKEYS
    const u8 *k = async_keys; const u32 mods = (k[0x12] >> 7) | (k[0x11] >> 7) << 1 | (k[0x10] >> 7) << 2 | (u32)((k[0x5b] | k[0x5c]) >> 7) << 3;
    for (int i = 0; i < hotkey_n; i++) {
        const HotKey *t = &hotkeys[i];
        if (t->vk != vk || (t->mods & 15) != mods) continue;
        if (!repeat || !(t->mods & 0x4000)) post(t->q, t->h, 0x312, (u64)(i64)t->id, mods | vk << 16);
        return true;
    }
    return false;
}
API(user32_RegisterHotKey) {
    const u32 h = U32(0), mods = U32(2), vk = U32(3); Queue *q = queue(); u32 e = 0;
    gui_lock();
    const Win *w = win_get(h);
    if (h && !w) e = 1400; else if (w && w->q != q) e = 1408; else if (mods & ~0x400fu) e = 1004;
    for (int i = 0; i < hotkey_n && !e; i++) if (hotkeys[i].vk == vk && (hotkeys[i].mods & 15) == (mods & 15)) e = 1409;
    if (!e && hotkey_n == 64) e = 8;
    if (!e) hotkeys[hotkey_n++] = (HotKey){ q, h, I32(1), mods, vk };
    gui_unlock();
    if (e) set_err(c, e);
    return !e;
}
API(user32_UnregisterHotKey) {
    const u32 h = U32(0); Queue *q = queue(); bool hit = false;
    gui_lock();
    for (int i = 0; i < hotkey_n;) if (hotkeys[i].q == q && hotkeys[i].h == h && hotkeys[i].id == I32(1)) hotkeys[i] = hotkeys[--hotkey_n], hit = true; else i++;
    gui_unlock();
    if (!hit) set_err(c, 1419);
    return hit;
}
static void input_event(const ScreenEvent *e) { // giữ khoá
    if (fl_on() && (e->type == SE_BUTTON || e->type == SE_KEY) && e->down) {
        if (e->type == SE_BUTTON) { fl_add(CPU_FRAMELOG_MOUSE, 1); atomic_store(&fl_mouse_at, fl_now()); }
        if (e->type == SE_KEY) fl_add(CPU_FRAMELOG_KEY, 1);
    }
    dinput_tap(e);
    extern _Atomic u32 gui_last_input; gui_last_input = now32();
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
        struct { u32 type, size; u64 dev, wp; u16 make, flags, res, vk; u32 msg, extra; } r = { 1, 40, injected ? 0 : 0x10003, 0, (u16)scan, (u16)((e->down ? 0 : 1) | ext << 1), 0, (u16)both, msg, (u32)inject_extra };
        raw_post(&r, 40, 6);
        if (e->down && hotkey_n && hotkey_hit((u32)both, was)) break;
        if (!w || raw_only(6)) break;
        push(&w->q->input, (Msg){ .hwnd = w->h, .message = msg, .raw = RAW_KEY | (u32)vk << 8, .wp = (u64)both, .lp = 1 | scan << 16 | (ext | (vk == 0x90)) << 24 | (u32)alt << 29 | (u32)was << 30 | (u32)!e->down << 31, .time = now32(), .pt = cursor });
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
        if (!w->uni && ch >= 0x80 && !(w->cls && w->cls->system)) { // cửa sổ ANSI nhận từng byte của bảng mã, ở đây là UTF-8
            char b[4]; const u16 two[2] = { (u16)(ch > 0xffff ? 0xd7c0 + (ch >> 10) : ch), (u16)(0xdc00 | (ch & 0x3ff)) }; const size_t n = w2a(two, ch > 0xffff ? 2 : 1, b, 0); char t[8];
            w2a(two, ch > 0xffff ? 2 : 1, t, sizeof(t)); (void)b;
            for (size_t i = 0; i < n; i++) push(&w->q->input, (Msg){ .hwnd = w->h, .message = WM_CHAR, .wp = (u8)t[i], .lp = 1, .time = now32(), .pt = cursor });
            wake(w->q);
            break;
        }
        if (ch > 0xffff) push(&w->q->input, (Msg){ .hwnd = w->h, .message = WM_CHAR, .wp = 0xd7c0 + (ch >> 10), .lp = 1, .time = now32(), .pt = cursor }), ch = 0xdc00 | (ch & 0x3ff);
        push(&w->q->input, (Msg){ .hwnd = w->h, .message = WM_CHAR, .wp = ch, .lp = 1, .time = now32(), .pt = cursor });
        wake(w->q);
        break; }
    case SE_CLOSE:
#ifndef __ANDROID__
        if (fl_on()) fl_summary();
#endif
        w = active;
        for (Win *t = tops; t && !w; t = t->next) if (shown(t)) w = t;
        if (w) post(w->q, w->h, WM_SYSCOMMAND, 0xf060, 0);
        break;
    default: break;
    }
}
static bool low_hook(const ScreenEvent *e, bool made, u64 extra) { // true: móc đã nuốt sự kiện. Không giữ khoá
    const bool key = e->type == SE_KEY, mouse = e->type == SE_MOVE || e->type == SE_RELATIVE || e->type == SE_BUTTON || e->type == SE_WHEEL; const int kind = key ? H_KEYBOARD_LL : H_MOUSE_LL;
    static __thread int deep;
    if ((!key && !mouse) || !hooked(kind) || deep) return false;
    struct { u32 vk, scan, flags, time; u64 extra; } k = { 0 }; struct { Pt pt; u32 data, flags, time, pad; u64 extra; } m = { 0 }; u64 wp;
    gui_lock();
    if (key) {
        int vk = e->key & 255;
        if (vk >= 0x10 && vk <= 0x12) vk = 0xa0 + (vk - 0x10) * 2;
        const bool alt = async_keys[0x12] & 0x80 || vk == 0xa4 || vk == 0xa5;
        k.vk = (u32)vk; k.scan = vk_scan[vk]; k.flags = (vk_ext(vk) ? 1u : 0) | (made ? 0x10u : 0) | (alt ? 0x20u : 0) | (e->down ? 0 : 0x80u); k.time = now32(); k.extra = extra; wp = (alt ? WM_SYSKEYDOWN : WM_KEYDOWN) + !e->down;
    } else {
        static const u32 msg[5] = { WM_LBUTTONDOWN, WM_RBUTTONDOWN, WM_MBUTTONDOWN, WM_XBUTTONDOWN, WM_XBUTTONDOWN };
        m.pt = e->type == SE_MOVE ? (Pt){ e->x, e->y } : e->type == SE_RELATIVE ? (Pt){ cursor.x + e->x, cursor.y + e->y } : cursor; m.flags = made; m.time = now32(); m.extra = extra;
        m.data = e->type == SE_WHEEL ? (u32)e->wheel << 16 : e->type == SE_BUTTON && e->button >= 3 ? (u32)(e->button - 2) << 16 : 0; wp = e->type == SE_WHEEL ? WM_MOUSEWHEEL : e->type == SE_BUTTON ? msg[MIN(e->button, 4)] + !e->down : WM_MOUSEMOVE;
    }
    Hook *h = hook_from(kind, 0, 0); // tid của móc mức thấp luôn là 0
    const u64 lp = key ? (u64)&k : (u64)&m; u64 r = 0;
    if (!h) { gui_unlock(); return false; }
    deep++;
    if (h->q == queue()) r = hook_run(h, 0, wp, lp);
    else { Sent *p = calloc(1, sizeof(*p)); Queue *me = queue(); if (p) { // nhờ luồng kia chạy, quá 300 ms thì bỏ qua như Windows
            struct { u64 wp, lp; u32 hook; } *box = malloc(sizeof(*box) + 48);
            if (box) { box->wp = wp; box->hook = h->h; memcpy(box + 1, (void *)lp, key ? sizeof(k) : sizeof(m)); box->lp = (u64)(box + 1); *p = (Sent){ .h = ~0u, .lp = (u64)box, .from = me }; enqueue_sent(h->q, p); const double end = screen_ms() + 300; while (!p->done && screen_ms() < end) { if (me->sent) { gui_unlock(); run_sent(me); gui_lock(); continue; } wait_q(me, end - screen_ms()); } r = p->done ? p->result : 0; if (p->done && !p->busy) free(p), free(box); else p->lost = true; me->woken = true; } else free(p); }
        gui_unlock(); }
    deep--;
    return r != 0;
}
_Atomic u32 gui_last_input;                          // giờ của thao tác cuối, cho GetLastInputInfo
void gui_pads_watch(void);                          // nt_gui.c
static _Atomic u32 filled;
void gui_filled(u64 hwnd) { atomic_store(&filled, (u32)hwnd); }
static void fit_input(ScreenEvent *e) { // giữ khoá. Người dùng chạm vào hình đã kéo giãn, còn chương trình tính theo chỗ thật của cửa sổ
    if (e->type != SE_MOVE && e->type != SE_BUTTON) return;
    static int all = -1; if (all < 0) all = getenv("VIGIL_PHU") != NULL; // chỉ để thử: cửa sổ đang dùng coi như được kéo kín
    const Win *w = all ? active : win_get(atomic_load(&filled));
    if (!w || !shown(w) || rect_empty(client_box(w))) return;
    const Pt o = client_org(w);
    e->x = o.x + (i32)((i64)e->x * width(w->cr) / screen_w); e->y = o.y + (i32)((i64)e->y * height(w->cr) / screen_h);
}
static TapQueue taps;
static double input_poll_ms(void) { return taps.pending ? 1.0 : screen_poll_ms; }
static bool poll_tap(ScreenEvent *e) {
    if (!taps.pending && !screen_backend->poll(e)) return false;
    if (!taps.pending && e->type != SE_KEY && e->type != SE_BUTTON) return true;
    u64 frame = atomic_load(&fl_present_at);
    return tap_event(&taps, e, frame, frame ? fl_now() : 0);
}
static void pump_input(void) { // không giữ khoá
    gui_pads_watch();
    for (ScreenEvent e;;) {
        gui_lock();
        const bool any = poll_tap(&e);
        if (any) fit_input(&e);
        if (any && !hooked(H_KEYBOARD_LL) && !hooked(H_MOUSE_LL)) { input_event(&e); gui_unlock(); continue; }
        gui_unlock();
        if (!any) return;
        if (!low_hook(&e, false, 0)) { gui_lock(); input_event(&e); gui_unlock(); }
    }
}

void gui_devnodes(void) { gui_lock(); for (Win *w = tops; w; w = w->next) post(w->q, w->h, 0x219, 7, 0); gui_unlock(); }
void gui_pump(void) { pump_input(); }                // cho ai hỏi phím thẳng, không qua thông điệp

// Thông điệp chuột chỉ thành hình lúc chương trình lấy ra: khi đó mới hỏi WM_NCHITTEST được. false: bỏ thông điệp này.
extern _Atomic u32 gui_double_ms;                   // nt_gui.c
static bool finish_mouse(Msg *m) {
    static struct { u32 h, msg, time; Pt at; } last;
    gui_lock();
    Win *w = win_get(m->hwnd);
    if (!w) { gui_unlock(); return false; }
    const u32 msg = m->message, h = w->h, top = root_of(w)->h;
    const bool grabbed = capture != NULL, down = msg == WM_LBUTTONDOWN || msg == WM_RBUTTONDOWN || msg == WM_MBUTTONDOWN || msg == WM_XBUTTONDOWN;
    const bool dbl = w->cls && w->cls->style & 8, inactive = active != root_of(w), child = w->parent != NULL;
    u32 hit = hit_test(w, m->pt.x, m->pt.y);
    gui_unlock();
    if (!grabbed) {
        if (hit != 1 || msg != WM_MOUSEMOVE || child) hit = (u32)send(h, WM_NCHITTEST, 0, pack(m->pt.x, m->pt.y));
        if ((i32)hit == -1 || !hit) { // HTTRANSPARENT: chuyển cho cửa sổ nằm ngay dưới, không có thì cho cha
            gui_lock();
            w = win_get(h);
            Win *p = NULL;
            if (w) { const Pt o = client_org(w->parent); p = at_point(w->next, m->pt.x - o.x, m->pt.y - o.y, true); if (!p) p = w->parent; }
            if (p && p->q != w->q) p = NULL;
            if (p) { Pt o = client_org(p); m->hwnd = p->h; m->lp = pack(m->pt.x - o.x, m->pt.y - o.y); }
            gui_unlock();
            return p && finish_mouse(m);
        }
        if (down && inactive) {
            u64 a = send(h, WM_MOUSEACTIVATE, top, hit | (u64)msg << 16);
            if (a != 3 && a != 4) activate(top, true);
            if (a == 2 || a == 4) return false;
        }
        gui_lock();
        w = win_get(h);
        const bool dead = w && root_of(w)->style & WS_DISABLED;
        gui_unlock();
        send(h, WM_SETCURSOR, h, dead ? 0xfffeu | (u64)msg << 16 : hit | (u64)msg << 16); // HTERROR
        if (dead) { if (down) activate(top, true); return false; }
    }
    if (down) {
        if (dbl && last.h == h && last.msg == msg && m->time - last.time < gui_double_ms && abs(last.at.x - m->pt.x) <= 4 && abs(last.at.y - m->pt.y) <= 4) m->message += 2, last.h = 0;
        else last.h = h, last.msg = msg, last.time = m->time, last.at = m->pt;
    }
    if (!grabbed && hit != 1) { // ngoài vùng client
        m->message = m->message - WM_MOUSEMOVE + WM_NCMOUSEMOVE;
        m->wp = hit;
        m->lp = pack(m->pt.x, m->pt.y);
    }
    if (down && !grabbed && child) for (u32 at = h; at;) { // mọi cửa sổ tổ tiên được báo có cú bấm trong con
        gui_lock();
        const Win *k = win_get(at), *up = k && k->style & WS_CHILD && !(k->ex & EX_NOPARENTNOTIFY) ? k->parent : NULL;
        const Pt o = up ? client_org(up) : (Pt){ 0, 0 };
        at = up ? up->h : 0;
        gui_unlock();
        if (at) send(at, WM_PARENTNOTIFY, msg | (m->wp & 0xffff0000), pack(m->pt.x - o.x, m->pt.y - o.y));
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
static _Atomic int tip_windows; // nt_cc.c
static void tip_relay(const Msg *m);
static u32 queue_bits(Queue *q) { // giữ khoá: QS_* của những gì đang chờ. Hẹn giờ vừa tới hạn thì cũng tính là mới
    u32 b = q->posted.n || q->quit ? QS_POST_ : 0; const double now = screen_ms();
    for (int i = 0; i < q->posted.n && !(b & QS_HOTKEY_); i++) b |= msg_bit(&q->posted.m[i], false);
    for (int i = 0; i < q->input.n; i++) b |= msg_bit(&q->input.m[i], true);
    if (q->sent) b |= QS_SEND_;
    if (find_paint(tops, q, false)) b |= QS_PAINT_;
    for (Timer *t = timers; t; t = t->next) if (t->q == q && t->due <= now) { b |= QS_TIMER_; if (!t->told) t->told = true, q->fresh |= QS_TIMER_; }
    return b;
}
static void timers_seen(Queue *q) { // hẹn giờ đã tới hạn thì coi như đã báo. Mỗi khung hình peek() gọi nhiều lần: không hỏi giờ khi chẳng có gì hẹn
    double now = 0;
    for (Timer *t = timers; t; t = t->next) if (t->q == q && !t->told) { if (!now) now = screen_ms(); if (t->due <= now) t->told = true, q->fresh |= QS_TIMER_; }
}
static bool overlaps(u32 lo, u32 hi, u32 a, u32 b) { return lo <= b && hi >= a; }
static u32 filter_bits(u32 lo, u32 hi) { // loại thông điệp mà bộ lọc của PeekMessage đụng tới
    if (!lo && !hi) return QS_EVERY;
    return QS_POST_ | QS_SEND_ | (overlaps(lo, hi, WM_KEYDOWN, 0x109) ? QS_KEY_ : 0) | (overlaps(lo, hi, WM_MOUSEMOVE, WM_MOUSEMOVE) || overlaps(lo, hi, WM_NCMOUSEMOVE, WM_NCMOUSEMOVE) ? QS_MOVE_ : 0) | (overlaps(lo, hi, WM_LBUTTONDOWN, WM_MOUSEHWHEEL) || overlaps(lo, hi, WM_NCLBUTTONDOWN, 0xad) ? QS_BUTTON_ : 0)
        | (overlaps(lo, hi, WM_PAINT, WM_PAINT) ? QS_PAINT_ : 0) | (overlaps(lo, hi, WM_TIMER, WM_TIMER) ? QS_TIMER_ : 0) | (overlaps(lo, hi, WM_INPUT, WM_INPUT) ? QS_RAW_ : 0) | (overlaps(lo, hi, 0x312, 0x312) ? QS_HOTKEY_ : 0);
}
static bool in_range(u32 msg, u32 lo, u32 hi) { return (!lo && !hi) || (msg >= lo && msg <= hi); }
static bool peek(Queue *q, Msg *out, u64 h, u32 lo, u32 hi, bool take) {
    const u32 only = q->only ? q->only : QS_EVERY; q->only = 0;
    if (pend.big && !unfinished()) present();
again:
    run_sent(q);
    pump_input();
    gui_lock();
    if (q->sent) { gui_unlock(); goto again; }
    if (q->clear) { if (q->clear & QS_TIMER_) timers_seen(q); q->fresh &= ~q->clear; q->clear = 0; }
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
        if (!(only & msg_bit(&m, false)) || !in_filter(m.hwnd, h) || !in_range(m.message, lo, hi)) continue;
        if (take) drop(&q->posted, i);
        *out = m;
        goto found;
    }
    if (q->quit && !q->posted.n && only & QS_POST_) {
        if (take) q->quit = false;
        *out = (Msg){ .message = WM_QUIT, .wp = (u64)(i64)q->quit_code, .time = now32(), .pt = cursor };
        goto found;
    }
    for (int i = 0; i < q->input.n; i++) {
        Msg m = q->input.m[i];
        if ((m.raw & 255) == RAW_KEY || m.message == WM_CHAR) { Win *w = key_target(); if (w && w->q == q) m.hwnd = w->h; } // phím tới nơi đang có tiêu điểm lúc lấy ra, không phải lúc bấm
        if (!(only & msg_bit(&m, true)) || !in_filter(m.hwnd, h)) continue;
        if (m.raw == RAW_MOUSE) { // làm xong thông điệp chuột rồi quét lại, vì vừa gọi mã Windows
            drop(&q->input, i);
            Win *w = capture ? capture : at_point(tops, m.pt.x, m.pt.y, true); // từ lúc có sự kiện tới giờ, cửa sổ giữ chuột hay thứ tự cửa sổ có thể đã đổi
            if (w && w->q == q && w->h != m.hwnd) { const Pt o = client_org(w); m.hwnd = w->h; m.lp = pack(m.pt.x - o.x, m.pt.y - o.y); }
            gui_unlock();
            bool ok = finish_mouse(&m);
            m.raw = RAW_NONE;
            gui_lock();
            i = MIN(i, q->input.n);
            const u32 fresh = q->fresh; // đặt lại chỗ cũ, không phải thông điệp mới
            if (ok && push(&q->input, m)) { memmove(q->input.m + i + 1, q->input.m + i, (size_t)(q->input.n - 1 - i) * sizeof(Msg)); q->input.m[i] = m; }
            q->fresh = fresh;
            gui_unlock();
            goto again;
        }
        if (!in_range(m.message, lo, hi)) continue;
        if (take) { drop(&q->input, i); note_key(q, &m); q->extra = m.priv ? extra_ring[m.priv - 1] : 0; }
        const bool key = (m.raw & 255) == RAW_KEY, mouse = (m.message >= WM_MOUSEMOVE && m.message <= WM_MOUSEHWHEEL) || (m.message >= WM_NCMOUSEMOVE && m.message <= 0xad);
        if ((key && hooked(H_KEYBOARD)) || (mouse && hooked(H_MOUSE))) {
            struct { Pt pt; u64 h; u32 hit, pad; u64 extra; u32 data, pad2; } mh = { m.pt, m.hwnd, m.message < WM_MOUSEMOVE ? (u32)m.wp : 1, 0, 0, m.message == WM_MOUSEWHEEL ? (u32)m.wp & 0xffff0000u : 0, 0 };
            gui_unlock();
            const u64 eat = key ? hook_call(H_KEYBOARD, take ? 0 : 3, m.wp, m.lp) : hook_call(H_MOUSE, take ? 0 : 3, m.message, (u64)&mh);
            if (eat && take) goto again;
            gui_lock();
        }
        *out = m;
        goto found;
    }
    if (find_paint(tops, q, true)) { gui_unlock(); paint_frames(q); gui_lock(); }
    if (only & QS_PAINT_ && in_range(WM_PAINT, lo, hi)) {
        Win *w = find_paint(tops, q, false);
        if (w && in_filter(w->h, h)) { *out = (Msg){ .hwnd = w->h, .message = WM_PAINT, .time = now32(), .pt = cursor }; goto found; }
    }
    if (only & QS_TIMER_ && in_range(WM_TIMER, lo, hi)) {
        double now = screen_ms();
        Timer *t = due_timer(q, h, now);
        if (t) {
            *out = (Msg){ .hwnd = t->h, .message = WM_TIMER, .wp = t->id, .lp = t->proc, .time = now32(), .pt = cursor };
            if (take) t->due = t->due + t->period > now ? t->due + t->period : now + t->period, t->told = false; // trễ thì không dồn
            goto found;
        }
    }
    if (caret_live() ? caret_phase() != caret_drawn : caret_drawn) desk_stale = pend.dirty = true;
    gui_unlock();
    win_flush(true); // rảnh rồi: đưa nốt các thay đổi nhỏ lên màn hình
    return false;
found:
    q->time = out->time; q->pt = out->pt;
    out->raw = 0; out->priv = 0;
    gui_unlock();
    if (hooked(H_GETMESSAGE)) hook_call(H_GETMESSAGE, 0, take, (u64)out);
    if (tip_windows && take && out->message >= WM_MOUSEMOVE && out->message <= WM_MBUTTONDOWN) tip_relay(out);
    screen_touch();
    return true;
}
extern void proc_input_idle(void);
static void sleep_q(Queue *q, double limit) {
    proc_input_idle(); // chờ tới khi có việc hoặc hết hạn (ms từ bây giờ)
    gui_lock();
    if (!q->sent && !q->woken) {
        double t = next_due(q) - screen_ms();
        wait_q(q, MIN(MIN(limit, input_poll_ms()), MAX(t, 0)));
        screen_idle();
    }
    q->woken = false;
    gui_unlock();
}
API(user32_GetMessageW) {
    Msg *m = P(Msg, 0); u64 h = arg(c, 1); u32 lo = U32(2), hi = U32(3);
    Queue *q = queue();
    if (!m || (h && (u32)h != ~0u && !win_get(h))) { set_err(c, m ? 1400 : 998); return (u32)-1; }
    q->clear = filter_bits(lo, hi);
    while (!peek(q, m, h, lo, hi, true)) sleep_q(q, 1e9), q->clear = filter_bits(lo, hi);
    return m->message != WM_QUIT;
}
// Vòng PeekMessage rỗng: không có thông điệp, giữa hai lần hỏi cũng không làm gì (dưới 50 us), kéo dài quá 2 ms. Cho ngủ từng giấc 0,25 ms, có thông điệp là dậy ngay.
static void spin_nap(Queue *q) {
    if (!opt_on(OPT_SYNC_PARK)) return;
    const double now = screen_ms();
    if (now - q->spin_last > .05) q->spin_from = now;
    q->spin_last = now;
    if (now - q->spin_from < 2) return;
    sleep_q(q, .25);
    q->spin_last = screen_ms();
    opt_count(OPT_SYNC_PARK, (u64)((q->spin_last - now) * 1000));
}
API(user32_PeekMessageW) {
    Queue *q = queue(); const u64 h = arg(c, 1); const u32 lo = U32(2), hi = U32(3), only = U32(4) >> 16;
    if (!P(Msg, 0) || (h && (u32)h != ~0u && !win_get(h))) { set_err(c, P(Msg, 0) ? 1400 : 998); return 0; }
    q->only = only ? only | (only & 8 ? 0x100u : 0) : 0;
    q->clear = filter_bits(lo, hi) & (only ? only : QS_EVERY);
    const u64 r = peek(q, P(Msg, 0), h, lo, hi, U32(4) & 1);
    if (!r) { proc_input_idle(); spin_nap(q); } else q->spin_from = screen_ms();
    return r;
}
// Chỉ thông điệp mới tới từ lần ngó hàng đợi trước mới đánh thức, trừ khi ready (MWMO_INPUTAVAILABLE). mask: QS_*.
static u64 msg_wait(u32 n, u64 handles, bool all, u32 ms, bool alertable, u32 mask, bool ready) {
    Queue *q = queue();
    if (mask & 8) mask |= 0x100;
    const double end = ms == ~0u ? 1e18 : screen_ms() + ms;
    const bool joint = (n || alertable) && n < 64 && !all; u64 list[64];
    if (joint) { // chờ handle của chương trình và hàng đợi trong cùng một giấc ngủ
        if (!q->event) { const u64 h = kcall("CreateEventW", 4, (u64)0, (u64)0, (u64)0, (u64)0); gui_lock(); q->event = h; gui_unlock(); }
        if (n) memcpy(list, (void *)handles, n * 8);
        list[n] = q->event;
    }
    for (Msg m;;) {
        double left = end - screen_ms();
        if (n) {
            u64 r = kcall("WaitForMultipleObjectsEx", 5, (u64)n, handles, (u64)all, (u64)0, (u64)alertable) & 0xffffffffu;
            if (r != 258) return r;
        }
        if (q->sent && mask & QS_SEND_) return n;
        peek(q, &m, 0, 0, 0, false);
        gui_lock();
        const u32 bits = queue_bits(q); const bool hit = (q->fresh | (ready ? bits : 0)) & mask;
        gui_unlock();
        if (hit) return n;
        if (!n && alertable && (u32)kcall("SleepEx", 2, (u64)0, (u64)1) == 192) return 192;
        if (left <= 0) return 258;
        if (!joint && !n) { sleep_q(q, left); continue; }
        double nap = 1; // chờ đủ mọi handle: xen kẽ từng mili giây rồi ngó hàng đợi
        if (joint && q->event) { gui_lock(); nap = q->sent || q->woken ? 0 : MIN(MIN(left, input_poll_ms()), MAX(next_due(q) - screen_ms(), 0)); q->woken = false; gui_unlock(); }
        const u32 whole = (u32)(nap + .999); // làm tròn lên: 0 thì vòng lại ngay
        u64 r = joint && q->event ? kcall("WaitForMultipleObjectsEx", 5, (u64)n + 1, (u64)list, (u64)0, (u64)whole, (u64)alertable) & 0xffffffffu
                                  : kcall("WaitForMultipleObjectsEx", 5, (u64)n, handles, (u64)all, (u64)(left >= 1), (u64)alertable) & 0xffffffffu;
        if (r != 258 && !(joint && r == n)) return r;
        gui_lock(); screen_idle(); gui_unlock();
    }
}
API(user32_MsgWaitForMultipleObjects) { return msg_wait(U32(0), arg(c, 1), U32(2), U32(3), false, U32(4), false); }
API(user32_MsgWaitForMultipleObjectsEx) { u32 f = U32(4); return msg_wait(U32(0), arg(c, 1), f & 1, U32(2), f & 2, U32(3), f & 4); }
API(user32_WaitMessage) { msg_wait(0, 0, false, ~0u, false, QS_EVERY, false); return 1; }
API(user32_GetQueueStatus) {
    Queue *q = queue(); const u32 f = U32(0);
    if (f & ~0x1dffu) { set_err(c, 1004); return 0; }
    pump_input();
    gui_lock();
    const u32 now = queue_bits(q), r = (now & f) << 16 | (q->fresh & f);
    q->fresh &= ~f;
    gui_unlock();
    return r;
}
API(user32_GetInputState) { Queue *q = queue(); pump_input(); gui_lock(); const u32 now = queue_bits(q); gui_unlock(); return (now & (QS_KEY_ | QS_BUTTON_)) != 0; }

static u64 dispatch(Cpu *c, bool uni) {
    const Msg m = *P(Msg, 0);
    if (m.message == WM_TIMER && m.lp) return gcall(m.lp, 4, m.hwnd, (u64)WM_TIMER, m.wp, (u64)now32());
    return m.hwnd ? gui_send(m.hwnd, m.message, m.wp, m.lp, uni) : 0;
}
API(user32_DispatchMessageW) { return dispatch(c, true); }
API(user32_DispatchMessageA) { return dispatch(c, false); }

// ---- gửi, đặt ----
static u64 send_message(Cpu *c, bool uni) {
    u64 h = arg(c, 0);
    if ((u32)h == 0xffff) return 1;
    return send_impl(h, U32(1), arg(c, 2), arg(c, 3), uni, c);
}
API(user32_SendMessageW) { return send_message(c, true); }
API(user32_SendMessageA) { return send_message(c, false); }
static bool by_pointer(u32 m, u64 wp) { // thông điệp hệ thống mà lParam hay wParam trỏ tới dữ liệu: chỉ gửi được, không đặt được
    static const u16 k[] = { 1, 0xc, 0xd, 0x24, 0x2b, 0x2c, 0x2d, 0x39, 0x46, 0x47, 0x4a, 0x4e, 0x53, 0x7c, 0x7d, 0x81, 0x83, 0xb2, 0xb3, 0xb4, 0xc2, 0xc4, 0xcb, 0x143, 0x145, 0x148, 0x14a, 0x14c, 0x14d, 0x152, 0x158, 0x180, 0x181, 0x189, 0x18c, 0x18d, 0x18f, 0x192, 0x198, 0x1a2, 0x213, 0x214, 0x216 };
    if (m == 0x219) return wp & 0x8000;
    for (size_t i = 0; i < sizeof(k) / sizeof(*k); i++) if (k[i] == m) return true;
    return false;
}
API(user32_PostMessageW) {
    u64 h = arg(c, 0);
    Queue *q = queue();
    bool ok = true;
    if (by_pointer(U32(1), arg(c, 2))) { set_err(c, 1159); return 0; }
    gui_lock();
    if (!h) ok = post(q, 0, U32(1), arg(c, 2), arg(c, 3));
    else if (h == 0xffff) {
        for (Win *w = tops; w; w = w->next) post(w->q, w->h, U32(1), arg(c, 2), arg(c, 3));
        u32 l[BAN_WINS]; const int n = ban_on ? ban_list(l, BAN_WINS) : 0;
        for (int i = 0; i < n; i++) if (ban_foreign(l[i])) gui_post(l[i], U32(1), arg(c, 2), arg(c, 3));
    }
    else ok = gui_post(h, U32(1), arg(c, 2), arg(c, 3));
    const bool full = !ok && (!h || win_get(h));
    gui_unlock();
    if (!ok) set_err(c, full ? 1816 : 1400); // hàng đợi đầy: ERROR_NOT_ENOUGH_QUOTA
    return ok;
}
API(user32_PostThreadMessageW) {
    if (U32(0) == self->id) queue();
    bool ok = gui_post_thread(U32(0), U32(1), arg(c, 2), arg(c, 3));
    if (!ok) set_err(c, 1444);
    return ok;
}
API(user32_PostQuitMessage) { Queue *q = queue(); gui_lock(); q->quit = true; q->quit_code = I32(0); q->fresh |= QS_POST_; wake(q); gui_unlock(); return 0; }
static u64 send_timeout(Cpu *c, bool uni) { // (hwnd, msg, wp, lp, cờ, ms, *kết quả)
    u64 h = arg(c, 0), wp = arg(c, 2), lp = arg(c, 3), *out = P(u64, 6), r; u32 msg = U32(1), ms = U32(5);
    Queue *me = queue();
    if (out) *out = 0;
    gui_lock();
    Win *w = win_get(h);
    bool ok = true;
    if (!w && ban_foreign(h)) { gui_unlock(); r = ban_send(h, msg, wp, lp, uni, ms, true, &ok); if (out) *out = r; if (!ok) set_err(c, 1460); return ok; }
    if (!w) { gui_unlock(); if (h != 0xffff) set_err(c, 1400); return h == 0xffff; }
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
    if (!w && ban_foreign(h)) { bool ok; gui_unlock(); const u64 r = ban_send(h, msg, wp, lp, uni, 1e15, callback != 0, &ok); if (ok && callback) gcall(callback, 4, h, (u64)msg, data, r); return ok; }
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
        ban_answer(s, arg(c, 0));
        s->result = arg(c, 0);
        s->done = s->busy = true;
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
// (tên trong mã, tên lớp, cọ nền: COLOR_* + 1). Tên có "vg_" là địa chỉ để chương trình lấy được bằng GetWindowLongPtr rồi gọi lại qua CallWindowProc.
#define CONTROLS(X) X(button, "Button", 16) X(static, "Static", 16) X(edit, "Edit", 6) X(edit, "RichEdit20W", 6) X(edit, "RichEdit20A", 6) X(edit, "RICHEDIT50W", 6) X(edit, "RichEdit", 6) X(listbox, "ListBox", 6) X(listbox, "ComboLBox", 6) X(combo, "ComboBox", 6) \
    X(combo, "ComboBoxEx32", 6) X(scrollbar, "ScrollBar", 16) X(dialog, "#32770", 16) X(menuwin, "#32768", 5) X(mdi, "MDIClient", 13) X(progress, "msctls_progress32", 16) X(trackbar, "msctls_trackbar32", 16) X(statusbar, "msctls_statusbar32", 16) \
    X(updown, "msctls_updown32", 16) X(tab, "SysTabControl32", 16) X(header, "SysHeader32", 16) X(listview, "SysListView32", 6) X(treeview, "SysTreeView32", 6) X(link, "SysLink", 16) X(toolbar, "ToolbarWindow32", 16) X(tooltip, "tooltips_class32", 25) \
    X(plain, "ReBarWindow32", 16) X(plain, "SysPager", 16) X(plain, "SysAnimate32", 16)
#define EACH_PROC(X) X(button) X(static) X(edit) X(listbox) X(combo) X(scrollbar) X(dialog) X(menuwin) X(progress) X(trackbar) X(statusbar) X(updown) X(tab) X(header) X(listview) X(treeview) X(link) X(toolbar) X(tooltip) X(mdi)
#define plain_proc def_proc
#define X(n) static u64 n##_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni); API(user32_vg_##n) { return n##_proc(U32(0), U32(1), arg(c, 2), arg(c, 3), true); }
EACH_PROC(X)
#undef X
API(user32_vg_plain) { return def_proc(U32(0), U32(1), arg(c, 2), arg(c, 3), true); }
// Native USER32 callbacks may be called directly by a subclass, not only
// through CallWindowProc. Expose a callable guest entry for each bitness.
static u64 control_callback(const char *name) {
    u64 at=api_address("user32",name);
    extern u32 wow_stub_named(const char *,const char *,u64);
    return wow_on && at ? wow_stub_named("user32.dll",name,at) : at;
}
static void sys_classes(void) {
    if (class_n) return;
    static const struct { const char *name, *proc; Native fn; int brush; } k[] = {
#define X(n, name, brush) { name, "vg_" #n, n##_proc, brush },
        CONTROLS(X)
#undef X
    };
    for (size_t i = 0; i < sizeof(k) / sizeof(*k); i++) {
        Class *n = calloc(1, sizeof(*n));
        if (!n) die("hết bộ nhớ");
        *n = (Class){ .name = a2wdup(k[i].name), .style = k[i].fn == button_proc || k[i].fn == combo_proc || k[i].fn == scrollbar_proc ? 0x8b : k[i].fn == edit_proc || k[i].fn == static_proc || k[i].fn == listbox_proc ? 0x88 : k[i].fn == dialog_proc ? 0x808 : 8 | 3, .proc = control_callback(k[i].proc), .cursor = STD_CURSOR + (k[i].fn == edit_proc ? 32513 : 32512), .brush = (u64)k[i].brush, .uni = true, .system = true, .native = k[i].fn, .wnd_extra = 32 };
        classes[class_n++] = n;
    }
}
// Nguyên tử lớp không bao giờ có byte thấp bằng 0: GetClassInfo trả nguyên tử ở chỗ của BOOL và Mono chỉ đọc byte thấp
static u64 class_atom(int i) { return 0xc000 + (u64)(i / 255 * 256 + i % 255 + 1); }
static int atom_class(u64 atom) { u32 v = (u32)atom - 0xc000; return atom >= 0xc000 && v & 0xff ? (int)((v >> 8) * 255 + (v & 0xff) - 1) : -1; }
static Class *class_find(u64 name, bool wide, int *at) { // tên hoặc atom; giữ khoá
    int i = -1;
    sys_classes();
    if (name && name < 0x10000) { i = atom_class(name); if (i >= class_n) i = -1; }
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
    if (p && ((ex && *(const u32 *)(const void *)p != 80) || (i32)(u32)t[1] < 0 || (i32)(t[1] >> 32) < 0)) p = NULL;
    Class *old = p && t[7] ? class_find(t[7], wide, NULL) : NULL;
    int i = 0;
    while (i < class_n && classes[i]) i++;
    if (!k || !p || t[7] < 0x10000 || (old && !old->system) || i >= 1024) { gui_unlock(); free(k); set_err(c, old ? 1410 : 87); return 0; }
    *k = (Class){ .name = text_arg(t[7], wide), .style = *(const u32 *)(const void *)(ex ? p + 4 : p), .proc = t[0], .cls_extra = (i32)(u32)t[1], .wnd_extra = (i32)(t[1] >> 32), .inst = t[2], .icon = t[3], .cursor = t[4], .brush = t[5],
                  .menu = t[6], .small = ex ? t[8] : 0, .uni = wide, .extra = calloc(1, (size_t)MAX((i32)(u32)t[1], 0) + 8) };
    classes[i] = k;
    class_n = MAX(class_n, i + 1);
    gui_unlock();
    return class_atom(i);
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
    return k ? class_atom(at) : 0;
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
        case -32: for (int n = 0; n < class_n; n++) if (classes[n] == k) old = class_atom(n); break;
        default: if (i < 0 || i > k->cls_extra - (q ? 8 : 4)) set_err(c, 1413); else old = bytes_at(k->extra, k->cls_extra, i, v, set, q);
    }
    else set_err(c, 1400);
    if (f) { old = *f; if (set) *f = v; }
    gui_unlock();
    return old;
}
API(user32_GetClassLongPtrW) { return class_long(c, false, true); }
API(user32_SetClassLongPtrW) { return class_long(c, true, true); }
API(user32_GetClassLongW) { return (u32)class_long(c, false, false); }
API(user32_SetClassLongW) { return (u32)class_long(c, true, false); }
static u64 class_name(Cpu *c, bool wide) { gui_lock(); Win *w = win_get(arg(c, 0)); BanWin b; u64 r = w && w->cls ? text_give(w->cls->name, arg(c, 1), I32(2), wide) : !w && far_win(arg(c, 0), &b) ? text_give(b.cls, arg(c, 1), I32(2), wide) : 0; gui_unlock(); return r; }
API(user32_GetClassNameA) { return class_name(c, false); }
API(user32_GetClassNameW) { return class_name(c, true); }

// ==== tạo cửa sổ ====
static u64 menu_load(u64 inst, u64 name, bool wide);  // nt_menu.c
static void menu_free(u64 menu);
i32 gui_dpi_now(void);                              // nt_gui.c: ngữ cảnh DPI của luồng
typedef struct { u32 ex, style; u64 cls, title, parent, menu, inst, param; int x, y, cx, cy; bool wide; } Make;
static u32 make_window(const Make *k_, u32 *error) {
    u32 ex = k_->ex, style = k_->style; const u64 cname = k_->cls, title = k_->title, parent = k_->parent, inst = k_->inst, param = k_->param; u64 menu = k_->menu;
    int x = k_->x, y = k_->y, cx = k_->cx, cy = k_->cy, show = 5; const bool wide = k_->wide;
    enum { DEFAULT = (int)0x80000000 }; // CW_USEDEFAULT
    const bool child = (style & (WS_CHILD | WS_POPUP)) == WS_CHILD, message = (u32)parent == (u32)-3;
    Queue *q = queue();
    gui_lock();
    Class *k = class_find(cname, wide, NULL);
    Win *p = message ? NULL : win_get(parent), *w = NULL;
    u32 err = !k ? 1407 : child && !p ? (parent ? 1400 : 1406) : parent && !p && !message && parent != DESKTOP ? 1400 : !(w = win_new()) ? 1158 : 0;
    if (err) { gui_unlock(); *error = err; return 0; }
    if (!child && !(style & WS_POPUP)) style |= WS_CAPTION;
    if (!child) style |= WS_CLIPSIBLINGS;
    ex = edge_ex(style, ex);
    if (cx == DEFAULT) cx = child ? 0 : screen_w * 3 / 4, cy = child ? 0 : screen_h * 3 / 4;
    cx = MIN(MAX(cx, 0), (int)MAXW); cy = MIN(MAX(cy, 0), (int)MAXW);
    if (x == DEFAULT) {
        if (y != DEFAULT && !child) show = y;
        x = y = 0;
        if (!child && !(style & WS_POPUP)) { // giữa màn hình; to quá thì canh cho vùng client khít góc trên trái
            Rect f = frame_of(style, ex, menu != 0);
            x = cx > screen_w ? -f.l : (screen_w - cx) / 2;
            y = cy > screen_h ? -f.t : (screen_h + screen_top - cy) / 2;
            if (ban_on && cx < screen_w && cy < screen_h) { // nhiều chương trình chung màn hình: xếp lệch nhau để còn thấy cửa sổ dưới
                u32 l[BAN_WINS]; BanWin b; int n = 0; const int all = ban_list(l, BAN_WINS);
                for (int i = 0; i < all; i++) n += ban_get(l[i], &b) && b.flags & BAN_SHOWN && (b.style & WS_CAPTION) == WS_CAPTION && !b.owner;
                const int d = (n % 8 - (n ? 4 : 0)) * CAPTION_H; x = MIN(MAX(x + d, 0), screen_w - cx); y = MIN(MAX(y + d, 0), screen_h - cy);
            }
        }
    }
    if (screen_top && !child && (style & WS_CAPTION) == WS_CAPTION && y < screen_top && cy < screen_h) y = screen_top; // thanh tiêu đề không chui xuống dưới thanh menu
    const u32 h = w->h; const u64 cls_menu = !child && !menu ? k->menu : 0, cls_inst = k->inst; const bool cls_uni = k->uni;
    w->cls = k; w->q = q; w->proc = k->proc; w->uni = k->uni; w->style = style & ~(u32)(WS_VISIBLE | WS_MAXIMIZE | WS_MINIMIZE); w->ex = ex & ~(u32)EX_TOPMOST; w->inst = inst; w->icon = k->icon; w->small = k->small;
    if (child) w->id = menu, w->parent = p; else w->menu = menu, w->owner = p ? root_of(p) : NULL;
    w->msgonly = message; w->themed = !child && (style & WS_CAPTION) == WS_CAPTION; w->owe_size = !child && !(style & (WS_POPUP | WS_VISIBLE)); w->dpi = gui_dpi_now();
    w->wr = w->cr = w->normal = (Rect){ x, y, x + cx, y + cy };
    w->extra = calloc(1, (size_t)MAX(k->wnd_extra, 0) + 8);
    link_win(w, ex & EX_TOPMOST ? (u64)-1 : child ? 1 : 0); // con tạo sau nằm dưới con tạo trước
    const bool uni = w->uni;
    gui_unlock();
    if (cls_menu && (menu = menu_load(cls_inst, cls_menu, cls_uni))) w->menu = menu; // menu ghi sẵn trong lớp

    void *t2 = NULL, *n2 = NULL; // chuỗi trong CREATESTRUCT theo bộ mã của WndProc
    if (uni != wide && title) t2 = wide ? (void *)w2adup((const u16 *)title) : (void *)a2wdup((const char *)title);
    if (uni != wide && cname >= 0x10000) n2 = wide ? (void *)w2adup((const u16 *)cname) : (void *)a2wdup((const char *)cname);
    Create cs = { param, inst, menu, parent, cy, cx, y, x, (i32)k_->style, t2 ? (u64)t2 : title, n2 ? (u64)n2 : cname, ex };
    if (sizes_asked(style)) {
        MinMax m = min_max(h);
        cs.cx = MAX(cs.cx, m.min_track.x), cs.cy = MAX(cs.cy, m.min_track.y);
        cs.cx = MAX(MIN(cs.cx, m.max_track.x), 0); cs.cy = MAX(MIN(cs.cy, m.max_track.y), 0);
        gui_lock();
        w->wr.r = w->wr.l + cs.cx; w->wr.b = w->wr.t + cs.cy; w->cr = w->normal = w->wr;
        gui_unlock();
    }
    bool ok = true;
    if (hooked(H_CBT)) { struct { u64 cs, after; } cbt = { (u64)&cs, 0 }; ok = !hook_call(H_CBT, CBT_CREATEWND, h, (u64)&cbt); }
    if (ok) {
        // WM_GETMINMAXINFO và móc CBT chạy trước đó có thể đã thay thủ tục cửa sổ (InitWndProc của Delphi tự thay ở thông điệp đầu tiên): đọc lại
        gui_lock();
        const bool here = win_get(h) == w && !w->dying;
        const u64 nc_proc = here ? w->proc : 0;
        const bool nc_uni = here && w->uni;
        gui_unlock();
        const bool nc = here && call_raw(nc_proc, h, WM_NCCREATE, 0, (u64)&cs, nc_uni) != 0;
        if (nc) nc_calc(h, true);
        // WndProc có thể huỷ cửa sổ hoặc thay thủ tục trong lúc xử lý thông điệp.
        gui_lock();
        bool live = win_get(h) == w && !w->dying;
        const u64 create_proc = live ? w->proc : 0;
        const bool create_uni = live && w->uni;
        gui_unlock();
        ok = nc && live && (i32)call_raw(create_proc, h, WM_CREATE, 0, (u64)&cs, create_uni) != -1;
        if (!ok && live) {
            gui_lock();
            live = win_get(h) == w && !w->dying;
            if (live) w->dying = true;
            gui_unlock();
            if (live) destroy_tree(h, nc);
        }
    }
    free(t2); free(n2);
    gui_lock();
    if (win_get(h) != w || w->dying) ok = false;
    else if (!ok) unlink_win(w), free_win(w);
    u64 size = ok ? size_lp(w) : 0, at = ok ? pack(w->cr.l, w->cr.t) : 0;
    u32 ph = ok && child && !(ex & EX_NOPARENTNOTIFY) ? w->parent->h : 0;
    if (ok) win_gen++;
    ban_sync();
    gui_unlock();
    if (!ok) { *error = 1400; return 0; }
    if (opt_on(OPT_API_ERRORS))
        api_stage(message ? QA_MSG_CREATED : child ? QA_CHILD_CREATED : QA_TOP_CREATED);
    if (!w->owe_size) { // cửa sổ chồng tạo ẩn: gửi lúc ShowWindow lần đầu
        send(h, WM_SIZE, 0, size);
        send(h, WM_MOVE, 0, at);
    }
    if (ph) send(ph, WM_PARENTNOTIFY, WM_CREATE | (menu & 0xffff) << 16, h);
    if (style & WS_VISIBLE) show_window(h, style & WS_MAXIMIZE ? 3 : style & WS_MINIMIZE ? 2 : child ? 8 : show);
    gui_lock();
    ok = win_get(h) == w;
    gui_unlock();
    return ok ? h : 0;
}
static u32 mdi_window(const Make *k, u32 *error); // nt_mdi.inc
struct Mdi; static struct Mdi *mdi_of(u32 h);
static u64 create_window(Cpu *c, bool wide) {
    const Make m = { .ex = U32(0), .cls = arg(c, 1), .title = arg(c, 2), .style = U32(3), .x = I32(4), .y = I32(5), .cx = I32(6), .cy = I32(7), .parent = arg(c, 8), .menu = arg(c, 9), .inst = arg(c, 10), .param = arg(c, 11), .wide = wide };
    gui_lock(); const Win *up = m.ex & 0x40 ? win_get(m.parent) : NULL; const bool mdi = up && mdi_of(up->h); gui_unlock();
    u32 err = 0; const u32 h = mdi ? mdi_window(&m, &err) : make_window(&m, &err);
    if (!h) set_err(c, err ? err : 1400);
    return h;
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
    BanWin b;
    if (!mine) { set_err(c, w || far_win(h, &b) ? 5 : 1400); return 0; }
    return destroy_window(h);
}
extern void clip_thread_exit(Thread *t);
void gui_thread_exit(Thread *t) {
    if (t) clip_thread_exit(t);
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
    for (int i = 0; i < H_KINDS; i++) for (Hook *k = hooks[i]; k; k = k->next) if (k->q == q) k->dead = true;
    for (u32 i = 0; i < win_n; i++) if (wins[i]->h && wins[i]->q == q) unlink_win(wins[i]), free_win(wins[i]); // cửa sổ đang huỷ dở khi luồng tắt
    for (Queue **p = &queues; *p; p = &(*p)->next) if (*p == q) { *p = q->next; break; }
    for (Sent *s = q->sent, *n; s; s = n) { n = s->next; s->done = true; ban_answer(s, 0); if (s->from && !s->lost && !s->nowait) wake(s->from); else sent_free(s); }
    for (Sent *s = q->cur, *n; s; s = n) { n = s->up; const bool wait = s->from && !s->lost && !s->nowait; ban_answer(s, 0); s->done = true; s->busy = false; if (wait) wake(s->from); else sent_free(s); } // luồng tắt ngay trong hàm cửa sổ
    for (Queue *o = queues; o; o = o->next) {
        for (Sent *s = o->sent; s; s = s->next) if (s->from == q) s->from = NULL, s->lost = true, s->callback = 0;
        for (Sent *s = o->cur; s; s = s->up) if (s->from == q) s->from = NULL, s->lost = true, s->callback = 0;
    }
    hotkeys_drop(0, q);
    t->gui = NULL;
    gui_unlock();
    free(q->posted.m); free(q->input.m);
    pthread_cond_destroy(&q->cv);
    if (q->event) kcall("CloseHandle", 1, q->event);
    free(q);
}

// ==== hỏi và đổi cửa sổ ====
static bool win_known(u32 h) { BanWin b; gui_lock(); const bool ok = win_get(h) || far_win(h, &b); gui_unlock(); return ok; }
API(user32_ShowWindow) { if (!win_known(U32(0))) { set_err(c, 1400); return 0; } return show_window(U32(0), I32(1)) ? 24 : 0; } // Windows 11 trả 24, không phải 1, khi cửa sổ vốn đang hiện
API(user32_ShowWindowAsync) { if (!win_known(U32(0))) { set_err(c, 1400); return 0; } show_window(U32(0), I32(1)); return 1; }
API(user32_CloseWindow) { show_window(U32(0), 6); return 1; }
API(user32_OpenIcon) { show_window(U32(0), 9); return 1; }
API(user32_UpdateWindow) { update_now(U32(0)); if (pend.big) present(); return 1; }
static u64 z_arg(u64 v) { i32 k = (i32)(u32)v; return k < 0 && k >= -2 ? (u64)(i64)k : v; } // HWND_TOPMOST có khi chỉ truyền 32 bit thấp
static u64 pos_result(Cpu *c, bool ok) { if (!ok) set_err(c, 1400); return ok; }
API(user32_SetWindowPos) { return pos_result(c, set_pos(U32(0), z_arg(arg(c, 1)), I32(2), I32(3), I32(4), I32(5), U32(6))); }
API(user32_MoveWindow) { return pos_result(c, set_pos(U32(0), 0, I32(1), I32(2), I32(3), I32(4), NOZORDER | NOACTIVATE | (U32(5) ? 0 : NOREDRAW))); }
API(user32_DeferWindowPos) { u64 h = arg(c, 0); set_pos(U32(1), z_arg(arg(c, 2)), I32(3), I32(4), I32(5), I32(6), U32(7)); return h; }
API(user32_BringWindowToTop) { return pos_result(c, set_pos(U32(0), 0, 0, 0, 0, 0, NOSIZE | NOMOVE)); }
API(user32_SetForegroundWindow) { u32 h = U32(0); BanWin b; queue(); if (!win_get(h) && !far_win(h, &b)) return 0; activate(h, false); return 1; }
API(user32_SetActiveWindow) { u32 h = U32(0); Win *o = active; u32 old = o ? o->h : 0; activate(h, false); return old; }
API(user32_GetForegroundWindow) { queue(); if (ban_on) return ban_active(); gui_lock(); u64 h = active ? active->h : 0; gui_unlock(); return h; }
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
API(user32_IsWindow) { gui_lock(); BanWin b; bool ok = win_get(arg(c, 0)) || (u32)arg(c, 0) == DESKTOP || far_win(arg(c, 0), &b); gui_unlock(); return ok; }
#define WINGET(name, expr) API(user32_##name) { gui_lock(); Win *w = win_get(arg(c, 0)); u64 r = w ? (u64)(expr) : 0; if (!w) set_err(c, 1400); gui_unlock(); return r; }
// như trên, và biết cả cửa sổ của tiến trình khác (b)
#define WINGET2(name, expr, there) API(user32_##name) { gui_lock(); Win *w = win_get(arg(c, 0)); BanWin b; const bool far = !w && far_win(arg(c, 0), &b); u64 r = w ? (u64)(expr) : far ? (u64)(there) : 0; if (!w && !far) set_err(c, 1400); gui_unlock(); return r; }
WINGET2(IsWindowVisible, vis_style(w), (b.style & WS_VISIBLE) != 0)
WINGET2(IsWindowEnabled, !(w->style & WS_DISABLED), !(b.style & WS_DISABLED))
WINGET2(IsWindowUnicode, w->uni, (b.flags & BAN_UNI) != 0)
WINGET2(IsIconic, (w->style & WS_MINIMIZE) != 0, (b.style & WS_MINIMIZE) != 0)
WINGET2(IsZoomed, (w->style & WS_MAXIMIZE) != 0, (b.style & WS_MAXIMIZE) != 0)
WINGET2(GetParent, w->parent ? w->parent->h : w->owner && w->style & WS_POPUP ? w->owner->h : 0, b.style & WS_POPUP ? b.owner : 0)
WINGET(GetDlgCtrlID, (u32)w->id)
WINGET(GetMenu, w->menu)
WINGET(GetLastActivePopup, top_popup(w) ? top_popup(w)->h : w->h)
WINGET(GetTopWindow, w->child ? w->child->h : 0)
API(user32_IsChild) { gui_lock(); Win *p = win_get(arg(c, 0)), *w = win_get(arg(c, 1)); bool r = false; if (!w || !p) set_err(c, 1400); else for (w = w->parent; w; w = w->parent) r |= w == p; gui_unlock(); return r; }
API(user32_GetAncestor) {
    gui_lock();
    Win *w = win_get(arg(c, 0)); u64 r = 0; u32 k = U32(1);
    BanWin b;
    if (!w && far_win(arg(c, 0), &b)) { r = k == 1 ? DESKTOP : b.h; while (k == 3 && b.owner) { r = b.owner; if (!far_win(b.owner, &b)) break; } }
    if (w && k == 1) r = w->parent ? w->parent->h : DESKTOP;
    else if (w) { w = root_of(w); while (k == 3 && w->owner) w = root_of(w->owner); r = w->h; }
    gui_unlock();
    return r;
}
static u64 ban_window(u64 h, u32 k) { // GetWindow ở cấp cao nhất, qua mọi tiến trình
    u32 l[BAN_WINS]; BanWin b; const int n = ban_list(l, BAN_WINS); int at = -1;
    if (k == 4) return far_win(h, &b) ? b.owner : 0;
    if ((u32)h == DESKTOP) return k == 5 && n ? l[0] : 0;
    for (int i = 0; i < n; i++) if (l[i] == (u32)h) at = i;
    return at < 0 ? 0 : k == 0 ? l[0] : k == 1 ? l[n - 1] : k == 2 && at + 1 < n ? l[at + 1] : k == 3 && at ? l[at - 1] : 0;
}
API(user32_GetWindow) {
    if (ban_on) { gui_lock(); ban_sync(); const Win *t = win_get(arg(c, 0)); const u32 way = U32(1); gui_unlock(); if (t ? !t->parent && way < 4 : true) return ban_window(arg(c, 0), way); }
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
API(user32_GetWindowThreadProcessId) { BanWin b; if (far_win(arg(c, 0), &b)) { if (P(u32, 1)) *P(u32, 1) = b.pid; return b.tid; } gui_lock(); Win *w = win_get(arg(c, 0)); u32 tid = w ? w->q->tid : 0, *pid = P(u32, 1); gui_unlock(); if (pid) *pid = tid ? *(u32 *)(void *)(self->teb + TEB_PID) : 0; return tid; }
API(user32_SetParent) {
    if (ban_foreign(arg(c,0))) {
        u32 old=0;
        gui_lock();
        ban_sync();
        bool bound=ban_bind_visual(U32(0),U32(1),&old);
        gui_unlock();
        history_graphics(bound ? "parent_bound" : "parent_unbound",U32(0));
        if (bound) return old ? old : DESKTOP;
    }
    if (ban_foreign(arg(c,1))) history_graphics("parent_remote_target",U32(1));
    gui_lock();
    Win *w = win_get(arg(c, 0)), *p = win_get(arg(c, 1));
    u64 old = 0;
    bool loop = false;
    for (Win *a = p; a; a = a->parent) loop |= a == w;
    if (w && !loop) {
        old = w->parent ? w->parent->h : DESKTOP;
        if (w->parent!=p || w->owner) {
            if (w->pub) { ban_reparent(w->h); free(w->pub); w->pub = NULL; }
            unlink_win(w); w->parent = p; w->owner = NULL; link_win(w, 0);
            surf_unref(w->surf); w->surf = NULL; changed();
            if (w->style & WS_VISIBLE) invalidate_all(w);
            ban_sync();
        }
    }
    gui_unlock();
    return old;
}
static bool enable_window(u32 h, bool on) {
    bool was = false, held = false;
    if (!on) send(h, WM_CANCELMODE, 0, 0);
    gui_lock();
    Win *w = win_get(h);
    if (w) { was = w->style & WS_DISABLED; w->style = on ? w->style & ~(u32)WS_DISABLED : w->style | WS_DISABLED; held = !on && focus == w; ban_sync(); }
    gui_unlock();
    if (held) set_focus(0);
    if (w && was == on) send(h, WM_ENABLE, on, 0);
    return was;
}
API(user32_EnableWindow) { return enable_window(U32(0), U32(1)); }
static u64 win_long(Cpu *c, bool set, bool q, bool uni) {
    u32 h = U32(0); int i = I32(1); u64 v = arg(c, 2), old = 0;
    struct { u32 old, now; } st = { 0, (u32)v };
    const bool style = i == -16 || i == -20;
    gui_lock();
    Win *w = win_get(h);
    if (w && style) st.old = i == -16 ? w->style : w->ex;
    gui_unlock();
    BanWin b;
    if (!w && !set && far_win(h, &b)) return i == -16 ? b.style : i == -20 ? b.ex : i == -8 ? b.owner : 0;
    if (!w) { set_err(c, ban_foreign(h) ? 5 : 1400); return 0; }
    if (set && style) { send(h, WM_STYLECHANGING, (i64)i, &st); v = st.now; }
    gui_lock();
    if (!(w = win_get(h))) { gui_unlock(); return 0; }
    switch (i) {
    case -4: old = w->proc; if (set) w->proc = v, w->uni = uni; break;
    case -6: old = w->inst; if (set) w->inst = v; break;
    case -8: old = w->parent ? w->parent->h : w->owner ? w->owner->h : 0; if (set && !w->parent) { Win *o = win_get(v); w->owner = o && root_of(o) != w ? root_of(o) : NULL; } break;
    case -12: old = w->id; if (set) w->id = v; break;
    case -16: old = w->style; if (set) { if (!w->parent) v |= WS_CLIPSIBLINGS; w->ex = edge_ex((u32)v, w->ex); bool flip = (w->style ^ (u32)v) & WS_VISIBLE; w->style = (u32)v; win_gen++; if (flip) { changed(); if (v & WS_VISIBLE) invalidate_all(w); } } break;
    case -20: old = w->ex; if (set) { w->ex = edge_ex(w->style, (u32)v); if (!(v & EX_LAYERED)) w->layered = false; win_gen++; } break;
    case -21: old = w->user; if (set) w->user = v; break;
    default:
        if (!w->cls || i < 0 || i > (int)w->cls->wnd_extra - (q ? 8 : 4)) set_err(c, 1413);
        else old = bytes_at(w->extra, w->cls->wnd_extra, i, v, set, q);
    }
    if (set) ban_sync();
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

static u64 set_text(Cpu *c, bool uni) { if (!win_known(U32(0))) { set_err(c, 1400); return 1; } return pos_result(c, gui_send(arg(c, 0), WM_SETTEXT, 0, arg(c, 1), uni) != 0); }
API(user32_SetWindowTextA) { return set_text(c, false); }
API(user32_SetWindowTextW) { return set_text(c, true); }
static u64 get_text(Cpu *c, bool uni) { u64 out = arg(c, 1); int cap = I32(2); if (!out || cap <= 0) return 0; memset((void *)out, 0, uni ? 2 : 1); BanWin b; if (far_win(arg(c, 0), &b)) return text_give(b.title, out, cap, uni); if (!win_known(U32(0))) { set_err(c, 1400); return 0; } return (u32)gui_send(arg(c, 0), WM_GETTEXT, (u64)cap, out, uni); }
API(user32_GetWindowTextA) { return get_text(c, false); }
API(user32_GetWindowTextW) { return get_text(c, true); }
API(user32_InternalGetWindowText) { gui_lock(); Win *w = win_get(arg(c, 0)); u64 r = w ? text_give(w->title, arg(c, 1), I32(2), true) : 0; gui_unlock(); return r; }
API(user32_GetWindowTextLengthW) { BanWin b; if (far_win(arg(c, 0), &b)) return wlen(b.title); return (u32)gui_send(arg(c, 0), WM_GETTEXTLENGTH, 0, 0, true); }

static u64 get_rect(Cpu *c, bool client) {
    Rect *o = P(Rect, 1), r = { 0 };
    screen_init();
    gui_lock();
    Win *w = win_get(arg(c, 0));
    bool ok = w || (u32)arg(c, 0) == DESKTOP;
    BanWin b;
    if (!ok && far_win(arg(c, 0), &b)) { ok = true; r = client ? (Rect){ 0, 0, width(b.cr), height(b.cr) } : b.wr; }
    else if (ok) r = !w ? screen_box() : client ? client_box(w) : screen_rect(w);
    gui_unlock();
    if (!ok || !o) { set_err(c, 1400); return 0; }
    *o = r;
    return 1;
}
API(user32_GetClientRect) { return get_rect(c, true); }
API(user32_GetWindowRect) { return get_rect(c, false); }
static u64 adjust(Rect *r, u32 style, bool menu, u32 ex) { if (!r) return 0; Rect f = frame_of(style, ex, menu); *r = (Rect){ r->l - f.l, r->t - f.t, r->r + f.r, r->b + f.b }; return 1; }
API(user32_AdjustWindowRectExForDpi) { Rect *r = P(Rect, 0); if (!r) { set_err(c, 998); return 0; } const Rect f = frame_dpi(U32(1), U32(3), U32(2), (int)MAX(U32(4), 48u)); *r = (Rect){ r->l - f.l, r->t - f.t, r->r + f.r, r->b + f.b }; return 1; }
API(user32_AdjustWindowRect) { return adjust(P(Rect, 0), U32(1), U32(2), 0); }
API(user32_AdjustWindowRectEx) { return adjust(P(Rect, 0), U32(1), U32(2), U32(3)); }
static Pt org_of(u64 h) { BanWin b; return far_win(h, &b) ? (Pt){ b.cr.l, b.cr.t } : client_org(win_get(h)); }
static u64 map_points(u64 from, u64 to, Pt *p, u32 n) {
    gui_lock();
    Pt a = org_of(from), b = org_of(to);
    gui_unlock();
    for (u32 i = 0; i < n; i++) p[i].x += a.x - b.x, p[i].y += a.y - b.y;
    return pack(a.x - b.x, a.y - b.y);
}
API(user32_ClientToScreen) { map_points(arg(c, 0), 0, P(Pt, 1), 1); return 1; }
API(user32_ScreenToClient) { map_points(0, arg(c, 0), P(Pt, 1), 1); return 1; }
API(user32_MapWindowPoints) { return map_points(arg(c, 0), arg(c, 1), P(Pt, 2), U32(3)); }
API(user32_WindowFromPoint) { Pt p = { (i32)U32(0), (i32)(arg(c, 0) >> 32) }; if (ban_on) { const u32 t = ban_at(p.x, p.y); if (!t || ban_foreign(t)) return t; } gui_lock(); Win *w = at_point(tops, p.x, p.y, false); u64 h = w ? w->h : 0; gui_unlock(); return h; }
static u64 child_at(Cpu *c, u32 skip) {
    Pt p = { (i32)U32(1), (i32)(arg(c, 1) >> 32) };
    gui_lock();
    Win *w = win_get(arg(c, 0)); u64 r = 0;
    if (w && rect_has(client_box(w), p.x, p.y)) {
        Win *k = w->child;
        while (k && (!rect_has(k->wr, p.x, p.y) || (skip & 1 && !(k->style & WS_VISIBLE)) || (skip & 2 && k->style & WS_DISABLED) || (skip & 4 && k->ex & 0x20))) k = k->next; // CWP_SKIPINVISIBLE, SKIPDISABLED, SKIPTRANSPARENT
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
    if (w && p) *p = (Placement){ 44, w->to_max ? 2 : 0, w->style & WS_MINIMIZE ? 2 : w->style & WS_MAXIMIZE ? 3 : 1, { -1, -1 }, { -1, -1 }, w->style & (WS_MINIMIZE | WS_MAXIMIZE) ? w->normal : w->wr };
    gui_unlock();
    return w && p;
}
API(user32_SetWindowPlacement) {
    if (!P(Placement, 1) || P(Placement, 1)->length != 44) { set_err(c, 87); return 0; }
    const Placement p = *P(Placement, 1); u32 h = U32(0);
    gui_lock();
    Win *w = win_get(h);
    bool big = w && w->style & (WS_MAXIMIZE | WS_MINIMIZE);
    if (w) { w->normal = p.normal; if (p.flags & 2) w->to_max = true; }
    gui_unlock();
    if (!w) { set_err(c, 1400); return 0; }
    if (!big) set_pos(h, 0, p.normal.l, p.normal.t, width(p.normal), height(p.normal), NOZORDER | NOACTIVATE);
    show_window(h, (int)p.show);
    return 1;
}
static u64 ban_find(u64 after, u64 cls, const u16 *t, bool wide) { // cấp cao nhất, qua mọi tiến trình
    u32 l[BAN_WINS]; BanWin b; u64 r = 0; u16 *k = NULL; bool open = !after;
    gui_lock(); ban_sync();
    if (cls >= 0x10000) k = text_arg(cls, wide); else if (cls) { const Class *a = class_find(cls, wide, NULL); if (a) k = wdup(a->name); }
    gui_unlock();
    const int n = ban_list(l, BAN_WINS);
    for (int i = 0; i < n && !r && (!cls || k); i++) {
        if (open && ban_get(l[i], &b) && !(b.flags & BAN_MSG) && (!cls || wsame(b.cls, k)) && (!t || wsame(b.title, t))) r = l[i];
        open |= l[i] == (u32)after;
    }
    free(k);
    return r;
}
static u64 find_window(u64 parent, u64 after, u64 cls, u64 title, bool wide) {
    u16 *t = text_arg(title, wide);
    queue();
    if (ban_on && (!parent || (u32)parent == DESKTOP)) { const u64 r = ban_find(after, cls, t, wide); free(t); return r; }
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
    queue(); gui_lock();
    Win *w = win_get(parent);
    int n = 0; BanWin b;
    if (!w && ban_on) { ban_sync(); u32 all[BAN_WINS]; const int k = ban_list(all, BAN_WINS); for (int i = 0; i < k; i++) if (ban_get(all[i], &b) && !(b.flags & BAN_MSG) && (!tid || b.tid == tid)) l[n++] = all[i]; }
    else n = collect(w ? w->child : tops, l, 0, w != NULL, tid);
    gui_unlock();
    u64 ok = 1;
    for (int i = 0; i < n && ok; i++) if (win_get(l[i]) || far_win(l[i], &b)) ok = (u32)gcall(proc, 2, (u64)l[i], lp);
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
    Win *w = win_get(arg(c, 0)); const u32 f = U32(3); const u32 e = !w ? 1400 : !(w->ex & EX_LAYERED) ? 87 : 0;
    if (!e) { w->keyed = f & 1; w->key = rgb_pix(U32(1) & 0xffffff); w->alpha = f & 2 ? (u8)arg(c, 2) : 255; w->per_pixel = false; w->layered = true; changed(); }
    gui_unlock();
    if (e) set_err(c, e);
    return !e;
}
API(user32_GetLayeredWindowAttributes) {
    gui_lock();
    Win *w = win_get(arg(c, 0)); const bool ok = w && w->layered;
    if (ok) { if (P(u32, 1)) *P(u32, 1) = rgb_pix(w->key); if (P(u8, 2)) *P(u8, 2) = w->alpha; if (P(u32, 3)) *P(u32, 3) = (u32)w->keyed | 2; }
    gui_unlock();
    if (!w) set_err(c, 1400);
    return ok;
}
API(user32_SetWindowDisplayAffinity) { // WDA_*: engine không cho ai chụp màn hình, nên chỉ nhớ
    const u32 v = U32(1); gui_lock(); Win *w = win_get(arg(c, 0)); const u32 e = !w ? 1400 : v != 0 && v != 1 && v != 0x11 ? 87 : 0; if (!e) w->affinity = v; gui_unlock();
    if (e) set_err(c, e);
    return !e;
}
API(user32_GetWindowDisplayAffinity) { gui_lock(); const Win *w = win_get(arg(c, 0)); u32 *o = P(u32, 1); if (w && o) *o = w->affinity; gui_unlock(); if (!w) set_err(c, 1400); return w && o; }
API(user32_GetTitleBarInfo) { // TITLEBARINFO: cỡ, khung tiêu đề, trạng thái của sáu phần
    u32 *o = P(u32, 1); if (!o || o[0] != 44) { set_err(c, 87); return 0; }
    gui_lock();
    const Win *w = win_get(arg(c, 0));
    if (w) {
        const bool cap = (w->style & WS_CAPTION) == WS_CAPTION, sys = cap && w->style & WS_SYSMENU; const Rect s = screen_rect(w), f = frame_of(w->style, w->ex, false); enum { GONE = 0x8000, OFF = 1, FOCUSABLE = 0x100000 };
        const u32 v[6] = { FOCUSABLE | (cap ? 0 : GONE), GONE, !sys || !(w->style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) ? GONE : w->style & WS_MINIMIZEBOX ? 0 : OFF, !sys || !(w->style & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) ? GONE : w->style & WS_MAXIMIZEBOX ? 0 : OFF, sys && w->ex & 0x400 ? 0 : GONE, sys ? 0 : GONE };
        const Rect r = cap ? (Rect){ s.l + f.l, s.t + f.t - CAPTION_H, s.r - f.r, s.t + f.t } : (Rect){ 0 };
        memcpy(o + 1, &r, 16); memcpy(o + 5, v, 24);
    }
    gui_unlock();
    if (!w) set_err(c, 1400);
    return w != NULL;
}
u32 gui_window_dpi(u64 h, i32 *context);             // nt_gui.c: 0 nếu không có cửa sổ này
u32 gui_window_dpi(u64 h, i32 *context) { gui_lock(); const Win *w = win_get(h); const i32 v = w ? w->dpi : 0; gui_unlock(); if (context) *context = v; return v ? 96 : 0; }
API(user32_UpdateLayeredWindow) { // (hwnd, dcDst, *vị trí, *cỡ, dcSrc, *gốc nguồn, key, *BLENDFUNCTION, cờ)
    u32 h = U32(0), key = U32(6), f = U32(8); const Pt *at = P(Pt, 2), *size = P(Pt, 3), *src = P(Pt, 5); const u8 *blend = P(u8, 7); u64 sdc = arg(c, 4);
    if (at || size) set_pos(h, 0, at ? at->x : 0, at ? at->y : 0, size ? size->x : 0, size ? size->y : 0, NOZORDER | NOACTIVATE | NOREDRAW | (at ? 0 : NOMOVE) | (size ? 0 : NOSIZE));
    gui_lock();
    Win *w = win_get(h);
    if (w && has_surf(w)) {
        Surf *t = NULL; Pt o = { 0, 0 };
        w->per_pixel = f & 2 && blend && blend[3] & 1; w->alpha = f & 2 && blend ? blend[2] : 255; w->keyed = f & 1; w->key = rgb_pix(key & 0xffffff);
        w->update.n = 0; w->nc_dirty = false; w->first_draw = 0; w->fresh = true;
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
    else { BanWin remote; if (far_win(h, &remote)) dc = gdi_window_dc(h, whole, NULL); }
    gui_unlock();
    return dc;
}
static void close_dc(u64 dc) {
    if (dc && lent.used == dc) { lent.used = 0; return; }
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
API(user32_WindowFromDC) { return gdi_window_from_dc(arg(c, 0), DESKTOP); }

static u64 begin_paint(u32 h, Paint *p) {
    if (p && lent.dc && lent.h == h) { // DC của người gọi: vẽ cả vùng client, vùng chờ vẽ của cửa sổ giữ nguyên
        const u64 dc = lent.used = lent.dc; lent.dc = 0;
        gui_lock(); const Win *w = win_get(h); *p = (Paint){ .dc = dc, .r = w ? client_box(w) : (Rect){ 0 } }; gui_unlock();
        return dc;
    }
    gui_lock();
    Win *w = win_get(h);
    if (!w || !p) { gui_unlock(); return 0; }
    rgn_and_rect(&w->update, client_box(w));
    const Rect r = rgn_box(&w->update);
    const bool erase = w->erase && pending(w), frame = w->nc_dirty;
    Rgn clip = w->update;
    w->update = (Rgn){ 0 }; w->erase = w->nc_dirty = false; w->painted = present_no;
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
    if (r) rgn_sub_rect(&w->update, *r); else w->update.n = 0;
    if (!w->update.n) w->erase = false;
}
API(user32_InvalidateRect) {
    gui_lock();
    Win *w = win_get(arg(c, 0));
    if (w && vis_style(w)) invalidate(w, P(Rect, 1), U32(2), true);
    if (!arg(c, 0)) for (Win *t = tops; t; t = t->next) if (t->style & WS_VISIBLE) invalidate_all(t);
    gui_unlock();
    if (!w && arg(c, 0)) set_err(c, 1400); // Windows vẫn trả 1
    return 1;
}
API(user32_ValidateRect) { gui_lock(); Win *w = win_get(arg(c, 0)); if (w) validate(w, P(Rect, 1)); gui_unlock(); return w != NULL; }
API(user32_InvalidateRgn) {
    gui_lock();
    Win *w = win_get(arg(c, 0)); Rgn g = { 0 };
    if (w && vis_style(w)) { if (arg(c, 1) && gdi_rgn_copy(arg(c, 1), &g)) for (int i = 0; i < g.n; i++) invalidate(w, &g.r[i], U32(2), true); else invalidate(w, NULL, U32(2), true); }
    rgn_free(&g);
    gui_unlock();
    return 1;
}
API(user32_ValidateRgn) { gui_lock(); Win *w = win_get(arg(c, 0)); Rgn g = { 0 }; if (w) { if (arg(c, 1) && gdi_rgn_copy(arg(c, 1), &g)) { rgn_sub(&w->update, &g); if (!w->update.n) w->erase = false; } else validate(w, NULL); } rgn_free(&g); gui_unlock(); return w != NULL; }
static Win *find_erase(Win *w) { for (Win *c; w; w = w->next) { if (!(w->style & WS_VISIBLE) || w->style & WS_MINIMIZE || w->dying || w->frozen) continue; if (w->erase && pending(w)) return w; if ((c = find_erase(w->child))) return c; } return NULL; }
static void erase_now(u32 h) { // RDW_ERASENOW: khung và nền ngay bây giờ, WM_PAINT để sau
    gui_lock();
    Win *w = win_get(h); const bool go = w && shown(w) && pending(w) && !w->frozen, erase = go && w->erase, frame = go && w->nc_dirty; Rgn clip = { 0 };
    if (go) { rgn_and_rect(&w->update, client_box(w)); rgn_copy(&clip, &w->update); w->erase = w->nc_dirty = false; }
    gui_unlock();
    if (frame) send(h, WM_NCPAINT, 1, 0);
    if (erase) {
        const u64 dc = gdi_window_dc(h, false, NULL);
        gdi_paint_clip(dc, &clip);
        const bool done = send(h, WM_ERASEBKGND, dc, 0) != 0;
        gdi_free_dc(dc);
        gui_lock(); if (!done && (w = win_get(h))) w->erase = true; gui_unlock();
    }
    rgn_free(&clip);
}
API(user32_RedrawWindow) { // (hwnd, *rect, rgn, cờ RDW_*)
    enum { INVALIDATE = 1, ERASE = 4, VALIDATE = 8, NOERASE = 0x20, NOCHILDREN = 0x40, ALLCHILDREN = 0x80, UPDATENOW = 0x100, ERASENOW = 0x200, FRAME = 0x400 };
    u32 h = U32(0), f = U32(3);
    gui_lock();
    Win *w = win_get(h);
    if (w && f & INVALIDATE && vis_style(w)) {
        Rgn g = { 0 };
        if (!P(Rect, 1) && arg(c, 2) && gdi_rgn_copy(arg(c, 2), &g)) for (int i = 0; i < g.n; i++) invalidate(w, &g.r[i], f & ERASE, !(f & NOCHILDREN)); else invalidate(w, P(Rect, 1), f & ERASE, !(f & NOCHILDREN));
        rgn_free(&g);
        if (f & FRAME) w->nc_dirty = true;
        if (f & ALLCHILDREN) for (Win *k = w->child; k; k = k->next) if (k->style & WS_VISIBLE) invalidate_all(k);
    }
    if (w && f & VALIDATE) validate(w, P(Rect, 1));
    if (w && f & NOERASE) w->erase = false;
    gui_unlock();
    if (w && f & ERASENOW && !(f & UPDATENOW)) { erase_now(h); for (int i = 0; i < 256 && !(f & NOCHILDREN); i++) { gui_lock(); w = win_get(h); Win *k = w ? find_erase(w->child) : NULL; const u32 kh = k ? k->h : 0; gui_unlock(); if (!kh) break; erase_now(kh); } }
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
API(user32_GetUpdateRect) { gui_lock(); Win *w = win_get(arg(c, 0)); const bool any = w && pending(w); if (P(Rect, 1)) *P(Rect, 1) = any ? rgn_box(&w->update) : (Rect){ 0 }; gui_unlock(); return any; }
API(user32_GetUpdateRgn) { gui_lock(); Win *w = win_get(arg(c, 0)); const int n = w ? w->update.n : 0; gdi_rgn_put(arg(c, 1), w ? &w->update : &(Rgn){ 0 }); gui_unlock(); return n == 0 ? 1 : n == 1 ? 2 : 3; }
API(user32_ExcludeUpdateRgn) { gui_lock(); Win *w = win_get(arg(c, 1)); Rgn g = { 0 }; if (w && pending(w)) { rgn_copy(&g, &w->update); gdi_clip_out(arg(c, 0), &g); } rgn_free(&g); gui_unlock(); return 2; }
// Dời điểm ảnh thật trong mặt ảnh, chỉ phần lộ ra mới phải vẽ lại.
static int scroll_window(u32 h, int dx, int dy, const Rect *area, const Rect *clip, u64 rgn, Rect *box, u32 fl) { // fl: 1 kéo cả con, 2 vô hiệu phần lộ, 4 xoá nền
    gui_lock();
    Win *w = win_get(h);
    if (!w) { gui_unlock(); return 0; }
    const Rect all = client_box(w), from = area ? rect_and(*area, all) : all; const Rect lim = clip ? rect_and(*clip, all) : area ? all : all; const Rect zone = rect_and(rect_or(from, rect_move(from, dx, dy)), lim);
    Surf *t = NULL; Pt o, size; Rgn vis = { 0 }, bad = { 0 }, ok = { 0 }, pend_part = { 0 };
    rgn_set(&bad, zone); // mọi thứ trong vùng cuộn, trừ phần chép được
    const bool kids = fl & 1;
    if ((dx || dy) && win_target(h, false, &t, &o, &size, &vis)) {
        rgn_offset(&vis, -o.x, -o.y);
        if (kids) { // con đi theo thì coi như một mặt liền
            const u32 keep = w->style; w->style &= ~(u32)WS_CLIPCHILDREN; Rgn v2 = { 0 };
            if (win_target(h, false, &t, &o, &size, &v2)) { rgn_offset(&v2, -o.x, -o.y); rgn_free(&vis); vis = v2; } else rgn_free(&v2);
            w->style = keep;
        }
        rgn_copy(&ok, &vis); rgn_and_rect(&ok, from); rgn_sub(&ok, &w->update); // nguồn thấy được và đang đúng
        rgn_offset(&ok, dx, dy); rgn_and(&ok, &vis); rgn_and_rect(&ok, lim);
        const Rect b = rgn_box(&ok); const int n = width(b), rows = height(b);
        if (ok.n && t->fmt == F32) { // chép qua một mặt tạm để thứ tự các ô không quan trọng
            Surf *tmp = surf_new(n, rows);
            if (tmp) {
                for (int y = 0; y < rows; y++) { const int Y = b.t + y - dy + o.y, X = b.l - dx + o.x, l = MAX(X, 0), r = MIN(X + n, t->w); if (Y >= 0 && Y < t->h && l < r) memcpy(tmp->top + (ptrdiff_t)y * tmp->pitch + (ptrdiff_t)(l - X) * 4, t->top + (ptrdiff_t)Y * t->pitch + (ptrdiff_t)l * 4, (size_t)(r - l) * 4); }
                for (int i = 0; i < ok.n; i++) for (int y = ok.r[i].t; y < ok.r[i].b; y++) memcpy(t->top + (ptrdiff_t)(y + o.y) * t->pitch + (ptrdiff_t)(ok.r[i].l + o.x) * 4, tmp->top + (ptrdiff_t)(y - b.t) * tmp->pitch + (ptrdiff_t)(ok.r[i].l - b.l) * 4, (size_t)width(ok.r[i]) * 4);
                surf_unref(tmp);
            } else ok.n = 0;
            win_drawn(h, 0, (i64)n * rows, false);
        } else ok.n = 0;
        rgn_sub(&bad, &ok);
        rgn_copy(&pend_part, &w->update); rgn_and_rect(&pend_part, zone); rgn_sub_rect(&w->update, zone); // phần đang chờ vẽ đã nằm trong bad
    }
    if (kids) for (Win *k = w->child; k; k = k->next) if (!area || !rect_empty(rect_and(k->wr, *area))) { k->wr = rect_move(k->wr, dx, dy); k->cr = rect_move(k->cr, dx, dy); win_gen++; }
    if (fl & 2 || pend_part.n) for (int i = 0; i < bad.n; i++) invalidate(w, &bad.r[i], fl & 4, kids);
    if (caret.h == h && rect_has(from, caret.r.l, caret.r.t)) caret.r = rect_move(caret.r, dx, dy);
    if (rgn) gdi_rgn_put(rgn, &bad);
    if (box) *box = rgn_box(&bad);
    const int kind = bad.n == 0 ? 1 : bad.n == 1 ? 2 : 3;
    rgn_free(&vis); rgn_free(&bad); rgn_free(&ok); rgn_free(&pend_part);
    gui_unlock();
    return kind;
}
API(user32_ScrollWindowEx) { return (u64)scroll_window(U32(0), I32(1), I32(2), P(Rect, 3), P(Rect, 4), arg(c, 5), P(Rect, 6), U32(7)); }
API(user32_ScrollWindow) { return scroll_window(U32(0), I32(1), I32(2), P(Rect, 3), P(Rect, 4), 0, NULL, P(Rect, 3) ? 6 : 7) != 0; }
API(user32_ScrollDC) { // (dc, dx, dy, *vùng, *cắt, vùng cập nhật, *hình bao)
    const u64 dc = arg(c, 0); const u32 h = gdi_dc_window(dc); Rect all = { 0 }; Rgn g = { 0 };
    if (!h) return 0;
    gui_lock(); Win *w = win_get(h); if (w) all = client_box(w); gui_unlock();
    const int dx = I32(1), dy = I32(2); const Rect from = P(Rect, 3) ? rect_and(*P(Rect, 3), all) : all, clip = P(Rect, 4) ? rect_and(*P(Rect, 4), all) : all, to = rect_and(rect_move(from, dx, dy), clip);
    if (!rect_empty(to)) gdi_copy_within(dc, to, (Pt){ to.l - dx, to.t - dy });
    rgn_set(&g, rect_and(rect_or(from, rect_move(from, dx, dy)), clip)); rgn_sub_rect(&g, to);
    if (arg(c, 5)) gdi_rgn_put(arg(c, 5), &g);
    if (P(Rect, 6)) *P(Rect, 6) = rgn_box(&g);
    rgn_free(&g);
    return 1;
}
API(user32_PrintWindow) { // chép từ mặt ảnh, kể cả khi cửa sổ bị che
    const u32 h = U32(0); const u64 to = arg(c, 1); const bool client = U32(2) & 1; Rect w, k;
    if (!win_rects(h, &w, &k)) return 0;
    const u64 dc = gdi_window_dc(h, !client, NULL);
    gdi_copy_dc(to, 0, 0, client ? width(k) : width(w), client ? height(k) : height(w), dc);
    gdi_free_dc(dc);
    return 1;
}

// ==== DefWindowProc ====
static bool next_msg(Queue *q, Msg *m) { // cho các vòng lặp nằm trong engine (kéo cửa sổ, menu, thanh cuộn). false: WM_QUIT, đã đặt lại cho vòng ngoài
    while (!peek(q, m, 0, 0, 0, true)) sleep_q(q, 100);
    if (m->message != WM_QUIT) return true;
    gui_lock(); q->quit = true; q->quit_code = (int)m->wp; gui_unlock();
    return false;
}
static void pass_msg(const Msg *m) { // trả thông điệp không phải của mình cho chương trình
    if (m->message == WM_TIMER && m->lp) gcall(m->lp, 4, m->hwnd, (u64)WM_TIMER, m->wp, (u64)now32());
    else if (m->hwnd) send(m->hwnd, m->message, m->wp, m->lp);
}
static bool mouse_msg_of(u32 m) { return (m >= WM_MOUSEMOVE && m <= WM_MOUSEHWHEEL) || (m >= WM_NCMOUSEMOVE && m <= 0xad); }
static void size_loop(u32 h, Pt grab, int edge) { // edge: HTLEFT 10 .. HTBOTTOMRIGHT 17
    Queue *q = queue(); Rect r, k;
    if (!win_rects(h, &r, &k)) return;
    const MinMax lim = min_max(h); const int minw = lim.min_track.x, minh = lim.min_track.y; const bool l = edge == 10 || edge == 13 || edge == 16, rr = edge == 11 || edge == 14 || edge == 17, t = edge >= 12 && edge <= 14, b = edge >= 15;
    gui_lock(); Win *w = win_get(h); const Pt base = w ? client_org(w->parent) : (Pt){ 0, 0 }; capture = w; gui_unlock();
    send(h, WM_ENTERSIZEMOVE, 0, 0);
    for (Msg m; win_get(h) && next_msg(q, &m);) {
        if (m.message == WM_LBUTTONUP || (!mouse_msg_of(m.message) && !(async_keys[1] & 0x80))) break;
        if (m.message != WM_MOUSEMOVE) { if (!mouse_msg_of(m.message)) pass_msg(&m); continue; }
        const int dx = m.pt.x - grab.x, dy = m.pt.y - grab.y; Rect n = r;
        if (l) n.l = MIN(r.l + dx, r.r - minw);
        if (rr) n.r = MAX(r.r + dx, r.l + minw);
        if (t) n.t = MIN(r.t + dy, r.b - minh);
        if (b) n.b = MAX(r.b + dy, r.t + minh);
        send(h, 0x214, edge - 9, &n); // WM_SIZING
        set_pos(h, 0, n.l - base.x, n.t - base.y, width(n), height(n), NOZORDER | NOACTIVATE);
        update_now(h);
    }
    gui_lock(); if (capture && capture->h == h) capture = NULL; gui_unlock();
    send(h, WM_EXITSIZEMOVE, 0, 0);
}
static bool press_loop(u32 h, u32 hit) { // nút trên thanh tiêu đề: chỉ tính khi nhả chuột đúng trên nút
    Queue *q = queue(); bool in = false;
    gui_lock(); capture = win_get(h); gui_unlock();
    for (Msg m; win_get(h) && next_msg(q, &m);) {
        if (m.message == WM_LBUTTONUP || (!mouse_msg_of(m.message) && !(async_keys[1] & 0x80))) { gui_lock(); Win *w = win_get(h); in = w && hit_test(w, m.pt.x, m.pt.y) == hit; gui_unlock(); break; }
        if (!mouse_msg_of(m.message)) pass_msg(&m);
    }
    gui_lock(); if (capture && capture->h == h) capture = NULL; gui_unlock();
    return in;
}

// ---- kéo và bấm thanh cuộn ----
static void bar_send(u32 to, u32 msg, int code, int pos, u64 lp) { send(to, msg, (u32)code | (u64)((u32)pos & 0xffff) << 16, lp); }
// Vòng giữ chuột chung: box theo toạ độ của DC lấy bằng whole. bar trỏ vào dữ liệu còn sống của cửa sổ.
static void bar_loop(u32 h, bool vert, Rect box, bool whole, u32 to, u64 lp, Pt at) { // at: chỗ bấm, toạ độ màn hình
    Queue *q = queue(); const u32 msg = vert ? WM_VSCROLL : WM_HSCROLL; Rect wr, cr;
    if (!win_rects(h, &wr, &cr)) return;
    const Pt org = whole ? (Pt){ wr.l, wr.t } : (Pt){ cr.l, cr.t };
#define WITH(expr) do { gui_lock(); Win *w = win_get(h); if (w) { Bar *b = &w->bar[whole ? vert : 0]; expr; } gui_unlock(); } while (0)
    int part = 0, start = 0, grab = 0; Bar snap = { 0 };
    WITH(part = bar_hit(b, box, vert, at.x - org.x, at.y - org.y); start = b->track = b->pos; snap = *b; capture = w);
    if (!part) { gui_lock(); if (capture && capture->h == h) capture = NULL; gui_unlock(); return; }
    BarGeo g = bar_geo(&snap, box, vert);
    grab = (vert ? at.y - org.y - box.t : at.x - org.x - box.l) - g.at;
    if ((part == 1 && snap.dim[0]) || (part == 2 && snap.dim[1]) || (!g.on && part != 5)) part = 0;
    static const u8 code[5] = { 8, 0, 1, 2, 3 }; // SB_LINEUP, LINEDOWN, PAGEUP, PAGEDOWN
    double again = screen_ms() + 400; bool first = true, in = true;
    while (win_get(h)) {
        const u64 dc = gdi_window_dc(h, whole, NULL);
        WITH(snap = *b);
        if (part == 5) snap.pos = snap.track;
        own_paint++; bar_paint(dc, &snap, box, vert, in ? part : 0); own_paint--;
        gdi_free_dc(dc); released();
        if (part && part != 5 && in && (first || screen_ms() >= again)) { bar_send(to, msg, code[part], 0, lp); if (!first) again = screen_ms() + 50; first = false; continue; }
        Msg m;
        if (!peek(q, &m, 0, 0, 0, true)) { if (!(async_keys[1] & 0x80)) break; sleep_q(q, part && part != 5 ? MAX(again - screen_ms(), 1) : 100); continue; }
        if (m.message == WM_QUIT) { gui_lock(); q->quit = true; q->quit_code = (int)m.wp; gui_unlock(); break; }
        if (m.message == WM_LBUTTONUP) break;
        if (m.message != WM_MOUSEMOVE) { if (!mouse_msg_of(m.message)) pass_msg(&m); continue; }
        const int x = m.pt.x - org.x, y = m.pt.y - org.y;
        if (part != 5) { WITH(const int now = bar_hit(b, box, vert, x, y); in = now == part; if (now >= 3 && part >= 3 && now != part && now != 5) in = false); continue; }
        const int len = vert ? height(box) : width(box), track = len - 2 * g.arrow - g.thumb, span = bar_top(&snap) - snap.min; int p = (vert ? y - box.t : x - box.l) - grab - g.arrow;
        const bool far = vert ? x < box.l - 150 || x > box.r + 150 : y < box.t - 150 || y > box.b + 150; // kéo quá xa thì con trượt về chỗ cũ
        p = far || track <= 0 ? start : snap.min + (int)(((i64)MIN(MAX(p, 0), track) * span + track / 2) / track);
        bool moved = false;
        WITH(moved = b->track != p; b->track = p);
        if (moved) bar_send(to, msg, 5, p, lp); // SB_THUMBTRACK
    }
    if (part == 5) { int p = 0; WITH(p = b->track); bar_send(to, msg, 4, p, lp); } // SB_THUMBPOSITION
    bar_send(to, msg, 8, 0, lp); // SB_ENDSCROLL
    gui_lock(); if (capture && capture->h == h) capture = NULL; gui_unlock();
    const u64 dc = gdi_window_dc(h, whole, NULL);
    WITH(b->track = b->pos; snap = *b);
    if (win_get(h)) { own_paint++; bar_paint(dc, &snap, box, vert, 0); own_paint--; }
    gdi_free_dc(dc);
#undef WITH
}
static void move_loop(u32 h, Pt grab) { // kéo tiêu đề, grab: chỗ bấm chuột
    Queue *q = queue();
    gui_lock();
    Win *w = win_get(h);
    if (w && w->style & WS_MAXIMIZE) { gui_unlock(); return; } // đang phóng to thì không kéo
    const bool child = w && w->parent;
    const Pt at = w ? (Pt){ w->wr.l, w->wr.t } : (Pt){ 0, 0 };
    capture = w;
    gui_unlock();
    send(h, WM_ENTERSIZEMOVE, 0, 0);
    while (win_get(h)) {
        Msg m;
        if (!peek(q, &m, 0, 0, 0, true)) { if (!(async_keys[1] & 0x80)) break; sleep_q(q, 100); continue; }
        if (m.message == WM_QUIT) { gui_lock(); q->quit = true; q->quit_code = (int)m.wp; gui_unlock(); break; }
        if (m.message == WM_LBUTTONUP) break;
        if (m.message == WM_MOUSEMOVE) set_pos(h, 0, at.x + m.pt.x - grab.x, child ? at.y + m.pt.y - grab.y : MAX(at.y + m.pt.y - grab.y, screen_top ? screen_top : -0x7fff), 0, 0, NOSIZE | NOZORDER | NOACTIVATE);
        else if (m.hwnd) send(m.hwnd, m.message, m.wp, m.lp);
    }
    gui_lock(); if (capture == w) capture = NULL; gui_unlock();
    send(h, WM_EXITSIZEMOVE, 0, 0);
}
static void menu_bar_track(u32 h, Pt at, u32 key);  // nt_menu.c
static void system_menu_show(u32 h, Pt at);
static u64 set_capture(u32 h);
static bool alt_alone;                              // Alt vừa nhấn mà chưa kèm phím nào: nhả ra thì mở thanh menu
static u64 def_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    gui_lock();
    Win *w = win_get(h);
    if (!w) { gui_unlock(); return 0; }
    const u32 style = w->style, parent = w->parent ? w->parent->h : 0; const u64 brush = w->cls->brush, arrow = w->cls->cursor;
    const Rect client = client_box(w);
    u64 r = 0;
    switch (msg) { // những việc chỉ đọc hay ghi trạng thái, làm luôn dưới khoá
    case WM_NCCREATE: { const Create *k = (const Create *)lp; free(w->title); w->title = k ? text_arg(k->name, uni) : NULL; r = 1; goto done; }
    case WM_SETTEXT: free(w->title); w->title = text_arg(lp, uni); ban_sync(); w->nc_dirty |= !w->parent; wake(w->q); r = 1; goto done;
    case WM_GETTEXT: r = text_give(w->title, lp, (int)wp, uni); goto done;
    case WM_GETTEXTLENGTH: r = !w->title ? 0 : uni ? wlen(w->title) : w2a(w->title, -1, NULL, 0); goto done;
    case WM_NCCALCSIZE: { Rect *k = (Rect *)lp, f = win_frame(w); w->bars = w->style & (WS_VSCROLL | WS_HSCROLL);
        if (k && w->style & WS_MINIMIZE) { k->r = k->l; k->b = k->t; } // thu nhỏ thì không còn vùng client
        else if (k) *k = (Rect){ k->l + f.l, k->t + f.t, k->r - f.r, k->b - f.b };
        goto done; }
    case WM_NCHITTEST: r = hit_test(w, (i16)lp, (i16)(lp >> 16)); goto done;
    case WM_NCACTIVATE: w->lit = wp; w->nc_dirty = true; r = 1; goto done;
    case WM_GETICON: r = wp == 1 ? w->icon : w->small; goto done;
    case WM_SETICON: { u64 *k = wp == 1 ? &w->icon : &w->small; r = *k; *k = lp; goto done; }
    case WM_NOTIFYFORMAT: r = w->uni ? 2 : 1; goto done;
    case WM_MOUSEACTIVATE: case WM_QUERYOPEN: case WM_QUERYENDSESSION: r = 1; goto done;
    case WM_SETREDRAW: w->frozen = !wp; goto done;
    default: break;
    }
    gui_unlock();
    switch (msg) {
    case WM_NCPAINT: nc_paint(h); return 0;
    case WM_ERASEBKGND: if (!brush) return 0; own_paint++; gdi_fill(wp, client, brush); own_paint--; return 1;
    case WM_PRINT: if (lp & 8) gui_send(h, WM_ERASEBKGND, wp, 0, uni); if (lp & 4) gui_send(h, WM_PRINTCLIENT, wp, lp, uni); return 0;
    case WM_RBUTTONUP: { Pt p = { (i16)lp, (i16)(lp >> 16) }; gui_lock(); if (win_get(h)) { const Pt o = client_org(w); p.x += o.x; p.y += o.y; } gui_unlock(); gui_send(h, WM_CONTEXTMENU, h, pack(p.x, p.y), uni); return 0; }
    case WM_CONTEXTMENU: if (parent) gui_send(parent, msg, wp, lp, uni); return 0;
    case WM_NCRBUTTONUP: if (wp == 2 || wp == 3) system_menu_show(h, (Pt){ (i16)lp, (i16)(lp >> 16) }); return 0;
    case WM_VKEYTOITEM: case WM_CHARTOITEM: return ~0ull;
    case WM_PAINT: { Paint ps; if (begin_paint(h, &ps)) close_dc(ps.dc); return 0; }
    case WM_CLOSE: destroy_window(h); return 0;
    case WM_ACTIVATE: if (wp & 0xffff && !(style & WS_MINIMIZE)) set_focus(h); return 0;
    case WM_WINDOWPOSCHANGING: {
        WinPos *p = (WinPos *)lp;
        if (p && !(p->flags & NOSIZE) && sizes_asked(style)) { const MinMax m = min_max(h); if (!(style & WS_MINIMIZE)) p->cx = MAX(MIN(p->cx, m.max_track.x), m.min_track.x), p->cy = MAX(MIN(p->cy, m.max_track.y), m.min_track.y); }
        return 0; }
    case WM_CANCELMODE: { gui_lock(); const bool held = capture && capture == win_get(h); gui_unlock(); if (held) set_capture(0); return 0; }
    case WM_WINDOWPOSCHANGED: {
        const WinPos *p = (const WinPos *)lp;
        if (!(p->flags & NOCLIENTMOVE)) { gui_lock(); u64 at = win_get(h) ? pack(w->cr.l, w->cr.t) : 0; gui_unlock(); gui_send(h, WM_MOVE, 0, at, uni); }
        if (!(p->flags & NOCLIENTSIZE) || p->flags & STATECHANGE) gui_send(h, WM_SIZE, style & WS_MINIMIZE ? 1 : style & WS_MAXIMIZE ? 2 : 0, pack(client.r, client.b), uni);
        return 0; }
    case WM_SETCURSOR: {
        u32 hit = lp & 0xffff;
        if (parent && hit == 1 && gui_send(parent, msg, wp, lp, uni)) return 1;
        if (hit == 1 && !arrow) return 0;
        static const u16 sizer[8] = { 32644, 32644, 32645, 32642, 32643, 32645, 32643, 32642 }; // con trỏ kéo mép
        cursor_now = hit == 1 ? arrow : STD_CURSOR + (hit >= 10 && hit <= 17 ? sizer[hit - 10] : 32512u);
        return hit != 1; }
    case WM_NCLBUTTONDOWN:
        if (wp == 2) { activate(h, true); move_loop(h, (Pt){ (i16)lp, (i16)(lp >> 16) }); }
        else if (wp == 20 || wp == 8 || wp == 9) {
            if ((wp == 9 && !(style & WS_MAXIMIZEBOX)) || (wp == 8 && !(style & WS_MINIMIZEBOX)) || !press_loop(h, (u32)wp)) return 0;
            gui_send(h, WM_SYSCOMMAND, wp == 20 ? 0xf060 : wp == 8 ? 0xf020 : style & WS_MAXIMIZE ? 0xf120 : 0xf030, lp, uni);
        } else if (wp >= 10 && wp <= 17) { activate(h, true); size_loop(h, (Pt){ (i16)lp, (i16)(lp >> 16) }, (int)wp); }
        else if (wp == 6 || wp == 7) { gui_lock(); const Rect box = win_get(h) ? bar_box(w, wp == 7) : (Rect){ 0 }; gui_unlock(); bar_loop(h, wp == 7, box, true, h, 0, (Pt){ (i16)lp, (i16)(lp >> 16) }); }
        else if (wp == 5) menu_bar_track(h, (Pt){ (i16)lp, (i16)(lp >> 16) }, 0);
        else if (wp == 3) system_menu_show(h, (Pt){ -1, -1 });
        return 0;
    case WM_NCLBUTTONDBLCLK: if (wp == 3) { gui_send(h, WM_SYSCOMMAND, 0xf060, lp, uni); return 0; }
        if (wp == 5 || wp == 6 || wp == 7 || wp == 8) return gui_send(h, WM_NCLBUTTONDOWN, wp, lp, uni);
        if (wp == 2 && style & WS_MAXIMIZEBOX) gui_send(h, WM_SYSCOMMAND, style & WS_MAXIMIZE ? 0xf120 : 0xf030, lp, uni);
        return 0;
    case WM_SYSCOMMAND:
        if (hooked(H_CBT) && hook_call(H_CBT, CBT_SYSCOMMAND, wp & 0xfff0, lp)) return 0;
        switch (wp & 0xfff0) { case 0xf100: if (lp == ' ' || lp == '-') system_menu_show(h, (Pt){ -1, -1 }); else menu_bar_track(h, (Pt){ -1, -1 }, (u32)lp); break; case 0xf090: menu_bar_track(h, (Pt){ (i16)lp, (i16)(lp >> 16) }, 0); break; case 0xf060: gui_send(h, WM_CLOSE, 0, 0, uni); break; case 0xf020: show_window(h, 6); break; case 0xf030: show_window(h, 3); break; case 0xf120: show_window(h, 9); break; default: break; }
        return 0;
    case WM_SYSKEYDOWN:
        alt_alone = wp == 0x12 && !(lp >> 30 & 1);
        if (wp == 0x73 && lp >> 29 & 1) { gui_lock(); if (win_get(h)) post(w->q, root_of(w)->h, WM_SYSCOMMAND, 0xf060, 0); gui_unlock(); } // Alt+F4
        else if (wp == 0x79) { gui_lock(); if (win_get(h)) post(w->q, root_of(w)->h, WM_SYSCOMMAND, 0xf100, 0); gui_unlock(); } // F10
        return 0;
    case WM_KEYDOWN: case WM_LBUTTONDOWN: alt_alone = false; return 0;
    case WM_SYSKEYUP: case WM_KEYUP: if (wp == 0x12 && alt_alone) { alt_alone = false; gui_lock(); if (win_get(h)) post(w->q, root_of(w)->h, WM_SYSCOMMAND, 0xf100, 0); gui_unlock(); } return 0;
    case WM_SYSCHAR: alt_alone = false; if (wp > ' ' || (wp == ' ' && style & WS_SYSMENU)) { gui_lock(); const u32 top = win_get(h) ? root_of(w)->h : 0; gui_unlock(); gui_send(top, WM_SYSCOMMAND, 0xf100, wp, uni); } return 0;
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
    u64 master = control_callback("vg_subclass");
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

// ==== bàn phím và chuột ====
API(user32_GetKeyState) {
    Queue *q = queue();
    unsigned vk = arg(c, 0) & 255;
    u64 frame = atomic_load(&fl_present_at);
    bool active = frame && fl_now() - frame < 500000000;
    if (active) pump_input();
    gui_lock();
    u8 k = q->keys[vk];
    if (active) k |= async_keys[vk] & 0x80;
    tap_read();
    gui_unlock();
    return (u16)((k & 0x80 ? 0xff80 : 0) | (k & 1));
}
API(user32_GetAsyncKeyState) {
    queue();
    pump_input();
    gui_lock();
    u8 *k = &async_keys[arg(c, 0) & 255];
    u16 r = (u16)((*k & 0x80 ? 0x8000 : 0) | (*k >> 1 & 1));
    *k &= ~2;
    tap_read();
    gui_unlock();
    return r;
}
API(user32_GetKeyboardState) { if (!P(u8, 0)) { set_err(c, 998); return 0; } const u8 *k = gui_keys(); for (int i = 0; i < 256; i++) P(u8, 0)[i] = k[i] & 0x81; tap_read(); return 1; }
API(user32_SetKeyboardState) { if (!P(u8, 0)) { set_err(c, 998); return 0; } memcpy(queue()->keys, P(u8, 0), 256); return 1; }
enum { M_SHIFT = 1, M_CTRL = 2, M_ALT = 4, M_CAPS = 8 };
static int vk_char(int vk, int mod) { // bàn phím Mỹ; -1 nếu phím không ra chữ với các phím bổ trợ này
    static const struct { u8 vk, lo, hi; i16 ctl; } k[] = { { 3, 3, 3, 3 }, { 8, 8, 8, 127 }, { 9, 9, 9, -1 }, { 13, 13, 13, 10 }, { 27, 27, 27, 27 }, { 32, 32, 32, 32 }, { 0x6a, '*', '*', -1 }, { 0x6b, '+', '+', -1 }, { 0x6d, '-', '-', -1 }, { 0x6e, '.', '.', -1 }, { 0x6f, '/', '/', -1 },
        { 0xba, ';', ':', -1 }, { 0xbb, '=', '+', -1 }, { 0xbc, ',', '<', -1 }, { 0xbd, '-', '_', -1 }, { 0xbe, '.', '>', -1 }, { 0xbf, '/', '?', -1 }, { 0xc0, '`', '~', -1 }, { 0xdb, '[', '{', 27 }, { 0xdc, '\\', '|', 28 }, { 0xdd, ']', '}', 29 }, { 0xde, '\'', '"', -1 }, { 0xe2, '\\', '|', 28 } };
    const bool shift = mod & M_SHIFT;
    if (mod & M_CTRL) {
        if (mod & M_ALT) return -1; // AltGr: bàn phím Mỹ không có
        if (vk >= 'A' && vk <= 'Z') return vk - 64;
        if (shift) return vk == '2' ? 0 : vk == '6' ? 30 : vk == 0xbd ? 31 : -1;
    } else {
        if (vk >= 'A' && vk <= 'Z') return shift != !!(mod & M_CAPS) ? vk : vk + 32;
        if (vk >= '0' && vk <= '9') return shift ? (u8)")!@#$%^&*("[vk - '0'] : vk;
        if (vk >= 0x60 && vk <= 0x69) return mod & (M_SHIFT | M_ALT) ? -1 : vk - 0x60 + '0'; // Alt + số bàn phím phụ là gõ mã
    }
    for (size_t i = 0; i < sizeof(k) / sizeof(*k); i++) if (k[i].vk == vk) return mod & M_CTRL ? k[i].ctl : shift ? k[i].hi : k[i].lo;
    return -1;
}
static int key_text(int vk, u32 scan, const u8 *k) { return vk == 0xe7 ? (int)scan : vk_char(vk, (k[0x10] >> 7) * M_SHIFT | (k[0x11] >> 7) * M_CTRL | (k[0x12] >> 7) * M_ALT | (k[0x14] & 1) * M_CAPS); } // VK_PACKET mang chữ trong mã quét
static u32 state_char(int vk, const u8 *k) { return (u32)MAX(key_text(vk, 0, k), 0); }
static bool translate_msg(const Msg *m) {
    if (m->message != WM_KEYDOWN && m->message != WM_SYSKEYDOWN) return m->message == WM_KEYUP || m->message == WM_SYSKEYUP;
    Queue *q = queue(); const int ch = key_text((int)m->wp & 255, m->lp >> 16 & 255, q->keys);
    if (ch >= 0) { gui_lock(); push(&q->posted, (Msg){ .hwnd = m->hwnd, .message = m->message == WM_KEYDOWN ? WM_CHAR : WM_SYSCHAR, .wp = (u64)ch, .lp = m->lp, .time = m->time, .pt = m->pt }); gui_unlock(); }
    return true;
}
API(user32_TranslateMessage) { const Msg m = *P(Msg, 0); return translate_msg(&m); }
// Bảng của bàn phím Mỹ: mã quét bộ 1 -> phím ảo, không có tiền tố và có tiền tố E0. vk_scan ở trên là phím thật của máy; các hàm Map* trả theo bảng này.
static const u8 scan_vk[128] = { 0, 0x1b, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', 0xbd, 0xbb, 8, 9, 'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', 0xdb, 0xdd, 0x0d, 0xa2, 'A', 'S',
    'D', 'F', 'G', 'H', 'J', 'K', 'L', 0xba, 0xde, 0xc0, 0xa0, 0xdc, 'Z', 'X', 'C', 'V', 'B', 'N', 'M', 0xbc, 0xbe, 0xbf, 0xa1, 0x6a, 0xa4, 0x20, 0x14, 0x70, 0x71, 0x72, 0x73, 0x74,
    0x75, 0x76, 0x77, 0x78, 0x79, 0x90, 0x91, 0x24, 0x26, 0x21, 0x6d, 0x25, 0x0c, 0x27, 0x6b, 0x23, 0x28, 0x22, 0x2d, 0x2e, 0x2c, 0, 0xe2, 0x7a, 0x7b, 0x0c, 0xee, 0xf1, 0xea, 0xf9, 0xf5, 0xf3,
    0, 0, 0xfb, 0x2f, 0x7c, 0x7d, 0x7e, 0x7f, 0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0xed, 0, 0xe9, 0, 0xc1, 0, 0, 0x87, 0, 0, 0, 0, 0xeb, 9, 0, 0xc2, 0 };
static const u8 scan_vk_e0[128] = { [0x10] = 0xb1, [0x19] = 0xb0, [0x1c] = 0x0d, 0xa3, [0x20] = 0xad, 0xb7, 0xb3, [0x24] = 0xb2, [0x2e] = 0xae, [0x30] = 0xaf, [0x32] = 0xac, [0x35] = 0x6f, [0x37] = 0x2c, 0xa5,
    [0x46] = 3, 0x24, 0x26, 0x21, [0x4b] = 0x25, [0x4d] = 0x27, [0x4f] = 0x23, 0x28, 0x22, 0x2d, 0x2e, [0x5b] = 0x5b, 0x5c, 0x5d, [0x5f] = 0x5f, [0x65] = 0xaa, 0xab, 0xa8, 0xa9, 0xa7, 0xa6, 0xb6, 0xb4, 0xb5 };
static u32 vk_to_scan(u32 v) { // kèm tiền tố 0xe000, 0xe100
    static const u8 pad[15] = { 0x52, 0x4f, 0x50, 0x51, 0x4b, 0x4c, 0x4d, 0x47, 0x48, 0x49, 0, 0, 0, 0, 0x53 };
    if (v == 0x13) return 0xe11d;
    if (v >= 0x10 && v <= 0x12) v = 0xa0 + (v - 0x10) * 2;
    if (!v || v > 255) return 0;
    if (v >= 0x60 && v <= 0x6e && pad[v - 0x60]) return pad[v - 0x60];
    for (u32 i = 0; i < 128; i++) if (scan_vk[i] == v) return i;
    for (u32 i = 0; i < 128; i++) if (scan_vk_e0[i] == v) return i | 0xe000;
    return 0;
}
static u64 map_key(u32 v, u32 type) { // MAPVK_*
    if (type == 0) { const u32 s = vk_to_scan(v); return s >> 8 == 0xe1 ? 0 : s & 255; }
    if (type == 4) return vk_to_scan(v);
    if (type == 2) return v >= 'A' && v <= 'Z' ? v : v < 256 ? (u64)MAX(vk_char((int)v, 0), 0) : 0;
    if (type != 1 && type != 3) return 0;
    if (v == 0xe11d) return 0x13;
    if ((v & 0xff) > 127 || (v >> 8 && v >> 8 != 0xe0)) return 0;
    const u32 k = (v >> 8 ? scan_vk_e0 : scan_vk)[v & 127];
    return type == 1 && k >= 0xa0 && k <= 0xa5 ? 0x10 + (k - 0xa0) / 2 : k;
}
API(user32_MapVirtualKeyW) { return map_key(U32(0), U32(1)); }
static u64 key_scan(u32 ch) { // cờ byte cao: 1 Shift, 2 Ctrl
    for (int m = 0; m < 4; m++) for (int v = 1; v < 256; v++) if (!(v >= 0x60 && v <= 0x6f) && vk_char(v, m) == (int)ch) return (u64)(v | m << 8);
    return 0xffff;
}
API(user32_VkKeyScanW) { return key_scan((u16)arg(c, 0)); }
API(user32_VkKeyScanA) { return key_scan((u8)arg(c, 0)); }
static int to_char(Cpu *c) { return U32(1) & 0x8000 ? -1 : key_text((int)arg(c, 0) & 255, U32(1) & 0x7fff, P(u8, 2) ? P(u8, 2) : gui_keys()); }
API(user32_ToUnicode) { const int ch = to_char(c); u16 *o = P(u16, 3); int cap = I32(4); if (ch < 0 || !o || cap < 1) return 0; o[0] = (u16)ch; if (cap > 1) o[1] = 0; return 1; } // (vk, scan, *trạng thái, *ra, cỡ, cờ)
API(user32_ToAscii) { const int ch = to_char(c); if (ch < 0 || !P(u16, 3)) return 0; *P(u16, 3) = (u16)ch; return 1; }
static u64 key_name(Cpu *c, bool wide) {
    static const struct { u8 scan, ext; const char *name; } k[] = { { 1, 0, "Esc" }, { 0x0e, 0, "Backspace" }, { 0x0f, 0, "Tab" }, { 0x1c, 0, "Enter" }, { 0x1d, 0, "Ctrl" }, { 0x2a, 0, "Shift" }, { 0x36, 0, "Right Shift" }, { 0x37, 0, "Num *" }, { 0x38, 0, "Alt" }, { 0x39, 0, "Space" }, { 0x3a, 0, "Caps Lock" },
        { 0x45, 0, "Pause" }, { 0x46, 0, "Scroll Lock" }, { 0x47, 0, "Num 7" }, { 0x48, 0, "Num 8" }, { 0x49, 0, "Num 9" }, { 0x4a, 0, "Num -" }, { 0x4b, 0, "Num 4" }, { 0x4c, 0, "Num 5" }, { 0x4d, 0, "Num 6" }, { 0x4e, 0, "Num +" }, { 0x4f, 0, "Num 1" }, { 0x50, 0, "Num 2" }, { 0x51, 0, "Num 3" }, { 0x52, 0, "Num 0" }, { 0x53, 0, "Num Del" },
        { 0x54, 0, "Sys Req" }, { 0x57, 0, "F11" }, { 0x58, 0, "F12" }, { 0x7c, 0, "F13" }, { 0x7d, 0, "F14" }, { 0x7e, 0, "F15" }, { 0x7f, 0, "F16" }, { 0x1c, 1, "Num Enter" }, { 0x1d, 1, "Right Ctrl" }, { 0x35, 1, "Num /" }, { 0x37, 1, "Prnt Scrn" }, { 0x38, 1, "Right Alt" }, { 0x45, 1, "Num Lock" }, { 0x46, 1, "Break" },
        { 0x47, 1, "Home" }, { 0x48, 1, "Up" }, { 0x49, 1, "Page Up" }, { 0x4b, 1, "Left" }, { 0x4d, 1, "Right" }, { 0x4f, 1, "End" }, { 0x50, 1, "Down" }, { 0x51, 1, "Page Down" }, { 0x52, 1, "Insert" }, { 0x53, 1, "Delete" }, { 0x5b, 1, "Left Windows" }, { 0x5c, 1, "Right Windows" }, { 0x5d, 1, "Application" } };
    const u32 lp = U32(0); u32 scan = lp >> 16 & 0xff, ext = lp >> 24 & 1;
    if (lp >> 25 & 1) { if (scan == 0x36) scan = 0x2a; else if (scan == 0x1d || scan == 0x38) ext = 0; } // không cần phân biệt trái phải
    char s[16] = "";
    for (size_t i = 0; i < sizeof(k) / sizeof(*k) && !*s; i++) if (k[i].scan == scan && k[i].ext == ext) snprintf(s, sizeof(s), "%s", k[i].name);
    if (!*s && !ext && scan >= 0x3b && scan <= 0x44) snprintf(s, sizeof(s), "F%d", (int)scan - 0x3a);
    if (!*s && !ext) { const u32 ch = (u32)map_key((u32)map_key(scan, 1), 2); if (ch > 32) s[0] = (char)ch, s[1] = 0; }
    u16 *w = a2wdup(s);
    u64 r = text_give(w, arg(c, 1), I32(2), wide);
    free(w);
    return r;
}
API(user32_GetKeyNameTextA) { return key_name(c, false); }
API(user32_GetKeyNameTextW) { return key_name(c, true); }

API(user32_GetCursorPos) { queue(); pump_input(); if (ban_on) { *P(Pt, 0) = ban_cursor(); return 1; } gui_lock(); *P(Pt, 0) = cursor; gui_unlock(); return 1; }
API(user32_SetCursorPos) { queue(); gui_lock(); Pt old = cursor; move_cursor(I32(0), I32(1)); if (old.x != cursor.x || old.y != cursor.y) mouse_msg(WM_MOUSEMOVE, 0); gui_unlock(); return 1; }
API(user32_ClipCursor) { screen_init(); gui_lock(); const Rect *r = P(Rect, 0); clipped = r != NULL; if (r) cursor_clip = *r; move_cursor(cursor.x, cursor.y); gui_unlock(); return 1; }
API(user32_GetClipCursor) { screen_init(); *P(Rect, 0) = clipped ? cursor_clip : screen_box(); return 1; }
API(user32_ShowCursor) { gui_lock(); int n = U32(0) ? ++cursor_show : --cursor_show; gui_unlock(); return (u32)n; }
bool icon_known(u64 h);                             // nt_img.c
API(user32_SetCursor) { gui_lock(); if (arg(c, 0) && !icon_known(arg(c, 0))) { gui_unlock(); set_err(c, 1402); return 0; } u64 old = cursor_now; cursor_now = arg(c, 0); gui_unlock(); return old; }
API(user32_GetCursor) { return cursor_now; }
API(user32_GetCursorInfo) { u8 *p = P(u8, 0); if (!p || *(const u32 *)(const void *)p != 24) { set_err(c, 87); return 0; } *(u32 *)(void *)(p + 4) = cursor_show >= 0 && cursor_now; *(u64 *)(void *)(p + 8) = cursor_now; *(Pt *)(void *)(p + 16) = cursor; return 1; }
static u64 set_capture(u32 h) {
    gui_lock(); u32 old = capture ? capture->h : 0; capture = win_get(h); gui_unlock();
    if (old) tell(old, WM_CAPTURECHANGED, 0, h);
    return old;
}
API(user32_SetCapture) { return set_capture(U32(0)); }
API(user32_ReleaseCapture) { set_capture(0); return 1; }
API(user32_GetCapture) { gui_lock(); u64 h = capture ? capture->h : 0; gui_unlock(); return h; }
API(user32_TrackMouseEvent) { // TRACKMOUSEEVENT: cỡ, cờ TME_*, cửa sổ, thời gian đứng yên
    u32 *p = P(u32, 0);
    if (!p || p[0] != 24) { set_err(c, 87); return 0; }
    if (p[1] & 0x40000000) { gui_lock(); const u32 h = track_win; gui_unlock(); p[1] = h ? 2 : 0; p[2] = h; p[3] = 0; p[4] = 0; return 1; } // TME_QUERY
    gui_lock();
    const bool ok = win_get(p[2]) != NULL;
    if (ok && p[1] & 2) { if (!(p[1] & 0x80000000u)) track_win = p[2]; else if (track_win == p[2]) track_win = 0; }
    gui_unlock();
    if (!ok) set_err(c, 1400);
    return ok;
}
static void inject(ScreenEvent e, u64 extra) { queue(); if (low_hook(&e, true, extra)) return; gui_lock(); injected = true; inject_extra = extra; input_event(&e); injected = false; inject_extra = 0; gui_unlock(); }
static void inject_mouse(u32 f, int x, int y, i32 data, u64 extra) { // MOUSEEVENTF_*
    if (f & 1) inject(f & 0x8000 ? (ScreenEvent){ .type = SE_MOVE, .x = (i32)((i64)x * screen_w / 65536), .y = (i32)((i64)y * screen_h / 65536) } : (ScreenEvent){ .type = SE_RELATIVE, .x = x, .y = y }, extra);
    for (int k = 0; k < 8; k++) if (f >> (1 + k) & 1) inject((ScreenEvent){ .type = SE_BUTTON, .button = (u8)(k / 2 == 3 && data == 2 ? 4 : k / 2), .down = !(k & 1) }, extra);
    if (f & 0x1000) { // MOUSEEVENTF_HWHEEL
        gui_lock();
        injected = true; inject_extra = extra;
        raw_mouse(0, 0, 0x800, (i16)data);
        Win *w = key_target();
        if (w && !raw_only(2)) { push(&w->q->input, (Msg){ .hwnd = w->h, .message = WM_MOUSEHWHEEL, .wp = mouse_keys(async_keys) | (u64)((u32)data & 0xffff) << 16, .lp = pack(cursor.x, cursor.y), .time = now32(), .pt = cursor }); wake(w->q); }
        injected = false; inject_extra = 0;
        gui_unlock();
    }
    if (f & 0x800) inject((ScreenEvent){ .type = SE_WHEEL, .wheel = data }, extra);
}
API(user32_SendInput) { // INPUT: loại, rồi hợp 32 byte
    u32 n = U32(0), size = U32(2); const u8 *p = P(u8, 1);
    if (!n || !p || size != 40) { set_err(c, 87); return 0; }
    for (u32 i = 0; i < n; i++, p += size) {
        const u32 type = *(const u32 *)(const void *)p; const i32 *v = (const i32 *)(const void *)(p + 8);
        if (type == 0) { u64 more; memcpy(&more, p + 32, 8); inject_mouse((u32)v[3], v[0], v[1], v[2], more); continue; }
        if (type != 1) continue;
        const u16 vk = (u16)v[0], scan = (u16)((u32)v[0] >> 16); const u32 f = (u32)v[1]; u64 more; memcpy(&more, p + 24, 8);
        if (f & 4) { if (!(f & 2)) inject((ScreenEvent){ .type = SE_TEXT, .ch = scan }, more); } // KEYEVENTF_UNICODE
        else inject((ScreenEvent){ .type = SE_KEY, .key = f & 8 ? (u16)map_key(scan | (f & 1 ? 0xe000u : 0), 3) : vk, .down = !(f & 2) }, more);
    }
    return n;
}
API(user32_keybd_event) { inject((ScreenEvent){ .type = SE_KEY, .key = (u8)arg(c, 0), .down = !(U32(2) & 2) }, arg(c, 3)); return 0; }
API(user32_mouse_event) { inject_mouse(U32(0), I32(1), I32(2), I32(3), arg(c, 4)); return 0; }

// ---- nhập thô ----
static u32 raw_wrong(const RawDev *d) { // giữ khoá: những tổ hợp mà Windows từ chối
    const u32 f = d->flags, how = f & 0x30;
    if (f & ~0x3731u || !d->page) return 87;
    if (how == 0x20 ? d->usage != 0 : how != 0x30 && !d->usage) return 87;       // RIDEV_PAGEONLY đi với usage 0, các kiểu khác thì cần usage
    if (f & 1) return d->target ? 87 : 0;                                        // RIDEV_REMOVE không kèm cửa sổ
    if (f & 0x1100 && !d->target) return 87;                                     // RIDEV_INPUTSINK, EXINPUTSINK cần cửa sổ
    if (how == 0x30 && (d->page != 1 || (d->usage != 2 && d->usage != 6 && d->usage != 0))) return 87; // RIDEV_NOLEGACY chỉ cho chuột và bàn phím
    if (f & 0x200 && !(d->page == 1 && (d->usage == 6 || (d->usage == 2 && how == 0x30)))) return 87; // CAPTUREMOUSE, NOHOTKEYS
    if (f & 0x400 && !(d->page == 1 && d->usage == 6 && how == 0x30)) return 87; // APPKEYS
    return d->target && !win_get(d->target) ? 87 : 0;
}
void gui_raw_pads(void);                            // nt_gui.c: gui_raw_device cho từng tay cầm đang cắm
void gui_raw_device(u16 usage, u64 device, bool on);
API(user32_RegisterRawInputDevices) {
    const RawDev *d = P(RawDev, 0); u32 bad = !d || !U32(1) || U32(2) != sizeof(RawDev) ? 87 : 0;
    gui_lock();
    for (u32 i = 0; i < U32(1) && !bad; i++) bad = raw_wrong(&d[i]);
    if (bad) { gui_unlock(); set_err(c, bad); return 0; }
    u32 fresh = 0;
    for (u32 i = 0; i < U32(1); i++) {
        int k = 0;
        while (k < raw_n && (raw_dev[k].page != d[i].page || raw_dev[k].usage != d[i].usage)) k++;
        if (d[i].flags & 1) { if (k < raw_n) raw_dev[k] = raw_dev[--raw_n]; } // RIDEV_REMOVE
        else if (k < 16) { fresh |= k == raw_n && d[i].flags & 0x2000 && d[i].page == 1 ? d[i].usage == 2 ? 1u : d[i].usage == 6 ? 2u : d[i].usage == 5 ? 4u : 0u : 0u; raw_dev[k] = d[i]; raw_n = MAX(raw_n, k + 1); }
    }
    gui_unlock();
    if (fresh & 1) gui_raw_device(2, 0x10001, true); // máy đang cắm sẵn cũng được báo một lần
    if (fresh & 2) gui_raw_device(6, 0x10003, true);
    if (fresh & 4) gui_raw_pads();
    return 1;
}
API(user32_GetRegisteredRawInputDevices) { u32 *n = P(u32, 1), k = (u32)raw_n; if (!n || U32(2) != sizeof(RawDev)) { set_err(c, 87); return ~0u; } if (P(RawDev, 0) && *n < k) { *n = k; set_err(c, 122); return ~0u; } if (!P(RawDev, 0)) { *n = k; return 0; } k = MIN(k, *n); memcpy(P(RawDev, 0), raw_dev, k * sizeof(RawDev)); return k; }
API(user32_GetRawInputData) { // (handle, lệnh, *ra, *cỡ, cỡ đầu)
    u32 h = U32(0), *size = P(u32, 3);
    if (!size || U32(4) != 24 || (U32(1) != 0x10000003 && U32(1) != 0x10000005)) { set_err(c, 87); return ~0u; }
    if (h >> 24 != 0x52) { set_err(c, 6); return ~0u; }
    const u8 *r = raw_ring[h & 255];
    u32 need = U32(1) == 0x10000005 ? 24 : *(const u32 *)(const void *)(r + 4);
    if (!P(u8, 2)) { *size = need; return 0; }
    if (*size < need) { *size = need; set_err(c, 122); return ~0u; }
    memcpy(P(u8, 2), r, need);
    if (U32(1) == 0x10000003) tap_read();
    return need;
}
API(user32_GetRawInputBuffer) { // rút hết WM_INPUT đang chờ, mỗi bản ghi canh 8 byte
    u8 *o = P(u8, 0); u32 *size = P(u32, 1), used = 0, n = 0; Queue *q = queue();
    if (!size || U32(2) != 24) { set_err(c, 87); return ~0u; }
    pump_input();
    gui_lock();
    List *l = &q->input;
    for (int i = 0; i < l->n;) {
        if (l->m[i].message != WM_INPUT) { i++; continue; }
        const u8 *r = raw_ring[l->m[i].lp & 255]; const u32 need = *(const u32 *)(const void *)(r + 4), room = (need + 7) & ~7u;
        if (!o) { *size = need; break; }
        if (used + need > *size) break;
        memcpy(o + used, r, need); used += room; n++;
        drop(l, i);
    }
    if (!o) { bool any = false; for (int i = 0; i < l->n; i++) any |= l->m[i].message == WM_INPUT; if (!any) *size = 0; }
    if (o) tap_read();
    gui_unlock();
    return n;
}

void gui_raw_device(u16 usage, u64 device, bool on);
void gui_raw_device(u16 usage, u64 device, bool on) { // WM_INPUT_DEVICE_CHANGE cho ai xin RIDEV_DEVNOTIFY
    gui_lock();
    for (int i = 0; i < raw_n; i++) if (raw_dev[i].page == 1 && raw_dev[i].flags & 0x2000 && (raw_dev[i].usage == usage || !raw_dev[i].usage)) { const Win *w = win_get(raw_dev[i].target); if (w) post(w->q, w->h, 0xfe, on ? 1 : 2, device); }
    gui_unlock();
}
API(user32_DefRawInputProc) { return U32(2) == (wow_on ? 16u : 24u) ? 0 : ~0ull; }

// ==== thanh cuộn của cửa sổ ====
typedef struct { u32 size, mask; i32 min, max; u32 page; i32 pos, track; } ScrollInfo; // SCROLLINFO
static Bar *bar_of(Win *w, int which) { return !w ? NULL : which == 2 || !nc_bars(w) ? &w->bar[0] : &w->bar[which == 1]; } // SB_CTL: chính cửa sổ là thanh cuộn
static void bar_redraw(u32 h, int which) {
    gui_lock();
    Win *w = win_get(h); const bool ctl = w && !nc_bars(w), on = w && vis_style(w) && !w->frozen; const Rect box = w && !ctl ? bar_box(w, which == 1) : (Rect){ 0 }; const Bar b = w ? *bar_of(w, which) : (Bar){ 0 }; const bool grabbed = capture && capture->h == h;
    if (ctl && on) invalidate(w, NULL, false, false);
    gui_unlock();
    if (!on || ctl || rect_empty(box) || grabbed) return;
    const u64 dc = gdi_window_dc(h, true, NULL);
    own_paint++; bar_paint(dc, &b, box, which == 1, 0); own_paint--;
    gdi_free_dc(dc);
}
static void bar_show(u32 h, int which, bool on) { // SB_HORZ, SB_VERT, SB_CTL, SB_BOTH
    gui_lock();
    Win *w = win_get(h); u32 st = w ? w->style : 0; const u32 bits = which == 0 ? WS_HSCROLL : which == 1 ? WS_VSCROLL : which == 3 ? WS_HSCROLL | WS_VSCROLL : 0; const bool ctl = w && (which == 2 || !nc_bars(w));
    if (w && !ctl) w->style = on ? st | bits : st & ~bits;
    const bool flip = w && w->style != st;
    gui_unlock();
    if (ctl) show_window(h, on ? 5 : 0);
    else if (flip) set_pos(h, 0, 0, 0, 0, 0, NOSIZE | NOMOVE | NOZORDER | NOACTIVATE | FRAMECHANGED);
}
static int bar_set(u32 h, int which, const ScrollInfo *i, bool redraw) {
    gui_lock();
    Win *w = win_get(h); Bar *b = bar_of(w, which);
    if (!b || !i) { gui_unlock(); return 0; }
    const Bar was = *b;
    if (i->mask & 1) b->min = i->min, b->max = MAX(i->max, i->min);
    if (i->mask & 2) b->page = (int)MIN(i->page, (u32)MAX(b->max - b->min + 1, 0));
    if (i->mask & 4) b->pos = i->pos;
    b->pos = MIN(MAX(b->pos, b->min), MAX(bar_top(b), b->min));
    b->used = true;
    const int r = b->pos; const bool ctl = which == 2 || !nc_bars(w), need = bar_top(b) > b->min, same = !memcmp(&was, b, sizeof(was)); const u32 bit = which == 1 ? WS_VSCROLL : WS_HSCROLL; const bool has = w->style & bit;
    if (i->mask & 8) b->dim[0] = b->dim[1] = !need; else if (i->mask & 3 && need) b->dim[0] = b->dim[1] = false; // SIF_DISABLENOSCROLL
    gui_unlock();
    if (!ctl && i->mask & 3 && !(i->mask & 8) && has != need) { bar_show(h, which, need); return r; }
    if (redraw && !same) bar_redraw(h, which);
    return r;
}
API(user32_SetScrollInfo) { return P(ScrollInfo, 2) ? (u32)bar_set(U32(0), I32(1), P(ScrollInfo, 2), U32(3)) : 0; }
API(user32_GetScrollInfo) { gui_lock(); const Bar *b = bar_of(win_get(arg(c, 0)), I32(1)); ScrollInfo *i = P(ScrollInfo, 2); if (b && i) { if (i->mask & 1) i->min = b->min, i->max = b->max; if (i->mask & 2) i->page = (u32)b->page; if (i->mask & 4) i->pos = b->pos; if (i->mask & 16) i->track = capture && capture->h == U32(0) ? b->track : b->pos; } gui_unlock(); return b && i; }
API(user32_SetScrollPos) { gui_lock(); const Bar *b = bar_of(win_get(arg(c, 0)), I32(1)); const int old = b ? b->pos : 0; gui_unlock(); const ScrollInfo i = { 28, 4, 0, 0, 0, I32(2), 0 }; bar_set(U32(0), I32(1), &i, U32(3)); return (u32)old; }
API(user32_GetScrollPos) { gui_lock(); const Bar *b = bar_of(win_get(arg(c, 0)), I32(1)); const int r = b ? b->pos : 0; gui_unlock(); return (u32)r; }
API(user32_SetScrollRange) { const ScrollInfo i = { 28, 1, I32(2), I32(3), 0, 0, 0 }; bar_set(U32(0), I32(1), &i, U32(4)); return win_get(arg(c, 0)) != NULL; }
API(user32_GetScrollRange) { gui_lock(); const Bar *b = bar_of(win_get(arg(c, 0)), I32(1)); if (b) *P(i32, 2) = b->min, *P(i32, 3) = b->max; gui_unlock(); return b != NULL; }
API(user32_ShowScrollBar) { if (!win_get(arg(c, 0))) return 0; bar_show(U32(0), I32(1), U32(2)); return 1; }
API(user32_EnableScrollBar) {
    const u32 h = U32(0), which = U32(1), dim = U32(2); bool any = false;
    gui_lock();
    Win *w = win_get(h);
    for (int k = 0; w && k < 2; k++) if (which == 3 || which == 2 ? (which == 3 || !k) : which == (u32)k) { Bar *b = bar_of(w, which == 2 ? 2 : k); any |= b->dim[0] != (dim & 1) || b->dim[1] != (dim >> 1 & 1); b->dim[0] = dim & 1; b->dim[1] = dim >> 1 & 1; }
    gui_unlock();
    if (any) { bar_redraw(h, 0); bar_redraw(h, 1); }
    return any;
}
API(user32_GetScrollBarInfo) { // (hwnd, OBJID_VSCROLL -5, HSCROLL -6, CLIENT -4, *SCROLLBARINFO)
    u32 *o = P(u32, 2); const i32 id = I32(1);
    gui_lock();
    Win *w = win_get(arg(c, 0));
    if (w && o) {
        const bool vert = id == -5 || (id == -4 && w->style & 1); const Rect s = screen_rect(w), box = id == -4 ? (Rect){ 0, 0, width(s), height(s) } : bar_box(w, vert); const Bar *b = id == -4 ? &w->bar[0] : &w->bar[vert]; const BarGeo g = bar_geo(b, box, vert); const Rect at = rect_move(box, s.l, s.t);
        memset(o + 1, 0, 56); memcpy(o + 1, &at, 16); o[5] = (u32)g.arrow; o[6] = (u32)g.at; o[7] = (u32)(g.at + g.thumb); o[9] = rect_empty(box) ? 0x8000 : g.on ? 0 : 1;
    }
    gui_unlock();
    return w && o;
}

// ==== móc ====
static u64 hook_add(Cpu *c, int kind, u64 proc, u32 tid) {
    if (kind < H_MSGFILTER || kind > H_MOUSE_LL || kind == 0 || kind == 1 || !proc) { set_err(c, kind == 0 || kind == 1 ? 5 : proc ? 1426 : 1427); return 0; } // ghi và phát lại nhật ký: không cho
    Hook *k = calloc(1, sizeof(*k)); Queue *q = queue();
    if (!k) return 0;
    gui_lock();
    *k = (Hook){ .next = hooks[kind + 1], .h = hook_ids++, .tid = tid, .kind = kind, .proc = proc, .q = q };
    hooks[kind + 1] = k;
    gui_unlock();
    return k->h;
}
API(user32_SetWindowsHookExW) { if (!U32(3) && !arg(c, 2) && P(void, 1) && I32(0) > 1 && I32(0) < H_KEYBOARD_LL) { set_err(c, 1428); return 0; } return hook_add(c, I32(0), arg(c, 1), U32(3)); }
API(user32_SetWindowsHookW) { return hook_add(c, I32(0), arg(c, 1), self->id); }
static bool hook_drop(u32 h, int kind, u64 proc) { // giữ ô lại vì có thể đang chạy trong nó; dọn khi không còn móc sống nào cùng loại
    bool hit = false;
    gui_lock();
    for (int i = 0; i < H_KINDS && !hit; i++) for (Hook *k = hooks[i]; k && !hit; k = k->next) if (!k->dead && (h ? k->h == h : k->kind == kind && k->proc == proc)) k->dead = hit = true;
    for (int i = 0; i < H_KINDS; i++) { bool live = false, busy = false; for (Hook *k = hooks[i]; k; k = k->next) { live |= !k->dead; for (Queue *q = queues; q; q = q->next) busy |= q->hook_at == k->h; } if (!live && !busy) while (hooks[i]) { Hook *k = hooks[i]; hooks[i] = k->next; free(k); } }
    gui_unlock();
    return hit;
}
API(user32_UnhookWindowsHookEx) { const bool ok = hook_drop(U32(0), 0, 0); if (!ok) set_err(c, 1404); return ok; }
API(user32_UnhookWindowsHook) { return hook_drop(0, I32(0), arg(c, 1)); }
API(user32_CallNextHookEx) {
    Queue *q = queue(); const u32 at = q->hook_at;
    gui_lock();
    for (int i = 0; i < H_KINDS; i++) for (Hook *k = hooks[i]; k; k = k->next) if (k->h == at) {
        Hook *n = hook_from(k->kind, at, k->kind >= H_KEYBOARD_LL ? 0 : self->id);
        if (!n) { gui_unlock(); return 0; }
        return hook_run(n, I32(1), arg(c, 2), arg(c, 3));
    }
    gui_unlock();
    return 0;
}
API(user32_CallMsgFilterW) { const int code = I32(1); return hook_call(H_SYSMSGFILTER, code, 0, arg(c, 0)) || hook_call(H_MSGFILTER, code, 0, arg(c, 0)); }

// ==== con nháy ====
API(user32_CreateCaret) { // (hwnd, bitmap, rộng, cao)
    const u32 h = U32(0); const u64 bm = arg(c, 1); int w = I32(2), k = I32(3);
    gui_lock();
    const Surf *s = bm > 1 ? surf_from_bitmap(bm) : NULL;
    if (s) w = s->w, k = s->h;
    const bool ok = win_get(h) != NULL;
    if (ok) caret.h = h, caret.r = (Rect){ 0, 0, MAX(w, 1), MAX(k, 1) }, caret.hidden = 1, caret.since = screen_ms();
    gui_unlock();
    return ok;
}
static void caret_moved(void) { caret.since = screen_ms(); desk_stale = pend.dirty = true; Win *w = win_get(caret.h); if (w) wake(w->q); }
static void caret_place(u32 h, int x, int y, int w, int k) { gui_lock(); caret.h = h; caret.r = (Rect){ x, y, x + w, y + k }; caret.hidden = 0; caret_moved(); gui_unlock(); } // cho ô nhập dựng sẵn
API(user32_DestroyCaret) { gui_lock(); const bool ok = caret.h != 0; caret.h = 0; desk_stale = pend.dirty = true; gui_unlock(); return ok; }
API(user32_SetCaretPos) { gui_lock(); caret.r = rect_move(caret.r, I32(0) - caret.r.l, I32(1) - caret.r.t); if (caret.h) caret_moved(); gui_unlock(); return 1; }
API(user32_GetCaretPos) { gui_lock(); *P(Pt, 0) = (Pt){ caret.r.l, caret.r.t }; gui_unlock(); return 1; }
API(user32_ShowCaret) { gui_lock(); const bool ok = caret.h && (!U32(0) || U32(0) == caret.h); if (ok && caret.hidden > 0 && --caret.hidden == 0) caret_moved(); gui_unlock(); return ok; }
API(user32_HideCaret) { gui_lock(); const bool ok = caret.h && (!U32(0) || U32(0) == caret.h); if (ok && caret.hidden++ == 0) desk_stale = pend.dirty = true; gui_unlock(); return ok; }

// ==== mặt bàn chung: thư từ tiến trình khác ====
static u64 ban_run(Sent *s, Win *w) { // trên luồng có cửa sổ, không giữ khoá
    BanCall k; ban_view(s->ban - 1, &k);
    if (!w) return 0;
    switch (s->msg) {
    case BAN_ACTIVATE: if (w->style & WS_MINIMIZE) show_window(s->h, 9); else activate(s->h, false); return 1;
    case BAN_SHOW: return show_window(s->h, (int)s->wp);
    case BAN_RETURN: { // Revalidate after crossing the GUI thread's message queue.
        gui_lock();
        const bool eligible = win_get(s->h) == w && !w->dying && !shown(w);
        const bool minimized = eligible && (w->style & WS_MINIMIZE);
        gui_unlock();
        if (!eligible || !ban_take_return(s->h, s->wp)) return 0;
        // Use the taskbar restore path even without desktop chrome. A hidden
        // browser can issue WM_PAINT but leave its renderer suspended until
        // the iconic -> restored transition. Never repeat a minimize.
        if (!minimized) {
            show_window(s->h, 7); // SW_SHOWMINNOACTIVE
        }
        gui_lock();
        const bool iconic = win_get(s->h) == w && !w->dying && (w->style & WS_MINIMIZE);
        gui_unlock();
        if (iconic) show_window(s->h, 9); // SW_RESTORE
        return iconic;
    }
    case BAN_POS: { i32 v[5]; memcpy(v, k.data, sizeof v); return set_pos(s->h, s->wp, v[0], v[1], v[2], v[3], (u32)v[4]); }
    case BAN_LEAVE: // cửa sổ s->wp của tiến trình khác vừa lên trước
        if (!ban_foreign(ban_active())) return 0; // mình vừa giành lại
        gui_lock(); memset(async_keys, 0, sizeof async_keys); capture = NULL; gui_unlock(); // phím đang giữ sẽ nhả ở nơi khác
        activate(0, false);
        return 1;
    case WM_SETTEXT: return gui_send(s->h, s->msg, s->wp, k.len ? (u64)k.data : 0, s->uni);
    case WM_GETTEXT: return gui_send(s->h, s->msg, MIN(s->wp, (u64)BAN_DATA / 4), (u64)k.data, s->uni);
    case WM_COPYDATA: { // chép vào vùng của tiến trình này: EXE 32 bit không với tới vùng chung
        struct { u64 tag; u32 n, pad; u64 p; } d = { 0 }; u64 n = 0; void *own = NULL;
        if (k.len < 16) return 0;
        memcpy(&d.tag, k.data, 8); memcpy(&n, k.data + 8, 8); n = MIN(n, (u64)k.len - 16);
        if (n && !(own = proc_alloc(n, false))) return 0;
        if (n) memcpy(own, k.data + 16, n);
        d.n = (u32)n; d.p = (u64)own;
        const u64 r = gui_send(s->h, s->msg, s->wp, (u64)&d, s->uni);
        if (own) proc_free(own);
        return r; }
    default: return gui_send(s->h, s->msg, s->wp, s->lp, s->uni);
    }
}
void ban_on_post(const BanPost *m) { if (m->h) gui_post(m->h, m->msg, m->wp, m->lp); else { gui_lock(); for (Queue *q = queues; q; q = q->next) if (q->tid == m->tid) { post(q, 0, m->msg, m->wp, m->lp); break; } gui_unlock(); } }
void ban_on_call(int n) {
    BanCall k; ban_view(n, &k);
    gui_lock();
    Win *w = win_get(k.h); Sent *s = w ? calloc(1, sizeof(*s)) : NULL;
    if (s) { *s = (Sent){ .ban = n + 1, .h = k.h, .msg = k.msg, .wp = k.wp, .lp = k.lp, .uni = k.uni, .nowait = !k.wait, .lost = true }; enqueue_sent(w->q, s); }
    gui_unlock();
    if (!s) ban_reply(n, 0);
}
static void mode_apply(int w, int h, bool far) { // far: tiến trình khác đổi. Luồng nghe không gọi được mã Windows nên chỉ xếp thư
    u32 list[256]; int n = 0;
    gui_lock();
    if (w == screen_w && h == screen_h) { gui_unlock(); return; }
    screen_w = w; screen_h = h;
    changed();
    if (!far) move_cursor(cursor.x, cursor.y);
    for (Win *t = tops; t && n < 256; t = t->next) list[n++] = t->h;
    for (int i = 0; i < n && far; i++) { Win *t = win_get(list[i]); Sent *s = calloc(1, sizeof(*s)); if (s) { *s = (Sent){ .h = list[i], .msg = WM_DISPLAYCHANGE, .wp = 32, .lp = pack(w, h), .uni = true, .nowait = true }; enqueue_sent(t->q, s); } }
    gui_unlock();
    for (int i = 0; i < n && !far; i++) tell(list[i], WM_DISPLAYCHANGE, 32, pack(w, h));
}
void ban_on_mode(int w, int h) { mode_apply(w, h, true); }

// ==== cửa cho nt_gui.c ====
void gui_set_mode(int w, int h) { if (ban_on) ban_mode(w, h); mode_apply(w, h, false); }
API(user32_SetMenu) { u32 h = U32(0); gui_lock(); Win *w = win_get(h); const bool ok = w && !(w->style & WS_CHILD); if (ok) w->menu = arg(c, 1); gui_unlock(); return ok && set_pos(h, 0, 0, 0, 0, 0, NOSIZE | NOMOVE | NOZORDER | NOACTIVATE | FRAMECHANGED); }
API(user32_GetWindowInfo) { // WINDOWINFO
    gui_lock();
    Win *w = win_get(arg(c, 0)); u8 *o = P(u8, 1);
    if (w && o) {
        Pt p = client_org(w); Rect r[2] = { screen_rect(w), rect_move(client_box(w), p.x, p.y) };
        u32 b = (u32)win_frame(w).l, v[6] = { w->style, w->ex, active == w, b, b, 0x05000000 };
        memcpy(o + 4, r, 32); memcpy(o + 36, v, 24);
    }
    gui_unlock();
    return w && o;
}
API(user32_GetGUIThreadInfo) { u8 *o = P(u8, 1); gui_lock(); u64 v[3] = { active ? active->h : 0, focus ? focus->h : 0, capture ? capture->h : 0 }; const u64 ch = caret.h; const Rect cr = caret.r; gui_unlock(); memset(o + 4, 0, 68); memcpy(o + 8, v, 24); memcpy(o + 48, &ch, 8); memcpy(o + 56, &cr, 16); if (ch) o[4] = 1; return 1; }

#define GUI_PARTS
#include "nt_ctl.c"
#include "nt_menu.c"
#include "nt_dlg.c"
#include "nt_mdi.inc"
