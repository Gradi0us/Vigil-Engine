// Nhịp khung: sổ khung, nhịp trình và nhạc trưởng của ../core/nhip.c nối vào engine, cùng việc xếp luồng của khung lên nhân lớn.
//
//   Sổ sai thì chỉ chậm, không bao giờ sai hình: không nơi nào được dựa vào các số ở đây để quyết định đúng sai.
//   Nhạc trưởng chỉ đụng công tắc đổi được giữa chừng mà người dùng chưa đặt tay. Mỗi công tắc được thử ở trạng thái NGƯỢC với mặc định,
//   nên nó vừa tìm ra lớp nên bật, vừa tìm ra lớp đang bật mà máy này lại lỗ.
#define _GNU_SOURCE
#include "toi_uu.h"
#include "bo_nho.h"
#include "../core/nhip.h"
#include <dirent.h>
#include <errno.h>
#include <math.h>
#include <stdarg.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

extern char vg_root[1024];
// Phép thử nhạc trưởng liên kết tệp này không kèm bo_nho.c
#pragma weak ram_frame
#pragma weak ram_slot
#pragma weak ram_watch
#pragma weak ram_pressure

// ---- đồng hồ chung ----
static u64 hz;
#ifdef VIGIL_TEST_CLOCK
extern u64 test_ticks; // tests/nhac_thu.c tự vặn đồng hồ
#endif
static inline u64 ticks(void) {
#if defined(VIGIL_TEST_CLOCK)
    return test_ticks;
#elif defined(__aarch64__)
    u64 v; __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v)); return v; // không isb: lệch vài chục ns không hại gì ở đây
#else
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec;
#endif
}
static u64 to_ticks(u64 ns) { return hz == 1000000000 ? ns : (u64)((u128)ns * hz / 1000000000); }
static i64 mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ll + t.tv_nsec; }
static double to_ms(u64 t) { return (double)t * 1000 / (double)hz; }

// ---- sổ khung ----
static _Alignas(64) u8 book[sizeof(nhip_ledger)];
static nhip_ledger *led;
static _Atomic u64 frame_no;            // khung đang mở
static _Atomic u64 submits, all_submits; // của khung đang mở, và của cả lần chạy
__attribute__((constructor)) static void book_open(void) {
#if defined(__aarch64__) && !defined(VIGIL_TEST_CLOCK)
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(hz));
#endif
    if (!hz) hz = 1000000000;
    led = nhip_create(book, sizeof book, hz);
}

// Thống kê cả lần chạy. Bảng đếm theo thang log, mỗi nấc rộng 2,2%, để có 1% thấp mà không phải giữ mọi khung
enum { BINS = 640, WARM = 30 };
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static u32 bins[BINS]; static double bin_ms[BINS];
static struct { u64 n, subs; double ms, sq, step, wait, busy; u64 busy_n; } sum;
static double last_ms, avg_ms, avg_wait, avg_busy; // trung bình trượt chừng 32 khung
static u64 last_at;

static void tally(double ms, double wait, double busy, u64 subs) {
    int b = (int)((log2(ms < .001 ? .001 : ms) + 10) * 32); b = b < 0 ? 0 : b >= BINS ? BINS - 1 : b;
    bins[b]++; bin_ms[b] += ms;
    sum.n++; sum.ms += ms; sum.sq += ms * ms; sum.wait += wait; sum.subs += subs; if (last_ms > 0) sum.step += fabs(ms - last_ms);
    if (busy > 0) { sum.busy += busy; sum.busy_n++; }
    const double k = sum.n < 32 ? 1.0 / (double)sum.n : 1.0 / 32, cap = sum.n > 8 && ms > 4 * avg_ms ? 4 * avg_ms : ms; // khung nạp cảnh không được kéo lệch trung bình
    avg_ms += k * (cap - avg_ms); avg_wait += k * (wait - avg_wait); avg_busy += k * (busy - avg_busy);
    last_ms = ms;
}

// ---- nhân lớn, nhân nhỏ ----
static cpu_set_t big_cpus; static bool have_big;
static long read_long(const char *path) { FILE *f = fopen(path, "re"); long v = -1; if (f) { if (fscanf(f, "%ld", &v) != 1) v = -1; fclose(f); } return v; }
static void cores_probe(void) {
    const char *base = getenv("VIGIL_CPU_DIR"); // để thử với bộ nhân giả
    if (!base) base = "/sys/devices/system/cpu";
    long cap[CPU_SETSIZE]; int n = 0; long lo = 0, hi = 0;
    for (; n < CPU_SETSIZE; n++) {
        char p[512];
        snprintf(p, sizeof p, "%s/cpu%d/cpu_capacity", base, n); cap[n] = read_long(p);
        if (cap[n] <= 0) { snprintf(p, sizeof p, "%s/cpu%d/cpufreq/cpuinfo_max_freq", base, n); cap[n] = read_long(p); }
        if (cap[n] <= 0) break; // máy ảo và phần lớn PC không khai: coi mọi nhân như nhau
        if (!lo || cap[n] < lo) lo = cap[n];
        if (cap[n] > hi) hi = cap[n];
    }
    CPU_ZERO(&big_cpus);
    if (n < 2 || lo * 10 > hi * 8) return; // chênh dưới 20% thì không có lớn nhỏ
    for (int i = 0; i < n; i++) if (cap[i] * 2 > lo + hi) CPU_SET(i, &big_cpus);
    have_big = CPU_COUNT(&big_cpus) > 0;
}
typedef struct { u32 size, policy; u64 flags; i32 nice; u32 prio; u64 runtime, deadline, period; u32 util_min, util_max; } SchedAttr;
enum { KEEP_ALL = 0x18, UTIL_MIN = 0x20 }; // SCHED_FLAG_KEEP_ALL, SCHED_FLAG_UTIL_CLAMP_MIN
#if defined(__ANDROID__)
static bool clamp_min(u32 v) { (void)v; return false; } // bộ lọc lời gọi nhân của Android có thể giết app vì sched_setattr: chỉ dùng xếp nhân
#else
static bool clamp_min(u32 v) { SchedAttr a = { .size = sizeof a, .flags = KEEP_ALL | UTIL_MIN, .util_min = v }; return syscall(SYS_sched_setattr, 0, &a, 0) == 0; }
#endif
typedef struct { cpu_set_t old; u8 way; } CoreHold;             // way 1: uclamp, 2: xếp nhân
static __thread CoreHold *hold; static __thread bool core_tried; // cpu_set_t 128 byte, nên cấp động
static _Atomic u32 core_threads;
// Luồng con thừa hưởng danh sách nhân của luồng sinh ra nó: không trả lại thì cả đàn luồng phụ bị nhốt chung với luồng nặng vào vài nhân lớn
void core_child(void) {
    if (!atomic_load(&core_threads)) return;
    cpu_set_t all; CPU_ZERO(&all); for (long i = 0, n = sysconf(_SC_NPROCESSORS_CONF); i < n && i < CPU_SETSIZE; i++) CPU_SET((size_t)i, &all);
    sched_setaffinity(0, sizeof all, &all); // nhân nào hệ thống không cho dùng thì cpuset tự bỏ ra
}
// Báo cho bộ xếp lịch rằng luồng này nặng (uclamp) là cách nhẹ tay nhất; máy không cho thì buộc hẳn vào cụm nhân lớn.
static void core_follow(void) {
    const bool want = opt_on(OPT_SYNC_CORE);
    if (want == core_tried) return;
    core_tried = want;
    if (!want) {
        if (hold && hold->way == 1) clamp_min(0);
        if (hold && hold->way == 2) sched_setaffinity(0, sizeof hold->old, &hold->old);
        if (hold && hold->way) atomic_fetch_sub(&core_threads, 1);
        if (hold) hold->way = 0;
        return;
    }
    static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, cores_probe);
    if (!have_big || (!hold && !(hold = calloc(1, sizeof *hold)))) return; // CoreHold sống theo luồng; mất 136 byte khi luồng chết, chỉ vài luồng có
    cpu_set_t want_set;
    if (sched_getaffinity(0, sizeof hold->old, &hold->old)) return;
    CPU_AND(&want_set, &hold->old, &big_cpus);
    if (clamp_min(700)) hold->way = 1;
    else if (CPU_COUNT(&want_set) && !sched_setaffinity(0, sizeof want_set, &want_set)) hold->way = 2;
    if (hold->way) { atomic_fetch_add(&core_threads, 1); opt_count(OPT_SYNC_CORE, 0); }
}

// ---- nhạc trưởng ----
static nt_conductor lead;
static int knob_of[NT_KNOBS], knob_n;
static bool lead_ready, lead_quiet;
static u32 lead_on; static u64 lead_seen; static double calm_ms; static u32 drift;
static char exe_path[1024], gpu_name[128] = "chua-ro", memo_path[1400], log_path[1400];
static const char LEAD_VERSION[] = "nhac-truong 1";

static u64 mix(u64 h, const void *p, size_t n) { for (const u8 *b = p; n--; b++) h = (h ^ *b) * 0x100000001b3ull; return h; }
static u64 exe_hash(void) { // đầu, đuôi và cỡ tệp là đủ phân biệt, khỏi đọc cả tệp vài trăm MB
    u64 h = 0xcbf29ce484222325ull; FILE *f = fopen(exe_path, "re"); u8 b[4096];
    if (!f) return mix(h, exe_path, strlen(exe_path));
    size_t n; int k = 0;
    while (k++ < 64 && (n = fread(b, 1, sizeof b, f))) h = mix(h, b, n);
    if (!fseek(f, 0, SEEK_END)) { long size = ftell(f); h = mix(h, &size, sizeof size); if (size > (long)sizeof b && !fseek(f, -(long)sizeof b, SEEK_END) && (n = fread(b, 1, sizeof b, f))) h = mix(h, b, n); }
    fclose(f);
    return h;
}
static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...) {
    char s[512]; va_list v; va_start(v, fmt); vsnprintf(s, sizeof s, fmt, v); va_end(v);
    FILE *f = *log_path ? fopen(log_path, "ae") : NULL;
    if (f) { char t[32]; time_t now = time(NULL); struct tm m; localtime_r(&now, &m); strftime(t, sizeof t, "%Y-%m-%d %H:%M:%S", &m); fprintf(f, "%s  %s\n", t, s); fclose(f); }
    if (!lead_quiet) fprintf(stderr, "vigil: nhạc trưởng: %s\n", s);
}
static const char *const word[] = { "chua", "dao", "giu", "hai" }; // đảo: trạng thái ngược mặc định tốt hơn. giữ: để nguyên mặc định. hại: đảo thì chậm hẳn
static const char *knob_name(int i) { const char *n; opt_info(knob_of[i], &n, NULL, NULL); return n; }
static bool knob_def(int i) { bool d; opt_info(knob_of[i], NULL, &d, NULL); return d; }

static void memo_save(void) {
    if (!*memo_path) return;
    char tmp[1420]; snprintf(tmp, sizeof tmp, "%s.moi", memo_path);
    FILE *f = fopen(tmp, "we"); if (!f) return;
    fprintf(f, "%s\n# %s\n# GPU %s\n", LEAD_VERSION, exe_path, gpu_name);
    for (int i = 0; i < knob_n; i++) if (lead.verdict[i] != NT_UNTRIED) fprintf(f, "%s %s %.4f %lld\n", knob_name(i), word[lead.verdict[i]], lead.gain[i], (long long)time(NULL));
    if (fclose(f) || rename(tmp, memo_path)) unlink(tmp);
}
static int memo_load(void) {
    FILE *f = fopen(memo_path, "re"); char s[1200], name[64], w[16]; double g; long long at; int got = 0;
    if (!f) return 0;
    if (fgets(s, sizeof s, f) && !strncmp(s, LEAD_VERSION, sizeof LEAD_VERSION - 1))
        while (fgets(s, sizeof s, f)) {
            if (*s == '#' || sscanf(s, "%63s %15s %lf %lld", name, w, &g, &at) != 4 || !isfinite(g)) continue;
            if (time(NULL) - at > 30 * 86400ll) continue; // driver và bản engine đã đổi: hỏi lại
            for (int i = 0; i < knob_n; i++) if (!strcmp(knob_name(i), name)) for (int v = NT_ON; v <= NT_HARMFUL; v++) if (!strcmp(word[v], w)) { nt_preset(&lead, i, v, g); got++; }
        }
    fclose(f);
    return got;
}
static void lead_apply(u32 on) {
    for (int i = 0; i < knob_n; i++) if ((on ^ lead_on) >> i & 1) atomic_store_explicit(&vg_opt[knob_of[i]], (u8)(knob_def(i) ^ (on >> i & 1)), memory_order_relaxed);
    lead_on = on;
}
static void lead_begin(void) {
    lead_ready = true;
    // Nhịp trình không làm khung ngắn đi, dựng pipeline nền và đọc trước tệp chỉ tác động lúc nạp cảnh: phép đo A B B A không thấy được, nên không đưa vào.
    static const int never[] = { OPT_SYNC_PACE, OPT_GPU_ASYNC, OPT_IO_AHEAD };
    for (int pass = 0; pass < 2; pass++) // lớp đang tắt được thử trước: đó là chỗ còn có thể được thêm
        for (int k = 0; k < OPT_COUNT && knob_n < NT_KNOBS; k++) {
            bool def, live, skip = false; opt_info(k, NULL, &def, &live);
            for (size_t i = 0; i < sizeof never / sizeof *never; i++) skip |= never[i] == k;
            if (!live || skip || opt_pinned(k) || def != pass) continue;
            if (def && !atomic_load(&vg_opt_hits[k])) continue; // đang bật mà chương trình này không dùng tới: thử chỉ tốn thời gian
            knob_of[knob_n++] = k;
        }
    lead_quiet = !getenv("VIGIL_LEAD_LOG");
    nt_config cfg = nt_defaults();
    nt_init(&lead, knob_n, cfg);
    lead.strikes_needed = 2; // máy thật có lúc bận việc khác
    if (*exe_path && *vg_root) {
        char dir[1100]; snprintf(dir, sizeof dir, "%s/ProgramData", vg_root); mkdir(dir, 0755);
        snprintf(dir, sizeof dir, "%s/ProgramData/Vigil", vg_root); mkdir(dir, 0755);
        snprintf(dir, sizeof dir, "%s/ProgramData/Vigil/nhip", vg_root); mkdir(dir, 0755);
        snprintf(memo_path, sizeof memo_path, "%s/%016llx.txt", dir, (unsigned long long)mix(exe_hash(), gpu_name, strlen(gpu_name)));
        snprintf(log_path, sizeof log_path, "%s/nhat-ky.txt", dir);
        struct stat st; if (!stat(log_path, &st) && st.st_size > 1 << 20) { char old[1420]; snprintf(old, sizeof old, "%s.cu", log_path); rename(log_path, old); }
    }
    const int known = memo_load();
    say("%s trên %s: %d công tắc, %d đã biết từ lần trước", exe_path, gpu_name, knob_n, known);
    for (int i = 0; i < knob_n; i++) if (lead.verdict[i] == NT_ON) say("%s: %s ngay (lần trước đo được khung ngắn đi %.1f%%)", knob_name(i), knob_def(i) ? "tắt" : "bật", 100 * lead.gain[i]);
    lead_on = 0; lead_apply(lead.on);
}
static void lead_frame(double ms) {
    if (!lead_ready) { if (++lead_seen < 120) return; lead_begin(); } // chờ qua màn hình nạp và chờ biết lớp nào đang được dùng
    if (!knob_n || ms > 250) return; // khung nạp cảnh
    opt_count(OPT_SYNC_LEAD, 0);
    const int was = lead.trying;
    const u32 on = nt_frame(&lead, ms);
    if (was >= 0 && lead.verdict[was] != NT_UNTRIED) {
        const nt_verdict v = lead.verdict[was]; const char *now = knob_def(was) ? "tắt" : "bật", *stay = knob_def(was) ? "bật" : "tắt";
        if (v == NT_ON) say("%s: từ nay %s, khung ngắn đi %.1f%%", knob_name(was), now, 100 * lead.gain[was]);
        else if (v == NT_HARMFUL) say("%s: giữ %s, vì %s thì khung dài thêm %.0f%%", knob_name(was), stay, now, -100 * lead.gain[was]);
        else say("%s: giữ %s, %s chỉ đổi khung %+.1f%%", knob_name(was), stay, now, -100 * lead.gain[was]);
        memo_save();
        if (nt_done(&lead)) say("đã thử xong %d công tắc", knob_n);
        calm_ms = 0; drift = 0;
    }
    lead_apply(on);
    if (nt_done(&lead)) { // cảnh hay nhiệt độ đổi hẳn trong một thời gian dài thì kết luận cũ có thể không còn đúng
        if (calm_ms <= 0) calm_ms = avg_ms;
        drift = avg_ms > calm_ms * 1.6 || avg_ms < calm_ms / 1.6 ? drift + 1 : 0;
        if (drift > 1800) {
            say("khung đổi từ %.1f sang %.1f ms trong thời gian dài: thử lại", calm_ms, avg_ms);
            for (int i = 0; i < knob_n; i++) if (lead.verdict[i] != NT_HARMFUL) nt_retry(&lead, i);
            lead_apply(lead.on); drift = 0; calm_ms = 0;
        }
    }
}

// ---- khe trống của khung, cho luồng dọn RAM (mem.khe) ----
// Lần chờ dài nhất của mỗi khung nằm ở đâu so với lúc trình khung trước: lấy trung bình trượt của chỗ bắt đầu, độ dài và độ lệch rồi báo trước cho khung sau.
static _Atomic i64 shown_at, wait_off, wait_len;      // của khung đang mở
static double off_avg, off_dev, len_avg, len_dev;     // ns, giữ mu
static void slot_learn(i64 now) {
    const double off = (double)atomic_load(&wait_off), len = (double)atomic_exchange(&wait_len, 0), k = 1.0 / 8;
    if (len > 0) { off_dev += k * (fabs(off - off_avg) - off_dev); off_avg += k * (off - off_avg); }
    len_dev += k * (fabs(len - len_avg) - len_dev); len_avg += k * (len - len_avg);
    atomic_store(&shown_at, now); if (!ram_frame || !ram_slot) return;
    ram_frame(now);
    const double from = off_avg + off_dev, to = off_avg + len_avg - len_dev; // chỉ nhận phần gần như chắc chắn
    if (len_avg > 300e3 && to - from > 200e3) ram_slot(now + (i64)from, now + (i64)to); else ram_slot(0, 0);
}
static void slot_wait(i64 ns) { // vừa chờ xong ns
    if (ns <= atomic_load(&wait_len)) return;
    const i64 off = mono() - ns - atomic_load(&shown_at);
    atomic_store(&wait_off, off > 0 ? off : 0); atomic_store(&wait_len, ns);
}
static _Atomic bool tight;                            // máy sắp thiếu RAM: không giữ thêm khung đệm
static void pressure_changed(int level) { if (level >= 2) atomic_store(&tight, true); else if (!level) atomic_store(&tight, false); } // mở lại khi đã hết hẳn, không nhấp nháy ở mức 1

// ---- nơi trình khung gọi ----
void frame_session(const char *exe) { if (exe) snprintf(exe_path, sizeof exe_path, "%s", exe); }
void frame_gpu_name(const char *name) { if (name && *name) { pthread_mutex_lock(&mu); snprintf(gpu_name, sizeof gpu_name, "%s", name); for (char *s = gpu_name; *s; s++) if (*s == '\n') *s = ' '; pthread_mutex_unlock(&mu); } }
void frame_present(void) {
    if (!led) return;
    core_follow();
    const u64 now = ticks();
    pthread_mutex_lock(&mu);
    const u64 f = atomic_load_explicit(&frame_no, memory_order_relaxed), subs = atomic_exchange_explicit(&submits, 0, memory_order_relaxed);
    u64 v[NHIP_FIELDS];
    nhip_mark(led, f, NHIP_END, now);
    if (last_at && nhip_read(led, f, v)) {
        const double ms = to_ms(now - last_at);
        tally(ms, to_ms(v[NHIP_GPU_WAIT]), to_ms(v[NHIP_GPU_BUSY]), subs);
        if (opt_on(OPT_SYNC_LEAD)) lead_frame(ms);
    }
    last_at = now;
    nhip_open(led, f + 1, now);
    slot_learn(mono());
    atomic_store_explicit(&frame_no, f + 1, memory_order_release);
    pthread_mutex_unlock(&mu);
}
void frame_wait_gpu(u64 ns) { slot_wait((i64)ns); if (led) nhip_add(led, atomic_load_explicit(&frame_no, memory_order_relaxed), NHIP_GPU_WAIT, to_ticks(ns)); }
void frame_gpu_busy(u64 ns) { if (led) nhip_add(led, atomic_load_explicit(&frame_no, memory_order_relaxed), NHIP_GPU_BUSY, to_ticks(ns)); }
void frame_submit(void) {
    core_follow();
    atomic_fetch_add_explicit(&submits, 1, memory_order_relaxed); atomic_fetch_add_explicit(&all_submits, 1, memory_order_relaxed);
    if (led) nhip_mark(led, atomic_load_explicit(&frame_no, memory_order_relaxed), NHIP_CPU_LAST, ticks());
}

// Khung đệm thêm chỉ có ích khi CPU và GPU thay nhau chờ. GPU là chỗ nghẽn (CPU ngủ chờ GPU gần hết khung) hoặc khung đã dài
// thì khung thêm chỉ nằm xếp hàng và làm điều khiển trễ đi, nên tự hạ.
int frame_depth(int wanted) {
    static bool given; static u64 since; static _Atomic bool asked;
    if (!opt_on(OPT_SYNC_BUFFER)) return wanted;
    if (ram_watch && !atomic_exchange_explicit(&asked, true, memory_order_relaxed)) ram_watch(pressure_changed);
    if (atomic_load_explicit(&tight, memory_order_relaxed) || (ram_pressure && ram_pressure() >= 2)) return wanted; // khung thêm là thêm một bộ ảnh và khối upload đang bay
    pthread_mutex_lock(&mu);
    if (sum.n >= WARM && sum.n >= since) {
        const double share = avg_ms > 0 ? avg_wait / avg_ms : 0, late = (wanted + 1) * avg_ms;
        const bool was = given;
        if (late > 100 || share > .45) given = false; else if (late < 85 && share < .30) given = true;
        since = sum.n + (was != given ? 120 : 30); // vừa đổi thì chờ số đo ổn lại
        if (given) opt_count(OPT_SYNC_BUFFER, 0);
    }
    const int d = wanted + given;
    pthread_mutex_unlock(&mu);
    return d;
}

// Khung nào vẽ xong sớm hơn nhịp chung thì giữ lại một chút, để hai lần trình cách nhau đều. Đủ tốc độ màn hình thì màn hình tự giữ nhịp, không xen vào.
i64 frame_next_time(i64 now, i64 period) {
    static nhip_pacer p; static i64 base; static u64 seen;
    if (period <= 0 || !opt_on(OPT_SYNC_PACE)) return now;
    pthread_mutex_lock(&mu);
    i64 at = now;
    const double per = (double)period * 1e-6;
    if (sum.n < WARM || avg_ms < per * 1.1 || avg_ms > 200) base = 0; // chưa biết nhịp, đủ nhịp, hoặc chậm tới mức giữ thêm chỉ hại
    else {
        const double most = avg_ms * .3 < per ? avg_ms * .3 : per; // không bao giờ quá 30% một khung, cũng không quá một nhịp màn hình
        if (!base || sum.n > seen + 8 || now - base > 3600000000000ll) { base = now; nhip_pace_init(&p, avg_ms, most); p.cushion = most * .35; }
        p.max_hold = most;
        at = base + (i64)(nhip_pace(&p, (double)(now - base) * 1e-6) * 1e6);
        if (at < now) at = now;
        if (at > now) opt_count(OPT_SYNC_PACE, (u64)(at - now) / 1000);
    }
    seen = sum.n;
    pthread_mutex_unlock(&mu);
    if (ram_slot && at - now > 200000) ram_slot(now, at); // nơi gọi sẽ ngủ tới at: khe chắc chắn
    return at;
}

void frame_report(FILE *f) {
    opt_unit(OPT_SYNC_PACE, "µs giữ khung");
    pthread_mutex_lock(&mu);
    if (sum.n) {
        double n = (double)sum.n, worst = 0, ms = 0; u64 left = sum.n / 100 ? sum.n / 100 : 1, k = left;
        for (int b = BINS; b-- && left;) if (bins[b]) { u64 t = bins[b] < left ? bins[b] : left; worst += bin_ms[b] / bins[b] * (double)t; left -= t; }
        ms = sum.ms / n;
        fprintf(f, "khung: %llu khung, %.1f FPS trung bình, %.1f FPS ở 1%% thấp, khung %.2f ms, hai khung liền nhau lệch %.2f ms\n", (unsigned long long)sum.n, 1000 / ms, 1000 * (double)k / worst, ms, sum.step / n);
        fprintf(f, "chờ nhau mỗi khung: CPU chờ GPU %.2f ms", sum.wait / n);
        if (sum.busy_n) { const double busy = sum.busy / (double)sum.busy_n; fprintf(f, ", GPU bận %.2f ms, GPU chờ CPU %.2f ms", busy, ms > busy ? ms - busy : 0); } else fprintf(f, ", GPU bận: không đo được");
        fprintf(f, "; nộp lệnh %.1f lần mỗi khung\n", (double)atomic_load(&all_submits) / (n + 1));
    }
    pthread_mutex_unlock(&mu);
}
