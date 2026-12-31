// Thông tin chung của hệ thống.
#pragma once
// Windows 11 25H2. Bản này là 24H2 bật thêm tính năng: số bản dựng là 26200 nhưng tệp hệ thống vẫn mang 26100.
#define WIN_BUILD 26200
#define WIN_FILE_BUILD 26100
#define WIN_UBR 7019
#define WIN_DISPLAY "25H2"
#define WIN_STR_(v) #v
#define WIN_STR(v) WIN_STR_(v)
#define WIN_FILE_VERSION "10.0." WIN_STR(WIN_FILE_BUILD) "." WIN_STR(WIN_UBR)
typedef struct { u32 major, minor, build; } WindowsVersion;
static const WindowsVersion native_version = {10, 0, WIN_BUILD};
__attribute__((unused)) static inline i32 windows_bias(struct tm *local) {
    time_t now = time(NULL);
    localtime_r(&now, local);
    return -(i32)(local->tm_gmtoff / 60);
}
