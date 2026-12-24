// Đo lớp rút gọn shader (d3d_spvopt.c): dxil_rutgon a.spv b.spv ... : ghi a.spv.rg, in tổng số lệnh, biến, nạp, cất, từ trước và sau, và thời gian rút gọn.
// dxil_rutgon pha a.spv <số lần> <hạt>: làm hỏng ngẫu nhiên, chỉ cần không sập.
// gcc -std=gnu11 -O2 -I. tests/dxil_rutgon.c d3d_spvopt.c toi_uu.c -o /tmp/dxil_rutgon
#include "../d3d.h"
__attribute__((weak)) bool wow_on; // chạy riêng ngoài engine: không có chế độ 32 bit
#include <spirv/unified1/spirv.h>
#include <time.h>
bool spv_optimize(u32 **code, size_t *words);
typedef struct { u64 ins, var, load, store, words, blocks, body; } St;
static void count(const u32 *w, size_t n, St *s) { s->words += n; bool in = false; for (size_t k = 5; k < n && w[k] >> 16; k += w[k] >> 16) { int op = (int)(w[k] & 0xffff); if (op == SpvOpFunction) in = true; if (op != SpvOpName && op != SpvOpMemberName) s->ins++; s->body += in; s->var += op == SpvOpVariable; s->load += op == SpvOpLoad; s->store += op == SpvOpStore; s->blocks += op == SpvOpLabel; } }
static u32 *slurp(const char *p, size_t *n) { FILE *f = fopen(p, "rb"); if (!f) { *n = 0; return NULL; } fseek(f, 0, SEEK_END); long l = ftell(f); rewind(f); u32 *b = malloc((size_t)l + 4); *n = fread(b, 4, (size_t)l / 4, f); fclose(f); return b; }
static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }
int main(int n, char **a) {
    if (n > 4 && !strcmp(a[1], "pha")) {
        size_t w; u32 *b = slurp(a[2], &w); u32 r = (u32)atoi(a[4]) * 2654435761u + 1; int ok = 0; if (!b || w < 8) return 2;
        for (int k = 0; k < atoi(a[3]); k++) { u32 *c = malloc(w * 4); memcpy(c, b, w * 4); size_t m = w; for (int j = 1 + (int)(r >> 8 & 3); j--;) { r = r * 1664525u + 1013904223u; u32 at = 3 + (r >> 4) % (u32)(w - 3); r = r * 1664525u + 1013904223u; c[at] = r & 1 ? r >> 20 : c[at] ^ 1u << (r >> 27); } if (spv_optimize(&c, &m)) ok++; free(c); }
        printf("%d lượt hỏng, %d lượt vẫn rút được, không sập\n", atoi(a[3]), ok); free(b); return 0;
    }
    St x = { 0 }, y = { 0 }; double t = 0; int fail = 0;
    for (int k = 1; k < n; k++) {
        size_t w; u32 *b = slurp(a[k], &w); if (!b) continue;
        St x1 = { 0 }; count(b, w, &x1); double t0 = now(); bool ok = spv_optimize(&b, &w); t += now() - t0; if (!ok) { fail++; printf("khong rut duoc %s\n", a[k]); } else count(b, w, &y);
        if (ok) { count(NULL, 0, &x); x.ins += x1.ins; x.var += x1.var; x.load += x1.load; x.store += x1.store; x.words += x1.words; x.blocks += x1.blocks; x.body += x1.body; }
        char p[600]; snprintf(p, sizeof p, "%s.rg", a[k]); FILE *f = fopen(p, "wb"); if (f) { fwrite(b, 4, w, f); fclose(f); } free(b);
    }
    printf("%d module, %d để nguyên, %.2f ms mỗi module\n%-22s%12s%12s\n", n - 1, fail, t / (n > 1 ? n - 1 : 1), "", "trước", "sau");
#define ROW(name, f) printf("%-20s%12llu%12llu  %.1f%%\n", name, (unsigned long long)x.f, (unsigned long long)y.f, x.f ? 100.0 * (double)y.f / (double)x.f - 100 : 0)
    ROW("lenh", ins); ROW("lenh trong ham", body); ROW("bien", var); ROW("nap", load); ROW("cat", store); ROW("khoi", blocks); ROW("tu 32 bit", words); return 0;
}
