// Hàm siêu việt của x87 bằng số nguyên 128 bit. Chỉ x87.c dùng tệp này.
//
// Vì sao không gọi libm: long double của ARM64 là số 128 bit mềm, chậm hàng chục lần, và mỗi máy cho một kết quả khác nhau.
// Ở đây chỉ có phép nhân và cộng số nguyên nên mọi máy cho cùng từng bit. Sai số trước khi làm tròn dưới 2^-72 so với kết quả,
// nên sau khi làm tròn về 64 bit gần như luôn là số gần nhất.
//
// Cách tính: thu nhỏ đối số bằng bảng, rồi một chuỗi Taylor ngắn. Các bậc cao tính 64 bit, vài bậc đầu tính 128 bit.
// Mọi số trong bảng do chương trình sinh từ định nghĩa với 400 bit rồi làm tròn.
#pragma once
#include "vg.h"

typedef struct { u128 m; int e; } Num;                       // giá trị = m / 2^127 * 2^e, m khác 0
#define W(h, l) ((u128)(h) << 64 | (l))

#define PI_2 W(0x6487ed5110b4611a, 0x62633145c06e0e69) // Q2.126
#define P66 W(0x3, 0x243f6a8885a308d3)
#define P66_INV W(0xa2f9836e4e44152a, 0x00062bc40da276be)
static const u128 sin_w[3] = {
    W(0x2aaaaaaaaaaaaaaa, 0xaaaaaaaaaaaaaaab), W(0x0222222222222222, 0x2222222222222222),
    W(0x000d00d00d00d00d, 0x00d00d00d00d00d0)
};
static const u64 sin_n[8] = {
    0xb8ef1d2ab6399c7dull, 0x01ae64567f544e39ull, 0x0002c248c2750da1ull, 0x0000035cfe7ce677ull, 0x000000032a58ee06ull,
    0x00000000025e9369ull, 0x00000000000171b9ull, 0x00000000000000bbull
};
static const u128 cos_w[3] = {
    W(0x8000000000000000, 0x0000000000000000), W(0x0aaaaaaaaaaaaaaa, 0xaaaaaaaaaaaaaaab),
    W(0x005b05b05b05b05b, 0x05b05b05b05b05b0)
};
static const u64 cos_n[8] = {
    0xd00d00d00d00d00dull, 0x024fc9f6ef13eb8eull, 0x00047bb63bfe3626ull, 0x0000064e5d2a301full, 0x00000006b9fcf9cdull,
    0x0000000005a09e19ull, 0x000000000003ca85ull, 0x000000000000021aull
};
static const u64 atan_n[7] = {
    0x3333333333333333ull, 0x2492492492492492ull, 0x1c71c71c71c71c72ull, 0x1745d1745d1745d1ull, 0x13b13b13b13b13b1ull,
    0x1111111111111111ull, 0x0f0f0f0f0f0f0f0full
};
static const u128 atan_t[33] = {
    W(0x0000000000000000, 0x0000000000000000), W(0x07ff556eea5d892a, 0x13bcebbb6ed46311), W(0x0ffaaddb967ef4e3, 0x6cb2792dc0e2e0d5),
    W(0x17ee182602f10e8c, 0x126acfcf099f06cf), W(0x1fd5ba9aac2f6dc6, 0x5912f313e7d111df), W(0x27adddd18cc4d8b0, 0xd1d8674940d83fa1),
    W(0x2f72f6979cb6044d, 0x1ec2d3e207271d22), W(0x3721aea524c14408, 0xbd88697072d54bc1), W(0x3eb6ebf25901bac5, 0x5b71e7bd7de885f9),
    W(0x462fd68c2fc5e098, 0x6523a458dfc414c7), W(0x4d89dcdc1faf2f34, 0xe2d5da4c693d7994), W(0x54c2b6654735276d, 0x4cdbfbbdfbecf461),
    W(0x5bd86507937bc239, 0xc55190916e7f2242), W(0x62c934e5286c95b6, 0xd0ba3748fa85146f), W(0x6993bb0f308ff2db, 0x213e4af4800f389b),
    W(0x7036d3253b27be33, 0xe318f6cb3cc65c02), W(0x76b19c1586ed3da2, 0xb7f222f65e1d4682), W(0x7d03742d50505f2e, 0x33691e3eaee47661),
    W(0x832bf4a6d9867e2a, 0x4b6a09cb61a515c1), W(0x892aecdfde9547b5, 0x094478fc472b4afc), W(0x8f005d5ef7f59f9b, 0x5c835e1665c43748),
    W(0x94ac72c9847186f6, 0x18c4f393f78a32f9), W(0x9a2f80e671bdda20, 0x4226f8e2204ff3bd), W(0x9f89fdc4f4b7a1ec, 0xf8b492644f0701e0),
    W(0xa4bc7d1934f70924, 0x19a87f2a457dac9f), W(0xa9c7abdc4830f5c8, 0x916a84b5be7933f6), W(0xaeac4c38b4d8c080, 0x14725e2f3e52070a),
    W(0xb36b31c91f043691, 0x590141744462f93a), W(0xb8053e2bc2319e73, 0xcb2da55210a4443d), W(0xbc7b5deae98af280, 0xd4113006e80fb290),
    W(0xc0ce85b8ac526640, 0x89dd62c46e92fa25), W(0xc4ffaffabf8fbd54, 0x8cb43d10bc9e0221), W(0xc90fdaa22168c234, 0xc4c6628b80dc1cd1)
};
static const u128 exp_w[3] = {
    W(0xb17217f7d1cf79ab, 0xc9e3b39803f2f6af), W(0x3d7f7bff058b1d50, 0xde2d60dd92e6bf95),
    W(0x0e35846b82505fc5, 0x99d3b15d995e96f7)
};
static const u64 exp_n[9] = {
    0x9d955b7dd273b94eull, 0x15d87fe78a673110ull, 0x02861225f0d8f0eeull, 0x003ff97f8b11618dull, 0x00058b0088e97209ull,
    0x00006d494f4e579full, 0x000007933d4562e4ull, 0x0000007a32b1cd47ull, 0x000000070ef5943full
};
static const u128 exp_t[32] = {
    W(0x8000000000000000, 0x0000000000000000), W(0x82cd8698ac2ba1d7, 0x3e2a475b46520bff), W(0x85aac367cc487b14, 0xc5c95b8c2154c1b2),
    W(0x88980e8092da8527, 0x5df8d76c98c67563), W(0x8b95c1e3ea8bd6e6, 0xfbe4628758a53c90), W(0x8ea4398b45cd53c0, 0x2dc0144c8783d4c6),
    W(0x91c3d373ab11c336, 0x0fd6d8e0ae5ac9d8), W(0x94f4efa8fef70961, 0x2e8afad12551de54), W(0x9837f0518db8a96f, 0x46ad23182e42f6f6),
    W(0x9b8d39b9d54e5538, 0xa2a817a2a3cc3f1f), W(0x9ef5326091a111ad, 0xa0911f09ebb9fdd1), W(0xa27043030c496818, 0x9b7a04ef80cfdea8),
    W(0xa5fed6a9b15138ea, 0x1cbd7f621710701b), W(0xa9a15ab4ea7c0ef8, 0x541e24ec3531fa73), W(0xad583eea42a14ac6, 0x4980a8c8f59a2ec4),
    W(0xb123f581d2ac258f, 0x87d037e96d215d8e), W(0xb504f333f9de6484, 0x597d89b3754abe9f), W(0xb8fbaf4762fb9ee9, 0x1b879778566b65a2),
    W(0xbd08a39f580c36be, 0xa8811fb66d0faf7a), W(0xc12c4cca66709456, 0x7c457d59a50087b5), W(0xc5672a115506dadd, 0x3e2ad0c964dd9f37),
    W(0xc9b9bd866e2f27a2, 0x80e1f92a0511697e), W(0xce248c151f8480e3, 0xe235838f95f2c6ed), W(0xd2a81d91f12ae45a, 0x12248e57c3de4028),
    W(0xd744fccad69d6af4, 0x39a68bb9902d3fde), W(0xdbfbb797daf23755, 0x3d840d5a9e29aa64), W(0xe0ccdeec2a94e111, 0x065895048dd333ca),
    W(0xe5b906e77c8348a8, 0x1e5e8f4a4edbb0ed), W(0xeac0c6e7dd24392e, 0xd02d75b3706e54fb), W(0xefe4b99bdcdaf5cb, 0x46561cf6948db913),
    W(0xf5257d152486cc2c, 0x7b9d0c7aed980fc3), W(0xfa83b2db722a033a, 0x7c25bb14315d7fcd)
};
static const u128 log_w[3] = {
    W(0xb8aa3b295c17f0bb, 0xbe87fed0691d3e89), W(0x5c551d94ae0bf85d, 0xdf43ff68348e9f44),
    W(0x3d8e13b87407fae9, 0x3f82aa45785f14d8)
};
static const u64 log_n[11] = {
    0x2e2a8eca5705fc2full, 0x24eed8a1df37fcf2ull, 0x1ec709dc3a03fd75ull, 0x1a61762a7aded93full, 0x171547652b82fe17ull,
    0x1484b13d7c02a8f8ull, 0x12776c50ef9bfe79ull, 0x10c9a84994022d28ull, 0x0f6384ee1d01febaull, 0x0e347ab4698bb00eull,
    0x0d30bb153d6f6ca0ull
};
static const u16 log_rp[27] = {
    0, 64528, 63551, 62602, 61681, 60788, 59919, 59075, 58255, 57457, 56680, 55925, 55189, 54472,
    53774, 53093, 52429, 51782, 51151, 50534, 49933, 49345, 48771, 48211, 47663, 47128, 46604
};
static const u128 log_tp[27] = {
    W(0x0000000000000000, 0x0000000000000000), W(0x05b9894c5eaa7e1c, 0xc8ac29b6fa31539d), W(0x0b5c03f1a22bf343, 0x37f3745a6315ee4a),
    W(0x10ea8b8033bc2f2f, 0x285e37cb7f77c476), W(0x1663dfe58266952d, 0x45d607c798334bac), W(0x1bc6b9d7c06b6fd0, 0x84ca4cb158285a57),
    W(0x21181b0f835c3c5b, 0x609a22cdfb6c4c03), W(0x26555a954e6adf74, 0x2c96ebc82437c5eb), W(0x2b7ef14a9d86b0e7, 0xdf0346433b8087db),
    W(0x30970eb1b71fea85, 0xf7b36bd1efeffba9), W(0x359e600657cf1b99, 0xef5fc8b2ca5afeb6), W(0x3a9242df94b37497, 0x3a507cce17a71c31),
    W(0x3f76d333782fc029, 0x8cd784def3ce00e4), W(0x444b3896ca5c851c, 0x0f45bae500af6a0c), W(0x490e96434adc9b75, 0xe8e9d45d6ebca0cd),
    W(0x4dc39b16271452a4, 0x558946e9f11085b9), W(0x526984da22641fb3, 0x51d20d2fd0ae027f), W(0x56ff8d9e0a32eab8, 0x7bd4fab596b22c90),
    W(0x5b86c5189648a468, 0x03d00694087661bb), W(0x60022daca5c5816e, 0x2332b65d9889a862), W(0x646d61bb8f1bd83f, 0x9cd8bb7a591ef7f6),
    W(0x68cd5efa5a8fedab, 0x79b4c93b50b74147), W(0x6d1fa4523e86175c, 0xa6cee4ed59354689), W(0x71638cdb3214d1ba, 0x6081c9ea4cbb8984),
    W(0x759c68ac49d6e9e8, 0xe47cb740ecc9c1c5), W(0x79c7aeb4d7c222c1, 0x3c11d2bc23be2228), W(0x7de8d279d1f4dce1, 0x03b32240723ff50e)
};
static const u16 log_rn[38] = {
    32768, 33026, 33288, 33554, 33825, 34100, 34379, 34663, 34952, 35246, 35544, 35848, 36157, 36472,
    36792, 37117, 37449, 37786, 38130, 38479, 38836, 39199, 39568, 39945, 40329, 40721, 41120, 41527,
    41943, 42366, 42799, 43240, 43690, 44150, 44620, 45100, 45590, 46091
};
static const u128 log_tn[38] = {
    W(0x0000000000000000, 0x0000000000000000), W(0x02e583e99e0da49a, 0x2c07f2b9bb30a025), W(0x05d09f4c5eae01e2, 0x96076127d7bcc7d5),
    W(0x08c124d29b68361a, 0xbfbea6976bb75996), W(0x0bb9b34fa48e94e9, 0x19ab5d59a56e7004), W(0x0eb7477a47d8293c, 0x51765dbcbe9ac57a),
    W(0x11b9b5c621ebbeac, 0x2a8f99b7683cd667), W(0x14c38d8e5b21aff8, 0x4d6adeff21735a52), W(0x17d49341a0bdddf1, 0x79ef54aa73db95a2),
    W(0x1aec8bfaf65d13cb, 0xabea0e4434af6a52), W(0x1e089492ee60ab13, 0xf9aaff0d01088143), W(0x212dcb444c37bd30, 0x465ac3ed79abe929),
    W(0x2459489a6eb912ed, 0x5d5f2410a4e3e53e), W(0x278d6c4a5365a561, 0x052d7eb87d380a1e), W(0x2ac75bfed63a106e, 0x0f284586e84fb208),
    W(0x2e06e168cf34e6f5, 0x7af7a6390c0b1546), W(0x3150d3c0565b1121, 0xd61d853be4d42377), W(0x349fdab5776b2edd, 0x00c58c3eb53e3d23),
    W(0x37f8b83ab7cbc248, 0x07215a9c15214065), W(0x3b562cf786a30409, 0x592821254c4c1016), W(0x3ebf54fce35d1576, 0x20c552c1e516c24b),
    W(0x422ef8bbce1e2009, 0x01ce23c377079702), W(0x45a4d74d3ec8a8e3, 0x1a46c2524a8c8b18), W(0x49256cc6f3c7cd88, 0x01f63d01e4b2d89f),
    W(0x4cadffb843e4cc6f, 0x8670e80186c344cb), W(0x504093c4a81c0ef5, 0x422310ef670856e5), W(0x53da7d760c18f36d, 0xd24bae466643a811),
    W(0x577db76d110df3cc, 0xccd9c5e6d6caf9a4), W(0x5b2c268c4f05d247, 0xdd69e4e033b6a9f1), W(0x5ee0e815fe55f4f7, 0x9f443745d17e8cda),
    W(0x62a254a05b140948, 0x6ad2e22c0739e181), W(0x666b922a94c3cdda, 0xe007bfbeb5e578c0), W(0x6a3e7470d52c09ea, 0x9e9f30a7aa9b02d5),
    W(0x6e1cb9beff7479c5, 0xb76b2d42cf57c818), W(0x7205ec8b8b289500, 0x93faa0aa5aaf8116), W(0x75f99915a8b80d49, 0x79a04b4f9ee2c233),
    W(0x79f74d7987d3d15a, 0x29dd5ab5b3f77751), W(0x7e00a6e8d0d4ca37, 0x5a9131d2d20568f5)
};
static const u16 rsqrt_t[96] = {
    65030, 64052, 63117, 62222, 61363, 60540, 59748, 58987, 58254, 57548, 56867, 56210,
    55574, 54960, 54366, 53791, 53233, 52693, 52169, 51660, 51165, 50685, 50218, 49763,
    49321, 48890, 48470, 48061, 47663, 47273, 46894, 46523, 46161, 45807, 45462, 45124,
    44793, 44470, 44153, 43843, 43540, 43243, 42951, 42666, 42386, 42112, 41843, 41579,
    41320, 41065, 40816, 40571, 40330, 40093, 39861, 39632, 39408, 39187, 38970, 38756,
    38546, 38340, 38136, 37936, 37739, 37545, 37354, 37166, 36980, 36798, 36618, 36441,
    36266, 36093, 35924, 35756, 35591, 35428, 35267, 35109, 34953, 34798, 34646, 34496,
    34347, 34201, 34056, 33913, 33772, 33633, 33496, 33360, 33225, 33093, 32962, 32832
};

static inline u64 hi64(u64 a, u64 b) { return (u64)((u128)a * b >> 64); }
static inline u128 hi128(u128 a, u128 b) { // 128 bit cao của tích, có thể thiếu tới 3 đơn vị
    u64 ah = a >> 64, al = (u64)a, bh = b >> 64, bl = (u64)b;
    return (u128)ah * bh + hi64(ah, bl) + hi64(al, bh);
}
static inline int clz128(u128 m) { return m >> 64 ? __builtin_clzll((u64)(m >> 64)) : 64 + __builtin_clzll((u64)m); }
static inline Num num(u128 m, int e) { int z = clz128(m); return (Num){ m << z, e - z }; } // m khác 0
static inline u128 shr(u128 m, int n) { return n > 127 ? 0 : m >> n; }

// a[0] - z a[1] + z^2 a[2] - ... (neg) hoặc toàn dấu cộng
static inline u64 series(const u64 *a, int n, u64 z, bool neg) {
    u64 p = a[--n];
    if (neg) while (n) p = a[--n] - hi64(z, p); else while (n) p = a[--n] + hi64(z, p);
    return p;
}

static u64 recip(u64 d) { // 2^127 / d với d có bit 63 là 1; sai vài đơn vị, luôn dưới 2^64
    u64 r = ~0ull / (d >> 32);
    i128 left = ((i128)1 << 96) - (i128)((u128)r * d);
    u128 v = ((u128)r << 31) + (u128)((i128)r * (i64)(left >> 32) >> 33);
    return v >> 64 ? ~0ull : (u64)v;
}
static u128 ratio(u128 n, u128 d) { // n / d * 2^127, hai số đều có bit 127 là 1
    u64 inv = recip((u64)(d >> 64)), q = hi64((u64)(n >> 64), inv);
    i128 left = (i128)((n >> 1) - ((u128)q * (u64)(d >> 64) + hi64(q, (u64)d)));
    return ((u128)q << 64) + (u128)((left >> 8) * (i128)inv >> 55);
}
static u64 root64(u128 n) { // căn bậc hai làm tròn xuống, n trong [2^126, 2^128)
    u64 h = n >> 64, a = h >> 32, y = rsqrt_t[(h >> 57) - 32];
    y = y * (((3ull << 62) - a * (y * y)) >> 32) >> 15;
    y = y * (((3ull << 62) - a * (y * y >> 32)) >> 32) >> 31;
    u128 s = (u128)h * y >> 31;                              // sai cỡ 2^-29, rồi 2^-57, rồi vài đơn vị
    for (int k = 0; k < 2; k++) {
        if (s >> 64) s = ~0ull;
        s += (u128)(((i128)(n - s * s) >> 24) * (i64)y >> 72);
    }
    if (s >> 64) s = ~0ull;
    while (s * s > n) s--;
    while (n - s * s > 2 * s) s++;
    return (u64)s;
}

// ---- sin, cos, tan ----
// CPU thật rút gọn góc bằng số pi 66 bit, nên phải dùng đúng số ấy: dùng pi chính xác hơn là khác kết quả.
typedef struct { Num s, c; bool sneg, cneg; } Trig;
static Trig trig(u64 m, int e, bool neg, bool want_s, bool want_c) { // |x| = m / 2^63 * 2^e, e < 63
    Num r = { (u128)m << 64, e }, s = r, c = r;
    u32 k = 0; bool rneg = false;
    if (e > -1 || (e == -1 && m > 0xc90fdaa22168c234ull)) { // quá pi/4: |x| = k pi/2 +- r, tính đúng tuyệt đối theo đơn vị 2^-65
        u128 v = (u128)m << (e + 2), q = hi128(v, P66_INV) >> 65, left = v - q * P66;
        while (left >= P66) { left -= P66; q++; }
        k = (u32)q & 3;
        if (left > P66 / 2) { left = P66 - left; k = (k + 1) & 3; rneg = true; }
        r = num(left, 62);
    }
    u128 z = shr(hi128(r.m, r.m), -2 - 2 * r.e);
    u64 zh = z >> 64;
    if (k & 1 ? want_c : want_s) {
        u128 p = sin_w[2] - hi128(z, (u128)series(sin_n, 8, zh, true) << 46);
        p = sin_w[0] - hi128(z, sin_w[1] - hi128(z, p));
        s = (Num){ hi128(r.m, -(hi128(z, p) + 1)), r.e };      // sin r = r (1 - z p), luôn nhỏ hơn r một chút
    }
    if (k & 1 ? want_s : want_c) {
        u128 p = cos_w[2] - hi128(z, (u128)series(cos_n, 8, zh, true) << 49);
        p = cos_w[0] - hi128(z, cos_w[1] - hi128(z, p));
        c = (Num){ -(hi128(z, p) + 1), -1 };
    }
    bool half = k >> 1;
    if (k & 1) return (Trig){ c, s, neg ^ half, !half ^ rneg };
    return (Trig){ s, c, neg ^ half ^ rneg, half };
}
static Num num_div(Num a, Num b) { a = num(a.m, a.e); b = num(b.m, b.e); return num(ratio(a.m, b.m) | 1, a.e - b.e); }

// ---- 2^x - 1 với 0 < |x| < 1; kết quả cùng dấu với x ----
static Num exp2m1(u64 m, int e, bool neg) {
    u128 x = shr((u128)m << 64, -1 - e), d = x << 5 >> 5;      // Q0.128
    int i = (int)(x >> 123);
    u128 p = (u128)series(exp_n, 9, (u64)(d >> 64), neg) << 58;
    for (int k = 2; k >= 0; k--) p = neg ? exp_w[k] - hi128(d, p) : exp_w[k] + hi128(d, p);
    if (!i) return (Num){ hi128((u128)m << 64, p) | 1, e };    // |x| < 1/32: giữ độ chính xác tương đối
    u128 w = hi128(d, p);
    if (neg) { u128 t = exp_t[32 - i]; return (Num){ (-t + hi128(t, w)) | 1, -1 }; }
    return (Num){ (exp_t[i] - ((u128)1 << 127) + hi128(exp_t[i], w)) | 1, 0 };
}

// ---- log2 ----
typedef struct { Num v; bool neg, exact; } Log;                // exact: kết quả là số nguyên n (kể cả 0), nằm trong v.e, v.m bỏ trống
static Num log_near(Num t, bool below) {                       // |log2(1 +- t)|, t < 1/50
    u128 z = shr(t.m, -1 - t.e), p = (u128)series(log_n, 11, (u64)(z >> 64), !below) << 64;
    for (int k = 2; k >= 0; k--) p = below ? log_w[k] + hi128(z, p) : log_w[k] - hi128(z, p);
    return (Num){ hi128(t.m, p) | 1, t.e + 1 };
}
static Log log2_of(u128 m, int e) {                            // m / 2^127 * 2^e, bit 127 của m là 1
    if (!(u128)(m << 1)) return (Log){ { 0, e }, e < 0, true };
    bool below = m >= W(0xb504f333f9de6484, 0x597d89b3754abe9f); // căn 2: chuyển về [căn 1/2, 1) để log sát 0 không bị trừ mất chữ số
    u32 i, r; u128 table;
    if (below) { e++; i = (u32)((-m) >> 121); r = log_rn[i]; table = log_tn[i]; }
    else { i = (u32)(m << 1 >> 122); r = log_rp[i]; table = log_tp[i]; }
    u128 t = below ? -m : m << 1;                              // Q0.128
    if (i) { t = (u128)(m >> 64) * r << 49; t += (u128)(u64)m * r >> 15; if (below) t = -t; }
    if (!t) t = 1;
    Num l = log_near(num(t, -1), below);
    if (!e && !i) return (Log){ l, below, false };
    u128 f = shr(l.m, -1 - l.e) + table;                       // Q0.128, không quá 1/2
    if (!e) return (Log){ { f | 1, -1 }, below, false };
    u128 a = (u128)(u32)(e < 0 ? -e : e) << 111;               // phần nguyên theo đơn vị 2^-111
    a = (e < 0) == below ? a + (f >> 17) : a - (f >> 17);
    return (Log){ { a | 1, 16 }, e < 0, false };
}

// ---- atan(a / b), 0 < a <= b ----
static Num atan_of(u64 am, int ae, u64 bm, int be) {
    int d = be - ae, i = 0;
    if (d < 6) i = (int)(((am >> 24) << (6 - d) >> 1) / ((bm >> 24) + 1)); // phần nguyên của 32 a / b, có thể thiếu một nhưng không bao giờ thừa
    u128 n = (u128)am << 64, q = (u128)bm << 64;
    if (i) {
        u128 a = (u128)am << 40 >> d, b = (u128)bm << 40;
        n = 32 * a - (u32)i * b; q = 32 * b + (u32)i * a; d = 0;
    }
    Num t = num_div((Num){ n, 0 }, (Num){ q, 0 });
    t.e -= d;
    u128 z = shr(hi128(t.m, t.m), -2 - 2 * t.e), p = (u128)series(atan_n, 7, (u64)(z >> 64), true) << 64;
    p = W(0x5555555555555555, 0x5555555555555555) - hi128(z, p);
    t.m = hi128(t.m, -(hi128(z, p) + 1)) | 1;
    if (!i) return t;
    return (Num){ (atan_t[i] + shr(t.m, -1 - t.e)) | 1, -1 };
}
