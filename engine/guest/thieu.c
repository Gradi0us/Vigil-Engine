// Không kéo CRT vào phép đếm các hàm thiếu.
#define COBJMACROS
#include <windows.h>
#include <objbase.h>

void start(void) {
    static const GUID cls = { 0xA5000001, 2, 3, {4,5,6,7,8,9,10,11} };
    static const GUID iid = { 0xA5000002, 2, 3, {4,5,6,7,8,9,10,11} };
    HMODULE kernel = GetModuleHandleA("kernel32.dll");
    if (!kernel || !GetProcAddress(kernel, "ExitProcess")) ExitProcess(1);
    for (int i = 0; i < 2; ++i)
        if (GetProcAddress(kernel, "VigilAbsentA5") || GetLastError() != ERROR_PROC_NOT_FOUND) ExitProcess(2);

    CoInitialize(NULL);
    void *object = NULL;
    if (CoCreateInstance(&cls, NULL, CLSCTX_INPROC_SERVER, &iid, &object) != REGDB_E_CLASSNOTREG) ExitProcess(3);
    IMalloc *allocator;
    if (CoGetMalloc(1, &allocator) != S_OK ||
        IMalloc_QueryInterface(allocator, &iid, &object) != E_NOINTERFACE) ExitProcess(4);
    IMalloc_Release(allocator);
    CoFreeUnusedLibraries();
    CoUninitialize();

    HANDLE disk = CreateFileA("\\\\.\\PhysicalDrive0", 0, 3, NULL, OPEN_EXISTING, 0, NULL);
    DWORD got;
    if (disk == INVALID_HANDLE_VALUE ||
        DeviceIoControl(disk, 0x12345678, NULL, 0, NULL, 0, &got, NULL) ||
        GetLastError() != ERROR_INVALID_FUNCTION) ExitProcess(5);
    CloseHandle(disk);
    ExitProcess(0);
}
