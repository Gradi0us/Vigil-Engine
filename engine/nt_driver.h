// Driver .sys chạy trong tiến trình riêng: phần chung giữa bên gọi (nt_driver.c) và máy chủ (nt_driver_may.c).
// Mỗi handle thiết bị là một kết nối Unix. Bên gọi gửi DrvReq kèm dữ liệu, máy chủ trả DrvRes.
#pragma once
#include "nt_obj.h"

enum { IRP_CREATE = 0, IRP_CLOSE = 2, IRP_READ = 3, IRP_WRITE = 4, IRP_FLUSH = 9, IRP_FSCTL = 13, IRP_IOCTL = 14, IRP_SHUTDOWN = 16, IRP_CLEANUP = 18, IRP_COUNT = 28,
       DRV_CANCEL = 0x100, DRV_HELD = 0x101 };          // DRV_HELD: trả lời DRV_HOLD, code là số yêu cầu, nout là 1 nếu handle đúng là event
enum { DRV_HOLD = 1, DRV_SET, DRV_RESET, DRV_DROP };    // DrvRes.kind khác 0: máy chủ nhờ bên gọi giữ, bật, tắt, bỏ một event của chính nó
enum { DRV_MAGIC = 0x31565244, DRV_MAX = 64 << 20, DRV_WOW = 1, DRV_OUT = 2 }; // cờ. DRV_OUT: sau dữ liệu vào còn nout byte là nội dung sẵn có của vùng ra
typedef struct { u32 magic, id; u16 major, flags; u32 code, nin, nout, access, share, pid, tid; u64 off; } DrvReq;
typedef struct { u32 id, status; u64 info; u32 n, kind; } DrvRes; // status 0x103: đã treo, còn trả lời nữa

// nt_proc.c
bool run_name(char *out, size_t cap, const char *name, const char *tail); // đường dẫn tệp trong thư mục chạy
int run_sock(const char *path, bool serve);                               // fd đã nối, hoặc đang nghe; -1 nếu hỏng
// nt_dichvu.c
void *svc_read(const char *name, const char *field, u32 type, u32 *size);
int svc_compare(const char *a, const char *b);
int svc_driver_step(u32 state, u32 accepted, u32 error, const char *path, u32 size); // máy chủ báo trạng thái (0: chỉ hỏi). Trả lệnh đang chờ, 1 là dừng; -1 nếu dịch vụ không còn là của mình
u32 svc_driver_start(Cpu *c, const char *name); u32 svc_driver_stop(Cpu *c, const char *name); // mã lỗi Windows
// nt_driver.c
void drv_key(const char *name, char *out, size_t cap);     // tên NT -> khóa để tìm: \DosDevices và \GLOBAL?? về \??, chữ thường
bool io_all(int fd, void *p, size_t n, bool wr);           // đọc hay ghi đủ n byte
u64 driver_open(const char *name, u32 access, u32 *err);   // tên NT. 0 và *err = 0: không driver nào có tên này
// pe.c
Module *pe_driver_load(const char *host, u64 (*find)(const char *dll, const char *name, u32 ordinal), u32 *missing, u32 *err);
u64 native_stub(const char *dll, const char *name, ApiFn fn); // run.c
