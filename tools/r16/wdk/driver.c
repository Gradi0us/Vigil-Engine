/* Non-PnP control device. Build against Microsoft WDF headers and entry stub. */
#include <ntddk.h>
#include <wdf.h>

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_UNLOAD Unload;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL Control;
EVT_WDF_REQUEST_CANCEL Cancel;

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
    if (NT_SUCCESS(status)) WdfControlFinishInitializing(device);
    return status;
}
