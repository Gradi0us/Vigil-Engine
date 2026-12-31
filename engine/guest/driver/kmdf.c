// Driver KMDF mẫu thuần phần mềm. mingw không có tệp tiêu đề WDF nên phần khai báo cần dùng được viết lại ở đây theo giao diện công khai của KMDF 1.x
// (tên cấu trúc, số thứ tự hàm trong wdffuncenum.h). FN_COUNT chọn cách nối: 458 = bản 1.33 (giữ con trỏ bảng), 396 = bản 1.9 (chép bảng).
#include <ntddk.h>
#include "mau.h"

typedef void *H; typedef NTSTATUS (NTAPI *FnS)(); typedef VOID (NTAPI *FnV)(); typedef PVOID (NTAPI *FnP)(); typedef ULONG (NTAPI *FnU)();
typedef struct { ULONG Size; PCWSTR Component; ULONG Major, Minor, Build, FuncCount; PVOID FuncTable, Module; } BIND;
typedef struct { ULONG Size; LPCSTR Name; SIZE_T ContextSize; PVOID UniqueType, GetUnique; } CTXTYPE;
typedef struct { ULONG Size; PVOID Cleanup, Destroy; ULONG Level, Scope; H Parent; SIZE_T ContextSize; const CTXTYPE *Type; } ATTR;
typedef struct { ULONG Size; PVOID DeviceAdd, Unload; ULONG Flags, Tag; } DRVCFG;
typedef struct { ULONG Size, Dispatch, Power; BOOLEAN Zero, Default; PVOID IoDefault, Read, Write, Control, Internal, Stop, Resume, Canceled; ULONG Presented; H Driver; } QCFG;
typedef struct { ULONG Size; PVOID Create, Close, Cleanup; ULONG AutoForward, Class; } FILECFG;
typedef struct { ULONG Size; PVOID Func; ULONG Period; BOOLEAN Serial; ULONG Tolerable; BOOLEAN HighRes; } TIMERCFG;
typedef struct { ULONG Size; PVOID Func; BOOLEAN Serial; } WORKCFG;
NTSYSAPI NTSTATUS NTAPI WdfVersionBind(PDRIVER_OBJECT, PUNICODE_STRING, BIND *, PVOID *); NTSYSAPI NTSTATUS NTAPI WdfVersionUnbind(PUNICODE_STRING, BIND *, PVOID);
#ifndef FN_COUNT
#define FN_COUNT 458
#endif
#if FN_COUNT > 440
static PVOID *table;
#define MINOR 33
#else
static PVOID table[FN_COUNT];
#define MINOR 9
#endif
static PVOID glob; static BIND bind = { sizeof bind, L"KmdfLibrary", 1, MINOR, 0, FN_COUNT, (PVOID)&table, NULL };
#define S(k, ...) ((FnS)table[k])(glob, __VA_ARGS__)
#define V(k, ...) ((FnV)table[k])(glob, __VA_ARGS__)
#define G(k, ...) ((FnP)table[k])(glob, __VA_ARGS__)
#define U(k, ...) ((FnU)table[k])(glob, __VA_ARGS__)
enum { CollCreate = 13, CollCount, CollAdd, CollRemove, CollRemoveItem, CollItem, CollFirst, CollLast, CtlInit = 25, CtlDone = 27, InitIoType = 61, InitExclusive, InitName = 67, InitFile = 71, InitReqAttr, DevCreate = 75, DevLink = 80, DevDispatch = 93, DmaCreate = 94, DpcCreate = 111, DpcEnqueue,
    DrvCreate = 116, DrvPath, DrvWdm, DrvParams, FileName = 137, QCreate = 152, QState, QStart, QStop, QStopSync, QDevice, QNext, QByFile, QFind, QFound, QPurgeSync = 164, MemCreate = 192, MemPre, MemBuf, MemAssign, MemOut, MemIn, LookCreate, LookMem, ObjCtx = 202, ObjAlloc, ObjFromCtx, ObjRef, ObjDeref, ObjCreate, ObjDelete,
    RegClose = 231, RegQueryU = 240, RegSetU = 246, ReqMark = 255, ReqUnmark, ReqCanceled, ReqComplete = 263, ReqCompleteInfo = 265, ReqParams, ReqInMem, ReqOutMem, ReqInBuf, ReqOutBuf, ReqFile = 277, ReqForward = 281, ReqQueue, StrCreate = 308, StrGet, WaitCreate = 312, WaitAcquire, WaitRelease, SpinCreate, SpinAcquire, SpinRelease,
    TimerCreate = 318, TimerStart, TimerStop, TimerParent, WorkCreate = 379, WorkEnqueue, WorkParent, WorkFlush };

typedef struct { ULONG magic, order[8], order_n, running, clash; H pend, serial, timer, work, lock, params, timer_req, work_req, dpc, mark_req; ULONG loaded; UCHAR data[256]; ULONG data_n; Stat stat; } DevCtx;
typedef struct { ULONG serial; } ReqCtx; typedef struct { ULONG opened; } FileCtx;
static CTXTYPE dev_type = { sizeof dev_type, "DevCtx", sizeof(DevCtx), &dev_type, NULL }, req_type = { sizeof req_type, "ReqCtx", sizeof(ReqCtx), &req_type, NULL }, file_type = { sizeof file_type, "FileCtx", sizeof(FileCtx), &file_type, NULL };
static DevCtx *X; static H drv, device; static ULONG req_freed, tests, first_bad, cleaned;
static ATTR attr(const CTXTYPE *t, H parent) { ATTR a = { sizeof a, NULL, NULL, 1, 1, parent, 0, t }; return a; }
static void check(int ok, ULONG line) { tests++; if (!ok && !first_bad) first_bad = line; }
#define T(x) check(!!(x), __LINE__)

static VOID NTAPI req_cleanup(H r) { if (((ReqCtx *)G(ObjCtx, r, &req_type))->serial == 0x77) req_freed++; }
static VOID NTAPI obj_cleanup(H o) { (void)o; cleaned++; }
static VOID NTAPI on_timer(H t) { if (G(TimerParent, t) != device) return; H r = InterlockedExchangePointer(&X->timer_req, NULL); PULONG o; if (r && NT_SUCCESS(S(ReqOutBuf, r, (SIZE_T)4, &o, NULL))) { *o = KeGetCurrentIrql(); V(ReqCompleteInfo, r, STATUS_SUCCESS, (ULONG_PTR)4); } }
static VOID NTAPI on_work(H w) { (void)w; H r = InterlockedExchangePointer(&X->work_req, NULL); PULONG o; LARGE_INTEGER t; t.QuadPart = -200000; KeDelayExecutionThread(KernelMode, FALSE, &t); if (r && NT_SUCCESS(S(ReqOutBuf, r, (SIZE_T)4, &o, NULL))) { *o = 0x600D; V(ReqCompleteInfo, r, STATUS_SUCCESS, (ULONG_PTR)4); } }
static VOID NTAPI on_mark_cancel(H r) { X->mark_req = NULL; X->stat.cancelled++; V(ReqComplete, r, STATUS_CANCELLED); }
static VOID NTAPI on_queue_cancel(H q, H r) { if (q == X->pend) X->stat.cancelled++; V(ReqComplete, r, STATUS_CANCELLED); }
static VOID NTAPI on_serial(H q, H r, SIZE_T out, SIZE_T in, ULONG code) { // hàng tuần tự: không bao giờ hai yêu cầu cùng lúc
    PULONG p; LARGE_INTEGER t; t.QuadPart = -30000; (void)q; (void)out; (void)in; (void)code; if (InterlockedIncrement((LONG *)&X->running) != 1) X->clash++; KeDelayExecutionThread(KernelMode, FALSE, &t);
    NTSTATUS st = S(ReqOutBuf, r, (SIZE_T)4, &p, NULL); if (NT_SUCCESS(st)) { if (X->order_n < 8) X->order[X->order_n++] = *p; *p = X->clash; } InterlockedDecrement((LONG *)&X->running); V(ReqCompleteInfo, r, st, (ULONG_PTR)4);
}
enum { RegRemove = 234, RegQuery = 235, RegQueryMulti = 237, RegSet = 241, RegSetMulti = 243 };
#include "../../tests/r18_driver.inc"
static void test_multi(H key) {
    UNICODE_STRING name, first, second, got;
    H src = NULL, dest = NULL, s = NULL;
    WCHAR raw[64]; ULONG bytes = 0, type = 0;
    const WCHAR expected[] = L"chuỗi\0\u03a9\0";
    const WCHAR malformed[] = L"A\0\0B\0";
    RtlInitUnicodeString(&name, L"VigilMulti");
    RtlInitUnicodeString(&first, L"chuỗi");
    RtlInitUnicodeString(&second, L"\u03a9");
    T(NT_SUCCESS(S(CollCreate, NULL, &src)));
    if (!src) return;
    T(S(RegSetMulti, key, &name, src) == STATUS_INVALID_PARAMETER);
    ATTR a = attr(NULL, src);
    T(NT_SUCCESS(S(StrCreate, &first, &a, &s)) && NT_SUCCESS(S(CollAdd, src, s)));
    T(NT_SUCCESS(S(StrCreate, &second, &a, &s)) && NT_SUCCESS(S(CollAdd, src, s)));
    T(NT_SUCCESS(S(RegSetMulti, key, &name, src)));
    V(ObjDelete, src);
    T(NT_SUCCESS(S(RegQuery, key, &name, (ULONG)sizeof raw, raw, &bytes, &type)) &&
        type == REG_MULTI_SZ && bytes == sizeof expected && !memcmp(raw, expected, sizeof expected));
    T(NT_SUCCESS(S(CollCreate, NULL, &dest)));
    if (!dest) return;
    a = attr(NULL, dest); a.Cleanup = obj_cleanup; cleaned = 0;
    T(NT_SUCCESS(S(RegQueryMulti, key, &name, &a, dest)) && U(CollCount, dest) == 2);
    if (U(CollCount, dest) == 2) {
        V(StrGet, G(CollFirst, dest), &got); T(RtlEqualUnicodeString(&got, &first, FALSE));
        V(StrGet, G(CollLast, dest), &got); T(RtlEqualUnicodeString(&got, &second, FALSE));
    }
    T(NT_SUCCESS(S(RegSetU, key, &name, 42)));
    T(S(RegQueryMulti, key, &name, &a, dest) == STATUS_OBJECT_TYPE_MISMATCH && U(CollCount, dest) == 2);
    T(NT_SUCCESS(S(RegSet, key, &name, REG_MULTI_SZ, (ULONG)sizeof malformed, malformed)));
    T(!NT_SUCCESS(S(RegQueryMulti, key, &name, &a, dest)) && U(CollCount, dest) == 2);
    T(NT_SUCCESS(S(RegRemove, key, &name)));
    T(S(RegQueryMulti, key, &name, NULL, dest) == STATUS_OBJECT_NAME_NOT_FOUND);
    cleaned = 0; V(ObjDelete, dest); T(cleaned == 2);
}
static volatile LONG flush_count;
static VOID NTAPI flush_cb(H work) {
    (void)work;
    LARGE_INTEGER t;
    t.QuadPart = -20000;
    KeDelayExecutionThread(KernelMode, FALSE, &t);
    InterlockedIncrement(&flush_count);
}
static void test_work_flush(void) {
    H work = NULL;
    ATTR a = attr(NULL, device);
    WORKCFG cfg = { sizeof cfg, flush_cb, FALSE };
    T(NT_SUCCESS(S(WorkCreate, &cfg, &a, &work)));
    if (!work) return;
    // Giữ thêm tham chiếu không được làm Flush chờ vô hạn.
    V(ObjRef, work, NULL, 0, NULL);
    flush_count = 0;
    for (LONG i = 1; i <= 8; ++i) {
        V(WorkEnqueue, work);
        V(WorkFlush, work);
        T(flush_count == i);
    }
    V(ObjDeref, work, NULL, 0, NULL);
    V(ObjDelete, work);
}
static void self_test(void) {

    tests = first_bad = 0; H h, c, m, s; ATTR a = attr(NULL, device), b = attr(&file_type, device); PVOID p; SIZE_T n; UNICODE_STRING u, v; ULONG x;
    T(U(DrvWdm, drv) || 1); T(G(DrvWdm, drv)); T(X->magic == 0xABCD && G(ObjFromCtx, X) == device && !G(ObjCtx, device, &file_type));
    b.Cleanup = obj_cleanup; cleaned = 0; T(NT_SUCCESS(S(ObjCreate, &b, &h))); FileCtx *f = G(ObjCtx, h, &file_type); T(f && !f->opened); T(NT_SUCCESS(S(CollCreate, &a, &c)) && NT_SUCCESS(S(CollAdd, c, h)) && NT_SUCCESS(S(CollAdd, c, device)) && U(CollCount, c) == 2 && G(CollFirst, c) == h && G(CollLast, c) == device); V(CollRemove, c, h); T(U(CollCount, c) == 1 && G(CollItem, c, 0) == device); V(ObjDelete, h); T(cleaned == 1); V(ObjDelete, c);
    test_work_flush();
    test_r18_driver();
    T(NT_SUCCESS(S(MemCreate, &a, 512, 'fdmK', (SIZE_T)100, &m, &p)) && G(MemBuf, m, &n) == p && n == 100); T(NT_SUCCESS(S(MemIn, m, (SIZE_T)90, "0123456789", (SIZE_T)10)) && !memcmp((char *)p + 90, "0123456789", 10)); T(S(MemIn, m, (SIZE_T)91, "0123456789", (SIZE_T)10) == STATUS_BUFFER_TOO_SMALL); V(ObjDelete, m);
    T(NT_SUCCESS(S(LookCreate, NULL, (SIZE_T)64, 512, NULL, 'fdmK', &h)) && NT_SUCCESS(S(LookMem, h, &m)) && G(MemBuf, m, &n) && n == 64); V(ObjDelete, m); V(ObjDelete, h);
    RtlInitUnicodeString(&u, L"chuỗi"); T(NT_SUCCESS(S(StrCreate, &u, &a, &s))); V(StrGet, s, &v); T(RtlEqualUnicodeString(&u, &v, FALSE)); V(ObjDelete, s);
    T(NT_SUCCESS(S(SpinCreate, &a, &h))); V(SpinAcquire, h); T(KeGetCurrentIrql() == DISPATCH_LEVEL); V(SpinRelease, h); T(KeGetCurrentIrql() == PASSIVE_LEVEL); V(ObjDelete, h);
    LONGLONG t = -10000; T(NT_SUCCESS(S(WaitCreate, &a, &h)) && S(WaitAcquire, h, NULL) == 0 && S(WaitAcquire, h, &t) == STATUS_TIMEOUT); V(WaitRelease, h); T(S(WaitAcquire, h, &t) == 0); V(WaitRelease, h); V(ObjDelete, h);
    RtlInitUnicodeString(&u, L"Lan"); T(NT_SUCCESS(S(DrvParams, drv, KEY_ALL_ACCESS, NULL, &h)) && NT_SUCCESS(S(RegSetU, h, &u, 1234)) && NT_SUCCESS(S(RegQueryU, h, &u, &x)) && x == 1234); test_multi(h); V(RegClose, h);
    T(S(DmaCreate, device, NULL, NULL, &h) == STATUS_NOT_SUPPORTED); // DMA: chưa có thì trả lỗi rõ
}
static H held;
static VOID NTAPI on_control(H q, H r, SIZE_T out, SIZE_T in, ULONG code) {
    PUCHAR a = NULL, b = NULL; SIZE_T na = 0, nb = 0; NTSTATUS st = STATUS_SUCCESS; (void)q; ((ReqCtx *)G(ObjCtx, r, &req_type))->serial = 0x77;
    switch (code) {
    case M_XOR: if (NT_SUCCESS(st = S(ReqInBuf, r, (SIZE_T)1, &a, &na)) && NT_SUCCESS(st = S(ReqOutBuf, r, in, &b, &nb))) { for (SIZE_T i = 0; i < na; i++) b[i] = ~a[i]; V(ReqCompleteInfo, r, st, (ULONG_PTR)na); return; } break;
    case M_OUT: { H m; if (NT_SUCCESS(st = S(ReqInBuf, r, (SIZE_T)4, &a, NULL)) && NT_SUCCESS(st = S(ReqOutMem, r, &m))) { b = G(MemBuf, m, &nb); for (SIZE_T i = 0; i < nb; i++) b[i] = (UCHAR)(a[0] + i); V(ReqCompleteInfo, r, st, (ULONG_PTR)out); return; } break; }
    case M_NEITHER: st = S(ReqInBuf, r, (SIZE_T)1, &a, NULL); break; // INVALID_DEVICE_REQUEST theo tài liệu
    case M_PEND: st = S(ReqForward, r, X->pend); if (NT_SUCCESS(st)) return; break;
    case MA(20, METHOD_BUFFERED): { // giữ tham chiếu thứ hai qua lần hủy ở luồng khác
        H first = NULL;
        if (held) { st = STATUS_INVALID_DEVICE_STATE; break; }
        if (NT_SUCCESS(st = S(QFind, X->pend, NULL, NULL, NULL, &first))) {
            st = S(QFind, X->pend, first, NULL, NULL, &held);
            V(ObjDeref, first, NULL, 0, NULL);
        }
        break;
    }
    case MA(21, METHOD_BUFFERED): {
        H found = NULL;
        if (!held) { st = STATUS_INVALID_DEVICE_STATE; break; }
        st = S(QFound, X->pend, held, &found);
        V(ObjDeref, held, NULL, 0, NULL); held = NULL;
        if (NT_SUCCESS(st)) V(ReqComplete, found, STATUS_UNSUCCESSFUL);
        st = st == STATUS_NOT_FOUND && !found ? STATUS_SUCCESS : STATUS_UNSUCCESSFUL;
        break;
    }
    case M_KICK: { H o; if (NT_SUCCESS(st = S(QNext, X->pend, &o)) && NT_SUCCESS(st = S(ReqInBuf, r, (SIZE_T)4, &a, NULL)) && NT_SUCCESS(st = S(ReqOutBuf, o, (SIZE_T)4, &b, NULL))) { *(ULONG *)b = *(ULONG *)a; V(ReqCompleteInfo, o, STATUS_SUCCESS, (ULONG_PTR)4); } break; }
    case M_TIMER: if (NT_SUCCESS(st = S(ReqInBuf, r, (SIZE_T)4, &a, NULL))) { LONGLONG t = -10000LL * *(ULONG *)a; X->timer_req = r; U(TimerStart, X->timer, t); return; } break;
    case M_WORK: X->work_req = r; V(WorkEnqueue, X->work); return;
    case M_LAST: st = S(ReqForward, r, X->serial); if (NT_SUCCESS(st)) return; break;
    case M_FORGET: X->mark_req = r; V(ReqMark, r, on_mark_cancel); return;
    case M_CRASH: V(ReqComplete, r, STATUS_SUCCESS); V(ReqComplete, r, STATUS_SUCCESS); return; // hoàn thành hai lần: KMDF dừng máy
    case M_SELF: self_test(); if (NT_SUCCESS(st = S(ReqOutBuf, r, (SIZE_T)8, &b, NULL))) { ((ULONG *)b)[0] = tests; ((ULONG *)b)[1] = first_bad; V(ReqCompleteInfo, r, st, (ULONG_PTR)8); return; } break;
    case M_STAT: if (NT_SUCCESS(st = S(ReqOutBuf, r, sizeof(Stat), &b, NULL))) { X->stat.unused[0] = req_freed; X->stat.unused[1] = X->loaded; *(Stat *)b = X->stat; V(ReqCompleteInfo, r, st, (ULONG_PTR)sizeof(Stat)); return; } break;
    case M_NAME: { PUNICODE_STRING u = G(FileName, G(ReqFile, r)); FileCtx *f = G(ObjCtx, G(ReqFile, r), &file_type); if (f->opened != 1) st = STATUS_UNSUCCESSFUL; else if (NT_SUCCESS(st = S(ReqOutBuf, r, (SIZE_T)u->Length, &b, NULL))) { RtlCopyMemory(b, u->Buffer, u->Length); V(ReqCompleteInfo, r, st, (ULONG_PTR)u->Length); return; } break; }
    default: st = STATUS_INVALID_DEVICE_REQUEST;
    }
    V(ReqComplete, r, st);
}
static VOID NTAPI on_read(H q, H r, SIZE_T n) { PUCHAR p; (void)q; NTSTATUS st = S(ReqOutBuf, r, (SIZE_T)1, &p, NULL); if (NT_SUCCESS(st)) { if (n > X->data_n) n = X->data_n; V(WaitAcquire, X->lock, NULL); RtlCopyMemory(p, X->data, n); V(WaitRelease, X->lock); } else n = 0; V(ReqCompleteInfo, r, st, (ULONG_PTR)n); }
static VOID NTAPI on_write(H q, H r, SIZE_T n) { PUCHAR p; (void)q; NTSTATUS st = n > 256 ? STATUS_BUFFER_OVERFLOW : S(ReqInBuf, r, (SIZE_T)1, &p, NULL); if (NT_SUCCESS(st)) { RtlCopyMemory(X->data, p, n); X->data_n = (ULONG)n; } else n = 0; V(ReqCompleteInfo, r, st, (ULONG_PTR)n); }
static VOID NTAPI on_create(H d, H r, H f) { PUNICODE_STRING u = G(FileName, f); (void)d; X->stat.create++; ((FileCtx *)G(ObjCtx, f, &file_type))->opened = 1; V(ReqComplete, r, u->Length == 6 && u->Buffer[1] == L'x' ? STATUS_ACCESS_DENIED : STATUS_SUCCESS); }
static VOID NTAPI on_close(H f) { (void)f; X->stat.close++; }
static VOID NTAPI on_cleanup(H f) { (void)f; X->stat.cleanup++; }
static VOID NTAPI on_unload(H d) { (void)d; DbgPrint("EvtDriverUnload"); }
static VOID NTAPI stub_unload(PDRIVER_OBJECT d);
static PVOID wdf_unload; static UNICODE_STRING *reg;

static NTSTATUS start(PDRIVER_OBJECT d, PUNICODE_STRING path) {
    DRVCFG cfg = { sizeof cfg, NULL, on_unload, 1, 0 }; NTSTATUS st = S(DrvCreate, d, path, NULL, &cfg, &drv); if (!NT_SUCCESS(st)) return st;
    UNICODE_STRING name, link, sddl; RtlInitUnicodeString(&sddl, L"D:P(A;;GA;;;WD)"); PVOID init = G(CtlInit, drv, &sddl); if (!init) return STATUS_INSUFFICIENT_RESOURCES;
    RtlInitUnicodeString(&name, L"\\Device\\VigilKmdf"); if (!NT_SUCCESS(st = S(InitName, init, &name))) return st;
    V(InitIoType, init, 2); FILECFG fc = { sizeof fc, on_create, on_close, on_cleanup, 2, 4 }; ATTR fa = attr(&file_type, NULL), ra = attr(&req_type, NULL), da = attr(&dev_type, NULL); ra.Cleanup = req_cleanup; V(InitFile, init, &fc, &fa); V(InitReqAttr, init, &ra);
    if (!NT_SUCCESS(st = S(DevCreate, &init, &da, &device))) return st;
    if (init) return STATUS_UNSUCCESSFUL;
    X = G(ObjCtx, device, &dev_type); X->magic = 0xABCD; X->loaded = MINOR;
    RtlInitUnicodeString(&link, L"\\DosDevices\\VigilKmdf"); if (!NT_SUCCESS(st = S(DevLink, device, &link))) return st;
    QCFG q = { .Size = sizeof q, .Dispatch = 2, .Power = 2, .Default = TRUE, .Read = on_read, .Write = on_write, .Control = on_control, .Presented = ~0u }; if (!NT_SUCCESS(st = S(QCreate, device, &q, NULL, NULL))) return st;
    QCFG m = { .Size = sizeof m, .Dispatch = 3, .Power = 2, .Canceled = on_queue_cancel }; if (!NT_SUCCESS(st = S(QCreate, device, &m, NULL, &X->pend))) return st;
    QCFG s = { .Size = sizeof s, .Dispatch = 1, .Power = 2, .Control = on_serial }; if (!NT_SUCCESS(st = S(QCreate, device, &s, NULL, &X->serial))) return st;
    TIMERCFG tc = { sizeof tc, on_timer, 0, FALSE, 0, FALSE }; WORKCFG wc = { sizeof wc, on_work, FALSE }; ATTR a = attr(NULL, device); if (!NT_SUCCESS(st = S(TimerCreate, &tc, &a, &X->timer)) || !NT_SUCCESS(st = S(WorkCreate, &wc, &a, &X->work)) || !NT_SUCCESS(st = S(WaitCreate, &a, &X->lock))) return st;
    V(CtlDone, device); return STATUS_SUCCESS;
}
static VOID NTAPI stub_unload(PDRIVER_OBJECT d) { if (wdf_unload) ((PDRIVER_UNLOAD)wdf_unload)(d); WdfVersionUnbind(reg, &bind, glob); } // như phần đầu mà WDK ghép vào mọi driver KMDF
NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT d, PUNICODE_STRING path) {
    reg = path; NTSTATUS st = WdfVersionBind(d, path, &bind, &glob); if (!NT_SUCCESS(st)) return st;
    st = start(d, path); if (!NT_SUCCESS(st)) { WdfVersionUnbind(path, &bind, glob); return st; }
    wdf_unload = d->DriverUnload; d->DriverUnload = stub_unload; return st;
}
