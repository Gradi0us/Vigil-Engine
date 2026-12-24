// Những việc phải làm trước mọi thứ khác khi chạy trên Android. Dùng chung cho thư viện của app và bản chạy qua adb shell.
#include "screen.h"
#include <malloc.h>
#include <unistd.h>

#ifndef M_BIONIC_SET_HEAP_TAGGING_LEVEL
#define M_BIONIC_SET_HEAP_TAGGING_LEVEL (-204)
#endif

__attribute__((constructor(101))) static void bionic_first(void) {
    // Từ Android 11, malloc có thể gắn thẻ vào byte cao nhất của con trỏ. Mã Windows hay cất dữ liệu của nó vào đó, và engine coi địa chỉ là 47 bit.
    mallopt(M_BIONIC_SET_HEAP_TAGGING_LEVEL, 0); // M_HEAP_TAGGING_LEVEL_NONE; máy cũ trả 0 và không có gì để tắt
    screen_backend = &screen_headless;           // vigil_start đổi sang màn hình thật; chạy qua adb shell thì giữ nguyên
}
