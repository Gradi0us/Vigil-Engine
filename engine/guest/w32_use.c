#include <windows.h>
#include <stdio.h>
__declspec(dllimport) extern int shared; __declspec(dllimport) int __stdcall add(int, int); __declspec(dllimport) int cd(double);
int main(void) { printf("%d %d %d\n", shared, add(1, 2), cd(4.5)); HMODULE h = LoadLibraryA("w32_b.dll"); int (__stdcall *f)(int, int) = (void *)GetProcAddress(h, "add"); if (!f) f = (void *)GetProcAddress(h, "add@8"); printf("%p\n", (void *)(INT_PTR)(h != NULL)); printf("%d %d\n", f ? f(5, 6) : -1, LoadLibraryA("khong.dll") == NULL); return 0; }
