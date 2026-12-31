// Bộ dò tương thích: chỉ in sự thật (giá trị trả về, mã lỗi, đầu ra), không tự chấm đúng sai.
// Cùng một EXE chạy trên Windows 11 thật (đáp án) rồi chạy trên Vigil Engine; score.rs so từng dòng.
//
// Quy tắc viết một bộ dò:
//  - Mỗi tệp là một chương trình, tên <khu>__<việc>.c (khu xem areas.tsv).
//  - Mỗi dòng có tên riêng trong mục của nó. Chỉ in thứ KHÔNG đổi theo máy: không in địa chỉ, giá trị handle,
//    đường dẫn đầy đủ, tên người dùng hay tên máy, giờ, số nhân, cỡ RAM, tên GPU. Muốn kiểm thì in đúng/sai (vd > 0).
//  - Không tin vào phần cứng: máy chạy đáp án không có GPU rời (WARP) và không có loa. Việc nào cần thiết bị mà
//    không mở được thì gọi P_SKIP("tên") rồi bỏ qua, đừng in giá trị.
//  - Chỉ ghi vào thư mục hiện tại hoặc %TEMP%, chỉ khoá registry HKCU\Software\VigilProbe (tự xoá), chỉ mạng 127.0.0.1.
//  - Không chờ vô hạn: mọi chỗ chờ có hạn (tối đa vài giây).
//  - Dịch được bằng MSVC x64 và x86 (cl /W3 /MT /O2), khai thư viện bằng #pragma comment(lib, "...").
#pragma once
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#define P_UNSET 0xBEEF

// tên = giá trị | mã lỗi ("-" là hàm không đặt mã lỗi)
#define P_VAL(name, expr) do { SetLastError(P_UNSET); long long r_ = (long long)(expr); DWORD e_ = GetLastError(); \
    if (e_ == P_UNSET) printf("%s = %lld | -\n", name, r_); else printf("%s = %lld | %lu\n", name, r_, (unsigned long)e_); } while (0)
// chỉ quan tâm được hay không (hàm trả handle, con trỏ, BOOL)
#define P_OK(name, expr) P_VAL(name, (expr) != 0)
// HRESULT, NTSTATUS, mã trả về kiểu lỗi: in hệ 16
#define P_HR(name, expr) do { unsigned long h_ = (unsigned long)(expr); printf("%s = 0x%08lx\n", name, h_); } while (0)
// chỉ giá trị, không mã lỗi
#define P_NUM(name, expr) printf("%s = %lld\n", name, (long long)(expr))
#define P_SKIP(name) printf("#skip %s\n", name)

static __inline void P_STR(const char *name, const char *s) { printf("%s : %s\n", name, s ? s : "(null)"); }
static __inline void P_WSTR(const char *name, const wchar_t *s) {
    printf("%s :", name);
    if (!s) printf(" (null)");
    else for (int i = 0; s[i] && i < 200; i++) if (s[i] >= 32 && s[i] < 127) printf("%c", (char)s[i]); else printf("\\u%04x", s[i]);
    printf("\n");
}
static __inline void P_HEX(const char *name, const void *p, size_t n) {
    printf("%s :", name);
    for (size_t i = 0; i < n; i++) printf(" %02x", ((const unsigned char *)p)[i]);
    printf("\n");
}

typedef struct { const char *name; void (*run)(void); } P_Section;

// --list in tên các mục; một tham số khác chạy đúng mục đó; không tham số chạy hết.
static __inline int probe_main(int argc, char **argv, const P_Section *s, int n) {
    setvbuf(stdout, NULL, _IONBF, 0); // sập giữa chừng vẫn giữ các dòng đã in
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    if (argc > 1 && !strcmp(argv[1], "--list")) { for (int i = 0; i < n; i++) printf("%s\n", s[i].name); return 0; }
    for (int i = 0; i < n; i++) {
        if (argc > 1 && strcmp(argv[1], s[i].name)) continue;
        printf("#begin %s\n", s[i].name);
        s[i].run();
        printf("#end %s\n", s[i].name);
    }
    return 0;
}
#define PROBE_MAIN(...) int main(int argc, char **argv) { static const P_Section s_[] = { __VA_ARGS__ }; return probe_main(argc, argv, s_, (int)(sizeof s_ / sizeof *s_)); }
