// Driver mẫu thuần phần mềm, tự viết, để thử máy chủ driver của engine. Dựng bằng mingw: không WDK, không tải gì.
#include <ntddk.h>
#include "mau.h"

typedef struct { IO_CSQ csq; LIST_ENTRY list; KSPIN_LOCK lock; Stat stat; ULONG last; PKEVENT event; KTIMER timer; KDPC dpc; PIRP timer_irp; UCHAR data[256]; ULONG data_n; FAST_MUTEX mutex; } Ext;
static PDEVICE_OBJECT main_dev, direct_dev; static UNICODE_STRING reg_path; static WCHAR reg_buf[260];

static NTSTATUS done(PIRP irp, NTSTATUS st, ULONG_PTR info) { irp->IoStatus.Status = st; irp->IoStatus.Information = info; IoCompleteRequest(irp, IO_NO_INCREMENT); return st; }

// ---- hàng đợi hủy được ----
static VOID NTAPI q_insert(PIO_CSQ q, PIRP i) { Ext *x = CONTAINING_RECORD(q, Ext, csq); InsertTailList(&x->list, &i->Tail.Overlay.ListEntry); }
static VOID NTAPI q_remove(PIO_CSQ q, PIRP i) { (void)q; RemoveEntryList(&i->Tail.Overlay.ListEntry); }
static PIRP NTAPI q_peek(PIO_CSQ q, PIRP i, PVOID ctx) {
    Ext *x = CONTAINING_RECORD(q, Ext, csq);
    for (PLIST_ENTRY e = i ? i->Tail.Overlay.ListEntry.Flink : x->list.Flink; e != &x->list; e = e->Flink) { PIRP n = CONTAINING_RECORD(e, IRP, Tail.Overlay.ListEntry); if (!ctx || IoGetCurrentIrpStackLocation(n)->FileObject == ctx) return n; }
    return NULL;
}
static VOID NTAPI q_lock(PIO_CSQ q, PKIRQL o) { KeAcquireSpinLock(&CONTAINING_RECORD(q, Ext, csq)->lock, o); }
static VOID NTAPI q_unlock(PIO_CSQ q, KIRQL o) { KeReleaseSpinLock(&CONTAINING_RECORD(q, Ext, csq)->lock, o); }
static VOID NTAPI q_cancelled(PIO_CSQ q, PIRP i) { InterlockedIncrement((LONG *)&CONTAINING_RECORD(q, Ext, csq)->stat.cancelled); done(i, STATUS_CANCELLED, 0); }

static VOID NTAPI timer_dpc(PKDPC d, PVOID ctx, PVOID a, PVOID b) { (void)d; (void)a; (void)b; Ext *x = ctx; PIRP i = InterlockedExchangePointer((PVOID *)&x->timer_irp, NULL); if (i) { *(ULONG *)i->AssociatedIrp.SystemBuffer = KeGetCurrentIrql(); done(i, STATUS_SUCCESS, 4); } }
typedef struct { PIO_WORKITEM w; PIRP irp; Ext *x; } Work;
static VOID NTAPI work_irp(PDEVICE_OBJECT dev, PVOID ctx) { (void)dev; Work *w = ctx; LARGE_INTEGER t; t.QuadPart = -200000; KeDelayExecutionThread(KernelMode, FALSE, &t); *(ULONG *)w->irp->AssociatedIrp.SystemBuffer = 0x600D; done(w->irp, STATUS_SUCCESS, 4); IoFreeWorkItem(w->w); ExFreePoolWithTag(w, 'uaM '); }
static VOID NTAPI work_event(PDEVICE_OBJECT dev, PVOID ctx) { (void)dev; Work *w = ctx; if (w->x->event) KeSetEvent(w->x->event, 0, FALSE); IoFreeWorkItem(w->w); ExFreePoolWithTag(w, 'uaM '); }
static Work *work(PDEVICE_OBJECT dev, PIRP irp) { Work *w = ExAllocatePoolWithTag(NonPagedPool, sizeof *w, 'uaM '); w->w = IoAllocateWorkItem(dev); w->irp = irp; w->x = dev->DeviceExtension; return w; }

// ---- tự kiểm các hàm của nhân ----
static ULONG tests, first_bad;
static void check(int ok, ULONG line) { tests++; if (!ok && !first_bad) first_bad = line; }
#define T(c) check(!!(c), __LINE__)
static KEVENT go, ack; static KSEMAPHORE sem; static KMUTEX mutex; static ERESOURCE res; static volatile LONG shared_n;
static VOID NTAPI thread(PVOID ctx) {
    LARGE_INTEGER t; t.QuadPart = -50000000; T(ctx == &go && KeGetCurrentIrql() == PASSIVE_LEVEL && PsGetCurrentProcessId() == (HANDLE)4);
    T(KeWaitForSingleObject(&go, Executive, KernelMode, FALSE, &t) == STATUS_SUCCESS);
    T(KeWaitForSingleObject(&mutex, Executive, KernelMode, FALSE, &t) == STATUS_SUCCESS); shared_n++; KeReleaseMutex(&mutex, FALSE);
    KeReleaseSemaphore(&sem, 0, 2, FALSE); KeSetEvent(&ack, 0, FALSE); PsTerminateSystemThread(STATUS_SUCCESS);
}
static VOID NTAPI count_dpc(PKDPC d, PVOID ctx, PVOID a, PVOID b) { (void)d; if (a == (PVOID)1 && b == (PVOID)2) InterlockedIncrement(ctx); }
static NTSTATUS NTAPI on_done(PDEVICE_OBJECT dev, PIRP irp, PVOID ctx) { (void)dev; *(NTSTATUS *)ctx = irp->IoStatus.Status; return STATUS_MORE_PROCESSING_REQUIRED; }
static void self_test(PDEVICE_OBJECT dev) {
    LARGE_INTEGER t, a, b; HANDLE h; PVOID o; OBJECT_ATTRIBUTES oa; IO_STATUS_BLOCK io; tests = first_bad = 0;
    {
        typedef ULONG (NTAPI *Count)(USHORT);
        typedef ULONG (NTAPI *Index)(PULONG);
        typedef NTSTATUS (NTAPI *Number)(ULONG,PULONG);
        UNICODE_STRING c0 = RTL_CONSTANT_STRING(L"KeQueryActiveProcessorCountEx");
        UNICODE_STRING c1 = RTL_CONSTANT_STRING(L"KeGetProcessorIndexFromNumber");
        UNICODE_STRING c2 = RTL_CONSTANT_STRING(L"KeGetProcessorNumberFromIndex");
        UNICODE_STRING c3 = RTL_CONSTANT_STRING(L"KeGetCurrentProcessorNumberEx");
        Count count = (Count)MmGetSystemRoutineAddress(&c0);
        Index index = (Index)MmGetSystemRoutineAddress(&c1);
        Number number = (Number)MmGetSystemRoutineAddress(&c2);
        Index current = (Index)MmGetSystemRoutineAddress(&c3);
        T(count && index && number && current);
        if (count && index && number && current) {
            ULONG n = count(0), p = 0;
            T(n && n <= 64 && count(0xffff) == n && count(1) == 0);
            for (ULONG i = 0; i < n && i < 64; ++i)
                T(number(i,&p) == STATUS_SUCCESS && p == (i << 16) && index(&p) == i);
            T(number(n,&p) == STATUS_INVALID_PARAMETER);
            p = 1; T(index(&p) == 0xffffffffu);
            p = n << 16; T(index(&p) == 0xffffffffu);
            ULONG cpu = current(&p);
            T(cpu < n && index(&p) == cpu && current(NULL) < n);
        }
    }
    KIRQL old; T(KeGetCurrentIrql() == PASSIVE_LEVEL); KeRaiseIrql(DISPATCH_LEVEL, &old); T(old == PASSIVE_LEVEL && KeGetCurrentIrql() == DISPATCH_LEVEL); KeLowerIrql(old); T(KeGetCurrentIrql() == PASSIVE_LEVEL);
    KSPIN_LOCK l; KLOCK_QUEUE_HANDLE qh; KeInitializeSpinLock(&l); KeAcquireSpinLock(&l, &old); T(KeGetCurrentIrql() == DISPATCH_LEVEL); KeReleaseSpinLock(&l, old); KeAcquireInStackQueuedSpinLock(&l, &qh); T(l); KeReleaseInStackQueuedSpinLock(&qh); T(!l && !KeGetCurrentIrql());
    // luồng, event, mutex, semaphore
    KeInitializeEvent(&go, NotificationEvent, FALSE); KeInitializeEvent(&ack, SynchronizationEvent, FALSE); KeInitializeSemaphore(&sem, 0, 5); KeInitializeMutex(&mutex, 0); shared_n = 0;
    InitializeObjectAttributes(&oa, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    T(NT_SUCCESS(PsCreateSystemThread(&h, THREAD_ALL_ACCESS, &oa, NULL, NULL, thread, &go))); T(NT_SUCCESS(ObReferenceObjectByHandle(h, THREAD_ALL_ACCESS, NULL, KernelMode, &o, NULL))); ZwClose(h);
    t.QuadPart = 0; T(KeWaitForSingleObject(&ack, Executive, KernelMode, FALSE, &t) == STATUS_TIMEOUT); T(KeSetEvent(&go, 0, FALSE) == 0); T(KeReadStateEvent(&go));
    t.QuadPart = -50000000; PVOID both[2] = { &ack, o }; KWAIT_BLOCK wb[4]; T(KeWaitForMultipleObjects(2, both, WaitAll, Executive, KernelMode, FALSE, &t, wb) == STATUS_SUCCESS); ObDereferenceObject(o); T(shared_n == 1);
    T(KeWaitForSingleObject(&sem, Executive, KernelMode, FALSE, &t) == 0 && KeWaitForSingleObject(&sem, Executive, KernelMode, FALSE, &t) == 0); t.QuadPart = -10000; T(KeWaitForSingleObject(&sem, Executive, KernelMode, FALSE, &t) == STATUS_TIMEOUT); T(KeResetEvent(&go) == 1 && !KeReadStateEvent(&go));
    T(KeWaitForSingleObject(&mutex, Executive, KernelMode, FALSE, NULL) == 0 && KeWaitForSingleObject(&mutex, Executive, KernelMode, FALSE, NULL) == 0); KeReleaseMutex(&mutex, FALSE); KeReleaseMutex(&mutex, FALSE);
    T(NT_SUCCESS(ExInitializeResourceLite(&res))); T(ExAcquireResourceExclusiveLite(&res, TRUE) && ExAcquireResourceExclusiveLite(&res, TRUE)); ExReleaseResourceLite(&res); ExReleaseResourceLite(&res); T(ExAcquireResourceSharedLite(&res, FALSE)); ExReleaseResourceLite(&res); ExDeleteResourceLite(&res);
    // DPC, hẹn giờ
    static KDPC d; static LONG hits; hits = 0; KeInitializeDpc(&d, count_dpc, &hits); T(KeInsertQueueDpc(&d, (PVOID)1, (PVOID)2)); KeFlushQueuedDpcs(); T(hits == 1);
    static KTIMER tm; KeInitializeTimerEx(&tm, SynchronizationTimer); t.QuadPart = -100000; KeQuerySystemTime(&a); T(!KeSetTimerEx(&tm, t, 10, NULL)); for (int i = 0; i < 3; i++) T(KeWaitForSingleObject(&tm, Executive, KernelMode, FALSE, NULL) == 0); T(KeCancelTimer(&tm)); T(!KeCancelTimer(&tm)); KeQuerySystemTime(&b); T(b.QuadPart - a.QuadPart >= 250000 && b.QuadPart - a.QuadPart < 100000000);
    a = KeQueryPerformanceCounter(&b); T(b.QuadPart > 0 && KeQueryPerformanceCounter(NULL).QuadPart >= a.QuadPart); T(KeQueryActiveProcessors() & 1); T(PsGetCurrentProcess() == IoGetCurrentProcess()); T((PVOID)KeGetCurrentThread() == (PVOID)PsGetCurrentThread());
    T(*(volatile ULONG *)0xFFFFF7800000026C == 10); // KUSER_SHARED_DATA.NtMajorVersion ở địa chỉ của nhân
    // bộ nhớ, danh sách
    static NPAGED_LOOKASIDE_LIST look; ExInitializeNPagedLookasideList(&look, NULL, NULL, 0, 64, 'uaM ', 0); PVOID p[8]; for (int i = 0; i < 8; i++) { p[i] = ExAllocateFromNPagedLookasideList(&look); T(p[i]); RtlFillMemory(p[i], 64, i); } T(*(UCHAR *)p[3] == 3); for (int i = 0; i < 8; i++) ExFreeToNPagedLookasideList(&look, p[i]); ExDeleteNPagedLookasideList(&look);
    LIST_ENTRY head, e1, e2; InitializeListHead(&head); T(!ExInterlockedInsertTailList(&head, &e1, &l)); T(ExInterlockedInsertTailList(&head, &e2, &l) == &e1); T(ExInterlockedRemoveHeadList(&head, &l) == &e1 && ExInterlockedRemoveHeadList(&head, &l) == &e2 && !ExInterlockedRemoveHeadList(&head, &l));
    PUCHAR buf = ExAllocatePoolWithTag(NonPagedPool, 10000, 'uaM '); PMDL m = IoAllocateMdl(buf + 5, 9000, FALSE, FALSE, NULL); T(m); MmBuildMdlForNonPagedPool(m); T(MmGetSystemAddressForMdlSafe(m, NormalPagePriority) == buf + 5 && MmGetMdlByteCount(m) == 9000 && MmIsAddressValid(buf)); T(!MmIsAddressValid(NULL)); IoFreeMdl(m);
    // tên hàm, chuỗi, registry, tệp
    UNICODE_STRING u, v; RtlInitUnicodeString(&u, L"KeSetEvent"); PVOID fn = MmGetSystemRoutineAddress(&u); T(fn); if (fn) { ((LONG (NTAPI *)(PRKEVENT, KPRIORITY, BOOLEAN))fn)(&go, 0, FALSE); T(KeReadStateEvent(&go)); } RtlInitUnicodeString(&u, L"KhongCoHamNay"); T(!MmGetSystemRoutineAddress(&u));
    InitializeObjectAttributes(&oa, &reg_path, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL); T(NT_SUCCESS(ZwOpenKey(&h, KEY_ALL_ACCESS, &oa)));
    ULONG n = 77, got = 0; UCHAR info[128]; RtlInitUnicodeString(&u, L"Thu"); T(NT_SUCCESS(ZwSetValueKey(h, &u, 0, REG_DWORD, &n, 4))); T(NT_SUCCESS(ZwQueryValueKey(h, &u, KeyValuePartialInformation, info, sizeof info, &got)) && *(ULONG *)((KEY_VALUE_PARTIAL_INFORMATION *)info)->Data == 77); ZwClose(h);
    RtlInitUnicodeString(&u, L"\\??\\C:\\vigil-driver-mau.txt"); InitializeObjectAttributes(&oa, &u, OBJ_KERNEL_HANDLE, NULL, NULL);
    NTSTATUS fs; T(NT_SUCCESS(fs = ZwCreateFile(&h, GENERIC_WRITE | SYNCHRONIZE, &oa, &io, NULL, FILE_ATTRIBUTE_NORMAL, 0, FILE_OVERWRITE_IF, FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0))); if (fs) DbgPrint("ZwCreateFile %x", fs); T(NT_SUCCESS(ZwWriteFile(h, NULL, NULL, NULL, &io, "nhan", 4, NULL, NULL)) && io.Information == 4); ZwClose(h);
    RtlInitUnicodeString(&u, L"abc"); RtlInitUnicodeString(&v, L"ABC"); T(RtlEqualUnicodeString(&u, &v, TRUE) && !RtlEqualUnicodeString(&u, &v, FALSE));
    // IRP tự dựng gửi cho chính mình
    KEVENT ev; KeInitializeEvent(&ev, NotificationEvent, FALSE); ULONG in = 0x01020304, out = 0; PIRP irp = IoBuildDeviceIoControlRequest(M_XOR, dev, &in, 4, &out, 4, FALSE, &ev, &io); T(irp); NTSTATUS st = IoCallDriver(dev, irp); if (st == STATUS_PENDING) KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL); T(NT_SUCCESS(io.Status) && io.Information == 4 && out == ~in);
    irp = IoAllocateIrp(dev->StackSize, FALSE); st = 0; PIO_STACK_LOCATION s = IoGetNextIrpStackLocation(irp); s->MajorFunction = IRP_MJ_QUERY_EA; IoSetCompletionRoutine(irp, on_done, &st, TRUE, TRUE, TRUE); T(IoCallDriver(dev, irp) == STATUS_INVALID_DEVICE_REQUEST && st == STATUS_INVALID_DEVICE_REQUEST); IoFreeIrp(irp);
    ExFreePoolWithTag(buf, 'uaM '); DbgPrint("tu kiem %d phep, %s", tests, first_bad ? "co sai" : "dat");
}

// ---- hàm xử lý IRP ----
static NTSTATUS NTAPI on_file(PDEVICE_OBJECT dev, PIRP irp) {
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(irp); Ext *x = main_dev->DeviceExtension; (void)dev;
    if (s->MajorFunction == IRP_MJ_CREATE) { if (s->FileObject->FileName.Length == 6 && s->FileObject->FileName.Buffer[1] == L'x') return done(irp, STATUS_ACCESS_DENIED, 0); InterlockedIncrement((LONG *)&x->stat.create); x->stat.pid = (ULONG)(ULONG_PTR)PsGetCurrentProcessId(); s->FileObject->FsContext = (PVOID)0x5678; }
    else if (s->MajorFunction == IRP_MJ_CLEANUP) { PIRP i; if (s->FileObject->FsContext == (PVOID)0x5678) InterlockedIncrement((LONG *)&x->stat.cleanup); while ((i = IoCsqRemoveNextIrp(&x->csq, s->FileObject))) done(i, STATUS_CANCELLED, 0); }
    else { InterlockedIncrement((LONG *)&x->stat.close); if (x->event) { ObDereferenceObject(x->event); x->event = NULL; } }
    return done(irp, STATUS_SUCCESS, 0);
}
static NTSTATUS NTAPI on_rw(PDEVICE_OBJECT dev, PIRP irp) {
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(irp); Ext *x = main_dev->DeviceExtension; ULONG n = s->Parameters.Read.Length, at = s->Parameters.Read.ByteOffset.LowPart;
    PUCHAR p = dev->Flags & DO_DIRECT_IO ? n ? MmGetSystemAddressForMdlSafe(irp->MdlAddress, NormalPagePriority) : NULL : irp->AssociatedIrp.SystemBuffer;
    ExAcquireFastMutex(&x->mutex);
    if (s->MajorFunction == IRP_MJ_WRITE) { if (at > 256) n = 0; else if (n > 256 - at) n = 256 - at; RtlCopyMemory(x->data + at, p, n); if (at + n > x->data_n) x->data_n = at + n; }
    else { if (at >= x->data_n) n = 0; else if (n > x->data_n - at) n = x->data_n - at; RtlCopyMemory(p, x->data + at, n); }
    ExReleaseFastMutex(&x->mutex);
    return done(irp, !n && s->Parameters.Read.Length ? STATUS_END_OF_FILE : STATUS_SUCCESS, n);
}
static NTSTATUS NTAPI on_ioctl(PDEVICE_OBJECT dev, PIRP irp) {
    PIO_STACK_LOCATION s = IoGetCurrentIrpStackLocation(irp); Ext *x = main_dev->DeviceExtension; UCHAR *b = irp->AssociatedIrp.SystemBuffer; ULONG *w = (ULONG *)b, in = s->Parameters.DeviceIoControl.InputBufferLength, out = s->Parameters.DeviceIoControl.OutputBufferLength; LARGE_INTEGER t;
    switch (s->Parameters.DeviceIoControl.IoControlCode) {
    case M_XOR: if (out < in) return done(irp, STATUS_BUFFER_TOO_SMALL, 0); for (ULONG i = 0; i < in; i++) b[i] = ~b[i]; return done(irp, STATUS_SUCCESS, in);
    case M_OUT: { PUCHAR p = MmGetSystemAddressForMdlSafe(irp->MdlAddress, NormalPagePriority); for (ULONG i = 0; i < out; i++) p[i] = (UCHAR)(w[0] + i); return done(irp, STATUS_SUCCESS, out); }
    case M_IN: { PUCHAR p = MmGetSystemAddressForMdlSafe(irp->MdlAddress, NormalPagePriority); x->last = 0; for (ULONG i = 0; i < in; i++) x->last += b[i]; for (ULONG i = 0; i < out; i++) x->last += p[i]; return done(irp, STATUS_SUCCESS, 0); }
    case M_LAST: if (out < 4) return done(irp, STATUS_BUFFER_TOO_SMALL, 0); *w = x->last; return done(irp, STATUS_SUCCESS, 4);
    case M_NEITHER: { PUCHAR p = s->Parameters.DeviceIoControl.Type3InputBuffer, q = irp->UserBuffer; ProbeForRead(p, in, 1); ProbeForWrite(q, out, 1); for (ULONG i = 0; i < in && i < out; i++) q[i] = p[i] + 1; return done(irp, STATUS_SUCCESS, in < out ? in : out); }
    case M_PEND: if (out < 4) return done(irp, STATUS_BUFFER_TOO_SMALL, 0); IoCsqInsertIrp(&x->csq, irp, NULL); return STATUS_PENDING;
    case M_KICK: { PIRP i = IoCsqRemoveNextIrp(&x->csq, NULL); if (!i) return done(irp, STATUS_NO_MORE_ENTRIES, 0); *(ULONG *)i->AssociatedIrp.SystemBuffer = in >= 4 ? *w : 0; done(i, STATUS_SUCCESS, 4); return done(irp, STATUS_SUCCESS, 0); }
    case M_TIMER: if (in < 4 || out < 4) return done(irp, STATUS_INVALID_PARAMETER, 0); IoMarkIrpPending(irp); x->timer_irp = irp; t.QuadPart = -10000LL * *w; KeSetTimer(&x->timer, t, &x->dpc); return STATUS_PENDING;
    case M_WORK: { IoMarkIrpPending(irp); Work *k = work(dev, irp); IoQueueWorkItem(k->w, work_irp, DelayedWorkQueue, k); return STATUS_PENDING; }
    case M_EVENT: { if (in < 8) return done(irp, STATUS_INVALID_PARAMETER, 0); PKEVENT e; NTSTATUS st = ObReferenceObjectByHandle(*(HANDLE *)b, EVENT_MODIFY_STATE, *ExEventObjectType, UserMode, (PVOID *)&e, NULL); if (NT_SUCCESS(st)) { if (x->event) ObDereferenceObject(x->event); x->event = e; } return done(irp, st, 0); }
    case M_SET: { Work *k = work(dev, NULL); IoQueueWorkItem(k->w, work_event, DelayedWorkQueue, k); return done(irp, STATUS_SUCCESS, 0); }
    case M_CRASH: *(volatile int *)0 = 1; return done(irp, STATUS_SUCCESS, 0);
    case M_MSR: { ULONG lo, hi; __asm__ volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(0xC0000082)); x->last = lo + hi; return done(irp, STATUS_SUCCESS, 0); }
    case M_BSOD: KeBugCheckEx(0xDEADDEAD, 1, 2, 3, 4);
    case M_SELF: self_test(dev); if (out < 8) return done(irp, STATUS_BUFFER_TOO_SMALL, 0); w[0] = tests; w[1] = first_bad; return done(irp, STATUS_SUCCESS, 8);
    case M_STAT: {
        KIRQL old;
        if (out < sizeof(Stat)) return done(irp, STATUS_BUFFER_TOO_SMALL, 0);
        *(Stat *)b = x->stat;
        KeAcquireSpinLock(&x->lock, &old);
        for (PLIST_ENTRY e = x->list.Flink; e != &x->list; e = e->Flink) ((Stat *)b)->queued++;
        KeReleaseSpinLock(&x->lock, old);
        return done(irp, STATUS_SUCCESS, sizeof(Stat));
    }
    case M_NAME: { PUNICODE_STRING u = &s->FileObject->FileName; if (out < u->Length) return done(irp, STATUS_BUFFER_TOO_SMALL, 0); RtlCopyMemory(b, u->Buffer, u->Length); return done(irp, STATUS_SUCCESS, u->Length); }
    case M_FAIL: return done(irp, *(NTSTATUS *)b, 0);
    case M_RIGHTS: return done(irp, STATUS_SUCCESS, 0);
    case M_WARN: RtlFillMemory(b, out, 0x5A); return done(irp, STATUS_BUFFER_OVERFLOW, out);
    case M_FORGET: IoMarkIrpPending(irp); return STATUS_PENDING;
    }
    return done(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
}
static VOID NTAPI unload(PDRIVER_OBJECT drv) {
    UNICODE_STRING u; RtlInitUnicodeString(&u, L"\\??\\VigilMau"); IoDeleteSymbolicLink(&u); RtlInitUnicodeString(&u, L"\\DosDevices\\VigilMauThang"); IoDeleteSymbolicLink(&u);
    KeCancelTimer(&((Ext *)main_dev->DeviceExtension)->timer); while (drv->DeviceObject) IoDeleteDevice(drv->DeviceObject);
}
#ifdef THIEU
NTSYSAPI VOID NTAPI CcFlushCache(PVOID, PLARGE_INTEGER, ULONG, PIO_STATUS_BLOCK); // có thật trong ntoskrnl, chỉ driver hệ tệp cần: engine không làm
#endif
NTSTATUS NTAPI DriverEntry(PDRIVER_OBJECT drv, PUNICODE_STRING path) {
    UNICODE_STRING name, link; NTSTATUS st; ULONG mode = 0; HANDLE h; OBJECT_ATTRIBUTES oa; UCHAR info[64]; ULONG got;
#ifdef THIEU
    CcFlushCache(NULL, NULL, 0, NULL);
#endif
    reg_path.Buffer = reg_buf; reg_path.MaximumLength = sizeof reg_buf; RtlCopyUnicodeString(&reg_path, path);
    InitializeObjectAttributes(&oa, path, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL); if (NT_SUCCESS(ZwOpenKey(&h, KEY_READ, &oa))) { RtlInitUnicodeString(&name, L"Mode"); if (NT_SUCCESS(ZwQueryValueKey(h, &name, KeyValuePartialInformation, info, sizeof info, &got))) mode = *(ULONG *)((KEY_VALUE_PARTIAL_INFORMATION *)info)->Data; ZwClose(h); }
    if (mode == 1) return STATUS_DEVICE_CONFIGURATION_ERROR;
    if (mode == 2) *(volatile int *)8 = 1;
    RtlInitUnicodeString(&name, L"\\Device\\VigilMau"); if (!NT_SUCCESS(st = IoCreateDevice(drv, sizeof(Ext), &name, 0x8000, 0, FALSE, &main_dev))) return st;
    if (IoCreateDevice(drv, 0, &name, 0x8000, 0, FALSE, &direct_dev) != STATUS_OBJECT_NAME_COLLISION) return STATUS_UNSUCCESSFUL;
    RtlInitUnicodeString(&name, L"\\Device\\VigilMauThang"); if (!NT_SUCCESS(st = IoCreateDevice(drv, 0, &name, 0x8000, 0, TRUE, &direct_dev))) return st;
    main_dev->Flags |= DO_BUFFERED_IO; direct_dev->Flags |= DO_DIRECT_IO;
    Ext *x = main_dev->DeviceExtension; KeInitializeSpinLock(&x->lock); InitializeListHead(&x->list); IoCsqInitialize(&x->csq, q_insert, q_remove, q_peek, q_lock, q_unlock, q_cancelled); KeInitializeTimer(&x->timer); KeInitializeDpc(&x->dpc, timer_dpc, x); ExInitializeFastMutex(&x->mutex);
    RtlInitUnicodeString(&name, L"\\Device\\VigilMau"); RtlInitUnicodeString(&link, L"\\??\\VigilMau"); if (!NT_SUCCESS(st = IoCreateSymbolicLink(&link, &name))) return st;
    RtlInitUnicodeString(&name, L"\\Device\\VigilMauThang"); RtlInitUnicodeString(&link, L"\\DosDevices\\VigilMauThang"); if (!NT_SUCCESS(st = IoCreateSymbolicLink(&link, &name))) return st;
    drv->MajorFunction[IRP_MJ_CREATE] = drv->MajorFunction[IRP_MJ_CLOSE] = drv->MajorFunction[IRP_MJ_CLEANUP] = on_file; drv->MajorFunction[IRP_MJ_READ] = drv->MajorFunction[IRP_MJ_WRITE] = on_rw; drv->MajorFunction[IRP_MJ_DEVICE_CONTROL] = on_ioctl;
    if (mode != 3) drv->DriverUnload = unload;
    return STATUS_SUCCESS;
}
