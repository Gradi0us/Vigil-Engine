// Phép thử thứ tự bộ nhớ (litmus): mã x86 thật đi qua bộ dịch ARM64, chạy trên 2 tới 4 luồng, đếm những kết quả mà x86 cấm.
//
//   tso_thu [giây mỗi bài]     VG_TSO_MODE=dmb | rcpc | stlr chọn cách giữ thứ tự
//
// Mỗi luồng chạy một mẩu mã: chờ tới vòng của mình, làm vài lượt đọc ghi, cất những gì đọc được, báo xong. Mỗi vòng dùng một cặp ô mới, các ô cách nhau xa.
// "lỏng" là kết quả x86 cho phép và chỉ có khi máy thật sự đảo thứ tự: nếu luôn bằng 0 thì máy này không lộ ra được gì, và 0 lần cấm không chứng minh được nhiều.
//
// Vì sao đủ theo mô hình bộ nhớ Arm (Arm ARM B2.3, "barrier-ordered-before"). x86 giữ ba thứ tự, chỉ thả ghi rồi đọc:
//   cặp x86       dmb                                 rcpc (cpu.nha=0)                         stlr (mặc định)
//   đọc -> đọc    LDR; DMB ISHLD: rào đứng sau mỗi    LDAPR: mọi lượt sau nó phải đợi nó        như rcpc
//   đọc -> ghi    lượt đọc, chặn cả đọc lẫn ghi sau   (acquire-PC, chặn cả đọc lẫn ghi sau)     như rcpc
//   ghi -> ghi    DMB ISHST; STR                      DMB ISHST; STR                            STLR: đợi mọi lượt trước nó
//   ghi -> đọc    không giữ, x86 cũng không (SB)      như bên                                   LDAPR được vượt STLR, như x86
//   LOCK, XCHG    LDADDAL, SWPAL, CASAL: [A];amo;[L] là rào đầy đủ. CASAL so hụt không ghi nên thêm DMB ISH; máy không có LSE: LDAXR, STLXR rồi DMB ISH
//   MFENCE        DMB ISH
//   IRIW, WRC     Arm là multi-copy atomic: một lượt ghi hiện ra cho mọi luồng khác cùng lúc, nên chỉ cần đọc -> đọc như trên
// Ngăn xếp: chỉ khỏi rào khi cả hàm không lấy địa chỉ ô nào trên đó (jit.c: private_at), hoặc ô do chính khối vừa PUSH. Véc tơ 16 byte: LDR rồi DMB ISHLD trước
// lượt đọc ghi kế tiếp. VG_TSO_STRICT=1 (hoặc cpu.rao=0) thì rào mọi chỗ. Vì qemu không lộ được, phần "tĩnh" dưới đây đọc thẳng mã ARM sinh ra và đếm rào.
// qemu trên máy x86 không lộ được đọc-đọc, đọc-ghi, ghi-ghi bị đảo (chip bên dưới vốn giữ), chỉ thấy SB. Muốn thử thật thì chạy trên điện thoại.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../nt.h"
#include "../toi_uu.h"
#include "../danhdau.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include "../arm_caps.h"
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>

bool use_jit = true, tso, trace_api;
_Atomic u64 blocks_made, insns_made, host_bytes;
char vg_root[1024];
void native_call(Cpu *c, u32 k) { (void)k; c->stop = 1; }
const char *native_info(u32 k, void **fn);
const char *native_info(u32 k, void **fn) { (void)k; (void)fn; return NULL; }
bool jit_run(Cpu *c, bool call);
_Noreturn void die(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); printf("\n"); _exit(3); }

enum { X, Y, SPAN = 512, ROUNDS = 4096, STEP = 256 };                    // mỗi vòng: X ở đầu ô, Y cách nó SPAN / 2
// Một bước: R đọc 8 byte, W ghi 8 byte, V đọc véc tơ 16 byte, U ghi véc tơ, F là MFENCE, G là XCHG (ghi có khóa)
typedef struct { char what; u8 var, val; } Do;
typedef struct { const char *name; int threads; Do t[4][3]; const char *forbid, *weak; } Test; // forbid, weak: giá trị các lượt đọc theo thứ tự luồng, rồi hai giá trị cuối của X, Y ('.': bất kỳ)
static const Test tests[] = {
    { "SB", 2, { { { 'W', X, 1 }, { 'R', Y, 0 } }, { { 'W', Y, 1 }, { 'R', X, 0 } } }, NULL, "00.." },
    { "SB+mfence", 2, { { { 'W', X, 1 }, { 'F', 0, 0 }, { 'R', Y, 0 } }, { { 'W', Y, 1 }, { 'F', 0, 0 }, { 'R', X, 0 } } }, "00..", NULL },
    { "SB+xchg", 2, { { { 'G', X, 1 }, { 'R', Y, 0 } }, { { 'G', Y, 1 }, { 'R', X, 0 } } }, "00..", NULL },
    { "MP", 2, { { { 'W', X, 1 }, { 'W', Y, 1 } }, { { 'R', Y, 0 }, { 'R', X, 0 } } }, "10..", NULL },
    { "MP véc tơ", 2, { { { 'U', X, 1 }, { 'W', Y, 1 } }, { { 'R', Y, 0 }, { 'V', X, 0 } } }, "10..", NULL },
    { "LB", 2, { { { 'R', X, 0 }, { 'W', Y, 1 } }, { { 'R', Y, 0 }, { 'W', X, 1 } } }, "11..", NULL },
    { "LB véc tơ", 2, { { { 'V', X, 0 }, { 'W', Y, 1 } }, { { 'V', Y, 0 }, { 'W', X, 1 } } }, "11..", NULL },
    { "2+2W", 2, { { { 'W', X, 1 }, { 'W', Y, 2 } }, { { 'W', Y, 1 }, { 'W', X, 2 } } }, "11", NULL },
    { "R+mfence", 2, { { { 'W', X, 1 }, { 'W', Y, 1 } }, { { 'W', Y, 2 }, { 'F', 0, 0 }, { 'R', X, 0 } } }, "0.2", NULL },
    { "S", 2, { { { 'W', X, 2 }, { 'W', Y, 1 } }, { { 'R', Y, 0 }, { 'W', X, 1 } } }, "12.", NULL },
    { "IRIW", 4, { { { 'W', X, 1 } }, { { 'W', Y, 1 } }, { { 'R', X, 0 }, { 'R', Y, 0 } }, { { 'R', Y, 0 }, { 'R', X, 0 } } }, "1010..", NULL },
    { "MP toàn véc tơ", 2, { { { 'U', X, 1 }, { 'U', Y, 1 } }, { { 'V', Y, 0 }, { 'V', X, 0 } } }, "10..", NULL },
    { "CoRR véc tơ", 2, { { { 'U', X, 1 }, { 'W', Y, 1 } }, { { 'V', Y, 0 }, { 'V', X, 0 } } }, "10..", NULL },
    { "WRC", 3, { { { 'W', X, 1 } }, { { 'R', X, 0 }, { 'W', Y, 1 } }, { { 'R', Y, 0 }, { 'R', X, 0 } } }, "110..", NULL },
};
typedef struct { Cpu cpu; const u8 *code; u64 *out; int reads; } Side;
static u8 *arena, *cells; static u64 *out_all; static Side side[4];
static u8 *p;
static void b(const char *s, int n) { memcpy(p, s, (size_t)n); p += n; }
#define B(s) b(s, sizeof(s) - 1)
static void d32(u32 v) { memcpy(p, &v, 4); p += 4; }

extern u32 jit_hot_words; void *jit_block(u64 rip); void jit_drop(u64 at, u64 bytes);
// Bảng .pdata giả: cả đoạn mã thử là một hàm, để jit.c biết hàm nằm từ đâu tới đâu
static u32 fake_dir;
Module *module_at(u64 a) { static Module m; m.base = (u64)arena; m.size = 1 << 16; return fake_dir && a - m.base < m.size ? &m : NULL; }
void *pe_dir(Module *m, int k, u32 *n) { (void)m; *n = k == 3 ? 12 : 0; return k == 3 ? arena + 0xf000 : NULL; }
typedef struct { const char *name, *code; int len, prolog, load, vec, store, run; } Still; // run: cpu.vecto=1 bớt được 1: một rào đọc, 2: một rào ghi. load, vec, store: số LDAPR, số DMB ISHLD, số DMB ISHST phải có
#define S(x) x, sizeof(x) - 1
static const Still still[] = {
    { "hàm kín: đọc ghi ô của mình", S("\x48\x8b\x44\x24\x08\x48\x89\x44\x24\x10\xc3"), 0, 0, 0, 0, 0 },
    { "chờ cờ trên ngăn xếp rồi đọc dữ liệu", S("\x48\x8d\x4c\x24\x20\x48\x89\x0b\x8b\x44\x24\x20\x85\xc0\x74\xf8\x48\x8b\x16\xc3"), 0, 2, 0, 1, 0 }, // lea rcx,[rsp+32]; mov [rbx],rcx; L: mov eax,[rsp+32]; test; jz L; mov rdx,[rsi]
    { "ghi dữ liệu rồi bật cờ trên ngăn xếp", S("\x48\x8d\x4c\x24\x20\x48\x89\x03\x89\x44\x24\x20\xc3"), 0, 0, 0, 2, 0 },
    { "đọc a, đọc b, đọc lại a", S("\x48\x8d\x4c\x24\x20\x48\x8b\x44\x24\x20\x48\x8b\x54\x24\x28\x4c\x8b\x44\x24\x20\xc3"), 0, 3, 0, 0, 0 },
    { "PUSH RSP cũng là lộ địa chỉ", S("\x54\x59\x48\x8b\x44\x24\x08\xc3"), 0, 1, 0, 0, 0 },
    { "ô vừa PUSH trong khối", S("\x50\x48\x8b\x14\x24\x59\x48\x8d\x4c\x24\x20\xc3"), 0, 0, 0, 0, 0 },
    { "hai lượt đọc véc tơ", S("\x0f\x28\x03\x0f\x28\x4b\x10\xc3"), 0, 0, 2, 0, 1 },          // movaps xmm0,[rbx]; movaps xmm1,[rbx+16]
    { "hai lượt đọc véc tơ, hai nơi", S("\x0f\x28\x03\x0f\x28\x0e\xc3"), 0, 0, 2, 0, 0 },    // movaps xmm0,[rbx]; movaps xmm1,[rsi]
    { "hai lượt ghi véc tơ", S("\x0f\x29\x03\x0f\x29\x4b\x10\xc3"), 0, 0, 0, 2, 2 },
    { "hai lượt ghi véc tơ, hai nơi", S("\x0f\x29\x03\x0f\x29\x0e\xc3"), 0, 0, 0, 2, 0 },
    { "ghi véc tơ rồi ghi thường", S("\x0f\x29\x03\x48\x89\x43\x10\xc3"), 0, 0, 0, 2, 0 },
    { "đọc véc tơ rồi đọc thường", S("\x0f\x28\x03\x48\x8b\x43\x20\xc3"), 0, 1, 1, 0, 0 },
    { "hai lượt đọc véc tơ, hàm kín", S("\x0f\x28\x04\x24\x0f\x28\x4c\x24\x10\xc3"), 0, 0, 0, 0, 0 },
};
static int still_wrong(void) { // đếm rào trong mã ARM, không cần máy lộ thứ tự
    int bad = 0; u32 v[3];
    if (getenv("VG_TSO_STRICT")) return 0;
    for (size_t q = 0; q < sizeof still / sizeof *still; q++) {
        const Still *t = &still[q]; u8 *at_ = arena + 0x4000 + 256 * q; u32 e[3] = { (u32)(at_ - arena), (u32)(at_ - arena) + (u32)t->len, 0xf800 }, n[4] = { 0 };
        memcpy(at_, t->code, (size_t)t->len); memcpy(arena + 0xf000, e, 12); memset(arena + 0xf800, 0, 8); arena[0xf800] = 1; arena[0xf801] = (u8)t->prolog;
        fake_dir = 1; jit_flush(); jit_drop((u64)at_, 256);
        const u32 *w = jit_block((u64)at_);
        for (u32 k = 0; w && k + 2 < jit_hot_words; k++) { n[0] += (w[k] & 0x3f200c00) == 0x19000000 && w[k] >> 22 & 3; n[0] += (w[k] & 0x3ffffc00) == 0x38bfc000; n[1] += w[k] == 0xd50339bf; n[2] += w[k] == 0xd5033abf; n[3] += (w[k] & 0x3f200c00) == 0x19000000 && !(w[k] >> 22 & 3); }
        for (u32 k = 0; w && k + 2 < jit_hot_words; k++) if ((w[k] & 0x3f200c00) == 0x1d000800) n[w[k] >> 22 & 1 ? 1 : 2]++; // LRCPC3: lượt đọc ghi véc tơ tự giữ thứ tự, thay cho một rào
        const bool l3 = opt_on(OPT_CPU_L3) && host_caps().rcpc3 && !(getenv("VG_TSO_MODE") && !strcmp(getenv("VG_TSO_MODE"), "dmb"));
        v[0] = (u32)t->load; v[1] = (u32)t->vec; v[2] = (u32)t->store;
        if (opt_on(OPT_CPU_VEC) && t->run && !l3) v[t->run]--;
        const char *mode = getenv("VG_TSO_MODE"); bool ok;
        if (!host_caps().rcpc || (mode && !strcmp(mode, "dmb"))) ok = n[0] == 0 && n[1] >= v[0] && n[2] == v[2]; else ok = n[0] >= v[0] && (v[0] || !n[0]) && n[1] == v[1] && n[2] + n[3] == v[2]; // vòng lặp chép thân nhiều lần nên có thể thừa, không được thiếu
        if (!w || !ok) { printf("  tĩnh sai: %s: LDAPR %u/%u, ISHLD %u/%u, ISHST %u/%u\n", t->name, n[0], v[0], n[1], v[1], n[2] + n[3], v[2]); bad++; }
    }
    fake_dir = 0; jit_flush();
    printf("tĩnh: %zu mẩu mã, %d thiếu hoặc thừa rào\n", sizeof still / sizeof *still, bad);
    return bad;
}

// rdi = ô của vòng, rsi = chỗ cất, r8 = số vòng còn lại, r9 = hàng rào (đếm số luồng đã tới), r10d = mốc của vòng, r11d = số luồng
static const u8 *make(const Test *t, int who, int *reads) {
    const u8 *start = p; int n = 0; u8 *top = p;
    B("\xf0\x41\xff\x01");                                               // lock inc dword [r9]
    B("\x45\x01\xda");                                                   // add r10d, r11d
    B("\x45\x8b\x21\x45\x39\xd4\x7c\xf8");                               // chờ: mov r12d,[r9]; cmp r12d,r10d; jl
    for (int k = 0; k < 3 && t->t[who][k].what; k++) {
        const Do *o = &t->t[who][k]; u32 at = o->var ? SPAN / 2 : 0;
        switch (o->what) {
        case 'W': B("\x48\xc7\x87"); d32(at); d32(o->val); break;        // mov qword [rdi + at], val
        case 'G': B("\xb8"); d32(o->val); B("\x48\x87\x87"); d32(at); break;
        case 'F': B("\x0f\xae\xf0"); break;
        case 'R': if (n) { B("\x48\x8b\x97"); } else B("\x48\x8b\x87"); d32(at); n++; break; // rax rồi rdx
        case 'V': B("\x0f\x28\x87"); d32(at); if (n) B("\x66\x48\x0f\x7e\xc2"); else B("\x66\x48\x0f\x7e\xc0"); n++; break; // movaps xmm0; movq
        case 'U': B("\xb8"); d32(o->val); B("\x66\x48\x0f\x6e\xc8\x0f\x29\x8f"); d32(at); break; // movq xmm1, rax; movaps [rdi + at], xmm1
        }
    }
    if (n > 0) B("\x48\x89\x06");                                         // mov [rsi], rax
    if (n > 1) B("\x48\x89\x56\x08");
    B("\x48\x81\xc7"); d32(SPAN); B("\x48\x83\xc6\x10\x49\xff\xc8\x0f\x85"); d32((u32)(top - (p + 4))); // add rdi, SPAN; add rsi, 16; dec r8; jnz
    B("\xf4\xff\xff\xff\xff");                                            // hết: về C
    *reads = n;
    return start;
}
static _Atomic u32 gate; static void *worker(void *arg);
static int odd_wrong(void) { // địa chỉ lệch bất kỳ: LDAPUR, STLUR báo lỗi ở chỗ vắt qua mốc 16 byte, on_bus phải vá cho ra đúng từng byte
    enum { N = 1000, D = 45 }; static u8 from[N * D + 64], to[N * D + 64]; for (size_t k = 0; k < sizeof from; k++) from[k] = (u8)(k * 131 + (k >> 8)), to[k] = 0;
    p = arena; const u8 *start = p;
    B("\x0f\x10\x07\x0f\x11\x06\xf3\x0f\x10\x4f\x11\xf3\x0f\x11\x4e\x11\xf2\x0f\x10\x57\x17\xf2\x0f\x11\x56\x17"); // movups [rdi] -> [rsi]; movss +17; movsd +23
    B("\x48\x83\xc7\x2d\x48\x83\xc6\x2d\x49\xff\xc8\x75"); { const i64 back = start - (p + 1); *p++ = (u8)back; } B("\xf4"); // rdi += 45; rsi += 45; dec r8; jnz
    jit_flush(); Cpu *c = &side[0].cpu; u64 keep = c->host_sp; memset(c, 0, sizeof *c); c->host_sp = keep; c->mxcsr = 0x1f80; c->rip = (u64)start; c->r[RDI] = (u64)from; c->r[RSI] = (u64)to; c->r[R8] = N; c->r[RSP] = (u64)arena + 65000;
    pthread_t th; if (pthread_create(&th, NULL, worker, &side[0])) die("không mở được luồng"); pthread_join(th, NULL);
    int bad = 0; for (int k = 0; k < N; k++) { const u8 *a = from + k * D, *b_ = to + k * D; bad += memcmp(a, b_, 16) || memcmp(a + 17, b_ + 17, 4) || memcmp(a + 23, b_ + 23, 8) || b_[16] || b_[21] || b_[31]; }
    printf("địa chỉ lệch: %d/%d vòng sai\n", bad, N); return bad != 0;
}
static void *worker(void *arg) {
    Side *s = arg; Cpu *c = &s->cpu;
    for (int k = 0; k < 100000 && c->stop != 9; k++) { if (!jit_run(c, false)) { Insn i; decode((void *)c->rip, c->rip, &i); execute(c, &i, c->rip + i.len); } if (c->stop & 1 || c->r[R8] == 0) break; }
    return NULL;
}
// Mô phỏng bảng cho đúng một trang, chạy hai tiến trình để giữ công tắc cố định.
static u64 sample;
u64 pe_mark(u64 pc, u32 len) {
    if (!sample || pc - sample >= 4096) return 0;
    if (!len) return 1;
    return pc == sample || pc == sample + 16 ? MARK_ORDERED : MARK_PLAIN;
}
void pe_mark_drop(u64 first, u64 last) {
    if (first <= sample >> 12 && last >= sample >> 12) sample = 0;
}
static int hot_sample(void) {
    static const u8 bytes[] = {
        0xb8,0x34,0x12,0,0, 0xb8,1,0,0,0, // mov eax,1234h; mov eax,1
        0x0f,0x28,0xc1, 0x0f,0x57,0xc2,   // movaps xmm0,xmm1; xorps xmm0,xmm2
        0x0f,0x56,0xc0, 0x85,0xc0, 0xc3   // orps xmm0,xmm0; test eax,eax; ret
    };
    memcpy(arena, bytes, sizeof bytes);
    const u32 *code = jit_block((u64)arena);
    if (!code) return 1;
    printf("%u", jit_hot_words);
    for (u32 j = 0; j < jit_hot_words; j++) printf(" %08x", code[j]);
    puts("");
    return 0;
}
static int mark_words(void) {
    static const u8 bytes[] = {
        0x0f,0x28,0x43,0x10, 0x0f,0x28,0x4b,0x20, // đọc có dấu rồi đọc thường
        0x8b,0x43,0x30, 0x89,0x43,0x34, 0x90,0x90,
        0x0f,0x29,0x43,0x40, 0x0f,0x29,0x4b,0x50, 0xc3
    };
    memcpy(arena, bytes, sizeof bytes);
    u64 rip = sample = (u64)arena;
    const u32 *w = jit_block(rip);
    if (!w) return 1;
    u32 words = jit_hot_words, ld = 0, full = 0, st = 0;
    for (u32 k = 0; k < words; k++) {
        ld += w[k] == 0xd50339bf;
        full += w[k] == 0xd5033bbf;
        st += w[k] == 0xd5033abf;
    }
    bool on = opt_on(OPT_CPU_MARK);
    printf("%u ARM, ISHLD %u ISH %u ISHST %u\n", words, ld, full, st);
    if (on && (ld != 1 || full != 1 || st || vg_opt_hits[OPT_CPU_MARK] != 4)) return 1;
    jit_drop(rip + 1024, 1);
    if (!jit_block(rip)) return 1;
    return on && (sample || jit_hot_words <= words || vg_opt_hits[OPT_CPU_MARK] != 4);
}
int main(int argc, char **argv) {
    double secs = argc > 1 ? atof(argv[1]) : 1; int wrong = 0; const char *mode = getenv("VG_TSO_MODE");
    decode_init();
    arena = mmap(NULL, 1 << 16, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    cells = mmap(NULL, SPAN * ROUNDS, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    out_all = calloc(4 * ROUNDS * 2, 8);
    if (arena == MAP_FAILED || cells == MAP_FAILED || !out_all || !jit_init()) die("không dựng được");
    enable_tso(); tso = true;
    if (argc > 1 && !strcmp(argv[1], "hot")) return hot_sample();
    if (argc > 1 && !strcmp(argv[1], "mark")) return mark_words();
    wrong += still_wrong() + odd_wrong();
    printf("cách giữ thứ tự: %s\n%-12s %10s %8s %8s  %s\n", mode ? mode : "mặc định", "bài", "lượt", "bị cấm", "lỏng", "số kiểu kết quả đã gặp");
    for (size_t q = 0; q < sizeof tests / sizeof *tests; q++) {
        const Test *t = &tests[q]; const u8 *code[4]; int reads[4]; u64 runs = 0, bad = 0, weak = 0; bool seen[729] = { 0 }; const int rounds = t->threads > 2 ? ROUNDS / 16 : ROUNDS;
        p = arena + 4096 * (q % 16) ; for (int k = 0; k < t->threads; k++) { code[k] = make(t, k, &reads[k]); while ((u64)p & 63) *p++ = 0x90; }
        jit_flush();
        struct timespec a, z; clock_gettime(CLOCK_MONOTONIC, &a);
        do {
            memset(cells, 0, SPAN * ROUNDS); atomic_store(&gate, 0);
            pthread_t th[4];
            for (int k = 0; k < t->threads; k++) {
                Cpu *c = &side[k].cpu; u64 keep = c->host_sp; memset(c, 0, sizeof *c); c->host_sp = keep; c->mxcsr = 0x1f80;
                c->rip = (u64)code[k]; c->r[RDI] = (u64)cells; c->r[RSI] = (u64)(out_all + k * ROUNDS * 2); c->r[R8] = (u64)rounds; c->r[R9] = (u64)&gate; c->r[R11] = (u64)t->threads; c->r[RSP] = (u64)arena + 65000;
                if (pthread_create(&th[k], NULL, worker, &side[k])) die("không mở được luồng");
            }
            for (int k = 0; k < t->threads; k++) pthread_join(th[k], NULL);
            for (int r = 0; r < rounds; r++) {
                u8 got[8]; int n = 0; bool f = t->forbid != NULL, l = t->weak != NULL; u32 key = 0;
                for (int k = 0; k < t->threads; k++) for (int j = 0; j < reads[k]; j++) got[n++] = (u8)out_all[(k * ROUNDS + r) * 2 + j];
                got[n++] = (u8)*(u64 *)(cells + SPAN * r); got[n++] = (u8)*(u64 *)(cells + SPAN * r + SPAN / 2);
                for (int k = 0; k < n; k++) { if (f && t->forbid[k] != '.' && t->forbid[k] - '0' != got[k]) f = false; if (l && t->weak[k] != '.' && t->weak[k] - '0' != got[k]) l = false; key = key * 3 + got[k]; }
                bad += f; weak += l; runs++; seen[key % 729] = true;
            }
            clock_gettime(CLOCK_MONOTONIC, &z);
        } while ((double)(z.tv_sec - a.tv_sec) + (double)(z.tv_nsec - a.tv_nsec) * 1e-9 < secs);
        int kinds = 0; for (int k = 0; k < 729; k++) kinds += seen[k];
        printf("%-12s %10llu %8llu %8llu  %d\n", t->name, (long long)runs, (long long)bad, (long long)weak, kinds);
        fflush(stdout);
        wrong += bad != 0;
    }
    printf("tso_thu: %d bài sai\n", wrong);
    return wrong != 0;
}
void enable_tso(void) { }
