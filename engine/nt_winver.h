// Thông tin chung của hệ thống.
#pragma once
#define WIN_BUILD 19045
#define WIN_UBR 5011
#define WIN_STR_(v) #v
#define WIN_STR(v) WIN_STR_(v)
#define WIN_VERSION "10.0." WIN_STR(WIN_BUILD) "." WIN_STR(WIN_UBR)
typedef struct { u32 major, minor, build; } WindowsVersion;
static const WindowsVersion native_version = {10, 0, WIN_BUILD};
static inline i32 windows_bias(struct tm *local) {
    time_t now = time(NULL);
    localtime_r(&now, local);
    return -(i32)(local->tm_gmtoff / 60);
}
