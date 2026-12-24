// Đo lớp tối ưu RAM. Không tham số: tự kiểm các hàm bộ nhớ (mã thoát là số phép hỏng).
//   ram.exe a [MB cấp] [MB nóng] [giây]   phần nóng theo khung 16 ms, phần còn lại để nguội
//   ram.exe b    cấp và thả nhiều cỡ rồi để yên      ram.exe c [MB]   nạp tệp lớn      ram.exe d   64 luồng ngủ
//   ram.exe e [MB]   xin dần tới khi máy báo thiếu RAM (chỉ chạy trong nhóm có giới hạn)
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <psapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int total, bad;
static void check(int ok, const char *name, int line) { DWORD e = GetLastError(); total++; if (ok) printf("ok  %s\n", name); else { bad++; printf("SAI %s (dòng %d, LastError %lu)\n", name, line, e); } }
#define T(name, cond) check(!!(cond), name, __LINE__)
#define MB (1ull << 20)

static PROCESS_MEMORY_COUNTERS_EX pm(void) { PROCESS_MEMORY_COUNTERS_EX p; memset(&p, 0, sizeof p); K32GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&p, sizeof p); return p; }
static double rss(void) { return (double)pm().WorkingSetSize / MB; }
static double own(void) { return (double)pm().PrivateUsage / MB; }
static double now(void) { static LARGE_INTEGER f; LARGE_INTEGER t; if (!f.QuadPart) QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t); return (double)t.QuadPart * 1000 / (double)f.QuadPart; }
static ULONGLONG rnd(void) { static ULONGLONG s = 88172645463325252ull; s ^= s << 13; s ^= s >> 7; return s ^= s << 17; }

typedef DWORD (WINAPI *Offer)(PVOID, SIZE_T, DWORD); typedef DWORD (WINAPI *Take)(PVOID, SIZE_T);

static void self_test(void) {
    HMODULE k = GetModuleHandleA("kernel32"); Offer offer = (Offer)(void *)GetProcAddress(k, "OfferVirtualMemory"); Take reclaim = (Take)(void *)GetProcAddress(k, "ReclaimVirtualMemory"), discard = (Take)(void *)GetProcAddress(k, "DiscardVirtualMemory");
    double r0 = rss(); SIZE_T n = 512 * MB;
    char *p = VirtualAlloc(NULL, n, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    T("VirtualAlloc 512 MB", p); T("cam kết mà chưa đụng thì không tốn RAM", rss() - r0 < 16);
    for (SIZE_T i = 0; i < n; i += 4096) p[i] = (char)(i >> 12 | 1);
    T("đụng hết thì tốn đủ", rss() - r0 > 480);
    T("MEM_DECOMMIT một nửa", VirtualFree(p, n / 2, MEM_DECOMMIT)); T("trả ngay nửa ấy", rss() - r0 < 300);
    T("nửa kia còn nguyên", p[n / 2] == 1 && p[n - 4096] == (char)((n - 4096) >> 12 | 1));
    T("cam kết lại", VirtualAlloc(p, n / 2, MEM_COMMIT, PAGE_READWRITE) == p); { int z = 0; for (SIZE_T i = 0; i < n / 2; i += 4096) z |= p[i]; T("cấp lại là 0", !z); }
    T("MEM_RELEASE", VirtualFree(p, 0, MEM_RELEASE)); T("trả hết", rss() - r0 < 32);

    p = VirtualAlloc(NULL, 64 * MB, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); memset(p, 7, 64 * MB);
    T("DiscardVirtualMemory", discard && discard(p, 32 * MB) == 0); T("ghi lại sau khi bỏ", (p[5] = 9) == 9 && p[32 * MB] == 7);
    memset(p, 7, 64 * MB);
    T("địa chỉ lệch trang bị từ chối", discard(p + 1, 4096) == ERROR_INVALID_PARAMETER && offer(p, 100, 1) == ERROR_INVALID_PARAMETER && offer(p, 4096, 9) == ERROR_INVALID_PARAMETER);
    T("OfferVirtualMemory", offer(p, 16 * MB, 1) == 0); { DWORD e = reclaim(p, 16 * MB); T("ReclaimVirtualMemory còn hay mất đều báo đúng", e == 0 ? p[0] == 7 && p[16 * MB - 1] == 7 : e == ERROR_BUSY); }
    memset(p, 5, 64 * MB);
    T("MEM_RESET", VirtualAlloc(p, 16 * MB, MEM_RESET, PAGE_READWRITE) == p);
    { char *q = VirtualAlloc(p, 16 * MB, MEM_RESET_UNDO, PAGE_READWRITE); int same = 1; for (SIZE_T i = 0; i < 16 * MB; i += 511) same &= p[i] == 5; T("MEM_RESET_UNDO báo xong thì dữ liệu còn nguyên", !q || same); }
    T("MEM_RESET rồi ghi đè", VirtualAlloc(p, 16 * MB, MEM_RESET, PAGE_READWRITE) == p); memset(p, 6, 16 * MB); Sleep(50);
    { int same = 1; for (SIZE_T i = 0; i < 16 * MB; i += 511) same &= p[i] == 6; T("dữ liệu ghi sau MEM_RESET không mất", same); }
    T("ngoài vùng ghi vẫn nguyên", p[16 * MB] == 5 && p[64 * MB - 1] == 5);
    DWORD old; VirtualProtect(p, 64 * MB, PAGE_NOACCESS, &old); VirtualProtect(p, 64 * MB, PAGE_READWRITE, &old); T("PAGE_NOACCESS rồi mở lại: còn nguyên", p[0] == 6 && p[64 * MB - 1] == 5);
    T("SetProcessWorkingSetSize(-1, -1)", SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1)); T("K32EmptyWorkingSet", K32EmptyWorkingSet(GetCurrentProcess())); T("dữ liệu còn nguyên", p[0] == 6 && p[64 * MB - 1] == 5);
    PSAPI_WORKING_SET_EX_INFORMATION w[2]; w[0].VirtualAddress = p; VirtualFree(p, 4096 * 32, MEM_DECOMMIT); VirtualAlloc(p, 4096 * 32, MEM_COMMIT, PAGE_READWRITE); w[1].VirtualAddress = p + 32 * MB; p[32 * MB] = 1;
    T("QueryWorkingSetEx", K32QueryWorkingSetEx(GetCurrentProcess(), w, sizeof w) && !w[0].VirtualAttributes.Valid && w[1].VirtualAttributes.Valid);
    VirtualFree(p, 0, MEM_RELEASE);

    HANDLE h = GetProcessHeap(); char *b[40]; int same = 1; r0 = rss();
    for (int i = 0; i < 40; i++) { SIZE_T z = (i + 1) * 300000; b[i] = HeapAlloc(h, i & 1 ? HEAP_ZERO_MEMORY : 0, z); if (i & 1) for (SIZE_T j = 0; j < z; j += 997) same &= !b[i][j]; memset(b[i], i, z); }
    T("HeapAlloc lớn, HEAP_ZERO_MEMORY", same);
    for (int i = 0; i < 40; i++) { SIZE_T z = (i + 1) * 300000, y = i % 3 ? z * 2 : z / 5; b[i] = HeapReAlloc(h, i & 1 ? HEAP_ZERO_MEMORY : 0, b[i], y); for (SIZE_T j = 0; j < y; j += 491) same &= b[i][j] == (j < z ? i : i & 1 ? 0 : b[i][j]); same &= HeapSize(h, 0, b[i]) == y; }
    T("HeapReAlloc lớn, giữ nội dung và phần thêm là 0", same);
    for (int i = 0; i < 40; i++) same &= HeapFree(h, 0, b[i]);
    T("HeapFree lớn", same);
    static char *s[60000]; for (int r = 0; r < 3; r++) { for (int i = 0; i < 60000; i++) { s[i] = HeapAlloc(h, 0, 16 + i % 900); s[i][0] = (char)i; } for (int i = 0; i < 60000; i++) if (r < 2 || i % 100) { same &= s[i][0] == (char)i; HeapFree(h, 0, s[i]); } HeapCompact(h, 0); }
    for (int i = 0; i < 60000; i += 100) same &= s[i][0] == (char)i && HeapSize(h, 0, s[i]) == (SIZE_T)(16 + i % 900);
    T("nhiều khối nhỏ, HeapCompact giữa chừng", same && HeapValidate(h, 0, NULL)); for (int i = 0; i < 60000; i += 100) HeapFree(h, 0, s[i]);
    HANDLE hh = HeapCreate(0, 0, 0); for (int i = 0; i < 60000; i++) { s[i] = HeapAlloc(hh, 0, 100 + i % 3000); memset(s[i], i, 100); } for (int i = 0; i < 60000; i++) if (i % 7) HeapFree(hh, 0, s[i]); HeapCompact(hh, 0); for (int i = 0; i < 60000; i += 7) same &= s[i][99] == (char)i; T("heap riêng", same && HeapDestroy(hh));

    MEMORYSTATUSEX m = { .dwLength = sizeof m }; T("GlobalMemoryStatusEx", GlobalMemoryStatusEx(&m) && m.ullTotalPhys > 256 * MB && m.ullAvailPhys <= m.ullTotalPhys && m.dwMemoryLoad <= 100 && m.ullTotalPageFile >= m.ullTotalPhys && m.ullAvailPageFile <= m.ullTotalPageFile);
    PERFORMANCE_INFORMATION pi; T("GetPerformanceInfo", K32GetPerformanceInfo(&pi, sizeof pi) && pi.PageSize == 4096 && pi.PhysicalTotal * 4096 == m.ullTotalPhys && pi.CommitTotal <= pi.CommitLimit && pi.ThreadCount >= 1);
    HANDLE lo = CreateMemoryResourceNotification(LowMemoryResourceNotification), hi = CreateMemoryResourceNotification(HighMemoryResourceNotification); BOOL a = 9, c = 9;
    T("CreateMemoryResourceNotification", lo && hi && QueryMemoryResourceNotification(lo, &a) && QueryMemoryResourceNotification(hi, &c) && !(a && c)); T("chờ trên hai sự kiện khớp với hỏi thẳng", (WaitForSingleObject(lo, 0) == WAIT_OBJECT_0) == a && (WaitForSingleObject(hi, 0) == WAIT_OBJECT_0) == c); CloseHandle(lo); CloseHandle(hi);
    FILETIME i1, k1, u1, i2, k2, u2; GetSystemTimes(&i1, &k1, &u1); double t = now(); while (now() - t < 60) { } GetSystemTimes(&i2, &k2, &u2); T("GetSystemTimes tăng", CompareFileTime(&u2, &u1) >= 0 && CompareFileTime(&k2, &k1) >= 0 && (CompareFileTime(&u2, &u1) > 0 || CompareFileTime(&k2, &k1) > 0));
}

static void hot_cold(int all_mb, int hot_mb, int secs) { // nóng nằm rải trong khối lớn theo ô 4 MB, như dữ liệu thật; mỗi khung còn cấp và thả vài MB
    SIZE_T n = all_mb * MB, cells = n / (4 * MB), hot = hot_mb / 4; char *p = VirtualAlloc(NULL, n, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); SIZE_T *at = malloc(hot * sizeof *at);
    for (SIZE_T i = 0; i < n; i += 64) *(ULONGLONG *)(p + i) = i % 256 ? i * 0x9E3779B97F4A7C15ull : rnd(); // nén được vừa phải, như dữ liệu game
    char *mark = calloc(cells, 1); for (SIZE_T i = 0; i < hot; i++) { do at[i] = (SIZE_T)(rnd() % cells); while (mark[at[i]]); mark[at[i]] = 1; }
    printf("nạp xong: RSS %.0f MB, riêng %.0f MB\n", rss(), own()); fflush(stdout);
    double start = now(), sum = 0, worst = 0, sum2 = 0, worst2 = 0; int frames = 0, f2 = 0, late = 0, bn = 0; double bs = 0, bw = 0; DWORD pf = 0; ULONGLONG x = 0; static double ms[100000];
    while (now() - start < secs * 1000.0) {
        double t = now();
        for (SIZE_T i = 0; i < hot; i++) { char *c = p + at[i] * 4 * MB; for (SIZE_T j = 0; j < 4 * MB; j += 4096) x += (ULONGLONG)(c[j + 128]++); }
        char *tmp = VirtualAlloc(NULL, 8 * MB, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); for (SIZE_T j = 0; j < 8 * MB; j += 4096) tmp[j] = 1; VirtualFree(tmp, 0, MEM_RELEASE); // luồng dữ liệu mỗi khung
        if (frames % 6 == 0) { char *add = VirtualAlloc(NULL, MB, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); memset(add, 3, MB); } // game cứ phình dần 10 MB mỗi giây
        if (frames % 120 == 119) { double b = now(); char *g = VirtualAlloc(NULL, 96 * MB, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); for (SIZE_T j = 0; j < 96 * MB; j += 4096) g[j] = 1; b = now() - b; VirtualFree(g, 0, MEM_RELEASE); if (now() - start > secs * 500.0) { bs += b; bn++; if (b > bw) bw = b; } Sleep(1); frames++; continue; } // hai giây một lần xin dồn 96 MB như khi nạp cảnh mới, đo riêng
        double d = now() - t; sum += d; if (d > worst) worst = d;
        if (now() - start > secs * 500.0) { if (!f2) pf = pm().PageFaultCount; sum2 += d; if (d > worst2) worst2 = d; ms[f2++] = d; late += d > 16; }
        frames++; if (d < 16) Sleep((DWORD)(16 - d));
    }
    for (int i = 1; i < f2; i++) { double v = ms[i]; int j = i; for (; j && ms[j - 1] > v; j--) ms[j] = ms[j - 1]; ms[j] = v; }
    printf("A: %d khung, việc trung bình %.2f ms, chậm nhất %.1f ms; nửa sau: %.2f ms, 1%% chậm nhất từ %.2f ms, chậm nhất %.1f ms, %d khung quá 16 ms; xin dồn 96 MB: trung bình %.1f ms, chậm nhất %.1f ms; %lu lỗi trang mỗi khung; RSS %.0f MB, riêng %.0f MB (%llu)\n",
           frames, sum / frames, worst, sum2 / f2, ms[f2 * 99 / 100], worst2, late, bs / (bn ? bn : 1), bw, (pm().PageFaultCount - pf) / (DWORD)f2, rss(), own(), x & 1);
}
static void churn(void) {
    HANDLE h = GetProcessHeap(); static void *p[200000]; double r0 = rss(), t = now();
    for (int i = 0; i < 200000; i++) { SIZE_T z = 24 + rnd() % 2000; p[i] = HeapAlloc(h, 0, z); memset(p[i], 1, z); }
    void *big[40]; for (int i = 0; i < 40; i++) { SIZE_T z = 2 * MB + rnd() % (6 * MB); big[i] = HeapAlloc(h, 0, z); memset(big[i], 1, z); }
    double top = rss(); for (int i = 0; i < 200000; i++) if (i % 2000) HeapFree(h, 0, p[i]); for (int i = 0; i < 40; i++) HeapFree(h, 0, big[i]);
    double t1 = now() - t, r1 = rss(); t = now(); for (int i = 0; i < 2000; i++) { char *q = HeapAlloc(h, 0, 3 * MB); for (SIZE_T j = 0; j < 3 * MB; j += 4096) q[j] = 1; HeapFree(h, 0, q); }
    double t2 = (now() - t) / 2000; Sleep(9000);
    printf("B: trước %.0f MB, đỉnh %.0f MB, vừa thả xong %.0f MB, để yên 9 giây %.0f MB; cấp rồi thả hết %.0f ms, vòng cấp 3 MB đụng hết rồi thả %.3f ms\n", r0, top, r1, rss(), t1, t2);
}
static void load(int mb) {
    char dir[MAX_PATH], path[MAX_PATH + 20]; GetModuleFileNameA(NULL, dir, MAX_PATH); *strrchr(dir, '\\') = 0; sprintf(path, "%s\\ram_tep.bin", dir); DWORD n; SIZE_T size = mb * MB;
    HANDLE f = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); ULONGLONG *w = malloc(MB); for (int i = 0; i < mb; i++) { for (SIZE_T j = 0; j < MB / 8; j++) w[j] = j % 3 ? rnd() : (ULONGLONG)i; WriteFile(f, w, MB, &n, NULL); } CloseHandle(f);
    f = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL); char *p = VirtualAlloc(NULL, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    double t = now(); BOOL ok = ReadFile(f, p, (DWORD)size, &n, NULL) && n == size; double t1 = now() - t; ULONGLONG x = 0; t = now(); for (SIZE_T i = 0; i < size; i += 4096) x += (unsigned char)p[i]; double t2 = now() - t;
    PROCESS_MEMORY_COUNTERS_EX m = pm(); printf("C: đọc %d MB: %s, %.0f ms, đi hết một lượt %.0f ms; RSS %.0f MB, trong đó phải nhờ swap mới bỏ được %.0f MB\n", mb, ok ? "đủ" : "THIẾU", t1, t2, (double)m.WorkingSetSize / MB, (double)m.PrivateUsage / MB);
    CloseHandle(f); // sau đó đổi tệp: bản đã đọc phải đứng yên
    unsigned h1 = 0, h2 = 0; for (SIZE_T i = 0; i < size; i += 512) h1 = h1 * 31 + (unsigned char)p[i];
    f = CreateFileA(path, GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL); int opened = f != INVALID_HANDLE_VALUE; memset(w, 0xEE, MB); for (int i = 0; i < mb; i += 2) { SetFilePointer(f, i << 20, NULL, FILE_BEGIN); WriteFile(f, w, MB, &n, NULL); } SetFilePointer(f, (mb / 2) << 20, NULL, FILE_BEGIN); SetEndOfFile(f); CloseHandle(f);
    for (SIZE_T i = 0; i < size; i += 512) h2 = h2 * 31 + (unsigned char)p[i];
    printf("C: ghi đè rồi cắt ngắn tệp: %s, bản trong bộ nhớ %s (%llu)\n", opened ? "mở được" : "KHÔNG mở được", h1 == h2 ? "giữ nguyên" : "BỊ ĐỔI", x & 1); DeleteFileA(path); if (h1 != h2 || !ok || !opened) bad++;
}
static HANDLE go; static volatile LONG ready;
static __attribute__((noinline)) int deep(int n) { volatile char b[4000]; memset((char *)b, n, sizeof b); return n ? deep(n - 1) + b[n] : b[0]; }
static DWORD WINAPI sleeper(LPVOID a) { HANDLE h = GetProcessHeap(); void *p[600]; for (int i = 0; i < 600; i++) { p[i] = HeapAlloc(h, 0, 1500); memset(p[i], 1, 1500); } for (int i = 0; i < 600; i++) HeapFree(h, 0, p[i]); volatile int keep = 0x1234 + (int)(INT_PTR)a; deep(100); InterlockedIncrement(&ready); WaitForSingleObject(go, INFINITE); return keep == 0x1234 + (int)(INT_PTR)a && deep(50) >= -1000000 ? 0 : 1; }
static void sleepers(void) {
    HANDLE t[64]; double r0 = rss(); go = CreateEventA(NULL, TRUE, FALSE, NULL); for (int i = 0; i < 64; i++) t[i] = CreateThread(NULL, 0, sleeper, (LPVOID)(INT_PTR)i, 0, NULL);
    while (ready < 64) Sleep(10);
    Sleep(100); double r1 = rss(); Sleep(8000); double r2 = rss(); SetEvent(go); WaitForMultipleObjects(64, t, TRUE, INFINITE); int wrong = 0; for (int i = 0; i < 64; i++) { DWORD c = 1; GetExitCodeThread(t[i], &c); wrong += c != 0; CloseHandle(t[i]); }
    printf("D: 64 luồng ngủ: trước %.1f MB, vừa ngủ %.1f MB (%.0f KB mỗi luồng), sau 8 giây %.1f MB (%.0f KB mỗi luồng), %d luồng sai khi dậy\n", r0, r1, (r1 - r0) * 16, r2, (r2 - r0) * 16, wrong); bad += wrong;
}
static void squeeze(int most) { // chạy trong nhóm có giới hạn RAM: máy cạn thì phải được báo, và phần đã nhường phải được lấy trước
    HMODULE k = GetModuleHandleA("kernel32"); Offer offer = (Offer)(void *)GetProcAddress(k, "OfferVirtualMemory"); Take reclaim = (Take)(void *)GetProcAddress(k, "ReclaimVirtualMemory");
    HANDLE lo = CreateMemoryResourceNotification(LowMemoryResourceNotification), hi = CreateMemoryResourceNotification(HighMemoryResourceNotification); MEMORYSTATUSEX m = { .dwLength = sizeof m }; GlobalMemoryStatusEx(&m);
    char *p = VirtualAlloc(NULL, 100 * MB, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE), *big = VirtualAlloc(NULL, most * MB, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); memset(p, 7, 100 * MB); DWORD e0 = offer(p, 100 * MB, 1); int calm = WaitForSingleObject(hi, 0) == WAIT_OBJECT_0, i = 0;
    for (; i < most && WaitForSingleObject(lo, 2) != WAIT_OBJECT_0; i++) memset(big + i * MB, 1, MB);
    Sleep(1500); DWORD e = reclaim(p, 100 * MB); int z = 0; for (SIZE_T j = 0; j < 100 * MB; j += 4096) z |= p[j];
    printf("E: máy có %.0f MB, lúc đầu báo còn nhiều: %d; báo thiếu sau khi xin %d MB; Offer %lu, Reclaim trả %lu (170 là đã bị lấy), vùng ấy %s\n", (double)m.ullTotalPhys / MB, calm, i, e0, e, z ? "còn dữ liệu" : "đã trống"); bad += i == most || (e == 0 && !z);
    VirtualFree(big, 0, MEM_RELEASE); double t = now(); DWORD w = WaitForSingleObject(hi, 20000); printf("E: trả lại xong, %.1f giây sau báo còn nhiều: %s\n", (now() - t) / 1000, w == WAIT_OBJECT_0 ? "có" : "KHÔNG"); bad += w != WAIT_OBJECT_0;
}
int main(int argc, char **argv) {
    char k = argc > 1 ? argv[1][0] : 0; SetConsoleOutputCP(65001);
    if (k == 'a') hot_cold(argc > 2 ? atoi(argv[2]) : 2048, argc > 3 ? atoi(argv[3]) : 200, argc > 4 ? atoi(argv[4]) : 20);
    else if (k == 'b') churn(); else if (k == 'c') load(argc > 2 ? atoi(argv[2]) : 256); else if (k == 'd') sleepers(); else if (k == 'e') squeeze(argc > 2 ? atoi(argv[2]) : 2000);
    else { self_test(); printf("%d phép thử, %d sai\n", total, bad); }
    return bad;
}
