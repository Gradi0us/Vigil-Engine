// Thử d3d_bc.c: mở ảnh BC1 tới BC7 trên GPU rồi so với driver đọc thẳng ảnh BC, và với bản mở bằng CPU. Chạy chính nó hai lần: một lần VIGIL_VK_NOBC=1.
// Dựng: gcc -std=gnu11 -O2 -Wall -Wextra -g -I. -I../core -o /tmp/bc_thu tests/bc_thu.c d3d_gfx.c d3d_vk.c toi_uu.c bo_nho.c -lm -lpthread -ldl -no-pie
// Chạy: VK_DRIVER_FILES=.../lvp_icd.json /tmp/bc_thu [do]      "do": đo thời gian và bộ nhớ
#include "../d3d_bc.c" // cần vài hàm trong của nó để thử bộ nén ASTC mà không cần GPU đọc được ASTC
#include "../toi_uu.h"
#include "../d3d_vram.h"
#include <math.h>
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>
#include <errno.h>
#include <fcntl.h>
void clip_install(Dev *dev) { (void)dev; }
bool gui_client_size(u64 hwnd, int *w, int *h) {
    (void)hwnd; (void)w; (void)h;
    return false;
}
bool gui_present_image(u64 hwnd, const u32 *px, int w, int h, int pitch) {
    (void)hwnd; (void)px; (void)w; (void)h; (void)pitch;
    return false;
}
typedef struct { void (*fn)(void *); void *arg; } HostJob;
static void *host_run(void *p) {
    HostJob job = *(HostJob *)p;
    free(p);
    job.fn(job.arg);
    return NULL;
}
bool thread_start_host(void (*fn)(void *), void *arg) {
    HostJob *job = malloc(sizeof *job);
    if (!job) return false;
    *job = (HostJob){fn, arg};
    pthread_t thread;
    if (pthread_create(&thread, NULL, host_run, job)) { free(job); return false; }
    pthread_detach(thread);
    return true;
}
// Phần của dieu_phoi.c, nt_wow.c không có mặt ở đây
bool wow_on; void frame_present(void) {} void frame_wait_gpu(u64 ns) { (void)ns; } void frame_gpu_busy(u64 ns) { (void)ns; } void frame_submit(void) {} int frame_depth(int n) { return n; } i64 frame_next_time(i64 now, i64 p) { (void)p; return now; } void frame_gpu_name(const char *n) { (void)n; }
char vg_root[1024]; bool trace_api; __thread Thread *self; void log_api(const char *f, ...) { (void)f; }
static Dev *d; static GCtx *g; static int fails, checks; static char dir[64];
static void ok(bool c, const char *w) { checks++; if (!c) { fails++; printf("HỎNG  %s\n", w); } }
static double ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec * 1e3 + (double)t.tv_nsec / 1e6; }
// tol: BC1 tới BC5 không có đáp số từng bit (tài liệu tính bằng số thực); lavapipe cắt đuôi hai lần nên lệch tới 2, ta làm tròn gần nhất, xem ideal()
static const struct { VkFormat f; const char *n; int tol; } fm[] = { { VK_FORMAT_BC1_RGBA_UNORM_BLOCK, "BC1", 2 }, { VK_FORMAT_BC2_UNORM_BLOCK, "BC2", 2 }, { VK_FORMAT_BC3_UNORM_BLOCK, "BC3", 2 }, { VK_FORMAT_BC4_UNORM_BLOCK, "BC4", 2 }, { VK_FORMAT_BC4_SNORM_BLOCK, "BC4 SNORM", 2 },
    { VK_FORMAT_BC5_UNORM_BLOCK, "BC5", 2 }, { VK_FORMAT_BC5_SNORM_BLOCK, "BC5 SNORM", 2 }, { VK_FORMAT_BC6H_UFLOAT_BLOCK, "BC6H UF16", 0 }, { VK_FORMAT_BC6H_SFLOAT_BLOCK, "BC6H SF16", 0 }, { VK_FORMAT_BC7_UNORM_BLOCK, "BC7", 0 }, { VK_FORMAT_BC7_SRGB_BLOCK, "BC7 sRGB", 0 }, { VK_FORMAT_BC1_RGBA_SRGB_BLOCK, "BC1 sRGB", 3 } };
enum { NF = sizeof fm / sizeof *fm, W = 128, H = 64 };
static u64 seed = 88172645463325252ull; static u32 rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (u32)(seed >> 16); }
static void fill(VkFormat f, u8 *p, size_t n) { // khối ngẫu nhiên, đủ mọi chế độ
    for (size_t k = 0; k < n; k++) p[k] = (u8)rnd();
    const u32 b = bc_bytes(f);
    if (f == VK_FORMAT_BC7_UNORM_BLOCK || f == VK_FORMAT_BC7_SRGB_BLOCK) for (size_t k = 0; k < n; k += b) { u32 m = (u32)(k / b) % 9; p[k] = m == 8 ? 0 : (u8)((p[k] & (0xfe << m)) | 1 << m); }
    if (f == VK_FORMAT_BC6H_UFLOAT_BLOCK || f == VK_FORMAT_BC6H_SFLOAT_BLOCK) { static const u8 md[] = { 0, 1, 2, 6, 10, 14, 18, 22, 26, 30, 3, 7, 11, 15, 19, 23, 27, 31 }; for (size_t k = 0; k < n; k += b) { u32 m = md[k / b % 18]; p[k] = m < 2 ? (u8)((p[k] & 0xfc) | m) : (u8)((p[k] & 0xe0) | m); } }
}
static GShader *sh(int stage, const char *src, const ShRes *r, int n) {
    char a[128], b[128], cmd[500]; snprintf(a, sizeof a, "%s/s%d.%s", dir, stage, stage == SH_VS ? "vert" : "frag"); snprintf(b, sizeof b, "%s/s%d.spv", dir, stage); FILE *f = fopen(a, "w"); if (!f) return NULL;
    fprintf(f, "#version 460\n#extension GL_EXT_samplerless_texture_functions : require\n%s", src); fclose(f); snprintf(cmd, sizeof cmd, "glslangValidator -V --target-env vulkan1.3 -o %s %s > /dev/null", b, a); if (system(cmd)) return NULL;
    static u32 code[65536]; Shader s = { .stage = stage, .res = (ShRes *)r, .res_n = n, .code = code }; f = fopen(b, "rb"); if (!f) return NULL;
    s.words = fread(code, 4, 65536, f); fclose(f); return gshader_new(d, &s);
}
static GTex *tex(u32 w, u32 h, u32 dep, VkFormat f, u32 use, int usage, u32 mips, u32 layers, const GInit *in) { GTexDesc t = { .w = w, .h = h, .depth = dep, .layers = layers, .mips = mips, .samples = 1, .type = dep > 1 ? 3 : 2, .fmt = f, .use = use, .usage = usage }; return gtex_new(d, &t, in); }
static bool see(GTex *t, VkFormat f, u32 mip, u32 layer, bool vol, float *out, u32 w, u32 h) { // đọc một mức bằng shader ra số thực
    static GShader *vs, *ps[2]; static GTex *rt, *st; static GView *rv; const ShRes r[2] = { { .cls = RES_SRV, .dim = DIM_2D, .count = 1 }, { .cls = RES_SRV, .dim = DIM_3D, .count = 1 } };
    if (!vs) {
        vs = sh(SH_VS, "void main() { gl_Position = vec4(gl_VertexIndex == 1 ? 3 : -1, gl_VertexIndex == 2 ? 3 : -1, 0, 1); }", NULL, 0);
        ps[0] = sh(SH_PS, "layout(set = 0, binding = 32) uniform texture2D t; layout(location = 0) out vec4 o; void main() { o = texelFetch(t, ivec2(gl_FragCoord.xy), 0); }", &r[0], 1); ps[1] = sh(SH_PS, "layout(set = 0, binding = 32) uniform texture3D t; layout(location = 0) out vec4 o; void main() { o = texelFetch(t, ivec3(gl_FragCoord.xy, 1), 0); }", &r[1], 1);
        rt = tex(W, H, 1, VK_FORMAT_R32G32B32A32_SFLOAT, G_RT, G_DEFAULT, 1, 1, NULL); st = tex(W, H, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0, G_STAGING, 1, 1, NULL); GViewDesc q = { .tex = rt, .type = VK_IMAGE_VIEW_TYPE_2D, .fmt = VK_FORMAT_R32G32B32A32_SFLOAT, .mips = 1, .layers = 1 }; rv = gview_new(d, &q, G_RT);
    }
    GViewDesc q = { .tex = t, .type = vol ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D, .fmt = f, .mip = mip, .mips = 1, .layer = layer, .layers = 1 }; GView *v = gview_new(d, &q, G_SRV); if (!v || !vs || !ps[vol] || !rv) return false;
    GBlend b = { .sample_mask = ~0u }; b.rt[0].mask = 15; gfx_blend(g, &b); gfx_depth(g, &(GDepth){ .cmp = VK_COMPARE_OP_ALWAYS }); gfx_raster(g, &(GRaster){ .depth_clip = 1 }); gfx_topology(g, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, 0, false); gfx_viewports(g, &(VkViewport){ 0, 0, W, H, 0, 1 }, 1);
    gfx_clear_color(g, rv, &(VkClearColorValue){ { 0 } }, NULL, 0); gfx_targets(g, &rv, 1, NULL); gfx_shader(g, SH_VS, vs); gfx_shader(g, SH_PS, ps[vol]); gfx_srv(g, SH_PS, 0, v); gfx_draw(g, 3, 1, 0, 0);
    gfx_copy_tex(g, st, 0, 0, (VkOffset3D){ 0 }, rt, 0, 0, (VkOffset3D){ 0 }, (VkExtent3D){ W, H, 1 }); void *p; u32 row, sl; bool good = gfx_map_tex(g, st, 0, 0, 0, false, &p, &row, &sl); if (good) { for (u32 y = 0; y < h; y++) memcpy(out + (size_t)y * w * 4, (u8 *)p + (size_t)y * row, w * 16); gfx_unmap_tex(g, st, 0, 0); }
    gfx_srv(g, SH_PS, 0, NULL); gview_free(v); return good;
}
static double ideal(void) { // lệch lớn nhất so với phép tính số thực của tài liệu, tính theo bước 1/255 (hay 1/127)
    double most = 0; for (int n = 0; n < 20000; n++) {
        u8 b[8], o[64]; for (int k = 0; k < 8; k++) b[k] = (u8)rnd(); bc_block(VK_FORMAT_BC1_RGBA_UNORM_BLOCK, b, o); const u32 c0 = b[0] | (u32)b[1] << 8, c1 = b[2] | (u32)b[3] << 8;
        for (int k = 0; k < 16; k++) { int i = b[4 + k / 4] >> (k % 4 * 2) & 3; static const int sh[3] = { 11, 5, 0 }, m[3] = { 31, 63, 31 }; for (int c = 0; c < 3; c++) { double x = (double)(c0 >> sh[c] & (u32)m[c]) / m[c], y = (double)(c1 >> sh[c] & (u32)m[c]) / m[c], v = i == 0 ? x : i == 1 ? y : c0 > c1 ? i == 2 ? (2 * x + y) / 3 : (x + 2 * y) / 3 : i == 2 ? (x + y) / 2 : 0; most = fmax(most, fabs(v * 255 - o[k * 4 + c])); } }
        for (int sn = 0; sn < 2; sn++) { bc_block(sn ? VK_FORMAT_BC4_SNORM_BLOCK : VK_FORMAT_BC4_UNORM_BLOCK, b, o); int a = sn ? (i8)b[0] : b[0], e = sn ? (i8)b[1] : b[1]; const bool big = a > e; if (sn) { a = MAX(a, -127); e = MAX(e, -127); } u64 q = 0; for (int k = 0; k < 6; k++) q |= (u64)b[2 + k] << (8 * k);
            for (int k = 0; k < 16; k++) { int i = (int)(q >> (3 * k) & 7); double v = i == 0 ? a : i == 1 ? e : big ? ((8 - i) * a + (i - 1) * e) / 7. : i < 6 ? ((6 - i) * a + (i - 1) * e) / 5. : i == 6 ? sn ? -127 : 0 : sn ? 127 : 255; most = fmax(most, fabs(v - (sn ? (i8)o[k] : o[k]))); } }
    }
    return most;
}
static float half(u16 h) { u32 e = h >> 10 & 31, m = h & 1023; float v = e == 0 ? ldexpf((float)m, -24) : e == 31 ? m ? NAN : INFINITY : ldexpf((float)(m | 1024), (int)e - 25); return h >> 15 ? -v : v; }
static void child(const char *path, bool soft) { // một lượt: ghi mọi số đọc được ra tệp
    FILE *o = fopen(path, "wb"); static u8 src[1 << 20]; static float px[W * H * 4]; if (!o) _exit(2);
    ok(d->bc == !soft, "đúng đường định thử"); double e = ideal(); if (soft) printf("BC1, BC4 so với số thực: lệch lớn nhất %.3f bước\n", e);
    ok(e <= 0.5001, "làm tròn gần nhất");
    for (int k = 0; k < NF; k++) {
        const VkFormat f = fm[k].f; const u32 b = bc_bytes(f); char w[128]; size_t at = 0; GInit in[16]; // hai lớp, tám mức
        fill(f, src, 1 << 19); for (u32 l = 0; l < 2; l++) for (u32 m = 0; m < 8; m++) { u32 x = MAX(W >> m, 1), y = MAX(H >> m, 1), row = (x + 3) / 4 * b; in[l * 8 + m] = (GInit){ src + at, row, row * ((y + 3) / 4) }; at += row * ((y + 3) / 4); }
        GTex *t = tex(W, H, 1, f, G_SRV, G_DEFAULT, 8, 2, in); snprintf(w, sizeof w, "%s: tạo ảnh", fm[k].n); ok(t != NULL, w); if (!t) continue;
        for (u32 l = 0; l < 2; l++) for (u32 m = 0; m < 8; m++) { u32 x = MAX(W >> m, 1), y = MAX(H >> m, 1); memset(px, 0, sizeof px); snprintf(w, sizeof w, "%s: đọc mức %u lớp %u", fm[k].n, m, l); ok(see(t, f, m, l, false, px, x, y), w); fwrite(px, 16, x * y, o);
            if (soft && f != VK_FORMAT_BC7_SRGB_BLOCK && f != VK_FORMAT_BC1_RGBA_SRGB_BLOCK) { // GPU với CPU phải y hệt
                static u8 c[W * H * 8]; u32 tb = bc_texel(f), bad = 0; bc_decode(f, in[l * 8 + m].p, in[l * 8 + m].row, x, y, c, x * tb, 2);
                for (u32 q = 0; q < x * y; q++) for (u32 j = 0; j < (tb == 8 ? 4 : tb); j++) { float e = tb == 8 ? half((u16)(c[q * 8 + j * 2] | c[q * 8 + j * 2 + 1] << 8)) : f == VK_FORMAT_BC4_SNORM_BLOCK || f == VK_FORMAT_BC5_SNORM_BLOCK ? MAX((float)(i8)c[q * tb + j] / 127.f, -1.f) : (float)c[q * tb + j] / 255.f, a = px[q * 4 + j]; bad += !(fabsf(a - e) <= 1e-6f * MAX(1.f, fabsf(e)) || (isinf(a) && a == e) || (isnan(a) && isnan(e))); }
                snprintf(w, sizeof w, "%s: GPU khác CPU ở %u điểm, mức %u", fm[k].n, bad, m); ok(!bad, w);
            } }
        // sửa một vùng con, lệch khối, rồi chép vùng con sang ảnh khác và đọc ngược về đúng byte gốc
        static u8 pat[4096]; fill(f, pat, sizeof pat); gfx_update_tex(g, t, 0, 1, &(VkOffset3D){ 20, 8, 0 }, &(VkExtent3D){ 40, 24, 1 }, pat, 10 * b, 60 * b); memset(px, 0, sizeof px); see(t, f, 0, 1, false, px, W, H); fwrite(px, 16, W * H, o);
        GTex *u = tex(W, H, 1, f, G_SRV, G_DEFAULT, 1, 1, in); gfx_copy_tex(g, u, 0, 0, (VkOffset3D){ 4, 4, 0 }, t, 0, 1, (VkOffset3D){ 16, 8, 0 }, (VkExtent3D){ 64, 32, 1 }); memset(px, 0, sizeof px); see(u, f, 0, 0, false, px, W, H); fwrite(px, 16, W * H, o);
        GTex *s = tex(W, H, 1, f, 0, G_STAGING, 1, 1, NULL); gfx_copy_tex(g, s, 0, 0, (VkOffset3D){ 0 }, t, 0, 1, (VkOffset3D){ 0 }, (VkExtent3D){ W, H, 1 }); void *p; u32 row, sl; bool good = gfx_map_tex(g, s, 0, 0, 0, false, &p, &row, &sl);
        for (u32 y = 0; good && y < H / 4; y++) for (u32 x = 0; x < W / 4; x++) { const u8 *e = y >= 2 && y < 8 && x >= 5 && x < 15 ? pat + ((y - 2) * 10 + (x - 5)) * b : (const u8 *)in[8].p + y * in[8].row + x * b; good = good && !memcmp((u8 *)p + y * row + x * b, e, b); }
        snprintf(w, sizeof w, "%s: đọc ngược đúng byte gốc", fm[k].n); ok(good, w); if (p) gfx_unmap_tex(g, s, 0, 0);
        // BC <-> UINT cùng cỡ khối
        VkFormat uf = b == 8 ? VK_FORMAT_R32G32_UINT : VK_FORMAT_R32G32B32A32_UINT; GInit ui = { src, W / 4 * b, W / 4 * b * (H / 4) }; GTex *ut = tex(W / 4, H / 4, 1, uf, G_SRV, G_DEFAULT, 1, 1, &ui); gfx_copy_tex(g, u, 0, 0, (VkOffset3D){ 0 }, ut, 0, 0, (VkOffset3D){ 0 }, (VkExtent3D){ W / 4, H / 4, 1 }); memset(px, 0, sizeof px); see(u, f, 0, 0, false, px, W, H); fwrite(px, 16, W * H, o);
        gfx_copy_tex(g, ut, 0, 0, (VkOffset3D){ 2, 1, 0 }, t, 0, 1, (VkOffset3D){ 20, 8, 0 }, (VkExtent3D){ 40, 24, 1 }); GTex *us = tex(W / 4, H / 4, 1, uf, 0, G_STAGING, 1, 1, NULL); gfx_copy_tex(g, us, 0, 0, (VkOffset3D){ 0 }, ut, 0, 0, (VkOffset3D){ 0 }, (VkExtent3D){ W / 4, H / 4, 1 }); good = gfx_map_tex(g, us, 0, 0, 0, false, &p, &row, &sl);
        for (u32 y = 0; good && y < 6; y++) good = !memcmp((u8 *)p + (y + 1) * row + 2 * b, pat + y * 10 * b, 10 * b);
        snprintf(w, sizeof w, "%s: chép sang ảnh UINT đúng byte", fm[k].n); ok(good, w); if (p) gfx_unmap_tex(g, us, 0, 0);
        // ảnh 3D
        GInit vi = { src, W / 4 * b, W / 4 * b * (H / 4) }; GTex *vt = tex(W, H, 3, f, G_SRV, G_DEFAULT, 1, 1, &vi); memset(px, 0, sizeof px); if (vt) see(vt, f, 0, 0, true, px, W, H); fwrite(px, 16, W * H, o);
        gtex_free(t); gtex_free(u); gtex_free(s); gtex_free(ut); gtex_free(us); if (vt) gtex_free(vt); gfx_finish(g);
    }
    fclose(o);
}
// ---- gpu.astc: mã hoá lại có mất chút, đo xem bao nhiêu ----
static void enc_color(const u8 c[16][4], u8 *o, bool bc7) { // nén nhanh theo trục chính: BC1 hoặc BC7 chế độ 6
    float mid[4] = { 0 }, ax[4], lo = 1e9f, hi = -1e9f, m[4][4] = { { 0 } }; const int nc = bc7 ? 4 : 3; for (int k = 0; k < 16; k++) for (int j = 0; j < nc; j++) mid[j] += (float)c[k][j] / 16; for (int k = 0; k < 16; k++) for (int a = 0; a < nc; a++) for (int b = 0; b < nc; b++) m[a][b] += ((float)c[k][a] - mid[a]) * ((float)c[k][b] - mid[b]);
    for (int j = 0; j < 4; j++) ax[j] = 1;
    for (int k = 0; k < 10; k++) { float t[4] = { 0 }, q = 1e-6f; for (int a = 0; a < nc; a++) { for (int b = 0; b < nc; b++) t[a] += m[a][b] * ax[b]; q = fmaxf(q, fabsf(t[a])); } for (int a = 0; a < nc; a++) ax[a] = t[a] / q; }
    float len = 1e-6f; for (int a = 0; a < nc; a++) len += ax[a] * ax[a];
    for (int k = 0; k < 16; k++) { float t = 0; for (int j = 0; j < nc; j++) t += ((float)c[k][j] - mid[j]) * ax[j]; t /= len; lo = fminf(lo, t); hi = fmaxf(hi, t); }
    int e[2][4]; for (int j = 0; j < nc; j++) { e[0][j] = (int)lrintf(fminf(fmaxf(mid[j] + ax[j] * hi, 0), 255)); e[1][j] = (int)lrintf(fminf(fmaxf(mid[j] + ax[j] * lo, 0), 255)); }
    if (!bc7) {
        u32 q[2]; for (int k = 0; k < 2; k++) q[k] = (u32)((e[k][0] * 31 + 127) / 255) << 11 | (u32)((e[k][1] * 63 + 127) / 255) << 5 | (u32)((e[k][2] * 31 + 127) / 255);
        if (q[0] < q[1]) { u32 t = q[0]; q[0] = q[1]; q[1] = t; } u8 px[64]; u32 ix = 0xaae4aae4u; memcpy(o, (u16[]){ (u16)q[0], (u16)q[1] }, 4); memset(o + 4, 0xe4, 4); bc_block(VK_FORMAT_BC1_RGBA_UNORM_BLOCK, o, px); ix = 0;
        for (int k = 0; k < 16; k++) { int best = 1 << 30, at = 0; for (int i = 0; i < 4; i++) { int d = 0; for (int j = 0; j < 3; j++) d += (px[i * 4 + j] - c[k][j]) * (px[i * 4 + j] - c[k][j]); if (d < best) { best = d; at = i; } } ix |= (u32)at << (2 * k); } memcpy(o + 4, &ix, 4); return;
    }
    static const int w4[16] = { 0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64 }; int pb = 1, ix[16]; u64 v[2] = { 0 }; u32 at = 0; int f[2][4]; for (int k = 0; k < 2; k++) for (int j = 0; j < 4; j++) f[k][j] = (e[k][j] >> 1) << 1 | pb;
    for (int turn = 0; turn < 2; turn++) { for (int k = 0; k < 16; k++) { int best = 1 << 30; for (int i = 0; i < 16; i++) { int d = 0; for (int j = 0; j < 4; j++) { int z = ((64 - w4[i]) * f[0][j] + w4[i] * f[1][j] + 32) >> 6; d += (z - c[k][j]) * (z - c[k][j]); } if (d < best) { best = d; ix[k] = i; } } } if (ix[0] < 8) break; for (int j = 0; j < 4; j++) { int t = f[0][j]; f[0][j] = f[1][j]; f[1][j] = t; } }
#define PUT(x, n) do { for (int z_ = 0; z_ < (n); z_++, at++) v[at >> 6] |= (u64)((u32)(x) >> z_ & 1) << (at & 63); } while (0)
    PUT(64, 7); for (int j = 0; j < 4; j++) for (int k = 0; k < 2; k++) PUT(f[k][j] >> 1, 7); PUT(pb, 1); PUT(pb, 1); for (int k = 0; k < 16; k++) PUT(ix[k], k ? 4 : 3); memcpy(o, v, 16);
}
static bool sync_mem(const GpuMem *m, bool flush) {
    if (m->coherent) return true;
    VkMappedMemoryRange r = SB(VkMappedMemoryRange, MAPPED_MEMORY_RANGE,
        .memory=m->mem, .offset=m->off, .size=m->size);
    return (flush ? d->vkFlushMappedMemoryRanges(d->h,1,&r) :
                    d->vkInvalidateMappedMemoryRanges(d->h,1,&r)) == VK_SUCCESS;
}
static bool run_blocks(VkFormat f, const u8 *bc, u8 *out, int codec, u32 w, u32 h) { // chạy đúng chương trình compute của engine, lấy khối ASTC ra
    static VkBuffer a, b; static GpuMem ma, mb; static VkCommandPool pool; const u32 bb = bc_bytes(f); const VkBufferUsageFlags use = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
    if (!a && !buf_alloc(MEM_UPLOAD, 512 * 512 * 8, use, &a, &ma)) return false;
    if (!b && !buf_alloc(MEM_READBACK, 512 * 512 * 8, use, &b, &mb)) return false;
    VkPipeline p = pipe_get(pipe_key(kind_of(f),codec)); if (!p || !ma.map || !mb.map) return false;
    if (!pool) { VkCommandPoolCreateInfo i = SB(VkCommandPoolCreateInfo, COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = d->family); d->vkCreateCommandPool(d->h, &i, NULL, &pool); }
    memcpy(ma.map, bc, blk(w) * blk(h) * bb);
    if (!sync_mem(&ma,true)) return false;
    VkCommandBufferAllocateInfo ai = SB(VkCommandBufferAllocateInfo, COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = 1); VkCommandBuffer cb; d->vkAllocateCommandBuffers(d->h, &ai, &cb); VkCommandBufferBeginInfo bi = SB(VkCommandBufferBeginInfo, COMMAND_BUFFER_BEGIN_INFO, .flags = 0); d->vkBeginCommandBuffer(cb, &bi);
    u32 side = block_side(codec), bw = (w + side - 1)/side, bh = (h + side - 1)/side;
    u32 row = codec == PLAIN ? w * bc_texel(f) : bw * (codec == EAC ? bb : 16);
    Push u = { addr(a), addr(b), bw, bh, blk(w) * bb, 0, row, 0, w, h, 0 }; d->vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, p); d->vkCmdPushConstants(cb, lay, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof u, &u); d->vkCmdDispatch(cb, (bw + 7) / 8, (bh + 7) / 8, 1); bar(cb, CS, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT); d->vkEndCommandBuffer(cb);
    VkCommandBufferSubmitInfo ci = SB(VkCommandBufferSubmitInfo, COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = cb); VkSubmitInfo2 si = SB(VkSubmitInfo2, SUBMIT_INFO_2, .commandBufferInfoCount = 1, .pCommandBufferInfos = &ci); if (d->vkQueueSubmit2(d->queue, 1, &si, VK_NULL_HANDLE)) return false;
    if (d->vkQueueWaitIdle(d->queue)) return false;
    d->vkFreeCommandBuffers(d->h, pool, 1, &cb);
    if (!sync_mem(&mb,false)) return false;
    memcpy(out, mb.map, row * (codec ? bh : h)); return true;
}
static u32 bit_at(const u8 *b, u32 at, u32 n) { u32 v = 0; for (u32 k = 0; k < n; k++) v |= (u32)(b[(at + k) / 8] >> ((at + k) & 7) & 1) << k; return v; }
static bool astc_block(const u8 *b, u8 o[64]) { // mở theo Khronos Data Format, đủ cho những kiểu khối mà bộ nén dùng. false: khối hỏng
    if (bit_at(b, 0, 9) == 0x1fc) { for (int k = 0; k < 16; k++) for (int j = 0; j < 4; j++) o[k * 4 + j] = b[8 + j * 2 + 1]; return bit_at(b, 9, 3) == 6 && bit_at(b, 12, 20) == 0xfffff && bit_at(b, 32, 32) == 0xffffffff; }
    const u32 m = bit_at(b, 0, 11), part = bit_at(b, 11, 2), cem = bit_at(b, 13, 4), r = (m & 3) << 1 | (m >> 4 & 1), n = r == 4 ? 2 : r == 7 ? 3 : 0; if (m >> 7 || (m >> 2 & 3) || (m >> 5 & 3) != 2 || part || !n || (cem != 8 && cem != 12)) return false; // lưới 4x4, một mặt, 4 hay 8 mức
    int v[8], e[2][4]; for (int k = 0; k < (cem == 8 ? 6 : 8); k++) v[k] = (int)bit_at(b, 17 + 8 * (u32)k, 8); if (v[1] + v[3] + v[5] < v[0] + v[2] + v[4]) return false; // thứ tự ngược sẽ thành kiểu khác
    for (int j = 0; j < 4; j++) for (int k = 0; k < 2; k++) e[k][j] = (j == 3 && cem == 8 ? 255 : v[j * 2 + k]) * 257;
    static const int w4[4] = { 0, 21, 43, 64 }, w8[8] = { 0, 9, 18, 27, 37, 46, 55, 64 };
    for (u32 k = 0; k < 16; k++) { u32 i = 0; for (u32 j = 0; j < n; j++) i |= bit_at(b, 127 - k * n - j, 1) << j; int w = n == 2 ? w4[i] : w8[i]; for (int j = 0; j < 4; j++) o[k * 4 + (u32)j] = (u8)lrint((double)((e[0][j] * (64 - w) + e[1][j] * w + 32) >> 6) * 255 / 65535); }
    return true;
}
static void astc(void) { // cảnh tự dựng: nền chuyển màu, vân, cạnh gắt, nhiễu
    static const struct { VkFormat f; const char *n; } k[] = { { VK_FORMAT_BC1_RGBA_UNORM_BLOCK, "BC1" }, { VK_FORMAT_BC3_UNORM_BLOCK, "BC3" }, { VK_FORMAT_BC7_UNORM_BLOCK, "BC7 đục" }, { VK_FORMAT_BC7_UNORM_BLOCK, "BC7 có độ trong" } };
    for (int q = 0; q < 4; q++) {
        double sum = 0, orig = 0; int most = 0; u64 n = 0; const u32 b = bc_bytes(k[q].f); for (int img = 0; img < 12; img++) {
            static u8 src[H][W][4], bc[W * H], ref[H][W][4]; float s1 = 0.02f + (float)(rnd() % 100) / 500, s2 = (float)(rnd() % 628) / 100, noise = (float)(img % 4) * 3; for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { float g = (float)(x + y) / (W + H), t = sinf((float)x * s1 + s2) * cosf((float)y * s1 * 1.7f); bool edge = (x - 60) * (x - 60) + (y - 30) * (y - 30) < 400 + img * 40; float c[4] = { 60 + 150 * g + 30 * t, edge ? 200 - 90 * g : 90 + 40 * t, edge ? 40 + 60 * t : 180 - 120 * g, q == 1 || q == 3 ? 128 + 100 * sinf((float)x * 0.09f + (float)y * 0.05f) : 255 }; for (int j = 0; j < 4; j++) src[y][x][j] = (u8)fminf(fmaxf(c[j] + (j < 3 ? noise * ((float)(rnd() % 200) / 100 - 1) : 0), 0), 255); }
            for (u32 y = 0; y < H; y += 4) for (u32 x = 0; x < W; x += 4) { u8 c[16][4]; for (u32 i = 0; i < 16; i++) memcpy(c[i], src[y + i / 4][x + i % 4], 4); u8 *o = bc + (y / 4 * (W / 4) + x / 4) * b; if (q == 1) { u8 lo = 255, hi = 0; for (int i = 0; i < 16; i++) { lo = lo < c[i][3] ? lo : c[i][3]; hi = MAX(hi, c[i][3]); } o[0] = hi; o[1] = lo; u64 v = 0; for (int i = 0; i < 16; i++) { int z = hi > lo ? ((hi - c[i][3]) * 7 + (hi - lo) / 2) / (hi - lo) : 0; v |= (u64)(z == 0 ? 0 : z == 7 ? 1 : z + 1) << (3 * i); } memcpy(o + 2, &v, 6); enc_color((const u8(*)[4])c, o + 8, false); } else enc_color((const u8(*)[4])c, o, q >= 2); }
            bc_decode(k[q].f, bc, W / 4 * b, W, H, ref[0][0], W * 4, 1); static u8 as[W * H], got[H][W][4]; if (!run_blocks(k[q].f, bc, as, ASTC4, W, H)) { ok(false, "chạy bộ nén ASTC"); return; }
            u32 broken = 0; for (u32 y = 0; y < H; y += 4) for (u32 x = 0; x < W; x += 4) { u8 o[64] = { 0 }; broken += !astc_block(as + (y / 4 * (W / 4) + x / 4) * 16, o); for (u32 i = 0; i < 16; i++) memcpy(got[y + i / 4][x + i % 4], o + i * 4, 4); } ok(!broken, "khối ASTC đúng khuôn");
            for (u32 i = 0; i < W * H * 4; i++) { int d = abs(((u8 *)got)[i] - ((u8 *)ref)[i]), e = ((u8 *)ref)[i] - ((u8 *)src)[i]; if (d > most) most = d; sum += d * d; orig += e * e; n++; }
        }
        printf("gpu.astc %-16s so với BC mở đúng: PSNR %.1f dB, lệch lớn nhất %d/255 (chính BC so với ảnh gốc: %.1f dB)\n", k[q].n, 10 * log10(65025. / (sum / (double)n + 1e-9)), most, 10 * log10(65025. / (orig / (double)n + 1e-9))); ok(sum / (double)n < 65025. / 1000, "PSNR trên 30 dB");
    }
}
enum { SIDE = 512 };
static void channel_bc(const u8 c[16][4], int j, bool sn, u8 *o) {
    int v[16], lo = 255, hi = -127;
    for (int k = 0; k < 16; k++) {
        v[k] = sn ? near_div((2 * c[k][j] - 255) * 127, 255) : c[k][j];
        lo = MIN(lo, v[k]); hi = MAX(hi, v[k]);
    }
    o[0] = (u8)hi; o[1] = (u8)lo;
    u64 bits = 0;
    for (int k = 0; k < 16; k++) {
        int z = near_div((hi - v[k]) * 7, MAX(1, hi - lo));
        bits |= (u64)(z == 0 ? 0 : z == 7 ? 1 : z + 1) << (3 * k);
    }
    memcpy(o + 2, &bits, 6);
}
// Ranh giới trùng hàng khối 4, 6 và 8 để không trộn hai mẫu trong ảnh tham chiếu.
static int band(int y) { return (y >= 120) + (y >= 192) + (y >= 240) + (y >= 360) + (y >= 480); }
static double stone_hash(unsigned x, unsigned y) {
    u32 v = x * 374761393u + y * 668265263u;
    v = (v ^ (v >> 13)) * 1274126177u;
    return (v ^ (v >> 16)) / 4294967295. - .5;
}
static double stone(int x, int y, int size) {
    unsigned i = x / size, j = y / size;
    double u = x % size / (double)size, v = y % size / (double)size;
    u *= u * (3 - 2*u); v *= v * (3 - 2*v);
    return (1-v)*((1-u)*stone_hash(i,j)+u*stone_hash(i+1,j)) +
           v*((1-u)*stone_hash(i,j+1)+u*stone_hash(i+1,j+1));
}
static void pattern(VkFormat f, u8 *bc, u8 *ref) {
    const int kind = kind_of(f);
    const u32 bb = bc_bytes(f), tb = bc_texel(f);
    seed = 123456;
    for (int y = 0; y < SIDE; y += 4) for (int x = 0; x < SIDE; x += 4) {
        u8 c[16][4], raw[128];
        for (int i = 0; i < 16; i++) {
            int a = x + i % 4, b = y + i / 4;
            int r = a / 2, g = b / 2, blue = (a + b) / 4, alpha = 255;
            switch (band(b)) {
            case 1: r = rnd() & 255; g = rnd() & 255; blue = rnd() & 255; break;
            case 2: r = g = blue = (a % 19 < 3 || (a % 19 < 14 && (b % 24 < 3 || b % 24 == 11))) ? 255 : 0; break;
            case 3: r = 128 + (int)(87 * sin(a * .1)); g = 128 + (int)(87 * cos(b * .13)); blue = 240; break;
            case 4: alpha = ((a + b) % 17 < 9) * 255; break;
            case 5: {
                double v = stone(a,b,32) + .55*stone(a,b,16) + .3*stone(a,b,8) + .15*stone(a,b,4);
                int tone = 124 + (int)(78*v + 20*stone(a,b,2)) - (fabs(v) < .06 ? 28 : 0);
                r = tone + 12; g = tone; blue = tone - 8 + (int)(16*stone(a,b,8));
                break;
            }
            }
            c[i][0] = (u8)r; c[i][1] = (u8)g; c[i][2] = (u8)blue; c[i][3] = (u8)alpha;
        }
        u8 *o = bc + (y / 4 * (SIDE / 4) + x / 4) * bb;
        if (kind == 0 && band(y) == 4) {
            memset(o, 0, 8); o[2] = o[3] = 255;
            for (int j = 0; j < 16; j++) o[4 + j / 4] |= (c[j][3] ? 1 : 3) << (2 * (j % 4));
        } else if (kind == 0 || kind == 9) enc_color(c, o, kind == 9);
        else if (kind <= 2) {
            if (kind == 1) for (int j = 0; j < 8; j++) o[j] = (c[2*j][3] >> 4) | (c[2*j+1][3] & 240);
            else channel_bc(c, 3, false, o);
            enc_color(c, o + 8, false);
        } else if (kind <= 6) {
            channel_bc(c, 0, kind == 4 || kind == 6, o);
            if (kind >= 5) channel_bc(c, 1, kind == 6, o + 8);
        } else {
            // BC6H chế độ 11, hai đầu mút RGB.
            u64 v[2] = { 0 }; u32 at = 0;
            PUT(3, 5);
            for (int j = 0; j < 6; j++) PUT(c[j < 3 ? 0 : 15][j % 3] * (kind == 7 ? 2 : 1), 10);
            for (int j = 0; j < 16; j++) PUT(j, j ? 4 : 3);
            memcpy(o, v, 16);
        }
        bc_block(f, o, raw);
        for (int j = 0; j < 4; j++) memcpy(ref + ((y+j)*SIDE+x)*tb, raw + j*4*tb, 4*tb);
    }
}
static double eac_sample(const u8 *b, int x, int y, bool sn) {
    static const int mods[2][8] = { {-3,-6,-9,-15,2,5,8,14}, {-2,-5,-7,-10,1,4,6,9} };
    u64 bits = 0;
    for (int i = 2; i < 8; i++) bits = bits * 256 + b[i];
    int index = (bits >> (45 - 3*(4*x+y))) & 7, table = b[1] & 15;
    if (table != 0 && table != 11) return NAN;
    int base = sn ? (int)(int8_t)b[0] * 8 : b[0] * 8 + 4;
    int v = base + mods[table != 0][index] * MAX(1, (b[1] >> 4) * 8);
    return sn ? MAX(-1023, MIN(v, 1023)) / 1023. : MAX(0, MIN(v, 2047)) / 2047.;
}
static int grid_weight(const u8 *b, int x, int y, int nx, int ny, int n) {
    int k = MIN(x,nx-1) + MIN(y,ny-1)*nx, ix = 0;
    for (int j = 0; j < n; j++) ix |= (int)bit_at(b, 127 - k*n - j, 1) << j;
    return n == 1 ? ix*64 : weight(n,ix);
}
static bool astc_large(const u8 *b, u8 *out, int side) {
    int mode = bit_at(b,0,11), cem = bit_at(b,13,4);
    int nx = 4, ny = 4, n = 2;
    switch (mode) {
    case 0x544: nx = ny = 8; n = 1; break;
    case 0x104: case 0x108: nx = ny = 6; n = mode == 0x104 ? 1 : 2; break;
    case 0xe1: case 0xe2: nx = ny = 5; n = mode == 0xe1 ? 1 : 2; break;
    case 0x162: nx = 6; ny = 5; break;
    case 0x42: break;
    default: return false;
    }
    if (nx > side || ny > side || bit_at(b,11,2) || (cem != 6 && cem != 8 && cem != 12) ||
        17 + (cem == 6 ? 32 : cem == 8 ? 48 : mode == 0x544 ? 45 : 64) + nx*ny*n > 128) return false;
    int p[4], q[4];
    for (int c = 0; c < 4; c++) {
        if (mode == 0x544 && cem == 12) {
            static const int pos[] = {17,23,29,34,40,45,51,57};
            for (int j = 0; j < 2; j++) {
                int v = bit_at(b,pos[2*c+j],5);
                int x = (((v>>1)&7)*65 + (v>>4)*22)>>2;
                (j ? q : p)[c] = (v&1) ? 255-x : x;
            }
        } else if (c == 3 && cem != 12) p[c] = q[c] = 255;
        else if (cem == 6) {
            q[c] = bit_at(b,17+8*c,8);
            p[c] = q[c]*bit_at(b,41,8)>>8;
        } else {
            p[c] = bit_at(b,17+16*c,8); q[c] = bit_at(b,25+16*c,8);
        }
    }
    if (p[0]+p[1]+p[2] > q[0]+q[1]+q[2]) return false;
    int step = (1024+side/2)/(side-1);
    for (int y = 0; y < side; y++) for (int x = 0; x < side; x++) {
        int u = (step*x*(nx-1)+32)>>6, v = (step*y*(ny-1)+32)>>6, i = u>>4, j = v>>4;
        int a = u&15, h = v&15, m = (a*h+8)>>4;
        int w = ((16-a-h+m)*grid_weight(b,i,j,nx,ny,n) + (a-m)*grid_weight(b,i+1,j,nx,ny,n) +
                 (h-m)*grid_weight(b,i,j+1,nx,ny,n) + m*grid_weight(b,i+1,j+1,nx,ny,n) + 8)>>4;
        for (int c = 0; c < 4; c++)
            *out++ = (u8)lrint((((p[c]*(64-w)+q[c]*w)*257+32)>>6)/257.);
    }
    return true;
}
// Đối chiếu hai pipeline với cùng bản BC3 mở trên CPU, kể cả mép lẻ.
static void cheap_quality(void) {
    enum { N = 100 };
    static const char *names[] = {"phẳng","dốc","cạnh","nhiễu","alpha"};
    static const int codecs[] = {ASTC4,ASTC5,ASTC6,ASTC8};
    static u8 src[N*N], ref[N*N*4], out[N*N];
    VkFormat f = VK_FORMAT_BC3_UNORM_BLOCK;
    u64 saved = seed;
    seed = 123456;
    for (int t = 0; t < 5; t++) {
        for (int y = 0; y < N; y += 4) for (int x = 0; x < N; x += 4) {
            u8 c[16][4], raw[64];
            for (int i = 0; i < 16; i++) {
                int a = x+i%4, b = y+i/4;
                c[i][0] = 2*a; c[i][1] = 2*b; c[i][2] = a+b; c[i][3] = 255;
                if (t == 0) { c[i][0] = 42; c[i][1] = 113; c[i][2] = 219; }
                if (t == 2) memset(c[i],(a+2*b)%23 < 9 ? 255 : 0,3);
                if (t == 3) for (int j = 0; j < 3; j++) c[i][j] = (u8)rnd();
                if (t == 4) c[i][3] = b < N/2 ? 255*((a+b)%13 < 6) : (a*7+b)%256;
            }
            u8 *block = src + y*N + 4*x;
            channel_bc(c,3,false,block);
            enc_color(c,block+8,false);
            bc_block(f,block,raw);
            for (int i = 0; i < 4; i++) memcpy(ref+4*((y+i)*N+x),raw+16*i,16);
        }
        for (int k = 0; k < 4; k++) {
            int side = block_side(codecs[k]), pitch = (N+side-1)/side;
            double db[2];
            for (int fast = 0; fast < 2; fast++) {
                vg_opt[OPT_GPU_CHEAP] = fast;
                bool ran = run_blocks(f,src,out,codecs[k],N,N);
                vg_opt[OPT_GPU_CHEAP] = 0;
                if (!ran) { ok(false,"chạy shader nén ASTC"); return; }
                double sum = 0;
                for (int y = 0; y < N; y += side) for (int x = 0; x < N; x += side) {
                    u8 px[256];
                    const u8 *b = out+16*((y/side)*pitch+x/side);
                    if (!(side == 4 ? astc_block(b,px) : astc_large(b,px,side))) {
                        ok(false,"khối ASTC khi so nén rẻ"); return;
                    }
                    for (int j = 0; j < side && y+j < N; j++)
                        for (int i = 0; i < side && x+i < N; i++)
                            for (int ch = 0; ch < 4; ch++) {
                                int d = px[(j*side+i)*4+ch]-ref[((y+j)*N+x+i)*4+ch];
                                sum += d*d;
                            }
                }
                db[fast] = sum ? 10*log10(65025.*4*N*N/sum) : INFINITY;
            }
            printf("gpu.nenre %dx%d %s PSNR %.4f -> %.4f dB\n",side,side,names[t],db[0],db[1]);
            ok(db[1]+.1 >= db[0],"PSNR giảm tối đa 0,1 dB mỗi loại khối");
        }
    }
    seed = saved;
}
static double normal_error(const double a[2], const double b[2]) {
    double z = sqrt(fmax(0,1-a[0]*a[0]-a[1]*a[1])), w = sqrt(fmax(0,1-b[0]*b[0]-b[1]*b[1]));
    double dot = a[0]*b[0]+a[1]*b[1]+z*w;
    double len = hypot(hypot(a[0],a[1]),z)*hypot(hypot(b[0],b[1]),w);
    return acos(fmin(1,fmax(-1,dot/len))) * 57.295779513;
}
// Bốn hướng pháp tuyến, từng góc là một khối BC màu phẳng.
// BC1 chỉ là cách đưa hai kênh R,G vào bộ nén ASTC màu hiện có.
static void normal_candidate(void) {
    u8 bc[32] = {0}, out[16], px[256], ref[256];
    for (int j = 0; j < 4; j++) {
        u16 v = ((j&1 ? 24 : 7)<<11) | ((j&2 ? 48 : 15)<<5) | 31;
        memcpy(bc+8*j,&v,2);
    }
    VkFormat f = VK_FORMAT_BC1_RGBA_UNORM_BLOCK;
    bc_decode(f,bc,16,8,8,ref,32,1);
    if (!run_blocks(f,bc,out,ASTC8,8,8) || !astc_large(out,px,8)) {
        ok(false,"ứng viên pháp tuyến 8x8");
        return;
    }
    double error = 0;
    for (int i = 0; i < 64; i++) for (int c = 0; c < 2; c++) {
        double e = px[4*i+c]-ref[4*i+c];
        error += e*e;
    }
    double psnr = 10*log10(128*65025./error);
    printf("Pháp tuyến bốn hướng 8x8: %.2f dB (cần 30 dB)\n",psnr);
    ok(isfinite(psnr),"đo sai số ứng viên 8x8");
    // BC3 dùng đúng khối BC4 cho alpha. Các mức xen kẽ thử lưới trọng số thưa.
    u8 scalar[64] = {0};
    for (int j = 0; j < 4; j++) {
        u64 ix = 0;
        for (int i = 0; i < 16; i++) ix |= (u64)((i*5+j*3)&7) << (3*i);
        scalar[j*16] = 255;
        memcpy(scalar+j*16+2,&ix,6);
    }
    f = VK_FORMAT_BC3_UNORM_BLOCK;
    bc_decode(f,scalar,32,8,8,ref,32,1);
    if (!run_blocks(f,scalar,out,ASTC8,8,8) || !astc_large(out,px,8)) {
        ok(false,"ứng viên BC4 8x8");
        return;
    }
    error = 0;
    for (int i = 3; i < 256; i += 4) {
        double delta = px[i]-ref[i];
        error += delta*delta;
    }
    printf("BC4 qua alpha BC3 8x8 xen kẽ: %.2f dB (cần 30 dB)\n",10*log10(64*65025./error));
}
static VkFormat missing[2];
static VKAPI_ATTR void VKAPI_CALL test_features(VkPhysicalDevice dev, VkFormat f, VkFormatProperties2 *out) {
    (void)dev;
    out->formatProperties.optimalTilingFeatures = (f == missing[0] || f == missing[1]) ? 0 :
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT |
        VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT;
}
static void levels(void) {
    static u8 bc[SIDE*SIDE], ref[SIDE*SIDE*8], got[SIDE*SIDE*8];
    static Dev caps;
    caps.vkGetPhysicalDeviceFormatProperties2 = test_features;
    caps.f.textureCompressionASTC_LDR = caps.f.textureCompressionETC2 = 1;
    VkImageCreateInfo ci = { .imageType = VK_IMAGE_TYPE_2D, .mipLevels = 1, .extent = { SIDE,SIDE,1 },
        .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT };
    printf("| BC | Mức | PSNR (dB) | B/điểm ảnh | B/điểm kèm BC | ms/MP | Góc TB / lớn nhất (độ) | Dốc | Nhiễu | Chữ | Pháp tuyến | Alpha | Đá | Sai mặt nạ |\n|---|---|---:|---:|---:|---:|---|---:|---:|---:|---:|---:|---:|---:|\n");
    for (int k = 0; k < 10; k++) {
        VkFormat f = ci.format = fm[k].f;
        pattern(f, bc, ref);
        int tb = bc_texel(f), bb = bc_bytes(f);
        double old = INFINITY, previous = INFINITY;
        for (int level = -1; level <= (tb == 4 ? 5 : 3); level++) {
            if (level < 0 && tb != 4) continue;
            int codec = level < 0 ? ASTC_OLD : level == 4 ? ASTC6 : level == 5 ? ASTC5 :
                        codec_for(&caps,&ci,true,(u8)level);
            int side = block_side(codec);
            int pitch = (SIDE+side-1)/side, bytes = codec == EAC ? bb : 16;
            double bpp = codec ? (double)pitch*pitch*bytes/(SIDE*SIDE) : tb;
            double errors[6] = {0}, samples[6] = {0}; int flips = 0, fringe = 0;
            double sum = 0, angles = 0, peak = 0, count = 0;
            if (!run_blocks(f,bc,got,codec,SIDE,SIDE)) { ok(false,"khởi động shader"); return; }
            double start = ms();
            for (int r = 0; r < 3; r++) if (!run_blocks(f,bc,got,codec,SIDE,SIDE)) { ok(false,"đo shader"); return; }
            double elapsed = (ms()-start)*1e6/(3.0*SIDE*SIDE);
            if (tb == 4 && level >= 1 && level <= 3) {
                ok(bpp + bb/16. < previous, "giảm tổng byte cả bản BC");
                previous = bpp + bb/16.;
            }
            if (!codec) ok(!memcmp(ref,got,SIDE*SIDE*tb),"mở BC khớp CPU");
            else for (int by = 0; by < pitch; by++) for (int bx = 0; bx < pitch; bx++) {
                const u8 *block = got + (by*pitch+bx)*bytes;
                u8 pixels[256];
                if (codec != EAC && !(side == 4 ? astc_block(block,pixels) : astc_large(block,pixels,side))) { ok(false,"khối ASTC"); return; }
                for (int y = 0; y < side && by*side+y < SIDE; y++) for (int x = 0; x < side && bx*side+x < SIDE; x++) {
                    double a[4], b[4]; int row = by*side+y;
                    const u8 *src = ref + (row*SIDE+bx*side+x)*tb;
                    bool sn = k == 4 || k == 6;
                    for (int j = 0; j < tb; j++) {
                        a[j] = sn ? (int8_t)src[j]/127. : src[j]/255.;
                        b[j] = codec == EAC ? eac_sample(block+8*j,x,y,sn) : pixels[(y*side+x)*4+j]/255.;
                        double e = (a[j]-b[j])/(sn ? 2 : 1); sum += e*e;
                        errors[band(row)] += e*e; samples[band(row)]++;
                        if (j == 3 && band(row) == 4) {
                            flips += (a[j] >= .5) != (b[j] >= .5);
                            if (src[j] <= 2 || src[j] >= 253)
                                fringe += b[j] > 2./255 && b[j] < 253./255;
                        }
                        if (!sn) { a[j] = 2*a[j]-1; b[j] = 2*b[j]-1; }
                    }
                    if (tb == 2 && band(row) == 3) {
                        double angle = normal_error(a,b); angles += angle; count++; peak = fmax(peak,angle);
                    }
                }
            }
            if (level >= 1 && level <= 3 && codec) {
                // Dốc, chữ, pháp tuyến, đá, so với chính BC đã mở.
                const int bands[] = {0,2,3,5};
                const double limits[3][4] = {{36,30,24,30},{36,28,21,30},{35,26,19,27}};
                for (int j = 0; j < 4; j++) {
                    int b = bands[j];
                    ok(samples[b] && errors[b] <= samples[b]*pow(10.,-limits[level-1][j]/10.), "PSNR từng mẫu");
                }
            }
            if (side == 8) ok(samples[4] && !flips && !fringe, "8x8 giữ mặt nạ");
            if (side == 5 || side == 6) {
                ok(samples[0] && errors[0]*10000 <= samples[0], "dốc màu đạt 40 dB");
                ok(samples[5] && (!errors[5] || 10*log10(samples[5]/errors[5]) >= 32), "vân đá đạt 32 dB");
                ok(samples[4] && !flips && !fringe, "alpha cắt không thủng và không sinh viền mờ");
            }
            if (level < 0) old = sum;
            if (level == 1) ok(sum <= old, "Nhẹ không kém bản trước");
            ok(isfinite(sum),"sai số hữu hạn");
            printf("| %s | %s | %.2f | %.3f | %.3f | %.3f | ",fm[k].n,
                   ((const char *[]){"Cũ","0 Tắt","1 Quality","2 Medium","3 Performance","6x6","5x5"})[level+1],sum ? 10*log10(SIDE*SIDE*tb/sum) : INFINITY,bpp,bpp+bb/16.,elapsed);
            if (tb == 2) printf("%.3f / %.3f",count ? angles/count : 0.,peak);
            else printf("—");
            for (int j = 0; j < 6; j++)
                printf(" | %.2f", errors[j] ? 10*log10(samples[j]/errors[j]) : INFINITY);
            printf(" | %d |\n", flips);
        }
    }
}
// Chép từ giữa ảnh lớn, lệch lưới 6x6. Đích phải giống nạp trực tiếp cùng byte BC.
static void copy_levels(void) {
    static u8 bc[SIDE*SIDE], ref[SIDE*SIDE*8];
    static float expected[W*H*4], actual[W*H*4];
    for (int k = 0; k <= 5; k += 5) {
        VkFormat f = fm[k].f;
        pattern(f, bc, ref);
        u32 bb = bc_bytes(f), row = SIDE/4 * bb;
        GInit all = { bc, row, row * (SIDE/4) }, region = { bc + row + bb, row, row * (H/4) };
        vg_opt[OPT_GPU_ASTC] = 3;
        GTex *src = tex(SIDE,SIDE,1,f,G_SRV,G_IMMUTABLE,1,1,&all);
        vg_opt[OPT_GPU_ASTC] = k ? 0 : 1;
        GTex *dst = tex(W,H,1,f,G_SRV,G_DEFAULT,1,1,NULL);
        GTex *control = tex(W,H,1,f,G_SRV,G_DEFAULT,1,1,&region);
        bool good = src && dst && control;
        if (good) {
            gfx_copy_tex(g,dst,0,0,(VkOffset3D){0},src,0,0,(VkOffset3D){4,4,0},(VkExtent3D){W,H,1});
            good = see(dst,f,0,0,false,actual,W,H) && see(control,f,0,0,false,expected,W,H)
                && !memcmp(expected,actual,sizeof actual);
            Soft *source = find(gtex_image(src));
            if (source && source->codec && opt_on(OPT_GPU_BC_COLD))
                ok(source->cold && !source->raw, "chép khác bộ mã vẫn giữ nguồn BC ở CPU");
        }
        ok(good,k ? "chép BC5 sang RG" : "chép một phần ảnh bất biến sang ảnh nhỏ");
        if (src) gtex_free(src);
        if (dst) gtex_free(dst);
        if (control) gtex_free(control);
        gfx_finish(g);
    }
}
// Mỗi mặt có đủ mip tới 1x1. So cả vùng ngoài lần ghi với ảnh nạp nguyên.
static void cube_levels(bool cold) {
    vg_opt[OPT_GPU_BC_COLD] = cold;
    enum { N = 52, M = 6, ROW = N/4*16 };
    static u8 data[6*8192], patch[3][256];
    static float a[N*N*4], b[N*N*4];
    VkFormat f = VK_FORMAT_BC3_UNORM_BLOCK;
    GInit in[6*M];
    u64 prev = UINT64_MAX;
    int last = 0;
    for (int level = 0; level <= 3; level++) {
        vg_opt[OPT_GPU_ASTC] = level;
        size_t pos = 0;
        u32 pixels = 0;
        for (int l = 0; l < 6; l++) for (int m = 0; m < M; m++) {
            u32 n = mipn(N,m), row = blk(n)*16, slice = row*blk(n);
            in[l*M+m] = (GInit){ data+pos, row, slice };
            pixels += n*n;
            pos += slice;
        }
        fill(f,data,pos);
        GTex *t = tex(N,N,1,f,G_SRV|G_CUBE,G_DEFAULT,M,6,in);
        Soft *s = t ? find(gtex_image(t)) : NULL;
        ok(s && s->raw_ok && s->one*6 == pos, "cube đủ byte gốc");
        if (!s) { if (t) gtex_free(t); return; }
        u64 total = (u64)s->held + pos;
        bool cpu = cold && s->codec;
        ok(cpu ? s->cold && !s->raw && !memcmp(s->cold,data,pos) : !s->cold && s->raw,
           "cube chọn đúng nơi giữ BC");
        VkImageMemoryRequirementsInfo2 mi = SB(VkImageMemoryRequirementsInfo2, IMAGE_MEMORY_REQUIREMENTS_INFO_2, .image=s->h);
        VkMemoryRequirements2 req = SB(VkMemoryRequirements2, MEMORY_REQUIREMENTS_2);
        d->vkGetImageMemoryRequirements2(d->h,&mi,&req);
        u64 alloc = req.memoryRequirements.size + (s->cold ? pos : s->rm.size);
        printf("cube mức %d, %s, gốc %s, dữ liệu %.5f B/điểm, cấp phát %.5f B/điểm\n",
               level, ((const char *[]){"mở","4x4","6x6","8x8"})[
                   !s->codec ? 0 : s->codec == ASTC4 ? 1 : s->codec == ASTC6 ? 2 : 3],
               s->cold ? "CPU" : "GPU",(double)total/pixels,(double)alloc/pixels);
        if (s->codec != last) ok(total < prev, "dung lượng cube giảm");
        prev = total; last = s->codec;
        fill(f,(u8 *)patch,sizeof patch);
        gfx_update_tex(g,t,0,5,&(VkOffset3D){4,4,0},&(VkExtent3D){12,12,1},patch,256,sizeof patch);
        for (int y = 0; y < 3; y++) memcpy((u8 *)in[5*M].p+(y+1)*ROW+16,patch[y],48);
        gfx_copy_tex(g,t,0,2,(VkOffset3D){12,4,0},t,0,5,(VkOffset3D){4,4,0},(VkExtent3D){12,12,1});
        for (int y = 0; y < 3; y++) memcpy((u8 *)in[2*M].p+(y+1)*ROW+48,patch[y],48);
        GTex *ref = tex(N,N,1,f,G_SRV|G_CUBE,G_DEFAULT,M,6,in);
        bool good = ref != NULL;
        for (int l = 2; good && l <= 5; l += 3) for (int m = 0; good && m < M; m++) {
            u32 n = mipn(N,m);
            good = see(t,f,m,l,false,a,n,n) && see(ref,f,m,l,false,b,n,n) && !memcmp(a,b,n*n*16);
        }
        ok(good,"cube cập nhật và chép lệch lưới như nạp nguyên");
        if (good && block_side(s->codec) > 4) {
            // So cả khối biên của mip không chia hết cho 6 hoặc 8.
            vg_opt[OPT_GPU_SMOOTH] = 0;
            gfx_copy_tex(g,t,0,0,(VkOffset3D){0},ref,0,5,(VkOffset3D){0},(VkExtent3D){N,N,1});
            bool same = see(t,f,0,0,false,a,N,N);
            vg_opt[OPT_GPU_SMOOTH] = 1;
            gfx_copy_tex(g,t,0,1,(VkOffset3D){0},ref,0,5,(VkOffset3D){0},(VkExtent3D){N,N,1});
            same = same && see(t,f,0,1,false,b,N,N) && !memcmp(a,b,sizeof a);
            vg_opt[OPT_GPU_SMOOTH] = 0;
            ok(same,"nạp đều chép nguyên mip ASTC giống từng byte sau lấy mẫu");
        }
        if (ref && cpu) {
            GTex *small = tex(12,12,1,f,0,G_STAGING,1,1,NULL);
            if (small) gfx_copy_tex(g,small,0,0,(VkOffset3D){0},ref,1,5,(VkOffset3D){4,4,0},(VkExtent3D){12,12,1});
            void *p = NULL;
            u32 pitch, span;
            bool exact = small && gfx_map_tex(g,small,0,0,0,false,&p,&pitch,&span);
            const GInit *src = &in[5*M+1];
            for (u32 y = 0; exact && y < 3; y++)
                exact = !memcmp((u8 *)p+y*pitch,(const u8 *)src->p+(y+1)*src->row+16,48);
            Soft *back = find(gtex_image(ref));
            ok(exact && back && back->cold && !back->raw, "đọc vùng từ BC nguội không cấp buffer gốc");
            if (p) gfx_unmap_tex(g,small,0,0);
            if (small) gtex_free(small);
            // Đổi cả vị trí và mặt để dữ liệu cũ ở đích không thể làm bài thử đạt.
            gfx_copy_tex(g,t,0,2,(VkOffset3D){4,4,0},ref,0,3,(VkOffset3D){8,12,0},(VkExtent3D){12,12,1});
            for (int y = 0; y < 3; y++)
                memcpy((u8 *)in[2*M].p+(y+1)*ROW+16,(const u8 *)in[3*M].p+(y+3)*ROW+32,48);
            GTex *full = tex(N,N,1,f,G_SRV,G_DEFAULT,1,1,&in[2*M]);
            ok(full && see(t,f,0,2,false,a,N,N) && see(full,f,0,0,false,b,N,N) &&
               !memcmp(a,b,sizeof a), "chép từ BC nguội đúng cả phần ngoài vùng ghi");
            ok(back && back->cold && !back->raw, "chép vùng không cấp buffer cho nguồn BC nguội");
            if (full) gtex_free(full);
        }
        ok(s->raw && !s->cold, "sau khi sửa chỉ giữ bản GPU");
        GTex *st = tex(N,N,1,f,0,G_STAGING,1,1,NULL);
        void *map = NULL;
        u32 row, slice;
        if (st) gfx_copy_tex(g,st,0,0,(VkOffset3D){0},t,0,2,(VkOffset3D){0},(VkExtent3D){N,N,1});
        good = st && gfx_map_tex(g,st,0,0,0,false,&map,&row,&slice);
        for (int y = 0; good && y < N/4; y++)
            good = !memcmp((u8 *)map+y*row,(const u8 *)in[2*M].p+y*ROW,ROW);
        ok(good,"Map staging đúng từng hàng BC");
        if (map) gfx_unmap_tex(g,st,0,0);
        if (st) gtex_free(st);
        if (ref) gtex_free(ref);
        gtex_free(t);
        gfx_finish(g);
    }
}
// Kiểm tra cả trên máy thiếu ASTC. Tách riêng bước lưu và khôi phục.
static VKAPI_ATTR void VKAPI_CALL batch_destroy(VkDevice device, VkBuffer buf, const VkAllocationCallbacks *a) {
    (void)device; (void)buf; (void)a;
}
static u8 batch_rows[96];
static VKAPI_ATTR void VKAPI_CALL batch_update(VkCommandBuffer cb, VkBuffer dst,
        VkDeviceSize off, VkDeviceSize size, const void *p) {
    (void)cb; (void)dst;
    if (off <= sizeof batch_rows && size <= sizeof batch_rows - off)
        memcpy(batch_rows + off, p, size);
}
static void batch_test(void) {
    static Dev mock;
    mock.vkDestroyBuffer = batch_destroy;
    mock.vkCmdUpdateBuffer = batch_update;
    Dev *old = dv;
    dv = &mock;
    u8 enabled_before = vg_opt[OPT_VRAM_STREAM];
    vg_opt[OPT_VRAM_STREAM] = 1;
    u64 bytes = file_written, live = file_live;
    u8 data[3][4104];
    Soft images[3] = {0};
    pthread_mutex_lock(&file_mu);
    for (unsigned i = 0; i < 3; i++) {
        Soft *s = images + i;
        for (unsigned j = 0; j < sizeof data[i]; j++) data[i][j] = (u8)(j * 7 + i);
        s->spill = s->used = s->raw_ok = true;
        s->raw = (VkBuffer)(uintptr_t)(i + 1);
        s->rm.map = data[i];
        s->rm.coherent = true;
        s->one = sizeof data[i];
        s->layers = 1;
        queue_bc(s);
        queue_bc(s);
    }
    unqueue_bc(images + 1);
    pthread_mutex_unlock(&file_mu);
    for (int i = 0; i < 5000; i++) {
        pthread_mutex_lock(&file_mu);
        bool done = images[0].filed && images[2].filed;
        pthread_mutex_unlock(&file_mu);
        if (done) break;
        usleep(1000);
    }
    batch_stop();
    ok(images[1].raw && !images[1].filed && file_written == bytes + 2*sizeof data[0],
       "huỷ ảnh giữa lô, chỉ ghi một lần mỗi ảnh còn lại");
    for (unsigned i = 0; i < 3; i += 2) {
        Soft *s = images + i;
        ok(s->filed && !s->raw && !memcmp(s->cold, data[i], sizeof data[i]),
           "từng byte BC đúng cả khi lệch trang giữa hai ảnh");
        if (s->filed) {
            if (!atomic_load(&ram_stats)) {
                memset(batch_rows, 0, sizeof batch_rows);
                cold_read(VK_NULL_HANDLE, s->cold + 8, 64, VK_NULL_HANDLE, 4, 32, 16, 3);
                for (unsigned j = 0; j < 3; j++)
                    ok(!memcmp(batch_rows + 4 + j*32, data[i] + 8 + j*64, 16),
                       "chép phần BC từ tệp đúng từng hàng và bước hàng");
            }
            cold_drop(s);
        }
    }
    ok(file_live == live && !queue_first && queue_tail == &queue_first, "thu hồi trọn lô");
    vg_opt[OPT_VRAM_STREAM] = enabled_before;
    dv = old;
}
static void file_test(void) {
    u8 stream = vg_opt[OPT_VRAM_STREAM];
    vg_opt[OPT_VRAM_STREAM] = 0; // bài này thử đường ghi ngay của gpu.bctep
    u8 data[64]={0};
    int fd=open("/dev/full",O_WRONLY);
    u64 bytes=file_written;
    ok(fd>=0 && file_copy(fd,data,sizeof data)==MAP_FAILED && errno==ENOSPC &&
        file_written==bytes,"hết chỗ đĩa không tính ghi thành công");
    if (fd>=0) close(fd);
    Soft s={.spill=true,.used=true,.one=64,.layers=1};
    VkCommandBuffer a=(VkCommandBuffer)(uintptr_t)16, b=(VkCommandBuffer)(uintptr_t)32;
    pin_bc(&s,a); pin_bc(&s,a); pin_bc(&s,b);
    ok(s.pins==2,"mỗi lệnh giữ BC một lần");
    atomic_store(&file_active,true);
    bc_retire(a);
    ok(s.pins==1 && s.spill,"chưa chuyển khi lệnh khác còn giữ");
    forget_bc(&s);
    bc_retire(b);
    ok(!s.pins && !pins[pin_slot(b)] && file_written==bytes,"hủy giữa chừng bỏ liên kết lệnh");
    s.raw=(VkBuffer)(uintptr_t)1;
    s.rm.map=data;
    s.rm.coherent=true;
    s.raw_ok=true;
    file_written=file_limit-sizeof data+1;
    ok(!spill_once(&s) && s.raw && !s.filed && !s.cold,"quá trần ghi vẫn giữ buffer gốc");
    file_written=bytes;
    u8 before = vg_opt[OPT_MEM_BC_BACK];
    vg_opt[OPT_MEM_BC_BACK] = 1;
    backing = &s;
    pin_bc(&s, a);
    ok(!backing && !s.retired, "ghi lệnh mới hủy ghi nền");
    bc_retire(a);
    ok(s.retired && !s.pins && s.raw && !s.filed, "chỉ ấn định tuổi khi hết lệnh");
    backing = &s;
    for (size_t j = 0; j < sizeof data; j++) data[j] = (u8)(j * 13);
    void *map = back_file(NULL, sizeof data);
    ok(map != MAP_FAILED && !memcmp(map, data, sizeof data), "bản BC nền giữ nguyên từng byte");
    if (map != MAP_FAILED) munmap(map, sizeof data);
    backing = NULL;
    ok(back_file(NULL, sizeof data) == MAP_FAILED, "không dùng lại con trỏ đã hủy");
    vg_opt[OPT_MEM_BC_BACK] = before;
    atomic_store(&file_active,false);
    vg_opt[OPT_VRAM_STREAM] = stream;
}
static void cold_test(void) {
    u8 src[2][3][80], expected[2][160];
    GInit in[4];
    fill(VK_FORMAT_BC3_UNORM_BLOCK,(u8 *)src,sizeof src);
    for (int l = 0; l < 2; l++) {
        in[2*l] = (GInit){src[l],80,160};
        in[2*l+1] = (GInit){src[l][2],80,80};
        for (int y = 0; y < 3; y++) memcpy(expected[l]+64*y,src[l][y],y == 2 ? 32 : 64);
    }
    Soft s = {.one=160,.layers=2,.mips=2,.w=16,.he=8,.bb=16,.at={0,128}};
    u64 before = st_cold;
    bool good = cold_save(&s,in);
    if (good) {
        memset(src,0,sizeof src);
        good = raw_prepare(&s) && !s.cold && s.raw && st_cold == before;
    }
    if (good) for (int l = 0; l < 2; l++)
        good = good && !memcmp((const u8 *)s.rm.map+l*s.one,expected[l],sizeof expected[l]);
    ok(good,"BC CPU sang GPU đúng từng byte, bỏ đệm hàng, đủ lớp và mip");
    if (s.cold) cold_drop(&s);
    if (s.raw) { d->vkDestroyBuffer(d->h,s.raw,NULL); gpu_free(d,&s.rm); }
}
// Dạng lệnh do CopyTextureRegion phát ra. Chặn lần ghi cuối để kiểm tra cả
// trên Vulkan không đọc được ASTC. Phần nén và chép hàng vẫn chạy trên GPU.
static VkBuffer capture;
static VKAPI_ATTR void VKAPI_CALL capture_put(VkCommandBuffer cb, const VkCopyBufferToImageInfo2 *i) {
    const VkBufferImageCopy2 *r = i->pRegions;
    u32 side = block_side(find(i->dstImage)->codec);
    ok(i->regionCount == 1 && !r->imageOffset.x && !r->imageOffset.y &&
       r->imageExtent.width == 20 && r->imageExtent.height == 20, "mở rộng tới biên mip");
    u32 n = (20+side-1)/side;
    rows_copy(cb,i->srcBuffer,r->bufferOffset,n*16,n*n*16,capture,0,n*16,n*n*16,n*16,n,1);
}
static bool upload12(int codec) {
    VkFormat f = VK_FORMAT_BC3_UNORM_BLOCK;
    u8 src[400], expected[400];
    fill(f,src,sizeof src);
    if (!run_blocks(f,src,expected,codec,20,20)) return false;
    GTex *t = tex(40,40,1,f,G_SRV,G_DEFAULT,2,2,NULL);
    if (!t) return false;
    Soft *s = find(gtex_image(t));
    GpuMem mem = {0};
    VkCommandPool pool = VK_NULL_HANDLE;
    VkCommandPoolCreateInfo pi = SB(VkCommandPoolCreateInfo, COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = d->family);
    bool good = false;
    capture = VK_NULL_HANDLE;
    if (!s || !s->raw || d->vkCreateCommandPool(d->h,&pi,NULL,&pool) ||
        !buf_alloc(MEM_LIVE,4096,VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT|
                VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,&capture,&mem) || !mem.map) goto done;
    u8 *host = mem.map;
    memset(host,0xcc,4096);
    for (int y = 0; y < 5; y++) memcpy(host+512+y*256,src+y*80,80);
    VkCommandBuffer cb;
    VkCommandBufferAllocateInfo ai = SB(VkCommandBufferAllocateInfo, COMMAND_BUFFER_ALLOCATE_INFO, .commandPool=pool,.commandBufferCount=1);
    VkCommandBufferBeginInfo bi = SB(VkCommandBufferBeginInfo, COMMAND_BUFFER_BEGIN_INFO, .flags=0);
    if (d->vkAllocateCommandBuffers(d->h,&ai,&cb) || d->vkBeginCommandBuffer(cb,&bi)) goto done;
    VkBufferImageCopy2 r = SB(VkBufferImageCopy2, BUFFER_IMAGE_COPY_2, .bufferOffset=512,
        .bufferRowLength=64,.bufferImageHeight=20,.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,1,1,1},.imageExtent={20,20,1});
    VkCopyBufferToImageInfo2 up = SB(VkCopyBufferToImageInfo2, COPY_BUFFER_TO_IMAGE_INFO_2,
        .srcBuffer=capture,.dstImage=s->h,.dstImageLayout=VK_IMAGE_LAYOUT_GENERAL,.regionCount=1,.pRegions=&r);
    PFN_vkCmdCopyBufferToImage2 save_put = r_put;
    u8 saved = s->codec;
    s->codec = (u8)codec;
    r_put = capture_put;
    // Ghi đè một phần bằng dữ liệu khác, giữ nguyên hàng và cột đầu.
    for (int y = 1; y < 5; y++) {
        memcpy(host+2048+(y-1)*256,src+y*80+16,64);
        memset(host+512+y*256+16,0,64);
    }
    d->vkCmdCopyBufferToImage2(cb,&up);
    r.bufferOffset=2048; r.imageOffset=(VkOffset3D){4,4,0}; r.imageExtent=(VkExtent3D){16,16,1};
    d->vkCmdCopyBufferToImage2(cb,&up);
    r_put = save_put;
    s->codec = saved;
    r.bufferOffset=3072; r.imageOffset=(VkOffset3D){0}; r.imageExtent=(VkExtent3D){20,20,1};
    r.bufferRowLength=32;
    VkCopyImageToBufferInfo2 get = SB(VkCopyImageToBufferInfo2, COPY_IMAGE_TO_BUFFER_INFO_2,
        .srcImage=s->h,.srcImageLayout=VK_IMAGE_LAYOUT_GENERAL,.dstBuffer=capture,.regionCount=1,.pRegions=&r);
    d->vkCmdCopyImageToBuffer2(cb,&get);
    cold_read(cb,src+96,80,capture,3712,80,64,4);
    bar(cb,XF,VK_ACCESS_2_TRANSFER_WRITE_BIT,VK_PIPELINE_STAGE_2_HOST_BIT,VK_ACCESS_2_HOST_READ_BIT);
    VkCommandBufferSubmitInfo ci = SB(VkCommandBufferSubmitInfo, COMMAND_BUFFER_SUBMIT_INFO,.commandBuffer=cb);
    VkSubmitInfo2 si = SB(VkSubmitInfo2, SUBMIT_INFO_2,.commandBufferInfoCount=1,.pCommandBufferInfos=&ci);
    if (!sync_mem(&mem,true) || d->vkEndCommandBuffer(cb) ||
        d->vkQueueSubmit2(d->queue,1,&si,VK_NULL_HANDLE) || d->vkQueueWaitIdle(d->queue) ||
        !sync_mem(&mem,false)) goto done;
    u32 n = (20+block_side(codec)-1)/block_side(codec);
    good = !memcmp(host,expected,n*n*16);
    for (int y = 0; good && y < 5; y++)
        good = !memcmp(host+3072+y*128,src+y*80,80) && host[3072+y*128+80] == 0xcc;
    for (int y = 0; good && y < 4; y++)
        good = !memcmp(host+3712+y*80,src+96+y*80,64) && host[3712+y*80+64] == 0xcc;
done:
    if (pool) d->vkDestroyCommandPool(d->h,pool,NULL);
    if (capture) { d->vkDestroyBuffer(d->h,capture,NULL); gpu_free(d,&mem); }
    gtex_free(t);
    gfx_finish(g);
    return good;
}
static void target_test(void) {
    VkImageCreateInfo ci = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
        .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = {1024,1024,1}, .mipLevels = 1,
        .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT };
    u8 before = vg_opt[OPT_MEM_RT_POOL];
    vg_opt[OPT_MEM_RT_POOL] = 1;
    for (int j = 0; j < 2; j++) {
        VkImage image = VK_NULL_HANDLE;
        if (d->vkCreateImage(d->h, &ci, NULL, &image)) { ok(false, "tạo đích màu"); break; }
        VkMemoryDedicatedRequirements ded = { .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS };
        VkMemoryRequirements2 req = { .sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, .pNext = &ded };
        VkImageMemoryRequirementsInfo2 info = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2, NULL, image };
        d->vkGetImageMemoryRequirements2(d->h, &info, &req);
        GpuMem m = {0};
        if (vram_pool(true, ded.requiresDedicatedAllocation)) {
            bool got = gpu_target(d, &req.memoryRequirements, true, image, &m);
            ok(got, "cấp lại đích màu");
            if (got) {
                VkBindImageMemoryInfo bind = { VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_INFO, NULL, image, m.mem, m.off };
                ok(!(m.off % req.memoryRequirements.alignment) &&
                   !d->vkBindImageMemory2(d->h, 1, &bind), "gắn đúng căn lề");
            }
        }
        d->vkDestroyImage(d->h, image, NULL);
        if (m.block) gpu_free(d, &m);
    }
    vg_opt[OPT_MEM_RT_POOL] = before;
}
static void stream_test(void) {
    u8 before = vg_opt[OPT_MEM_BC_MIP], patch = vg_opt[OPT_MEM_UP_PATCH];
    vg_opt[OPT_MEM_BC_MIP] = vg_opt[OPT_MEM_UP_PATCH] = 1;
    const VkFormat f = VK_FORMAT_BC3_UNORM_BLOCK;
    GTex *t = tex(256,256,1,f,G_SRV,G_DEFAULT,4,2,NULL);
    GTex *st = tex(64,64,1,f,0,G_STAGING,1,1,NULL);
    Soft *s = t ? find(gtex_image(t)) : NULL;
    u8 src[4096];
    fill(f,src,sizeof src);
    bool good = s && s->parts && !s->parts[0].h && !s->parts[2].h && st;
    ok(good, "chưa cấp các mip BC");
    if (good) {
        gfx_update_tex(g,t,2,1,NULL,NULL,src,256,sizeof src);
        gfx_copy_tex(g,st,0,0,(VkOffset3D){0},t,2,1,(VkOffset3D){0},(VkExtent3D){64,64,1});
        void *map = NULL;
        u32 row, slice;
        good = gfx_map_tex(g,st,0,0,0,false,&map,&row,&slice);
        for (u32 y = 0; good && y < 16; y++)
            good = !memcmp((u8 *)map+y*row,src+y*256,256);
        ok(good && s->parts[2].h && !s->parts[0].h && !s->parts[1].h && !s->parts[3].h,
           "đọc đúng lớp 1, chỉ cấp mip 2");
        if (map) gfx_unmap_tex(g,st,0,0);
    }
    if (st) gtex_free(st);
    if (t) gtex_free(t);
    GBuf *b = gbuf_new(d,sizeof src,G_VERTEX,G_DEFAULT,src);
    GBuf *readback = gbuf_new(d,sizeof src,0,G_STAGING,NULL);
    void *data = NULL;
    if (b && readback) {
        memset(src+128,0x6b,512);
        gfx_update_buf(g,b,128,512,src+128);
        gfx_copy_buf(g,readback,0,b,0,sizeof src);
    }
    ok(b && readback && gfx_map_buf(g,readback,0,false,&data) && !memcmp(data,src,sizeof src),
       "sửa giữa buffer trước lần dùng đầu giữ nguyên hai đầu");
    if (data) gfx_unmap_buf(g,readback);
    if (readback) gbuf_free(readback);
    if (b) gbuf_free(b);
    gfx_finish(g);
    vg_opt[OPT_MEM_BC_MIP] = before;
    vg_opt[OPT_MEM_UP_PATCH] = patch;
}

static void config_test(void) {
    char presets[] = "tat;bat;cao", old[] = "gpu.astc=1", high[] = "gpu.astc=3;bat;cao", invalid[] = "gpu.astc=10;gpu.astc=-2;gpu.astc";
    opt_live(presets); ok(!opt_on(OPT_GPU_CHEAP),"nén rẻ chỉ bật riêng"); ok(!opt_on(OPT_GPU_SMOOTH),"nạp đều chỉ bật riêng"); ok(!opt_compression(), "bat và cao không bật nén");
    ok(!opt_on(OPT_GPU_BC_FILE) && !opt_on(OPT_MEM_PAGES) && !opt_on(OPT_GPU_BC_COLD), "bat và cao không tự bật BC nguội");
    for (int k = OPT_MEM_BC_MIP; k <= OPT_MEM_UP_PATCH; k++) {
        bool def, live;
        const char *name;
        opt_info(k, &name, &def, &live);
        bool want = k == OPT_VRAM_STREAM; // lưu nền bản BC gốc là mặc định
        ok(def == want && !live && opt_find(name) == k && (want || !opt_on(k)), "GPU v2/v3 chỉ bật riêng lúc khởi động");
    }
    char cold[] = "gpu.bcnguoi=1", reset[] = "tat";
    opt_live(cold); ok(opt_on(OPT_GPU_BC_COLD), "bật BC nguội riêng");
    opt_live(reset); ok(!opt_on(OPT_GPU_BC_COLD), "tat bỏ BC nguội");
    opt_live(old); ok(opt_compression() == 1, "cấu hình cũ");
    opt_live(high); opt_live(invalid); ok(opt_compression() == 3, "không đổi mức đã chọn");
    static Dev caps;
    caps.vkGetPhysicalDeviceFormatProperties2 = test_features;
    VkImageCreateInfo i = { .imageType = VK_IMAGE_TYPE_2D, .extent = {512,512,1}, .mipLevels = 1, .format = VK_FORMAT_BC3_UNORM_BLOCK,
        .usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT };
    ok(codec_for(&caps,&i,true,3) == PLAIN, "thiếu ASTC");
    caps.f.textureCompressionASTC_LDR = 1;
    ok(codec_for(&caps,&i,true,3) == ASTC8 && codec_for(&caps,&i,false,3) == ASTC8, "ảnh cập nhật 8x8");
    ok(codec_for(&caps,&i,false,2) == ASTC6 && codec_for(&caps,&i,false,1) == ASTC4, "mức 1 và 2");
    missing[0] = VK_FORMAT_ASTC_8x8_UNORM_BLOCK;
    ok(codec_for(&caps,&i,false,3) == ASTC6,"thiếu 8x8 lùi về 6x6");
    missing[1] = VK_FORMAT_ASTC_6x6_UNORM_BLOCK;
    ok(codec_for(&caps,&i,false,3) == ASTC4,"thiếu cả hai lùi về 4x4");
    missing[0] = missing[1] = VK_FORMAT_UNDEFINED;
    i.flags = VK_IMAGE_CREATE_SPARSE_BINDING_BIT;
    ok(!codec_for(&caps,&i,false,3), "ảnh thưa");
    i.flags = VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT;
    ok(!codec_for(&caps,&i,false,3), "typeless tự do");
    i.flags = 0;
    i.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    ok(!codec_for(&caps,&i,false,3), "UAV");
    i.usage &= ~VK_IMAGE_USAGE_STORAGE_BIT;
    i.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    ok(!codec_for(&caps,&i,false,3), "render target");
    i.usage &= ~VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    i.usage &= ~VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    ok(codec_for(&caps,&i,false,3) == ASTC4, "không có bản gốc giữ lưới BC");
    ok(codec_for(&caps,&i,true,3) == ASTC8, "bất biến không cần đọc lại");
    i.usage |= VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    i.mipLevels = 2; ok(codec_for(&caps,&i,true,3) == ASTC8, "chuỗi mip");
    i.mipLevels = 1; i.extent.width--; ok(codec_for(&caps,&i,true,3) == ASTC8, "ảnh nhỏ");
    i.format = VK_FORMAT_BC5_SNORM_BLOCK; ok(codec_for(&caps,&i,true,2) == PLAIN, "thiếu ETC2");
    caps.f.textureCompressionETC2 = 1; ok(codec_for(&caps,&i,true,2) == EAC, "có ETC2");
    i.imageType = VK_IMAGE_TYPE_3D; ok(codec_for(&caps,&i,true,3) == PLAIN, "ảnh 3D");
}
static void measure(bool soft) {
    static const VkFormat f[] = { VK_FORMAT_BC1_RGBA_UNORM_BLOCK, VK_FORMAT_BC3_UNORM_BLOCK, VK_FORMAT_BC5_UNORM_BLOCK, VK_FORMAT_BC6H_UFLOAT_BLOCK, VK_FORMAT_BC7_UNORM_BLOCK }; static const char *n[] = { "BC1", "BC3", "BC5", "BC6H", "BC7" };
    for (u32 s = 1024; s <= 4096; s *= 4) for (int k = 0; k < 5; k++) {
        u32 b = bc_bytes(f[k]), row = s / 4 * b; size_t z = (size_t)row * (s / 4); u8 *p = malloc(z), *o = malloc((size_t)s * s * 8); if (!p || !o) return; fill(f[k], p, z); GInit in = { p, row, (u32)z }; double c1 = 0, c4 = 0; if (soft) { double t = ms(); bc_decode(f[k], p, row, s, s, o, (u64)s * bc_texel(f[k]), 1); c1 = ms() - t; t = ms(); bc_decode(f[k], p, row, s, s, o, (u64)s * bc_texel(f[k]), 4); c4 = ms() - t; }
        u64 m0 = dvk_memory_used(); double t = ms(); GTex *x = tex(s, s, 1, f[k], G_SRV, G_DEFAULT, 1, 1, &in); static float px[W * H * 4]; see(x, f[k], 0, 0, false, px, W, H); gfx_finish(g); t = ms() - t; u64 q[6]; bc_stats(q);
        printf("%s %-5s %4u: %7.1f ms nạp, GPU giữ %6.1f MB (byte BC %5.1f MB, bản gốc giữ kèm %5.1f MB)", soft ? "mở  " : "thật", n[k], s, t, (double)(soft ? q[1] : z) / 1048576., (double)z / 1048576., (double)(soft ? q[2] : 0) / 1048576.); if (soft) printf("; CPU một luồng %.1f ms, bốn luồng %.1f ms", c1, c4); printf("\n"); (void)m0; gtex_free(x); gfx_finish(g); free(p); free(o);
    }
}
int main(int n, char **a) {
    setvbuf(stdout, NULL, _IOLBF, 0);
    const char *part = getenv("BC_THU_LUOT"), *tmp = getenv("BC_THU_DIR");
    if (part && (!tmp || strlen(tmp) >= sizeof dir)) return 2;
    snprintf(dir, sizeof dir, "%s", part ? tmp : "/tmp/bc_thu.XXXXXX");
    if (part) { opt_init();
        snprintf(vg_root, sizeof vg_root, "%s", dir); d = dev_get(); if (!d) { printf("máy không có Vulkan 1.3\n"); return 77; }
        if (*part == '0' && !d->bc) { puts("Bỏ qua đối chiếu driver vì GPU không đọc BC"); return 78; }
        g = gfx_new(d); if (!g) return 2;
        const bool soft = *part == '1'; if (n > 1 && !strcmp(a[1], "do")) { measure(soft); return 0; }
        if (*part != '0' && (d->bc || dv != d)) { puts("HỎNG  chưa cài lớp mở BC"); return 2; }
        if (*part == '2') {
            ok(!opt_on(OPT_GPU_BC_COLD), "mặc định tắt BC nguội");
            astc(); cheap_quality(); levels(); normal_candidate(); cold_test(); file_test(); batch_test(); target_test();
            copy_levels(); cube_levels(false); cube_levels(true); copy_levels();
            vg_opt[OPT_GPU_BC_COLD] = 0;
            ok(upload12(ASTC6),"D3D12 upload 6x6");
            ok(upload12(ASTC8),"D3D12 upload 8x8");
            stream_test();
            config_test();
            u64 q[6]; bc_stats(q);
            ok(!q[5],"không hụt bản BC");
            printf("lượt ASTC: %d phép thử, %d sai\n", checks, fails);
            return fails != 0;
        }
        char p[128]; snprintf(p, sizeof p, "%s/%s", dir, part); child(p, soft); printf("lượt %s: %d phép thử, %d sai\n", soft ? "mở nén" : "ảnh BC thật", checks, fails); fflush(stdout); return fails != 0;
    }
    if (!mkdtemp(dir)) return 2;
    setenv("BC_THU_DIR", dir, 1);
    int bad = 0;
    bool native = true;
    for (int k = 0; k < (n < 2 ? 3 : 2); k++) {
        setenv("BC_THU_LUOT", ((const char *[]){"0","1","2"})[k], 1);
        setenv("VIGIL_VK_NOBC", k ? "1" : "0", 1);
        setenv("VIGIL_OPT", k == 2 ? "gpu.astc=1" : "gpu.astc=0", 1);
        pid_t c = fork();
        if (c < 0) { perror("fork"); return 2; }
        if (!c) { execv("/proc/self/exe", a); _exit(2); }
        int st;
        while (waitpid(c,&st,0) < 0) if (errno != EINTR) { perror("waitpid"); return 2; }
        if (WIFSIGNALED(st)) printf("HỎNG  BC_THU_LUOT=%d tín hiệu %d\n",k,WTERMSIG(st));
        if (WIFEXITED(st) && WEXITSTATUS(st) == 77) return bad ? 1 : 77;
        if (!k && WIFEXITED(st) && WEXITSTATUS(st) == 78) { native = false; continue; }
        bad |= st;
    }
    if (!native) return bad != 0;
    if (n > 1 && !strcmp(a[1], "do")) return bad != 0;
    char p[128]; FILE *f[2]; for (int k = 0; k < 2; k++) { snprintf(p, sizeof p, "%s/%d", dir, k); f[k] = fopen(p, "rb"); if (!f[k]) return 2; }
    size_t per = 0; for (int m = 0; m < 8; m++) per += (size_t)MAX(W >> m, 1) * MAX(H >> m, 1) * 2; per += W * H * 4;
    for (int k = 0; k < NF; k++) {
        double most = 0; size_t diff = 0, first = 0; bool sn = strstr(fm[k].n, "SNORM"), fl = strstr(fm[k].n, "BC6H"); for (size_t i = 0; i < per; i++) { float x[2][4]; if (fread(x[0], 16, 1, f[0]) != 1 || fread(x[1], 16, 1, f[1]) != 1) { printf("HỎNG  thiếu số liệu\n"); return 1; }
            for (int j = 0; j < 4; j++) { double e = fl ? (memcmp(&x[0][j], &x[1][j], 4) ? isnan(x[0][j]) && isnan(x[1][j]) ? 0 : fabs((double)x[0][j] - x[1][j]) : 0) : fabs((double)x[0][j] - x[1][j]) * (sn ? 127 : 255); if (strstr(fm[k].n, "sRGB")) e = e < 0.02 ? 0 : e < 2.4 ? fmin(e, fm[k].tol) : e; if (e > 0.01) { if (!diff) first = i; diff++; } if (e > most) most = e; } }
        printf("%-10s so với driver: lệch lớn nhất %.3g, %zu/%zu số khác", fm[k].n, most, diff, per * 4); if (diff) printf(", đầu tiên ở điểm %zu", first); printf("\n"); checks++; if (most > fm[k].tol + 0.01) { bad = 1; fails++; printf("HỎNG  %s\n", fm[k].n); }
    }
    printf("so sánh: %d phép thử, %d sai\n", checks, fails); return bad != 0;
}
