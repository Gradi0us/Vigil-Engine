#define COBJMACROS
#include <windows.h>
#include <xmllite.h>
#include <stdio.h>

#define CHECK(e) do { if (!(e)) { printf("xml line %d\n",__LINE__); return 1; } } while (0)
static const GUID rid={0x7279fc81,0x709d,0x4095,{0xb6,0x3d,0x69,0xfe,0x4b,0xd,0x90,0x30}};
static const GUID wid={0x7279fc88,0x709d,0x4095,{0xb6,0x3d,0x69,0xfe,0x4b,0xd,0x90,0x30}};
static int roundtrip(UINT cp) {
    IStream *stream;
    IXmlWriter *w;
    IXmlReader *r;
    IUnknown *out,*in;
    LARGE_INTEGER zero={0};
    const WCHAR *s, *sample=L"\x0110\x1eb9p & <\xd83d\xde80>";
    XmlNodeType t;
    UINT n;
    CHECK(!CreateStreamOnHGlobal(NULL,TRUE,&stream));
    CHECK(!CreateXmlWriter(&wid,(void**)&w,NULL));
    CHECK(!(cp==1200?CreateXmlWriterOutputWithEncodingName((IUnknown*)stream,NULL,L"utf-16",&out):
        CreateXmlWriterOutputWithEncodingCodePage((IUnknown*)stream,NULL,cp,&out)));
    CHECK(!IXmlWriter_SetOutput(w,out));
    IUnknown_Release(out);
    CHECK(!IXmlWriter_WriteStartDocument(w,XmlStandalone_Omit));
    CHECK(!IXmlWriter_WriteStartElement(w,L"v",L"root",L"urn:v"));
    CHECK(!IXmlWriter_WriteAttributeString(w,NULL,L"id",NULL,L"a&\""));
    CHECK(!IXmlWriter_WriteString(w,sample));
    CHECK(!IXmlWriter_WriteCData(w,L"x<y"));
    CHECK(!IXmlWriter_WriteStartElement(w,NULL,L"empty",NULL));
    CHECK(!IXmlWriter_WriteEndElement(w));
    CHECK(!IXmlWriter_WriteEndDocument(w));
    CHECK(!IXmlWriter_Flush(w));
    IXmlWriter_Release(w);
    CHECK(!IStream_Seek(stream,zero,STREAM_SEEK_SET,NULL));
    CHECK(!CreateXmlReader(&rid,(void**)&r,NULL));
    CHECK(!(cp==1200?CreateXmlReaderInputWithEncodingCodePage((IUnknown*)stream,NULL,cp,TRUE,NULL,&in):
        CreateXmlReaderInputWithEncodingName((IUnknown*)stream,NULL,L"utf-8",TRUE,NULL,&in)));
    CHECK(!IXmlReader_SetInput(r,in));
    IUnknown_Release(in);
    CHECK(!IXmlReader_Read(r,&t) && t==XmlNodeType_XmlDeclaration);
    CHECK(!IXmlReader_Read(r,&t) && t==XmlNodeType_Element);
    CHECK(!IXmlReader_GetNamespaceUri(r,&s,&n) && n==5 && !wcscmp(s,L"urn:v"));
    CHECK(!IXmlReader_MoveToAttributeByName(r,L"id",NULL));
    CHECK(!IXmlReader_GetValue(r,&s,&n) && n==3 && !wcscmp(s,L"a&\""));
    CHECK(!IXmlReader_MoveToElement(r));
    CHECK(!IXmlReader_Read(r,&t) && t==XmlNodeType_Text);
    CHECK(!IXmlReader_GetValue(r,&s,&n) && !wcscmp(s,sample));
    CHECK(!IXmlReader_Read(r,&t) && t==XmlNodeType_CDATA);
    CHECK(!IXmlReader_GetValue(r,&s,&n) && !wcscmp(s,L"x<y"));
    CHECK(!IXmlReader_Read(r,&t) && t==XmlNodeType_Element && IXmlReader_IsEmptyElement(r));
    CHECK(!IXmlReader_GetDepth(r,&n) && n==1);
    CHECK(!IXmlReader_Read(r,&t) && t==XmlNodeType_EndElement);
    CHECK(IXmlReader_Read(r,&t)==S_FALSE && IXmlReader_IsEOF(r));
    IXmlReader_Release(r);
    IStream_Release(stream);
    return 0;
}
int main(void) {
    IStream *stream;
    IXmlReader *r;
    LARGE_INTEGER zero={0};
    XmlNodeType t;
    CHECK(!roundtrip(65001) && !roundtrip(1200));
    CHECK(!CreateStreamOnHGlobal(NULL,TRUE,&stream));
    CHECK(!IStream_Write(stream,"<a></b>",7,NULL));
    CHECK(!IStream_Seek(stream,zero,STREAM_SEEK_SET,NULL));
    CHECK(!CreateXmlReader(&rid,(void**)&r,NULL));
    CHECK(!IXmlReader_SetInput(r,(IUnknown*)stream));
    CHECK(!IXmlReader_Read(r,&t) && t==XmlNodeType_Element);
    CHECK(IXmlReader_Read(r,&t)==(HRESULT)WC_E_ELEMENTMATCH);
    IXmlReader_Release(r);
    IStream_Release(stream);
    return 0;
}
