// Khối: cảnh 3D vẽ hoàn toàn bằng CPU, chỉ dùng Win32 thuần. Mã của riêng dự án.
//   x86_64-w64-mingw32-gcc -O2 -static -mwindows khoi.c -o khoi.exe -lgdi32 -luser32 -lwinmm
//   khoi.exe [số khung] [số luồng]     không có số khung thì chạy tới khi đóng cửa sổ
// Nhiều luồng cùng vẽ, mỗi luồng lấy từng dải 8 hàng. Khối, vòng xuyến và bóng phản chiếu đi qua z-buffer,
// hoạ tiết lọc hai chiều, ánh sáng có phần loé, sàn có sương mù và bóng đổ. Phím mũi tên đi và quay, PageUp, PageDown nâng hạ.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <math.h>
#include <mmsystem.h>
#include <stdlib.h>

enum { W = 640, H = 360, TEX = 128, STRIP = 8, MAX_TRI = 20000, SHADE = 128, MAX_WORK = 16 };
typedef struct { float x, y, z; } V3;
typedef struct { float x, y, iz, uz, vz, d, s; } Vert;       // đã chiếu: 1/z, u/z, v/z, sáng, loé
typedef struct { float y0, y1, x[3], y[3]; float c[5][3]; int tex; } Tri; // c: iz, uz, vz, d, s theo a + b*x + c*y

static DWORD color[W * H] __attribute__((aligned(64)));
static float depth[W * H] __attribute__((aligned(64)));
static DWORD tex[4][TEX * TEX], floor_mip[6][TEX * TEX];
static float shade[SHADE][SHADE];                            // bóng đổ lên sàn, phủ ô vuông 32x32 quanh gốc
static Tri tris[MAX_TRI];
static int tri_n, mirror_n;                                  // [0, mirror_n): hình phản chiếu dưới sàn
static V3 cam = { 0, 3.1f, -10.5f }; static float yaw, pitch = -.19f, cy, sy, cp, sp;
static const float focal = 420;
static V3 light;
static const float fog_r = 26, fog_g = 32, fog_b = 52;

static float dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V3 unit(V3 a) { float k = 1 / sqrtf(dot(a, a)); return (V3){ a.x * k, a.y * k, a.z * k }; }
static DWORD rgb(float r, float g, float b) {
    int R = r < 0 ? 0 : r > 255 ? 255 : (int)r, G = g < 0 ? 0 : g > 255 ? 255 : (int)g, B = b < 0 ? 0 : b > 255 ? 255 : (int)b;
    return R << 16 | G << 8 | B;
}

// ---- hoạ tiết tự sinh ----
static int cells = TEX; // số ô nhiễu trên một cạnh, để hoạ tiết nối liền khi lặp lại
static float noise(int x, int y) { x = (x % cells + cells) % cells; y = (y % cells + cells) % cells; unsigned n = (unsigned)(x & 127) * 374761393u + (unsigned)(y & 127) * 668265263u; n = (n ^ n >> 13) * 1274126177u; return ((n ^ n >> 16) & 1023) / 1023.f; }
static float smooth_noise(float x, float y, int n) { // toạ độ điểm ảnh, n ô trên một cạnh
    cells = n; x *= n / (float)TEX; y *= n / (float)TEX;
    int X = (int)floorf(x), Y = (int)floorf(y);
    float f = x - X, g = y - Y;
    f = f * f * (3 - 2 * f); g = g * g * (3 - 2 * g);
    float a = noise(X, Y) + (noise(X + 1, Y) - noise(X, Y)) * f, b = noise(X, Y + 1) + (noise(X + 1, Y + 1) - noise(X, Y + 1)) * f;
    return a + (b - a) * g;
}
static void make_textures(void) {
    for (int y = 0; y < TEX; y++) for (int x = 0; x < TEX; x++) {
        float n = smooth_noise(x, y, 32) * .6f + smooth_noise(x, y, 64) * .4f;
        int row = y / 16, bx = (x + (row & 1) * 16) & 31, by = y & 15;                                // gạch
        BOOL mortar = bx < 2 || by < 2;
        cells = TEX;
        float tone = .75f + .35f * noise(row * 7 + ((x + (row & 1) * 16) >> 5), row);
        tex[0][y * TEX + x] = mortar ? rgb(150 + 40 * n, 145 + 40 * n, 135 + 40 * n) : rgb((165 + 50 * n) * tone, (70 + 35 * n) * tone, (48 + 25 * n) * tone);
        float ring = sinf((x + 14 * smooth_noise(x, y * .5f, 6)) * .55f) * .5f + .5f;             // gỗ, có khung
        BOOL edge = x < 8 || y < 8 || x >= TEX - 8 || y >= TEX - 8;
        float w = (edge ? .7f : 1) * (.8f + .25f * ring + .1f * n);
        tex[1][y * TEX + x] = rgb(190 * w, 128 * w, 70 * w);
        int px = x & 63, py = y & 63;                                                                 // tấm kim loại có đinh
        float dx = (px < 32 ? px - 7 : px - 56), dy = (py < 32 ? py - 7 : py - 56), r2 = dx * dx + dy * dy, m = .85f + .25f * n;
        if (px < 2 || py < 2) m *= .45f; else if (r2 < 12) m *= 1.35f - .05f * (dx + dy); else if (r2 < 22) m *= .6f;
        tex[2][y * TEX + x] = rgb(120 * m, 150 * m, 178 * m);
        float v = fabsf(sinf((x + y) * .04909f + 5 * smooth_noise(x, y, 8)));              // đá có vân
        tex[3][y * TEX + x] = rgb(60 + 170 * v, 30 + 110 * v, 90 + 150 * v);
        int tx = x & 63, ty = y & 63;                                                                 // sàn
        BOOL dark = ((x >> 6) ^ (y >> 6)) & 1, seam = tx < 1 || ty < 1;
        float k = (dark ? 58 : 118) * (.85f + .3f * n) * (seam ? .5f : 1);
        floor_mip[0][y * TEX + x] = rgb(k * .95f, k, k * 1.12f);
    }
    for (int l = 1; l < 6; l++) { // mỗi mức vẫn đủ 128x128 để cách tra không đổi, chỉ mờ dần
        int s = 1 << l;
        for (int y = 0; y < TEX; y++) for (int x = 0; x < TEX; x++) {
            int r = 0, g = 0, b = 0, X = x & -s, Y = y & -s;
            for (int j = 0; j < s; j++) for (int i = 0; i < s; i++) { DWORD c = floor_mip[0][(Y + j) * TEX + X + i]; r += c >> 16 & 255; g += c >> 8 & 255; b += c & 255; }
            floor_mip[l][y * TEX + x] = (DWORD)(r / (s * s)) << 16 | (DWORD)(g / (s * s)) << 8 | (DWORD)(b / (s * s));
        }
    }
}

// ---- hình học ----
static V3 to_view(V3 p) {
    float x = p.x - cam.x, y = p.y - cam.y, z = p.z - cam.z, u = x * cy - z * sy, w = x * sy + z * cy;
    return (V3){ u, y * cp - w * sp, y * sp + w * cp };
}
static void lit(V3 p, V3 n, float *d, float *s) { // Lambert và Blinn, một đèn chạy vòng cùng một đèn trời
    V3 l = { light.x - p.x, light.y - p.y, light.z - p.z }, e = unit((V3){ cam.x - p.x, cam.y - p.y, cam.z - p.z });
    float r2 = dot(l, l);
    l = unit(l);
    float k = dot(n, l), fall = 60 / (30 + r2), h = dot(n, unit((V3){ l.x + e.x, l.y + e.y, l.z + e.z }));
    *d = .28f + .14f * n.y + (k > 0 ? k * fall * .95f : 0);
    h = h > 0 && k > 0 ? h * h : 0; h *= h; h *= h; h *= h; h *= h;
    *s = h * fall * 190;
}
static void add_tri(const V3 *v, const float (*uv)[2], const float *d, const float *s, int t) { // v theo không gian camera
    for (int i = 0; i < 3; i++) if (v[i].z < .2f) return; // cảnh không có hình to sát mắt, bỏ cả tam giác là đủ
    if (tri_n >= MAX_TRI) return;
    Vert p[3];
    for (int i = 0; i < 3; i++) { float k = 1 / v[i].z; p[i] = (Vert){ W / 2 + v[i].x * focal * k, H / 2 - v[i].y * focal * k, k, uv[i][0] * k, uv[i][1] * k, d[i], s[i] }; }
    float x1 = p[1].x - p[0].x, y1 = p[1].y - p[0].y, x2 = p[2].x - p[0].x, y2 = p[2].y - p[0].y, area = x1 * y2 - x2 * y1;
    if (area <= 1e-3f) return; // quay lưng lại
    Tri *o = &tris[tri_n];
    o->y0 = min(p[0].y, min(p[1].y, p[2].y)); o->y1 = max(p[0].y, max(p[1].y, p[2].y));
    float l = min(p[0].x, min(p[1].x, p[2].x)), r = max(p[0].x, max(p[1].x, p[2].x));
    if (o->y1 < 0 || o->y0 >= H || r < 0 || l >= W) return;
    o->tex = t;
    for (int i = 0; i < 3; i++) o->x[i] = p[i].x, o->y[i] = p[i].y;
    const float inv = 1 / area;
    for (int k = 0; k < 5; k++) {
        const float *a = &p[0].iz + k, *b = &p[1].iz + k, *c = &p[2].iz + k, e = *b - *a, f = *c - *a;
        o->c[k][1] = (e * y2 - f * y1) * inv; o->c[k][2] = (f * x1 - e * x2) * inv;
        o->c[k][0] = *a - o->c[k][1] * p[0].x - o->c[k][2] * p[0].y;
    }
    tri_n++;
}
static BOOL flip; // đang dựng hình phản chiếu: lật y, đổi chiều tam giác
static void quad(const V3 *p, const V3 *n, const float (*uv)[2], int t) { // 4 đỉnh theo chiều kim đồng hồ nhìn từ ngoài
    float d[4], s[4]; V3 v[4];
    for (int i = 0; i < 4; i++) { V3 q = p[i]; lit(q, n[i], &d[i], &s[i]); if (flip) q.y = -q.y, d[i] *= .8f, s[i] *= .4f; v[i] = to_view(q); }
    static const int order[2][2][3] = { { { 0, 1, 2 }, { 0, 2, 3 } }, { { 0, 2, 1 }, { 0, 3, 2 } } };
    for (int k = 0; k < 2; k++) {
        const int *o = order[flip][k];
        V3 a[3] = { v[o[0]], v[o[1]], v[o[2]] }; float w[3][2], dd[3], ss[3];
        for (int i = 0; i < 3; i++) w[i][0] = uv[o[i]][0], w[i][1] = uv[o[i]][1], dd[i] = d[o[i]], ss[i] = s[o[i]];
        add_tri(a, w, dd, ss, t);
    }
}
typedef struct { float ca, sa, cb, sb; V3 at; float size; } Pose;
static V3 turn(const Pose *q, V3 p) { float x = p.x * q->ca - p.z * q->sa, z = p.x * q->sa + p.z * q->ca, y = p.y * q->cb - z * q->sb; return (V3){ x, y, p.y * q->sb + z * q->cb }; }
static void cube(const Pose *q, int t) {
    static const signed char face[6][3][3] = { { { 0, 0, -1 }, { 1, 0, 0 }, { 0, 1, 0 } }, { { 0, 0, 1 }, { -1, 0, 0 }, { 0, 1, 0 } }, { { 1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 } },
                                               { { -1, 0, 0 }, { 0, 0, -1 }, { 0, 1, 0 } }, { { 0, 1, 0 }, { 1, 0, 0 }, { 0, 0, 1 } }, { { 0, -1, 0 }, { 1, 0, 0 }, { 0, 0, -1 } } };
    enum { N = 4 }; // chia nhỏ mặt để ánh loé không bị gãy
    for (int f = 0; f < 6; f++) {
        const signed char *n = face[f][0], *u = face[f][1], *v = face[f][2];
        V3 nn = turn(q, (V3){ n[0], n[1], n[2] }), ns[4] = { nn, nn, nn, nn };
        for (int j = 0; j < N; j++) for (int i = 0; i < N; i++) {
            V3 p[4]; float uv[4][2];
            for (int k = 0; k < 4; k++) { // dưới trái, trên trái, trên phải, dưới phải
                float a = (i + (k >= 2)) / (float)N, b = (j + (k == 1 || k == 2)) / (float)N, s = a * 2 - 1, r = b * 2 - 1;
                V3 w = turn(q, (V3){ n[0] + u[0] * s + v[0] * r, n[1] + u[1] * s + v[1] * r, n[2] + u[2] * s + v[2] * r });
                p[k] = (V3){ w.x * q->size + q->at.x, w.y * q->size + q->at.y, w.z * q->size + q->at.z };
                uv[k][0] = a * (TEX - 1); uv[k][1] = (1 - b) * (TEX - 1);
            }
            quad(p, ns, uv, t);
        }
    }
}
static void torus(const Pose *q, float R, float r, int t) {
    enum { A = 40, B = 20 };
    static float ca[A + 1], sa[A + 1], cb[B + 1], sb[B + 1];
    if (ca[0] == 0) { for (int i = 0; i <= A; i++) ca[i] = cosf(i * 6.2831853f / A), sa[i] = sinf(i * 6.2831853f / A); for (int i = 0; i <= B; i++) cb[i] = cosf(i * 6.2831853f / B), sb[i] = sinf(i * 6.2831853f / B); }
    for (int i = 0; i < A; i++) for (int j = 0; j < B; j++) {
        V3 p[4], n[4]; float uv[4][2];
        for (int k = 0; k < 4; k++) {
            int a = i + (k >= 2), b = j + (k == 1 || k == 2);
            V3 m = turn(q, (V3){ cb[b] * ca[a], cb[b] * sa[a], sb[b] }), w = turn(q, (V3){ (R + r * cb[b]) * ca[a], (R + r * cb[b]) * sa[a], r * sb[b] });
            n[k] = m; p[k] = (V3){ w.x + q->at.x, w.y + q->at.y, w.z + q->at.z };
            uv[k][0] = a * (4.f * TEX / A); uv[k][1] = b * (1.f * TEX / B);
        }
        V3 x = p[1], y = n[1]; p[1] = p[3]; p[3] = x; n[1] = n[3]; n[3] = y; // chiều đi của tham số ngược với mặt khối
        float u0 = uv[1][0], v0 = uv[1][1]; uv[1][0] = uv[3][0]; uv[1][1] = uv[3][1]; uv[3][0] = u0; uv[3][1] = v0;
        quad(p, n, uv, t);
    }
}

// ---- dựng cảnh, chạy trên luồng chính ----
enum { CUBES = 9 };
static void build(float t) {
    cy = cosf(yaw); sy = sinf(yaw); cp = cosf(pitch); sp = sinf(pitch);
    light = (V3){ 6 * cosf(t * .7f), 6.5f, 6 * sinf(t * .7f) - 1 };
    Pose c[CUBES], ring = { cosf(t * .9f), sinf(t * .9f), cosf(t * .5f), sinf(t * .5f), { 0, 2.5f, 0 }, 1 };
    for (int i = 0; i < CUBES; i++) {
        float a = i * 6.2831853f / CUBES + t * .18f, spin = t * (.5f + .13f * i);
        c[i] = (Pose){ cosf(spin), sinf(spin), cosf(spin * .7f), sinf(spin * .7f), { 5.4f * cosf(a), 1.75f + .45f * sinf(t * 1.4f + i), 5.4f * sinf(a) }, .78f + .16f * (i % 3) };
    }
    tri_n = 0;
    for (flip = TRUE;; flip = FALSE) {
        for (int i = 0; i < CUBES; i++) cube(&c[i], i % 3);
        torus(&ring, 1.45f, .5f, 3);
        if (!flip) break;
        mirror_n = tri_n;
    }
    for (int y = 0; y < SHADE; y++) for (int x = 0; x < SHADE; x++) { // bóng mềm: tối dần theo khoảng cách tới chân mỗi vật
        float X = (x + .5f) * (32.f / SHADE) - 16, Z = (y + .5f) * (32.f / SHADE) - 16, k = 1;
        for (int i = 0; i <= CUBES; i++) {
            V3 p = i < CUBES ? c[i].at : ring.at;
            float lift = p.y / (light.y - p.y + 4), dx = X - (p.x + (p.x - light.x) * lift), dz = Z - (p.z + (p.z - light.z) * lift), r = i < CUBES ? c[i].size * 1.7f : 2.3f, q = (dx * dx + dz * dz) / (r * r);
            if (q < 1) k *= .42f + .58f * q * (2 - q);
        }
        float lx = X - light.x, lz = Z - light.z;
        shade[y][x] = k * (.45f + 40 / (34 + lx * lx + lz * lz));
    }
}

// ---- vẽ, chạy trên mọi luồng ----
static inline DWORD bilinear(const DWORD *t, float u, float v) {
    int U = (int)(u * 256), V = (int)(v * 256), x = U >> 8 & (TEX - 1), y = V >> 8 & (TEX - 1), x1 = (x + 1) & (TEX - 1), y1 = (y + 1) & (TEX - 1);
    DWORD f = U & 255, g = V & 255, a = t[y * TEX + x], b = t[y * TEX + x1], c = t[y1 * TEX + x], d = t[y1 * TEX + x1];
    DWORD rb0 = ((a & 0xff00ff) * (256 - f) + (b & 0xff00ff) * f) >> 8 & 0xff00ff, g0 = ((a & 0xff00) * (256 - f) + (b & 0xff00) * f) >> 8 & 0xff00;
    DWORD rb1 = ((c & 0xff00ff) * (256 - f) + (d & 0xff00ff) * f) >> 8 & 0xff00ff, g1 = ((c & 0xff00) * (256 - f) + (d & 0xff00) * f) >> 8 & 0xff00;
    return ((rb0 * (256 - g) + rb1 * g) >> 8 & 0xff00ff) | ((g0 * (256 - g) + g1 * g) >> 8 & 0xff00);
}
static inline DWORD mix(DWORD c, float d, float s, float fog) { // nhân sáng, cộng loé, hoà sương
    float r = (c >> 16) * d + s, g = (c >> 8 & 255) * d + s, b = (c & 255) * d + s, k = 1 - fog;
    return rgb(r * k + fog_r * fog, g * k + fog_g * fog, b * k + fog_b * fog);
}
static void raster(const Tri *t, int y0, int y1) {
    if (t->y1 < y0 || t->y0 >= y1) return;
    int a = (int)ceilf(max(t->y0, (float)y0) - .5f), b = (int)ceilf(min(t->y1, (float)y1) - .5f);
    a = max(a, y0); b = min(b, y1);
    for (int y = a; y < b; y++) {
        float Y = y + .5f, l = 1e9f, r = -1e9f;
        for (int i = 0; i < 3; i++) {
            int j = i == 2 ? 0 : i + 1;
            if ((t->y[i] <= Y) == (t->y[j] <= Y)) continue;
            float x = t->x[i] + (Y - t->y[i]) * (t->x[j] - t->x[i]) / (t->y[j] - t->y[i]);
            l = min(l, x); r = max(r, x);
        }
        if (l >= r) continue;
        int x0 = max((int)ceilf(max(l, -1.f) - .5f), 0), x1 = min((int)ceilf(min(r, W + 1.f) - .5f), W);
        float X = x0 + .5f, q[5];
        for (int k = 0; k < 5; k++) q[k] = t->c[k][0] + t->c[k][1] * X + t->c[k][2] * Y;
        DWORD *px = color + y * W; float *zb = depth + y * W; const DWORD *tx = tex[t->tex];
        for (int x = x0; x < x1; x++) {
            if (q[0] > zb[x]) {
                float z = 1 / q[0], fog = (z - 7) * .032f;
                zb[x] = q[0];
                px[x] = mix(bilinear(tx, q[1] * z + 256, q[2] * z + 256), q[3], q[4], fog < 0 ? 0 : fog > .92f ? .92f : fog);
            }
            for (int k = 0; k < 5; k++) q[k] += t->c[k][1];
        }
    }
}
static void backdrop(int y) { // trời, mặt trời, sao
    DWORD *px = color + y * W;
    for (int x = 0; x < W; x++) {
        float u = (x - W / 2) / focal, v = (H / 2 - y) / focal, up = (v * cp + sp) / sqrtf(1 + u * u + v * v), a = up < 0 ? 0 : up;
        float glow = u * cy + sy, k = 1 / (1 + 60 * ((glow - .25f) * (glow - .25f) + (up - .13f) * (up - .13f)));
        float r = fog_r + 6 + 90 * k + 20 * (1 - a) - 26 * a, g = fog_g + 6 + 46 * k + 8 * (1 - a) - 22 * a, b = fog_b + 24 + 30 * k + 12 * (1 - a) - 8 * a;
        px[x] = rgb(r, g, b);
    }
    memset(depth + y * W, 0, W * sizeof(float));
}
static void ground(int y) { // phủ sàn lên hình phản chiếu
    float v = (H / 2 - (y + .5f)) / focal, dy = v * cp + sp, dz = cp - v * sp; // hướng nhìn của hàng này, trước khi quay ngang
    if (dy > -.004f) return;
    float t = -cam.y / dy, z = t * dz;
    if (z > 90) return;
    float X = cam.x + z * sy + (.5f - W / 2) / focal * t * cy, Z = cam.z + z * cy - (.5f - W / 2) / focal * t * sy, sx = t * cy / focal, sz = -t * sy / focal;
    float span = t / focal * 32, fog = (t - 7) * .032f; // 32 texel mỗi đơn vị
    int l = 0;
    while (l < 5 && span > 1.2f) span *= .5f, l++;
    fog = fog < 0 ? 0 : fog > .97f ? .97f : fog;
    const DWORD *m = floor_mip[l]; DWORD *px = color + y * W;
    float see = .34f * (1 - fog); // phần phản chiếu còn thấy qua mặt sàn bóng
    for (int x = 0; x < W; x++, X += sx, Z += sz) {
        DWORD c = m[((int)(Z * 32 + 8192) & (TEX - 1)) * TEX + ((int)(X * 32 + 8192) & (TEX - 1))], under = px[x];
        float u = (X + 16) * (SHADE / 32.f), w = (Z + 16) * (SHADE / 32.f), s = .45f;
        if (u >= 0 && w >= 0 && u < SHADE - 1 && w < SHADE - 1) {
            int i = (int)u, j = (int)w; float f = u - i, g = w - j;
            s = (shade[j][i] * (1 - f) + shade[j][i + 1] * f) * (1 - g) + (shade[j + 1][i] * (1 - f) + shade[j + 1][i + 1] * f) * g;
        }
        s *= 1 - see;
        float k = 1 - fog, r = ((c >> 16) * s + (under >> 16) * see) * k + fog_r * fog, g = ((c >> 8 & 255) * s + (under >> 8 & 255) * see) * k + fog_g * fog, b = ((c & 255) * s + (under & 255) * see) * k + fog_b * fog;
        px[x] = rgb(r, g, b);
    }
    memset(depth + y * W, 0, W * sizeof(float));
}
static volatile LONG next_strip;
static void render_strips(void) {
    for (LONG s; (s = InterlockedIncrement(&next_strip) - 1) < H / STRIP;) {
        int y0 = s * STRIP, y1 = y0 + STRIP;
        for (int y = y0; y < y1; y++) backdrop(y);
        for (int i = 0; i < mirror_n; i++) raster(&tris[i], y0, y1);
        for (int y = y0; y < y1; y++) ground(y);
        for (int i = mirror_n; i < tri_n; i++) raster(&tris[i], y0, y1);
    }
}

static HANDLE go[MAX_WORK], done[MAX_WORK];
static DWORD WINAPI worker(void *p) {
    int i = (int)(INT_PTR)p;
    for (;;) { WaitForSingleObject(go[i], INFINITE); render_strips(); SetEvent(done[i]); }
    return 0;
}

// ---- cửa sổ ----
static BOOL held[256], closing;
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    switch (m) {
    case WM_KEYDOWN: held[wp & 255] = TRUE; if (wp == VK_ESCAPE) DestroyWindow(h); return 0;
    case WM_KEYUP: held[wp & 255] = FALSE; return 0;
    case WM_KILLFOCUS: ZeroMemory(held, sizeof(held)); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: ValidateRect(h, NULL); return 0;
    case WM_DESTROY: closing = TRUE; PostQuitMessage(0); return 0;
    }
    return DefWindowProcA(h, m, wp, lp);
}
int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show) {
    (void)prev;
    char *rest = cmd;
    const int frames = (int)strtol(cmd, &rest, 10);
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    int threads = (int)strtol(rest, NULL, 10);
    if (threads < 1) threads = si.dwNumberOfProcessors;
    threads = min(max(threads, 1), MAX_WORK);
    make_textures();
    WNDCLASSA wc = { .lpfnWndProc = proc, .hInstance = inst, .hCursor = LoadCursorA(NULL, IDC_ARROW), .lpszClassName = "VigilKhoi" };
    RegisterClassA(&wc);
    RECT r = { 0, 0, min(1280, GetSystemMetrics(SM_CXSCREEN)), min(720, GetSystemMetrics(SM_CYSCREEN)) };
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    HWND h = CreateWindowExA(0, "VigilKhoi", "Vigil - Khối", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top, NULL, NULL, inst, NULL);
    if (!h) return 1;
    ShowWindow(h, show);
    for (int i = 1; i < threads; i++) {
        go[i] = CreateEventA(NULL, FALSE, FALSE, NULL); done[i] = CreateEventA(NULL, FALSE, FALSE, NULL);
        CloseHandle(CreateThread(NULL, 0, worker, (void *)(INT_PTR)i, 0, NULL));
    }
    timeBeginPeriod(1);
    HFONT font = CreateFontA(16, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, FIXED_PITCH, "Consolas");
    BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), W, -H, 1, 32, BI_RGB, 0, 0, 0, 0, 0 }, { { 0 } } };
    LARGE_INTEGER hz, t0, t1, start;
    QueryPerformanceFrequency(&hz);
    QueryPerformanceCounter(&start);
    t0 = start;
    float fps = 0; int n = 0; double work = 0;
    while (!closing) {
        MSG m;
        while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); }
        if (closing) break;
        LARGE_INTEGER a, b;
        QueryPerformanceCounter(&a);
        // Có số khung thì mỗi khung là 1/60 giây, để hai lần chạy cho ảnh giống hệt nhau
        const float t = frames ? n / 60.f : (float)((double)(a.QuadPart - start.QuadPart) / hz.QuadPart), dt = frames ? 1 / 60.f : min((float)((double)(a.QuadPart - t0.QuadPart) / hz.QuadPart), .1f);
        const float walk = (held[VK_UP] - held[VK_DOWN]) * 5 * dt;
        yaw += (held[VK_RIGHT] - held[VK_LEFT]) * 1.3f * dt;
        cam.x += sinf(yaw) * walk; cam.z += cosf(yaw) * walk;
        cam.y = min(max(cam.y + (held[VK_PRIOR] - held[VK_NEXT]) * 3 * dt, .6f), 9.f);
        build(t);
        next_strip = 0;
        for (int i = 1; i < threads; i++) SetEvent(go[i]);
        render_strips();
        if (threads > 1) WaitForMultipleObjects(threads - 1, done + 1, TRUE, INFINITE);
        QueryPerformanceCounter(&b);
        work += (double)(b.QuadPart - a.QuadPart) / hz.QuadPart;
        GetClientRect(h, &r);
        HDC dc = GetDC(h);
        SetStretchBltMode(dc, COLORONCOLOR);
        StretchDIBits(dc, 0, 0, r.right, r.bottom, 0, 0, W, H, color, &bi, DIB_RGB_COLORS, SRCCOPY);
        QueryPerformanceCounter(&t1);
        const float now = (float)hz.QuadPart / (float)max(t1.QuadPart - t0.QuadPart, 1);
        fps = fps ? fps + (now - fps) * .08f : now;
        t0 = t1;
        char s[96];
        const int len = wsprintfA(s, "%d FPS   %d luong   %d tam giac", (int)(fps + .5f), threads, tri_n);
        HGDIOBJ of = SelectObject(dc, font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(0, 0, 0)); TextOutA(dc, 13, 11, s, len);
        SetTextColor(dc, RGB(255, 236, 170)); TextOutA(dc, 12, 10, s, len);
        SelectObject(dc, of);
        ReleaseDC(h, dc);
        if (++n == frames) DestroyWindow(h);
    }
    QueryPerformanceCounter(&t1);
    const double sec = (double)(t1.QuadPart - start.QuadPart) / hz.QuadPart;
    char s[160]; DWORD wrote;
    const int len = wsprintfA(s, "khoi: %d khung, %d ms, %d FPS, ve %d us moi khung, %d luong\n", n, (int)(sec * 1000), (int)(n / max(sec, 1e-6)), (int)(work * 1e6 / max(n, 1)), threads);
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), s, len, &wrote, NULL);
    timeEndPeriod(1);
    DeleteObject(font);
    return 0;
}
