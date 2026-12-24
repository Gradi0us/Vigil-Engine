// Đổi màu YUV 4:2:0 của phim sang những dạng Windows hay xin. Hệ số nguyên 16 bit, đúng ma trận 601 hoặc 709 và đúng dải.
#pragma GCC optimize("O3")
#include "mf_dec.h"
static inline u8 c8(i32 v) { v >>= 14; return (u8)(v < 0 ? 0 : v > 255 ? 255 : v); }
void yuv_bgra(const VidFrame *f, u8 *out, i64 pitch) {
    const bool bt601 = f->matrix == 5 || f->matrix == 6 || f->matrix == 4 || (f->matrix != 1 && f->h < 720); // không ghi trong tệp: phim nhỏ là 601, HD là 709, như Windows
    const double kr = bt601 ? 0.299 : 0.2126, kb = bt601 ? 0.114 : 0.0722, kg = 1 - kr - kb, ys = f->full ? 1 : 255.0 / 219, cs = f->full ? 1 : 255.0 / 224, q = 16384;
    const i32 Y = (i32)(ys * q + .5), RV = (i32)(2 * (1 - kr) * cs * q + .5), BU = (i32)(2 * (1 - kb) * cs * q + .5), GU = (i32)(2 * (1 - kb) * kb / kg * cs * q + .5), GV = (i32)(2 * (1 - kr) * kr / kg * cs * q + .5), off = f->full ? 0 : 16;
    for (int y = 0; y < f->h; y++) {
        const u8 *a = f->pl[0] + (i64)y * f->stride[0], *u = f->pl[1] + (i64)(y / 2) * f->stride[1], *v = f->pl[2] + (i64)(y / 2) * f->stride[1]; u8 *o = out + y * pitch;
        for (int x = 0; x < f->w; x++) { const i32 l = (a[x] - off) * Y + 8192, U = u[x >> 1] - 128, V = v[x >> 1] - 128; o[x * 4] = c8(l + BU * U); o[x * 4 + 1] = c8(l - GU * U - GV * V); o[x * 4 + 2] = c8(l + RV * V); o[x * 4 + 3] = 255; }
    }
}
void yuv_nv12(const VidFrame *f, u8 *out, i64 pitch, int rows) {
    for (int y = 0; y < f->h; y++) memcpy(out + y * pitch, f->pl[0] + (i64)y * f->stride[0], (size_t)f->w);
    out += rows * pitch;
    for (int y = 0; y < (f->h + 1) / 2; y++) { const u8 *u = f->pl[1] + (i64)y * f->stride[1], *v = f->pl[2] + (i64)y * f->stride[1]; u8 *o = out + y * pitch; for (int x = 0; x < (f->w + 1) / 2; x++) { o[x * 2] = u[x]; o[x * 2 + 1] = v[x]; } }
}
void yuv_yuy2(const VidFrame *f, u8 *out, i64 pitch) {
    for (int y = 0; y < f->h; y++) { const u8 *a = f->pl[0] + (i64)y * f->stride[0], *u = f->pl[1] + (i64)(y / 2) * f->stride[1], *v = f->pl[2] + (i64)(y / 2) * f->stride[1]; u8 *o = out + y * pitch; for (int x = 0; x < f->w / 2; x++) { o[x * 4] = a[x * 2]; o[x * 4 + 1] = u[x]; o[x * 4 + 2] = a[x * 2 + 1]; o[x * 4 + 3] = v[x]; } }
}
void yuv_i420(const VidFrame *f, u8 *out, i64 pitch, int rows) {
    for (int y = 0; y < f->h; y++) memcpy(out + y * pitch, f->pl[0] + (i64)y * f->stride[0], (size_t)f->w);
    out += rows * pitch;
    for (int p = 1; p < 3; p++, out += (rows + 1) / 2 * (pitch / 2)) for (int y = 0; y < (f->h + 1) / 2; y++) memcpy(out + y * (pitch / 2), f->pl[p] + (i64)y * f->stride[1], (size_t)(f->w + 1) / 2);
}
