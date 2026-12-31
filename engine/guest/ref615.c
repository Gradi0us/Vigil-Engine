#include <windows.h>
#include <stdio.h>

typedef PVOID (WINAPI *SlotQuery)(DWORD);
static DWORD tls;
static int marker;

static DWORD WINAPI worker(void *arg) {
    if (TlsGetValue(tls) != NULL || !TlsSetValue(tls, arg)) return 1;
    SetLastError(701);
    if (!SetEvent((HANDLE)arg)) return 2;
    if (GetLastError() != 701) return 3;
    return TlsGetValue(tls) == arg ? 0 : 4;
}

#define SAMPLE(label, expr) do { SetLastError(700); DWORD value = (DWORD)(expr); \
    DWORD saved = GetLastError(); printf("QA615 %s value=%lu err=%lu\n",label,value,saved); } while(0)

int main(void) {
    tls = TlsAlloc();
    DWORD fls = FlsAlloc(NULL);
    HANDLE evt = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (!evt || tls == TLS_OUT_OF_INDEXES || fls == FLS_OUT_OF_INDEXES) return 1;
    HMODULE k = GetModuleHandleW(L"kernel32.dll");
    SlotQuery t2 = (SlotQuery)GetProcAddress(k,"TlsGetValue2");
    SlotQuery f2 = (SlotQuery)GetProcAddress(k,"FlsGetValue2");
    SAMPLE("thread", GetCurrentThreadId()!=0);
    SAMPLE("tls-empty", TlsGetValue(tls)==NULL);
    SAMPLE("fls-empty", FlsGetValue(fls)==NULL);
    if (t2) SAMPLE("tls2-empty", t2(tls)==NULL);
    if (f2) SAMPLE("fls2-empty", f2(fls)==NULL);
    SAMPLE("tls-set", TlsSetValue(tls,&marker));
    SAMPLE("fls-set", FlsSetValue(fls,&marker));
    SAMPLE("tls-get", TlsGetValue(tls)==&marker);
    SAMPLE("fls-get", FlsGetValue(fls)==&marker);
    if (t2) SAMPLE("tls2-get", t2(tls)==&marker);
    if (f2) SAMPLE("fls2-get", f2(fls)==&marker);
    SAMPLE("timeout", WaitForSingleObject(evt,0));
    HANDLE child = CreateThread(NULL,0,worker,evt,0,NULL);
    if (!child) return 2;
    SAMPLE("signal", WaitForSingleObject(evt,5000));
    SAMPLE("join", WaitForSingleObject(child,5000));
    DWORD code=999;
    if (!GetExitCodeThread(child,&code) || code==STILL_ACTIVE) return 3;
    printf("QA615 worker code=%lu\n",code);
    SAMPLE("auto-reset", WaitForSingleObject(evt,0));
    SAMPLE("tls-isolation", TlsGetValue(tls)==&marker);
    SAMPLE("invalid", WaitForSingleObject(NULL,0));
    SAMPLE("close-thread", CloseHandle(child));
    SAMPLE("close-event", CloseHandle(evt));
    SAMPLE("tls-free", TlsFree(tls));
    SAMPLE("fls-free", FlsFree(fls));
    return 0;
}
