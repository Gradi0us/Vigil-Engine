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
