// Nhân Windows thu nhỏ cho driver thuần phần mềm: phần dùng chung giữa nt_driver_may.c (IRP, thiết bị, kết nối) và nt_driver_nhan.c (đồng bộ, bộ nhớ, luồng, bảng hàm).
// Cấu trúc nằm trong bộ nhớ của driver nên theo đúng bố cục x64 mà WDK công bố; ở đây chỉ dùng độ lệch.
#pragma once
#include "nt_driver.h"
#include <errno.h>
#include <time.h>

#define M(T, p, off) (*(T *)((u8 *)(p) + (off)))
#define F(n) u64 f_##n(__attribute__((unused)) Cpu *c)
#define D(n) { "ntoskrnl", #n, f_##n, NULL },
typedef struct { u16 len, cap; u32 pad; u64 buf; } Ustr;

enum { // độ lệch
    DEV_SIZE = 0x150, DEV_REFS = 0x04, DEV_DRV = 0x08, DEV_NEXT = 0x10, DEV_ATTACHED = 0x18, DEV_FLAGS = 0x30, DEV_CHARS = 0x34, DEV_EXT = 0x40, DEV_TYPE = 0x48, DEV_STACK = 0x4c, DEV_ALIGNMENT = 0x98, DEV_QUEUE = 0xa0, DEV_LOCK = 0x118,
    DRV_SIZE = 0x150, DRV_DEVS = 0x08, DRV_START = 0x18, DRV_IMAGE = 0x20, DRV_EXTENSION = 0x30, DRV_NAME = 0x38, DRV_INIT = 0x58, DRV_UNLOAD = 0x68, DRV_MAJOR = 0x70,
    FO_SIZE = 0xd8, FO_DEV = 0x08, FO_RIGHTS = 0x4a, FO_FLAGS = 0x50, FO_NAME = 0x58,
    IRP_SIZE = 0xd0, IRP_MDL = 0x08, IRP_FLAGS = 0x10, IRP_SYS = 0x18, IRP_STATUS = 0x30, IRP_INFO = 0x38, IRP_MODE = 0x40, IRP_PENDING = 0x41, IRP_STACKS = 0x42, IRP_LOC = 0x43, IRP_CANCEL = 0x44, IRP_CANCEL_IRQL = 0x45,
    IRP_IOSB = 0x48, IRP_EVENT = 0x50, IRP_CANCEL_FN = 0x68, IRP_USER = 0x70, IRP_CONTEXT = 0x78, IRP_THREAD = 0x98, IRP_LIST = 0xa8, IRP_CUR = 0xb8, IRP_FILE = 0xc0,
    SL_SIZE = 0x48, SL_FLAGS = 2, SL_CONTROL = 3, SL_PARAM = 8, SL_DEV = 0x28, SL_FILE = 0x30, SL_DONE = 0x38, SL_CTX = 0x40,
    MDL_SIZE = 0x30, MDL_FLAGS = 0x0a, MDL_VA = 0x18, MDL_START = 0x20, MDL_COUNT = 0x28, MDL_OFFSET = 0x2c,
    T_EVENT = 0, T_SYNC = 1, T_MUTANT = 2, T_SEM = 5, T_TIMER = 8, T_SYNC_TIMER = 9, T_OBJ = 0x55, T_REMOTE = 0x56,
    ST_PENDING = 0x103, ST_MORE = 0xC0000016, ST_INVALID = 0xC0000010, ST_NAME_GONE = 0xC0000034, ST_NOMEM = 0xC000009A, ST_CANCELLED = 0xC0000120
};

typedef struct { u8 irql; bool wow, user; u32 pid; void *conn; u8 *thread; } Kthread; // trạng thái nhân của luồng đang chạy
extern __thread Kthread kt;
extern u8 *drv_obj;                                                // DRIVER_OBJECT
extern Module *drv_mod;
extern pthread_mutex_t kmu; extern pthread_cond_t kcv;             // mọi đối tượng chờ được của nhân

u64 call_(u64 fn, int n, ...);
#define call(fn, ...) call_(fn, (int)(sizeof((u64[]){ __VA_ARGS__ }) / 8), __VA_ARGS__) // gọi hàm của driver trên luồng này. Mọi tham số phải là 64 bit
u64 api(const char *dll, const char *name, int n, ...);            // gọi hàm Windows sẵn có của engine
void *pool(u64 n); void pool_free(void *p);
char *ustr(const void *u);                                         // UNICODE_STRING -> UTF-8, người gọi free
_Noreturn void bugcheck(u32 code, u64 a, u64 b, u64 d, u64 e);
void klog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
u8 irql_raise(u8 to); void irql_lower(u8 to);
void event_init(void *ev, int type, int state);
i32 event_signal(void *ev, i32 state);                             // trả trạng thái cũ
u32 kwait(int n, u64 *obj, bool all, const i64 *timeout);          // NTSTATUS
void job(void (*fn)(void *), void *arg);                           // chạy trên một luồng PASSIVE_LEVEL của máy chủ
void kthread_enter(u32 pid);                                       // gọi đầu mỗi luồng có chạy mã driver
void dpc_flush(void);
u64 routine(const char *dll, const char *name, u32 ordinal);       // địa chỉ hàm của nhân, 0 nếu chưa có
#define K(name, ...) ({ static u64 at_; if (!at_ && !(at_ = routine("ntoskrnl.exe", #name, 0))) bugcheck(0x10D, 0xFFFF, 0, 0, 0); call(at_, __VA_ARGS__); }) // gọi một hàm của chính nhân này
u32 remote_event(u64 handle, u64 *obj);                            // event của chương trình gọi
void remote_signal(u64 obj, int kind);
void irp_cancel_all(void);
u64 wdf_attached_lower(u64 device);
extern const Api kernel_io[], kernel_ke[], kernel_phu[], kernel_wdf[] __attribute__((weak));

// DEVICE_OBJECT x64, WDK 10.0.26100. Alignment is a mask (bytes - 1).
static inline u32 dev_alignment(u64 dev) {
    return __atomic_load_n(&M(u32,dev,DEV_ALIGNMENT),__ATOMIC_RELAXED);
}
static inline void dev_set_alignment(u64 dev, u32 mask) {
    __atomic_store_n(&M(u32,dev,DEV_ALIGNMENT),mask,__ATOMIC_RELAXED);
}
// The caller serializes topology changes. Never publish an uninitialized filter.
static inline u8 *dev_attach(u8 *source, u8 *target, u64 *lower) {
    if (!source || !target || M(u64,source,DEV_ATTACHED)) return NULL;
    for (unsigned depth=0; depth<127; ++depth) {
        if (target==source) return NULL;
        u8 *next=M(u8 *,target,DEV_ATTACHED);
        if (next) { target=next; continue; }
        if (target[DEV_STACK]>=127 || !target[DEV_STACK]) return NULL;
        source[DEV_STACK]=target[DEV_STACK]+1;
        dev_set_alignment((u64)source,dev_alignment((u64)target));
        if (lower) *lower=(u64)target;
        M(u64,target,DEV_ATTACHED)=(u64)source;
        return target;
    }
    return NULL;
}
