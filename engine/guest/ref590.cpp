#include <windows.h>
#include <setupapi.h>
#include <wbemidl.h>
#include <cstdio>
#include <initializer_list>
int main(){
 setvbuf(stdout,NULL,_IONBF,0);
 RPC_BINDING_HANDLE binding=nullptr;
 RPC_STATUS r=RpcBindingFromStringBindingW((RPC_WSTR)L"ncalrpc:[VigilQA]",&binding);
 RPC_WSTR text=nullptr;
 if(!r) r=RpcBindingToStringBindingW(binding,&text);
 printf("QA590 rpc=%ld roundtrip=%d\n",r,text&&wcsstr((wchar_t*)text,L"VigilQA")!=nullptr);
 if(text)RpcStringFreeW(&text);
 if(binding)RpcBindingFree(&binding);
 HDEVINFO dev=SetupDiGetClassDevsW(NULL,NULL,NULL,DIGCF_ALLCLASSES|DIGCF_PRESENT);
 SP_DEVINFO_DATA info={sizeof(info)};
 BOOL found=dev!=INVALID_HANDLE_VALUE&&SetupDiEnumDeviceInfo(dev,0,&info);
 printf("QA590 pnp=%d err=%lu\n",found,found?0:GetLastError());
 if(dev!=INVALID_HANDLE_VALUE)SetupDiDestroyDeviceInfoList(dev);
 HRESULT hr=CoInitializeEx(NULL,COINIT_MULTITHREADED);
 if(FAILED(hr))return 1;
 IWbemLocator *l=nullptr;IWbemServices *s=nullptr;IEnumWbemClassObject *it=nullptr;
 hr=CoCreateInstance(CLSID_WbemLocator,NULL,CLSCTX_INPROC_SERVER,IID_IWbemLocator,(void**)&l);
 BSTR ns=SysAllocString(L"ROOT\\CIMV2"),lang=SysAllocString(L"WQL"),q=SysAllocString(L"SELECT Caption FROM Win32_OperatingSystem");
 if(SUCCEEDED(hr))hr=l->ConnectServer(ns,NULL,NULL,NULL,0,NULL,NULL,&s);
 printf("QA590 connect=%08lx\n",hr);
 if(SUCCEEDED(hr)){
   HRESULT auth=CoSetProxyBlanket(s,RPC_C_AUTHN_WINNT,RPC_C_AUTHZ_NONE,NULL,RPC_C_AUTHN_LEVEL_CALL,RPC_C_IMP_LEVEL_IMPERSONATE,NULL,EOAC_NONE);
   printf("QA590 blanket=%08lx\n",auth);
 }
 if(SUCCEEDED(hr))hr=s->ExecQuery(lang,q,WBEM_FLAG_FORWARD_ONLY,NULL,&it);
 IWbemClassObject* obj=nullptr;ULONG count=0;
 if(SUCCEEDED(hr))hr=it->Next(3000,1,&obj,&count);
 VARIANT v;VariantInit(&v);
 if(obj)hr=obj->Get(L"Caption",0,&v,NULL,NULL);
 printf("QA590 wmi=%08lx count=%lu caption=%d\n",hr,count,v.vt==VT_BSTR&&SysStringLen(v.bstrVal)>0);
 VariantClear(&v);if(obj)obj->Release();if(it)it->Release();if(s)s->Release();if(l)l->Release();
 SysFreeString(q);SysFreeString(lang);SysFreeString(ns);CoUninitialize();
 SC_HANDLE m=OpenSCManagerA(NULL,NULL,SC_MANAGER_CONNECT);
 for(const char* name: {"PlugPlay","Winmgmt","RpcSs"}){
 SC_HANDLE h=m?OpenServiceA(m,name,SERVICE_QUERY_STATUS):NULL;
 SERVICE_STATUS st={};BOOL ok=h&&QueryServiceStatus(h,&st);
 printf("QA590 service %s state=%lu err=%lu\n",name,st.dwCurrentState,ok?0:GetLastError());
 if(h)CloseServiceHandle(h);}
 if(m)CloseServiceHandle(m);
 return 0;
}
