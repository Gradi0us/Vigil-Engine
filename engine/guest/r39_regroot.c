// Win32 x64 self-contained registry handle regression. No writes or game files.
// cl /nologo /O2 /W4 /WX /GS- r39_regroot.c /link /entry:entry /subsystem:console /nodefaultlib kernel32.lib advapi32.lib
typedef unsigned long DWORD;
typedef long LONG;
typedef void *HKEY;
typedef unsigned short WCHAR;
#define IMPORT __declspec(dllimport)
IMPORT LONG __stdcall RegOpenKeyExA(HKEY, const char *, DWORD, DWORD, HKEY *);
IMPORT LONG __stdcall RegOpenKeyExW(HKEY, const WCHAR *, DWORD, DWORD, HKEY *);
IMPORT LONG __stdcall RegCloseKey(HKEY);
IMPORT LONG __stdcall RegOpenCurrentUser(DWORD, HKEY *);
IMPORT void __stdcall ExitProcess(DWORD);
IMPORT void *__stdcall GetStdHandle(DWORD);
IMPORT int __stdcall WriteFile(void *, const void *, DWORD, DWORD *, void *);
static void write_line(const char *s) {
    DWORD len=0, done=0;
    while(s[len]) ++len;
    WriteFile(GetStdHandle((DWORD)-11), s, len, &done, 0);
}
static DWORD failed;
#define EXPECT(expr) do {if (!(expr)) { write_line("FAIL " #expr "\r\n"); ++failed; }} while(0)
void entry(void) {
    static const DWORD roots[] = {0x80000000u,0x80000001u,0x80000002u,0x80000003u,0x80000005u};
    static const DWORD views[] = {0,0x100,0x200,0x300};
    for (unsigned i=0;i<5;++i){
        HKEY root=(HKEY)(__int64)(LONG)roots[i];
        for (unsigned j=0;j<4;++j) for (unsigned mode=0;mode<4;++mode) {
            HKEY h=(HKEY)1;
            DWORD view=views[j];
            LONG status=(mode & 2) ? RegOpenKeyExW(root,(mode & 1) ? L"" : 0,0,1|view,&h)
                                   : RegOpenKeyExA(root,(mode & 1) ? "" : 0,0,1|view,&h);
            if (view==0x300) { EXPECT(status==87 && !h); }
            else if (view) { EXPECT(!status && h && h!=root); }
            else { EXPECT(!status && h==root); }
            if (!status && h) EXPECT(!RegCloseKey(h));
        }
    }
    // Other APIs and regular key handles must not inherit the predefined alias behavior.
    HKEY user=(HKEY)(__int64)(LONG)0x80000001u, original=0, copy=0;
    EXPECT(!RegOpenCurrentUser(1,&original) && original && original!=user);
    if (original) EXPECT(!RegCloseKey(original));
    original=0;
    EXPECT(!RegOpenKeyExA(user,"Software",0,1,&original) && original);
    if (original) {
        EXPECT(!RegOpenKeyExA(original,0,0,1,&copy) && copy && copy!=original);
        if (copy) EXPECT(!RegCloseKey(copy));
        EXPECT(!RegCloseKey(original));
    }
    write_line(failed ? "R39 REGROOT failed\r\n" : "R39 REGROOT ok 80 combinations + controls\r\n");
    ExitProcess(failed? 1:0);
}
