// Vẽ chữ bằng FreeType rồi ghi PNG bằng libpng. Tham số: tệp phông, tệp PNG ra.
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include <png.h>
#include <stdlib.h>
#include <string.h>
enum { W = 640, H = 360 };
static unsigned char px[H][W * 3];
int main(int argc, char **argv) {
    FT_Library lib; FT_Face f; png_structp p; png_infop i; FILE *o; unsigned sum = 1, s2 = 0;
    static const unsigned text[] = { 'V', 'i', 'g', 'i', 'l', ' ', 0x110, 0x1ED9, 'n', 'g', ' ', 'c', 0x1A1, ' ', 0x3A9, 0x416, '&', '@', 0 };
    if (argc < 3 || FT_Init_FreeType(&lib) || FT_New_Face(lib, argv[1], 0, &f)) { puts("khong mo duoc phong"); return 1; }
    memset(px, 255, sizeof px);
    printf("%s %s %ld glyph\n", f->family_name, f->style_name, f->num_glyphs);
    for (int row = 0; row < 7; row++) {
        FT_Vector pen = { 640, (H - 40 - row * 46) * 64 }; FT_Matrix m = { 0x10000, row * 0x800, 0, 0x10000 };
        FT_Set_Char_Size(f, 0, (10 + row * 5) * 64, 96, 96);
        for (const unsigned *t = text; *t; t++) {
            FT_Set_Transform(f, &m, &pen);
            if (FT_Load_Char(f, *t, FT_LOAD_RENDER | (row & 1 ? FT_LOAD_NO_HINTING : FT_LOAD_FORCE_AUTOHINT))) { printf("thieu %x\n", *t); continue; }
            FT_GlyphSlot g = f->glyph;
            for (unsigned y = 0; y < g->bitmap.rows; y++) for (unsigned x = 0; x < g->bitmap.width; x++) {
                int X = g->bitmap_left + (int)x, Y = H - g->bitmap_top + (int)y, v = g->bitmap.buffer[y * (unsigned)g->bitmap.pitch + x];
                if (X >= 0 && X < W && Y >= 0 && Y < H) for (int k = 0; k < 3; k++) px[Y][X * 3 + k] = (unsigned char)(px[Y][X * 3 + k] * (255 - v) / 255 + (k * row * 20) * v / 255);
            }
            pen.x += g->advance.x; pen.y += g->advance.y;
        }
    }
    for (size_t k = 0; k < sizeof px; k++) { sum = (sum + ((unsigned char *)px)[k]) % 65521; s2 = (s2 + sum) % 65521; }
    printf("adler %08x\n", s2 << 16 | sum);
    if (!(o = fopen(argv[2], "wb"))) return 2;
    p = png_create_write_struct(PNG_LIBPNG_VER_STRING, 0, 0, 0); i = png_create_info_struct(p);
    if (setjmp(png_jmpbuf(p))) return 3;
    png_init_io(p, o); png_set_IHDR(p, i, W, H, 8, PNG_COLOR_TYPE_RGB, 0, 0, 0); png_write_info(p, i);
    for (int y = 0; y < H; y++) png_write_row(p, px[y]);
    png_write_end(p, i); png_destroy_write_struct(&p, &i); fclose(o);
    FT_Done_Face(f); FT_Done_FreeType(lib);
    puts("xong"); return 0;
}
