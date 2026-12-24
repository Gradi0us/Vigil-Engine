// Thử d3d_bc.c: mở ảnh BC1 tới BC7 trên GPU rồi so với driver đọc thẳng ảnh BC, và với bản mở bằng CPU. Chạy chính nó hai lần: một lần VIGIL_VK_NOBC=1.
// Dựng: gcc -std=gnu11 -O2 -g -I. -I../core -o /tmp/bc_thu tests/bc_thu.c d3d_gfx.c d3d_vk.c toi_uu.c bo_nho.c -lm -lpthread -ldl -no-pie -Wl,--unresolved-symbols=ignore-all
// Chạy: VK_DRIVER_FILES=.../lvp_icd.json /tmp/bc_thu [do]      "do": đo thời gian và bộ nhớ
#include "../d3d_bc.c" // cần vài hàm trong của nó để thử bộ nén ASTC mà không cần GPU đọc được ASTC
#include "../toi_uu.h"
#include <math.h>
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>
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
static bool to_astc(VkFormat f, const u8 *bc, u8 *out) { // chạy đúng chương trình compute của engine, lấy khối ASTC ra
    static VkBuffer a, b; static GpuMem ma, mb; static VkCommandPool pool; const u32 bb = bc_bytes(f); const VkBufferUsageFlags use = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT; if (!a && (!buf_new(W * H, use, &a, &ma) || !buf_new(W * H, use, &b, &mb))) return false;
    VkPipeline p = pipe_get(kind_of(f) + NKIND); if (!p || !ma.map || !mb.map) return false;
    if (!pool) { VkCommandPoolCreateInfo i = SB(VkCommandPoolCreateInfo, COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = d->family); d->vkCreateCommandPool(d->h, &i, NULL, &pool); }
    memcpy(ma.map, bc, W / 4 * (H / 4) * bb); VkCommandBufferAllocateInfo ai = SB(VkCommandBufferAllocateInfo, COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .commandBufferCount = 1); VkCommandBuffer cb; d->vkAllocateCommandBuffers(d->h, &ai, &cb); VkCommandBufferBeginInfo bi = SB(VkCommandBufferBeginInfo, COMMAND_BUFFER_BEGIN_INFO, .flags = 0); d->vkBeginCommandBuffer(cb, &bi);
    Push u = { addr(a), addr(b), W / 4, H / 4, W / 4 * bb, 0, W / 4 * 16, 0 }; d->vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, p); d->vkCmdPushConstants(cb, lay, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof u, &u); d->vkCmdDispatch(cb, (W / 4 + 7) / 8, (H / 4 + 7) / 8, 1); bar(cb, CS, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT); d->vkEndCommandBuffer(cb);
    VkCommandBufferSubmitInfo ci = SB(VkCommandBufferSubmitInfo, COMMAND_BUFFER_SUBMIT_INFO, .commandBuffer = cb); VkSubmitInfo2 si = SB(VkSubmitInfo2, SUBMIT_INFO_2, .commandBufferInfoCount = 1, .pCommandBufferInfos = &ci); if (d->vkQueueSubmit2(d->queue, 1, &si, VK_NULL_HANDLE)) return false;
    d->vkQueueWaitIdle(d->queue); memcpy(out, mb.map, W * H); return true;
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
            bc_decode(k[q].f, bc, W / 4 * b, W, H, ref[0][0], W * 4, 1); static u8 as[W * H], got[H][W][4]; if (!to_astc(k[q].f, bc, as)) { ok(false, "chạy bộ nén ASTC"); return; }
            u32 broken = 0; for (u32 y = 0; y < H; y += 4) for (u32 x = 0; x < W; x += 4) { u8 o[64] = { 0 }; broken += !astc_block(as + (y / 4 * (W / 4) + x / 4) * 16, o); for (u32 i = 0; i < 16; i++) memcpy(got[y + i / 4][x + i % 4], o + i * 4, 4); } ok(!broken, "khối ASTC đúng khuôn");
            for (u32 i = 0; i < W * H * 4; i++) { int d = abs(((u8 *)got)[i] - ((u8 *)ref)[i]), e = ((u8 *)ref)[i] - ((u8 *)src)[i]; if (d > most) most = d; sum += d * d; orig += e * e; n++; }
        }
        printf("gpu.astc %-16s so với BC mở đúng: PSNR %.1f dB, lệch lớn nhất %d/255 (chính BC so với ảnh gốc: %.1f dB)\n", k[q].n, 10 * log10(65025. / (sum / (double)n + 1e-9)), most, 10 * log10(65025. / (orig / (double)n + 1e-9))); ok(sum / (double)n < 65025. / 1000, "PSNR trên 30 dB");
    }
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
    setvbuf(stdout, NULL, _IOLBF, 0); const char *part = getenv("BC_THU_LUOT"); snprintf(dir, sizeof dir, "%s", part ? getenv("BC_THU_DIR") : "/tmp/bc_thu.XXXXXX");
    if (part) { opt_init();
        snprintf(vg_root, sizeof vg_root, "%s", dir); d = dev_get(); if (!d) { printf("máy không có Vulkan 1.3\n"); return 77; }
        g = gfx_new(d); if (!g) return 2;
        const bool soft = *part == '1'; if (n > 1 && !strcmp(a[1], "do")) { measure(soft); return 0; }
        if (*part == '2') { astc(); u64 q[6]; bc_stats(q); printf("lượt ASTC: %d phép thử, %d sai\n", checks, fails); return fails != 0; }
        char p[128]; snprintf(p, sizeof p, "%s/%s", dir, part); child(p, soft); printf("lượt %s: %d phép thử, %d sai\n", soft ? "mở nén" : "ảnh BC thật", checks, fails); fflush(stdout); return fails != 0;
    }
    if (!mkdtemp(dir)) return 2;
    setenv("BC_THU_DIR", dir, 1); int bad = 0; for (int k = 0; k < 2; k++) { setenv("BC_THU_LUOT", k ? "1" : "0", 1); setenv("VIGIL_VK_NOBC", k ? "1" : "0", 1); pid_t c = fork(); if (!c) { execv("/proc/self/exe", a); _exit(2); } int st = 0; waitpid(c, &st, 0); bad |= st; if (WIFEXITED(st) && WEXITSTATUS(st) == 77) return 77; }
    if (n < 2) { setenv("BC_THU_LUOT", "2", 1); setenv("VIGIL_OPT", "gpu.astc=1", 1); pid_t c = fork(); if (!c) { execv("/proc/self/exe", a); _exit(2); } int st = 0; waitpid(c, &st, 0); bad |= st; }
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
