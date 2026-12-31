// DLL đi kèm loader__export: xuất theo tên, theo số, chuyển tiếp, dữ liệu; EXE nhập tĩnh từ đây
#include <windows.h>
#ifdef _M_IX86   // x86: tên trong tệp đối tượng có dấu gạch dưới
#pragma comment(linker, "/EXPORT:ex_ord=_ex_ord,@7,NONAME")
#pragma comment(linker, "/EXPORT:ex_named_ord=_ex_named_ord,@9")
#pragma comment(linker, "/EXPORT:ex_alias=_ex_plain")
#else
#pragma comment(linker, "/EXPORT:ex_ord,@7,NONAME")
#pragma comment(linker, "/EXPORT:ex_named_ord,@9")
#pragma comment(linker, "/EXPORT:ex_alias=ex_plain")
#endif
#pragma comment(linker, "/EXPORT:ex_fwd=kernel32.GetTickCount")
#pragma comment(linker, "/EXPORT:ex_fwd_nt=ntdll.RtlGetLastWin32Error")
#pragma comment(linker, "/EXPORT:ex_fwd_ord=ws2_32.#111")
#pragma comment(linker, "/EXPORT:ex_fwd_missing=kernel32.VpNoSuchFunction")
#pragma comment(linker, "/EXPORT:ex_fwd_missing_dll=vp_no_such.Func")
#pragma comment(linker, "/EXPORT:ex_fwd_apiset=api-ms-win-core-sysinfo-l1-1-0.GetTickCount64")
__declspec(dllexport) int ex_plain(void) { return 10; }
__declspec(dllexport) int EX_PLAIN(void) { return 11; }
int ex_ord(void) { return 70; }
int ex_named_ord(void) { return 90; }
__declspec(dllexport) int ex_data = 55;
__declspec(dllexport) const char ex_text[] = "export text";
__declspec(dllexport) int __stdcall ex_std(int a, int b) { return a - b; }
