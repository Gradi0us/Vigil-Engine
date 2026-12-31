#define COBJMACROS
#include <windows.h>
#include <objbase.h>
#include <stdio.h>

typedef struct { ULONG len; BYTE bytes[8192]; } Wire;
#define CHECK(x) do { if (!(x)) { printf("QA642 fail line=%d\n",__LINE__); return 1; } } while (0)
#define OK(x) do { HRESULT hr=(x); if(hr!=S_OK) { printf("QA642 fail line=%d hr=%08lx\n",__LINE__,hr); return 1; } } while (0)
static LARGE_INTEGER zero;
static int test(const char *child) {
    char name[80], exe[MAX_PATH], cmd[512];
    sprintf_s(name,sizeof name,"Ref642-%lu",GetCurrentProcessId());
    HANDLE map=child?OpenFileMappingA(FILE_MAP_READ,FALSE,child):
        CreateFileMappingA(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE,0,sizeof(Wire),name);
    CHECK(map && (child || GetLastError()!=ERROR_ALREADY_EXISTS));
    Wire *w=MapViewOfFile(map,child?FILE_MAP_READ:FILE_MAP_WRITE,0,0,sizeof(Wire));
    CHECK(w);
    IStream *wire=NULL,*source=NULL;
    ULONG n=0;
    DWORD value=2026;
    OK(CreateStreamOnHGlobal(NULL,TRUE,&wire));
    if (!child) {
        OK(CreateStreamOnHGlobal(NULL,TRUE,&source));
        OK(IStream_Write(source,&value,sizeof value,&n));
        OK(IStream_Seek(source,zero,STREAM_SEEK_SET,NULL));
        OK(CoMarshalInterface(wire,&IID_IStream,(IUnknown*)source,MSHCTX_LOCAL,NULL,MSHLFLAGS_TABLESTRONG));
        ULARGE_INTEGER len;
        OK(IStream_Seek(wire,zero,STREAM_SEEK_CUR,&len));
        CHECK(len.QuadPart && len.QuadPart<=sizeof w->bytes);
        OK(IStream_Seek(wire,zero,STREAM_SEEK_SET,NULL));
        OK(IStream_Read(wire,w->bytes,len.LowPart,&w->len));
        CHECK(w->len==len.LowPart);
        STARTUPINFOA si={sizeof si};
        PROCESS_INFORMATION pi;
        CHECK(GetModuleFileNameA(NULL,exe,sizeof exe)<sizeof exe);
        sprintf_s(cmd,sizeof cmd,"\"%s\" %s",exe,name);
        CHECK(CreateProcessA(exe,cmd,NULL,NULL,FALSE,0,NULL,NULL,&si,&pi));
        CloseHandle(pi.hThread);
        DWORD status=1;
        if (WaitForSingleObject(pi.hProcess,90000)==WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess,&status);
        else TerminateProcess(pi.hProcess,2);
        CloseHandle(pi.hProcess);
        OK(IStream_Seek(wire,zero,STREAM_SEEK_SET,NULL));
        OK(CoReleaseMarshalData(wire));
        CHECK(!status);
        OK(IStream_Seek(source,zero,STREAM_SEEK_SET,NULL));
        OK(IStream_Read(source,&value,sizeof value,&n));
        CHECK(value==642 && n==sizeof value);
        IStream_Release(source);
        puts("QA642 PASS seek=10000 rebind=1000 clone=1 stat=1 writeback=1");
    } else {
        CHECK(w->len && w->len<=sizeof w->bytes);
        OK(IStream_Write(wire,w->bytes,w->len,&n));
        for(int i=0;i<1000;i++) {
            OK(IStream_Seek(wire,zero,STREAM_SEEK_SET,NULL));
            OK(CoUnmarshalInterface(wire,&IID_IStream,(void**)&source));
            if (!i) {
                STATSTG st;
                OK(IStream_Stat(source,&st,STATFLAG_NONAME));
                CHECK(!st.pwcsName && st.type==STGTY_STREAM && st.cbSize.QuadPart>=4);
                IStream *copy=NULL;
                OK(IStream_Clone(source,&copy));
                value=0;
                OK(IStream_Read(copy,&value,sizeof value,&n));
                CHECK(value==2026 && n==sizeof value);
                IStream_Release(copy);
                ULARGE_INTEGER pos;
                for(int j=0;j<10000;j++) {
                    OK(IStream_Seek(source,zero,STREAM_SEEK_CUR,&pos));
                    CHECK(!pos.QuadPart);
                }
            }
            if(i==999) {
                value=642;
                OK(IStream_Write(source,&value,sizeof value,&n));
                CHECK(n==sizeof value);
            }
            IStream_Release(source);
        }
    }
    IStream_Release(wire);
    UnmapViewOfFile(w);
    CloseHandle(map);
    return 0;
}
int main(int argc,char **argv) {
    OK(CoInitializeEx(NULL,COINIT_MULTITHREADED));
    int result=test(argc>1?argv[1]:NULL);
    CoUninitialize();
    return result;
}
