// Đo heap và tệp từ phía chương trình Windows. Dùng để so công tắc mem.heap, io.thumuc, io.doctruoc lúc tắt và bật.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
static double now(void) { LARGE_INTEGER f, t; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&t); return (double)t.QuadPart / (double)f.QuadPart; }
static HANDLE heap; static int rounds = 200000;
static DWORD WINAPI churn(void *a) {
    void *v[256] = { 0 }; unsigned s = 77 + (unsigned)(size_t)a;
    for (int i = 0; i < rounds; i++) { s ^= s << 13; s ^= s >> 17; s ^= s << 5; unsigned k = s & 255; if (v[k]) HeapFree(heap, 0, v[k]); v[k] = HeapAlloc(heap, 0, 16 + (s >> 8 & 1023)); }
    for (int i = 0; i < 256; i++) if (v[i]) HeapFree(heap, 0, v[i]);
    return 0;
}
int main(int argc, char **argv) {
    if (argc > 1) rounds = atoi(argv[1]);
    for (int own = 0; own < 2; own++) {
        heap = own ? HeapCreate(0, 0, 0) : GetProcessHeap();
        for (int t = 1; t <= 8; t = t == 1 ? 4 : t * 2) {
            HANDLE h[8]; double a = now();
            for (int i = 0; i < t; i++) h[i] = CreateThread(0, 0, churn, (void *)(size_t)i, 0, 0);
            WaitForMultipleObjects(t, h, TRUE, INFINITE);
            printf("%s, %d luong: %.2f trieu luot cap va tha moi giay\n", own ? "heap rieng" : "heap chinh", t, rounds * (double)t / (now() - a) / 1e6);
        }
    }
    char p[MAX_PATH]; CreateDirectoryA("C:\\do_he", 0); CreateDirectoryA("C:\\do_he\\Data", 0);
    if (GetFileAttributesA("C:\\do_he\\Data\\File_4999.Bin") == INVALID_FILE_ATTRIBUTES)
        for (int i = 0; i < 5000; i++) { sprintf(p, "C:\\do_he\\Data\\File_%04d.Bin", i); CloseHandle(CreateFileA(p, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, 0, 0)); }
    Sleep(50);
    static const char *const how[3] = { "C:\\do_he\\Data\\File_%04d.Bin", "c:\\DO_HE\\DATA\\FILE_%04d.BIN", "C:\\do_he\\data\\khong_co_%04d.x" };
    static const char *const name[3] = { "dung ten", "sai hoa thuong", "khong co tep" };
    int n = argc > 2 ? atoi(argv[2]) : 2000;
    for (int k = 0; k < 3; k++) {
        double a = now(); int ok = 0;
        for (int i = 0; i < n; i++) { sprintf(p, how[k], i * 7 % 5000); HANDLE h = CreateFileA(p, GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0); if (h != INVALID_HANDLE_VALUE) { ok++; CloseHandle(h); } }
        printf("mo tep, %s: %.0f lan moi giay (%d mo duoc)\n", name[k], n / (now() - a), ok);
        a = now(); WIN32_FIND_DATAA d; ok = 0;
        for (int i = 0; i < n; i++) { sprintf(p, how[k], i * 7 % 5000); HANDLE h = FindFirstFileA(p, &d); if (h != INVALID_HANDLE_VALUE) { ok++; FindClose(h); } }
        printf("FindFirstFile, %s: %.0f lan moi giay (%d thay)\n", name[k], n / (now() - a), ok);
    }
    if (argc > 3) { // đọc tuần tự một tệp lớn: đường dẫn, cỡ mỗi lần đọc
        DWORD step = argc > 4 ? atoi(argv[4]) : 65536, got; char *b = malloc(step); double a = now(), mb = 0; unsigned sum = 0;
        HANDLE h = CreateFileA(argv[3], GENERIC_READ, FILE_SHARE_READ, 0, OPEN_EXISTING, 0, 0);
        while (ReadFile(h, b, step, &got, 0) && got) { mb += got / 1048576.0; sum += b[0] + b[got - 1]; }
        printf("doc tuan tu %.0f MB: %.0f MB moi giay (%u)\n", mb, mb / (now() - a), sum);
    }
    return 0;
}
