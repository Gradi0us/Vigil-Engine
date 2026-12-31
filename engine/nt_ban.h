// Mặt bàn chung (công tắc ban.chung): cửa sổ của mọi tiến trình cùng nằm trên một màn hình.
//
//   Một vùng nhớ chung do tiến trình chủ mở, con thừa kế qua VIGIL_BAN=<fd>. Trong đó có bảng cửa sổ cấp cao nhất, thứ tự trước sau,
//   thư đặt, thư gửi có trả lời, thao tác của người dùng, và ảnh của từng cửa sổ. Chủ ghép ảnh lên màn hình và chia thao tác về đúng tiến trình.
//   nt_ban.c chỉ lo vùng chung, không biết gì về Win; nt_user.c lo phần cửa sổ của tiến trình mình.
#pragma once
#ifndef GUI_INTERNAL
#define GUI_INTERNAL
#endif
#include "screen.h"

enum { BAN_PROCS = 32, BAN_WINS = 256, BAN_SHAPE = 24, BAN_DATA = 1 << 20, BAN_MAX_W = 3840, BAN_MAX_H = 2160 };
enum { BAN_SHOWN = 1, BAN_KEYED = 2, BAN_PIXEL = 4, BAN_SHAPED = 8, BAN_UNI = 16, BAN_TOP = 32, BAN_MSG = 64 }; // BanWin.flags
enum { BAN_ACTIVATE = 0x7f000001, BAN_LEAVE, BAN_SHOW, BAN_POS, BAN_RETURN };                    // thư nội bộ: msg của ban_call, ngoài dải của Windows
bool ban_take_return(u32 h, u64 ticket);
void ban_tray_destroy(u32 h);

typedef struct {
    u32 h, pid, tid, owner, style, ex, flags, key, alpha;
    Rect wr, cr;                                    // toạ độ màn hình
    int shape_n; Rect shape[BAN_SHAPE];             // toạ độ cửa sổ
    u16 title[256], cls[128];
} BanWin;
typedef struct { u32 h, tid, msg; u64 wp, lp; } BanPost;
typedef struct { u32 h, msg; bool uni, wait; u64 wp, lp; int len; u8 *data; } BanCall; // data nằm trong vùng chung, BAN_DATA byte

extern int ban_slot;                                // ô của tiến trình này, nằm trong số hiệu cửa sổ
static inline bool ban_foreign(u64 h) { return ban_on && (u32)h && (u32)h >> 26 < BAN_PROCS && (int)((u32)h >> 26) != ban_slot && (u32)h >> 16 && ((u32)h & 0xffff) >= 0x100; }

bool ban_get(u32 h, BanWin *o);
bool ban_bind_visual(u32 child, u32 parent, u32 *old);
bool ban_publish_visual(u32 child, u32 root, const u32 *px, int w, int h, int pitch);
bool ban_child_put(const BanWin *w);
void ban_put(const BanWin *w);                      // thêm hoặc sửa cửa sổ của mình
void ban_drop(u32 h);
void ban_reparent(u32 h);  // same HWND, keep its child visual registrations
void ban_order(const u32 *mine, int n, u32 raised); // thứ tự các cửa sổ của mình, trên cùng đứng đầu. raised: vừa được đưa lên trước mọi tiến trình
int ban_list(u32 *o, int max);                      // mọi cửa sổ, trên cùng đứng đầu
u32 ban_at(int x, int y);
u32 ban_active(void);
u32 ban_set_active(u32 h, u32 from);                // from khác 0: chỉ đổi khi đang là nó. Trả về cửa sổ trước đó
void ban_picture(u32 h, const u32 *px, int w, int h_, int pitch, const Rect *caret); // caret: chỗ đảo màu, NULL nếu không có
void ban_changed(void);                             // báo chủ ghép lại
u32 ban_count(void);                                // tăng mỗi khi mặt bàn đổi
bool ban_auto(void);                                // không có ai bấm: hộp thoại tự trả lời
void ban_compose(u32 *px, int w, int h);
Pt ban_cursor(void); void ban_set_cursor(Pt p);
void ban_mode(int w, int h);                        // chương trình đổi độ phân giải

bool ban_post(const BanPost *m);                    // h hoặc tid của tiến trình khác
int ban_call(u32 h, u32 msg, u64 wp, u64 lp, bool uni, bool wait, const void *data, int len); // -1: không gửi được
int ban_poll(int call, u64 *r);                     // 1 xong, 0 còn chờ, -1 bên kia đã chết
const u8 *ban_data(int call);
void ban_free(int call);                            // người gửi thôi chờ; ô chỉ trống khi bên nhận cũng xong
void ban_view(int call, BanCall *o);
void ban_reply(int call, u64 r);                    // mỗi thư nhận được phải trả lời đúng một lần

// nt_user.c, gọi từ luồng nghe của nt_ban.c. Không giữ khoá nào
void ban_on_post(const BanPost *m);
void ban_on_call(int call);
void ban_on_mode(int w, int h);
