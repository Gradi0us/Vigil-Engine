#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wbemidl.h>
#include <dxgi.h>
#include <intrin.h>
#include <stdio.h>
#pragma comment(lib,"dxgi.lib")
#pragma comment(lib,"wbemuuid.lib")
#pragma comment(lib,"advapi32.lib")
#pragma comment(lib,"ole32.lib")
#pragma comment(lib,"oleaut32.lib")

static IWbemClassObject *first(IWbemServices *s,const wchar_t *sql) {
    if(!s)return nullptr;
    BSTR lang=SysAllocString(L"WQL"),query=SysAllocString(sql);
    IEnumWbemClassObject *e=nullptr;
    HRESULT hr=s->ExecQuery(lang,query,WBEM_FLAG_FORWARD_ONLY|WBEM_FLAG_RETURN_IMMEDIATELY,NULL,&e);
    SysFreeString(query);SysFreeString(lang);
    if(FAILED(hr)||!e)return nullptr;
    IWbemClassObject *o=nullptr;ULONG got=0;
    e->Next(5000,1,&o,&got); e->Release();
    return o;
}
static bool matches(IWbemClassObject *o,const wchar_t *field,const wchar_t *expected,bool prefix=false) {
    VARIANT v={};
    if(!o||!*expected||FAILED(o->Get(field,0,&v,NULL,NULL)))return false;
    bool ok=v.vt==VT_BSTR&&v.bstrVal&&(prefix?!_wcsnicmp(v.bstrVal,expected,wcslen(expected)):!_wcsicmp(v.bstrVal,expected));
    VariantClear(&v);return ok;
}
static bool number(IWbemClassObject *o,const wchar_t *field,DWORD expected) {
    VARIANT v={};
    if(!o||!expected||FAILED(o->Get(field,0,&v,NULL,NULL)))return false;
    bool ok=(v.vt==VT_I4||v.vt==VT_UI4)&&v.ulVal==expected;
    VariantClear(&v);return ok;
}
static bool pci(const wchar_t *id,UINT vendor,UINT device) {
    wchar_t part[48]={};
    swprintf_s(part,L"PCI\\VEN_%04X&DEV_%04X",vendor&65535,device&65535);
    return !_wcsnicmp(id,part,wcslen(part));
}
int main(){
    // Pure parser case, never exposed to another process.
    if(!pci(L"PCI\\VEN_10DE&DEV_1C82",0x10de,0x1c82)||pci(L"PCI\\VEN_10DE&DEV_1C82",0x13b5,0x1c82))return 1;
    if(FAILED(CoInitializeEx(NULL,COINIT_MULTITHREADED)))return 2;
    IWbemLocator *l=nullptr; IWbemServices *s=nullptr;
    BSTR ns=SysAllocString(L"ROOT\\CIMV2");
    if(SUCCEEDED(CoCreateInstance(CLSID_WbemLocator,NULL,CLSCTX_INPROC_SERVER,IID_IWbemLocator,(void**)&l))){
        l->ConnectServer(ns,NULL,NULL,NULL,0,NULL,NULL,&s);l->Release();
    }
    SysFreeString(ns);
    IWbemClassObject *cpu=first(s,L"SELECT * FROM Win32_Processor");
    IWbemClassObject *gpu=first(s,L"SELECT * FROM Win32_VideoController");
    SYSTEM_INFO si={};GetSystemInfo(&si);
    int r[4]={};char brand[49]={};wchar_t wide[49]={},id[32]={};
    for(int i=0;i<3;i++){__cpuid(r,(int)0x80000002u+i);memcpy(brand+i*16,r,16);}
    MultiByteToWideChar(CP_ACP,0,brand,-1,wide,49);
    __cpuid(r,1);
    swprintf_s(id,L"%08X%08X",(unsigned)r[3],(unsigned)r[0]);
    DWORD cores=(r[1]>>16)&255, mhz=0, n=4;
    int avx=(r[2]>>28)&1;
    const wchar_t *key=L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0";
    RegGetValueW(HKEY_LOCAL_MACHINE,key,L"~MHz",RRF_RT_REG_DWORD,NULL,&mhz,&n);
    wchar_t name[256]={},display[256]={},hw[256]={};
    n=sizeof(name);RegGetValueW(HKEY_LOCAL_MACHINE,key,L"ProcessorNameString",RRF_RT_REG_SZ,NULL,name,&n);
    bool a=!wcscmp(name,wide)&&*wide,b=matches(cpu,L"Name",wide),c=matches(cpu,L"ProcessorId",id);
    bool d=cores==si.dwNumberOfProcessors&&number(cpu,L"NumberOfLogicalProcessors",cores),e=number(cpu,L"MaxClockSpeed",mhz);
    printf("QA646 cpu=%s cores=%lu avx=%d mhz=%lu reg=%d wmi=%d id=%d counts=%d clocks=%d\n",brand,cores,avx,mhz,a,b,c,d,e);
    IDXGIFactory1 *f=nullptr;IDXGIAdapter1 *adapter=nullptr;DXGI_ADAPTER_DESC1 desc={};
    if(SUCCEEDED(CreateDXGIFactory1(__uuidof(IDXGIFactory1),(void**)&f))){
        if(SUCCEEDED(f->EnumAdapters1(0,&adapter))){adapter->GetDesc1(&desc);adapter->Release();}
        f->Release();
    }
    key=L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}\\0000";
    n=sizeof(display);RegGetValueW(HKEY_LOCAL_MACHINE,key,L"DriverDesc",RRF_RT_REG_SZ,NULL,display,&n);
    n=sizeof(hw);RegGetValueW(HKEY_LOCAL_MACHINE,key,L"MatchingDeviceId",RRF_RT_REG_SZ,NULL,hw,&n);
    bool g=*display&&!wcscmp(display,desc.Description),h=matches(gpu,L"Name",desc.Description);
    bool j=pci(hw,desc.VendorId,desc.DeviceId),k=matches(gpu,L"PNPDeviceID",hw,true);
    printf("QA646 gpu=%ls vendor=%x device=%x reg=%d wmi=%d hardware=%d pnp=%d\n",desc.Description,desc.VendorId,desc.DeviceId,g,h,j,k);
    if(cpu)cpu->Release();
    if(gpu)gpu->Release();
    if(s)s->Release();
    CoUninitialize();
    return a&&b&&c&&d&&e&&g&&h&&j&&k?0:3;
}
