#define COBJMACROS
#include <windows.h>
#include <ole2.h>
#include <msxml.h>
#include <stdio.h>
static const IID docId={0x2933bf81,0x7b36,0x11d2,{178,14,0,192,79,152,62,96}};
int main(void){
    CLSID id; IXMLDOMDocument *d=NULL; IXMLDOMElement *e=NULL;
    if(FAILED(CoInitialize(NULL))) return 1;
    if(FAILED(CLSIDFromProgID(L"Msxml2.DOMDocument",&id))) return 2;
    if(FAILED(CoCreateInstance(&id,NULL,CLSCTX_INPROC_SERVER,&docId,(void**)&d))) return 3;
    VARIANT_BOOL ok=0;
    BSTR xml=SysAllocString(L"<Bundle Id='vc'>A&amp;B</Bundle>");
    HRESULT r=IXMLDOMDocument_loadXML(d,xml,&ok);
    printf("XMLQA load=%08lx ok=%d\n",r,ok);
    SysFreeString(xml);
    if(r!=S_OK||!ok||IXMLDOMDocument_get_documentElement(d,&e)!=S_OK) return 4;
    BSTR name=NULL,text=NULL,key=SysAllocString(L"Id");
    VARIANT v={0};
    if(IXMLDOMElement_get_tagName(e,&name)!=S_OK||wcscmp(name,L"Bundle")) return 5;
    if(IXMLDOMElement_get_text(e,&text)!=S_OK||wcscmp(text,L"A&B")) return 6;
    if(IXMLDOMElement_getAttribute(e,key,&v)!=S_OK||v.vt!=VT_BSTR||wcscmp(v.bstrVal,L"vc")) return 7;
    SysFreeString(key);SysFreeString(name);SysFreeString(text);VariantClear(&v);
    IXMLDOMElement_Release(e);
    xml=SysAllocString(L"<bad>");
    r=IXMLDOMDocument_loadXML(d,xml,&ok);
    printf("XMLQA name text attr passed malformed=%08lx ok=%d\n",r,ok);
    SysFreeString(xml);IXMLDOMDocument_Release(d);CoUninitialize();
    return r!=S_FALSE||ok;
}
