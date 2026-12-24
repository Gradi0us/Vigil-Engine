// Thử số thực: x87 và hàm toán của thư viện C. Cùng tệp này dịch bằng gcc trên Linux; hai bản phải in ra giống hệt nhau.
//   - Phép tính thường của x87 (cộng, nhân, chia, căn, số dư, làm tròn, so sánh...) phải đúng từng bit và từng cờ như CPU thật.
//   - sin, cos, tan, atan, log2, 2^x của x87 được lệch một đơn vị ở bit cuối so với giá trị đúng, như Intel cam kết.
//   - Hàm toán lấy thẳng từ ucrtbase.dll, so 13 chữ số với libm của Linux.
// Thêm tham số "nhanh" để chỉ đo thời gian.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#endif
typedef uint64_t u64; typedef uint32_t u32; typedef uint16_t u16;
typedef struct { u64 m; u16 se; } __attribute__((packed)) F80;

static u64 seed = 88172645463325252ull, hash;
static u64 rnd(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return seed * 0x9e3779b97f4a7c15ull; }
static void mix(const void *p, size_t n) { for (const unsigned char *b = p; n--; b++) hash = (hash ^ *b) * 1099511628211ull; }
static F80 rnd80(void) {
    u64 r = rnd(); u16 s = (r >> 20 & 1) << 15;
    switch (r & 15) {
    case 0: return (F80){ 0, s };
    case 1: return (F80){ 1ull << 63, s | 0x7fff };
    case 2: return (F80){ rnd() | 3ull << 62, s | 0x7fff };
    case 3: return (F80){ rnd() >> (1 + (r >> 32) % 60), s };                          // số rất nhỏ, dưới dạng chuẩn
    case 4: return (F80){ 1ull << 63, (u16)(s | (16383 - 3 + (r >> 32) % 70)) };       // lũy thừa của 2
    case 5: return (F80){ (rnd() | 1ull << 63) & ~0ull << (r >> 40) % 63, (u16)(s | (16383 + (r >> 32) % 70)) };
    case 6: return (F80){ rnd() | 1ull << 63, (u16)(s | (1 + (r >> 32) % 32766)) };
    default: return (F80){ rnd() | 1ull << 63, (u16)(s | (16383 - 40 + (r >> 32) % 80)) };
    }
}

// Một phép: đặt từ điều khiển, nạp b rồi a (a ở đỉnh), làm, cất kết quả và cờ
#define OP(name, ins, two) \
    static void op_##name(const F80 *a, const F80 *b, u16 cw, F80 *r, u16 *sw) { \
        __asm__ volatile("fninit; fldcw %2; fldt %4; fldt %3; fnclex; " ins "; fnstsw %1; fstpt %0; fninit" : "=m"(*r), "=m"(*sw) : "m"(cw), "m"(*a), "m"(*b) : "rax", "cc", "st", "st(1)", "st(2)", "st(3)", "st(4)", "st(5)", "st(6)", "st(7)"); }
OP(fadd, "fadd %%st(1), %%st", 1) OP(fsub, "fsub %%st(1), %%st", 1) OP(fsubr, "fsubr %%st(1), %%st", 1) OP(fmul, "fmul %%st(1), %%st", 1) OP(fdiv, "fdiv %%st(1), %%st", 1) OP(fdivr, "fdivr %%st(1), %%st", 1)
OP(faddp, "faddp", 1) OP(fsqrt, "fsqrt", 0) OP(frndint, "frndint", 0) OP(fscale, "fscale", 1) OP(fxtract, "fxtract", 0) OP(fabs_, "fabs", 0) OP(fchs, "fchs", 0) OP(fcom, "fcom %%st(1)", 1) OP(fucom, "fucom %%st(1)", 1) OP(ftst, "ftst", 0)
OP(fxam, "fxam", 0) OP(fxch, "fxch", 1) OP(fldpi, "fldpi", 0) OP(fldl2t, "fldl2t", 0) OP(fldln2, "fldln2", 0)
OP(fprem, "1: fprem; fnstsw %%ax; testb $4, %%ah; jnz 1b", 1) OP(fprem1, "1: fprem1; fnstsw %%ax; testb $4, %%ah; jnz 1b", 1)
OP(f2xm1, "f2xm1", 0) OP(fyl2x, "fyl2x", 1) OP(fptan, "fptan; fstp %%st(0)", 0) OP(fpatan, "fpatan", 1) OP(fyl2xp1, "fyl2xp1", 1) OP(fsin, "fsin", 0) OP(fcos, "fcos", 0)

typedef void (*OpFn)(const F80 *, const F80 *, u16, F80 *, u16 *);
static const struct { const char *name; OpFn fn; } ops[] = {
#define T(n) { #n, op_##n },
    T(fadd) T(fsub) T(fsubr) T(fmul) T(fdiv) T(fdivr) T(faddp) T(fsqrt) T(frndint) T(fscale) T(fxtract) T(fabs_) T(fchs) T(fcom) T(fucom) T(ftst) T(fxam) T(fxch) T(fldpi) T(fldl2t) T(fldln2) T(fprem) T(fprem1)
};
static void t_exact(void) {
    static const u16 pc[3] = { 0, 2, 3 };
    for (size_t k = 0; k < sizeof ops / sizeof *ops; k++) {
        hash = 14695981039346656037ull;
        for (int i = 0; i < 4000; i++) {
            F80 a = rnd80(), b = rnd80(), r; u16 cw = (u16)(0x7f | pc[rnd() % 3] << 8 | (rnd() & 3) << 10), sw = 0;
            memset(&r, 0, sizeof r);
            ops[k].fn(&a, &b, cw, &r, &sw);
            mix(&r, 10); mix(&sw, 2);
        }
        printf("%-8s %016llx\n", ops[k].name, (unsigned long long)hash);
    }
}
static void t_memory(void) { // đọc ghi float, double, số nguyên, BCD, và cả bộ trạng thái
    hash = 14695981039346656037ull;
    for (int i = 0; i < 20000; i++) {
        F80 a = rnd80(); u64 v = rnd(), d = 0, q = 0; u32 f = 0, l = 0; u16 cw = (u16)(0x7f | (i % 3 ? 3 : 2) << 8 | (rnd() & 3) << 10), s = 0, sw = 0, z; char bcd[10], env[28];
        __asm__ volatile("fninit; fldcw %6; fldt %7; fstl %0; fsts %1; fistl %2; fists %3; fistpll %4; fnstsw %5; fnclex" : "=m"(d), "=m"(f), "=m"(l), "=m"(s), "=m"(q), "=m"(sw) : "m"(cw), "m"(a) : "st");
        mix(&d, 8); mix(&f, 4); mix(&l, 4); mix(&s, 2); mix(&q, 8); mix(&sw, 2);
        if (i % 4 == 0) { memcpy(&f, &v, 4); __asm__ volatile("fldl %1; fadds %2; fimull %3; fidivs %4; fstpl %0; fnstsw %5" : "=m"(d), "+m"(v), "+m"(f), "+m"(l), "+m"(s), "=m"(sw) : : "st"); mix(&d, 8); mix(&sw, 2); }
        q = rnd() % 1000000000000000000ull; if (i & 1) q = -q;
        __asm__ volatile("fninit; fildll %2; fbstp %0; fbld %0; fistpll %1" : "=m"(bcd), "=m"(d) : "m"(q) : "st"); mix(bcd, 10); mix(&d, 8);
        __asm__ volatile("fninit; fldpi; fldz; fld1; fnstenv %0; fninit; fldenv %0; fnstsw %1; fninit" : "=m"(env), "=m"(z) : : "st", "st(1)", "st(2)"); mix(&z, 2); mix(env + 8, 2);
    }
    printf("bộ nhớ   %016llx\n", (unsigned long long)hash);
}

// { lệnh D9 xx, số mũ ST0, số mũ ST1, số mũ kết quả, ba phần định trị }: kết quả đúng tính bằng 420 bit; góc rút gọn bằng số pi 66 bit của x87
static const struct { u16 op, xe, ye, re; u64 xm, ym, rm; } want[] = {
    { 0xf0, 0xbffe, 0x0000, 0xbffd, 0xf1446beab0c11fdeull, 0x0000000000000000ull, 0xf594e616f02697c5ull }, { 0xf0, 0xbff6, 0x0000, 0xbff6, 0xc6a5387777330bdbull, 0x0000000000000000ull, 0x898bc38375679951ull },
    { 0xf0, 0xbff6, 0x0000, 0xbff6, 0xf814e8a25f2dd97full, 0x0000000000000000ull, 0xabbb51ae2f50a94bull }, { 0xf0, 0x3ff9, 0x0000, 0x3ff9, 0xb77b9aa2bb2edb20ull, 0x0000000000000000ull, 0x802c47e2d06346d1ull },
    { 0xf0, 0x3ff4, 0x0000, 0x3ff4, 0xcc11d357c30d8b76ull, 0x0000000000000000ull, 0x8d7d0ba404a73638ull }, { 0xf0, 0x3ff3, 0x0000, 0x3ff2, 0x8074513021da8978ull, 0x0000000000000000ull, 0xb21736f01195bc54ull },
    { 0xf0, 0x3ff8, 0x0000, 0x3ff8, 0xca0fe75d2a9eba0cull, 0x0000000000000000ull, 0x8ca8bdee3d6b11caull }, { 0xf0, 0xbffe, 0x0000, 0xbffd, 0xf7f35634f0e3cd97ull, 0x0000000000000000ull, 0xfa5bfa68ee4008d4ull },
    { 0xf0, 0x3ff9, 0x0000, 0x3ff9, 0xdc76f18a0585a01cull, 0x0000000000000000ull, 0x9a3fa726c35d8860ull }, { 0xf0, 0x3ffc, 0x0000, 0x3ffc, 0xcd25deb354f46a69ull, 0x0000000000000000ull, 0x988b4f14fed1ed3aull },
    { 0xf0, 0xbff7, 0x0000, 0xbff7, 0xdaf84e6b4f596727ull, 0x0000000000000000ull, 0x976d6c2365df0df7ull }, { 0xf0, 0x3ff5, 0x0000, 0x3ff4, 0xb465325278f845f5ull, 0x0000000000000000ull, 0xfa33478ad8511ad1ull },
    { 0xf0, 0x3ff9, 0x0000, 0x3ff9, 0xdb8e8fb2bff29101ull, 0x0000000000000000ull, 0x999b8d1fbc0e746aull }, { 0xf0, 0x3ff3, 0x0000, 0x3ff2, 0x9419cf4d60597bdcull, 0x0000000000000000ull, 0xcd54d8bcf36ea898ull },
    { 0xf1, 0x3fdc, 0xbffc, 0x4001, 0xf453324ef486ab73ull, 0xb52fa53c0bf64ef7ull, 0xc0e43c3fd5aeb46cull }, { 0xf1, 0x3fff, 0x4005, 0x4005, 0xdad3ba328332f05aull, 0xbeff8b3fc177f113ull, 0x93c3e8555852db1aull },
    { 0xf1, 0x3ffa, 0xc002, 0x4004, 0x8960afe94bbdbb01ull, 0x9ba95a54767d5274ull, 0xbe9b7e7e47ec9677ull }, { 0xf1, 0x3fff, 0x3ffd, 0x3ffb, 0x9c5f319e834c1b69ull, 0x9757905efa749692ull, 0xaeda4d636b887b15ull },
    { 0xf1, 0x3fce, 0xbfff, 0x4005, 0x8b8e8f4eb3de08f9ull, 0xd707967025f02628ull, 0xa4368b609186b88full }, { 0xf1, 0x3ffe, 0x4000, 0xc000, 0x9404ab1ecc7c6d81ull, 0xd119cdccaf9b74f8ull, 0xa5444a8cff3eefb8ull },
    { 0xf1, 0x3fcd, 0x4006, 0xc00c, 0x8c6dea3db85a5cd2ull, 0xcf2e84fcb06dbee0ull, 0xa16d8abd34c56f06ull }, { 0xf1, 0x3fff, 0x4003, 0x4002, 0xbd953dc23cc21779ull, 0x8895787f99c4258bull, 0x9accdb5e9b1272f3ull },
    { 0xf1, 0x4038, 0x4004, 0x400a, 0xfaa30fac0e42d43cull, 0xf4a677c6400db00dull, 0xdd98f871947f3d71ull }, { 0xf1, 0x3ffe, 0x4006, 0xc005, 0xb501e088d6a34d3eull, 0xcd39e15808606af8ull, 0xcd43eecf2453569aull },
    { 0xf1, 0x3ff7, 0xbffb, 0x3ffe, 0xc9bafe62e580c35eull, 0x90656c8fbb4e5c11ull, 0x848cf13ce146a8b9ull }, { 0xf1, 0x3fff, 0x4002, 0x4002, 0xd8407b1a0f0b9752ull, 0xef3f02402b37d817ull, 0xb5019449be18d43bull },
    { 0xf1, 0x4001, 0xbffc, 0xbffe, 0xf41b324d85ae8770ull, 0xf401f5ce2425d75aull, 0xb2d1a33f9c659c8full }, { 0xf1, 0x3fff, 0x4006, 0x4006, 0xf85737974a807546ull, 0xd154ef5fbac0d757ull, 0xc8287ff81034d07eull },
    { 0xf3, 0xbffc, 0xc003, 0xbfff, 0x8820e3bdfd06f9f6ull, 0x9cd0c151258170f9ull, 0xc9ee144d4b330c24ull }, { 0xf3, 0xbfff, 0x4001, 0x3fff, 0xfdeaab6416d1b5acull, 0xffd39898efe8b3b5ull, 0xe831bad881b9f42aull },
    { 0xf3, 0xc002, 0x4007, 0x3fff, 0xc938c68d1027e5d3ull, 0x8c5050eac832652eull, 0xcecb5ff546728a44ull }, { 0xf3, 0xbfff, 0xbff8, 0xc000, 0xdd09dd294e424b92ull, 0xa9fd1ce996655f23ull, 0xc8ad6ad9323f6157ull },
    { 0xf3, 0xbffc, 0xc000, 0xbfff, 0xd70f0cbef20f678dull, 0xc3cdc3567c55dde1ull, 0xd1d5ba4d17f754e3ull }, { 0xf3, 0xc001, 0xc006, 0xbfff, 0xc02d5ebbc6125190ull, 0x82f6f33dda1101aaull, 0xceed6ada6f105da7ull },
    { 0xf3, 0xc002, 0xc000, 0xc000, 0xa5be6d6b8016e14dull, 0xf6832b6246103a2bull, 0xb2476014080256b0ull }, { 0xf3, 0x4004, 0xc002, 0xbffc, 0xd4042c36f000feb0ull, 0xa4e15158461cb6e0ull, 0xc4a1db17ffad70a7ull },
    { 0xf3, 0x4005, 0xbffc, 0xbff6, 0xb036d9ddddf1d79full, 0xd7c6f4e2ec1e07d7ull, 0x9cbcdcb4231efcf5ull }, { 0xf3, 0xbffc, 0xc001, 0xbfff, 0x8782d4d52450d1c3ull, 0xf4de438f5d411b0dull, 0xcb467bb87d296809ull },
    { 0xf3, 0x4004, 0x4006, 0x3fff, 0x942ea4cdb101446aull, 0xdcaded41d62cbf25ull, 0xb3c5e3e38bb6c72cull }, { 0xf3, 0x4000, 0xc007, 0xbfff, 0xebb906c9efb9f2c6ull, 0xc7c66f539de552ddull, 0xc7e1cc3f66afe49dull },
    { 0xf3, 0xbffd, 0xbfff, 0xbfff, 0x87123c8dfefaf558ull, 0xc6530cc38d9f0711ull, 0xdea61e53d72cce40ull }, { 0xf3, 0x3ffc, 0x3ffc, 0x3ffe, 0xaf9ae4aac24da336ull, 0xf0e9dc059621787dull, 0xf0e0a66b1f761846ull },
    { 0xf9, 0xbfec, 0xc006, 0x3ff4, 0xaa6e4bd639eb08e4ull, 0x8ab772dcb7ed25daull, 0x853ba4a8819541bdull }, { 0xf9, 0xbff1, 0xc001, 0x3ff4, 0xfb8fba722e79e0d7ull, 0x9c5f4755222ed171ull, 0xddb300e3771401bdull },
    { 0xf9, 0xbfed, 0x4005, 0xbff4, 0xa99b2c28615b43f3ull, 0xea5d89bd0920da71ull, 0xe002ff21baaf8d2bull }, { 0xf9, 0xbff3, 0x4002, 0xbff7, 0xe7c6b46259bbb436ull, 0xbce3808e345158dbull, 0xf6c702027a8b4b16ull },
    { 0xf9, 0xbff6, 0xbffa, 0x3ff2, 0x8c181ea8d4d4ab0bull, 0xddcc78de68f8886full, 0xaf4c705a602c734aull }, { 0xf9, 0xbffb, 0x4000, 0xbffc, 0x8b93983c4b978eafull, 0x8cc8678b093b5dd5ull, 0xe56271189f15df46ull },
    { 0xf9, 0x3fef, 0xc000, 0xbff1, 0xd18aa8665a03a612ull, 0x94b59db0f37b7afbull, 0xaf9aff1770193997ull }, { 0xf9, 0x3ff7, 0x4002, 0x3ffb, 0xa8226f9c24617bfaull, 0xd0201a4168c422a7ull, 0xc4b33dcc39cc0a46ull },
    { 0xf9, 0xbfed, 0xbffd, 0x3fec, 0x9bcddba3220b2d2dull, 0xf50be2717a1eb92dull, 0xd72922d76cd66c63ull }, { 0xf9, 0x3ffc, 0x3ff7, 0x3ff5, 0xd3777fec1ba0895dull, 0xe4ba40d5d23c6940ull, 0xf7cb7545d340f9bbull },
    { 0xf9, 0x3ff2, 0x4003, 0x3ff7, 0xfa07ba826e82d425ull, 0xa1240c23535005d3ull, 0xe30759f69828cce6ull }, { 0xf9, 0x3ff0, 0x4003, 0x3ff6, 0xdadef4e7f60d3626ull, 0xfac569924a9f6396ull, 0x9aa73755518d5455ull },
    { 0xf9, 0xbfeb, 0x4000, 0xbfee, 0xea5daa44404602d0ull, 0xc283de5c980d23d2ull, 0x80749b586ee459a6ull }, { 0xf9, 0x3fef, 0x4000, 0x3ff2, 0xc9516704edf6a199ull, 0xfbf98bb8f1f70efbull, 0x8eef656e51f90ee3ull },
    { 0xf2, 0x3ffb, 0x0000, 0x3ffb, 0x8a3be6624b08ce11ull, 0x0000000000000000ull, 0x8a71bd1e8f3444ecull }, { 0xf2, 0xbffc, 0x0000, 0xbffc, 0xc616f2038f70d465ull, 0x0000000000000000ull, 0xc8991f7b955a6c1cull },
    { 0xf2, 0xbffb, 0x0000, 0xbffb, 0xc4873bea7d786d24ull, 0x0000000000000000ull, 0xc5223c5b7883832bull }, { 0xf2, 0xc000, 0x0000, 0xbfff, 0xfe1362ae9ba859efull, 0x0000000000000000ull, 0x8b7e6f90db1029bfull },
    { 0xf2, 0xbffd, 0x0000, 0xbffd, 0xa043a7e2c2a97ce2ull, 0x0000000000000000ull, 0xa5b64a6cf5162bf9ull }, { 0xf2, 0x3ff9, 0x0000, 0x3ff9, 0xbb34e7074bfc8983ull, 0x0000000000000000ull, 0xbb3d3f2fb3189a70ull },
    { 0xf2, 0x4000, 0x0000, 0xbffc, 0xc09eca5900b9deafull, 0x0000000000000000ull, 0x87daf1e94b41c5d6ull }, { 0xf2, 0xbfff, 0x0000, 0xc005, 0xc74416016dfee346ull, 0x0000000000000000ull, 0x8e88363dd112fcf1ull },
    { 0xf2, 0xbfff, 0x0000, 0x4002, 0xd758e8c7e9662ca3ull, 0x0000000000000000ull, 0x8ec488f93fc28acaull }, { 0xf2, 0x4037, 0x0000, 0x3fff, 0xf70fc9de4be40e2full, 0x0000000000000000ull, 0x947e23cb83d00b7full },
    { 0xf2, 0xc027, 0x0000, 0xbffa, 0xeecd4c51c76c6515ull, 0x0000000000000000ull, 0xd6a1cd9ba9133f86ull }, { 0xf2, 0x400c, 0x0000, 0xbfff, 0xa486f35e4f9a7669ull, 0x0000000000000000ull, 0x9b1fd68198c49b9full },
    { 0xf2, 0x400b, 0x0000, 0xbfff, 0x89b6bf9054ab2e28ull, 0x0000000000000000ull, 0x86b745ade41e835aull }, { 0xf2, 0x4013, 0x0000, 0x3ffd, 0xbae28acdbb8deb7eull, 0x0000000000000000ull, 0xe3bac14c28a19f09ull },
    { 0xfe, 0xbffe, 0x0000, 0xbffe, 0x868aa9f1f131cd29ull, 0x0000000000000000ull, 0x806eded3d591fd48ull }, { 0xfe, 0xc000, 0x0000, 0xbffd, 0xb384ffaf67bf02a8ull, 0x0000000000000000ull, 0xa91a70edcd09c8d6ull },
    { 0xfe, 0x3ffa, 0x0000, 0x3ffa, 0xa54f0c369d53827cull, 0x0000000000000000ull, 0xa5438f7149e7d9adull }, { 0xfe, 0xbffb, 0x0000, 0xbffb, 0xf01ed40ceb01e7ddull, 0x0000000000000000ull, 0xef92169b26ee503cull },
    { 0xfe, 0x3ffc, 0x0000, 0x3ffc, 0x9135d98c294315eaull, 0x0000000000000000ull, 0x90b962aee75d4346ull }, { 0xfe, 0x3ff9, 0x0000, 0x3ff9, 0xc7a5968c126ed9a6ull, 0x0000000000000000ull, 0xc7a0876353a4b0afull },
    { 0xfe, 0xbff9, 0x0000, 0xbff9, 0xa263a3b69fac19b8ull, 0x0000000000000000ull, 0xa260eabf3bc0e438ull }, { 0xfe, 0x3ffe, 0x0000, 0x3ffe, 0xf04406ef5a789cbbull, 0x0000000000000000ull, 0xce838fd37dc085ddull },
    { 0xfe, 0xbffd, 0x0000, 0xbffd, 0xa19fe31a9192edbbull, 0x0000000000000000ull, 0x9ef41f50f7e43d7bull }, { 0xfe, 0xc011, 0x0000, 0xbffd, 0x8d3a97b5102cf77full, 0x0000000000000000ull, 0x888f348e60282001ull },
    { 0xfe, 0x4035, 0x0000, 0xbffe, 0xa23f7633f9a0594dull, 0x0000000000000000ull, 0x9b9c09266214dd4bull }, { 0xfe, 0x400a, 0x0000, 0xbffe, 0xade7f0f5638f301dull, 0x0000000000000000ull, 0xd0f0f9dfdc7c695aull },
    { 0xfe, 0xc004, 0x0000, 0x3ffe, 0xaafefb7392bee8bbull, 0x0000000000000000ull, 0xf18eb3712be3a5fcull }, { 0xfe, 0x401a, 0x0000, 0x3ffe, 0xbd13e9b67418a947ull, 0x0000000000000000ull, 0xce805a9d80a4aa5bull },
    { 0xff, 0xbff9, 0x0000, 0x3ffe, 0x87dc1f70cbe50995ull, 0x0000000000000000ull, 0xfff6fcd0bbcf6dafull }, { 0xff, 0xbfff, 0x0000, 0xbffd, 0xf1d2957b269ae5fcull, 0x0000000000000000ull, 0xa04d0f55be79c149ull },
    { 0xff, 0xc000, 0x0000, 0xbffe, 0xe9520ca2f902b366ull, 0x0000000000000000ull, 0xe029d6bb2df9a276ull }, { 0xff, 0xbffd, 0x0000, 0x3ffe, 0xbc2a31efd5f81dbbull, 0x0000000000000000ull, 0xeee7d6d08bb69049ull },
    { 0xff, 0x3ffb, 0x0000, 0x3ffe, 0xe0cdb5d662c060bcull, 0x0000000000000000ull, 0xfe75942aadda594cull }, { 0xff, 0xbffe, 0x0000, 0x3ffe, 0xeef2f11ca19f8cd2ull, 0x0000000000000000ull, 0x985917b69dc22d9eull },
    { 0xff, 0xbffa, 0x0000, 0x3ffe, 0xe54023082e37975cull, 0x0000000000000000ull, 0xff9960f48c9f7b65ull }, { 0xff, 0x4000, 0x0000, 0xbffe, 0x8a1999783212bc03ull, 0x0000000000000000ull, 0x8dcb05fc35cd87faull },
    { 0xff, 0xbffd, 0x0000, 0x3ffe, 0xf85e25836d4f1085ull, 0x0000000000000000ull, 0xe27735082887fc5dull }, { 0xff, 0xc008, 0x0000, 0x3ffb, 0xf63ef221772fd30full, 0x0000000000000000ull, 0xc0b368347294375bull },
    { 0xff, 0x401a, 0x0000, 0x3ffe, 0xde7b301a5fe80519ull, 0x0000000000000000ull, 0xe6198ef4fa86b8e4ull }, { 0xff, 0xc013, 0x0000, 0x3ffe, 0x9c387b1f410a8aabull, 0x0000000000000000ull, 0xfa8a5a176ecc2030ull },
    { 0xff, 0xc020, 0x0000, 0x3ffe, 0x887cb8023c33f4faull, 0x0000000000000000ull, 0xfd7480fdb602bafdull }, { 0xff, 0xc02e, 0x0000, 0x3ffb, 0x8f13a784f01cf87eull, 0x0000000000000000ull, 0xe7db2985566beb57ull },
};
static void t_trans(void) {
    static const struct { u16 op; const char *name; OpFn fn; } t[] = { { 0xf0, "f2xm1", op_f2xm1 }, { 0xf1, "fyl2x", op_fyl2x }, { 0xf2, "fptan", op_fptan }, { 0xf3, "fpatan", op_fpatan }, { 0xf9, "fyl2xp1", op_fyl2xp1 }, { 0xfe, "fsin", op_fsin }, { 0xff, "fcos", op_fcos } };
    for (size_t k = 0; k < sizeof t / sizeof *t; k++) {
        int n = 0, bad = 0;
        for (size_t i = 0; i < sizeof want / sizeof *want; i++) {
            if (want[i].op != t[k].op) continue;
            F80 a = { want[i].xm, want[i].xe }, b = { want[i].ym, want[i].ye }, r; u16 sw;
            t[k].fn(&a, &b, 0x37f, &r, &sw);
            u64 gap = r.m > want[i].rm ? r.m - want[i].rm : want[i].rm - r.m;
            n++;
            if (r.se != want[i].re || gap > 1 || !(sw & 0x20)) { bad++; printf("SAI %s lần %d: %04x:%016llx cần %04x:%016llx\n", t[k].name, n, r.se, (unsigned long long)r.m, want[i].re, (unsigned long long)want[i].rm); }
        }
        printf("%-8s %d giá trị, %d sai\n", t[k].name, n, bad);
    }
    F80 big = { 1ull << 63, 16383 + 63 }, one = { 1ull << 63, 16383 }, r; u16 sw; // từ 2^63 trở lên: để nguyên và bật C2
    op_fsin(&big, &one, 0x37f, &r, &sw); printf("fsin(2^63) %s\n", r.m == big.m && r.se == big.se && sw & 0x400 ? "để nguyên" : "sai");
}

// Hàm của thư viện C
#define ONE(X) X(sin) X(cos) X(tan) X(asin) X(acos) X(atan) X(sinh) X(cosh) X(tanh) X(asinh) X(acosh) X(atanh) X(exp) X(exp2) X(expm1) X(log) X(log2) X(log10) X(log1p) X(sqrt) X(cbrt) X(erf) X(erfc) X(tgamma) X(lgamma) \
    X(floor) X(ceil) X(trunc) X(round) X(rint) X(nearbyint) X(fabs) X(logb)
#define TWO(X) X(pow) X(atan2) X(fmod) X(remainder) X(hypot) X(fmax) X(fmin) X(fdim) X(copysign) X(nextafter)
typedef double (*F1)(double); typedef double (*F2)(double, double); typedef float (*G1)(float);
#ifdef _WIN32
static HMODULE crt;
static void *dll(const char *n) { void *p = (void *)GetProcAddress(crt, n); if (!p) { printf("thiếu %s\n", n); exit(2); } return p; }
#define FIND(n) dll(#n)
#else
#define FIND(n) (void *)n
#endif
static void show(double v) { if (isnan(v)) printf(" nan"); else if (isinf(v)) printf(v < 0 ? " -inf" : " inf"); else printf(" %.12e", v); }
static void t_libm(void) {
    static const double x1[] = { 0.3, -0.7, 0.999, 1.5, 2.5, 10.25, -3.75, 1e-9, 0.0, HUGE_VAL }, x2[][2] = { { 2, 0.5 }, { 1.7, -3.25 }, { -2, 3 }, { 7.5, 2 }, { 0, -1 }, { 1e10, 3.3 }, { -0.5, 0.25 } };
#define SHOW1(n) { F1 f = (F1)FIND(n); printf("%s", #n); for (size_t i = 0; i < 10; i++) show(f(x1[i])); G1 g = (G1)FIND(n##f); printf(" | %.5e", isnan(g(0.7f)) ? 0.0 : (double)g(0.7f)); printf(" %.5e\n", (double)g(1.0f)); }
    ONE(SHOW1)
#define SHOW2(n) { F2 f = (F2)FIND(n); printf("%s", #n); for (size_t i = 0; i < 7; i++) show(f(x2[i][0], x2[i][1])); printf("\n"); }
    TWO(SHOW2)
    // bản dịch sẵn trong EXE: của mingw thì dùng x87, của Linux thì không
    for (int i = 1; i < 6; i++) { volatile double v = i * 0.77; show(sin(v)); show(cos(v)); show(tan(v)); show(exp(v)); show(log(v)); show(pow(v, 1.3)); show(atan2(v, 2.0)); show(fmod(v * 9, 0.7)); printf("\n"); }
}
static void speed(void) {
    enum { N = 300000 }; volatile double sink = 0;
#define TIME(n, e) { clock_t t = clock(); double s = 0; for (int i = 1; i <= N; i++) { volatile double v = i * 1e-3; s += e; } sink += s; fprintf(stderr, "%-10s %7.0f ns\n", n, (double)(clock() - t) * 1e9 / CLOCKS_PER_SEC / N); }
    TIME("sin", sin(v)) TIME("cos", cos(v)) TIME("exp", exp(v * 0.01)) TIME("log", log(v)) TIME("pow", pow(v, 0.3)) TIME("atan2", atan2(v, 1.5)) TIME("long double", (double)((long double)v * v + 1.0L / v))
}
int main(int argc, char **argv) {
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);
    crt = LoadLibraryA("ucrtbase.dll");
#endif
    if (argc > 1 && !strcmp(argv[1], "nhanh")) { speed(); return 0; }
    t_exact(); t_memory(); t_trans(); t_libm();
    return 0;
}
