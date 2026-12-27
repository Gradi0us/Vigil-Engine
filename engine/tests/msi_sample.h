// Gói tự tạo, CFB dùng mini stream, một CAB chứa một tệp.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define SAMPLE_CODE "{D24C56A9-B6DE-4531-A425-E58990AC445A}"
typedef unsigned char Octet;
typedef struct {
    const char *name;
    Octet data[4096];
    unsigned n;
} SampleStream;
static SampleStream streams[24];
static unsigned nsample, words, ncol;
static const char *dictionary[512];
static void put16(Octet *p, unsigned x) {
    p[0] = x;
    p[1] = x >> 8;
}
static void put32(Octet *p, unsigned x) {
    put16(p, x);
    put16(p + 2, x >> 16);
}
static SampleStream *stream(const char *name) {
    SampleStream *s = &streams[nsample++];
    s->name = name;
    return s;
}
static unsigned word(const char *s) {
    if (!s || !*s)
        return 0;
    for (unsigned i = 1; i <= words; i++)
        if (!strcmp(dictionary[i], s))
            return i;
    dictionary[++words] = s;
    return words;
}
static unsigned cols[4][128];
static void table(const char *name, unsigned width, unsigned count, const char **fields, const char **data) {
    SampleStream *s = stream(name);
    unsigned id = word(name);
    put16(streams[0].data + streams[0].n, id);
    streams[0].n += 2;
    for (unsigned j = 0; j < width; j++) {
        const char *key = fields[j];
        int number = *key == '#';
        cols[0][ncol] = id;
        cols[1][ncol] = 32769 + j;
        cols[2][ncol] = word(key + number);
        cols[3][ncol++] = 32768 + (number ? 0x502 : 0xdff) + (j ? 0 : 0x2000);
        for (unsigned i = 0; i < count; i++) {
            const char *v = data[i * width + j];
            put16(s->data + s->n, number ? 32768u + (unsigned)atoi(v) : word(v));
            s->n += 2;
        }
    }
}
#define TABLE(name, n, fields, ...)                                                                                  \
    do {                                                                                                             \
        const char *rows_[] = {__VA_ARGS__};                                                                         \
        table(name, n, sizeof(rows_) / sizeof(*rows_) / n, fields, rows_);                                           \
    } while (0)
#define KEYS(...) ((const char *[]){__VA_ARGS__})
static size_t sample(Octet *b, unsigned unit) {
    memset(b, 0, 65536);
    memset(streams, 0, sizeof streams);
    nsample = words = ncol = 0;
    stream("_Tables");
    stream("_Columns");
    TABLE("Property", 2, KEYS("Property", "Value"), "ProductCode", SAMPLE_CODE, "ProductName", "Vigil G4",
          "ProductVersion", "1.0.0", "Manufacturer", "Vigil");
    TABLE("Directory", 3, KEYS("Directory", "Directory_Parent", "DefaultDir"), "TARGETDIR", "", "SourceDir",
          "TempFolder", "TARGETDIR", ".", "APP", "TempFolder", "VigilG4Test");
    TABLE("Component", 6, KEYS("Component", "ComponentId", "Directory_", "#Attributes", "Condition", "KeyPath"),
          "main", "", "APP", "0", "", "payload");
    TABLE("File", 8,
          KEYS("File", "Component_", "FileName", "#FileSize", "Version", "Language", "#Attributes", "#Sequence"),
          "payload", "main", "test.txt", "5", "", "", "0", "1");
    TABLE("Media", 4, KEYS("#DiskId", "#LastSequence", "DiskPrompt", "Cabinet"), "1", "1", "", "#data.cab");
    TABLE("Registry", 6, KEYS("Registry", "#Root", "Key", "Name", "Value", "Component_"), "reg", "1",
          "Software\\VigilG4Test", "Test", "[ProductName]", "main",
          "machine", "2", "Software\\VigilG4Test", "Test", "[ProductName]", "main");
    TABLE("Shortcut", 6, KEYS("Shortcut", "Directory_", "Name", "Component_", "Target", "Arguments"), "link", "APP",
          "Test", "main", "[#payload]", "");
    TABLE("CreateFolder", 2, KEYS("Directory_", "Component_"), "APP", "main");
    TABLE("CustomAction", 4, KEYS("Action", "#Type", "Source", "Target"), "Abort", "19", "", "rollback");
    TABLE("InstallExecuteSequence", 3, KEYS("Action", "Condition", "#Sequence"), "CostInitialize", "", "100",
          "FileCost", "", "200", "CostFinalize", "", "300", "InstallValidate", "", "400", "InstallInitialize", "",
          "500", "RemoveShortcuts", "", "600", "RemoveRegistryValues", "", "700", "RemoveFiles", "", "800",
          "RemoveFolders", "", "900", "CreateFolders", "", "1000", "InstallFiles", "", "1100", "WriteRegistryValues",
          "", "1200", "CreateShortcuts", "", "1300", "RegisterUser", "", "1350", "RegisterProduct", "", "1400", "Abort", "FAIL = 1", "1500",
          "InstallFinalize", "", "1600");
    for (unsigned j = 0; j < 4; j++)
        for (unsigned i = 0; i < ncol; i++) {
            put16(streams[1].data + streams[1].n, cols[j][i]);
            streams[1].n += 2;
        }
    SampleStream *pool = stream("_StringPool"), *strings = stream("_StringData");
    put32(pool->data, 1252);
    pool->n = 4;
    for (unsigned j = 1; j <= words; j++) {
        unsigned n = (unsigned)strlen(dictionary[j]);
        put32(pool->data + pool->n, n + 65536);
        pool->n += 4;
        memcpy(strings->data + strings->n, dictionary[j], n);
        strings->n += n;
    }
    SampleStream *cab = stream("data.cab");
    Octet *p = cab->data;
    cab->n = 81;
    memcpy(p, "MSCF", 4);
    put32(p + 8, 81);
    put32(p + 16, 44);
    p[24] = 3;
    p[25] = 1;
    p[26] = 1;
    p[28] = 1;
    put32(p + 36, 68);
    p[40] = 1;
    p[44] = 5;
    memcpy(p + 60, "payload", 8);
    p[72] = 5;
    p[74] = 5;
    memcpy(p + 76, "hello", 5);
    SampleStream *summary = stream("\005SummaryInformation");
    summary->n = 100;
    p = summary->data;
    put16(p, 65534);
    p[24] = 1;
    put32(p + 44, 48);
    p[48] = 52;
    p[52] = 2;
    p[56] = 15;
    p[60] = 24;
    p[64] = 7;
    p[68] = 32;
    p[72] = 3;
    p[76] = 2;
    p[80] = 30;
    p[84] = sizeof "Intel;1033";
    memcpy(p + 88, "Intel;1033", sizeof "Intel;1033");
    memcpy(b, "\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1", 8);
    b[24] = 62;
    b[26] = unit == 512 ? 3 : 4;
    put16(b + 28, 65534);
    b[30] = unit == 512 ? 9 : 12;
    b[32] = 6;
    unsigned nd = ((nsample + 1) * 128 + unit - 1) / unit;
    if (unit == 4096)
        b[40] = nd;
    b[44] = 1;
    b[48] = 1;
    put32(b + 56, 4096);
    b[60] = nd + 1;
    b[64] = 1;
    put32(b + 68, 0xfffffffe);
    memset(b + 80, 255, 432);
    Octet *fat = b + unit, *dir = fat + unit, *mini = dir + unit * nd, *body = mini + unit;
    memset(fat, 255, unit);
    memset(mini, 255, unit);
    put32(fat, 0xfffffffd);
    for (unsigned j = 1; j <= nd; j++)
        put32(fat + 4 * j, j == nd ? 0xfffffffe : j + 1);
    put32(fat + 4 * (nd + 1), 0xfffffffe);
    unsigned sectors = 0;
    for (unsigned j = 0; j <= nsample; j++) {
        SampleStream *s = j ? &streams[j - 1] : NULL;
        const char *name = j ? s->name : "Root Entry";
        p = dir + 128 * j;
        unsigned len = 0;
        if (j && s != cab && s != summary) {
            put16(p, 0x4840);
            len = 2;
        }
        const char *abc = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz._";
        while (*name) {
            unsigned ch = (unsigned char)*name++;
            if (j && s != summary) {
                unsigned low = (unsigned)(strchr(abc, ch) - abc);
                ch = *name ? 0x3800 + low + 64 * (unsigned)(strchr(abc, *name++) - abc) : 0x4800 + low;
            }
            put16(p + len, ch);
            len += 2;
        }
        p[64] = len + 2;
        p[66] = j ? 2 : 5;
        p[67] = 1;
        memset(p + 68, 255, 12);
        if (!j) {
            put32(p + 76, 1);
            put32(p + 116, nd + 2);
            continue;
        }
        if (j < nsample)
            put32(p + 72, j + 1);
        put32(p + 116, sectors);
        put32(p + 120, s->n);
        memcpy(body + 64 * sectors, s->data, s->n);
        for (unsigned k = 0; k < s->n; k += 64) {
            put32(mini + 4 * sectors, k + 64 >= s->n ? 0xfffffffe : sectors + 1);
            sectors++;
        }
    }
    put32(dir + 120, 64 * sectors);
    unsigned end = nd + 2 + (sectors * 64 + unit - 1) / unit;
    for (unsigned j = nd + 2; j < end; j++)
        put32(fat + 4 * j, j + 1 == end ? 0xfffffffe : j + 1);
    return (end + 1) * unit;
}
