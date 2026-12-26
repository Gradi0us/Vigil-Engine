// Chỗ nối riêng giữa d3d_sm3.c và nt_d3d9.c: hằng số, khóa biến thể shader, khóa phần cố định.
#pragma once
#include "d3d.h"

// Uniform buffer của mỗi tầng. CB_F: c#. CB_IB: 16 ivec4 rồi 16 bool, mỗi bool một u32. CB_SYS: dưới đây.
enum { CB_F, CB_IB, CB_SYS };
enum { SYSV_HALF, SYSV_POINT, SYSV_CLIP, SYSV_SCALE = 8, SYSV_N = 9 };   // HALF: 1/w, -1/h. POINT: cỡ, nhỏ nhất, lớn nhất. CLIP: 6 mặt phẳng trong không gian clip. SCALE: a, b, c, chiều cao viewport
enum { SYSP_FOG, SYSP_FOGP, SYSP_FACTOR, SYSP_BUMP, SYSP_LUM = 11, SYSP_CONST = 19, SYSP_N = 27 }; // FOG: màu, ngưỡng alpha (0..255). FOGP: đầu, cuối, đậm, 1/(cuối-đầu)
// spec[6] chọn bản chung và phần nối sau CB_SYS.
enum { FFV_TYPES = SYSV_N, FFV_COORD = FFV_TYPES + 2, FFV_SYS = FFV_COORD + 8,
       FFP_OP = SYSP_N, FFP_FLAGS = FFP_OP + 24, FFP_SYS = FFP_FLAGS + 1 };
// ShOpts.spec của VS
//   [0] bit 0..2 số mặt phẳng cắt, bit 7 phép nhân chặt (0 nhân vô cùng bằng 0), bit 8 màu phẳng   [1] ngõ vào kiểu uint  [2] ngõ vào kiểu sint  [3] ngõ vào cần đổi chỗ R với B
// ShOpts.spec của PS
//   [0] bit 0..3 hàm alpha test (D3DCMP, 0 là tắt), bit 4..6 sương mù, bit 7 như trên, bit 8 màu phẳng, bit 9 point sprite, bit 10 sương mù theo w
//   [1] kiểu ảnh cho ps 1.x, mỗi tầng 2 bit (0 2D, 1 cube, 2 3D)  [2] sampler so chiều sâu  [3] ps 1.x: số thành phần khi chia phối cảnh, mỗi tầng 3 bit  [4] ngõ ra mà VS có ghi (theo location)
enum { FOG_OFF, FOG_VERTEX, FOG_EXP, FOG_EXP2, FOG_LINEAR };
enum { TEX_NONE, TEX_2D, TEX_CUBE, TEX_3D };

int sm3_link(u32 usage, u32 index);                 // location dùng chung giữa VS và PS theo semantic; -1 nếu hết chỗ
enum { LINK_COLOR = 0, LINK_TEX = 2, LINK_FOG = 10 };

// Phần cố định, tầng đỉnh. Hằng số nằm ở CB_F theo bảng FFV_*
enum { FFV_WV, FFV_PROJ = 16, FFV_TEX = 20, FFV_NRM = 52, FFV_AMB = 64, FFV_MDIFF, FFV_MAMB, FFV_MSPEC, FFV_MEMIS, FFV_MPOW, FFV_FOG, FFV_RHW, FFV_LIGHT, FFV_PALETTE = FFV_LIGHT + 56, FFV_COUNT = 32, FFV_N = FFV_PALETTE + 7 * FFV_COUNT };
// mỗi đèn 7 ô: khuếch tán, phản quang, môi trường, vị trí + tầm, hướng + falloff, suy giảm, cos(theta/2) cos(phi/2) 1/hiệu
enum { FFL_POS, FFL_WEIGHT, FFL_INDEX, FFL_NORMAL, FFL_PSIZE, FFL_DIFFUSE, FFL_SPECULAR, FFL_TEX, FFL_FOG = FFL_TEX + 8 }; // location ngõ vào
typedef struct {
    u32 has;                                        // bit FFL_*: khai báo đỉnh có
    u8 rhw, weights, indexed, lighting, normalize, local_viewer, specular, fog, range_fog; // weights: số ma trận trộn trừ 1
    u8 src_diff, src_amb, src_spec, src_emis;       // 0 vật liệu, 1 màu đỉnh 1, 2 màu đỉnh 2
    u8 light[8];                                    // 0 tắt, 1 điểm, 2 chiếu, 3 song song
    struct { u8 used, index, gen, count, proj; } tex[8]; // gen: 0 lấy từ đỉnh, 1 pháp tuyến, 2 vị trí, 3 phản xạ, 4 cầu. count: 0 không biến đổi
} FfVs;
typedef struct { struct { u8 cop, ca0, ca1, ca2, aop, aa0, aa1, aa2, temp, tex, proj; } s[8]; u8 specular; } FfPs;
bool ff_vs(const FfVs *k, const ShOpts *o, Shader *out);
bool ff_ps(const FfPs *k, const ShOpts *o, Shader *out);
