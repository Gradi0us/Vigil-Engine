// Bảng handle dùng chung cho mọi tệp nt*.c. Cài đặt nằm ở nt_core.c.
#pragma once
#include "nt.h"

enum { OBJ_ANY, OBJ_FILE, OBJ_FIND, OBJ_MAPPING, OBJ_EVENT, OBJ_MUTEX, OBJ_SEMAPHORE, OBJ_THREAD, OBJ_PROCESS, OBJ_TIMER, OBJ_KEY, OBJ_OTHER };

// Đặt Obj ở đầu struct của mình. destroy được gọi khi lượt giữ cuối cùng mất, và tự free vùng nhớ.
typedef struct Obj { _Atomic int refcount; int type; void (*destroy)(struct Obj *); } Obj;

static inline void obj_init(Obj *o, int type, void (*destroy)(Obj *)) { atomic_init(&o->refcount, 1); o->type = type; o->destroy = destroy; }
static inline Obj *obj_ref(Obj *o) { atomic_fetch_add_explicit(&o->refcount, 1, memory_order_relaxed); return o; }
void obj_put(Obj *o);                    // bỏ một lượt giữ; NULL thì thôi

// handle_new nhận luôn lượt giữ của người gọi (refcount 1 từ obj_init): sau đó chỉ handle giữ đối tượng.
u64 handle_new(Obj *o);                  // 4, 8, 12...; 0 nếu hết chỗ (đối tượng vẫn thuộc người gọi)
Obj *handle_get(u64 h, int type);        // thêm một lượt giữ, xong nhớ obj_put. OBJ_ANY nhận mọi loại. Sai: NULL và LastError = 6
bool handle_close(u64 h);                // false và LastError = 6 nếu handle sai. Handle giả (-1, -2) luôn được
extern Obj *(*pseudo_thread_obj)(void);  // nt_thread.c gán: trả về đối tượng của luồng đang chạy (không thêm lượt giữ)

// Đối tượng có tên (event, mutex, semaphore, mapping) dùng chung một không gian tên, như Windows.
// named_get: đối tượng đang mang tên đó, đã thêm lượt giữ, hoặc NULL. So tên không phân biệt hoa thường, bỏ tiền tố Local\ và Global\.
// named_set: gắn tên; tự gỡ khi đối tượng bị hủy. false nếu tên đã có người dùng.
Obj *named_get(const char *name);
bool named_set(const char *name, Obj *o);

// Tiến trình hiện tại: handle -1. Có thể chờ, không bao giờ xong khi mã còn chạy.
extern Obj process_obj;

int handle_fd(u64 h);                    // fd của máy đứng sau handle tệp, -1 nếu không phải tệp. fd chỉ mượn
u64 handle_from_fd(int fd, u32 access, bool own); // bọc fd thành handle tệp; own: đóng fd khi đóng handle
u64 std_handle(int i);                   // 0 stdin, 1 stdout, 2 stderr

// ---- phần khác của nt_core.c mà tệp khác có thể cần ----
char *env_dup(const char *name);                  // giá trị biến môi trường của chương trình, người gọi free; NULL nếu không có
bool env_set(const char *name, const char *v);    // v NULL: xóa
bool vm_guard_hit(u64 at);                        // trong xử lý SIGSEGV: at nằm ở trang PAGE_GUARD thì gỡ canh và trả true
u32 vm_protect(u64 at, u64 size, u32 prot, u32 *old); // như VirtualProtect (prot là PAGE_*), trả về mã lỗi Windows, 0 là xong
