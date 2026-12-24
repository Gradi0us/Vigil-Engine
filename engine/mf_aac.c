// Bộ giải mã AAC-LC viết tay theo ISO/IEC 13818-7 và 14496-3: M/S, cường độ, PNS, TNS, cửa sổ sin và KBD. HE-AAC: chỉ ra phần lõi (nửa tần số).
#pragma GCC optimize("O3", "wrapv")
#include "mf_dec.h"
#include <math.h>

#define MIN(a, b) ((a) < (b) ? (a) : (b))
typedef struct { const u8 *p; u32 bits, at; } Bits;   // sau p có ít nhất 8 byte 0
static inline u32 show(const Bits *b, int n) { if (b->at >= b->bits) return 0; u64 v; memcpy(&v, b->p + (b->at >> 3), 8); return (u32)(__builtin_bswap64(v) << (b->at & 7) >> (64 - n)); }
static inline u32 get(Bits *b, int n) { if (!n) return 0; const u32 v = show(b, n); b->at += (u32)n; return v; }

// ---- bảng mã ----
static const u32 sf_code[121] = { 0x3ffe8,0x3ffe6,0x3ffe7,0x3ffe5,0x7fff5,0x7fff1,0x7ffed,0x7fff6,0x7ffee,0x7ffef,0x7fff0,0x7fffc,0x7fffd,0x7ffff,0x7fffe,0x7fff7,0x7fff8,0x7fffb,0x7fff9,0x3ffe4,0x7fffa,0x3ffe3,0x1ffef,0x1fff0,0x0fff5,0x1ffee,0x0fff2,0x0fff3,0x0fff4,0x0fff1,0x07ff6,0x07ff7,0x03ff9,0x03ff5,0x03ff7,0x03ff3,0x03ff6,0x03ff2,0x01ff7,0x01ff5,0x00ff9,0x00ff7,0x00ff6,0x007f9,0x00ff4,0x007f8,0x003f9,0x003f7,0x003f5,0x001f8,0x001f7,0x000fa,0x000f8,0x000f6,0x00079,0x0003a,0x00038,0x0001a,0x0000b,0x00004,0x00000,0x0000a,0x0000c,0x0001b,0x00039,0x0003b,0x00078,0x0007a,0x000f7,0x000f9,0x001f6,0x001f9,0x003f4,0x003f6,0x003f8,0x007f5,0x007f4,0x007f6,0x007f7,0x00ff5,0x00ff8,0x01ff4,0x01ff6,0x01ff8,0x03ff8,0x03ff4,0x0fff0,0x07ff4,0x0fff6,0x07ff5,0x3ffe2,0x7ffd9,0x7ffda,0x7ffdb,0x7ffdc,0x7ffdd,0x7ffde,0x7ffd8,0x7ffd2,0x7ffd3,0x7ffd4,0x7ffd5,0x7ffd6,0x7fff2,0x7ffdf,0x7ffe7,0x7ffe8,0x7ffe9,0x7ffea,0x7ffeb,0x7ffe6,0x7ffe0,0x7ffe1,0x7ffe2,0x7ffe3,0x7ffe4,0x7ffe5,0x7ffd7,0x7ffec,0x7fff4,0x7fff3 };
static const u8 sf_len[121] = { 18,18,18,18,19,19,19,19,19,19,19,19,19,19,19,19,19,19,19,18,19,18,17,17,16,17,16,16,16,16,15,15,14,14,14,14,14,14,13,13,12,12,12,11,12,11,10,10,10,9,9,8,8,8,7,6,6,5,4,3,1,4,4,5,6,6,7,7,8,8,9,9,10,10,10,11,11,11,11,12,12,13,13,13,14,14,16,15,16,15,18,19,19,19,19,19,19,19,19,19,19,19,19,19,19,19,19,19,19,19,19,19,19,19,19,19,19,19,19,19,19 };
static const u16 c1[81] = { 0x7f8,0x1f1,0x7fd,0x3f5,0x068,0x3f0,0x7f7,0x1ec,0x7f5,0x3f1,0x072,0x3f4,0x074,0x011,0x076,0x1eb,0x06c,0x3f6,0x7fc,0x1e1,0x7f1,0x1f0,0x061,0x1f6,0x7f2,0x1ea,0x7fb,0x1f2,0x069,0x1ed,0x077,0x017,0x06f,0x1e6,0x064,0x1e5,0x067,0x015,0x062,0x012,0x000,0x014,0x065,0x016,0x06d,0x1e9,0x063,0x1e4,0x06b,0x013,0x071,0x1e3,0x070,0x1f3,0x7fe,0x1e7,0x7f3,0x1ef,0x060,0x1ee,0x7f0,0x1e2,0x7fa,0x3f3,0x06a,0x1e8,0x075,0x010,0x073,0x1f4,0x06e,0x3f7,0x7f6,0x1e0,0x7f9,0x3f2,0x066,0x1f5,0x7ff,0x1f7,0x7f4 };
static const u8 l1[81] = { 11,9,11,10,7,10,11,9,11,10,7,10,7,5,7,9,7,10,11,9,11,9,7,9,11,9,11,9,7,9,7,5,7,9,7,9,7,5,7,5,1,5,7,5,7,9,7,9,7,5,7,9,7,9,11,9,11,9,7,9,11,9,11,10,7,9,7,5,7,9,7,10,11,9,11,10,7,9,11,9,11 };
static const u16 c2[81] = { 0x1f3,0x06f,0x1fd,0x0eb,0x023,0x0ea,0x1f7,0x0e8,0x1fa,0x0f2,0x02d,0x070,0x020,0x006,0x02b,0x06e,0x028,0x0e9,0x1f9,0x066,0x0f8,0x0e7,0x01b,0x0f1,0x1f4,0x06b,0x1f5,0x0ec,0x02a,0x06c,0x02c,0x00a,0x027,0x067,0x01a,0x0f5,0x024,0x008,0x01f,0x009,0x000,0x007,0x01d,0x00b,0x030,0x0ef,0x01c,0x064,0x01e,0x00c,0x029,0x0f3,0x02f,0x0f0,0x1fc,0x071,0x1f2,0x0f4,0x021,0x0e6,0x0f7,0x068,0x1f8,0x0ee,0x022,0x065,0x031,0x002,0x026,0x0ed,0x025,0x06a,0x1fb,0x072,0x1fe,0x069,0x02e,0x0f6,0x1ff,0x06d,0x1f6 };
static const u8 l2[81] = { 9,7,9,8,6,8,9,8,9,8,6,7,6,5,6,7,6,8,9,7,8,8,6,8,9,7,9,8,6,7,6,5,6,7,6,8,6,5,6,5,3,5,6,5,6,8,6,7,6,5,6,8,6,8,9,7,9,8,6,8,8,7,9,8,6,7,6,4,6,8,6,7,9,7,9,7,6,8,9,7,9 };
static const u16 c3[81] = { 0x0000,0x0009,0x00ef,0x000b,0x0019,0x00f0,0x01eb,0x01e6,0x03f2,0x000a,0x0035,0x01ef,0x0034,0x0037,0x01e9,0x01ed,0x01e7,0x03f3,0x01ee,0x03ed,0x1ffa,0x01ec,0x01f2,0x07f9,0x07f8,0x03f8,0x0ff8,0x0008,0x0038,0x03f6,0x0036,0x0075,0x03f1,0x03eb,0x03ec,0x0ff4,0x0018,0x0076,0x07f4,0x0039,0x0074,0x03ef,0x01f3,0x01f4,0x07f6,0x01e8,0x03ea,0x1ffc,0x00f2,0x01f1,0x0ffb,0x03f5,0x07f3,0x0ffc,0x00ee,0x03f7,0x7ffe,0x01f0,0x07f5,0x7ffd,0x1ffb,0x3ffa,0xffff,0x00f1,0x03f0,0x3ffc,0x01ea,0x03ee,0x3ffb,0x0ff6,0x0ffa,0x7ffc,0x07f2,0x0ff5,0xfffe,0x03f4,0x07f7,0x7ffb,0x0ff7,0x0ff9,0x7ffa };
static const u8 l3[81] = { 1,4,8,4,5,8,9,9,10,4,6,9,6,6,9,9,9,10,9,10,13,9,9,11,11,10,12,4,6,10,6,7,10,10,10,12,5,7,11,6,7,10,9,9,11,9,10,13,8,9,12,10,11,12,8,10,15,9,11,15,13,14,16,8,10,14,9,10,14,12,12,15,11,12,16,10,11,15,12,12,15 };
static const u16 c4[81] = { 0x007,0x016,0x0f6,0x018,0x008,0x0ef,0x1ef,0x0f3,0x7f8,0x019,0x017,0x0ed,0x015,0x001,0x0e2,0x0f0,0x070,0x3f0,0x1ee,0x0f1,0x7fa,0x0ee,0x0e4,0x3f2,0x7f6,0x3ef,0x7fd,0x005,0x014,0x0f2,0x009,0x004,0x0e5,0x0f4,0x0e8,0x3f4,0x006,0x002,0x0e7,0x003,0x000,0x06b,0x0e3,0x069,0x1f3,0x0eb,0x0e6,0x3f6,0x06e,0x06a,0x1f4,0x3ec,0x1f0,0x3f9,0x0f5,0x0ec,0x7fb,0x0ea,0x06f,0x3f7,0x7f9,0x3f3,0xfff,0x0e9,0x06d,0x3f8,0x06c,0x068,0x1f5,0x3ee,0x1f2,0x7f4,0x7f7,0x3f1,0xffe,0x3ed,0x1f1,0x7f5,0x7fe,0x3f5,0x7fc };
static const u8 l4[81] = { 4,5,8,5,4,8,9,8,11,5,5,8,5,4,8,8,7,10,9,8,11,8,8,10,11,10,11,4,5,8,4,4,8,8,8,10,4,4,8,4,4,7,8,7,9,8,8,10,7,7,9,10,9,10,8,8,11,8,7,10,11,10,12,8,7,10,7,7,9,10,9,11,11,10,12,10,9,11,11,10,11 };
static const u16 c5[81] = { 0x1fff,0x0ff7,0x07f4,0x07e8,0x03f1,0x07ee,0x07f9,0x0ff8,0x1ffd,0x0ffd,0x07f1,0x03e8,0x01e8,0x00f0,0x01ec,0x03ee,0x07f2,0x0ffa,0x0ff4,0x03ef,0x01f2,0x00e8,0x0070,0x00ec,0x01f0,0x03ea,0x07f3,0x07eb,0x01eb,0x00ea,0x001a,0x0008,0x0019,0x00ee,0x01ef,0x07ed,0x03f0,0x00f2,0x0073,0x000b,0x0000,0x000a,0x0071,0x00f3,0x07e9,0x07ef,0x01ee,0x00ef,0x0018,0x0009,0x001b,0x00eb,0x01e9,0x07ec,0x07f6,0x03eb,0x01f3,0x00ed,0x0072,0x00e9,0x01f1,0x03ed,0x07f7,0x0ff6,0x07f0,0x03e9,0x01ed,0x00f1,0x01ea,0x03ec,0x07f8,0x0ff9,0x1ffc,0x0ffc,0x0ff5,0x07ea,0x03f3,0x03f2,0x07f5,0x0ffb,0x1ffe };
static const u8 l5[81] = { 13,12,11,11,10,11,11,12,13,12,11,10,9,8,9,10,11,12,12,10,9,8,7,8,9,10,11,11,9,8,5,4,5,8,9,11,10,8,7,4,1,4,7,8,11,11,9,8,5,4,5,8,9,11,11,10,9,8,7,8,9,10,11,12,11,10,9,8,9,10,11,12,13,12,12,11,10,10,11,12,13 };
static const u16 c6[81] = { 0x7fe,0x3fd,0x1f1,0x1eb,0x1f4,0x1ea,0x1f0,0x3fc,0x7fd,0x3f6,0x1e5,0x0ea,0x06c,0x071,0x068,0x0f0,0x1e6,0x3f7,0x1f3,0x0ef,0x032,0x027,0x028,0x026,0x031,0x0eb,0x1f7,0x1e8,0x06f,0x02e,0x008,0x004,0x006,0x029,0x06b,0x1ee,0x1ef,0x072,0x02d,0x002,0x000,0x003,0x02f,0x073,0x1fa,0x1e7,0x06e,0x02b,0x007,0x001,0x005,0x02c,0x06d,0x1ec,0x1f9,0x0ee,0x030,0x024,0x02a,0x025,0x033,0x0ec,0x1f2,0x3f8,0x1e4,0x0ed,0x06a,0x070,0x069,0x074,0x0f1,0x3fa,0x7ff,0x3f9,0x1f6,0x1ed,0x1f8,0x1e9,0x1f5,0x3fb,0x7fc };
static const u8 l6[81] = { 11,10,9,9,9,9,9,10,11,10,9,8,7,7,7,8,9,10,9,8,6,6,6,6,6,8,9,9,7,6,4,4,4,6,7,9,9,7,6,4,4,4,6,7,9,9,7,6,4,4,4,6,7,9,9,8,6,6,6,6,6,8,9,10,9,8,7,7,7,7,8,10,11,10,9,9,9,9,9,10,11 };
static const u16 c7[64] = { 0x000,0x005,0x037,0x074,0x0f2,0x1eb,0x3ed,0x7f7,0x004,0x00c,0x035,0x071,0x0ec,0x0ee,0x1ee,0x1f5,0x036,0x034,0x072,0x0ea,0x0f1,0x1e9,0x1f3,0x3f5,0x073,0x070,0x0eb,0x0f0,0x1f1,0x1f0,0x3ec,0x3fa,0x0f3,0x0ed,0x1e8,0x1ef,0x3ef,0x3f1,0x3f9,0x7fb,0x1ed,0x0ef,0x1ea,0x1f2,0x3f3,0x3f8,0x7f9,0x7fc,0x3ee,0x1ec,0x1f4,0x3f4,0x3f7,0x7f8,0xffd,0xffe,0x7f6,0x3f0,0x3f2,0x3f6,0x7fa,0x7fd,0xffc,0xfff };
static const u8 l7[64] = { 1,3,6,7,8,9,10,11,3,4,6,7,8,8,9,9,6,6,7,8,8,9,9,10,7,7,8,8,9,9,10,10,8,8,9,9,10,10,10,11,9,8,9,9,10,10,11,11,10,9,9,10,10,11,12,12,11,10,10,10,11,11,12,12 };
static const u16 c8[64] = { 0x00e,0x005,0x010,0x030,0x06f,0x0f1,0x1fa,0x3fe,0x003,0x000,0x004,0x012,0x02c,0x06a,0x075,0x0f8,0x00f,0x002,0x006,0x014,0x02e,0x069,0x072,0x0f5,0x02f,0x011,0x013,0x02a,0x032,0x06c,0x0ec,0x0fa,0x071,0x02b,0x02d,0x031,0x06d,0x070,0x0f2,0x1f9,0x0ef,0x068,0x033,0x06b,0x06e,0x0ee,0x0f9,0x3fc,0x1f8,0x074,0x073,0x0ed,0x0f0,0x0f6,0x1f6,0x1fd,0x3fd,0x0f3,0x0f4,0x0f7,0x1f7,0x1fb,0x1fc,0x3ff };
static const u8 l8[64] = { 5,4,5,6,7,8,9,10,4,3,4,5,6,7,7,8,5,4,4,5,6,7,7,8,6,5,5,6,6,7,8,8,7,6,6,6,7,7,8,9,8,7,6,7,7,8,8,10,9,7,7,8,8,8,9,9,10,8,8,8,9,9,9,10 };
static const u16 c9[169] = { 0x0000,0x0005,0x0037,0x00e7,0x01de,0x03ce,0x03d9,0x07c8,0x07cd,0x0fc8,0x0fdd,0x1fe4,0x1fec,0x0004,0x000c,0x0035,0x0072,0x00ea,0x00ed,0x01e2,0x03d1,0x03d3,0x03e0,0x07d8,0x0fcf,0x0fd5,0x0036,0x0034,0x0071,0x00e8,0x00ec,0x01e1,0x03cf,0x03dd,0x03db,0x07d0,0x0fc7,0x0fd4,0x0fe4,0x00e6,0x0070,0x00e9,0x01dd,0x01e3,0x03d2,0x03dc,0x07cc,0x07ca,0x07de,0x0fd8,0x0fea,0x1fdb,0x01df,0x00eb,0x01dc,0x01e6,0x03d5,0x03de,0x07cb,0x07dd,0x07dc,0x0fcd,0x0fe2,0x0fe7,0x1fe1,0x03d0,0x01e0,0x01e4,0x03d6,0x07c5,0x07d1,0x07db,0x0fd2,0x07e0,0x0fd9,0x0feb,0x1fe3,0x1fe9,0x07c4,0x01e5,0x03d7,0x07c6,0x07cf,0x07da,0x0fcb,0x0fda,0x0fe3,0x0fe9,0x1fe6,0x1ff3,0x1ff7,0x07d3,0x03d8,0x03e1,0x07d4,0x07d9,0x0fd3,0x0fde,0x1fdd,0x1fd9,0x1fe2,0x1fea,0x1ff1,0x1ff6,0x07d2,0x03d4,0x03da,0x07c7,0x07d7,0x07e2,0x0fce,0x0fdb,0x1fd8,0x1fee,0x3ff0,0x1ff4,0x3ff2,0x07e1,0x03df,0x07c9,0x07d6,0x0fca,0x0fd0,0x0fe5,0x0fe6,0x1feb,0x1fef,0x3ff3,0x3ff4,0x3ff5,0x0fe0,0x07ce,0x07d5,0x0fc6,0x0fd1,0x0fe1,0x1fe0,0x1fe8,0x1ff0,0x3ff1,0x3ff8,0x3ff6,0x7ffc,0x0fe8,0x07df,0x0fc9,0x0fd7,0x0fdc,0x1fdc,0x1fdf,0x1fed,0x1ff5,0x3ff9,0x3ffb,0x7ffd,0x7ffe,0x1fe7,0x0fcc,0x0fd6,0x0fdf,0x1fde,0x1fda,0x1fe5,0x1ff2,0x3ffa,0x3ff7,0x3ffc,0x3ffd,0x7fff };
static const u8 l9[169] = { 1,3,6,8,9,10,10,11,11,12,12,13,13,3,4,6,7,8,8,9,10,10,10,11,12,12,6,6,7,8,8,9,10,10,10,11,12,12,12,8,7,8,9,9,10,10,11,11,11,12,12,13,9,8,9,9,10,10,11,11,11,12,12,12,13,10,9,9,10,11,11,11,12,11,12,12,13,13,11,9,10,11,11,11,12,12,12,12,13,13,13,11,10,10,11,11,12,12,13,13,13,13,13,13,11,10,10,11,11,11,12,12,13,13,14,13,14,11,10,11,11,12,12,12,12,13,13,14,14,14,12,11,11,12,12,12,13,13,13,14,14,14,15,12,11,12,12,12,13,13,13,13,14,14,15,15,13,12,12,12,13,13,13,13,14,14,14,14,15 };
static const u16 c10[169] = { 0x022,0x008,0x01d,0x026,0x05f,0x0d3,0x1cf,0x3d0,0x3d7,0x3ed,0x7f0,0x7f6,0xffd,0x007,0x000,0x001,0x009,0x020,0x054,0x060,0x0d5,0x0dc,0x1d4,0x3cd,0x3de,0x7e7,0x01c,0x002,0x006,0x00c,0x01e,0x028,0x05b,0x0cd,0x0d9,0x1ce,0x1dc,0x3d9,0x3f1,0x025,0x00b,0x00a,0x00d,0x024,0x057,0x061,0x0cc,0x0dd,0x1cc,0x1de,0x3d3,0x3e7,0x05d,0x021,0x01f,0x023,0x027,0x059,0x064,0x0d8,0x0df,0x1d2,0x1e2,0x3dd,0x3ee,0x0d1,0x055,0x029,0x056,0x058,0x062,0x0ce,0x0e0,0x0e2,0x1da,0x3d4,0x3e3,0x7eb,0x1c9,0x05e,0x05a,0x05c,0x063,0x0ca,0x0da,0x1c7,0x1ca,0x1e0,0x3db,0x3e8,0x7ec,0x1e3,0x0d2,0x0cb,0x0d0,0x0d7,0x0db,0x1c6,0x1d5,0x1d8,0x3ca,0x3da,0x7ea,0x7f1,0x1e1,0x0d4,0x0cf,0x0d6,0x0de,0x0e1,0x1d0,0x1d6,0x3d1,0x3d5,0x3f2,0x7ee,0x7fb,0x3e9,0x1cd,0x1c8,0x1cb,0x1d1,0x1d7,0x1df,0x3cf,0x3e0,0x3ef,0x7e6,0x7f8,0xffa,0x3eb,0x1dd,0x1d3,0x1d9,0x1db,0x3d2,0x3cc,0x3dc,0x3ea,0x7ed,0x7f3,0x7f9,0xff9,0x7f2,0x3ce,0x1e4,0x3cb,0x3d8,0x3d6,0x3e2,0x3e5,0x7e8,0x7f4,0x7f5,0x7f7,0xffb,0x7fa,0x3ec,0x3df,0x3e1,0x3e4,0x3e6,0x3f0,0x7e9,0x7ef,0xff8,0xffe,0xffc,0xfff };
static const u8 l10[169] = { 6,5,6,6,7,8,9,10,10,10,11,11,12,5,4,4,5,6,7,7,8,8,9,10,10,11,6,4,5,5,6,6,7,8,8,9,9,10,10,6,5,5,5,6,7,7,8,8,9,9,10,10,7,6,6,6,6,7,7,8,8,9,9,10,10,8,7,6,7,7,7,8,8,8,9,10,10,11,9,7,7,7,7,8,8,9,9,9,10,10,11,9,8,8,8,8,8,9,9,9,10,10,11,11,9,8,8,8,8,8,9,9,10,10,10,11,11,10,9,9,9,9,9,9,10,10,10,11,11,12,10,9,9,9,9,10,10,10,10,11,11,11,12,11,10,9,10,10,10,10,10,11,11,11,11,12,11,10,10,10,10,10,10,11,11,12,12,12,12 };
static const u16 c11[289] = { 0x000,0x006,0x019,0x03d,0x09c,0x0c6,0x1a7,0x390,0x3c2,0x3df,0x7e6,0x7f3,0xffb,0x7ec,0xffa,0xffe,0x38e,0x005,0x001,0x008,0x014,0x037,0x042,0x092,0x0af,0x191,0x1a5,0x1b5,0x39e,0x3c0,0x3a2,0x3cd,0x7d6,0x0ae,0x017,0x007,0x009,0x018,0x039,0x040,0x08e,0x0a3,0x0b8,0x199,0x1ac,0x1c1,0x3b1,0x396,0x3be,0x3ca,0x09d,0x03c,0x015,0x016,0x01a,0x03b,0x044,0x091,0x0a5,0x0be,0x196,0x1ae,0x1b9,0x3a1,0x391,0x3a5,0x3d5,0x094,0x09a,0x036,0x038,0x03a,0x041,0x08c,0x09b,0x0b0,0x0c3,0x19e,0x1ab,0x1bc,0x39f,0x38f,0x3a9,0x3cf,0x093,0x0bf,0x03e,0x03f,0x043,0x045,0x09e,0x0a7,0x0b9,0x194,0x1a2,0x1ba,0x1c3,0x3a6,0x3a7,0x3bb,0x3d4,0x09f,0x1a0,0x08f,0x08d,0x090,0x098,0x0a6,0x0b6,0x0c4,0x19f,0x1af,0x1bf,0x399,0x3bf,0x3b4,0x3c9,0x3e7,0x0a8,0x1b6,0x0ab,0x0a4,0x0aa,0x0b2,0x0c2,0x0c5,0x198,0x1a4,0x1b8,0x38c,0x3a4,0x3c4,0x3c6,0x3dd,0x3e8,0x0ad,0x3af,0x192,0x0bd,0x0bc,0x18e,0x197,0x19a,0x1a3,0x1b1,0x38d,0x398,0x3b7,0x3d3,0x3d1,0x3db,0x7dd,0x0b4,0x3de,0x1a9,0x19b,0x19c,0x1a1,0x1aa,0x1ad,0x1b3,0x38b,0x3b2,0x3b8,0x3ce,0x3e1,0x3e0,0x7d2,0x7e5,0x0b7,0x7e3,0x1bb,0x1a8,0x1a6,0x1b0,0x1b2,0x1b7,0x39b,0x39a,0x3ba,0x3b5,0x3d6,0x7d7,0x3e4,0x7d8,0x7ea,0x0ba,0x7e8,0x3a0,0x1bd,0x1b4,0x38a,0x1c4,0x392,0x3aa,0x3b0,0x3bc,0x3d7,0x7d4,0x7dc,0x7db,0x7d5,0x7f0,0x0c1,0x7fb,0x3c8,0x3a3,0x395,0x39d,0x3ac,0x3ae,0x3c5,0x3d8,0x3e2,0x3e6,0x7e4,0x7e7,0x7e0,0x7e9,0x7f7,0x190,0x7f2,0x393,0x1be,0x1c0,0x394,0x397,0x3ad,0x3c3,0x3c1,0x3d2,0x7da,0x7d9,0x7df,0x7eb,0x7f4,0x7fa,0x195,0x7f8,0x3bd,0x39c,0x3ab,0x3a8,0x3b3,0x3b9,0x3d0,0x3e3,0x3e5,0x7e2,0x7de,0x7ed,0x7f1,0x7f9,0x7fc,0x193,0xffd,0x3dc,0x3b6,0x3c7,0x3cc,0x3cb,0x3d9,0x3da,0x7d3,0x7e1,0x7ee,0x7ef,0x7f5,0x7f6,0xffc,0xfff,0x19d,0x1c2,0x0b5,0x0a1,0x096,0x097,0x095,0x099,0x0a0,0x0a2,0x0ac,0x0a9,0x0b1,0x0b3,0x0bb,0x0c0,0x18f,0x004 };
static const u8 l11[289] = { 4,5,6,7,8,8,9,10,10,10,11,11,12,11,12,12,10,5,4,5,6,7,7,8,8,9,9,9,10,10,10,10,11,8,6,5,5,6,7,7,8,8,8,9,9,9,10,10,10,10,8,7,6,6,6,7,7,8,8,8,9,9,9,10,10,10,10,8,8,7,7,7,7,8,8,8,8,9,9,9,10,10,10,10,8,8,7,7,7,7,8,8,8,9,9,9,9,10,10,10,10,8,9,8,8,8,8,8,8,8,9,9,9,10,10,10,10,10,8,9,8,8,8,8,8,8,9,9,9,10,10,10,10,10,10,8,10,9,8,8,9,9,9,9,9,10,10,10,10,10,10,11,8,10,9,9,9,9,9,9,9,10,10,10,10,10,10,11,11,8,11,9,9,9,9,9,9,10,10,10,10,10,11,10,11,11,8,11,10,9,9,10,9,10,10,10,10,10,11,11,11,11,11,8,11,10,10,10,10,10,10,10,10,10,10,11,11,11,11,11,9,11,10,9,9,10,10,10,10,10,10,11,11,11,11,11,11,9,11,10,10,10,10,10,10,10,10,10,11,11,11,11,11,11,9,12,10,10,10,10,10,10,10,11,11,11,11,11,11,12,12,9,9,8,8,8,8,8,8,8,8,8,8,8,8,8,8,9,5 };
static const struct { const u16 *c; const u8 *l; int n; } book[11] = { {c1,l1,81},{c2,l2,81},{c3,l3,81},{c4,l4,81},{c5,l5,81},{c6,l6,81},{c7,l7,64},{c8,l8,64},{c9,l9,169},{c10,l10,169},{c11,l11,289} };

static const u16 L96[] = { 0,4,8,12,16,20,24,28,32,36,40,44,48,52,56,64,72,80,88,96,108,120,132,144,156,172,188,212,240,276,320,384,448,512,576,640,704,768,832,896,960,1024 };
static const u16 L64[] = { 0,4,8,12,16,20,24,28,32,36,40,44,48,52,56,64,72,80,88,100,112,124,140,156,172,192,216,240,268,304,344,384,424,464,504,544,584,624,664,704,744,784,824,864,904,944,984,1024 };
static const u16 L48[] = { 0,4,8,12,16,20,24,28,32,36,40,48,56,64,72,80,88,96,108,120,132,144,160,176,196,216,240,264,292,320,352,384,416,448,480,512,544,576,608,640,672,704,736,768,800,832,864,896,928,1024 };
static const u16 L32[] = { 0,4,8,12,16,20,24,28,32,36,40,48,56,64,72,80,88,96,108,120,132,144,160,176,196,216,240,264,292,320,352,384,416,448,480,512,544,576,608,640,672,704,736,768,800,832,864,896,928,960,992,1024 };
static const u16 L24[] = { 0,4,8,12,16,20,24,28,32,36,40,44,52,60,68,76,84,92,100,108,116,124,136,148,160,172,188,204,220,240,260,284,308,336,364,396,432,468,508,552,600,652,704,768,832,896,960,1024 };
static const u16 L16[] = { 0,8,16,24,32,40,48,56,64,72,80,88,100,112,124,136,148,160,172,184,196,212,228,244,260,280,300,320,344,368,396,424,456,492,532,572,616,664,716,772,832,896,960,1024 };
static const u16 L8[] = { 0,12,24,36,48,60,72,84,96,108,120,132,144,156,172,188,204,220,236,252,268,288,308,328,348,372,396,420,448,476,508,544,580,620,664,712,764,820,880,944,1024 };
static const u16 S96[] = { 0,4,8,12,16,20,24,32,40,48,64,92,128 }, S48[] = { 0,4,8,12,16,20,28,36,44,56,68,80,96,112,128 }, S24[] = { 0,4,8,12,16,20,24,28,36,44,52,64,76,92,108,128 }, S16[] = { 0,4,8,12,16,20,24,28,32,40,48,60,72,88,108,128 }, S8[] = { 0,4,8,12,16,20,24,28,36,44,52,60,72,88,108,128 };
#define NB(a) (int)(sizeof(a) / 2 - 1)
static const struct { int rate; const u16 *l; int nl; const u16 *s; int ns, tl, ts; } rates[13] = {
    {96000,L96,NB(L96),S96,NB(S96),31,9},{88200,L96,NB(L96),S96,NB(S96),31,9},{64000,L64,NB(L64),S96,NB(S96),34,10},{48000,L48,NB(L48),S48,NB(S48),40,14},{44100,L48,NB(L48),S48,NB(S48),42,14},{32000,L32,NB(L32),S48,NB(S48),51,14},{24000,L24,NB(L24),S24,NB(S24),46,14},{22050,L24,NB(L24),S24,NB(S24),46,14},{16000,L16,NB(L16),S16,NB(S16),42,14},{12000,L16,NB(L16),S16,NB(S16),42,14},{11025,L16,NB(L16),S16,NB(S16),42,14},{8000,L8,NB(L8),S8,NB(S8),39,14},{7350,L8,NB(L8),S8,NB(S8),39,14} };

// Tra mã: hai tầng 9 bit rồi dò tiếp theo cây
typedef struct { i16 kid[2]; } Node;               // âm: lá, ~giá trị
static Node tree[12][640]; static i32 fast[12][512]; // fast: giá trị << 8 | độ dài, hoặc nút << 8 | 0
static float pow43[8192], win[2][2][1024], tw1024[1024][2], tw128[128][2], fft512[256][2], sin4[2][16];
static u16 rev512[512], rev64[64];
static void book_build(int k, const u32 *code, const u16 *code16, const u8 *len, int n) {
    int cnt = 1; memset(tree[k], 0, sizeof tree[k]);
    for (int i = 0; i < n; i++) {
        const u32 c = code ? code[i] : code16[i]; int at = 0;
        for (int b = len[i] - 1; b >= 0; b--) { const int s = c >> b & 1; if (!b) { tree[k][at].kid[s] = (i16)~i; break; } if (tree[k][at].kid[s] <= 0) { if (cnt >= 640) return; tree[k][at].kid[s] = (i16)cnt++; } at = tree[k][at].kid[s]; }
    }
    for (int v = 0; v < 512; v++) { int at = 0, d = 0; while (d < 9) { at = tree[k][at].kid[v >> (8 - d) & 1]; d++; if (at <= 0) break; } fast[k][v] = at < 0 ? ~at << 8 | d : at << 8; }
}
static inline int huff(Bits *b, int k) {
    const i32 f = fast[k][show(b, 9)];
    if (f & 255) { b->at += f & 255; return f >> 8; }
    int at = f >> 8; b->at += 9;
    for (int i = 0; i < 12; i++) { at = tree[k][at].kid[get(b, 1)]; if (at < 0) return ~at; if (!at) break; }
    return -1;
}
static double bessel(double x) { double s = 1, t = 1; for (int i = 1; i < 60; i++) { t *= x / (2 * i) * (x / (2 * i)); s += t; } return s; }
static void tables(void) {
    book_build(0, sf_code, NULL, sf_len, 121);
    for (int i = 0; i < 11; i++) book_build(i + 1, NULL, book[i].c, book[i].l, book[i].n);
    for (int i = 0; i < 8192; i++) pow43[i] = (float)pow(i, 4.0 / 3);
    for (int s = 0; s < 2; s++) {
        const int n = s ? 128 : 1024; const double al = s ? 6 : 4; double sum = 0, acc = 0;
        for (int i = 0; i < n; i++) win[0][s][i] = (float)sin(M_PI / (2 * n) * (i + 0.5));
        for (int i = 0; i <= n; i++) { const double r = 2.0 * i / n - 1; sum += bessel(M_PI * al * sqrt(fmax(0, 1 - r * r))); }
        for (int i = 0; i < n; i++) { const double r = 2.0 * i / n - 1; acc += bessel(M_PI * al * sqrt(fmax(0, 1 - r * r))); win[1][s][i] = (float)sqrt(acc / sum); }
    }
    for (int i = 0; i < 512; i++) { const double a = -M_PI * (8 * i + 1) / 8192; tw1024[i][0] = (float)cos(a); tw1024[i][1] = (float)sin(a); }
    for (int i = 0; i < 64; i++) { const double a = -M_PI * (8 * i + 1) / 1024; tw128[i][0] = (float)cos(a); tw128[i][1] = (float)sin(a); }
    for (int i = 0; i < 256; i++) { const double a = -2 * M_PI * i / 512; fft512[i][0] = (float)cos(a); fft512[i][1] = (float)sin(a); }
    for (int i = 0; i < 512; i++) { int r = 0; for (int b = 0; b < 9; b++) r |= (i >> b & 1) << (8 - b); rev512[i] = (u16)r; }
    for (int i = 0; i < 64; i++) { int r = 0; for (int b = 0; b < 6; b++) r |= (i >> b & 1) << (5 - b); rev64[i] = (u16)r; }
    for (int r = 0; r < 2; r++) { const int bits = 3 + r; for (int i = 0; i < 1 << bits; i++) { const int v = i < 1 << (bits - 1) ? i : i - (1 << bits); sin4[r][i] = (float)sin(v / (((1 << (bits - 1)) + (v >= 0 ? -0.5 : 0.5)) / (M_PI / 2))); } }
}
static void dct4(float *x, int m) { // tại chỗ, m = 1024 hoặc 128
    const int n = m / 2; const float (*tw)[2] = m == 1024 ? tw1024 : tw128; const u16 *rev = m == 1024 ? rev512 : rev64; const int st = 512 / n;
    float t[512][2];
    for (int i = 0; i < n; i++) { const float a = x[2 * i], b = x[m - 1 - 2 * i], c = tw[i][0], s = tw[i][1]; float *o = t[rev[i]]; o[0] = a * c - b * s; o[1] = a * s + b * c; }
    for (int h = 1; h < n; h *= 2) for (int i = 0; i < n; i += 2 * h) for (int k = 0; k < h; k++) {
        const float *w = fft512[k * (n / (2 * h)) * st]; float *a = t[i + k], *b = t[i + k + h]; const float r = b[0] * w[0] - b[1] * w[1], j = b[0] * w[1] + b[1] * w[0];
        b[0] = a[0] - r; b[1] = a[1] - j; a[0] += r; a[1] += j;
    }
    for (int i = 0; i < n; i++) { const float c = tw[i][0], s = tw[i][1]; x[2 * i] = t[i][0] * c - t[i][1] * s; x[m - 1 - 2 * i] = -(t[i][0] * s + t[i][1] * c); }
}

typedef struct {
    int gain, seq, shape, max_sfb, groups, glen[8]; u8 cb[128]; i16 sf[128]; // [nhóm * 16 hoặc 0 + sfb], tính theo nsfb của nhóm
    bool tns; int nfilt[8]; struct { int len, order; bool down; float k[32]; } flt[8][4];
    float x[1024];
} Chan;
struct Aac { int ri, rate, chans; bool ok; Chan c[2]; float ov[8][1024]; u8 shape[8]; u32 seed; u8 *buf; size_t cap; u8 ms[128]; };

static void ics_info(Bits *b, Chan *c) {
    get(b, 1); c->seq = (int)get(b, 2); c->shape = (int)get(b, 1); c->groups = 1; c->glen[0] = 1;
    if (c->seq == 2) { c->max_sfb = (int)get(b, 4); const u32 g = get(b, 7); for (int i = 6; i >= 0; i--) if (g >> i & 1) c->glen[c->groups - 1]++; else c->glen[c->groups++] = 1; }
    else { c->max_sfb = (int)get(b, 6); get(b, 1); } // predictor_data chỉ có ở AAC Main
}
static bool ics(Aac *a, Bits *b, Chan *c, bool common) {
    c->gain = (int)get(b, 8);
    if (!common) ics_info(b, c);
    const bool sh = c->seq == 2; const u16 *of = sh ? rates[a->ri].s : rates[a->ri].l; const int nb = sh ? rates[a->ri].ns : rates[a->ri].nl;
    if (c->max_sfb > nb) return false;
    memset(c->cb, 0, sizeof c->cb); memset(c->x, 0, sizeof c->x); memset(c->sf, 0, sizeof c->sf);
    for (int g = 0; g < c->groups; g++) for (int k = 0; k < c->max_sfb;) { const int cb = (int)get(b, 4), lb = sh ? 3 : 5; int n = 0, i; do { i = (int)get(b, lb); n += i; if (b->at > b->bits) return false; } while (i == (1 << lb) - 1); if (cb == 12 || k + n > c->max_sfb || !n) { if (cb == 12 || n) return false; continue; } memset(c->cb + g * 16 + k, cb, (size_t)n); k += n; }
    int sf = c->gain, is = 0, pn = c->gain - 90; bool first = true;
    for (int g = 0; g < c->groups; g++) for (int k = 0; k < c->max_sfb; k++) {
        const int cb = c->cb[g * 16 + k]; int v = 0;
        if (cb == 13 && first) { first = false; pn += (int)get(b, 9) - 256; c->sf[g * 16 + k] = (i16)pn; continue; }
        if (cb) { v = huff(b, 0); if (v < 0) return false; v -= 60; }
        if (!cb) continue;
        if (cb == 14 || cb == 15) { is += v; c->sf[g * 16 + k] = (i16)is; } else if (cb == 13) { pn += v; c->sf[g * 16 + k] = (i16)pn; } else { sf += v; if (sf < 0 || sf > 255) return false; c->sf[g * 16 + k] = (i16)sf; }
    }
    int npulse = 0, pstart = 0, poff[4], pamp[4];
    if (get(b, 1)) { if (sh) return false; npulse = (int)get(b, 2) + 1; pstart = (int)get(b, 6); for (int i = 0; i < npulse; i++) { poff[i] = (int)get(b, 5); pamp[i] = (int)get(b, 4); } if (pstart > nb) return false; }
    c->tns = get(b, 1);
    if (c->tns) for (int w = 0; w < (sh ? 8 : 1); w++) {
        c->nfilt[w] = (int)get(b, sh ? 1 : 2);
        const int res = c->nfilt[w] ? (int)get(b, 1) : 0;
        for (int f = 0; f < c->nfilt[w]; f++) {
            c->flt[w][f].len = (int)get(b, sh ? 4 : 6); const int o = c->flt[w][f].order = (int)get(b, sh ? 3 : 5);
            if (o > (sh ? 7 : 20)) return false;
            if (!o) continue;
            c->flt[w][f].down = get(b, 1); const int cp = (int)get(b, 1), bits = 3 + res - cp;
            for (int i = 0; i < o; i++) { int v = (int)get(b, bits); if (cp && v >> (bits - 1)) v |= 1 << bits; c->flt[w][f].k[i] = sin4[res][v]; }
        }
    }
    if (get(b, 1)) return false;                   // gain_control: không có trong LC
    int q[1024]; memset(q, 0, sizeof q);
    for (int g = 0, w0 = 0; g < c->groups; w0 += c->glen[g++]) for (int k = 0; k < c->max_sfb; k++) {
        const int cb = c->cb[g * 16 + k];
        if (!cb || cb > 12) continue;
        for (int w = w0; w < w0 + c->glen[g]; w++) for (int i = of[k]; i < of[k + 1]; i += cb < 5 ? 4 : 2) {
            const int v = huff(b, cb); int *o = q + w * 128 + i;
            if (v < 0 || b->at > b->bits) return false;
            if (cb < 3) { o[0] = v / 27 - 1; o[1] = v / 9 % 3 - 1; o[2] = v / 3 % 3 - 1; o[3] = v % 3 - 1; }
            else if (cb < 5) { o[0] = v / 27; o[1] = v / 9 % 3; o[2] = v / 3 % 3; o[3] = v % 3; for (int j = 0; j < 4; j++) if (o[j] && get(b, 1)) o[j] = -o[j]; }
            else if (cb < 7) { o[0] = v / 9 - 4; o[1] = v % 9 - 4; }
            else {
                const int m = cb < 9 ? 8 : cb < 11 ? 13 : 17; o[0] = v / m; o[1] = v % m; bool ng[2] = { false, false };
                for (int j = 0; j < 2; j++) if (o[j]) ng[j] = get(b, 1);
                for (int j = 0; j < 2; j++) { if (cb == 11 && o[j] == 16) { int e = 4; while (get(b, 1)) if (++e > 12) return false; o[j] = (1 << e) + (int)get(b, e); } if (ng[j]) o[j] = -o[j]; }
            }
        }
    }
    if (npulse) { int at = of[pstart]; for (int i = 0; i < npulse; i++) { at += poff[i]; if (at > 1023) return false; q[at] += q[at] > 0 ? pamp[i] : -pamp[i]; } }
    for (int g = 0, w0 = 0; g < c->groups; w0 += c->glen[g++]) for (int k = 0; k < c->max_sfb; k++) {
        const int cb = c->cb[g * 16 + k], n = of[k + 1] - of[k];
        if (!cb || cb > 13) continue;
        const float sc = cb == 13 ? 0 : (float)pow(2, 0.25 * (c->sf[g * 16 + k] - 100));
        for (int w = w0; w < w0 + c->glen[g]; w++) {
            float *o = c->x + w * 128 + of[k]; const int *s = q + w * 128 + of[k];
            if (cb == 13) { float e = 0; for (int i = 0; i < n; i++) { a->seed = a->seed * 1664525u + 1013904223u; o[i] = (float)(i32)a->seed; e += o[i] * o[i]; } const float m = e > 0 ? (float)(pow(2, 0.25 * c->sf[g * 16 + k]) / sqrt(e)) : 0; for (int i = 0; i < n; i++) o[i] *= m; continue; }
            for (int i = 0; i < n; i++) { const int v = abs(s[i]); const float r = pow43[MIN(v, 8191)] * sc; o[i] = s[i] < 0 ? -r : r; }
        }
    }
    return true;
}
static void tns(const Aac *a, Chan *c) {
    if (!c->tns) return;
    const bool sh = c->seq == 2; const u16 *of = sh ? rates[a->ri].s : rates[a->ri].l; const int nb = sh ? rates[a->ri].ns : rates[a->ri].nl, mm = MIN(sh ? rates[a->ri].ts : rates[a->ri].tl, c->max_sfb);
    for (int w = 0; w < (sh ? 8 : 1); w++) for (int f = 0, bot = nb; f < c->nfilt[w]; f++) {
        const int top = bot, o = c->flt[w][f].order; bot = top - c->flt[w][f].len; if (bot < 0) bot = 0;
        if (!o) continue;
        float lp[33] = { 1 };
        for (int m = 1; m <= o; m++) { const float k = c->flt[w][f].k[m - 1]; float t[33]; for (int i = 1; i < m; i++) t[i] = lp[i] + k * lp[m - i]; for (int i = 1; i < m; i++) lp[i] = t[i]; lp[m] = k; }
        const int s = of[MIN(bot, mm)], e = of[MIN(top, mm)]; if (e <= s) continue;
        const int inc = c->flt[w][f].down ? -1 : 1; float *x = c->x + w * 128 + (inc < 0 ? e - 1 : s);
        for (int i = 0; i < e - s; i++, x += inc) for (int j = 1; j <= MIN(i, o); j++) *x -= x[-j * inc] * lp[j];
    }
}
static void stereo(Aac *a, int mask) {
    Chan *l = &a->c[0], *r = &a->c[1]; const bool sh = l->seq == 2; const u16 *of = sh ? rates[a->ri].s : rates[a->ri].l;
    for (int g = 0, w0 = 0; g < l->groups; w0 += l->glen[g++]) for (int k = 0; k < l->max_sfb; k++) {
        const int cb = r->cb[g * 16 + k], i0 = of[k], i1 = of[k + 1]; const bool ms = mask == 2 || (mask == 1 && a->ms[g * 16 + k]);
        for (int w = w0; w < w0 + l->glen[g]; w++) {
            float *L = l->x + w * 128, *R = r->x + w * 128;
            if (cb >= 14) { const float s = (float)pow(0.5, 0.25 * r->sf[g * 16 + k]) * ((cb == 14) != (mask == 1 && ms) ? -1.f : 1.f); for (int i = i0; i < i1; i++) R[i] = L[i] * s; }
            else if (ms && cb != 13 && l->cb[g * 16 + k] != 13) for (int i = i0; i < i1; i++) { const float m = L[i], s = R[i]; L[i] = m + s; R[i] = m - s; }
        }
    }
}
static void synth(Aac *a, Chan *c, int ch, float *out, int step) {
    tns(a, c);
    float y[2048], *ov = a->ov[ch]; const float *wl = win[a->shape[ch]][0], *ws = win[a->shape[ch]][1], *nl = win[c->shape][0], *ns = win[c->shape][1];
#define UNFOLD(d, o, m, k) do { for (int i = 0; i < (m) / 2; i++) { o[i] = d[i + (m) / 2] * (k); o[(m) + i] = -d[(m) / 2 - 1 - i] * (k); o[(m) / 2 + i] = -d[(m) - 1 - i] * (k); o[3 * (m) / 2 + i] = -d[i] * (k); } } while (0)
    if (c->seq != 2) {
        dct4(c->x, 1024); UNFOLD(c->x, y, 1024, 1.f / 1024 / 32768);
        if (c->seq == 3) { for (int i = 0; i < 448; i++) y[i] = 0; for (int i = 0; i < 128; i++) y[448 + i] *= ws[i]; } else for (int i = 0; i < 1024; i++) y[i] *= wl[i];
        if (c->seq == 1) { for (int i = 0; i < 128; i++) y[1472 + i] *= ns[127 - i]; for (int i = 1600; i < 2048; i++) y[i] = 0; } else for (int i = 0; i < 1024; i++) y[1024 + i] *= nl[1023 - i];
    } else {
        memset(y, 0, sizeof y);
        for (int w = 0; w < 8; w++) {
            float *d = c->x + w * 128, t[256]; const float *p = w ? ns : ws;
            dct4(d, 128); UNFOLD(d, t, 128, 1.f / 128 / 32768);
            for (int i = 0; i < 128; i++) { y[448 + w * 128 + i] += t[i] * p[i]; y[576 + w * 128 + i] += t[128 + i] * ns[127 - i]; }
        }
    }
    for (int i = 0; i < 1024; i++) { out[i * step] = ov[i] + y[i]; ov[i] = y[1024 + i]; }
    a->shape[ch] = (u8)c->shape;
}

static pthread_once_t once = PTHREAD_ONCE_INIT;
Aac *aac_new_plain(int rate, int channels) {
    pthread_once(&once, tables);
    int ri = -1; for (int i = 0; i < 13; i++) if (rates[i].rate == rate) ri = i;
    if (ri < 0 || channels > 8 || channels < 0) return NULL;
    Aac *a = calloc(1, sizeof *a);
    if (a) { a->ri = ri; a->rate = rate; a->chans = channels ? channels : 2; a->seed = 1; }
    return a;
}
Aac *aac_new(const u8 *d, size_t n) {
    u8 t[32] = { 0 }; memcpy(t, d, MIN(n, 20)); Bits b = { t, (u32)MIN(n, 20) * 8, 0 };
    int ot = (int)get(&b, 5); if (ot == 31) ot = 32 + (int)get(&b, 6);
    int ri = (int)get(&b, 4), rate = ri == 15 ? (int)get(&b, 24) : ri < 13 ? rates[ri].rate : 0, ch = (int)get(&b, 4);
    if (ot == 5 || ot == 29) { if (get(&b, 4) == 15) get(&b, 24); ot = (int)get(&b, 5); }
    if (ot != 2 || get(&b, 1)) return NULL;        // 960 mẫu một khung: không hỗ trợ
    return aac_new_plain(rate, ch == 7 ? 8 : ch);
}
void aac_free(Aac *a) { if (a) free(a->buf); free(a); }
void aac_reset(Aac *a) { memset(a->ov, 0, sizeof a->ov); }
int aac_rate(const Aac *a) { return a->rate; }
int aac_channels(const Aac *a) { return a->chans; }
int aac_decode(Aac *a, const u8 *d, size_t n, float *out) {
    if (n > 7 && d[0] == 0xff && (d[1] & 0xf6) == 0xf0) { const size_t h = d[1] & 1 ? 7 : 9; if (n <= h) return 0; d += h; n -= h; } // còn đầu ADTS
    if (n > 65536 || !n) return 0;
    if (a->cap < n + 16) { u8 *q = realloc(a->buf, n + 4096); if (!q) return 0; a->buf = q; a->cap = n + 4096; }
    memcpy(a->buf, d, n); memset(a->buf + n, 0, 16);
    Bits b = { a->buf, (u32)n * 8, 0 }; const int C = a->chans; int ch = 0; bool any = false;
    static const u8 order[9][8] = { {0}, {0}, {0,1}, {2,0,1}, {2,0,1,3}, {2,0,1,3,4}, {2,0,1,4,5,3}, {2,0,1,4,5,6,3}, {2,6,7,0,1,4,5,3} }; // thứ tự của AAC -> thứ tự loa của WAVE
    memset(out, 0, sizeof(float) * 1024 * (size_t)C);
    while (b.at + 3 <= b.bits) {
        const int id = (int)get(&b, 3);
        if (id == 7) break;
        if (id == 6) { int k = (int)get(&b, 4); if (k == 15) k += (int)get(&b, 8) - 1; b.at += (u32)k * 8; continue; }
        const int tag = (int)get(&b, 4); (void)tag;
        if (id == 0 || id == 3) { if (ch >= C || !ics(a, &b, &a->c[0], false)) return any ? 1024 : 0; synth(a, &a->c[0], ch, out + order[C][ch], C); ch++; any = true; }
        else if (id == 1) {
            const bool cw = get(&b, 1); int mask = 0;
            if (ch + 1 >= C) return any ? 1024 : 0;
            if (cw) {
                ics_info(&b, &a->c[0]); Chan *p = &a->c[0], *q = &a->c[1];
                q->seq = p->seq; q->shape = p->shape; q->max_sfb = p->max_sfb; q->groups = p->groups; memcpy(q->glen, p->glen, sizeof p->glen);
                mask = (int)get(&b, 2); if (mask == 1) { memset(a->ms, 0, sizeof a->ms); for (int g = 0; g < p->groups; g++) for (int k = 0; k < p->max_sfb; k++) if (g * 16 + k < 128) a->ms[g * 16 + k] = (u8)get(&b, 1); else return 0; }
            }
            if (!ics(a, &b, &a->c[0], cw) || !ics(a, &b, &a->c[1], cw)) return any ? 1024 : 0;
            if (cw) stereo(a, mask);
            synth(a, &a->c[0], ch, out + order[C][ch], C); synth(a, &a->c[1], ch + 1, out + order[C][ch + 1], C); ch += 2; any = true;
        } else if (id == 4) { const int al = (int)get(&b, 1); int k = (int)get(&b, 8); if (k == 255) k += (int)get(&b, 8); if (al) b.at = (b.at + 7) & ~7u; b.at += (u32)k * 8; }
        else return any ? 1024 : 0;                // CCE, PCE giữa luồng: hiếm, thôi phần còn lại
    }
    if (ch == 1 && C == 2) for (int i = 0; i < 1024; i++) out[i * 2 + 1] = out[i * 2];
    return any ? 1024 : 0;
}
