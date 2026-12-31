// Chạy EXE .NET Framework bằng Mono của Wine Mono đặt ở C:\windows\mono\mono-2.0: phần này chạy trong chương trình, như mọi mã Windows.
// Dựng bằng dung.sh (mingw), ảnh được nhúng vào engine; _CorExeMain của mscoree tích hợp nạp nó.
// Không dùng thư viện C: chỉ kernel32 và shell32, để ảnh nhúng nhỏ gọn.
#include <windows.h>
#include <shellapi.h>

typedef struct MonoDomain MonoDomain;
typedef struct MonoAssembly MonoAssembly;
#define MONO_API(ret, name, args) static ret (__cdecl *name) args;
MONO_API(void, mono_set_dirs, (const char *, const char *))
MONO_API(void, mono_config_parse, (const char *))
MONO_API(MonoDomain *, mono_jit_init_version, (const char *, const char *))
MONO_API(void, mono_domain_set_config, (MonoDomain *, const char *, const char *))
MONO_API(MonoAssembly *, mono_domain_assembly_open, (MonoDomain *, const char *))
MONO_API(int, mono_jit_exec, (MonoDomain *, MonoAssembly *, int, char **))
MONO_API(int, mono_environment_exitcode_get, (void))
MONO_API(void, mono_jit_cleanup, (MonoDomain *))

#ifdef _WIN64
#define MONO_DLL L"libmono-2.0-x86_64.dll"
#else
#define MONO_DLL L"libmono-2.0-x86.dll"
#endif

static wchar_t *join(wchar_t *out, const wchar_t *a, const wchar_t *b) { // đủ chỗ: các đường dẫn đều ngắn hơn đệm
    lstrcpyW(out, a); lstrcatW(out, b); return out;
}
static char *utf8(const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char *s = HeapAlloc(GetProcessHeap(), 0, (SIZE_T)n);
    if (s) WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL);
    return s;
}
static void say(const char *s) { DWORD n; WriteFile(GetStdHandle(STD_ERROR_HANDLE), s, (DWORD)lstrlenA(s), &n, NULL); }
static void fail(const char *what) {
    say("vigil: không chạy được .NET: "); say(what); say("\n");
    ExitProcess(0x80131700u); // CLR_E_SHIM_RUNTIMELOAD
}

__declspec(dllexport) void __cdecl VgCorExeMain(void) {
    wchar_t exe[MAX_PATH * 2], root[MAX_PATH], path[MAX_PATH * 2];
    DWORD got = GetModuleFileNameW(NULL, exe, MAX_PATH * 2);
    if (!got || got >= MAX_PATH * 2 - 8) fail("không biết đường dẫn chương trình");
    UINT n = GetWindowsDirectoryW(root, MAX_PATH);
    if (!n || n > MAX_PATH - 20) fail("thiếu thư mục Windows");
    lstrcatW(root, L"\\mono\\mono-2.0");
    SetDllDirectoryW(join(path, root, L"\\bin"));
    lstrcatW(path, L"\\" MONO_DLL);
    HMODULE mono = LoadLibraryExW(path, NULL, LOAD_WITH_ALTERED_SEARCH_PATH);
    if (!mono) fail("không nạp được libmono");
#define BIND(name) { union { FARPROC p; __typeof__(name) f; } u = { GetProcAddress(mono, #name) }; if (!u.p) fail("libmono thiếu " #name); name = u.f; }
    BIND(mono_set_dirs) BIND(mono_config_parse) BIND(mono_jit_init_version) BIND(mono_domain_set_config)
    BIND(mono_domain_assembly_open) BIND(mono_jit_exec) BIND(mono_environment_exitcode_get) BIND(mono_jit_cleanup)

    char *lib = utf8(join(path, root, L"\\lib"));
    mono_set_dirs(lib, utf8(join(path, root, L"\\etc")));
    mono_config_parse(NULL);
    MonoDomain *domain = mono_jit_init_version("vigil", "v4.0.30319");
    if (!domain) fail("Mono không khởi động được");

    char *file = utf8(exe), *dir = utf8(exe);
    char *cut = NULL;
    for (char *p = dir; *p; p++) if (*p == '\\') cut = p;
    if (cut) cut[1] = 0;
    mono_domain_set_config(domain, dir, utf8(join(path, exe, L".config")));

    MonoAssembly *assembly = mono_domain_assembly_open(domain, file);
    if (!assembly) fail("không mở được assembly");
    int argc = 0;
    wchar_t **wargv = CommandLineToArgvW(GetCommandLineW(), &argc);
    char **argv = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)(argc + 2) * sizeof(char *));
    if (!wargv || !argv) fail("hết bộ nhớ");
    argv[0] = file; // Mono muốn đường dẫn đầy đủ của chương trình
    for (int i = 1; i < argc; i++) argv[i] = utf8(wargv[i]);
    int code = mono_jit_exec(domain, assembly, argc > 0 ? argc : 1, argv);
    mono_jit_cleanup(domain); // đợi các luồng nổi, chạy finalizer
    if (!code) code = mono_environment_exitcode_get();
    ExitProcess((UINT)code);
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD why, LPVOID r) { (void)h; (void)why; (void)r; return TRUE; }
