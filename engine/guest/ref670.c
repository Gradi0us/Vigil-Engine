#include <windows.h>
#include <stdio.h>

typedef BOOL (WINAPI *IsWow2)(HANDLE, USHORT *, USHORT *);
int main(void) {
    SYSTEM_INFO s, n;
    char arch[32] = {0}, host[32] = {0};
    const int x86 = sizeof(void *) == 4;
    GetSystemInfo(&s);
    GetNativeSystemInfo(&n);
    GetEnvironmentVariableA("PROCESSOR_ARCHITECTURE", arch, sizeof arch);
    GetEnvironmentVariableA("PROCESSOR_ARCHITEW6432", host, sizeof host);
    BOOL wow = -1;
    USHORT m = 0xffff, nm = 0xffff;
    IsWow2 api = (IsWow2)GetProcAddress(GetModuleHandleA("kernel32.dll"), "IsWow64Process2");
    HANDLE me = GetCurrentProcess();
    int ok = api && api(me, &m, &nm) && IsWow64Process(me, &wow) &&
        wow == x86 && m == (x86 ? 0x14c : 0) && nm == 0x8664 &&
        s.wProcessorArchitecture == (x86 ? 0 : 9) && n.wProcessorArchitecture == 9 &&
        s.dwNumberOfProcessors && s.dwNumberOfProcessors == n.dwNumberOfProcessors &&
        s.dwActiveProcessorMask == n.dwActiveProcessorMask &&
        !lstrcmpiA(arch, x86 ? "x86" : "AMD64") && !lstrcmpiA(host, x86 ? "AMD64" : "");
    HANDLE query = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, GetCurrentProcessId());
    HANDLE sync = OpenProcess(SYNCHRONIZE, FALSE, GetCurrentProcessId());
    BOOL tmp = -1;
    USHORT q = 0xffff;
    BOOL query2 = api && api(query, &q, NULL);
    BOOL query1 = IsWow64Process(query, &tmp);
    BOOL denied = IsWow64Process(sync, &tmp);
    DWORD de = GetLastError();
    USHORT zero = 0xffff;
    BOOL null_native = api && api(NULL, &zero, NULL) && !zero;
    HANDLE event = CreateEventA(NULL, FALSE, FALSE, NULL);
    BOOL invalid = api && api(event, &zero, NULL);
    DWORD ie = GetLastError();
    printf("QA670 query2=%d query1=%d denied=%d de=%lu invalid=%d ie=%lu q=%x tmp=%d\n",query2, query1, denied, de, invalid, ie, q, tmp);
    int rights = query && sync && event && null_native && query2 && q == m && query1 && tmp == x86 && !denied && de == ERROR_ACCESS_DENIED && !invalid && ie == ERROR_INVALID_HANDLE;
    if (event) CloseHandle(event);
    if (query) CloseHandle(query);
    if (sync) CloseHandle(sync);
    printf("QA670 arch=%s host=%s sys=%u native=%u count=%lu wow=%d machine=%x native_machine=%x profile=%d rights=%d\n",
        arch, host, s.wProcessorArchitecture, n.wProcessorArchitecture, s.dwNumberOfProcessors, wow, m, nm, ok, rights);
    return !(ok && rights);
}
