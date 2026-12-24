// Đọc và ghi tệp ảnh, dùng chung cho gdiplus, WIC và oleaut32. Cài đặt nằm trong nt_img.c.
#pragma once
#include "nt.h"

enum { IMG_BMP = 1, IMG_PNG, IMG_JPEG, IMG_GIF, IMG_TIFF, IMG_ICO };
typedef struct {
    u32 *px;                 // 0xAARRGGBB, alpha không nhân sẵn, hàng trên đứng trước. free() được
    int w, h, frames, delay_ms, kind, bpp;   // bpp: số bit mỗi điểm trong tệp; delay_ms chỉ có ở GIF
    bool alpha;              // tệp có kênh alpha hoặc màu trong suốt
    double dpix, dpiy;       // 0 nếu tệp không ghi
    int ncol; u32 pal[256];  // bảng màu ARGB nếu là ảnh chỉ số
    u8 *idx;                 // số màu của từng điểm, NULL nếu không có. free() được
    int loops, orient;       // GIF: số lần lặp (0 mãi mãi, -1 không ghi); JPEG: hướng EXIF 1..8, 0 không ghi
} ImgRaw;
int img_kind(const void *p, u64 n);                                   // 0 nếu không nhận ra
bool img_decode(const void *p, u64 n, int frame, ImgRaw *o);          // false nếu hỏng; dữ liệu cụt thì giữ phần đã đọc
u8 *img_encode(int kind, const u32 *argb, int w, int h, int quality, bool alpha, double dpi, u64 *n); // free() được; NULL nếu không ghi được kiểu đó
