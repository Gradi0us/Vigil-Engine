// Màn hình ảo của Vigil Engine 5.0: một mặt 32 bit BGRX, mọi khung đi qua sổ khung và nhịp trình của ../core/nhip.
// Phần đầu là thứ một backend (headless, Android...) cần. Phần GUI_INTERNAL chỉ dành cho nt_gui.c, nt_user.c, nt_gdi.c, screen.c.
#pragma once
#include "nt.h"
#include "nhip.h"

typedef enum { SE_NONE, SE_KEY, SE_MOVE, SE_RELATIVE, SE_BUTTON, SE_WHEEL, SE_TEXT, SE_CLOSE } ScreenEventType;
typedef struct {
    u8 type, button;  // button: 0 trái, 1 phải, 2 giữa, 3 X1, 4 X2
    bool down;
    u16 key;          // mã phím ảo của Windows (VK_*)
    i32 x, y;         // SE_MOVE, SE_BUTTON: toạ độ màn hình ảo. SE_RELATIVE: độ dời
    i32 wheel;        // bội của 120
    u32 ch;           // SE_TEXT: một ký tự Unicode từ bàn phím mềm
} ScreenEvent;

typedef struct {
    bool (*open)(int w, int h);                                             // gọi một lần, ngay trước khung đầu tiên
    void (*present)(const u32 *px, int w, int h, int pitch, u64 frame);     // pitch tính bằng byte. w, h có thể đổi khi game đổi độ phân giải
    bool (*poll)(ScreenEvent *e);                                           // false: hết sự kiện. Gọi khi đang giữ khoá, nên không được chặn
} ScreenBackend;

extern const ScreenBackend screen_headless;
#ifdef __ANDROID__
extern const ScreenBackend screen_android;                                  // screen_android.c, viết sau
#endif
extern const ScreenBackend *screen_backend;                                 // đổi trước khi chương trình tạo cửa sổ
extern int screen_poll_ms;                                                  // luồng đang chờ thông điệp tự dậy hỏi sự kiện sau chừng này
bool screen_pad_read(int index, u32 *packet, void *xinput_gamepad);          // tay cầm số 0..3: kịch bản VIGIL_INPUT trước, rồi tới vigil_pad_read của máy. false: chưa cắm
void screen_pad_rumble(int index, u16 low, u16 high);
void gui_filled(u64 hwnd);                                                  // vùng client của cửa sổ này đang được kéo kín màn hình: điểm chạm phải quy về nó. 0: thôi
void screen_wake(void);                                                     // backend gọi khi vừa có sự kiện mới
extern void (*audio_sink)(const void *pcm, u32 bytes, u32 hz, u32 channels, u32 bits); // NULL: im lặng, waveOut vẫn chạy đúng nhịp

extern nhip_ledger *screen_ledger;
u64 screen_clock(void);                                                     // đồng hồ của sổ: CNTVCT_EL0 trên ARM64

void gui_exit_report(void);                                                 // process_exit gọi: đẩy khung cuối, in thống kê
void gui_thread_exit(Thread *t);                                            // luồng sắp tắt: huỷ cửa sổ và hàng đợi của nó. Gọi khi self vẫn là t
// Cho DXGI, OpenGL, Vulkan sau này: chép một ảnh vào vùng client rồi trình. Ảnh khác cỡ thì tự co giãn.
bool gui_present_image(u64 hwnd, const u32 *px, int w, int h, int pitch);

// Mặt bàn chung (nt_ban.c), phần mà lớp vỏ của máy cần
void ban_input(void);                               // backend của chủ vừa có thao tác
extern bool ban_on;
u64 ban_begin_launch(void);                         // recent foreground owner in single-app sessions
void ban_end_launch(u64 ticket, u32 code);
void ban_kid(int pid);                              // chủ vừa mở tiến trình con
bool ban_linger(bool cut);                          // chủ sắp thoát: còn tiến trình khác trên mặt bàn không. cut: đóng hết
void ban_init(void);                                // gọi một lần trước cửa sổ đầu tiên

// Mặt bàn không có EXE nào ở tiến trình chủ (android/man_nen.c)
u32 ban_wait(u32 seen, int ms);                     // chờ danh sách cửa sổ đổi, trả về số đếm mới
int ban_rows(char *out, int cap);
int ban_tray_rows(char *out, int cap);
bool ban_tray_select(u32 cookie);
bool ban_thumb(u32 h, u32 *px, int w, int k);
bool ban_wall(const u32 *px, int w, int h);         // hình nền, cỡ bằng màn hình ảo
int ban_alive(void);                                // số tiến trình khác đang trên mặt bàn
enum { BAN_DO_FRONT, BAN_DO_SMALL, BAN_DO_FULL, BAN_DO_CLOSE, BAN_DO_KILL, BAN_DO_PLACE, BAN_DO_HOLD, BAN_DO_FREE };
void ban_do_rect(u32 h, int what, int l, int t, int r, int b);

#ifdef GUI_INTERNAL
#define API(n) u64 n(__attribute__((unused)) Cpu *c)
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

typedef struct { i32 l, t, r, b; } Rect;            // đúng bố cục RECT
typedef struct { i32 x, y; } Pt;                    // đúng bố cục POINT
typedef struct { int n, cap; Rect *r; } Rgn;        // các hình chữ nhật không đè nhau

enum { F1, F4, F8, F555, F565, F24, F32, FMASK16, FMASK32 };
enum { MAXW = 16384 };
typedef struct Surf {
    _Atomic int ref;
    int w, h, pitch;                                // pitch âm: hàng đầu nằm cuối vùng nhớ (DIB từ dưới lên)
    u8 *top;                                        // hàng trên cùng
    void *mem; u64 mapped;                          // mapped > 0: cấp bằng vg_alloc
    u8 fmt, bpp;
    bool bottom_up;
    int ncol;
    u32 pal[256];                                   // 0x00RRGGBB
    u32 mask[3];
} Surf;

// ---- screen.c ----
extern int screen_w, screen_h;
extern int screen_top;                                                      // VIGIL_KHUNG: app vẽ thanh menu cao chừng này ở trên, cửa sổ dùng khung sáng bo góc. 0: khung thường
void screen_init(void);
void screen_touch(void);                            // chương trình bắt đầu làm khung kế tiếp
void screen_show(const u32 *px, int w, int h, int pitch);
void screen_idle(void);                             // chương trình đang ngồi chờ: đồng hồ kịch bản vẫn trôi
bool screen_auto(void);                             // hộp thoại chặn phải tự trả lời vì không có ai bấm
double screen_ms(void);                             // CLOCK_MONOTONIC, mili giây
u64 screen_frames(void);
bool screen_write(const char *path, const u32 *px, int w, int h, int pitch);

// ---- nt_gdi.c ----
void gui_lock(void);                                // khoá chung, vào lại được. Không bao giờ giữ khi gọi mã Windows
void gui_unlock(void);
void rgn_free(Rgn *g);
void rgn_set(Rgn *g, Rect r);
void rgn_copy(Rgn *g, const Rgn *s);
void rgn_and_rect(Rgn *g, Rect r);
void rgn_sub_rect(Rgn *g, Rect r);
void rgn_and(Rgn *g, const Rgn *s);
void rgn_sub(Rgn *g, const Rgn *s);
void rgn_or(Rgn *g, const Rgn *s);
void rgn_offset(Rgn *g, int dx, int dy);
Rect rgn_box(const Rgn *g);
static inline bool rect_empty(Rect r) { return r.l >= r.r || r.t >= r.b; }
static inline Rect rect_and(Rect a, Rect b) { return (Rect){ MAX(a.l, b.l), MAX(a.t, b.t), MIN(a.r, b.r), MIN(a.b, b.b) }; }
static inline Rect rect_or(Rect a, Rect b) { return rect_empty(a) ? b : rect_empty(b) ? a : (Rect){ MIN(a.l, b.l), MIN(a.t, b.t), MAX(a.r, b.r), MAX(a.b, b.b) }; }
static inline Rect rect_move(Rect r, int x, int y) { return (Rect){ r.l + x, r.t + y, r.r + x, r.b + y }; }
static inline bool rect_has(Rect r, int x, int y) { return x >= r.l && x < r.r && y >= r.t && y < r.b; }
static inline u32 rgb_pix(u32 c) { return (c & 0xff) << 16 | (c & 0xff00) | (c >> 16 & 0xff); } // COLORREF <-> điểm ảnh

Surf *surf_new(int w, int h);                       // 32 bit, toàn 0
Surf *surf_ref(Surf *s);
void surf_unref(Surf *s);
Surf *surf_from_bitmap(u64 hbitmap);                // không tăng ref
u64 gdi_window_dc(u32 hwnd, bool whole, const Rgn *clip); // clip: vùng cần vẽ theo toạ độ client, NULL nếu không có
void gdi_free_dc(u64 hdc);
u32 gdi_dc_window(u64 hdc);
u32 gdi_window_from_dc(u64 hdc, u32 desktop);
bool gdi_dc_painting(u64 hdc);                       // DC của BeginPaint
bool gdi_dc_reset(u64 hdc);                         // ReleaseDC: true nếu DC đã vẽ gì vào cửa sổ
u64 gdi_stock(int i);
u64 gdi_sys_brush(int i);                           // COLOR_*
extern const u32 sys_color[31];
void gdi_fill(u64 hdc, Rect r, u64 brush);
void gdi_fill_color(u64 hdc, Rect r, u32 colorref);
void gdi_text(u64 hdc, int x, int y, const u16 *s, int n, u32 colorref); // nền trong suốt
int gdi_draw_text(u64 hdc, const u16 *s, int n, Rect *r, u32 flags);
Pt gdi_text_size(u64 hdc, const u16 *s, int n);
typedef struct { int height, ascent, ave; } FontInfo;
FontInfo gdi_font_info(u64 hfont);                  // 0: phông mặc định của hệ thống
int gdi_measure(u64 hfont, const u16 *s, int n, int *adv); // bề rộng chuỗi, không cần DC; adv: bề rộng từng ký tự, NULL nếu không cần
u64 gdi_select(u64 hdc, u64 obj);
void gdi_text_color(u64 hdc, u32 colorref);
void gdi_blit_bitmap(u64 hdc, u64 hbitmap, Rect to);
u64 gdi_bitmap_from_dib(const void *dib, u64 bytes); // BITMAPINFO kèm điểm ảnh, như trong tài nguyên
void gdi_draw_surf(u64 hdc, const Surf *s, Rect to, bool alpha);
void surf_stretch(Surf *d, Rect to, const Surf *s, bool smooth);
Surf *surf_from_dib(const void *dib, u64 bytes, bool icon); // icon: ảnh XOR kèm mặt nạ AND, trả về 32 bit có alpha nhân sẵn

bool gdi_dc_surf(u64 hdc, Surf **s, Pt *org);
bool gdi_rgn_copy(u64 hrgn, Rgn *o);
void gdi_rgn_store(u64 hrgn, Rect r);
u64 gdi_bitmap_of(Surf *s);                         // nhận luôn lượt giữ của s
void gdi_label(u64 hdc, const u16 *s, Rect r, u32 flags, u32 colorref); // color ~0: màu mà WM_CTLCOLOR* đã đặt
void gdi_paint_clip(u64 hdc, const Rgn *clip);      // DC riêng của cửa sổ (CS_OWNDC) trong lúc BeginPaint; NULL: thôi
pthread_mutex_t *gui_mutex(void);
u64 gdi_font_make(const char *face, int height, int weight, bool underline); // phông của engine, không bao giờ bị xoá
void gdi_rgn_put(u64 hrgn, const Rgn *g);
void gdi_clip_out(u64 hdc, const Rgn *g);
void gdi_copy_dc(u64 to, int x, int y, int w, int h, u64 from);
void gdi_copy_within(u64 hdc, Rect to, Pt from);
void gdi_focus(u64 hdc, Rect r);                    // khung chấm
void gdi_disc(u64 hdc, Rect r, u32 colorref);       // hình tròn đặc, viền mịn
u32 gdi_text_color_of(u64 hdc);
void gdi_back_color(u64 hdc, u32 colorref);
void gdi_draw_bitmap(u64 hdc, u64 hbitmap, Rect to); // theo alpha nếu ảnh có
void gdi_draw_part(u64 hdc, const Surf *s, Rect from, Rect to, u32 level);

// ---- nt_user.c ----
extern u32 win_gen;                                 // tăng mỗi khi vị trí, thứ tự, hay trạng thái hiện của cửa sổ đổi
bool win_target(u32 hwnd, bool whole, Surf **s, Pt *org, Pt *size, Rgn *vis); // gọi khi giữ khoá. vis theo toạ độ của Surf
void win_blit_begin(u32 hwnd, u64 hdc, i64 area);   // sắp chép đè một ảnh lớn: khung trước, nếu còn treo, đã xong
void win_drawn(u32 hwnd, u64 hdc, i64 area, bool blit);
void win_flush(bool all);                           // trình khung còn treo; all: cả thay đổi nhỏ
bool win_rects(u64 hwnd, Rect *window, Rect *client); // theo toạ độ màn hình
void gui_wake_all(void);
u64 kcall(const char *name, int n, ...);            // gọi một hàm kernel32 của engine; mọi tham số phải là u64
u64 gcall(u64 fn, int n, ...);                      // gọi mã Windows trên luồng này. Không được giữ khoá
u64 gui_send(u64 hwnd, u32 msg, u64 wp, u64 lp, bool uni); // SendMessage; uni: chuỗi trong lp là UTF-16
bool gui_post(u64 hwnd, u32 msg, u64 wp, u64 lp);
bool gui_client_size(u64 hwnd, int *w, int *h);
bool gui_post_thread(u32 tid, u32 msg, u64 wp, u64 lp);
const u8 *gui_keys(void);                           // trạng thái phím theo thông điệp đã lấy
void gui_set_mode(int w, int h);                    // đổi cỡ màn hình ảo và báo WM_DISPLAYCHANGE
enum { STD_CURSOR = 0x30000, STD_ICON = 0x20000, DESKTOP = 0x10010 };
// chữ
u16 *wdup(const u16 *s);
u16 *a2wdup(const char *s);
char *w2adup(const u16 *s);
u16 wlow(u16 c);
u16 wup(u16 c);
bool wsame(const u16 *a, const u16 *b);             // không phân biệt hoa thường
u16 *text_arg(u64 p, bool wide);                    // tham số chuỗi -> UTF-16 cấp mới, NULL nếu p = 0
u64 text_give(const u16 *s, u64 out, int cap, bool wide); // chép ra bộ đệm của chương trình, trả về số ký tự

// ---- nt_gui.c ----
bool thread_start_host(void (*fn)(void *), void *arg); // nt_thread.c: luồng máy có đủ TEB và ngăn xếp để gọi mã Windows
const u8 *gui_resource(u64 inst, u32 type, u64 name, bool wide, u32 *size);
u8 *gui_inflate(const u8 *src, u64 n, u64 limit, u64 *out_n); // DEFLATE trần
Surf *surf_from_png(const u8 *p, u64 n);            // alpha đã nhân sẵn
u64 gui_load_icon(u64 inst, u64 name);              // name: số hoặc chuỗi UTF-16. 0 nếu EXE không có
u64 gui_load_bitmap(u64 inst, u64 name);
void gui_icon_size(u64 hicon, int *cx, int *cy);
void gui_icon_draw(u64 hdc, u64 hicon, Rect to);
const Surf *gui_cursor_pic(u64 hcursor, Pt *hot);   // giữ khoá khi gọi và khi dùng
Surf *gui_icon_surf(u64 hicon);                     // như trên
u64 gui_icon_from(Surf *s);                         // nhận luôn lượt giữ của s; ảnh có alpha nhân sẵn
bool gui_command_off(u64 hwnd, u32 id);             // nt_menu.c: lệnh này đang mờ trong menu của cửa sổ
bool clip_text(u16 **out);
void clip_put(const u16 *s, int n);
#endif
