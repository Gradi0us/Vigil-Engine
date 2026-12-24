#include <windows.h>
#include <stdio.h>
__declspec(dllexport) int shared = 11; static __thread int t = 3; static int att;
__declspec(dllexport) int __stdcall add(int a, int b) { return a + b + t; }
__declspec(dllexport) int cd(double x) { return (int)(x * 2); }
BOOL WINAPI DllMain(HINSTANCE h, DWORD r, void *p) { if (r == 1) { att++; shared = 12; } return TRUE; }
