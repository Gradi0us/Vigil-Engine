// Màn hình thật trên Android: chép màn hình ảo vào ANativeWindow, và hàng đợi thao tác từ app.
// Phần cứng phóng ảnh từ độ phân giải của chương trình lên cỡ mặt vẽ; xoay máy và giữ tỉ lệ là việc của app.
#include "screen.h"
#include "../engine/picture.h"
#include "vigil_android.h"
#include "tap_pad.h"
#include "../engine/frame_log.h"
#include <android/native_window.h>
#include <time.h>

extern int screen_w, screen_h;                      // cỡ màn hình ảo hiện tại (screen.c)

// ---- mặt vẽ ----
static pthread_mutex_t win_mu = PTHREAD_MUTEX_INITIALIZER;
static ANativeWindow *win;
static _Atomic bool detached; // only after Android has withdrawn an existing surface
bool gui_native_occluded(void);
bool gui_native_occluded(void) {
    return atomic_load_explicit(&detached, memory_order_acquire);
}
bool gui_native_matches(const void *window);
bool gui_native_matches(const void *window) {
    pthread_mutex_lock(&win_mu);
    bool match = win && window == win;
    pthread_mutex_unlock(&win_mu);
    return match;
}
static Picture picture;
static bool taken; // Vulkan đang giữ mặt vẽ, CPU không được khoá.
void gui_native_picture(void *window, Picture area);
void gui_native_picture(void *window, Picture area) {
    pthread_mutex_lock(&win_mu);
    if (taken && win == window) picture = area;
    pthread_mutex_unlock(&win_mu);
}
static bool touched;                                // CPU đã khoá mặt vẽ này: Android gắn nó với CPU tới khi bị huỷ, driver Vulkan sẽ từ chối
static bool asking;                                 // đang chờ app thay mặt vẽ mới cho Vulkan: CPU không được đụng vào mặt mới
static pthread_cond_t win_cv = PTHREAD_COND_INITIALIZER;
static void (*renew)(void *); static void *renew_who;
static u32 *last; static int last_w, last_h;        // khung cuối, để vẽ lại khi có mặt vẽ mới mà chương trình đang đứng yên
static bool relayed;                                // tiến trình con đang giữ màn hình (chuyen_man.c)
bool relay_event(const ScreenEvent *e);

static void show(void) { // giữ win_mu
    ANativeWindow_Buffer b;
    if (!win || taken || asking || !last) return;
    if (ANativeWindow_getWidth(win) <= 0 || ANativeWindow_setBuffersGeometry(win, last_w, last_h, WINDOW_FORMAT_RGBX_8888)) return;
    if (ANativeWindow_lock(win, &b, NULL)) return;  // mặt vẽ vừa mất: bỏ khung này
    touched = true;
    const int w = b.width < last_w ? b.width : last_w, h = b.height < last_h ? b.height : last_h;
    for (int y = 0; y < h; y++) memcpy((u32 *)b.bits + (size_t)y * (size_t)b.stride, last + (size_t)y * (size_t)last_w, (size_t)w * 4);
    ANativeWindow_unlockAndPost(win);
}
static bool open_screen(int w, int h) { (void)w; (void)h; return true; }
static void put_frame(const u32 *px, int w, int h, int pitch, bool from_kid) {
    pthread_mutex_lock(&win_mu);
    // A GDI repaint of the underlying HWND isn't a presented frame when a
    // native swapchain owns the output. Avoid converting an invisible bitmap.
    if (taken || (relayed && !from_kid)) { pthread_mutex_unlock(&win_mu); return; }
    relayed = from_kid;
    if (w != last_w || h != last_h) {
        u32 *p = malloc((size_t)w * (size_t)h * 4);
        if (!p) { pthread_mutex_unlock(&win_mu); return; }
        free(last); last = p; last_w = w; last_h = h;
    }
    for (int y = 0; y < h; y++) {
        const u32 *restrict s = (const u32 *)((const u8 *)px + (ptrdiff_t)y * pitch); u32 *restrict d = last + (size_t)y * (size_t)w;
        for (int x = 0; x < w; x++) d[x] = (s[x] & 0xff00) | (s[x] >> 16 & 0xff) | (s[x] & 0xff) << 16 | 0xff000000; // BGRX của Windows sang RGBX của Android
    }
    show();
    pthread_mutex_unlock(&win_mu);
    vigil_frame_shown();
}
static void present(const u32 *px, int w, int h, int pitch, u64 frame) { (void)frame; put_frame(px, w, h, pitch, false); }
void vigil_relay_frame(const u32 *px, int w, int h);
void vigil_relay_frame(const u32 *px, int w, int h) { put_frame(px, w, h, w * 4, true); }
void vigil_relay_end(void);
void vigil_relay_end(void) { pthread_mutex_lock(&win_mu); relayed = false; pthread_mutex_unlock(&win_mu); }
void vigil_surface(ANativeWindow *w) {
    if (w) ANativeWindow_acquire(w);
    pthread_mutex_lock(&win_mu);
    ANativeWindow *old = win;
    // Surface lifetime and renderer ownership are independent. Reserving the
    // new queue until Vulkan returns prevents show() binding it to the CPU
    // in the gap between surfaceChanged and the next DXGI Present.
    if (old != w) { touched = false; picture = (Picture){0}; }
    win = w;
    if (w) detached = false;
    else if (old) { detached = true; gui_filled(0); }
    show();
    pthread_cond_broadcast(&win_cv);
    pthread_mutex_unlock(&win_mu);
    if (old) ANativeWindow_release(old);
}
void *gui_native_window(u64 hwnd);
void *gui_native_window(u64 hwnd) { // nt_vk.c: mặt vẽ cho VkSurfaceKHR, chỉ cho mượn. Một cửa sổ Vulkan phủ cả màn hình, chưa ghép với cửa sổ khác
    static ANativeWindow *lent;                     // giữ hộ tới lần hỏi sau, để app thả mặt vẽ giữa chừng thì driver chưa cầm con trỏ chết
    if (ban_on) return NULL;                        // mặt bàn chung ghép bằng CPU: ảnh của game đi đường chép
    pthread_mutex_lock(&win_mu);
    if (!win && detached) {
        // Occluded applications sometimes present in a tight retry loop. Sleep
        // only while detached. Reattaching signals this condition immediately.
        struct timespec until;
        clock_gettime(CLOCK_MONOTONIC, &until);
        until.tv_nsec += 50000000;
        if (until.tv_nsec >= 1000000000) { until.tv_sec++; until.tv_nsec -= 1000000000; }
        while (!win && detached)
            if (pthread_cond_timedwait_monotonic_np(&win_cv, &win_mu, &until)) break;
    }
    if (win && touched && !taken && !asking && renew) { // CPU đã vẽ lên đây (nền cửa sổ, màn chờ): xin app mặt vẽ mới tinh rồi mới cho mượn
        struct timespec t; clock_gettime(CLOCK_REALTIME, &t); t.tv_sec += 2;
        asking = true; pthread_mutex_unlock(&win_mu); renew(renew_who); pthread_mutex_lock(&win_mu);
        while (!win || touched) if (pthread_cond_timedwait(&win_cv, &win_mu, &t)) break; // app xuống nền thì không có mặt mới: thôi chờ, đi đường chép
        asking = false;
    }
    if (win != lent) { if (lent) ANativeWindow_release(lent); if ((lent = win)) ANativeWindow_acquire(lent); }
    if (win) taken = true;
    gui_filled(win ? hwnd : 0);
    ANativeWindow *w = win;
    pthread_mutex_unlock(&win_mu);
    return w;
}

void gui_native_release(void);
void gui_native_release(void) { pthread_mutex_lock(&win_mu); taken = false; picture = (Picture){0}; gui_filled(0); show(); pthread_mutex_unlock(&win_mu); } // Vulkan không nối được hoặc đã thôi dùng: CPU vẽ tiếp
void vigil_on_renew(void (*fn)(void *), void *who) { renew_who = who; renew = fn; }

// ---- hàng đợi thao tác: app ghi, luồng chờ thông điệp của engine đọc trong lúc giữ khoá giao diện ----
enum { RING = 1024 };
static ScreenEvent ring[RING]; static _Atomic u32 put_at, get_at;
static pthread_mutex_t put_mu = PTHREAD_MUTEX_INITIALIZER; // chỉ giữa các luồng của app với nhau
static void put(ScreenEvent e) {
    pthread_mutex_lock(&put_mu);
    if (relay_event(&e)) { pthread_mutex_unlock(&put_mu); return; }
    const u32 at = atomic_load_explicit(&put_at, memory_order_relaxed), used = at - atomic_load_explicit(&get_at, memory_order_acquire);
    // Đầy thì bỏ bước di chuột trước, giữ chỗ cho nhấn và nhả: mất một lần nhả phím là kẹt phím
    const bool room = used < (e.type == SE_MOVE || e.type == SE_RELATIVE ? RING - 256 : RING);
    if (room) { ring[at % RING] = e; atomic_store_explicit(&put_at, at + 1, memory_order_release); }
    pthread_mutex_unlock(&put_mu);
    if (room) screen_wake();
}
static bool poll_event(ScreenEvent *e) {
    const u32 at = atomic_load_explicit(&get_at, memory_order_relaxed);
    if (at == atomic_load_explicit(&put_at, memory_order_acquire)) return false;
    *e = ring[at % RING];
    atomic_store_explicit(&get_at, at + 1, memory_order_release);
    return true;
}
const ScreenBackend screen_android = { open_screen, present, poll_event };

static void pointer_at(ScreenEvent event, float x, float y) {
    pthread_mutex_lock(&win_mu);
    Picture p = picture;
    pthread_mutex_unlock(&win_mu);
    event.x = picture_axis(x, p.width, p.x, p.w, screen_w);
    event.y = picture_axis(y, p.height, p.y, p.h, screen_h);
    put(event);
}
void vigil_pointer(float x, float y) { pointer_at((ScreenEvent){ .type = SE_MOVE }, x, y); }
void vigil_motion(int dx, int dy) { if (dx || dy) put((ScreenEvent){ .type = SE_RELATIVE, .x = dx, .y = dy }); }
void vigil_button(int button, bool down) { if (button >= 0 && button <= 4) put((ScreenEvent){ .type = SE_BUTTON, .button = (u8)button, .down = down }); }
void vigil_wheel(int delta) { if (delta) put((ScreenEvent){ .type = SE_WHEEL, .wheel = delta }); }
void vigil_key(int vk, bool down) { if (vk > 0 && vk < 255) put((ScreenEvent){ .type = SE_KEY, .key = (u16)vk, .down = down }); }
void vigil_text(u32 ch) { if (ch && ch < 0x110000) put((ScreenEvent){ .type = SE_TEXT, .ch = ch }); }
void vigil_close_request(void) { if (fl_on()) fl_summary(); put((ScreenEvent){ .type = SE_CLOSE }); }
static void button_at(int button, bool down, float x, float y) { pointer_at((ScreenEvent){ .type = SE_BUTTON, .button = (u8)button, .down = down }, x, y); }
void vigil_touch(int action, int finger, float x, float y) {
    static bool left, right; static float at_x, at_y;
    if (action == VIGIL_CANCEL) { if (left) button_at(0, false, at_x, at_y); if (right) button_at(1, false, at_x, at_y); left = right = false; return; }
    if (finger > 1) return;
    if (action != VIGIL_UP) { at_x = x; at_y = y; }
    if (finger == 0) {
        vigil_pointer(x, y);
        if (action == VIGIL_DOWN && !left) { left = true; button_at(0, true, x, y); }
        if (action == VIGIL_UP && left) { left = false; button_at(0, false, x, y); }
    } else if (action == VIGIL_DOWN && !right) { // đang kéo bằng ngón đầu thì thả ra trước
        if (left) { left = false; button_at(0, false, x, y); }
        right = true; button_at(1, true, x, y);
    } else if (action == VIGIL_UP && right) { right = false; button_at(1, false, x, y); }
}

// KeyEvent.KEYCODE_* sang mã phím ảo của Windows. Chữ và số đi theo dải; còn lại tra bảng
bool vigil_android_key(int k, bool down) {
    static const struct { u8 android, vk; } map[] = {
        { 19, 0x26 }, { 20, 0x28 }, { 21, 0x25 }, { 22, 0x27 }, { 55, 0xbc }, { 56, 0xbe }, { 57, 0xa4 }, { 58, 0xa5 }, { 59, 0xa0 }, { 60, 0xa1 }, { 61, 0x09 }, { 62, 0x20 }, { 66, 0x0d }, { 67, 0x08 }, // mũi tên, dấu phẩy, chấm, Alt, Shift, Tab, cách, Enter, xoá lùi
        { 68, 0xc0 }, { 69, 0xbd }, { 70, 0xbb }, { 71, 0xdb }, { 72, 0xdd }, { 73, 0xdc }, { 74, 0xba }, { 75, 0xde }, { 76, 0xbf }, { 82, 0x5d }, { 92, 0x21 }, { 93, 0x22 }, { 111, 0x1b }, { 112, 0x2e },   // ` - = [ ] \ ; ' /, menu, PgUp, PgDn, Esc, Delete
        { 113, 0xa2 }, { 114, 0xa3 }, { 115, 0x14 }, { 116, 0x91 }, { 117, 0x5b }, { 118, 0x5c }, { 120, 0x2c }, { 121, 0x13 }, { 122, 0x24 }, { 123, 0x23 }, { 124, 0x2d }, { 143, 0x90 },               // Ctrl, khoá, Win, PrtSc, Pause, Home, End, Insert, NumLock
        { 154, 0x6f }, { 155, 0x6a }, { 156, 0x6d }, { 157, 0x6b }, { 158, 0x6e }, { 160, 0x0d } };                                                                                                          // phím số: / * - + . Enter
    int vk = k >= 7 && k <= 16 ? '0' + k - 7 : k >= 29 && k <= 54 ? 'A' + k - 29 : k >= 131 && k <= 142 ? 0x70 + k - 131 : k >= 144 && k <= 153 ? 0x60 + k - 144 : 0;
    for (size_t i = 0; i < sizeof map / sizeof *map && !vk; i++) if (map[i].android == k) vk = map[i].vk;
    if (vk) vigil_key(vk, down);
    return vk != 0;
}

// ---- tay cầm ----
static pthread_mutex_t pad_mu = PTHREAD_MUTEX_INITIALIZER;
static TapPad pads[4];
static void (*rumble)(void *, int, int, int); static void *rumble_who;
_Static_assert(sizeof(VigilPad) == 12, "XINPUT_GAMEPAD");
void vigil_pad(int i, const VigilPad *p) {
    if (i < 0 || i > 3) return;
    pthread_mutex_lock(&pad_mu);
    u64 frame = atomic_load(&fl_present_at);
    tap_pad_send(&pads[i], p, frame, fl_now());
    pthread_mutex_unlock(&pad_mu);
}
bool vigil_pad_read(int i, u32 *packet, void *out) {
    if (i < 0 || i > 3) return false;
    pthread_mutex_lock(&pad_mu);
    if (pads[i].count) {
        u64 frame = atomic_load(&fl_present_at);
        tap_pad_poll(&pads[i], frame, fl_now());
    }
    const bool on = pads[i].on;
    if (on && packet) *packet = pads[i].packet;
    if (on && out) memcpy(out, &pads[i].p, sizeof(VigilPad));
    pthread_mutex_unlock(&pad_mu);
    return on;
}
// Dò thiết bị và luồng nền DirectInput không xác nhận thay trò chơi.
void vigil_pad_seen(int i, u32 packet) {
    if ((unsigned)i >= 4) return;
    pthread_mutex_lock(&pad_mu);
    if (pads[i].on && pads[i].packet == packet) pads[i].reads++;
    pthread_mutex_unlock(&pad_mu);
}
void vigil_pad_rumble(int i, u16 low, u16 high) { if (rumble) rumble(rumble_who, i, low, high); }
void vigil_on_rumble(void (*fn)(void *, int, int, int), void *who) { rumble_who = who; rumble = fn; }
