#pragma once
#include <stdint.h>
#include <string.h>

// Opaque data returned by RIDI_PREPARSEDDATA. Only the two virtual Raw Input
// devices are represented. Never read lengths or offsets from guest memory.
typedef struct { uint32_t signature, kind; } VgHidDesc;
typedef struct { uint16_t index, reserved; uint32_t value; } VgHidData;
#define VG_HID_MAGIC 0x31444856u
#define VG_HID_OK 0x00110000u
#define VG_HID_ERR(n) (0xc0110000u + (n))

static inline unsigned vg_hid_kind(const void *p) {
    VgHidDesc d;
    if (!p) return 0;
    memcpy(&d, p, sizeof d);
    return d.signature == VG_HID_MAGIC && (d.kind == 1 || d.kind == 2) ? d.kind : 0;
}
static inline unsigned vg_hid_size(unsigned kind, unsigned type) {
    // Report ID 0, five buttons and three relative axes. Keyboard uses the
    // boot layout (modifiers, reserved, six key selectors) plus LED output.
    if (kind == 1) return type == 0 ? 5 : 0;
    if (kind == 2) return type == 0 ? 9 : type == 1 ? 2 : 0;
    return 0;
}
static inline unsigned vg_hid_max(unsigned kind, unsigned type) {
    if (!vg_hid_size(kind, type)) return 0;
    return type ? 5 : kind == 1 ? 8 : 14;
}
static inline uint32_t vg_hid_check(unsigned kind, unsigned type, const uint8_t *report, unsigned len) {
    if (!kind) return VG_HID_ERR(1);
    if (type > 2) return VG_HID_ERR(2);
    unsigned size = vg_hid_size(kind, type);
    if (!size) return VG_HID_ERR(0x10);
    if (!report || len != size) return VG_HID_ERR(3);
    return VG_HID_OK;
}
static inline uint32_t vg_hid_init(unsigned kind, unsigned type, uint8_t id, uint8_t *report, unsigned len) {
    uint32_t status = vg_hid_check(kind, type, report, len);
    if (status != VG_HID_OK) return status;
    if (id) return VG_HID_ERR(0x10);
    memset(report, 0, len);
    return VG_HID_OK;
}
static inline uint32_t vg_hid_data(unsigned kind, unsigned type, VgHidData *out, uint32_t *count, const uint8_t *report, unsigned len) {
    uint32_t status = vg_hid_check(kind, type, report, len);
    if (status != VG_HID_OK) return status;
    if (report[0]) return VG_HID_ERR(0x10);
    if (!count) return VG_HID_ERR(7);
    VgHidData data[14];
    unsigned n = 0;
    unsigned buttons = kind == 2 && !type ? 8 : 5;
    for (unsigned i = 0; i < buttons; i++)
        if (report[1] & (1u << i)) data[n++] = (VgHidData){ (uint16_t)i, 0, 1 };
    if (kind == 1) {
        for (unsigned i = 0; i < 3; i++) data[n++] = (VgHidData){ (uint16_t)(5 + i), 0, report[2+i] };
    } else if (!type) {
        for (unsigned i = 3; i < 9; i++) {
            unsigned key = report[i];
            if (!key || key >= 224 || memchr(report + 3, (int)key, i - 3)) continue;
            data[n++] = (VgHidData){ (uint16_t)(7 + key), 0, 1 };
        }
    }
    uint32_t capacity = *count;
    *count = n;
    if (capacity < n || (!out && n)) return VG_HID_ERR(7);
    if (n) memcpy(out, data, n * sizeof(*data));
    return VG_HID_OK;
}
static inline uint32_t vg_hid_set_array(unsigned kind, unsigned type, unsigned page, unsigned link, unsigned usage, const uint8_t *report, unsigned len) {
    uint32_t status = vg_hid_check(kind, type, report, len);
    if (status != VG_HID_OK) return status;
    if (report[0]) return VG_HID_ERR(0xA);
    // Boot keyboard selectors and LEDs are buttons, not value arrays.
    // Mouse axes are scalar values. Do not overwrite either with array bytes.
    if (!link && kind == 1 && page == 1 && (usage == 0x30 || usage == 0x31 || usage == 0x38))
        return VG_HID_ERR(0xB);
    return VG_HID_ERR(4);
}

// HIDP_BUTTON_CAPS and HIDP_VALUE_CAPS share a 16-byte header and a
// 16-byte range union at offset 56, on both Windows architectures.
typedef struct {
    uint16_t page;
    uint8_t id, alias;
    uint16_t bits, link, link_usage, link_page;
    uint8_t range, string_range, designator_range, absolute;
    uint8_t nullable, reserved;
    uint16_t bit_size, count, padding[5];
    uint32_t unit_exponent, units;
    int32_t logical_min, logical_max, physical_min, physical_max;
    uint16_t lo, hi, string_lo, string_hi, design_lo, design_hi, first, last;
} VgHidCap;
_Static_assert(sizeof(VgHidCap) == 72, "HIDP caps ABI");
static inline uint32_t vg_hid_caps(unsigned kind, unsigned type, int value,
        unsigned page, unsigned link, unsigned usage, void *out, uint16_t *count) {
    if (!kind) return VG_HID_ERR(1);
    if (type > 2) return VG_HID_ERR(2);
    if (!count) return VG_HID_ERR(7);
    unsigned available = *count, n = 0;
    *count = 0;
    if (link || !vg_hid_size(kind, type)) return VG_HID_ERR(4);
    unsigned entries = value ? (kind == 1 ? 3u : 0u) : (kind == 2 && !type ? 2u : 1u);
    for (unsigned i = 0; i < entries; i++) {
        VgHidCap v = {0};
        v.link_usage = kind == 1 ? 2 : 6;
        v.link_page = 1;
        if (value) {
            v.page = 1;
            v.bits = 6; // Data, Variable, Relative
            v.bit_size = 8;
            v.count = 1;
            v.logical_min = v.physical_min = -127;
            v.logical_max = v.physical_max = 127;
            v.lo = (uint16_t)(i == 2 ? 0x38 : 0x30 + i);
            v.first = (uint16_t)(5 + i);
        } else {
            v.bits = i ? 0 : 2;
            v.range = v.absolute = 1;
            if (kind == 1 || type) {
                v.page = kind == 1 ? 9 : 8;
                v.lo = 1; v.hi = 5; v.first = 0; v.last = 4;
            } else {
                v.page = 7;
                v.lo = i ? 1 : 224; v.hi = i ? 223 : 231;
                v.first = i ? 8 : 0; v.last = i ? 230 : 7;
            }
        }
        if ((page && page != v.page) || (usage && (usage < v.lo || usage > (v.range ? v.hi : v.lo)))) continue;
        if (out && n < available) memcpy((uint8_t *)out + n * sizeof v, &v, sizeof v);
        n++;
    }
    *count = (uint16_t)n;
    if (!n) return VG_HID_ERR(4);
    return out && available >= n ? VG_HID_OK : VG_HID_ERR(7);
}
static inline unsigned vg_hid_usage_count(unsigned kind, unsigned type, unsigned page) {
    if (!vg_hid_size(kind, type)) return 0;
    unsigned expected = kind == 1 ? 9 : type ? 8 : 7;
    if (page && page != expected) return 0;
    return kind == 2 && !type ? 14 : 5;
}
static inline uint32_t vg_hid_usages(unsigned kind, unsigned type, unsigned page, unsigned link,
        int extended, void *out, uint32_t *count, const uint8_t *report, unsigned len) {
    VgHidData data[14];
    uint32_t entries = 14, n = 0;
    uint32_t status = vg_hid_data(kind, type, data, &entries, report, len);
    if (status != VG_HID_OK) return status;
    if (!count) return VG_HID_ERR(7);
    uint32_t available = *count;
    *count = 0;
    if (link || !vg_hid_usage_count(kind, type, page)) return VG_HID_ERR(4);
    uint16_t usage_page = kind == 1 ? 9 : type ? 8 : 7;
    for (uint32_t i = 0; i < entries; i++) {
        unsigned idx = data[i].index;
        if (kind == 1 && idx >= 5) continue;
        unsigned usage = kind == 2 && !type ? (idx < 8 ? idx + 224 : idx - 7) : idx + 1;
        uint16_t pair[2] = { (uint16_t)usage, usage_page };
        size_t size = extended ? 4 : 2;
        if (out && n < available) memcpy((uint8_t *)out + n * size, pair, size);
        n++;
    }
    *count = n;
    return n && (!out || available < n) ? VG_HID_ERR(7) : VG_HID_OK;
}
static inline uint32_t vg_hid_axis(unsigned kind, unsigned type, unsigned page, unsigned link,
        unsigned usage, uint32_t *dst, uint32_t raw, int write, int scaled, uint8_t *report, unsigned len) {
    uint32_t status = vg_hid_check(kind, type, report, len);
    if (status != VG_HID_OK) return status;
    if (report[0]) return VG_HID_ERR(0xA);
    if (kind != 1 || page != 1 || link) return VG_HID_ERR(4);
    unsigned pos = usage == 0x30 ? 2 : usage == 0x31 ? 3 : usage == 0x38 ? 4 : 0;
    if (!pos) return VG_HID_ERR(4);
    if (write) {
        if (scaled && ((int32_t)raw < -127 || (int32_t)raw > 127)) return VG_HID_ERR(5);
        report[pos] = (uint8_t)raw;
    } else {
        if (!dst) return VG_HID_ERR(7);
        if (scaled && report[pos] == 128) return VG_HID_ERR(5);
        *dst = scaled ? (uint32_t)(int32_t)(int8_t)report[pos] : report[pos];
    }
    return VG_HID_OK;
}
