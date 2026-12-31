// Chỗ nối giữa các phần viết ở vòng hai. Người viết tệp ghi trong ngoặc phải cài đúng nguyên mẫu ở đây.
#pragma once
#include "nt_obj.h"

extern const Api api_proc[], api_com[], api_net[], api_snd[], api_vk[];
u64 gui_pick_folder(void *ofn); // shared desktop picker, UTF-16 OPENFILENAME
bool ban_notify_icon(u32 action, const void *data, bool wide);
bool ban_icon_rect(const void *identifier, void *rect);
// For variable length guest buffers, including SOCKET_ADDRESS_LIST entries.
bool guest_range_ok(const void *p, size_t bytes, bool write);
u64 act_query_setting(Cpu *c);
bool act_is_active(u64 handle);
u32 net_address_pairs(const void *dest, u32 count, u64 *out, u32 *nout);

// ---- socket nằm trong bảng handle (nt_net.c) và cổng hoàn tất (nt_core.c) ----
enum { OBJ_SOCKET = OBJ_OTHER + 1 };
// ReadFile, WriteFile gọi sang đây khi handle là socket. Trả về như ReadFile; tự đặt LastError.
u64 socket_file_io(Cpu *c, Obj *socket, void *buf, u32 n, u32 *done, u64 overlapped, bool write);
// CreateIoCompletionPort gắn socket vào cổng. port giữ thêm một lượt cho tới khi socket bị hủy.
bool socket_bind_port(Obj *socket, Obj *port, u64 key);
// Báo xong một việc vào cổng (nt_core.c). status là NTSTATUS, 0 là tốt.
void port_complete(Obj *port, u64 key, u64 overlapped, u32 bytes, u32 status);

// ---- đối tượng COM viết bằng C (nt_com.c) ----
// vtbl là bảng địa chỉ mà mã Windows gọi được; mỗi hàm nhận this ở arg(c, 0) và trả HRESULT.
typedef struct { u32 a; u16 b, c; u8 d[8]; } Guid;
u64 com_vtable(const char *iface, const ApiFn *fn, int n);     // dựng một lần rồi giữ lại
typedef u32 (*ComCreate)(const Guid *iid, void **out);          // trả HRESULT, *out là đối tượng đã có một lượt giữ
void com_register(const Guid *clsid, ComCreate create);         // CoCreateInstance, CoGetClassObject tìm ở đây trước khi tìm DLL
u32 com_call(void *object, int slot, int n, const u64 *arg);    // gọi một hàm của đối tượng COM do chương trình viết; arg không kể this
static inline bool guid_eq(const Guid *a, const Guid *b) { return !memcmp(a, b, 16); }

// ---- cửa sổ (nt_user.c) ----
bool gui_client_size(u64 hwnd, int *w, int *h);                 // cỡ vùng vẽ, false nếu cửa sổ không còn
bool gui_present_image(u64 hwnd, const u32 *px, int w, int h, int pitch); // đưa một ảnh BGRX đã vẽ xong vào cửa sổ
void gui_exit_report(void);
void gui_thread_exit(Thread *t);

// ---- tiếng (snd.c) ----
// Mọi API tiếng của Windows đổ về một bộ trộn: số thực 32 bit, 48 kHz, hai kênh.
typedef struct SndVoice SndVoice;
typedef int (*SndFill)(void *who, float *out, int frames, int rate, int channels); // luồng trộn gọi; trả số khung thật sự có, thiếu thì là im lặng
SndVoice *snd_open(SndFill fill, void *who, int rate, int channels);
void snd_start(SndVoice *v); void snd_stop(SndVoice *v); void snd_close(SndVoice *v); void snd_volume(SndVoice *v, float left, float right);
int snd_latency_frames(void);

