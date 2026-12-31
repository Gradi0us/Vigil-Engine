// Standard marshaler disconnect behavior. cl /MT /O2 ref682.c ole32.lib uuid.lib
#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <stdio.h>
typedef struct { IUnknown iface; LONG refs; } Object;
static ULONG STDMETHODCALLTYPE add(IUnknown *p) { return InterlockedIncrement(&((Object*)p)->refs); }
static ULONG STDMETHODCALLTYPE release(IUnknown *p) { return InterlockedDecrement(&((Object*)p)->refs); }
static HRESULT STDMETHODCALLTYPE qi(IUnknown *p, REFIID id, void **out) {
    *out=NULL;
    if(!IsEqualIID(id,&IID_IUnknown)) return E_NOINTERFACE;
    *out=p; add(p); return S_OK;
}
static IUnknownVtbl methods={qi,add,release};
#define CHECK(x) do { if(!(x)) { printf("FAIL682 line=%d\n",__LINE__);return 1; } } while(0)
static HRESULT seek(IStream *s) {
    LARGE_INTEGER z={0};return IStream_Seek(s,z,STREAM_SEEK_SET,NULL);
}
static HRESULT read_object(IStream *s, IUnknown *expected) {
    IUnknown *got=NULL;
    HRESULT hr=seek(s);
    if(FAILED(hr)) return hr;
    hr=CoUnmarshalInterface(s,&IID_IUnknown,(void**)&got);
    if(got) {
        if(got!=expected) hr=E_UNEXPECTED;
        IUnknown_Release(got);
    }
    return hr;
}
int main(void) {
    Object a={{&methods},1}, b={{&methods},1};
    IStream *s[3]={0};
    CHECK(SUCCEEDED(CoInitializeEx(NULL,COINIT_MULTITHREADED)));
    for(int i=0;i<3;i++) {
        CHECK(!CreateStreamOnHGlobal(NULL,TRUE,&s[i]));
        CHECK(!CoMarshalInterface(s[i],&IID_IUnknown,i==2?&b.iface:&a.iface,MSHCTX_LOCAL,NULL,MSHLFLAGS_TABLESTRONG));
        CHECK(!read_object(s[i],i==2?&b.iface:&a.iface));
    }
    CHECK(!CoDisconnectObject(&a.iface,0));
    HRESULT first=read_object(s[0],&a.iface), second=read_object(s[1],&a.iface), other=read_object(s[2],&b.iface);
    HRESULT again=CoDisconnectObject(&a.iface,0);
    printf("QA682 first=%lx second=%lx other=%lx again=%lx\n",first,second,other,again);
    CHECK(!seek(s[2]) && !CoReleaseMarshalData(s[2]));
    for(int i=0;i<3;i++) IStream_Release(s[i]);
    CoUninitialize();
    printf("QA682 refs=%ld,%ld\n",a.refs,b.refs);
    return first!=CO_E_OBJNOTCONNECTED||second!=CO_E_OBJNOTCONNECTED||other||again||a.refs!=1||b.refs!=1;
}
