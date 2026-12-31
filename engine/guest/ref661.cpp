// cl /nologo /MT /EHsc /O2 ref661.cpp ole32.lib mfplat.lib
#include <windows.h>
#include <mfapi.h>
#include <mftransform.h>
#include <wrl/client.h>
#include <stdio.h>
using Microsoft::WRL::ComPtr;
typedef HRESULT (STDAPICALLTYPE *GetFactory)(REFCLSID,REFIID,void **);
static const CLSID ids[]={
    {0x62ce7e72,0x4c71,0x4d20,{0xb1,0x5d,0x45,0x28,0x31,0xa8,0x7d,0x9d}},
    {0x88753b26,0x5b24,0x49bd,{0xb2,0xe7,0x0c,0x44,0x5c,0x78,0xc9,0x82}}
};
static bool test(HMODULE dll,int i){
    GetFactory get=(GetFactory)GetProcAddress(dll,"DllGetClassObject");
    if(!get)return false;
    ComPtr<IClassFactory> f;
    HRESULT wrong=get(ids[1-i],IID_PPV_ARGS(&f));
    if(wrong!=CLASS_E_CLASSNOTAVAILABLE||f)return false;
    HRESULT h=get(ids[i],IID_PPV_ARGS(&f));
    if(FAILED(h)||!f)return false;
    ComPtr<IMFTransform> t;
    h=f->CreateInstance(nullptr,IID_PPV_ARGS(&t));
    if(FAILED(h)||!t)return false;
    DWORD in=0,out=0;
    if(FAILED(t->GetStreamCount(&in,&out))||!in||out!=1)return false;
    ComPtr<IMFMediaType> type;
    return SUCCEEDED(t->GetInputAvailableType(0,0,&type))&&type;
}
int main(){
    if(FAILED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)))return 2;
    if(FAILED(MFStartup(MF_VERSION))){CoUninitialize();return 3;}
    HMODULE dlls[]={LoadLibraryW(L"msmpeg2vdec.dll"),LoadLibraryW(L"msvproc.dll")};
    bool ok[2]={};
    for(int i=0;i<2;++i) if(dlls[i]){
        ok[i]=test(dlls[i],i);
        FreeLibrary(dlls[i]);
    }
    MFShutdown();
    CoUninitialize();
    printf("QA661 h264=%d vproc=%d\n",ok[0],ok[1]);
    return ok[0]&&ok[1]?0:1;
}
