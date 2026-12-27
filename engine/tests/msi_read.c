#include "../nt_msi_goi.h"
#include "msi_sample.h"
#include <time.h>
static uint32_t seed = 0x47c0ffee;
static uint32_t draw(void) {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return seed;
}
static Octet b[65536], copy[65536];
static MBlob next_cab(void *p, const char *name) { return !strcmp(name, "b") ? *(MBlob *)p : (MBlob){0}; }
static int compressed(MDatabase *db, MBlob src) {
    static const Octet zip[] = {67, 75, 203, 72, 205, 201, 201, 7, 0};
    static const Octet lzx[] = {0, 48, 80, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 'h', 'e', 'l', 'l', 'o', 0};
    Octet data[128], part[128];
    MBlob out;
    for (int mode = 0; mode < 2; mode++) {
        size_t n = mode ? sizeof lzx : sizeof zip;
        memcpy(data, src.data, 76);
        memcpy(data + 76, mode ? lzx : zip, n);
        put32(data + 8, 76 + n);
        put16(data + 72, n);
        put16(data + 42, mode ? 0x0f03 : 1);
        if (!ms_cab(db, (MBlob){data, 76 + n}, "payload", NULL, NULL, &out) || out.size != 5 ||
            memcmp(out.data, "hello", 5))
            return 5 + mode;
    }
    memcpy(data, src.data, 36);
    data[30] = 2;
    memcpy(data + 36, "b\0a", 4);
    memcpy(data + 40, src.data + 36, 42);
    put32(data + 8, 82);
    put32(data + 16, 48);
    put32(data + 40, 72);
    put16(data + 56, 0xfffe);
    put32(data + 76, 2);
    memcpy(part, src.data, 36);
    part[30] = 1;
    part[34] = 1;
    memcpy(part + 36, "a\0b", 4);
    memcpy(part + 40, src.data + 36, 40);
    put32(part + 8, 83);
    put32(part + 16, 48);
    put32(part + 40, 72);
    put16(part + 56, 0xfffd);
    put16(part + 76, 3);
    memcpy(part + 80, "llo", 3);
    MBlob second = {part, 83};
    if (!ms_cab(db, (MBlob){data, 82}, "payload", next_cab, &second, &out) || out.size != 5 ||
        memcmp(out.data, "hello", 5))
        return 7;
    return 0;
}
int main(void) {
    clock_t start = clock();
    for (unsigned unit = 512; unit <= 4096; unit *= 8) {
        size_t n = sample(b, unit);
        MDatabase db = {0};
        if (!ms_parse(&db, b, n) || db.summary[15].value != 2 || !ms_table(&db, "File") ||
            !db.summary[7].text || strcmp(db.summary[7].text, "Intel;1033"))
            return 1;
        MBlob cab = ms_stream(&db, "data.cab", false), out;
        if (!ms_cab(&db, cab, "payload", NULL, NULL, &out) || out.size != 5 || memcmp(out.data, "hello", 5))
            return 2;
        int code = compressed(&db, cab);
        if (code)
            return code;
        for (size_t k = 0; k < cab.size; k++)
            if (ms_cab(&db, (MBlob){cab.data, k}, "payload", NULL, NULL, &out))
                return 3;
        for (int i = 0; i < 2500; i++) {
            MDatabase temp = {0};
            memcpy(copy, b, n);
            for (unsigned k = 1 + draw() % 6; k; k--)
                copy[draw() % n] ^= 1u << (draw() % 8);
            ms_parse(&temp, copy, i % 5 ? n : draw() % n);
            ms_clear(&temp);
            memcpy(copy, cab.data, cab.size);
            copy[draw() % cab.size] ^= 1u << (draw() % 8);
            ms_cab(&temp, (MBlob){copy, cab.size}, "payload", NULL, NULL, &out);
            ms_clear(&temp);
        }
        ms_clear(&db);
        put32(b + unit + 4, 1);
        if (ms_parse(&db, b, n))
            return 4;
        ms_clear(&db);
    }
    printf("msi_read: 5000 CFB + 5000 CAB, %.3fs\n", (double)(clock() - start) / CLOCKS_PER_SEC);
    return 0;
}
