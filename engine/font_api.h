// Phần của font.c mà DirectWrite và Direct2D dùng. font.c nằm trong nt_gdi.c.
#pragma once
#include "nt.h"
typedef struct { void *face; const u16 *family, *style; const char *path; const u8 *data; size_t size; int index, upem, glyphs, asc, desc, gap, xh, cap, under_y, under_h, strike_y, strike_h, weight; bool italic, fixed, symbol; float wide; } VFont; // số đo theo đơn vị phông; wide: co giãn bề ngang khi thay phông Windows
typedef struct { float x[3], y[3]; u8 op; } VSeg;       // op: 0 dời tới, 1 đoạn thẳng, 2 cong bậc hai, 3 cong bậc ba. Điểm cuối ở [0], điểm điều khiển ở [1], [2]
int vfont_count(void); void *vfont_at(int i); bool vfont_info(void *face, VFont *o);
bool vfont_find(const u16 *name, int weight, bool italic, bool exact, VFont *o); const char *vfont_subst(int i);
void *vfont_borrow(u32 ch); u32 vfont_gid(void *f, u32 ch); int vfont_advance(void *f, u32 gid); int vfont_kern(void *f, u32 l, u32 r);
VSeg *vfont_outline(void *f, u32 gid, int *n); const u8 *vfont_table(void *f, u32 tag, u32 *len); void *vfont_load(const void *p, size_t n, int index);
