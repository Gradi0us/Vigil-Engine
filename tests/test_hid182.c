#include <assert.h>
#include "../engine/vg_hid.h"

int main(void) {
    VgHidDesc d = { VG_HID_MAGIC, 2 };
    assert(vg_hid_kind(&d) == 2 && !vg_hid_kind(NULL));
    d.signature++;
    assert(!vg_hid_kind(&d));
    uint8_t keys[9] = { 0, 0x82, 0, 4, 4, 5, 7 };
    VgHidData data[14] = {0};
    uint32_t n = 4;
    assert(vg_hid_data(2, 0, data, &n, keys, 9) == VG_HID_ERR(7));
    assert(n == 5 && data[0].value == 0);
    assert(vg_hid_data(2, 0, data, &n, keys, 9) == VG_HID_OK);
    assert(data[0].index == 1 && data[1].index == 7 && data[2].index == 11 && data[4].index == 14);
    assert(vg_hid_init(2, 0, 1, keys, 9) == VG_HID_ERR(0x10));
    assert(vg_hid_init(2, 0, 0, keys, 8) == VG_HID_ERR(3) && keys[1] == 0x82);
    assert(vg_hid_init(2, 0, 0, keys, 9) == VG_HID_OK && !keys[1]);
    assert(vg_hid_init(2, 3, 0, keys, 9) == VG_HID_ERR(2));
    assert(vg_hid_init(0, 0, 0, keys, 9) == VG_HID_ERR(1));
    uint8_t mouse[] = { 0, 31, 13, 255, 0 };
    n = vg_hid_max(1, 0);
    assert(n == 8 && vg_hid_max(2, 0) == 14 && !vg_hid_max(1, 1));
    assert(vg_hid_data(1, 0, data, &n, mouse, 5) == VG_HID_OK && n == 8);
    assert(data[5].value == 13 && data[6].value == 255);
    assert(vg_hid_set_array(1, 0, 1, 0, 48, mouse, 5) == VG_HID_ERR(11));
    assert(vg_hid_set_array(1, 0, 1, 0, 84, mouse, 5) == VG_HID_ERR(4));
    return 0;
}
