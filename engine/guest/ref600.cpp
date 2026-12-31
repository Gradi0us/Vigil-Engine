#include <windows.h>
#include <objbase.h>
#include <stdio.h>
struct Proxy final : IClientSecurity {
 ULONG refs=1;
 bool supported=true;
 HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void **out) override {
  *out=nullptr;
  if(id!=IID_IUnknown && !(supported && id==IID_IClientSecurity))return E_NOINTERFACE;
  *out=this; AddRef();return S_OK;
 }
 ULONG STDMETHODCALLTYPE AddRef() override{return ++refs;}
 ULONG STDMETHODCALLTYPE Release() override{return --refs;}
 HRESULT STDMETHODCALLTYPE QueryBlanket(IUnknown *p,DWORD *a,DWORD*,OLECHAR**,DWORD*,DWORD*,void**,DWORD *caps) override{
  if(p!=this||!a||!caps)return E_INVALIDARG;
  *a=10;*caps=64;return S_OK;
 }
 HRESULT STDMETHODCALLTYPE SetBlanket(IUnknown *p,DWORD a,DWORD,OLECHAR*,DWORD,DWORD,void*,DWORD caps) override{
  return p==this&&a==10&&caps==64?S_OK:E_INVALIDARG;
 }
 HRESULT STDMETHODCALLTYPE CopyProxy(IUnknown *p,IUnknown **out) override {
  if(p!=this)return E_INVALIDARG;
  *out=nullptr;return E_NOTIMPL;
 }
};
int main(){
 CoInitializeEx(nullptr,COINIT_MULTITHREADED);
 Proxy p;
 for(int i=0;i<2;i++){
  p.supported=i!=0;
  DWORD a=0,caps=0;
  HRESULT hr=CoQueryProxyBlanket(&p,&a,nullptr,nullptr,nullptr,nullptr,nullptr,&caps);
  printf("QA600 query%d %08lx %lu %lu refs=%lu\n",i,hr,a,caps,p.refs);
  hr=CoSetProxyBlanket(&p,10,0,nullptr,0,3,nullptr,64);
  printf("QA600 set%d %08lx refs=%lu\n",i,hr,p.refs);
  IUnknown *out=nullptr; hr=CoCopyProxy(&p,&out);
  printf("QA600 copy%d %08lx out=%d refs=%lu\n",i,hr,out!=nullptr,p.refs);
  if(out)out->Release();
 }
 CoUninitialize();return 0;
}
