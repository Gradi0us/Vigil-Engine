// Cổng nối giữa engine và app Android. Không có gì của JNI ở đây: app viết bằng ngôn ngữ nào cũng gọi được.
// Mỗi tiến trình chỉ chạy được một chương trình Windows; chương trình xong là cả tiến trình kết thúc.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define VIGIL_API __attribute__((visibility("default")))
struct ANativeWindow;

typedef struct {
    const char *exe;            // đường dẫn thật của EXE trên máy
    const char *const *args;    // tham số của chương trình, kết thúc bằng NULL; NULL nếu không có
    const char *root;           // thư mục đóng vai ổ C:
    const char *tmp;            // thư mục tạm và HOME. Android không có /tmp
    const char *log;            // tệp nhật ký: mọi thứ in ra stdout, stderr. NULL: chỉ vào logcat
    const char *options;        // cách nhau bằng dấu cách: "--tso --stats VIGIL_SCREEN=1280x720". Biến môi trường chứa dấu cách thì app tự đặt trước bằng setenv
    void (*line)(void *who, const char *text, int bytes); // mỗi lần nhật ký dài thêm, chạy trên luồng riêng. Có thể NULL
    void *who;
} VigilStart;

VIGIL_API int vigil_start(const VigilStart *s);         // 0: đã chạy trên luồng mới. -1: đang chạy rồi, -2: thiếu tham số, -3: không tạo được luồng
// Màn hình nền: mở một mặt bàn trống trong tiến trình này, rồi mỗi chương trình chạy ở một tiến trình riêng và hiện chung trên đó. Cần biến VIGIL_CHILD là đường dẫn libvigilrun.so
VIGIL_API int vigil_desk_open(const char *root, const char *tmp, const char *log);
VIGIL_API int vigil_desk_run(const char *exe, const char *const *args, const char *flags); // trả về số tiến trình, âm là hỏng
VIGIL_API void vigil_stop(void);                        // xin chương trình đóng cửa sổ; sau 3 giây mà chưa đóng thì cắt
VIGIL_API void vigil_background(bool on);               // app ra nền hay trở lại
// Thay mặt vẽ. NULL: thả mặt cũ, và chỉ về khi không còn khung nào đang chép dở.
VIGIL_API void vigil_surface(struct ANativeWindow *window);

// Toạ độ x, y là 0..1 so với mặt vẽ, nên app không cần biết độ phân giải mà chương trình đang dùng.
enum { VIGIL_DOWN, VIGIL_UP, VIGIL_MOVE, VIGIL_CANCEL };
VIGIL_API void vigil_touch(int action, int finger, float x, float y); // ngón đầu là chuột trái, ngón thứ hai chạm là chuột phải
VIGIL_API void vigil_pointer(float x, float y);         // chuột thật, tới vị trí tuyệt đối
VIGIL_API void vigil_motion(int dx, int dy);            // chuột đã bị bắt: độ dời
VIGIL_API void vigil_button(int button, bool down);     // 0 trái, 1 phải, 2 giữa, 3 và 4 là nút cạnh
VIGIL_API void vigil_wheel(int delta);                  // bội của 120
VIGIL_API bool vigil_android_key(int keycode, bool down); // mã KeyEvent.KEYCODE_*; false nếu không có phím Windows tương ứng
VIGIL_API void vigil_key(int vk, bool down);            // mã phím ảo của Windows
VIGIL_API void vigil_text(uint32_t ch);                 // một ký tự Unicode từ bàn phím mềm

#ifndef VIGIL_PAD_DEFINED
#define VIGIL_PAD_DEFINED
typedef struct { uint16_t buttons; uint8_t left, right; int16_t lx, ly, rx, ry; } VigilPad; // đúng bố cục XINPUT_GAMEPAD
#endif
VIGIL_API void vigil_pad(int index, const VigilPad *p); // index 0..3; p NULL: rút tay cầm ra
void vigil_close_request(void);                          // như bấm nút X của cửa sổ đang dùng
// Phần XInput của engine gọi hai hàm này (khai weak, không có thì coi như không cắm tay cầm)
bool vigil_pad_read(int index, uint32_t *packet, void *xinput_gamepad);
void vigil_pad_rumble(int index, uint16_t low, uint16_t high);

// Nhịp khung và gợi ý hiệu năng (hieu_nang.c)
VIGIL_API uint64_t vigil_frames(void);                  // tổng số khung chương trình đã trình
VIGIL_API int vigil_gaps(float *ms, int cap);           // khoảng cách giữa các khung từ lần hỏi trước, tính bằng mili giây; trả về số khung
VIGIL_API void vigil_hint(bool on, int64_t frame_ns);   // bật gợi ý hiệu năng, và thời gian mong muốn cho một khung
VIGIL_API int vigil_hinted(void);                       // số luồng đang được gợi ý; 0 là máy không có hoặc chưa có khung nào
void vigil_hint_start(void);
void vigil_metrics_background(bool on);
void vigil_frame_shown(void);

VIGIL_API void vigil_on_renew(void (*fn)(void *who), void *who); // engine cần mặt vẽ mới cho GPU: app huỷ mặt cũ rồi gọi lại vigil_surface
VIGIL_API void vigil_on_rumble(void (*fn)(void *who, int index, int low, int high), void *who);
