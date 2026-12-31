#include <windows.h>
#include <wbemidl.h>
#include <stdio.h>
int main(){
 CoInitializeEx(NULL,COINIT_MULTITHREADED);
 IWbemLocator *l=nullptr; IWbemServices *s=nullptr;
 BSTR ns=SysAllocString(L"ROOT\\CIMV2"),lang=SysAllocString(L"WQL"),q=SysAllocString(L"SELECT Name FROM Win32_VideoController");
 HRESULT h=CoCreateInstance(CLSID_WbemLocator,NULL,CLSCTX_INPROC_SERVER,IID_IWbemLocator,(void**)&l);
 if(SUCCEEDED(h)) h=l->ConnectServer(ns,NULL,NULL,NULL,0,NULL,NULL,&s);
 printf("QA602 connect %08lx\n",h); if(!s)return 1;
 IClientSecurity *sec=nullptr;
 h=s->QueryInterface(IID_IClientSecurity,(void**)&sec);
 printf("QA602 security %08lx\n",h);
 if(sec){
  IUnknown *u=nullptr,*v=nullptr;
  sec->QueryInterface(IID_IUnknown,(void**)&u);
  s->QueryInterface(IID_IUnknown,(void**)&v);
  printf("QA602 identity %d\n",u&&u==v);
  if(u)u->Release();if(v)v->Release();sec->Release();
 }
 h=CoSetProxyBlanket(s,10,0,NULL,3,3,NULL,0);
 printf("QA602 set %08lx\n",h);
 DWORD a=0,b=0,c=0,d=0,f=0;
 h=CoQueryProxyBlanket(s,&a,&b,NULL,&c,&d,NULL,&f);
 printf("QA602 query %08lx %lu %lu %lu %lu %lu\n",h,a,b,c,d,f);
 IEnumWbemClassObject *e=nullptr; IWbemClassObject *o=nullptr;ULONG got=0;
 h=s->ExecQuery(lang,q,WBEM_FLAG_FORWARD_ONLY|WBEM_FLAG_RETURN_IMMEDIATELY,NULL,&e);
 if(e)h=e->Next(5000,1,&o,&got);
 VARIANT v;VariantInit(&v);if(o)h=o->Get(L"Name",0,&v,NULL,NULL);
 printf("QA602 gpu %08lx %d\n",h,v.vt==VT_BSTR&&SysStringLen(v.bstrVal)>0);
 VariantClear(&v);if(o)o->Release();if(e)e->Release();s->Release();l->Release();
 SysFreeString(ns);SysFreeString(lang);SysFreeString(q);CoUninitialize();
}
