// Đo lớp tối ưu RAM. Không tham số: tự kiểm các hàm bộ nhớ (mã thoát là số phép hỏng).
//   ram.exe a [MB cấp] [MB nóng] [giây]   phần nóng theo khung 16 ms, phần còn lại để nguội
//   ram.exe b    cấp và thả nhiều cỡ rồi để yên      ram.exe c [MB]   nạp tệp lớn      ram.exe d   64 luồng ngủ
//   ram.exe f [giây] [luồng]   nhiều luồng cấp, thả, đọc tệp, đổi quyền, bỏ trang lẫn lộn, mỗi khối có dấu riêng để soát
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
    { ULONGLONG kb = 0; T("RAM lắp trong máy không nhỏ hơn RAM báo cho chương trình, còn trống ít nhất vài MB", GetPhysicallyInstalledSystemMemory(&kb) && kb * 1024 >= m.ullTotalPhys && m.ullAvailPhys > 4 * MB); }
    printf("A: báo cho chương trình %.0f MB, trống %.0f MB\n", (double)m.ullTotalPhys / MB, (double)m.ullAvailPhys / MB);
    PERFORMANCE_INFORMATION pi; T("GetPerformanceInfo", K32GetPerformanceInfo(&pi, sizeof pi) && pi.PageSize == 4096 && pi.PhysicalTotal * 4096 == m.ullTotalPhys && pi.CommitTotal <= pi.CommitLimit && pi.ThreadCount >= 1);
    HANDLE lo = CreateMemoryResourceNotification(LowMemoryResourceNotification), hi = CreateMemoryResourceNotification(HighMemoryResourceNotification); BOOL a = 9, c = 9;
    T("CreateMemoryResourceNotification", lo && hi && QueryMemoryResourceNotification(lo, &a) && QueryMemoryResourceNotification(hi, &c) && !(a && c)); T("chờ trên hai sự kiện khớp với hỏi thẳng", (WaitForSingleObject(lo, 0) == WAIT_OBJECT_0) == a && (WaitForSingleObject(hi, 0) == WAIT_OBJECT_0) == c); CloseHandle(lo); CloseHandle(hi);
    FILETIME i1, k1, u1, i2, k2, u2; GetSystemTimes(&i1, &k1, &u1); double t = now(); while (now() - t < 60) { } GetSystemTimes(&i2, &k2, &u2); { ULONGLONG id = ((ULONGLONG)i2.dwHighDateTime << 32 | i2.dwLowDateTime), kr = ((ULONGLONG)k2.dwHighDateTime << 32 | k2.dwLowDateTime); T("GetSystemTimes: giờ nhân gồm cả giờ rảnh", kr >= id && id > 0); }
    { char dir[MAX_PATH], x[MAX_PATH + 20], y[MAX_PATH + 20]; GetTempPathA(MAX_PATH, dir); sprintf(x, "%sram_goc.tmp", dir); sprintf(y, "%sram_noi.tmp", dir); DeleteFileA(y); HANDLE f = CreateFileA(x, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); CloseHandle(f); // máy cấm nối cứng (Android) thì phải báo như FAT32, để bộ cài tự chuyển sang chép
      SetLastError(0); BOOL ok = CreateHardLinkA(y, x, NULL); T("CreateHardLink được, hoặc báo ổ đĩa không hỗ trợ", ok ? GetFileAttributesA(y) != INVALID_FILE_ATTRIBUTES : GetLastError() == ERROR_INVALID_FUNCTION && GetFileAttributesA(y) == INVALID_FILE_ATTRIBUTES);
      SetLastError(0); T("CreateHardLink từ tệp không có", !CreateHardLinkA(y, "C:\\khong-co-tep-nay", NULL)); DeleteFileA(x); DeleteFileA(y); }
    T("GetSystemTimes tăng", CompareFileTime(&u2, &u1) >= 0 && CompareFileTime(&k2, &k1) >= 0 && (CompareFileTime(&u2, &u1) > 0 || CompareFileTime(&k2, &k1) > 0));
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
// Mỗi luồng giữ một mớ khối, khối nào cũng mang dấu tính từ số riêng của nó; bất kỳ việc dọn nào đụng nhầm thì dấu sai ngay.
static volatile LONG over_all, wrong, turns; static char tape[MAX_PATH + 40]; static HANDLE priv;
static ULONGLONG mark(ULONGLONG id, SIZE_T i) { return (id * 0x9E3779B97F4A7C15ull) ^ (i * 0xD6E8FEB86659FD93ull); }
static void stamp(char *p, SIZE_T n, ULONGLONG id) { for (SIZE_T i = 0; i + 8 <= n; i += 512) *(ULONGLONG *)(p + i) = mark(id, i); }
static int right(char *p, SIZE_T n, ULONGLONG id) { for (SIZE_T i = 0; i + 8 <= n; i += 512) if (*(ULONGLONG *)(p + i) != mark(id, i)) return 0; return 1; }
static void miss(const char *what) { if (InterlockedIncrement(&wrong) < 10) { printf("SAI %s\n", what); fflush(stdout); } }
typedef struct { char *p; SIZE_T n; ULONGLONG id; int kind; } Item; // kind 1 heap chung, 2 heap riêng, 3 VirtualAlloc
static void drop(Item *a) { if (!a->p) return; if (!right(a->p, a->n, a->id)) miss("nội dung đổi trước khi thả"); if (a->kind == 3 ? !VirtualFree(a->p, 0, MEM_RELEASE) : !HeapFree(a->kind == 1 ? GetProcessHeap() : priv, 0, a->p)) miss("thả"); a->p = NULL; }
static DWORD WINAPI mixer(LPVOID arg) {
    ULONGLONG s = 0x1234567 + (ULONGLONG)(INT_PTR)arg * 7919, id = (ULONGLONG)(INT_PTR)arg << 40; Item it[48]; memset(it, 0, sizeof it); LONG n = 0; HMODULE k = GetModuleHandleA("kernel32"); Take discard = (Take)(void *)GetProcAddress(k, "DiscardVirtualMemory"); Offer offer = (Offer)(void *)GetProcAddress(k, "OfferVirtualMemory"); Take reclaim = (Take)(void *)GetProcAddress(k, "ReclaimVirtualMemory");
#define R() (s ^= s << 13, s ^= s >> 7, s ^= s << 17, s >> 11)
    HANDLE f = CreateFileA(tape, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    while (!over_all) {
        Item *a = &it[R() % 48]; int what = (int)(R() % 16); DWORD old, got;
        if (!a->p) { // cấp
            a->id = ++id; a->kind = 1 + (int)(R() % 3); a->n = a->kind == 3 ? (1 + R() % 32) * 65536 : R() % 8 ? 16 + R() % 6000 : 1000000 + R() % 1500000;
            a->p = a->kind == 3 ? VirtualAlloc(NULL, a->n, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE) : HeapAlloc(a->kind == 1 ? GetProcessHeap() : priv, R() % 2 ? HEAP_ZERO_MEMORY : 0, a->n);
            if (!a->p) { miss("cấp"); continue; }
            if (a->kind == 3) for (SIZE_T i = 0; i < a->n; i += 4096) if (a->p[i]) { miss("trang mới cấp khác 0"); break; }
            stamp(a->p, a->n, a->id);
        } else if (what < 5) drop(a);
        else if (what < 8) { if (!right(a->p, a->n, a->id)) miss("nội dung khối đang sống"); }
        else if (what == 8 && a->kind != 3) { SIZE_T z = a->n * 2 > 3000000 ? a->n / 2 : a->n * 2; char *q = HeapReAlloc(a->kind == 1 ? GetProcessHeap() : priv, 0, a->p, z); if (!q) miss("HeapReAlloc"); else { a->p = q; if (!right(q, z < a->n ? z : a->n, a->id)) miss("nội dung sau HeapReAlloc"); a->n = z; stamp(q, z, a->id); } }
        else if (what < 11 && a->kind == 3) { // khóa quyền một khúc rồi mở lại
            SIZE_T o = R() % (a->n / 4096) * 4096, z = 4096 + R() % ((a->n - o) / 4096) * 4096; if (!VirtualProtect(a->p + o, z, R() % 2 ? PAGE_NOACCESS : PAGE_READONLY, &old) || old != PAGE_READWRITE) miss("VirtualProtect"); if (R() % 4 == 0) Sleep(0); if (!VirtualProtect(a->p + o, z, PAGE_READWRITE, &old)) miss("mở quyền"); if (!right(a->p, a->n, a->id)) miss("nội dung sau VirtualProtect");
        } else if (what < 13 && a->kind == 3) { // bỏ rồi ghi lại; phần không bỏ phải nguyên
            SIZE_T o = R() % (a->n / 4096) * 4096, z = a->n - o; if (what == 11 ? discard(a->p + o, z) != 0 : offer(a->p + o, z, 1 + (DWORD)(R() % 4)) != 0) miss("Discard, Offer"); if (!right(a->p, o, a->id)) miss("phần không bỏ");
            if (what == 12) { DWORD e = reclaim(a->p + o, z); if (e && e != ERROR_BUSY) miss("Reclaim"); if (!e && !right(a->p, a->n, a->id)) miss("Reclaim báo còn mà mất"); }
            stamp(a->p, a->n, a->id);
        } else if (what == 13 && a->n >= 65536) { // đọc tệp đè lên rồi soát từng số
            SIZE_T z = a->n < 1048576 ? a->n : 1048576, at = R() % 1024 * 4096; SetFilePointer(f, (LONG)at, NULL, FILE_BEGIN); if (!ReadFile(f, a->p, (DWORD)z, &got, NULL) || got != z) miss("ReadFile"); else for (SIZE_T i = 0; i + 4 <= z; i += 260) if (*(DWORD *)(a->p + i) != (DWORD)((at + i) / 4 * 2654435761u)) { miss("nội dung tệp"); break; }
            stamp(a->p, a->n, a->id);
        } else if (what == 14 && R() % 64 == 0) { if (R() % 2) HeapCompact(GetProcessHeap(), 0); else SetProcessWorkingSetSize(GetCurrentProcess(), (SIZE_T)-1, (SIZE_T)-1); }
        else if (what == 15 && R() % 16 == 0) Sleep(1 + (DWORD)(R() % 20));
        n++;
    }
    for (int i = 0; i < 48; i++) drop(&it[i]);
    CloseHandle(f); InterlockedExchangeAdd(&turns, n); return 0;
}
static void mix(int secs, int many) {
    HANDLE t[64]; DWORD n; char dir[MAX_PATH]; GetTempPathA(MAX_PATH, dir); sprintf(tape, "%sram_tron.bin", dir); HANDLE f = CreateFileA(tape, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); DWORD *w = malloc(MB); for (DWORD i = 0; i < 5; i++) { for (DWORD j = 0; j < MB / 4; j++) w[j] = (i * (DWORD)(MB / 4) + j) * 2654435761u; WriteFile(f, w, (DWORD)MB, &n, NULL); } CloseHandle(f); free(w);
    priv = HeapCreate(0, 0, 0); double r0 = own(), top = 0; if (many > 64) many = 64;
    for (int round = 0; round < 2; round++) { // hai lượt y như nhau: lượt sau mà còn to hơn lượt trước là rò
        over_all = 0; for (int i = 0; i < many; i++) t[i] = CreateThread(NULL, 0, mixer, (LPVOID)(INT_PTR)(i + 1 + round * 64), 0, NULL);
        double a = now(); while (now() - a < secs * 500.0) { Sleep(100); double z = own(); if (z > top) top = z; }
        over_all = 1; WaitForMultipleObjects((DWORD)many, t, TRUE, INFINITE); for (int i = 0; i < many; i++) CloseHandle(t[i]);
        HeapCompact(priv, 0); HeapCompact(GetProcessHeap(), 0); Sleep(5000); HeapCompact(GetProcessHeap(), 0);
        printf("F: lượt %d: %ld việc, đỉnh %.0f MB, xong còn %.1f MB (lúc đầu %.1f)\n", round + 1, turns, top, own(), r0); fflush(stdout); if (own() - r0 > 40) { printf("SAI rò RAM\n"); wrong++; }
    }
    HeapDestroy(priv); DeleteFileA(tape); printf("F: %ld sai\n", wrong); bad += wrong;
}
// mem.odia: một vùng lớn bị chuyển xuống ổ liên tục trong lúc nhiều luồng vẫn đọc, ghi, bỏ, cấp lại và đọc tệp thẳng vào. Mỗi luồng giữ sổ riêng cho phần của nó.
enum { DW = 4, DPART = 48 << 20, DPAGE = 4096, DN = DPART / DPAGE };
static char *darea; static LONG dwrong, dturn; static double dend;
static DWORD WINAPI diver(LPVOID x) {
    int me = (int)(INT_PTR)x; char *base = darea + (SIZE_T)me * DPART; static DWORD book[DW][DN]; DWORD *b = book[me], seed = (DWORD)me * 7919 + 17, n = 0; HANDLE f = CreateFileA(tape, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    for (DWORD i = 0; i < DN; i++) { b[i] = i * 2654435761u | 1; for (DWORD j = 0; j < DPAGE / 4; j += 64) ((DWORD *)(base + (SIZE_T)i * DPAGE))[j] = b[i]; }
    while (now() < dend) {
        seed = seed * 1664525 + 1013904223; DWORD i = (seed >> 8) % DN, what = (seed >> 3) % 64; volatile DWORD *p = (volatile DWORD *)(base + (SIZE_T)i * DPAGE);
        for (DWORD j = 0; j < DPAGE / 4; j += 64) if (p[j] != b[i]) { if (InterlockedIncrement(&dwrong) < 5) printf("SAI luồng %d trang %lu chữ %lu: %08lx, phải là %08lx\n", me, i, j, p[j], b[i]); b[i] = p[j]; }
        if (what < 40) { b[i] = seed; for (DWORD j = 0; j < DPAGE / 4; j += 64) p[j] = seed; }
        else if (what < 42) { DWORD m = i + 40 < DN ? 40 : DN - i; VirtualFree((void *)p, (SIZE_T)m * DPAGE, MEM_DECOMMIT); if (!VirtualAlloc((void *)p, (SIZE_T)m * DPAGE, MEM_COMMIT, PAGE_READWRITE)) InterlockedIncrement(&dwrong); for (DWORD k = 0; k < m; k++) b[i + k] = 0; }
        else if (what < 46) { DWORD got = 0, at = seed % 1000; SetFilePointer(f, (LONG)(at * DPAGE), NULL, FILE_BEGIN); if (!ReadFile(f, (void *)p, DPAGE, &got, NULL) || got != DPAGE) { if (InterlockedIncrement(&dwrong) < 5) printf("SAI ReadFile %lu\n", GetLastError()); } b[i] = at * 77 + 5; }
        else if (what == 46) { DWORD old; VirtualProtect((void *)p, DPAGE, PAGE_READONLY, &old); Sleep(0); VirtualProtect((void *)p, DPAGE, PAGE_READWRITE, &old); }
        else if (what == 47) Sleep(1);
        n++;
    }
    for (DWORD i = 0; i < DN; i++) if (*(volatile DWORD *)(base + (SIZE_T)i * DPAGE) != b[i]) InterlockedIncrement(&dwrong);
    CloseHandle(f); InterlockedExchangeAdd(&dturn, (LONG)n); return 0;
}
static void dive(int secs) {
    char dir[MAX_PATH]; DWORD n; GetTempPathA(MAX_PATH, dir); sprintf(tape, "%sram_odia.bin", dir); HANDLE t[DW], f = CreateFileA(tape, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); static DWORD w[DPAGE / 4];
    for (DWORD i = 0; i < 1000; i++) { for (DWORD j = 0; j < DPAGE / 4; j++) w[j] = i * 77 + 5; WriteFile(f, w, DPAGE, &n, NULL); } CloseHandle(f);
    for (int r = 0; r < 2; r++) { darea = VirtualAlloc(NULL, (SIZE_T)DW * DPART, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE); dend = now() + secs * 500.0; for (int i = 0; i < DW; i++) t[i] = CreateThread(NULL, 0, diver, (LPVOID)(INT_PTR)i, 0, NULL); WaitForMultipleObjects(DW, t, TRUE, INFINITE); for (int i = 0; i < DW; i++) CloseHandle(t[i]); VirtualFree(darea, 0, MEM_RELEASE); }
    DeleteFileA(tape); printf("G: %ld lượt đọc ghi trên vùng đang chuyển xuống ổ, %ld sai\n", dturn, dwrong); bad += dwrong;
}
int main(int argc, char **argv) {
    char k = argc > 1 ? argv[1][0] : 0; SetConsoleOutputCP(65001);
    if (k == 'a') hot_cold(argc > 2 ? atoi(argv[2]) : 2048, argc > 3 ? atoi(argv[3]) : 200, argc > 4 ? atoi(argv[4]) : 20);
    else if (k == 'b') churn(); else if (k == 'c') load(argc > 2 ? atoi(argv[2]) : 256); else if (k == 'd') sleepers(); else if (k == 'f') mix(argc > 2 ? atoi(argv[2]) : 60, argc > 3 ? atoi(argv[3]) : 16); else if (k == 'g') dive(argc > 2 ? atoi(argv[2]) : 10); else if (k == 'e') squeeze(argc > 2 ? atoi(argv[2]) : 2000);
    else { self_test(); printf("%d phép thử, %d sai\n", total, bad); }
    return bad;
}
