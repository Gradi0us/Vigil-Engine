// Chương trình nhỏ nhất: tham số dòng lệnh và biến môi trường.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv, char **envp) {
    int n = 0;
    printf("Xin chào từ Windows x64\n");
    printf("argc = %d\n", argc);
    for (int i = 1; i < argc; i++) printf("argv[%d] = \"%s\"\n", i, argv[i]);
    const char *base = argv[0];
    for (const char *p = argv[0]; *p; p++) if (*p == '\\' || *p == '/') base = p + 1;
    printf("tên chương trình: %.5s\n", base);
    while (envp && envp[n]) n++;
    printf("có biến môi trường: %s\n", n > 0 ? "có" : "không");
    printf("PATH: %s\n", getenv("PATH") ? "có" : "không");
    printf("biến lạ: %s\n", getenv("VIGIL_KHONG_CO") ? "có" : "không");
    fflush(stdout);
    return argc > 1 ? atoi(argv[1]) : 0;
}
