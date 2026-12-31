// Ánh xạ tệp vào bộ nhớ: cỡ, quyền, chép khi ghi, đồng nhất với ReadFile, ảnh hưởng tới xoá và cắt tệp.
#include "../probe.h"
#include <stdarg.h>

// Được thì chỉ in 1; hỏng thì in kèm mã lỗi (mã còn sót sau một lần thành công không có ý nghĩa).
#define B(name, expr) do { SetLastError(P_UNSET); int r_ = !!(expr); DWORD e_ = GetLastError(); \
    if (r_) printf("%s = 1\n", name); else if (e_ == P_UNSET) printf("%s = 0 | -\n", name); else printf("%s = 0 | %lu\n", name, (unsigned long)e_); } while (0)
#define VALID(h) ((h) != INVALID_HANDLE_VALUE)
static const char *nm(const char *f, ...) { // ghép tên dòng; dùng xoay vòng tám vùng đệm
    static char b[8][160]; static int i; va_list a; char *o = b[i++ & 7];
    va_start(a, f); _vsnprintf(o, 159, f, a); va_end(a); o[159] = 0; return o;
}
static volatile LONG until_; // canh giờ: một lời gọi bị treo thì kết thúc tiến trình thay vì treo cả lượt chạy
static DWORD WINAPI guard_main(void *p) { (void)p; for (;;) { Sleep(200); if ((LONG)(GetTickCount() - (DWORD)until_) > 0) { printf("#skip rest of the section, timed out\n"); TerminateProcess(GetCurrentProcess(), 3); } } }
static void guard(int seconds) { static int on; until_ = (LONG)(GetTickCount() + seconds * 1000); if (!on) { HANDLE t = CreateThread(NULL, 0, guard_main, NULL, 0, NULL); on = 1; if (t) CloseHandle(t); } }
// Mở rồi đóng ngay: được hay không và mã lỗi (CreateFile đặt mã cả khi được)
#define OPEN(name, expr) do { SetLastError(P_UNSET); HANDLE h_ = (expr); DWORD e_ = GetLastError(); \
    printf("%s = %d | %lu\n", name, VALID(h_), (unsigned long)e_); if (VALID(h_)) CloseHandle(h_); } while (0)
static HANDLE op(const char *p, DWORD access, DWORD share, DWORD disp, DWORD flags) { return CreateFileA(p, access, share, NULL, disp, flags, NULL); }
static void put(const char *p, const char *s) { DWORD n; HANDLE h = op(p, GENERIC_WRITE, 7, CREATE_ALWAYS, 0); if (VALID(h)) { WriteFile(h, s, (DWORD)strlen(s), &n, NULL); CloseHandle(h); } }
static void slurp(const char *name, const char *p) { // nội dung tệp, tối đa 199 byte, ký tự lạ in dạng \u
    unsigned char b[200]; wchar_t w[200]; DWORD n = 0, i; HANDLE h = op(p, GENERIC_READ, 7, OPEN_EXISTING, 0);
    if (!VALID(h)) { printf("%s : (none)\n", name); return; }
    if (!ReadFile(h, b, 199, &n, NULL)) n = 0;
    for (i = 0; i < n; i++) w[i] = b[i] ? b[i] : 1; // byte 0 in thành \u0001 để không cắt chuỗi
    w[n] = 0; CloseHandle(h); P_WSTR(name, w);
}
static int exists(const char *p) { return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES; }
static void rmtree(const wchar_t *d) { // d đã có tiền tố, để xoá được cả tên lạ
    WIN32_FIND_DATAW f; size_t cap = wcslen(d) + 300; wchar_t *p = (wchar_t *)malloc(cap * 2); HANDLE h;
    if (!p) return;
    _snwprintf(p, cap, L"%s\\*", d); p[cap - 1] = 0;
    h = FindFirstFileW(p, &f);
    if (VALID(h)) {
        do {
            if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..")) continue;
            _snwprintf(p, cap, L"%s\\%s", d, f.cFileName); p[cap - 1] = 0;
            SetFileAttributesW(p, FILE_ATTRIBUTE_NORMAL);
            if ((f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) rmtree(p);
            else if (!DeleteFileW(p)) RemoveDirectoryW(p);
        } while (FindNextFileW(h, &f));
        FindClose(h);
    }
    SetFileAttributesW(d, FILE_ATTRIBUTE_NORMAL); RemoveDirectoryW(d); free(p);
}
static wchar_t work[1024];
static void enter(const char *d) { // mỗi mục làm việc trong một thư mục riêng, dọn trước và sau
    guard(60); wchar_t w[64]; MultiByteToWideChar(CP_ACP, 0, d, -1, w, 64); wcscpy(work, L"\\\\?\\"); GetFullPathNameW(w, 1000, work + 4, NULL);
    rmtree(work); CreateDirectoryA(d, NULL); if (!SetCurrentDirectoryA(d)) printf("#skip setup\n");
}
static void leave(void) { SetCurrentDirectoryA(".."); rmtree(work); }
#include <psapi.h>
#pragma comment(lib, "psapi.lib")

static void region(const char *name, void *p) { MEMORY_BASIC_INFORMATION i; if (!p || !VirtualQuery(p, &i, sizeof i)) { P_STR(name, "none"); return; } printf("%s = base %d size %llu state %lx protect %lx allocation %lx type %lx\n", name, i.AllocationBase == p, (unsigned long long)i.RegionSize, i.State, i.Protect, i.AllocationProtect, i.Type); }
static void t_create(void) {
    enter("vpf_map"); put("f", "0123456789"); put("empty", ""); HANDLE r = op("f", GENERIC_READ, 7, OPEN_EXISTING, 0), rw = op("f", GENERIC_READ | GENERIC_WRITE, 7, OPEN_EXISTING, 0), w = op("f", GENERIC_WRITE, 7, OPEN_EXISTING, 0), e = op("empty", GENERIC_READ | GENERIC_WRITE, 7, OPEN_EXISTING, 0), h;
    static const DWORD pr[] = { PAGE_READONLY, PAGE_READWRITE, PAGE_WRITECOPY, PAGE_EXECUTE_READ, PAGE_EXECUTE_READWRITE, PAGE_NOACCESS, 0, PAGE_READONLY | SEC_IMAGE, PAGE_READWRITE | SEC_RESERVE, PAGE_READWRITE | SEC_COMMIT, PAGE_READONLY | SEC_NOCACHE, PAGE_EXECUTE }; HANDLE fs[3]; fs[0] = r; fs[1] = rw; fs[2] = w;
    for (int k = 0; k < 3; k++) for (int i = 0; i < 12; i++) { B(nm("handle %d protect %lx", k, pr[i]), h = CreateFileMappingA(fs[k], NULL, pr[i], 0, 0, NULL)); if (h) CloseHandle(h); }
    B("empty file", CreateFileMappingA(e, NULL, PAGE_READWRITE, 0, 0, NULL)); B("larger than a readonly file", CreateFileMappingA(r, NULL, PAGE_READONLY, 0, 100, NULL)); P_NUM("size before", GetFileSize(rw, NULL)); B("larger than a writable file", h = CreateFileMappingA(rw, NULL, PAGE_READWRITE, 0, 5000, NULL)); P_NUM("mapping grows the file", GetFileSize(rw, NULL)); if (h) CloseHandle(h); P_NUM("size stays", GetFileSize(rw, NULL)); B("smaller than the file", h = CreateFileMappingA(rw, NULL, PAGE_READWRITE, 0, 100, NULL)); if (h) { void *v = MapViewOfFile(h, FILE_MAP_READ, 0, 0, 0); region("view of 100 bytes", v); if (v) UnmapViewOfFile(v); B("view past the section", MapViewOfFile(h, FILE_MAP_READ, 0, 0, 8192)); CloseHandle(h); }
    B("no size and no file", CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 0, NULL)); B("bad handle", CreateFileMappingA((HANDLE)(ULONG_PTR)0x7ffc, NULL, PAGE_READWRITE, 0, 100, NULL)); CreateDirectoryA("d", NULL); h = op("d", GENERIC_READ, 7, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS); B("directory", CreateFileMappingA(h, NULL, PAGE_READONLY, 0, 0, NULL)); CloseHandle(h); CloseHandle(r); CloseHandle(rw); CloseHandle(w); CloseHandle(e); leave();
}
static void t_views(void) {
    enter("vpf_view"); static char data[70000]; for (int i = 0; i < 70000; i++) data[i] = (char)('a' + i % 26); DWORD n, old; HANDLE f = op("f", GENERIC_READ | GENERIC_WRITE, 7, CREATE_ALWAYS, 0), ro, rw, wc; WriteFile(f, data, 70000, &n, NULL); ro = CreateFileMappingA(f, NULL, PAGE_READONLY, 0, 0, NULL); rw = CreateFileMappingA(f, NULL, PAGE_READWRITE, 0, 0, NULL); wc = CreateFileMappingA(f, NULL, PAGE_WRITECOPY, 0, 0, NULL); char *p, *q, b[8];
    static const DWORD ac[] = { FILE_MAP_READ, FILE_MAP_WRITE, FILE_MAP_COPY, FILE_MAP_ALL_ACCESS, FILE_MAP_READ | FILE_MAP_EXECUTE, 0, FILE_MAP_READ | FILE_MAP_COPY }; HANDLE hs[3]; hs[0] = ro; hs[1] = rw; hs[2] = wc; for (int k = 0; k < 3; k++) for (int i = 0; i < 7; i++) { void *v; B(nm("mapping %d access %lx", k, ac[i]), v = MapViewOfFile(hs[k], ac[i], 0, 0, 0)); if (v) { region(nm("mapping %d access %lx region", k, ac[i]), v); UnmapViewOfFile(v); } }
    B("offset 65536", p = (char *)MapViewOfFile(ro, FILE_MAP_READ, 0, 65536, 0)); if (p) { P_NUM("byte there", p[0] == data[65536]); P_NUM("last byte", p[70000 - 65536 - 1] == data[69999]); P_NUM("rest of the page is zero", p[70000 - 65536] == 0 && p[8191] == 0); UnmapViewOfFile(p); } B("offset 4096", MapViewOfFile(ro, FILE_MAP_READ, 0, 4096, 0)); B("offset past the end", MapViewOfFile(ro, FILE_MAP_READ, 0, 131072, 0)); B("size past the end", MapViewOfFile(ro, FILE_MAP_READ, 0, 65536, 65536)); B("size ends in the last page", p = (char *)MapViewOfFile(ro, FILE_MAP_READ, 0, 65536, 70000 - 65536)); if (p) UnmapViewOfFile(p);
    p = (char *)MapViewOfFile(rw, FILE_MAP_ALL_ACCESS, 0, 0, 0); q = (char *)MapViewOfFile(wc, FILE_MAP_COPY, 0, 0, 0); if (p && q) { p[0] = '1'; P_NUM("shared view seen by copy view", q[0] == '1'); q[1] = '2'; P_NUM("copy view stays private", p[1] == 'b'); p[1] = '3'; P_NUM("copy page no longer follows", q[1] == '2'); region("copy view after a write", q); region("copy view next page", q + 4096); SetFilePointer(f, 0, NULL, FILE_BEGIN); ReadFile(f, b, 2, &n, NULL); P_HEX("ReadFile sees the view", b, 2); SetFilePointer(f, 4, NULL, FILE_BEGIN); WriteFile(f, "ZZ", 2, &n, NULL); P_NUM("view sees WriteFile", p[4] == 'Z'); B("FlushViewOfFile", FlushViewOfFile(p, 0)); B("FlushViewOfFile part", FlushViewOfFile(p + 10, 5)); B("FlushViewOfFile bad address", FlushViewOfFile((void *)(ULONG_PTR)0x10000, 0)); B("VirtualProtect view readonly", VirtualProtect(p, 4096, PAGE_READONLY, &old)); P_HR("old protection", old); B("VirtualProtect view back", VirtualProtect(p, 4096, PAGE_READWRITE, &old)); B("VirtualFree a view", VirtualFree(p, 0, MEM_RELEASE)); }
    SetFilePointer(f, 100, NULL, FILE_BEGIN); B("shrink while mapped", SetEndOfFile(f)); SetFilePointer(f, 80000, NULL, FILE_BEGIN); B("grow while mapped", SetEndOfFile(f)); OPEN("create_always while mapped", op("f", GENERIC_WRITE, 7, CREATE_ALWAYS, 0)); B("unmap from the middle", UnmapViewOfFile(p + 5000)); B("unmap twice", UnmapViewOfFile(p)); if (q) UnmapViewOfFile(q); p = (char *)MapViewOfFile(ro, FILE_MAP_READ, 0, 0, 0); B("MapViewOfFileEx at a taken address", MapViewOfFileEx(ro, FILE_MAP_READ, 0, 0, 0, p)); B("MapViewOfFileEx odd address", MapViewOfFileEx(ro, FILE_MAP_READ, 0, 0, 0, (void *)(ULONG_PTR)0x12345678)); UnmapViewOfFile(p); B("MapViewOfFileEx at the freed address", q = (char *)MapViewOfFileEx(ro, FILE_MAP_READ, 0, 0, 0, p)); P_NUM("same address", q == p); 
    CloseHandle(ro); CloseHandle(rw); CloseHandle(wc); CloseHandle(f); P_NUM("view outlives every handle", q && q[4] == 'Z'); char mp[600]; B("GetMappedFileName", q && GetMappedFileNameA(GetCurrentProcess(), q, mp, 600)); P_NUM("mapped name", strlen(mp) > 2 && !strncmp(mp, "\\Device\\", 8) && !strcmp(mp + strlen(mp) - 2, "\\f")); if (q) UnmapViewOfFile(q); B("map a null handle", MapViewOfFile(NULL, FILE_MAP_READ, 0, 0, 0)); leave();
}
static void t_named_and_image(void) {
    enter("vpf_name"); put("f", "shared file"); HANDLE f = op("f", GENERIC_READ | GENERIC_WRITE, 7, OPEN_EXISTING, 0), a, b; SetLastError(P_UNSET); a = CreateFileMappingA(f, NULL, PAGE_READWRITE, 0, 0, "VigilProbeMap"); P_VAL("named file mapping", a != NULL); SetLastError(P_UNSET); b = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 5, "VigilProbeMap"); P_NUM("second creator", GetLastError()); char *p = b ? (char *)MapViewOfFile(b, FILE_MAP_READ, 0, 0, 0) : NULL; P_NUM("second creator sees the file", p && !memcmp(p, "shared", 6)); if (p) UnmapViewOfFile(p); if (b) CloseHandle(b);
    B("open for read", b = OpenFileMappingA(FILE_MAP_READ, FALSE, "Local\\VigilProbeMap")); B("write view through a read handle", MapViewOfFile(b, FILE_MAP_WRITE, 0, 0, 0)); if (b) CloseHandle(b); B("open in another case", OpenFileMappingA(FILE_MAP_READ, FALSE, "vigilprobemap")); CloseHandle(a); B("open after closing", OpenFileMappingA(FILE_MAP_READ, FALSE, "VigilProbeMap")); CloseHandle(f);
    a = CreateFileMappingA(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE | SEC_RESERVE, 0, 0x100000, NULL); p = (char *)MapViewOfFile(a, FILE_MAP_ALL_ACCESS, 0, 0, 0); region("reserved section", p); if (p) { B("commit two pages", VirtualAlloc(p + 4096, 8192, MEM_COMMIT, PAGE_READWRITE)); region("before the committed pages", p); char *q = (char *)MapViewOfFile(a, FILE_MAP_ALL_ACCESS, 0, 0, 0); p[5000] = 7; P_NUM("commit is seen by both views", q && q[5000] == 7); if (q) UnmapViewOfFile(q); UnmapViewOfFile(p); } CloseHandle(a);
    char exe[MAX_PATH]; GetModuleFileNameA(NULL, exe, MAX_PATH); f = op(exe, GENERIC_READ, 7, OPEN_EXISTING, 0); B("SEC_IMAGE", a = CreateFileMappingA(f, NULL, PAGE_READONLY | SEC_IMAGE, 0, 0, NULL)); if (a) { p = (char *)MapViewOfFile(a, FILE_MAP_READ, 0, 0, 0); B("image view", p); if (p) { MEMORY_BASIC_INFORMATION i; VirtualQuery(p, &i, sizeof i); P_HR("image type", i.Type); IMAGE_NT_HEADERS *nh = (IMAGE_NT_HEADERS *)(p + ((IMAGE_DOS_HEADER *)p)->e_lfanew); P_HR("signature at the virtual layout", nh->Signature); IMAGE_SECTION_HEADER *s = IMAGE_FIRST_SECTION(nh); P_NUM("sections are spread", p[s->VirtualAddress] == *((char *)GetModuleHandleA(NULL) + s->VirtualAddress)); UnmapViewOfFile(p); } CloseHandle(a); } B("SEC_IMAGE_NO_EXECUTE", a = CreateFileMappingA(f, NULL, PAGE_READONLY | 0x11000000, 0, 0, NULL)); if (a) CloseHandle(a); CloseHandle(f); leave();
}
PROBE_MAIN({ "create", t_create }, { "views", t_views }, { "named_and_image", t_named_and_image })
