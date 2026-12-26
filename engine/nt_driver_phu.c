// Nhóm hàm nhân phụ mà driver phần mềm hay cần: khóa gỡ thiết bị, khóa đọc ghi, hàng StartIo, hẹn giờ mỗi giây, ETW, lookaside Ex.
// Hàm nào engine không làm được thì trả lỗi thật của Windows và ghi nhật ký; không có hàm nào giả thành công.
#include "nt_driver_may.h"
#include <sched.h>
#include <unistd.h>

F(PhuZero) { return 0; }
F(WorkSize) { return 0x40; }
F(PhuOne) { return 1; }
F(PhuUnsupported) { klog("một hàm của nhân chưa có được gọi: trả STATUS_NOT_SUPPORTED"); return 0xC00000BBu; }
F(PhuNoPages) { klog("driver xin bộ nhớ vật lý liền nhau hoặc trang vật lý: engine không cấp"); return 0; }

// ---- IO_REMOVE_LOCK {gỡ, số đếm (4), event (8)} ----
F(IoInitializeRemoveLockEx) { u8 *l = P(u8, 0); memset(l, 0, 0x20); M(i32, l, 4) = 1; event_init(l + 8, T_SYNC, 0); return 0; }
F(IoAcquireRemoveLockEx) { u8 *l = P(u8, 0); atomic_fetch_add(&M(_Atomic i32, l, 4), 1); if (!*(volatile u8 *)l) return 0; if (atomic_fetch_sub(&M(_Atomic i32, l, 4), 1) == 1) event_signal(l + 8, 1); return 0xC0000056u; } // STATUS_DELETE_PENDING
F(IoReleaseRemoveLockEx) { u8 *l = P(u8, 0); if (atomic_fetch_sub(&M(_Atomic i32, l, 4), 1) == 1) event_signal(l + 8, 1); return 0; }
F(IoReleaseRemoveLockAndWaitEx) { u8 *l = P(u8, 0); *(volatile u8 *)l = 1; f_IoReleaseRemoveLockEx(c); if (atomic_fetch_sub(&M(_Atomic i32, l, 4), 1) > 1) { u64 e = (u64)l + 8; kwait(1, &e, false, NULL); } return 0; }

// ---- EX_SPIN_LOCK: bit 31 là người ghi, phần dưới là số người đọc ----
static void rw_wait(u32 *n, u64 l) { if (++*n < 64) sched_yield(); else { nanosleep(&(struct timespec){ 0, 100000 }, NULL); if (*n > 200000) bugcheck(0x133, 1, l, 0, 0); } }
static void rw_write(u32 *l) { u32 n = 0; while (atomic_fetch_or((_Atomic u32 *)l, 1u << 31) >> 31) rw_wait(&n, (u64)l); while (atomic_load((_Atomic u32 *)l) != 1u << 31) rw_wait(&n, (u64)l); }
static void rw_read(u32 *l) { u32 n = 0; for (;;) { u32 v = atomic_load((_Atomic u32 *)l); if (!(v >> 31) && atomic_compare_exchange_weak((_Atomic u32 *)l, &v, v + 1)) return; rw_wait(&n, (u64)l); } }
F(ExAcquireSpinLockExclusive) { u8 o = irql_raise(2); rw_write(P(u32, 0)); return o; }
F(ExAcquireSpinLockShared) { u8 o = irql_raise(2); rw_read(P(u32, 0)); return o; }
F(ExAcquireSpinLockExclusiveAtDpcLevel) { rw_write(P(u32, 0)); return 0; }
F(ExAcquireSpinLockSharedAtDpcLevel) { rw_read(P(u32, 0)); return 0; }
F(ExReleaseSpinLockExclusiveFromDpcLevel) { atomic_store(P(_Atomic u32, 0), 0); return 0; }
F(ExReleaseSpinLockSharedFromDpcLevel) { atomic_fetch_sub(P(_Atomic u32, 0), 1); return 0; }
F(ExReleaseSpinLockExclusive) { f_ExReleaseSpinLockExclusiveFromDpcLevel(c); irql_lower((u8)U32(1)); return 0; }
F(ExReleaseSpinLockShared) { f_ExReleaseSpinLockSharedFromDpcLevel(c); irql_lower((u8)U32(1)); return 0; }
F(ExTryConvertSharedSpinLockExclusive) { u32 one = 1; return atomic_compare_exchange_strong(P(_Atomic u32, 0), &one, 1u << 31); }

// ---- KDEVICE_QUEUE {loại, cỡ, danh sách (8), khóa (18), bận (20)} và StartIo; mục trong IRP ở 78: {danh sách, khóa xếp (10), đang nằm (14)} ----
static void dq_ready(u64 *q) { if (!q[1]) q[1] = q[2] = (u64)&q[1]; }
static bool dq_put(u64 *q, u64 *e, bool sorted, u32 key) { // false: hàng rảnh, giờ thành bận
    pthread_mutex_lock(&kmu); dq_ready(q); bool busy = M(u8, q, 0x20);
    if (busy) { u64 *at = &q[1]; if (sorted) while ((u64 *)at[0] != &q[1] && M(u32, at[0], 0x10) <= key) at = (u64 *)at[0]; else at = (u64 *)q[2]; u64 *next = (u64 *)at[0]; e[0] = (u64)next; e[1] = (u64)at; next[1] = (u64)e; at[0] = (u64)e; M(u32, e, 0x10) = key; }
    M(u8, e, 0x14) = busy; M(u8, q, 0x20) = 1; pthread_mutex_unlock(&kmu); return busy;
}
static u64 *dq_get(u64 *q, bool sorted, u32 key) { pthread_mutex_lock(&kmu); dq_ready(q); u64 *e = NULL; if (q[1] == (u64)&q[1]) M(u8, q, 0x20) = 0; else { e = (u64 *)q[1]; if (sorted) for (u64 *x = e; x != &q[1]; x = (u64 *)x[0]) if (M(u32, x, 0x10) >= key) { e = x; break; } ((u64 *)e[1])[0] = e[0]; ((u64 *)e[0])[1] = e[1]; M(u8, e, 0x14) = 0; } pthread_mutex_unlock(&kmu); return e; }
F(KeInitializeDeviceQueue) { u64 *q = P(u64, 0); memset(q, 0, 0x28); M(u16, q, 0) = 20; M(u16, q, 2) = 0x28; dq_ready(q); return 0; }
F(KeInsertDeviceQueue) { return dq_put(P(u64, 0), P(u64, 1), false, 0); }
F(KeInsertByKeyDeviceQueue) { return dq_put(P(u64, 0), P(u64, 1), true, U32(2)); }
F(KeRemoveDeviceQueue) { return (u64)dq_get(P(u64, 0), false, 0); }
F(KeRemoveByKeyDeviceQueue) { return (u64)dq_get(P(u64, 0), true, U32(1)); }
F(KeRemoveEntryDeviceQueue) { u64 *e = P(u64, 1); pthread_mutex_lock(&kmu); bool in = M(u8, e, 0x14); if (in) { ((u64 *)e[1])[0] = e[0]; ((u64 *)e[0])[1] = e[1]; M(u8, e, 0x14) = 0; } pthread_mutex_unlock(&kmu); return in; }
static void start_io(u64 dev, u64 irp) { u8 o = irql_raise(2); u64 fn = M(u64, M(u64, dev, DEV_DRV), 0x60); M(u64, dev, 0x20) = irp; if (irp && fn) call(fn, dev, irp); irql_lower(o); }
F(IoStartPacket) { // (thiết bị, irp, *khóa xếp, hàm hủy)
    u64 dev = arg(c, 0), irp = arg(c, 1); u8 old = (u8)K(KeRaiseIrqlToDpcLevel, 0ull); if (arg(c, 3)) M(u64, irp, IRP_CANCEL_FN) = arg(c, 3);
    bool queued = dq_put(&M(u64, dev, DEV_QUEUE), &M(u64, irp, 0x78), P(u32, 2), P(u32, 2) ? *P(u32, 2) : 0);
    if (!queued) start_io(dev, irp); else if (arg(c, 3) && M(u8, irp, IRP_CANCEL)) K(IoCancelIrp, irp);
    irql_lower(old); return 0;
}
F(IoStartNextPacket) { u64 *e = dq_get(&M(u64, arg(c, 0), DEV_QUEUE), false, 0); start_io(arg(c, 0), e ? (u64)e - 0x78 : 0); return 0; }
F(IoStartNextPacketByKey) { u64 *e = dq_get(&M(u64, arg(c, 0), DEV_QUEUE), true, U32(2)); start_io(arg(c, 0), e ? (u64)e - 0x78 : 0); return 0; }

// ---- hẹn giờ mỗi giây của thiết bị ----
typedef struct { u64 k[16], dev, fn, ctx; } Second;
F(IoSecondDpc) { Second *s = P(Second, 1); call(s->fn, s->dev, s->ctx); return 0; }
F(IoInitializeTimer) { Second *s = pool(sizeof *s); if (!s) return ST_NOMEM; memset(s, 0, sizeof *s); s->dev = arg(c, 0); s->fn = arg(c, 1); s->ctx = arg(c, 2); static u64 fn; if (!fn) fn = native_stub("ntoskrnl", "IoSecondDpc", f_IoSecondDpc); K(KeInitializeTimerEx, (u64)s->k, 1ull); K(KeInitializeDpc, (u64)(s->k + 8), fn, (u64)s); M(u64, s->dev, 0x28) = (u64)s; return 0; }
F(IoStartTimer) { u64 s = M(u64, arg(c, 0), 0x28); if (s) K(KeSetTimerEx, s, (u64)-10000000ll, 1000ull, s + 64); return 0; }
F(IoStopTimer) { u64 s = M(u64, arg(c, 0), 0x28); if (s) K(KeCancelTimer, s); return 0; }

// ---- lặt vặt ----
F(IoInitializeWorkItem) { memset(P(void, 1), 0, 0x40); *P(u64, 1) = arg(c, 0); return 0; }
F(IoSetCompletionRoutineEx) { u8 *s = M(u8 *, arg(c, 1), IRP_CUR) - SL_SIZE; M(u64, s, SL_DONE) = arg(c, 2); M(u64, s, SL_CTX) = arg(c, 3); s[SL_CONTROL] = (u8)((U32(4) & 0xff ? 0x40 : 0) | (U32(5) & 0xff ? 0x80 : 0) | (U32(6) & 0xff ? 0x20 : 0)); return 0; }
F(IoIsWdmVersionAvailable) { u32 a = U32(0) & 0xff, b = U32(1) & 0xff; return a < 6 || (a == 6 && b == 0); } // như Windows từ Vista trở đi
F(IoCreateFile) { u64 a[11]; for (int i = 0; i < 11; i++) a[i] = arg(c, i); return guest_call(c, routine("ntoskrnl.exe", "ZwCreateFile", 0), 11, a); }
F(IoGetStackLimits) { u8 *t = (u8 *)c->gs; *P(u64, 0) = M(u64, t, 0x10); *P(u64, 1) = M(u64, t, 8); return 0; }
F(NamedEvent) { u64 h = 0, oa[6] = { 48, 0, arg(c, 0), 0x280 }, o = 0; if ((u32)K(ZwCreateEvent, (u64)&h, 0x1F0003ull, (u64)oa, c->r[R11] & 1, 1ull) >> 31) return 0; if ((u32)K(ObReferenceObjectByHandle, h, 0ull, 0ull, 0ull, (u64)&o, 0ull) >> 31) { K(ZwClose, h); return 0; } *P(u64, 1) = h; return o; }
F(IoCreateNotificationEvent) { c->r[R11] = 0; return f_NamedEvent(c); }
F(IoCreateSynchronizationEvent) { c->r[R11] = 1; return f_NamedEvent(c); }
F(KeSetCoalescableTimer) { return K(KeSetTimerEx, arg(c, 0), arg(c, 1), (u64)U32(2), arg(c, 4)); }
F(KePulseEvent) { i32 old = event_signal(P(void, 0), 1); event_signal(P(void, 0), 0); return (u64)(i64)old; }
F(KeExpandKernelStackAndCallout) { call(arg(c, 0), arg(c, 1)); return 0; }
F(KeGetProcessorIndexFromNumber) { const u16 *p = P(u16, 0); return p[0] ? 0xffffffffu : (u64)*(const u8 *)(p + 1); }
F(KeGetProcessorNumberFromIndex) { u8 *o = P(u8, 1); if (U32(0) >= (u32)sysconf(_SC_NPROCESSORS_CONF)) return 0xC000000Du; memset(o, 0, 4); o[2] = (u8)U32(0); return 0; }
F(ExInterlockedAddUlong) { return atomic_fetch_add(P(_Atomic u32, 0), U32(1)); }
F(ExInterlockedAddLargeInteger) { return atomic_fetch_add(P(_Atomic u64, 0), arg(c, 1)); }
F(ExAcquireRundownProtectionEx) { for (u32 n = U32(1), i = 0; i < n; i++) if (!(K(ExAcquireRundownProtection, arg(c, 0)) & 0xff)) { while (i--) K(ExReleaseRundownProtection, arg(c, 0)); return 0; } return 1; }
F(ExReleaseRundownProtectionEx) { for (u32 n = U32(1); n--;) K(ExReleaseRundownProtection, arg(c, 0)); return 0; }
F(ExInitializeLookasideListEx) { // (danh sách, Allocate, Free, loại vùng nhớ, cờ, cỡ, nhãn, sâu). Hàm lấy, trả nằm trong mã driver và truyền thêm con trỏ danh sách
    u8 *l = P(u8, 0); memset(l, 0, 0x60); M(u16, l, 0x10) = 256; M(u16, l, 0x12) = 256; M(u32, l, 0x24) = U32(3); M(u32, l, 0x28) = U32(6); M(u32, l, 0x2c) = U32(5);
    M(u64, l, 0x30) = arg(c, 1) ? arg(c, 1) : routine("ntoskrnl.exe", "ExAllocatePoolWithTag", 0); M(u64, l, 0x38) = arg(c, 2) ? arg(c, 2) : routine("ntoskrnl.exe", "ExFreePool", 0); return 0;
}
F(ExDeleteLookasideListEx) { u8 *l = P(u8, 0); u64 e; while ((e = api("kernel32", "InterlockedPopEntrySList", 1, (u64)l))) call(M(u64, l, 0x38), e, (u64)l); return 0; }
F(ExAllocatePoolWithQuota) { return (u64)pool(arg(c, 1)); }
F(MmAllocateNonCachedMemory) { return (u64)pool((arg(c, 0) + 4095) & ~4095ull); }
F(MmFreeNonCachedMemory) { pool_free(P(void, 0)); return 0; }
F(MmSizeOfMdl) { u64 v = arg(c, 0) & 4095; return MDL_SIZE + 8 * ((v + arg(c, 1) + 4095) >> 12); }
F(EtwRegister) { if (P(u64, 3)) *P(u64, 3) = 1; return 0; } // không có phiên theo dõi nào: đăng ký được, mọi bộ lọc đều tắt
F(TagHandle) { return K(ObReferenceObjectByHandle, arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 5), arg(c, 6)); }
F(TagRef) { return K(ObfReferenceObject, arg(c, 0)); }
F(TagDeref) { return K(ObfDereferenceObject, arg(c, 0)); }

#define AS(n, f) { "ntoskrnl", #n, f_##f, NULL },
const Api kernel_phu[] = {
    D(IoInitializeRemoveLockEx) D(IoAcquireRemoveLockEx) D(IoReleaseRemoveLockEx) D(IoReleaseRemoveLockAndWaitEx)
    D(ExAcquireSpinLockExclusive) D(ExAcquireSpinLockShared) D(ExAcquireSpinLockExclusiveAtDpcLevel) D(ExAcquireSpinLockSharedAtDpcLevel) D(ExReleaseSpinLockExclusive) D(ExReleaseSpinLockShared) D(ExReleaseSpinLockExclusiveFromDpcLevel) D(ExReleaseSpinLockSharedFromDpcLevel) D(ExTryConvertSharedSpinLockExclusive)
    D(KeInitializeDeviceQueue) D(KeInsertDeviceQueue) D(KeInsertByKeyDeviceQueue) D(KeRemoveDeviceQueue) D(KeRemoveByKeyDeviceQueue) D(KeRemoveEntryDeviceQueue) D(IoStartPacket) D(IoStartNextPacket) D(IoStartNextPacketByKey) AS(IoSetStartIoAttributes, PhuZero)
    D(IoInitializeTimer) D(IoStartTimer) D(IoStopTimer) D(IoInitializeWorkItem) AS(IoUninitializeWorkItem, PhuZero) { "ntoskrnl", "IoSizeofWorkItem", f_WorkSize, NULL }, D(IoSetCompletionRoutineEx) D(IoIsWdmVersionAvailable) D(IoCreateFile) D(IoGetStackLimits) D(IoCreateNotificationEvent) D(IoCreateSynchronizationEvent)
    AS(IoAllocateErrorLogEntry, PhuZero) AS(IoWriteErrorLogEntry, PhuZero) AS(IoFreeErrorLogEntry, PhuZero) AS(IoGetTopLevelIrp, PhuZero) AS(IoSetTopLevelIrp, PhuZero) AS(PsIsSystemThread, PhuOne) AS(IoIsSystemThread, PhuOne)
    D(KeSetCoalescableTimer) D(KePulseEvent) D(KeExpandKernelStackAndCallout) D(KeGetProcessorIndexFromNumber) D(KeGetProcessorNumberFromIndex) AS(KeGetCurrentNodeNumber, PhuZero) AS(KeQueryHighestNodeNumber, PhuZero)
    AS(KeSaveExtendedProcessorState, PhuZero) AS(KeRestoreExtendedProcessorState, PhuZero) AS(KeSaveFloatingPointState, PhuZero) AS(KeRestoreFloatingPointState, PhuZero) AS(KeRegisterBugCheckCallback, PhuZero) AS(KeDeregisterBugCheckCallback, PhuZero) AS(KeRegisterBugCheckReasonCallback, PhuZero) AS(KeDeregisterBugCheckReasonCallback, PhuZero)
    D(ExInterlockedAddUlong) D(ExInterlockedAddLargeInteger) D(ExAcquireRundownProtectionEx) D(ExReleaseRundownProtectionEx) D(ExInitializeLookasideListEx) D(ExDeleteLookasideListEx) D(ExAllocatePoolWithQuota)
    D(MmAllocateNonCachedMemory) D(MmFreeNonCachedMemory) D(MmSizeOfMdl) AS(MmAllocateContiguousMemory, PhuNoPages) AS(MmAllocateContiguousMemorySpecifyCache, PhuNoPages) AS(MmFreeContiguousMemory, PhuZero) AS(MmFreeContiguousMemorySpecifyCache, PhuZero) AS(MmAllocatePagesForMdl, PhuNoPages) AS(MmAllocatePagesForMdlEx, PhuNoPages) AS(MmFreePagesFromMdl, PhuZero)
    AS(MmLockPagableImageSection, PhuOne) AS(MmIsDriverVerifyingByAddress, PhuZero) AS(IoWMIRegistrationControl, PhuUnsupported)
    D(EtwRegister) AS(EtwUnregister, PhuZero) AS(EtwWrite, PhuZero) AS(EtwWriteTransfer, PhuZero) AS(EtwWriteEx, PhuZero) AS(EtwEventEnabled, PhuZero) AS(EtwProviderEnabled, PhuZero) AS(EtwSetInformation, PhuZero)
    AS(ObReferenceObjectByHandleWithTag, TagHandle) AS(ObfReferenceObjectWithTag, TagRef) AS(ObfDereferenceObjectWithTag, TagDeref) AS(PoStartNextPowerIrp, PhuZero)
    { NULL, NULL, NULL, NULL }
};
