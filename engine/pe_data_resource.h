// Read a single PE resource as data. No image loader, code execution, import
// resolution, or process-wide mapping. A large EXE can live on removable media.
#ifndef VIGIL_PE_DATA_RESOURCE_H
#define VIGIL_PE_DATA_RESOURCE_H
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    int fd;
    uint64_t size, root;
    uint32_t limit;
    unsigned section_count;
    unsigned char sections[96][40];
} PeDataFile;

typedef struct {
    uint16_t type;
    uint16_t id;              // zero selects first when name is NULL
    uint16_t language;        // zero selects first
    const uint16_t *name;     // optional UTF-16 name
    uint32_t maximum;
} PeDataRequest;

static uint16_t pe_data16(const unsigned char *p) {
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}
static uint32_t pe_data32(const unsigned char *p) {
    return pe_data16(p) | (uint32_t)pe_data16(p + 2) << 16;
}
static bool pe_read_range(const PeDataFile *file, uint64_t pos, void *data, size_t len) {
    if (pos > file->size || len > file->size - pos) return false;
    unsigned char *dst = data;
    while (len) {
        ssize_t n = pread(file->fd, dst, len, (off_t)pos);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) return false;
        dst += n;
        pos += (size_t)n;
        len -= (size_t)n;
    }
    return true;
}
static bool pe_data_offset(const PeDataFile *file, uint32_t addr, uint32_t len,
                           uint64_t *offset, uint32_t *available) {
    for (unsigned i = 0; i < file->section_count; ++i) {
        const unsigned char *s = file->sections[i];
        uint32_t va = pe_data32(s+12), raw = pe_data32(s+16), start = pe_data32(s+20);
        if (addr < va || addr-va >= raw || len > raw-(addr-va) || !start) continue;
        *offset = (uint64_t)start + (addr-va);
        if (available) *available = raw - (addr-va);
        return true;
    }
    return false;
}
static bool pe_data_headers(PeDataFile *f) {
    unsigned char dos[64], nt[24], optional[136];
    if (!pe_read_range(f, 0, dos, sizeof dos) || pe_data16(dos) != 0x5a4d) return false;
    uint64_t off = pe_data32(dos+60);
    if (!pe_read_range(f, off, nt, sizeof nt) || pe_data32(nt) != 0x4550) return false;
    unsigned size = pe_data16(nt+20);
    f->section_count = pe_data16(nt+6);
    if (!f->section_count || f->section_count > 96 || size < 120) return false;
    off += sizeof nt;
    if (!pe_read_range(f, off, optional, size < sizeof optional ? size : sizeof optional)) return false;
    uint16_t magic = pe_data16(optional);
    if (magic != 0x10b && magic != 0x20b) return false;
    unsigned base = magic == 0x10b ? 96 : 112;
    if (size < base+24 || pe_data32(optional+base-4) < 3) return false;
    uint32_t root = pe_data32(optional+base+16), available;
    f->limit = pe_data32(optional+base+20);
    if (!root || f->limit < 16 ||
        !pe_read_range(f, off+size, f->sections, f->section_count*40) ||
        !pe_data_offset(f, root, 16, &f->root, &available)) return false;
    if (f->limit > available) f->limit = available;
    return true;
}
static bool pe_data_sub(const PeDataFile *f, uint64_t at, void *data, size_t n) {
    return at <= f->limit && n <= f->limit - at && pe_read_range(f, f->root+at, data, n);
}
static bool pe_data_name(const PeDataFile *f, uint32_t at, const uint16_t *want) {
    unsigned char buf[256];
    if (!pe_data_sub(f, at, buf, 2)) return false;
    unsigned len = pe_data16(buf);
    for (unsigned i = 0; i < len;) {
        unsigned take = len-i < 128 ? len-i : 128;
        if (!pe_data_sub(f, (uint64_t)at+2+2*i, buf, 2*take)) return false;
        for (unsigned j = 0; j < take; j++, i++) {
            uint16_t a = want[i], b = pe_data16(buf+2*j);
            if (!a) return false;
            if (a >= 'a' && a <= 'z') a -= 32;
            if (b >= 'a' && b <= 'z') b -= 32;
            if (a != b) return false;
        }
    }
    return !want[len];
}
// Return a Win32 resource error. The caller owns the result on success.
static unsigned pe_read_data(int fd, const PeDataRequest *req, unsigned char **out, uint32_t *length) {
    *out = NULL;
    *length = 0;
    struct stat st;
    if (fstat(fd, &st) || !S_ISREG(st.st_mode) || st.st_size < 64) return 1812;
    PeDataFile f = {.fd=fd, .size=(uint64_t)st.st_size};
    if (!pe_data_headers(&f)) return 1812;
    uint32_t at = 0;
    for (int level = 0; level < 3; ++level) {
        uint16_t id = !level ? req->type : level == 1 ? req->id : req->language;
        const uint16_t *name = level == 1 ? req->name : NULL;
        unsigned char header[16], entries[512];
        if (!pe_data_sub(&f, at, header, sizeof header)) return 1812;
        uint32_t count = pe_data16(header+12) + pe_data16(header+14);
        if ((uint64_t)at + 16 + count*8 > f.limit) return 1812;
        bool found = false;
        for (uint32_t i = 0; i < count && !found;) {
            uint32_t take = count-i < 64 ? count-i : 64;
            if (!pe_data_sub(&f, (uint64_t)at+16+i*8, entries, take*8)) return 1812;
            for (unsigned j = 0; j < take; ++j) {
                const unsigned char *row = entries + j*8;
                uint32_t key = pe_data32(row), value = pe_data32(row+4);
                if (name) {
                    if (!(key >> 31) || !pe_data_name(&f, key & 0x7fffffff, name)) continue;
                } else if (id && id != key) continue;
                if ((value >> 31) != (level < 2)) return 1812;
                at = value & 0x7fffffff;
                found = true;
                break;
            }
            i += take;
        }
        if (!found) return 1813u + (unsigned)level;
    }
    unsigned char entry[16];
    if (!pe_data_sub(&f, at, entry, sizeof entry)) return 1812;
    uint32_t address = pe_data32(entry), count = pe_data32(entry+4);
    uint64_t offset;
    if (!count || count > req->maximum || !pe_data_offset(&f, address, count, &offset, NULL)) return 1812;
    unsigned char *data = malloc(count);
    if (!data) return 8;
    if (!pe_read_range(&f, offset, data, count)) { free(data); return 1812; }
    *out = data;
    *length = count;
    return 0;
}
#endif
