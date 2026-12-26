// TLS tĩnh: EXE luôn có số 0, kể cả khi DLL đi kèm cũng có TLS và được nạp trước. Visual C++ (/GL) viết cứng số 0 vào mã của EXE.
#include <windows.h>
#include <stdio.h>
__declspec(dllimport) int __stdcall add(int, int);
extern ULONG _tls_index;
static DWORD WINAPI other(void *p) { *(int *)p = add(1, 2); return _tls_index; }
int main(void) {
    IMAGE_DOS_HEADER *d = (void *)GetModuleHandleA("tls0_a.dll"); int got = 0; DWORD code = 9;
    IMAGE_NT_HEADERS *h = (void *)((char *)d + d->e_lfanew); IMAGE_DATA_DIRECTORY t = h->OptionalHeader.DataDirectory[9];
    DWORD dll = t.VirtualAddress ? *(DWORD *)((IMAGE_TLS_DIRECTORY *)((char *)d + t.VirtualAddress))->AddressOfIndex : 0; // DLL phải thật sự có TLS thì phép thử mới có nghĩa
    HANDLE w = CreateThread(NULL, 0, other, &got, 0, NULL); WaitForSingleObject(w, INFINITE); GetExitCodeThread(w, &code);
    int bad = !!_tls_index + !dll + (add(1, 2) != 6) + (got != 6) + !!code;
    printf("exe %lu, dll %lu, sai: %d\n", _tls_index, dll, bad); return bad;
}
