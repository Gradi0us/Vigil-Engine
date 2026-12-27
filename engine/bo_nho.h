// Sổ RAM của Vigil: mọi phần giữ bộ nhớ lớn khai vào đây, để biết RAM đi đâu và dọn đúng chỗ khi máy sắp thiếu.
// Luật: dọn chỉ được bỏ thứ dựng lại được hoặc thứ Windows cho phép bỏ. Không bao giờ mất dữ liệu của chương trình, không giảm chất lượng hình.
#pragma once
#include "vg.h"
#include <stdio.h>
#include <stdatomic.h>

enum { LOG_IMG, LOG_BUF, LOG_UP, LOG_RT, LOG_FREE, LOG_PENDING, LOG_BC, LOG_CMD, LOG_PIPE,
       LOG_ODIA, LOG_HEAP, LOG_CODE, LOG_FILE, LOG_SHADER, LOG_POOLS, LOG_PIPES, LOG_COUNT };
extern _Atomic bool ram_stats, ram_driver;
void ram_log_add(int key, i64 delta);
static inline void ram_note(int key, i64 delta) {
    if (__builtin_expect(atomic_load_explicit(&ram_stats, memory_order_relaxed), 0)) ram_log_add(key, delta);
}
void ram_stats_start(void);
void ram_line(FILE *out);
void ram_detail(FILE *out);
void timing_wait(u64 ns);
void timing_present(void);
void timing_read(double out[4]);
void timing_gpu(u64 ns);
typedef struct { u64 start, end; } GpuSpan;
u64 timing_union(GpuSpan *spans, int n);

enum { RAM_GAME, RAM_HEAP, RAM_STACK, RAM_IMAGE, RAM_FILE, RAM_CODE, RAM_TEXTURE, RAM_BUFFER, RAM_UPLOAD, RAM_SHADER, RAM_MEDIA, RAM_OTHER, RAM_KINDS };
void ram_add(int kind, i64 bytes);                // cộng, trừ số byte đang giữ. Rẻ, gọi được từ nhiều luồng
u64 ram_held(int kind);
// Mức áp lực: 0 thoải mái, 1 bắt đầu ít, 2 sắp thiếu, 3 rất thiếu
int ram_pressure(void);
void ram_pressure_hint(int level);                // app Android gọi từ onTrimMemory. Có hiệu lực 30 giây
// Hàm dọn: trả số byte đã trả lại. Gọi trên luồng nền của bo_nho.c, từ rẻ tới đắt (cost nhỏ gọi trước), dừng khi đủ.
// fn NULL: gỡ hàm đã đăng ký với who này, và chờ lượt đang chạy xong; đừng giữ khóa mà hàm dọn cần khi gỡ.
typedef u64 (*RamTrim)(int level, void *who);
void ram_trimmer(const char *name, int cost, RamTrim fn, void *who);
void ram_report(FILE *f);                         // in cùng opt_report: từng loại giữ bao nhiêu, RAM thật, swap, lỗi trang lớn mỗi giây

typedef struct { u64 total, avail, swap_total, swap_free, rss, swap, anon, file, minflt, majflt; } RamInfo; // byte, trừ hai số lỗi trang
typedef struct {
    _Atomic u64 used, cached, mapped, hits, misses, reads, writes, backs, limit, quota, fresh, rewrite, hot;
    _Atomic u64 waste[3];
    _Atomic u64 probe[6], probe_skip, revisit[3], repeat_fast, deferred, ahead_sent, ahead_hit, ahead_miss;
    _Atomic bool exhausted;
} RamPageStats;
extern RamPageStats ram_pages;
typedef struct {
    _Atomic u64 target, from_ram, from_swap, gpu_ns, moved, loss;
    _Atomic int disk_tid, reason, blocked;
    _Atomic bool busy, quiet;
} RamWave;
extern RamWave ram_wave;
void ram_program(const char *root, u64 key);
u64 ram_limit(void);
u64 ram_cpu(const RamInfo *s);
u64 ram_gpu(void);
u64 ram_gpu_budget(u64 budget);
u64 ram_page_size(void);
u64 ram_cache_size(const RamInfo *s, int pressure);
bool ram_rendering(void);
bool ram_gap(void);
void ram_info(RamInfo *o);                        // đọc /proc ngay lúc gọi. Trong cgroup có giới hạn thì total và avail theo giới hạn đó
int ram_guard(u64 need);
u64 ram_room(const RamInfo *s);
void ram_guest(RamInfo *o);                       // mem.maygame: đổi total, avail và swap thành con số nên báo cho chương trình
void ram_start(void);                             // bật luồng nền nếu chưa có. Tự bật khi các loại cộng lại quá 64 MB
void ram_watch(void (*fn)(int level));            // gọi trên luồng nền mỗi khi mức đổi
void ram_tidy(u64 (*fn)(int level));              // gọi chừng 2 giây một lần dù máy đang thoải mái, khi mem.tra bật: trả thứ chương trình đã bỏ
u64 ram_present(u64 at, u64 size);                // số byte đang nằm trong RAM thật của khoảng này
u64 ram_used(u64 at, u64 size);                   // như trên, kể cả phần đang ở swap
void ram_cool(u64 at, u64 size);                  // chương trình nói khoảng này chưa cần: để máy lấy lại trước. Dữ liệu còn nguyên

// ---- mem.khe: việc dọn chỉ chạy trong khe trống của khung ----
// Khe là lúc luồng trình khung đang ngủ chờ (nhịp trình, vsync, fence) hoặc mọi luồng của game đều đang ngủ. Không có khung nào thì mọi thứ chạy tự do như cũ.
bool ram_yield(void);                             // hàm dọn gọi giữa hai miếng (mỗi miếng dưới 100 µs), lúc KHÔNG giữ khóa mà luồng game cần. Hết khe thì ngủ tới khe sau; luôn trả true. Gọi ngoài luồng dọn thì về ngay
void ram_free(void *p, u64 n);                    // munmap từng miếng: bỏ trang trước, nên khóa ghi của bản đồ bộ nhớ chỉ bị giữ rất ngắn
void ram_hurry(int d);                            // +1 trước khi chờ một khóa mà luồng dọn có thể đang giữ, -1 khi đã có: luồng dọn khỏi ngủ chờ khe
void ram_slot(i64 from, i64 to);                  // dieu_phoi.c: khoảng (ns, CLOCK_MONOTONIC) mà luồng trình khung sẽ rảnh
void ram_frame(i64 now);                          // dieu_phoi.c: vừa trình một khung
void ram_idle(bool on);                           // tùy chọn: ngay trước và ngay sau khi luồng trình khung ngủ chờ GPU hay vsync
void ram_all_idle(bool on);                       // nt_thread.c: không còn luồng nào của chương trình đang chạy, và khi có luồng dậy
u64 ram_cap(u64 usual);                           // trần của một cache dựng lại được, theo mức áp lực: 0 nguyên, 1 còn 3/4, 2 còn 1/2, 3 còn 1/4
void ram_huge(void *p, u64 n);                    // mem.tranglon: xin trang 64 KB (mTHP) hay 2 MB cho vùng sẽ dùng gần hết
void ram_burst(void);                             // vừa đổi cảnh hay sắp đọc dồn dập: xem ngay nhóm trang nào đang bị kéo về và kéo nốt cả nhóm

// Chỉ thu hồi vùng có thể dựng lại. Hàm dọn tồn tại suốt phiên.
enum { Z_VK, Z_UPLOAD, Z_DESC, Z_SLICE, Z_HEAP, Z_GLYPH, Z_PAGE, Z_BC, Z_CODE, Z_SOUND, Z_VIDEO, Z_UNIT, Z_COUNT };
typedef void (*RamShrink)(int pressure);
typedef struct {
    const char *name;
    u64 floor, ceiling, divisor;
    _Atomic u64 held, used, peak, activity;
    _Atomic(RamShrink) shrink;
} RamZone;
extern RamZone ram_zones[Z_COUNT];
u64 ram_max(int id);
u64 ram_grow(int id, u64 need, u64 step);
bool ram_take(int id, u64 bytes);
void ram_give(int id, u64 bytes);
void ram_sample(int id, u64 held, u64 used);
static inline void ram_touch(int id) {
    atomic_fetch_add_explicit(&ram_zones[id].activity, 1, memory_order_relaxed);
}
