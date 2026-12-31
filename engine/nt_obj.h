// Bảng handle dùng chung cho mọi tệp nt*.c. Cài đặt nằm ở nt_core.c.
#pragma once
#include "nt.h"
#include <sys/types.h>

enum { OBJ_ANY, OBJ_FILE, OBJ_FIND, OBJ_MAPPING, OBJ_EVENT, OBJ_MUTEX, OBJ_SEMAPHORE, OBJ_THREAD, OBJ_PROCESS, OBJ_TIMER, OBJ_KEY, OBJ_OTHER, OBJ_SHARED = OBJ_OTHER + 9 };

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
u64 nt_register_wait(Cpu *c, void *slot, u64 h, u64 cb, u64 ctx, u32 ms, u32 flags, u32 (*narrow)(u64));

int handle_fd(u64 h);                    // fd của máy đứng sau handle tệp, -1 nếu không phải tệp. fd chỉ mượn
u64 handle_from_fd(int fd, u32 access, bool own); // bọc fd thành handle tệp; own: đóng fd khi đóng handle
u64 std_handle(int i);                   // 0 stdin, 1 stdout, 2 stderr

// ---- phần khác của nt_core.c mà tệp khác có thể cần ----
char *env_dup(const char *name);                  // giá trị biến môi trường của chương trình, người gọi free; NULL nếu không có
bool env_set(const char *name, const char *v);    // v NULL: xóa
bool vm_guard_hit(u64 at);                        // trong xử lý SIGSEGV: at nằm ở trang PAGE_GUARD thì gỡ canh và trả true
u32 vm_protect(u64 at, u64 size, u32 prot, u32 *old); // như VirtualProtect (prot là PAGE_*), trả về mã lỗi Windows, 0 là xong

// Khối của heap tiến trình, cùng loại với HeapAlloc, LocalAlloc và CoTaskMemAlloc: chương trình giải phóng được bằng hàm tương ứng.
void *proc_alloc(u64 n, bool zero);
bool proc_free(void *p);
void *proc_realloc(void *p, u64 n);
u64 proc_size(const void *p);                     // ~0 nếu không phải khối của heap
u32 nt_to_win(u32 status);                        // NTSTATUS -> mã lỗi Windows
u16 upper16(u16 u);
bool path_full(const char *win, char *out, size_t cap);   // về dạng "X:\\a\\b" đầy đủ, không cần có thật trên đĩa
void cwd_get(char *out, size_t cap);                      // thư mục hiện tại, kiểu Windows

char *reg_text(const char *path, const char *name);        // giá trị chữ trong registry: "2 SOFTWARE\\Microsoft\\..." (0 HKCR, 1 HKCU, 2 HKLM). Người gọi free; NULL nếu không có

// ---- pe.c ----
u32 module_prot(Module *m, u64 at, u64 *left);            // quyền PAGE_* theo bảng section
void module_set_prot(Module *m, u64 at, u64 size, u32 prot); // ghi nhớ sau VirtualProtect
u32 pe_probe(const char *host, u32 *subsystem);           // 0 nếu là EXE x64 chạy được, không thì mã lỗi Windows
int pe_subsystem(void);
int thread_ids(u32 *out, int max);                        // số hiệu mọi luồng của chương trình
void threads_freeze(void);                                // dừng mọi luồng khác của chương trình, trước khi đóng tiến trình

// ---- tệp và ống (nt_core.c, nt_proc.c) ----
typedef struct Range { struct Range *next; u64 off, len; bool excl; } Range;
typedef struct Port Port;
typedef struct Pipe Pipe;
typedef struct { u64 internal, bytes; u32 off, off_hi; u64 event; } Ov; // OVERLAPPED
// Thiết bị: File có ops thì không có fd, mọi việc đi qua đây (nt_core_dev.h)
struct File;
enum { DEV_READ, DEV_WRITE, DEV_IOCTL, DEV_FSCTL, DEV_FLUSH };
typedef struct { u64 iosb, event, apc, ctx; Obj *thread; bool nt; } DevIo; // iosb: IO_STATUS_BLOCK, cũng là đầu của OVERLAPPED. nt: gọi từ NtXxxFile
typedef struct {
    // trả NTSTATUS. q NULL: phải chờ xong. q khác NULL: được trả 0x103, chép q lại, giữ File, rồi gọi dev_finish đúng một lần
    u32 (*io)(struct File *f, int op, u32 code, u64 off, const void *in, u32 nin, void *out, u32 nout, u64 *info, const DevIo *q);
    int (*cancel)(struct File *f, u64 iosb); // iosb 0: mọi yêu cầu. Trả số yêu cầu đã báo hủy
    void (*close)(struct File *f);
} DevOps;
typedef struct File {
    Obj o;
    struct File *next, *prev;       // danh sách tệp đang mở, để xét quyền chia sẻ
    int fd; u32 access, share, flags; u8 type, notify; bool own, dir, del;
    dev_t dev; ino_t ino; char *host;
    Range *locks; char **names; int name_n, name_i; // names: đang liệt kê thư mục qua handle
    Port *port; u64 key;
    Pipe *pipe;                     // ống có tên: đọc ghi đi qua nt_proc.c. fd = -1 khi chưa có khách
    const DevOps *ops; void *dev_data;
} File;
Obj *dev_obj(const DevOps *ops, void *data, u32 access, u8 type); // type: 1 đĩa, 2 thiết bị ký tự
void dev_finish(File *f, const DevIo *q, u32 status, u64 info);
// pages: mỗi trang một byte. SEC_RESERVE: 1 là đã cam kết. image (SEC_IMAGE): quyền PAGE_*. dev, ino, next: vùng của tệp thật
typedef struct Mapping { Obj o; int fd; u64 size; u32 prot; u64 base; int hold; char *name; bool gpu_shared; bool image; u8 *pages; dev_t dev; ino_t ino; struct Mapping *next; } Mapping; // dữ liệu nằm từ byte base của fd; hold: tệp giữ tên chung, -1 nếu không có
Obj *file_obj(int fd, u32 access, u32 flags, Pipe *pipe, const char *host);
u64 file_wrap(int fd, u32 access, u32 flags, Pipe *pipe);
void io_done(File *f, u64 overlapped, u32 err, u32 bytes); // err là mã lỗi Windows. Gọi được từ mọi luồng
bool shared_watch_auto(Obj *o);
bool shared_watch_take(Obj *o);
Obj *completion_event_get(u64 h);
void completion_event_set(Obj *o);
void signal_handle(u64 h);                        // SetEvent, gọi được từ mọi luồng
const char *pipe_name(const char *path);
u64 pipe_open(Cpu *c, const char *name, u32 access, u32 flags);
u64 pipe_rw(Cpu *c, File *f, void *buf, u32 n, u32 *got, Ov *ov, bool wr);
int pipe_cancel(File *f, u64 ov);
bool pipe_flush(File *f);
void pipe_destroy(Pipe *p);
int named_section(const char *name, bool create, const char *target, u64 *size, u32 *prot, bool *old);
int named_section_file(int fd, char *path, size_t cap);
void named_section_close(int fd, const char *name);
Obj *mapping_obj(int fd, u64 size, u32 prot, const char *name, bool shifted);
void handle_flag(u64 h, u32 set);                 // 1: thừa kế được
u32 mapping_rights(u64 h, Obj *o);
bool handle_put(u64 h, Obj *o, u32 flags, u32 access);        // đặt vào đúng số h; false nếu số đó đã có người
int handle_inheritable(u64 *out, int max);
bool named_is(Obj *o, void (*destroy)(Obj *));
void std_handle_set(int i, u64 h);
void env_replace(char **v, int n);
char **env_copy(int *n);
u32 cwd_set(const char *win);
u32 fs_mkdir(const char *p); u32 fs_delete(const char *p, bool dir, bool tree); u32 fs_copy(const char *a, const char *b); u32 fs_move(const char *a, const char *b, bool rename_);

// ---- tiến trình khác (nt_proc.c) ----
typedef struct { u32 pid, parent, code; bool done; u64 born, died; char path[2048]; } WinProc;
int proc_list(WinProc *out, int max);            // mọi tiến trình đang sống của ổ C: này
bool proc_info(u64 h, WinProc *o);               // false: handle là chính mình hoặc không phải tiến trình
u32 proc_parent(void);
void proc_begin(void);                            // lập hồ sơ, và đứng chờ nếu mẹ mở với CREATE_SUSPENDED
void proc_end(u32 code);
u32 proc_run(const char *app, const char *line, const char *cwd, int show, bool wait, u32 *code, u64 *handle); // mã lỗi Windows
u32 cmd_main(const char *args);
typedef struct { char *exe, *script, *line; bool interp, tso, stats; } StartBlob;
bool proc_start_read(int fd, StartBlob *o);       // tiến trình con: gói khởi động mẹ đưa
void proc_start_handles(void);
extern bool opt_interp, opt_stats;

typedef struct { u64 base; u32 size; u16 loads; char path[300]; } KernelModule; // ntoskrnl, hal và các driver đang chạy trong tiến trình riêng

typedef struct {
    u32 v[8]; // dwX..dwFlags of STARTUPINFO, in ABI order
    u16 show;
    bool captured_stderr;
    char *title;
} StartInfo;
extern StartInfo start_info;
