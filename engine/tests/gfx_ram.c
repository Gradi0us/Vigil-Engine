// Đo lớp đồ hoạ giữ bao nhiêu bộ nhớ, từng cảnh một. Số in ra là MB trừ khi ghi khác.
// Dựng: gcc -std=gnu11 -O1 -g -I. -I../core -o /tmp/gfx_ram tests/gfx_ram.c d3d_gfx.c d3d_vk.c d3d_bc.c toi_uu.c bo_nho.c -lm -lpthread -ldl -no-pie -Wl,--unresolved-symbols=ignore-all
// Chạy: gfx_ram <bc|rgba|buf|khung> . So VIGIL_OPT="mem.motban=0;mem.apluc=0" với mặc định.
#include "../d3d.h"
#include "../toi_uu.h"
#include "../bo_nho.h"
#include <stdio.h>
#include <time.h>
#include <unistd.h>
char vg_root[1024]; bool trace_api; __thread Thread *self; void log_api(const char *f, ...) { (void)f; } // nt_core.c không có mặt ở đây
void dvk_memory_stats(u64 out[8]); void dvk_memory_tick(Dev *d);
// Phần của dieu_phoi.c, nt_wow.c không có mặt ở đây
bool wow_on; void frame_present(void) {} void frame_wait_gpu(u64 ns) { (void)ns; } void frame_gpu_busy(u64 ns) { (void)ns; } void frame_submit(void) {} int frame_depth(int n) { return n; } i64 frame_next_time(i64 now, i64 p) { (void)p; return now; } void frame_gpu_name(const char *n) { (void)n; }
static double ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }
static double status_mb(const char *key) { FILE *f = fopen("/proc/self/status", "r"); char s[256]; double v = 0; if (!f) return 0; while (fgets(s, sizeof s, f)) if (!strncmp(s, key, strlen(key))) v = atof(s + strlen(key) + 1) / 1024; fclose(f); return v; }
static double base;
static void show(const char *what) {
    u64 a[8]; dvk_memory_stats(a); const double M = 1 << 20;
    printf("%-26s dùng %7.1f  giữ %7.1f  đỉnh giữ %7.1f  phí khối %6.1f  phí canh lề %8.1f KB  khối %4llu (đỉnh %4llu, xin %llu)  RAM thật %7.1f đỉnh %7.1f | ảnh %.1f buffer %.1f upload %.1f shader %.1f\n", what, (double)a[0] / M, (double)a[1] / M, (double)a[2] / M, (double)(a[1] - a[0]) / M, (double)a[3] / 1024,
           (unsigned long long)a[4], (unsigned long long)a[5], (unsigned long long)a[6], status_mb("VmRSS") - base, status_mb("VmHWM") - base, (double)ram_held(RAM_TEXTURE) / M, (double)ram_held(RAM_BUFFER) / M, (double)ram_held(RAM_UPLOAD) / M, (double)ram_held(RAM_SHADER) / M);
}
static void rest(GCtx *g, Dev *d) { gfx_finish(g); for (int k = 0; k < 40; k++) { u8 b[4] = { 0 }; static GBuf *t; if (!t) t = gbuf_new(d, 256, G_VERTEX, G_DEFAULT, NULL); gfx_update_buf(g, t, 0, 4, b); gfx_flush(g); dvk_memory_tick(d); usleep(30000); } gfx_finish(g); }
int main(int argc, char **argv) {
    opt_init(); Dev *d = dev_get(); if (!d) return 1;
    GCtx *g = gfx_new(d); const char *what = argc > 1 ? argv[1] : "bc"; gfx_finish(g); base = status_mb("VmRSS"); show("lúc đầu"); double t0 = ms();
    if (!strcmp(what, "bc") || !strcmp(what, "rgba")) { // 300 ảnh 1024x1024 đủ mip, mỗi 10 ảnh một khung như màn hình nạp
        const bool bc = what[0] == 'b'; const int n = argc > 2 ? atoi(argv[2]) : 300; static GTex *t[1000]; u8 *px = malloc(4 << 20); for (u32 k = 0; k < 4 << 20; k++) px[k] = (u8)(k * 2654435761u >> 24);
        for (int k = 0; k < n; k++) {
            GInit in[11]; for (u32 m = 0; m < 11; m++) { u32 w = 1024u >> m; in[m] = (GInit){ px, bc ? (w + 3) / 4 * 16 : w * 4, 0 }; }
            GTexDesc q = { .w = 1024, .h = 1024, .type = 2, .mips = 11, .layers = 1, .fmt = bc ? VK_FORMAT_BC7_UNORM_BLOCK : VK_FORMAT_R8G8B8A8_UNORM, .use = G_SRV }; t[k] = gtex_new(d, &q, in); if (!t[k]) { printf("hết bộ nhớ ở ảnh %d\n", k); break; }
            if (k % 100 == 99) gfx_flush(g);
        }
        gfx_finish(g); printf("nạp xong sau %.0f ms\n", ms() - t0); show("vừa nạp xong"); rest(g, d); show("sau một giây yên"); for (int k = 0; k < n; k++) gtex_free(t[k]); rest(g, d); show("thả hết");
    } else if (!strcmp(what, "buf")) { // 2.000 buffer nhỏ
        static GBuf *b[2000]; static u8 px[65536]; for (int k = 0; k < 2000; k++) b[k] = gbuf_new(d, 256u + (u32)k * 37u % 16384u, k % 3 ? G_VERTEX : k & 1 ? G_INDEX : G_CONST, k % 5 == 0 ? G_DYNAMIC : G_DEFAULT, px);
        for (int k = 0; k < 2000; k++) gfx_vbuf(g, 0, b[k], 0, 16);
        gfx_finish(g); show("2.000 buffer nhỏ"); rest(g, d); show("sau một giây yên"); gfx_vbuf(g, 0, NULL, 0, 0); for (int k = 0; k < 2000; k++) gbuf_free(b[k]); rest(g, d); show("thả hết");
    } else { // 200 khung: 20 khung đầu nặng (nạp cảnh), sau đó nhẹ
        GBuf *vb = gbuf_new(d, 1 << 20, G_VERTEX, G_DYNAMIC, NULL), *cb = gbuf_new(d, 65536, G_CONST, G_DYNAMIC, NULL); GTexDesc q = { .w = 1024, .h = 1024, .type = 2, .mips = 1, .fmt = VK_FORMAT_R8G8B8A8_UNORM, .use = G_SRV }; GTex *t = gtex_new(d, &q, NULL); u8 *px = calloc(4, 1 << 20); GBuf *dst = gbuf_new(d, 1 << 20, G_VERTEX, G_DEFAULT, NULL);
        for (int f = 0; f < 200; f++) {
            const int heavy = f < 20 ? 24 : 2; void *p;
            for (int k = 0; k < heavy; k++) { if (gfx_map_buf(g, vb, 3, false, &p)) { memset(p, k, 4096); gfx_unmap_buf(g, vb); } gfx_copy_buf(g, dst, 0, vb, 0, 4096); if (gfx_map_buf(g, cb, 3, false, &p)) { memset(p, k, 256); gfx_unmap_buf(g, cb); } gfx_copy_buf(g, dst, 4096, cb, 0, 256); if (k < (f < 20 ? 8 : 1)) gfx_update_tex(g, t, 0, 0, NULL, NULL, px, 4096, 4 << 20); }
            gfx_flush(g); dvk_memory_tick(d); if (f == 19) show("20 khung nặng"); if (f > 20) usleep(6000);
        }
        show("tới khung 200"); rest(g, d); show("sau một giây yên");
    }
    return 0;
}
