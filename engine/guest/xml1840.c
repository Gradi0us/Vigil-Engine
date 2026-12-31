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
    const char doc[]="<Bundle><Log Id='vc'/><A/><B/><C/></Bundle>";
    VARIANT src={0};src.vt=VT_ARRAY|VT_UI1;
    src.parray=SafeArrayCreateVector(VT_UI1,0,sizeof(doc)-1);
    if(!src.parray)return 10;
    memcpy(src.parray->pvData,doc,sizeof(doc)-1);
    if(IXMLDOMDocument_load(d,src,&ok)!=S_OK||!ok)return 11;
    SafeArrayDestroy(src.parray);
    if(IXMLDOMDocument_get_documentElement(d,&e)!=S_OK)return 12;
    IXMLDOMNodeList *list=NULL;
    BSTR query=SysAllocString(L"B | A | B");
    SetLastError(3);
    if(IXMLDOMElement_selectNodes(e,query,&list)!=S_OK)return 13;
    DWORD last=GetLastError();
    SysFreeString(query); query=NULL;
    DWORD lastFree=GetLastError();
    printf("XMLQA last=%lu free=%lu\n",last,lastFree);
    long count=0;
    if(IXMLDOMNodeList_get_length(list,&count)!=S_OK||count!=2)return 14;
    IXMLDOMNode *n=NULL;
    if(IXMLDOMNodeList_nextNode(list,&n)!=S_OK)return 15;
    if(IXMLDOMNode_get_nodeName(n,&name)!=S_OK||wcscmp(name,L"A"))return 16;
    SysFreeString(name);IXMLDOMNode_Release(n);IXMLDOMNodeList_Release(list);
    SysFreeString(query);IXMLDOMElement_Release(e);
    printf("XMLQA byte array and union passed\n");
    WCHAR dir[MAX_PATH],file[MAX_PATH];
    if(!GetTempPathW(MAX_PATH,dir)||!GetTempFileNameW(dir,L"vxm",0,file))return 17;
    HANDLE h=CreateFileW(file,GENERIC_WRITE,0,NULL,TRUNCATE_EXISTING,0,NULL);
    DWORD bytes=0;
    if(h==INVALID_HANDLE_VALUE||!WriteFile(h,doc,sizeof doc-1,&bytes,NULL))return 18;
    CloseHandle(h);
    src.vt=VT_BSTR;src.bstrVal=SysAllocString(file);
    r=IXMLDOMDocument_load(d,src,&ok);
    SysFreeString(src.bstrVal);DeleteFileW(file);
    printf("XMLQA local file=%08lx ok=%d\n",r,ok);
    if(r!=S_OK||!ok)return 19;
    xml=SysAllocString(L"<bad>");
    r=IXMLDOMDocument_loadXML(d,xml,&ok);
    printf("XMLQA name text attr passed malformed=%08lx ok=%d\n",r,ok);
    SysFreeString(xml);IXMLDOMDocument_Release(d);CoUninitialize();
    return r!=S_FALSE||ok;
}
