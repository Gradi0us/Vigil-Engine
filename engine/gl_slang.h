// Bộ dịch GLSL 1.10 tới 4.x sang SPIR-V, dùng cho nt_gl.c.
// Mỗi shader được dịch hai lượt: lượt đầu (link = NULL) để bắt lỗi và kê biến; lượt hai khi nối chương trình, lúc đã biết chỗ của từng biến.
#pragma once
#include "d3d_spv.h"

enum { GB_VOID, GB_BOOL, GB_INT, GB_UINT, GB_FLOAT, GB_SAMPLER, GB_STRUCT, GB_ARRAY };
typedef struct GTy GTy;
typedef struct { const char *name; GTy *t; u32 off; bool row; } GField;
struct GTy {
    u8 b, r, c;                                     // r: số thành phần (hàng), c: số cột của ma trận, 1 nếu không phải
    u8 dim, comp; bool shadow, rect;                // sampler: DIM_*, 0 float 1 int 2 uint
    GTy *el; int len; GField *f; int nf; const char *name; // mảng: len 0 là chưa có cỡ
    u32 id[3]; GTy *next;
};
enum { GV_IN, GV_OUT, GV_UNIFORM, GV_SAMPLER, GV_UBO, GV_SSBO };
typedef struct { const char *name; GTy *t; int kind, loc, binding, index, reg; u32 size; bool flat, builtin; const u32 *init; } GVar; // loc, binding: -1 nếu shader không ghi. size: byte của khối
typedef struct {
    void *who; int (*loc)(void *who, int kind, const char *name); // location, vị trí byte trong khối uniform thường, hay số thanh ghi. < 0: không có chỗ
    bool last;                                      // tầng cuối trước rasterizer: sửa y, z của gl_Position
    int alpha; bool flat;                           // hàm alpha test (0 nếu tắt, hoặc GL_NEVER..GL_GEQUAL); GL_FLAT cho màu
    int (*xfb)(void *who, const char *name, u32 *buffer, u32 *stride); // vị trí byte trong buffer transform feedback, < 0 nếu không ghi
} GLink;
typedef struct GMem { struct GMem *next; size_t n, cap; } GMem;
typedef struct {
    GMem *mem; GVar *v; int nv, cv; Shader sh; bool ok; char *log; size_t log_n; int version; bool core;
    int gs_in, gs_out, gs_max, gs_inv; bool frag_color;
} GUnit;
bool gsl_compile(const char *src, size_t n, int stage, const GLink *link, GUnit *out); // luôn gọi gsl_free sau đó, kể cả khi hỏng
void gsl_free(GUnit *u);
u32 gsl_size(const GTy *t, bool std430, bool row); u32 gsl_align(const GTy *t, bool std430, bool row); u32 gsl_stride(const GTy *t, bool std430, bool row); // cỡ, hàng lề, bước mảng (t là mảng)
int gsl_slots(const GTy *t);                        // số location mà một varying chiếm
