// Mở chính mình bằng đường dẫn toàn chữ thường rồi toàn chữ hoa. run.sh đặt nó dưới một thư mục đi qua được mà không liệt kê được.
#include <windows.h>
#include <stdio.h>
int main(void) {
    char p[MAX_PATH], *q; int bad = 0; GetModuleFileNameA(NULL, p, sizeof p);
    q = strchr(p + 3, '\\'); // chừa thư mục đầu: qemu đổi "/" sang gốc riêng của nó nên liệt kê ra thiếu
    for (int i = 0; i < 4; i++) {
        if (i & 1) CharUpperA(q); else CharLowerA(q);
        HANDLE h = CreateFileA(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (h == INVALID_HANDLE_VALUE) { bad++; printf("lỗi %lu: %s\n", GetLastError(), p); } else CloseHandle(h);
    }
    char *s = strrchr(p, '\\'); strcpy(s + 1, "khong_co.txt"); // thư mục có mà tệp không có: phải là 2, không phải 3
    if (CreateFileA(p, GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL) != INVALID_HANDLE_VALUE || GetLastError() != ERROR_FILE_NOT_FOUND) { bad++; printf("lỗi %lu ở tệp không có\n", GetLastError()); }
    printf("sai: %d\n", bad); return bad;
}
