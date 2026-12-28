// cl /O2 /MT queue189.c
// Isolate shared command transport from CEF, D3D and the GPU driver.
#include <windows.h>
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { printf("FAIL pid=%lu line=%d err=%lu\n",GetCurrentProcessId(),__LINE__,GetLastError()); return 1; } } while(0)
enum { COUNT = 10000, SLOTS = 17, WORDS = 37 };
typedef struct {
    DWORD sequence, payload[WORDS], reply;
} Command;
typedef struct {
    DWORD head, tail;
    Command ring[SLOTS];
} Queue;

static DWORD word(DWORD n, DWORD j) {
    return (n * 2654435761u) ^ (j * 2246822519u);
}

int main(int argc, char **argv) {
    BOOL child = argc == 4;
    CHECK(child || argc == 1);
    char names[3][80];
    for(int i=0;i<3;i++)
        snprintf(names[i],sizeof names[i],"Local\\VigilQueue189_%lu_%d",GetCurrentProcessId(),i);
    HANDLE map = child ? OpenFileMappingA(FILE_MAP_WRITE,FALSE,argv[1])
                       : CreateFileMappingA(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE,0,sizeof(Queue),names[0]);
    CHECK(map && (child || GetLastError()!=ERROR_ALREADY_EXISTS));
    volatile Queue *q = MapViewOfFile(map,FILE_MAP_WRITE,0,0,sizeof(Queue));
    CHECK(q);
    HANDLE e[2];
    for(int i=0;i<2;i++) {
        e[i]= child ? OpenEventA(i ? EVENT_MODIFY_STATE : SYNCHRONIZE,FALSE,argv[i+2])
                    : CreateEventA(NULL,FALSE,FALSE,names[i+1]);
        CHECK(e[i] && (child || GetLastError()!=ERROR_ALREADY_EXISTS));
    }
    PROCESS_INFORMATION pi={0};
    if (!child) {
        char path[MAX_PATH],cmd[2*MAX_PATH+64];
        DWORD n=GetModuleFileNameA(NULL,path,MAX_PATH);
        CHECK(n && n<MAX_PATH);
        snprintf(cmd,sizeof cmd,"\"%s\" %s %s %s",path,names[0],names[1],names[2]);
        STARTUPINFOA si={sizeof si};
        CHECK(CreateProcessA(path,cmd,NULL,NULL,FALSE,0,NULL,NULL,&si,&pi));
        CHECK(CloseHandle(pi.hThread));
    }
    // Events are a handoff fence. Vary batch lengths across ring boundaries.
    DWORD batches=0;
    for(DWORD first=0;first<COUNT;batches++) {
        DWORD end=first+1+(batches*7)%SLOTS;
        if(end>COUNT) end=COUNT;
        if(child) {
            CHECK(WaitForSingleObject(e[0],10000)==WAIT_OBJECT_0);
            CHECK(q->head==end && q->tail==first);
            for(DWORD n=first;n<end;n++) {
                volatile Command *c=&q->ring[n%SLOTS];
                CHECK(c->sequence==n && c->reply==0);
                for(DWORD j=0;j<WORDS;j++) CHECK(c->payload[j]==word(n,j));
                c->reply=~n;
            }
            q->tail=end;
            CHECK(SetEvent(e[1]));
        } else {
            for(DWORD n=first;n<end;n++) {
                volatile Command *c=&q->ring[n%SLOTS];
                c->sequence=n; c->reply=0;
                for(DWORD j=0;j<WORDS;j++) c->payload[j]=word(n,j);
            }
            q->head=end;
            CHECK(SetEvent(e[0]));
            CHECK(WaitForSingleObject(e[1],10000)==WAIT_OBJECT_0);
            CHECK(q->tail==end && q->head==end);
            for(DWORD n=first;n<end;n++) CHECK(q->ring[n%SLOTS].reply==~n);
        }
        first=end;
    }
    CHECK(UnmapViewOfFile((const void *)q));
    CHECK(CloseHandle(map) && CloseHandle(e[0]) && CloseHandle(e[1]));
    if(!child) {
        DWORD result;
        CHECK(WaitForSingleObject(pi.hProcess,10000)==WAIT_OBJECT_0);
        CHECK(GetExitCodeProcess(pi.hProcess,&result) && !result);
        CHECK(CloseHandle(pi.hProcess));
        printf("PASS processes=2 commands=%d batches=%lu checked_words=%d\n",COUNT,batches,COUNT*WORDS);
    }
    return 0;
}
