// Đo từng lớp tối ưu GPU trên một khung hình giống game thật, và kiểm hình không đổi: bóng đổ, depth trước, màu, kính, giao diện, cập nhật dữ liệu giữa lượt vẽ, truy vấn, tính toán.
// Dựng: gcc -std=gnu11 -O1 -g -I. -I../core -o /tmp/gfx_lop tests/gfx_lop.c tests/gfx_soat.c d3d_gfx.c d3d_vk.c d3d_bc.c toi_uu.c -lm -lpthread -ldl -no-pie -Wl,--unresolved-symbols=ignore-all,--wrap=gpu_alloc
// Chạy: gfx_lop (mọi công tắc theo VIGIL_OPT) hoặc gfx_lop bang (tự chạy lại với từng công tắc, in bảng)
#include "../d3d.h"
#include "../toi_uu.h"
#include <time.h>
#include <unistd.h>
#include <sys/wait.h>
char vg_root[1024]; bool trace_api; __thread Thread *self; void log_api(const char *f, ...) { (void)f; }
int gfx_soat_errors(void); void gfx_stats(const GCtx *g, u64 out[20]); void gfx_discard(GCtx *g, GTex *t, GView *v); void gfx_flush_soft(GCtx *g);
static Dev *d; static GCtx *g; static char dir[64];
static GShader *sh(int stage, const char *src, const ShRes *r, int n) {
    static const char *ext[] = { "vert", "tesc", "tese", "geom", "frag", "comp" }; static int id; char a[96], b[96], cmd[500]; snprintf(a, sizeof a, "%s/s%d.%s", dir, id, ext[stage]); snprintf(b, sizeof b, "%s/s%d.spv", dir, id++);
    FILE *f = fopen(b, "rb"); // lần chạy trước đã dựng thì dùng lại
    if (!f) { f = fopen(a, "w"); if (!f) return NULL; fprintf(f, "#version 460\n%s", src); fclose(f); snprintf(cmd, sizeof cmd, "glslangValidator -V --target-env vulkan1.3 -o %s %s > %s/log || cat %s/log", b, a, dir, dir); if (system(cmd)) return NULL; f = fopen(b, "rb"); if (!f) return NULL; }
    static u32 code[65536]; Shader s = { .stage = stage, .res = (ShRes *)r, .res_n = n }; s.words = fread(code, 4, 65536, f); fclose(f); s.code = code; return gshader_new(d, &s);
}
enum { W = 960, H = 540, SM = 512 };
static GTex *tex(u32 w, u32 h, VkFormat f, u32 use) { GTexDesc t = { .w = w, .h = h, .depth = 1, .layers = 1, .mips = 1, .samples = 1, .type = 2, .fmt = f, .use = use, .usage = G_DEFAULT }; return gtex_new(d, &t, NULL); }
static GView *view(GTex *t, u32 use, bool ro) { GViewDesc v = { .tex = t, .type = VK_IMAGE_VIEW_TYPE_2D, .fmt = gtex_desc(t)->fmt, .mips = 1, .layers = 1, .read_depth = ro }; return gview_new(d, &v, use); }
static void quad(GBuf *cb, float x0, float y0, float x1, float y1, float z) { float *p; gfx_map_buf(g, cb, 3, false, (void **)&p); float v[8] = { x0, y0, x1, y1, z }; memcpy(p, v, sizeof v); gfx_unmap_buf(g, cb); gfx_draw(g, 4, 1, 0, 0); }
static u64 cpu_ns(void) { struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t); return (u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec; }
static u64 wall_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec; }
static int run(FILE *out) {
    snprintf(dir, sizeof dir, "/tmp/gfx_lop.%d", (int)getuid()); char cmd[128]; snprintf(cmd, sizeof cmd, "mkdir -p %s/ProgramData", dir); setenv("MESA_SHADER_CACHE_DISABLE", "true", 0); // kho riêng của Mesa che mất số đo if (system(cmd)) return 2;
    snprintf(vg_root, sizeof vg_root, "%s", dir); d = dev_get(); if (!d) return 77; g = gfx_new(d); if (!g) return 2;
    const ShRes cb0 = { .cls = RES_CBV, .size = 2, .count = 1 }, two[] = { { .cls = RES_CBV, .size = 1, .count = 1 }, { .cls = RES_SRV, .dim = DIM_2D, .count = 1 }, { .cls = RES_SRV, .dim = DIM_2D, .reg = 1, .count = 1 }, { .cls = RES_SRV, .dim = DIM_STRUCT, .reg = 2, .size = 16, .count = 1 }, { .cls = RES_SAMPLER, .count = 1 } };
    GShader *vs = sh(SH_VS, "layout(set=1,binding=0) uniform B{vec4 r; vec4 z;}; layout(location=0) out vec2 uv; void main(){ uv=vec2(gl_VertexIndex&1,gl_VertexIndex>>1); gl_Position=vec4(mix(r.xy,r.zw,uv),z.x,1);}", &cb0, 1);
    GShader *lit = sh(SH_PS, "layout(set=0,binding=0) uniform B{vec4 c;}; layout(set=0,binding=32) uniform texture2D a; layout(set=0,binding=33) uniform texture2D b; layout(set=0,binding=34) readonly buffer S{vec4 s[];}; layout(set=0,binding=16) uniform sampler sm; layout(location=0) in vec2 uv; layout(location=0) out vec4 o; void main(){ o=c*(0.5+0.5*texture(sampler2D(a,sm),uv))+0.25*texture(sampler2D(b,sm),uv).rrrr+s[1]*0.1; }", two, 5);
    GShader *flat = sh(SH_PS, "layout(set=0,binding=0) uniform B{vec4 c;}; layout(location=0) out vec4 o; void main(){ o=c; }", &(ShRes){ .cls = RES_CBV, .size = 1, .count = 1 }, 1);
    const ShRes cr[] = { { .cls = RES_UAV, .dim = DIM_2D, .written = 1, .count = 1 }, { .cls = RES_SRV, .dim = DIM_2D, .count = 1 } }; GShader *cs = sh(SH_CS, "#extension GL_EXT_samplerless_texture_functions : require\nlayout(local_size_x=8,local_size_y=8) in; layout(set=0,binding=160,rgba8) uniform writeonly image2D o; layout(set=0,binding=32) uniform texture2D t; void main(){ imageStore(o,ivec2(gl_GlobalInvocationID.xy),texelFetch(t,ivec2(gl_GlobalInvocationID.xy)*4,0).gbra); }", cr, 2);
    if (!vs || !lit || !flat || !cs) return 2;
    usleep(700000); // màn hình nạp: game tạo shader trước khi vẽ một lúc
    GTex *col = tex(W, H, VK_FORMAT_R8G8B8A8_UNORM, G_RT | G_SRV), *dep = tex(W, H, VK_FORMAT_D32_SFLOAT, G_DEPTH | G_SRV), *shw = tex(SM, SM, VK_FORMAT_D32_SFLOAT, G_DEPTH | G_SRV), *atlas = tex(64, 64, VK_FORMAT_R8G8B8A8_UNORM, G_SRV), *post = tex(W / 4, H / 4, VK_FORMAT_R8G8B8A8_UNORM, G_UAV | G_SRV), *back = tex(W, H, VK_FORMAT_R8G8B8A8_UNORM, G_RT | G_SRV | G_UAV), *sky = tex(W, H, VK_FORMAT_R8G8B8A8_UNORM, G_RT | G_SRV | G_UAV | G_MUTABLE);
    GView *cr0 = view(col, G_RT, false), *cs0 = view(col, G_SRV, false), *dz = view(dep, G_DEPTH, false), *sz = view(shw, G_DEPTH, false), *ss = view(shw, G_SRV, false), *as = view(atlas, G_SRV, false), *pu = view(post, G_UAV, false), *ps = view(post, G_SRV, false), *br = view(back, G_RT, false), *kr = view(sky, G_RT, false), *ks = view(sky, G_SRV, false);
    GBuf *cb = gbuf_new(d, 32, G_CONST, G_DYNAMIC, NULL), *pc = gbuf_new(d, 16, G_CONST, G_DEFAULT, NULL), *st = gbuf_new(d, 4096, G_SRV, G_DEFAULT, NULL); GView *sv = gview_new(d, &(GViewDesc){ .buf = st }, G_SRV); GQuery *q[4]; for (int k = 0; k < 4; k++) q[k] = gquery_new(d, k == 3 ? Q_EVENT : k ? Q_TIMESTAMP : Q_OCCLUSION);
    VkSamplerCreateInfo si = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .maxLod = 16 }; GSamp *smp = gsamp_new(d, &si, NULL); static u32 px[4096]; GDepth on = { .test = true, .write = true, .cmp = VK_COMPARE_OP_LESS_OR_EQUAL, .rmask = 255, .wmask = 255 }, ro = on, off = { .cmp = VK_COMPARE_OP_ALWAYS, .rmask = 255, .wmask = 255 }; ro.write = false;
    GBlend opaque = { .sample_mask = ~0u }, alpha; for (int k = 0; k < 8; k++) opaque.rt[k].mask = 15;
    alpha = opaque; alpha.rt[0].on = true; alpha.rt[0].src = VK_BLEND_FACTOR_SRC_ALPHA; alpha.rt[0].dst = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; alpha.rt[0].srca = VK_BLEND_FACTOR_ONE; alpha.rt[0].dsta = VK_BLEND_FACTOR_ZERO;
    gfx_shader(g, SH_VS, vs); gfx_cbuf(g, SH_VS, 0, cb, 0, 0); gfx_cbuf(g, SH_PS, 0, pc, 0, 0); gfx_topology(g, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, 0, false); gfx_raster(g, &(GRaster){ .depth_clip = 1 }); gfx_sampler(g, SH_PS, 0, smp);
    enum { FRAMES = 40, SKIP = 10 }; u64 a[20], z[20], cpu = 0, worst = 0, first = 0;
    for (int f = 0; f < FRAMES; f++) {
        if (f == SKIP) { gfx_finish(g); gfx_stats(g, a); cpu = cpu_ns(); }
        u64 t0 = wall_ns(); GView *none = NULL; float c[4]; for (int k = 0; k < 4096; k++) px[k] = 0xff000000u | (u32)(k * 77 + f * 5);
        // bóng đổ
        gfx_srv(g, SH_PS, 1, NULL); gfx_viewports(g, &(VkViewport){ 0, 0, SM, SM, 0, 1 }, 1); gfx_targets(g, &none, 0, sz); gfx_clear_depth(g, sz, VK_IMAGE_ASPECT_DEPTH_BIT, 1, 0, NULL, 0); gfx_depth(g, &on); gfx_shader(g, SH_PS, NULL); gfx_blend(g, &opaque);
        for (int k = 0; k < 20; k++) quad(cb, -1 + (float)k / 10, -.5f, -.95f + (float)k / 10, .5f, (float)k / 25);
        // trời: đích riêng, rồi depth trước, rồi màu
        gfx_viewports(g, &(VkViewport){ 0, 0, W, H, 0, 1 }, 1); gfx_targets(g, &kr, 1, NULL); gfx_clear_color(g, kr, &(VkClearColorValue){ .float32 = { .1f, .2f, .4f, 1 } }, NULL, 0); gfx_shader(g, SH_PS, flat); c[0] = .3f; c[1] = .1f; c[2] = (float)f / 60; c[3] = 1; gfx_update_buf(g, pc, 0, 16, c); gfx_depth(g, &off); quad(cb, -1, 0, 1, 1, 0);
        gfx_targets(g, &none, 0, dz); gfx_clear_color(g, cr0, &(VkClearColorValue){ .float32 = { 0, 0, 0, 1 } }, NULL, 0); gfx_clear_depth(g, dz, VK_IMAGE_ASPECT_DEPTH_BIT, 1, 0, NULL, 0); gfx_depth(g, &on); gfx_shader(g, SH_PS, NULL);
        for (int k = 0; k < 30; k++) quad(cb, -1 + (float)(k % 10) / 5, -1 + (float)(k / 10) * .6f, -.85f + (float)(k % 10) / 5, -.5f + (float)(k / 10) * .6f, .2f + (float)k / 50);
        gfx_targets(g, &cr0, 1, dz); gfx_shader(g, SH_PS, flat); gfx_query_begin(g, q[0]); gfx_query_end(g, q[1]);
        for (int k = 0; k < 30; k++) {
            if (k == 10) { gfx_shader(g, SH_PS, lit); gfx_srv(g, SH_PS, 0, as); gfx_srv(g, SH_PS, 1, ss); gfx_srv(g, SH_PS, 2, sv); } // tới giờ mới đọc bóng đổ
            if (k == 5) { gfx_update_tex(g, atlas, 0, 0, NULL, NULL, px, 256, 16384); }
            if (k == 15 || k == 20) { float s4[4] = { (float)k / 30, .5f, .2f, 0 }; gfx_update_buf(g, st, 16, 16, s4); } // sửa một mẩu buffer đang dùng
            if (k == 25) { gfx_query_end(g, q[3]); gfx_query_end(g, q[2]); }
            c[0] = (float)k / 30; c[1] = 1 - c[0]; c[2] = .5f; gfx_update_buf(g, pc, 0, 16, c);
            quad(cb, -1 + (float)(k % 10) / 5, -1 + (float)(k / 10) * .6f, -.85f + (float)(k % 10) / 5, -.5f + (float)(k / 10) * .6f, .2f + (float)k / 50);
        }
        gfx_query_end(g, q[0]);
        // thu nhỏ bằng compute, chương trình gọi Flush, rồi kính trong suốt đọc depth
        gfx_targets(g, &none, 0, NULL); gfx_shader(g, SH_CS, cs); gfx_uav(g, SH_CS, 0, pu); gfx_srv(g, SH_CS, 0, cs0); gfx_dispatch(g, W / 32, H / 32, 1); gfx_uav(g, SH_CS, 0, NULL); gfx_srv(g, SH_CS, 0, NULL); gfx_flush_soft(g);
        gfx_targets(g, &cr0, 1, dz); gfx_depth(g, &ro); gfx_blend(g, &alpha); gfx_srv(g, SH_PS, 0, ks); gfx_srv(g, SH_PS, 1, ps); c[3] = .5f; gfx_update_buf(g, pc, 0, 16, c); for (int k = 0; k < 10; k++) quad(cb, -.9f + (float)k / 6, -.3f, -.8f + (float)k / 6, .3f, .3f);
        gfx_discard(g, dep, NULL);
        // chép sang màn hình rồi vẽ giao diện, depth vẫn còn gắn mà không ai dùng
        gfx_copy_tex(g, back, 0, 0, (VkOffset3D){ 0 }, col, 0, 0, (VkOffset3D){ 0 }, (VkExtent3D){ W, H, 1 }); gfx_targets(g, &br, 1, dz); gfx_depth(g, &off); gfx_srv(g, SH_PS, 0, as); gfx_srv(g, SH_PS, 1, NULL);
        for (int k = 0; k < 20; k++) { if (k == 10) { px[7] = (u32)f; gfx_update_tex(g, sky, 0, 0, &(VkOffset3D){ 4, 4, 0 }, &(VkExtent3D){ 8, 8, 1 }, px, 32, 256); } quad(cb, -.9f + (float)k / 12, .8f, -.85f + (float)k / 12, .9f, 0); }
        gfx_blend(g, &opaque); gfx_present(g, NULL, back, 0); u64 t = wall_ns() - t0; if (f == 0) first = t; else if (t > worst) worst = t;
    }
    gfx_finish(g); cpu = cpu_ns() - cpu; gfx_stats(g, z); u64 r1[16]; bool ok = gfx_query_get(g, q[0], true, r1) && r1[0] > 0;
    GTexDesc rd = *gtex_desc(back); rd.usage = G_STAGING; rd.use = 0; GTex *s = gtex_new(d, &rd, NULL); u64 sum = 14695981039346656037ull; void *p; u32 row, sl; GTex *look[] = { back, col, sky }; // băm ảnh cuối để so giữa các cách chạy
    for (int j = 0; j < 3; j++) { gfx_copy_tex(g, s, 0, 0, (VkOffset3D){ 0 }, look[j], 0, 0, (VkOffset3D){ 0 }, (VkExtent3D){ W, H, 1 }); if (gfx_map_tex(g, s, 0, 0, 0, false, &p, &row, &sl)) { for (u32 y = 0; y < H; y++) for (u32 x = 0; x < W; x++) sum = (sum ^ ((u32 *)((u8 *)p + y * row))[x]) * 1099511628211ull; gfx_unmap_tex(g, s, 0, 0); } }
    double n = FRAMES - SKIP; int bad = gfx_soat_errors() + !ok;
    // thứ tự số: passes, barriers, images, draws, sets, pipes, submits, frames, cuts, loads, stores, load_bytes, store_bytes, bef, hitch, pipe_ns, ready
    fprintf(out, "%5.1f %6.1f %5.1f %5.1f %6.1f %7.2f %7.2f %5.1f %6llu %7.2f %8.1f %8.1f  %016llx %d\n", (double)(z[0] - a[0]) / n, (double)(z[1] - a[1]) / n, (double)(z[8] - a[8]) / n, (double)(z[9] - a[9]) / n, (double)(z[10] - a[10]) / n, (double)(z[11] - a[11]) / n / 1e6, (double)(z[12] - a[12]) / n / 1e6,
            (double)(z[6] - a[6]) / n, (unsigned long long)z[5], (double)cpu / (double)(z[3] - a[3]) / 1e3, (double)z[14] / 1e6, (double)first / 1e6, (unsigned long long)sum, bad);
    (void)worst; if (getenv("VIGIL_STATS")) opt_report(stderr);
    gfx_free(g); return bad != 0;
}
int main(int argc, char **argv) {
    if (argc > 1) { char c[128]; snprintf(c, sizeof c, "rm -f /tmp/gfx_lop.%d/ProgramData/vigil-*.bin", (int)getuid()); if (system(c)) return 2; } // bảng đo từ kho trống
    if (argc < 2) return run(stdout);
    static const char *const set[][2] = { { "tắt hết", "tat" }, { "gpu.gop", "tat;gpu.gop=1" }, { "gpu.nap", "tat;gpu.nap=1" }, { "gpu.gop+nap", "tat;gpu.gop=1;gpu.nap=1" }, { "gpu.rao", "tat;gpu.rao=1" }, { "gpu.nen", "tat;gpu.nen=1" }, { "gpu.dungnen", "tat;gpu.dungnen=1;gpu.cache=1" }, { "gpu.dungnen (2)", "tat;gpu.dungnen=1;gpu.cache=1" }, { "gpu.trung", "tat;gpu.trung=1" }, { "nhip.nop", "tat;nhip.nop=1" }, { "mem.thang", "tat;mem.thang=1" }, { "bật hết", "bat;gpu.luong=0" }, { "bật hết (2)", "bat;gpu.luong=0" } };
    printf("%-16s %s\n", "bật", "pass  rào   cắt   nạp   lưu   MBnạp   MBlưu   nộp   pipe  µs/vẽ khựng ms khung1 ms  băm ảnh        lỗi"); fflush(stdout); int rc = 0;
    for (size_t k = 0; k < sizeof set / sizeof *set; k++) { printf("%-16s ", set[k][0]); fflush(stdout); pid_t p = fork(); if (!p) { setenv("VIGIL_OPT", set[k][1], 1); execl("/proc/self/exe", argv[0], (char *)NULL, (char *)NULL); _exit(9); } int st; waitpid(p, &st, 0); if (st) { rc = 1; if (WIFSIGNALED(st)) printf("CHẾT, tín hiệu %d\n", WTERMSIG(st)); } }
    return rc;
}
