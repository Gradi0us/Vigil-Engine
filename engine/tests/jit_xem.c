// Dịch các khối chọn trước của một EXE x64 rồi in mã ARM64, để soi chất lượng mã dịch cạnh hồ sơ đo. Không chạy mã của EXE.
//   jit_xem <tệp.exe> <tệp địa chỉ, mỗi dòng một RIP hex> : in "B rip số_từ" rồi các từ hex
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../nt.h"
#include "../toi_uu.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>
bool use_jit = true, tso, trace_api;
_Atomic u64 blocks_made, insns_made, host_bytes;
char vg_root[1024];
void native_call(Cpu *c, u32 k) { (void)k; c->stop = 1; }
const char *native_info(u32 k, void **fn);
const char *native_info(u32 k, void **fn) { (void)k; (void)fn; return NULL; }
_Noreturn void die(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); printf("\n"); _exit(3); }
extern u32 jit_hot_words;
void *jit_block(u64 rip);
static Module image;
static u8 *base;
Module *module_at(u64 a) { return a - image.base < image.size ? &image : NULL; }
static u32 at32(u64 o) { u32 v; memcpy(&v, base + o, 4); return v; }
void *pe_dir(Module *m, int k, u32 *n) {
    (void)m;
    u64 d = at32(60) + 24 + 112 + 8 * (u64)k;
    *n = at32(d + 4);
    return *n ? base + at32(d) : NULL;
}
int main(int argc, char **argv) {
    FILE *f = argc > 2 ? fopen(argv[1], "rb") : NULL, *list = argc > 2 ? fopen(argv[2], "r") : NULL;
    if (!f || !list) die("jit_xem <exe> <danh sách RIP>");
    static u8 head[4096];
    if (fread(head, 1, sizeof head, f) != sizeof head) die("tệp ngắn");
    u32 pe; memcpy(&pe, head + 60, 4);
    if (pe > 2048) die("đầu PE lạ");
    u16 count, opt; memcpy(&count, head + pe + 6, 2); memcpy(&opt, head + pe + 20, 2);
    u64 want; u32 size; memcpy(&want, head + pe + 48, 8); memcpy(&size, head + pe + 80, 4);
    base = mmap((void *)want, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
    if (base == MAP_FAILED) die("không đặt được EXE");
    image.base = want; image.size = size;
    memcpy(base, head, sizeof head);
    for (u32 i = 0; i < count; i++) {
        u32 s[4]; u32 at = pe + 24 + opt + 40 * i + 8;
        if (at + 16 > sizeof head) break;
        memcpy(s, head + at, 16); // cỡ ảo, địa chỉ, cỡ tệp, chỗ trong tệp
        u32 n = s[2] < size - s[1] ? s[2] : size - s[1];
        if (fseek(f, s[3], SEEK_SET) || fread(base + s[1], 1, n, f) != n) die("đọc đoạn %u hỏng", i);
    }
    decode_init();
    if (!jit_init()) die("không có bộ dịch");
    tso = true;
    char line[64];
    while (fgets(line, sizeof line, list)) {
        u64 rip = strtoull(line, NULL, 16);
        const u32 *w = module_at(rip) ? jit_block(rip) : NULL;
        if (!w) { printf("B %llx 0\n", (unsigned long long)rip); continue; }
        printf("B %llx %u", (unsigned long long)rip, jit_hot_words);
        for (u32 i = 0; i < jit_hot_words; i++) printf(" %08x", w[i]);
        puts("");
    }
    return 0;
}
