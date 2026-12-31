/* Non-PnP control device. Build against Microsoft WDF headers and entry stub. */
#include <ntddk.h>
#include <wdf.h>

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_UNLOAD Unload;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL Control;
EVT_WDF_IO_QUEUE_IO_READ PeerRead;
EVT_WDF_IO_QUEUE_IO_WRITE PeerWrite;
EVT_WDF_REQUEST_CANCEL Cancel;
EVT_WDF_WORKITEM FlushProbe;
static volatile LONG completed;
static volatile LONG saved;

VOID FlushProbe(WDFWORKITEM item)
{
    UNREFERENCED_PARAMETER(item);
    LARGE_INTEGER delay;
    delay.QuadPart = -20000;
    KeDelayExecutionThread(KernelMode, FALSE, &delay);
    InterlockedIncrement(&completed);
}

static NTSTATUS TestFlush(WDFDEVICE device)
{
    WDF_WORKITEM_CONFIG config;
    WDF_OBJECT_ATTRIBUTES attributes;
    WDFWORKITEM item;
    WDF_WORKITEM_CONFIG_INIT(&config, FlushProbe);
    config.AutomaticSerialization = FALSE;
    WDF_OBJECT_ATTRIBUTES_INIT(&attributes);
    attributes.ParentObject = device;
    NTSTATUS status = WdfWorkItemCreate(&config, &attributes, &item);
    if (!NT_SUCCESS(status)) return status;
    WdfObjectReference(item);
    completed = 0;
    for (LONG i = 1; i <= 8; ++i) {
        WdfWorkItemEnqueue(item);
        WdfWorkItemFlush(item);
        if (completed != i) { status = STATUS_UNSUCCESSFUL; break; }
    }
    WdfObjectDereference(item);
    WdfObjectDelete(item);
    return status;
}

VOID Cancel(WDFREQUEST request)
{
    WdfRequestComplete(request, STATUS_CANCELLED);
}

VOID Unload(WDFDRIVER driver) { UNREFERENCED_PARAMETER(driver); }

VOID Control(WDFQUEUE queue, WDFREQUEST request, size_t outSize, size_t inSize, ULONG code)
{
    UNREFERENCED_PARAMETER(queue);
    UNREFERENCED_PARAMETER(inSize);
    PULONG output = NULL;
    NTSTATUS status = STATUS_INVALID_DEVICE_REQUEST;
    if (code == CTL_CODE(FILE_DEVICE_UNKNOWN, 0x841, METHOD_BUFFERED, FILE_READ_ACCESS)) {
        status = WdfRequestMarkCancelableEx(request, Cancel);
        if (!NT_SUCCESS(status)) WdfRequestComplete(request, status);
        return;
    }
    if (code == CTL_CODE(FILE_DEVICE_UNKNOWN, 0x840, METHOD_BUFFERED, FILE_READ_ACCESS)) {
        status = STATUS_BUFFER_TOO_SMALL;
        if (outSize >= sizeof(ULONG))
            status = WdfRequestRetrieveOutputBuffer(request, sizeof(ULONG), (PVOID *)&output, NULL);
        if (NT_SUCCESS(status)) *output = 0x1633ABCDu;
    }
    WdfRequestCompleteWithInformation(request, status, NT_SUCCESS(status) ? sizeof(ULONG) : 0);
}

VOID PeerRead(WDFQUEUE queue, WDFREQUEST request, size_t size)
{
    UNREFERENCED_PARAMETER(queue);
    PULONG data = NULL;
    NTSTATUS status = size < sizeof(ULONG) ? STATUS_BUFFER_TOO_SMALL :
        WdfRequestRetrieveOutputBuffer(request, sizeof(ULONG), (PVOID *)&data, NULL);
    if (NT_SUCCESS(status)) *data = (ULONG)InterlockedCompareExchange(&saved, 0, 0);
    WdfRequestCompleteWithInformation(request, status, NT_SUCCESS(status) ? sizeof(ULONG) : 0);
}

VOID PeerWrite(WDFQUEUE queue, WDFREQUEST request, size_t size)
{
    UNREFERENCED_PARAMETER(queue);
    PULONG data = NULL;
    NTSTATUS status = size < sizeof(ULONG) ? STATUS_BUFFER_TOO_SMALL :
        WdfRequestRetrieveInputBuffer(request, sizeof(ULONG), (PVOID *)&data, NULL);
    if (NT_SUCCESS(status)) InterlockedExchange(&saved, (LONG)*data);
    WdfRequestCompleteWithInformation(request, status, NT_SUCCESS(status) ? sizeof(ULONG) : 0);
}

// Software-only guest tests. No physical hardware or host drivers participate.
static NTSTATUS TestTransfer(WDFIOTARGET target)
{
    WDF_MEMORY_DESCRIPTOR desc;
    WDF_REQUEST_SEND_OPTIONS options;
    WDFMEMORY memory;
    WDFMEMORY_OFFSET part = {sizeof(ULONG), sizeof(ULONG)};
    ULONG buffer[3] = {0x11223344u, 0u, 0x55443322u};
    ULONG word = 0x5A5ADADAu;
    const ULONG get = CTL_CODE(FILE_DEVICE_UNKNOWN, 0x840, METHOD_BUFFERED, FILE_READ_ACCESS);
    const ULONG wait = CTL_CODE(FILE_DEVICE_UNKNOWN, 0x841, METHOD_BUFFERED, FILE_READ_ACCESS);
    ULONG_PTR bytes = 0;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&desc, &word, sizeof(word));
    NTSTATUS status = WdfIoTargetSendWriteSynchronously(target, NULL, &desc, NULL, NULL, &bytes);
    if (!NT_SUCCESS(status) || bytes != sizeof(word)) return STATUS_DATA_ERROR;
    status = WdfMemoryCreatePreallocated(WDF_NO_OBJECT_ATTRIBUTES, buffer, sizeof(buffer), &memory);
    if (!NT_SUCCESS(status)) return status;
    WDF_MEMORY_DESCRIPTOR_INIT_HANDLE(&desc, memory, &part);
    status = WdfIoTargetSendReadSynchronously(target, NULL, &desc, NULL, NULL, &bytes);
    if (!NT_SUCCESS(status) || bytes != sizeof(word) || buffer[1] != word ||
        buffer[0] != 0x11223344u || buffer[2] != 0x55443322u) status = STATUS_DEVICE_DATA_ERROR;
    else {
        part.BufferOffset = sizeof(buffer) - 1;
        NTSTATUS invalid = WdfIoTargetSendReadSynchronously(target, NULL, &desc, NULL, NULL, &bytes);
        if (NT_SUCCESS(invalid) || bytes || buffer[2] != 0x55443322u) status = STATUS_INVALID_BUFFER_SIZE;
    }
    WdfObjectDelete(memory);
    if (!NT_SUCCESS(status)) return status;
    WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&desc, &word, sizeof(word));
    status = WdfIoTargetSendIoctlSynchronously(target, NULL, get, NULL, &desc, NULL, &bytes);
    if (!NT_SUCCESS(status) || bytes != sizeof(word) || word != 0x1633ABCDu) return STATUS_DEVICE_PROTOCOL_ERROR;
    word = 0;
    status = WdfIoTargetSendInternalIoctlSynchronously(target, NULL, get, NULL, &desc, NULL, &bytes);
    if (!NT_SUCCESS(status) || bytes != sizeof(word) || word != 0x1633ABCDu) return STATUS_IO_DEVICE_ERROR;
    WDF_REQUEST_SEND_OPTIONS_INIT(&options, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    WDF_REQUEST_SEND_OPTIONS_SET_TIMEOUT(&options, WDF_REL_TIMEOUT_IN_MS(5));
    status = WdfIoTargetSendIoctlSynchronously(target, NULL, wait, NULL, &desc, &options, &bytes);
    if (status != STATUS_IO_TIMEOUT || bytes || word != 0x1633ABCDu) return STATUS_CANCELLED;
    status = WdfIoTargetSendReadSynchronously(target, NULL, &desc, NULL, NULL, &bytes);
    if (!NT_SUCCESS(status) || bytes != sizeof(word) || word != 0x5A5ADADAu) return STATUS_DEVICE_NOT_READY;
    return STATUS_SUCCESS;
}

C_ASSERT(FIELD_OFFSET(WDF_IO_TARGET_OPEN_PARAMS, TargetDeviceObject) == 32);
static NTSTATUS TestTarget(WDFDRIVER driver, WDFDEVICE owner)
{
    DECLARE_CONST_UNICODE_STRING(sddl, L"D:P(A;;GA;;;SY)(A;;GA;;;BA)");
    DECLARE_CONST_UNICODE_STRING(name, L"\\Device\\VigilWdk21Peer");
    PWDFDEVICE_INIT init = WdfControlDeviceInitAllocate(driver, &sddl);
    WDFDEVICE peer = NULL;
    WDFIOTARGET target = NULL;
    WDF_IO_TARGET_OPEN_PARAMS params;
    WDF_IO_QUEUE_CONFIG queue;
    if (!init) return STATUS_INSUFFICIENT_RESOURCES;
    WdfDeviceInitSetIoType(init, WdfDeviceIoBuffered);
    NTSTATUS status = WdfDeviceInitAssignName(init, &name);
    if (NT_SUCCESS(status)) status = WdfDeviceCreate(&init, WDF_NO_OBJECT_ATTRIBUTES, &peer);
    if (init) WdfDeviceInitFree(init);
    if (!NT_SUCCESS(status)) return status;
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queue, WdfIoQueueDispatchSequential);
    queue.PowerManaged = WdfFalse;
    queue.EvtIoRead = PeerRead;
    queue.EvtIoWrite = PeerWrite;
    queue.EvtIoDeviceControl = Control;
    queue.EvtIoInternalDeviceControl = Control;
    status = WdfIoQueueCreate(peer, &queue, WDF_NO_OBJECT_ATTRIBUTES, WDF_NO_HANDLE);
    if (!NT_SUCCESS(status)) { WdfObjectDelete(peer); return status; }
    WdfControlFinishInitializing(peer);
    status = WdfIoTargetCreate(owner, WDF_NO_OBJECT_ATTRIBUTES, &target);
    if (NT_SUCCESS(status)) {
        PDEVICE_OBJECT wdm = WdfDeviceWdmGetDeviceObject(peer);
        WDF_IO_TARGET_OPEN_PARAMS_INIT_EXISTING_DEVICE(&params, wdm);
        status = WdfIoTargetOpen(target, &params);
        if (NT_SUCCESS(status)) {
            if (WdfIoTargetGetDevice(target) != owner || WdfIoTargetWdmGetTargetDeviceObject(target) != wdm ||
                WdfIoTargetGetState(target) != WdfIoTargetStarted) status = STATUS_UNSUCCESSFUL;
            if (NT_SUCCESS(status)) status = TestTransfer(target);
            WdfIoTargetStop(target, WdfIoTargetWaitForSentIoToComplete);
            if (WdfIoTargetGetState(target) != WdfIoTargetStopped) status = STATUS_UNSUCCESSFUL;
            if (NT_SUCCESS(status)) status = WdfIoTargetStart(target);
            WdfIoTargetPurge(target, WdfIoTargetPurgeIoAndWait);
            if (WdfIoTargetGetState(target) != WdfIoTargetPurged) status = STATUS_UNSUCCESSFUL;
            if (NT_SUCCESS(status)) status = WdfIoTargetStart(target);
            WdfIoTargetCloseForQueryRemove(target);
            if (WdfIoTargetGetState(target) != WdfIoTargetClosedForQueryRemove) status = STATUS_UNSUCCESSFUL;
            WDF_IO_TARGET_OPEN_PARAMS_INIT_REOPEN(&params);
            if (NT_SUCCESS(status)) status = WdfIoTargetOpen(target, &params);
            if (WdfIoTargetGetState(target) != WdfIoTargetStarted) status = STATUS_UNSUCCESSFUL;
            WdfIoTargetClose(target);
            if (WdfIoTargetGetState(target) != WdfIoTargetClosed) status = STATUS_UNSUCCESSFUL;
        }
        WdfObjectDelete(target);
    }
    WdfObjectDelete(peer);
    return status;
}

NTSTATUS DriverEntry(PDRIVER_OBJECT object, PUNICODE_STRING registry)
{
    WDF_DRIVER_CONFIG config;
    WDF_IO_QUEUE_CONFIG queue;
    WDFDRIVER driver;
    WDFDEVICE device = NULL;
    DECLARE_CONST_UNICODE_STRING(name, L"\\Device\\VigilWdk16");
    DECLARE_CONST_UNICODE_STRING(link, L"\\DosDevices\\VigilWdk16");
    DECLARE_CONST_UNICODE_STRING(sddl, L"D:P(A;;GA;;;SY)(A;;GA;;;BA)");
    WDF_DRIVER_CONFIG_INIT(&config, WDF_NO_EVENT_CALLBACK);
    config.DriverInitFlags |= WdfDriverInitNonPnpDriver;
    config.EvtDriverUnload = Unload;
    NTSTATUS status = WdfDriverCreate(object, registry, WDF_NO_OBJECT_ATTRIBUTES, &config, &driver);
    if (!NT_SUCCESS(status)) return status;
    PWDFDEVICE_INIT init = WdfControlDeviceInitAllocate(driver, &sddl);
    if (!init) return STATUS_INSUFFICIENT_RESOURCES;
    status = WdfDeviceInitAssignName(init, &name);
    if (NT_SUCCESS(status)) status = WdfDeviceCreate(&init, WDF_NO_OBJECT_ATTRIBUTES, &device);
    if (!NT_SUCCESS(status)) {
        if (init) WdfDeviceInitFree(init);
        return status;
    }
    status = WdfDeviceCreateSymbolicLink(device, &link);
    if (!NT_SUCCESS(status)) return status;
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queue, WdfIoQueueDispatchSequential);
    queue.PowerManaged = WdfFalse;
    queue.EvtIoDeviceControl = Control;
    status = WdfIoQueueCreate(device, &queue, WDF_NO_OBJECT_ATTRIBUTES, WDF_NO_HANDLE);
    if (NT_SUCCESS(status)) status = TestFlush(device);
    for (ULONG i = 0; i < 10 && NT_SUCCESS(status); ++i) status = TestTarget(driver, device);
    if (NT_SUCCESS(status)) WdfControlFinishInitializing(device);
    return status;
}
