// Bảng định dạng ảnh của OpenGL và phần đổi điểm ảnh giữa hai phía.
#pragma once
#include "d3d.h"
enum { GF_RGBA, GF_RGB, GF_RG, GF_R, GF_A, GF_L, GF_LA, GF_I, GF_DEPTH, GF_DS, GF_S };
typedef struct { u32 ifmt; VkFormat vk; u8 base, comp, bytes, block; u8 bits[6]; } GlFmt; // comp: 0 số thực, 1 int, 2 uint. block: 4 nếu là ảnh nén. bits: r g b a depth stencil
const GlFmt *gl_fmt(Dev *d, u32 internal, u32 format, u32 type); // NULL nếu lạ. Tự đổi sang định dạng gần nhất máy làm được
int gl_px_size(u32 format, u32 type);               // byte mỗi điểm phía chương trình, 0 nếu sai
bool gl_px_in(const GlFmt *f, u32 format, u32 type, const u8 *s, u8 *d, u32 n);  // n điểm: chương trình -> ảnh
bool gl_px_out(const GlFmt *f, u32 format, u32 type, const u8 *s, u8 *d, u32 n); // ảnh -> chương trình
void gl_bc_decode(u32 ifmt, const u8 *s, u8 out[64]); // một khối 4x4 -> RGBA8, cho máy không có nén BC
