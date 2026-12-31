/* Process-local Win32 environment test. Only fixed synthetic fields may be logged.
 * Build both targets with the corresponding MSVC developer prompts:
 * cl /nologo /W4 /WX /O2 /MD client_gsenvvar.c /Fe:gsenvvar32.exe
 * cl /nologo /W4 /WX /O2 /MD client_gsenvvar.c /Fe:gsenvvar64.exe
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define KEY "Vigil_Qa_ENV_1F2A31"
#define MIX "viGIL_qa_EnV_1f2a31"
#define ALT "Vigil_Qa_ENV_1F2A31_B"
#define WIDEN_(s) L##s
#define WIDEN(s) WIDEN_(s)
#define COUNT(a) ((DWORD)(sizeof(a)/sizeof((a)[0])))
static const char *phase;
static int checks, errors;
#define CHECK(expr) do { ++checks; if (!(expr)) { ++errors; \
    printf("FAIL phase=%s line=%d expr=%s\n",phase,__LINE__,#expr); } } while (0)

/* Size probes return the count including NUL. Successful Get excludes
 * the terminator. Never rely on contents within a short destination. */
static void read_a(const char *expected) {
    char b[192];
    DWORD n=(DWORD)strlen(expected)+1;
    memset(b,'!',sizeof b);
    CHECK(GetEnvironmentVariableA(MIX,NULL,0)==n);
    CHECK(GetEnvironmentVariableA(MIX,b,n-1)==n);
    CHECK(b[n-1]=='!');
    memset(b,'!',sizeof b);
    SetLastError(ERROR_SUCCESS);
    DWORD got=GetEnvironmentVariableA(MIX,b,n);
    DWORD e=GetLastError();
    CHECK(got==n-1);
    if (!got) CHECK(e==ERROR_SUCCESS);
    CHECK(!memcmp(b,expected,n));
    CHECK(b[n]=='!');
    CHECK(GetEnvironmentVariableA(KEY,b,COUNT(b))==n-1);
    CHECK(!memcmp(b,expected,n));
}

static void read_w(const WCHAR *expected) {
    WCHAR b[192];
    DWORD n=(DWORD)wcslen(expected)+1;
    memset(b,0x21,sizeof b);
    CHECK(GetEnvironmentVariableW(WIDEN(MIX),NULL,0)==n);
    CHECK(GetEnvironmentVariableW(WIDEN(MIX),b,n-1)==n);
    CHECK(b[n-1]==0x2121);
    memset(b,0x21,sizeof b);
    SetLastError(ERROR_SUCCESS);
    DWORD got=GetEnvironmentVariableW(WIDEN(MIX),b,n);
    DWORD e=GetLastError();
    CHECK(got==n-1);
    if (!got) CHECK(e==ERROR_SUCCESS);
    CHECK(!memcmp(b,expected,n*sizeof(*b)));
    CHECK(b[n]==0x2121);
    CHECK(GetEnvironmentVariableW(WIDEN(KEY),b,COUNT(b))==n-1);
    CHECK(!memcmp(b,expected,n*sizeof(*b)));
}

static void missing(void) {
    char a[32];
    WCHAR w[32];
    SetLastError(ERROR_SUCCESS);
    CHECK(!GetEnvironmentVariableA(MIX,NULL,0) && GetLastError()==ERROR_ENVVAR_NOT_FOUND);
    SetLastError(ERROR_SUCCESS);
    CHECK(!GetEnvironmentVariableW(WIDEN(MIX),NULL,0) && GetLastError()==ERROR_ENVVAR_NOT_FOUND);
    SetLastError(ERROR_SUCCESS);
    CHECK(!GetEnvironmentVariableA(KEY,a,COUNT(a)) && GetLastError()==ERROR_ENVVAR_NOT_FOUND);
    SetLastError(ERROR_SUCCESS);
    CHECK(!GetEnvironmentVariableW(WIDEN(KEY),w,COUNT(w)) && GetLastError()==ERROR_ENVVAR_NOT_FOUND);
}

static void expand_w(const WCHAR *src,const WCHAR *expected) {
    WCHAR w[256];
    DWORD n=(DWORD)wcslen(expected)+1;
    memset(w,0x21,sizeof w);
    CHECK(ExpandEnvironmentStringsW(src,NULL,0)==n);
    CHECK(ExpandEnvironmentStringsW(src,w,n-1)==n);
    CHECK(w[n-1]==0x2121);
    memset(w,0x21,sizeof w);
    CHECK(ExpandEnvironmentStringsW(src,w,n)==n);
    CHECK(!memcmp(w,expected,n*sizeof(*w)));
    CHECK(w[n]==0x2121);
}

static void expand_a(const char *src,const char *expected) {
    char a[256];
    DWORD n=(DWORD)strlen(expected)+1;
    memset(a,'!',sizeof a);
    /* The Windows ANSI path asks for one extra byte when sizing.
     * With that space available the return is the actual count with NUL. */
    CHECK(ExpandEnvironmentStringsA(src,NULL,0)==n+1);
    CHECK(ExpandEnvironmentStringsA(src,a,n-1)==n+1);
    CHECK(a[n-1]=='!');
    CHECK(ExpandEnvironmentStringsA(src,a,n)==n+1);
    CHECK(a[n]=='!');
    memset(a,'!',sizeof a);
    CHECK(ExpandEnvironmentStringsA(src,a,n+1)==n);
    CHECK(!memcmp(a,expected,n));
    CHECK(a[n+1]=='!');
}

#define BOTH(s) do { read_a(s); read_w(WIDEN(s)); } while (0)
#define EXPAND(s,v) do { expand_a(s,v); expand_w(WIDEN(s),WIDEN(v)); } while (0)
int main(void) {
    /* This process has a private environment copy. Clear fixture names
     * before observing missing keys even when the caller set them. */
    SetEnvironmentVariableW(WIDEN(KEY),NULL);
    SetEnvironmentVariableW(WIDEN(ALT),NULL);
    phase="missing";
    missing();
    EXPAND("x%" MIX "%y","x%" MIX "%y");
    phase="empty-a";
    CHECK(SetEnvironmentVariableA(KEY,""));
    BOTH("");
    EXPAND("x%" MIX "%y","xy");
    phase="update-w";
    CHECK(SetEnvironmentVariableW(WIDEN(MIX),L"Ab=c; D "));
    BOTH("Ab=c; D ");
    EXPAND("%" KEY "%%" MIX "%","Ab=c; D Ab=c; D ");
    EXPAND("x%" MIX "%y%" ALT "%","xAb=c; D y%" ALT "%");
    EXPAND("x%" KEY,"x%" KEY);
    phase="single-pass";
    CHECK(SetEnvironmentVariableW(WIDEN(ALT),WIDEN("%" KEY "%")));
    EXPAND("a%" ALT "%b","a%" KEY "%b");
    BOTH("Ab=c; D ");
    phase="shorten-a";
    CHECK(SetEnvironmentVariableA(KEY,"Z"));
    BOTH("Z");
    EXPAND("%" MIX "%","Z");
    phase="empty-w";
    CHECK(SetEnvironmentVariableW(WIDEN(MIX),L""));
    BOTH("");
    phase="unicode";
    CHECK(SetEnvironmentVariableW(WIDEN(KEY),L"\x0110\x1ed3 \xd83c\xdfae"));
    read_w(L"\x0110\x1ed3 \xd83c\xdfae");
    expand_w(WIDEN("<%" MIX "%>"),L"<\x0110\x1ed3 \xd83c\xdfae>");
    phase="delete-a";
    CHECK(SetEnvironmentVariableA(MIX,NULL));
    missing();
    EXPAND("%" KEY "%","%" KEY "%");
    phase="delete-w";
    CHECK(SetEnvironmentVariableA(KEY,"C:\\QA\\dir"));
    BOTH("C:\\QA\\dir");
    CHECK(SetEnvironmentVariableW(WIDEN(MIX),NULL));
    missing();
    CHECK(SetEnvironmentVariableA(ALT,NULL));
    printf("gsenvvar bits=%d checks=%d errors=%d\n",(int)(sizeof(void*)*8),checks,errors);
    return errors?1:0;
}
