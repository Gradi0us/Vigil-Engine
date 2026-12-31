// The same guest thread may have WSA and Win32 calls. A failed optional
// environment lookup must not turn subsequent successes into socket errors.
#include "../nt_thieu.c"
#include <assert.h>
bool wow_on = false;
static unsigned entries(void) {
    unsigned count = 0;
    for (int i=0;i<2048;++i) for (Failure *p=atomic_load(&failures[i]);p;p=p->next) {
        assert(p->code!=203);
        ++count;
    }
    return count;
}
int main(void) {
    static const char *ok[] = {
        "WSAStartup","connect","listen","getsockname","setsockopt","bind",
        "ioctlsocket","closesocket","WSACleanup","recv","send","WSAPoll",
        "select","inet_pton","GetAddrInfoW","getaddrinfo","WSAEnumNetworkEvents",
        "getnameinfo","WSAGetLastError"
    };
    for (unsigned i=0;i<sizeof(ok)/sizeof(ok[0]);++i)
        api_result("ws2_32",ok[i],0,203,203);
    api_result("wsock32","recv",18,203,203);
    api_result("ws2_32","inet_addr",UINT32_MAX,203,203);
    api_result("ws2_32","ntohl",UINT32_MAX,203,203);
    api_result("ws2_32","htonl",UINT32_MAX,203,203);
    api_result("ws2_32","WSASetEvent",1,203,203);
    assert(entries()==0);
    api_result("ws2_32","WSAStartup",10093,203,203);
    api_result("ws2_32","GetAddrInfoW",11001,203,203);
    api_result("ws2_32","WSAGetOverlappedResult",0,996,996);
    api_result("ws2_32","recv",UINT32_MAX,10035,10035);
    api_result("ws2_32","recv",UINT64_MAX,10035,10035);
    api_result("wsock32","connect",UINT32_MAX,10061,10061);
    api_result("ws2_32","WSAPoll",UINT32_MAX,0,10022);
    assert(entries()==6);
    unsigned calls=0;
    for (int i=0;i<2048;i++) for (Failure *p=atomic_load(&failures[i]);p;p=p->next)
        calls+=(unsigned)atomic_load(&p->calls);
    assert(calls==7);
    // Success indicators belong to the actual return value. Never count
    // a failed call, an orderly stream end or a stale LastError as progress.
    assert(atomic_load(&client_stages[QA_DNS_OK])==2);
    assert(atomic_load(&client_stages[QA_SENT])==0);
    assert(atomic_load(&client_stages[QA_RECEIVED])==1);
    api_result("ws2_32.dll","send",42,10035,10035);
    api_result("ws2_32.dll","recv",0,10035,10035);
    api_result("ws2_32.dll","recv",3,10035,10035);
    assert(atomic_load(&client_stages[QA_SENT])==1);
    assert(atomic_load(&client_stages[QA_RECEIVED])==2);
    api_enter(NULL);
    const char *const sys[] = {
        "OpenSCManagerW", "OpenServiceA", "CreateServiceW", "StartServiceA", "QueryServiceStatusEx",
        "NtLoadDriver", "DeviceIoControl", "ZwDeviceIoControlFile", "SetupDiGetClassDevsW", "QueryDosDeviceA",
        "GetVolumePathNamesForVolumeNameA", "CreateProcessAsUserW", "LoadLibraryExW", "CreateFile2",
        "RegisterWaitForSingleObject"
    };
    _Static_assert(sizeof(sys)/sizeof(*sys)==QA_WAIT_REGISTER_OK-QA_SCM_ENTER, "stage list");
    for (unsigned i=0;i<sizeof(sys)/sizeof(*sys);++i) api_enter(sys[i]);
    api_enter("OpenServiceExtra");
    api_enter("StartServiceCtrlDispatcherW");
    api_enter("DeviceIoControl2");
    api_enter("CreateFileMappingW");
    api_enter("GetVolumePathName");
    for (unsigned i=QA_SCM_ENTER;i<QA_WAIT_REGISTER_OK;++i) assert(atomic_load(&client_stages[i])==1);
    _Static_assert(QA_STAGE_COUNT-QA_WAIT_REGISTER_OK == 10, "startup results");
    api_result("kernel32","RegisterWaitForSingleObject",0,0,6);
    api_result("kernel32","RegisterWaitForSingleObject",1,6,6);
    api_result("winmm","timeGetTime",0,0,0);
    api_result("winmm","timeGetSystemTime",0,0,0);
    api_result("kernel32","GetTickCount64",0,0,0);
    api_result("kernel32","GetTickCount",123,0,0);
    api_result("kernel32","GetDiskFreeSpaceExW",0,0,3);
    api_result("kernel32","GetDiskFreeSpaceA",1,3,3);
    api_result("kernel32","LoadLibraryExW",0,0,126);
    api_result("kernel32","LoadLibraryA",1ull<<32,126,126);
    api_result("ntdll","NtQueryInformationThread",0xc0000004u,0,0);
    api_result("ntdll","ZwQueryInformationThread",0,0,0);
    api_result("kernel32","GetEnvironmentVariableW",0,0,203);
    api_result("kernel32","GetEnvironmentVariableA",0,203,0);
    api_result("kernel32","GetEnvironmentVariableA",17,203,203);
    api_result("kernel32","GetEnvironmentVariableExW",1,0,0);
    assert(atomic_load(&client_stages[QA_WAIT_REGISTER_OK])==1);
    assert(atomic_load(&client_stages[QA_WINMM_CLOCK])==2);
    assert(atomic_load(&client_stages[QA_UPTIME])==2);
    assert(atomic_load(&client_stages[QA_DISK_SPACE])==2);
    assert(atomic_load(&client_stages[QA_DISK_SPACE_OK])==1);
    assert(atomic_load(&client_stages[QA_LIBRARY_OK])==1);
    assert(atomic_load(&client_stages[QA_THREAD_QUERY])==2);
    assert(atomic_load(&client_stages[QA_THREAD_QUERY_OK])==1);
    assert(atomic_load(&client_stages[QA_ENV_QUERY])==3);
    assert(atomic_load(&client_stages[QA_ENV_FOUND])==2);
    api_enter("CreateDXGIFactory2");
    api_enter("CreateDXGIFactoryBad");
    api_enter("CreateDirectoryExW");
    api_enter("CreateDirectoryExA");
    api_enter("CreateDirectoryW");
    api_enter("SetWaitableTimer");
    api_enter("SetWaitableTimerEx");
    api_enter("CancelWaitableTimer");
    api_enter("D3D11CreateDevice");
    api_enter("D3D11CreateDeviceAndSwapChain");
    api_enter("D3D12CreateDevice");
    api_enter("vkCreateDevice");
    api_enter("D3D11CoreCreateDevice");
    api_enter("D3D11On12CreateDevice");
    api_enter("D3D11CreateDeviceExtra");
    assert(atomic_load(&client_stages[QA_GFX_ENTER])==6);
    assert(atomic_load(&client_stages[QA_GFX_ATTEMPT])==0);
    assert(atomic_load(&client_stages[QA_DXGI_ENTER])==1);
    assert(atomic_load(&client_stages[QA_MKDIR_EX])==2);
    assert(atomic_load(&client_stages[QA_TIMER_SET])==2);
    assert(atomic_load(&client_stages[QA_TIMER_CANCEL])==1);
    api_result("d3d11","D3D11CreateDevice",0,203,203);
    api_result("d3d11","D3D11CreateDeviceAndSwapChain",0x80004005u,0,0);
    api_result("d3d12","D3D12CreateDevice",0,0,0);
    api_result("vulkan-1","vkCreateDevice",(u64)-3,0,0);
    api_result("dxgi","CreateDXGIFactory",0,0,0);
    api_result("d3d11","D3D11CoreCreateDevice",0x80004001u,0,0);
    api_result("d3d11","D3D11On12CreateDevice",0x80070057u,0,0);
    assert(atomic_load(&client_stages[QA_GFX_ATTEMPT])==6);
    assert(atomic_load(&client_stages[QA_GFX_SUCCESS])==2);
    api_result("kernel32","CreateActCtxW",UINT64_MAX,0,2);
    api_result("kernel32","CreateActCtxA",UINT32_MAX,0,2);
    api_result("kernel32","CreateActCtxW",0x120001,2,2);
    api_result("kernel32","GetCurrentActCtx",1,0,0);
    api_result("kernel32","QueryActCtxW",0,0,122);
    api_result("kernel32","QueryActCtxSettingsW",1,122,122);
    api_result("kernel32","ActivateActCtx",1,0,0);
    api_result("kernel32","DeactivateActCtx",1,0,0);
    api_result("kernel32","FindActCtxSectionStringW",0,0,14007);
    assert(atomic_load(&client_stages[QA_SXS_CREATE])==3);
    assert(atomic_load(&client_stages[QA_SXS_CREATE_OK])==1);
    assert(atomic_load(&client_stages[QA_SXS_QUERY])==3);
    assert(atomic_load(&client_stages[QA_SXS_QUERY_OK])==2);
    assert(atomic_load(&client_stages[QA_SXS_ACTIVATE])==1);
    assert(atomic_load(&client_stages[QA_SXS_ACTIVATE_OK])==1);
    assert(atomic_load(&client_stages[QA_SXS_LOOKUP])==1);
    assert(atomic_load(&client_stages[QA_SXS_LOOKUP_OK])==0);
    puts("Winsock errors and client progress counters OK");
    return 0;
}
