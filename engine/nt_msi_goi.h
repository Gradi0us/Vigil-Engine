#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
typedef struct {
    unsigned char *data;
    size_t size;
} MBlob;
typedef struct {
    char *name;
    MBlob blob;
    bool table;
} MStream;
typedef struct {
    char *name;
    unsigned type;
} MColumn;
typedef struct {
    char *name;
    int count, rows;
    MColumn *cols;
    char ***row;
} MTable;
typedef struct {
    unsigned type;
    uint64_t value;
    char *text;
} MSummary;
typedef struct {
    struct MBlock *blocks;
    size_t used;
    MStream *streams;
    int ns, nt, width;
    char **strings;
    unsigned nstrings;
    MTable *tables;
    MSummary summary[32];
} MDatabase;
void *ms_space(MDatabase *, size_t);
char *ms_copy(MDatabase *, const char *);
void ms_clear(MDatabase *);
bool ms_parse(MDatabase *, const unsigned char *, size_t);
MTable *ms_table(MDatabase *, const char *);
MBlob ms_stream(MDatabase *, const char *, bool);
typedef MBlob (*MCabNext)(void *, const char *);
bool ms_cab(MDatabase *, MBlob, const char *, MCabNext, void *, MBlob *);
bool ms_transform(MDatabase *, MBlob, unsigned);
