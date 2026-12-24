// Vigil Nhịp: phần lõi nhỏ của engine đồng bộ. C11, không phụ thuộc gì ngoài libc và libm.
//
// Ba mảnh, dùng riêng được:
//   sổ khung    một trang nhớ chung giữa tiến trình game và Prism, ghi mỗi khung đã chờ ai bao lâu
//   nhạc trưởng bật thử từng công tắc ngay trong lúc chơi, giữ lại cái làm khung ngắn đi, bỏ cái còn lại
//   nhịp trình  giãn đều lúc đưa ảnh lên màn hình
//
// Nguyên tắc: sổ ghi sai thì chỉ chậm, không bao giờ sai hình. Không quyết định nào về tính đúng dựa vào sổ.
#pragma once
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// ---- sổ khung ----
enum { NHIP_VERSION = 1, NHIP_FRAMES = 64 };
typedef enum {
    NHIP_BEGIN,       // mốc: luồng chính bắt đầu khung
    NHIP_GPU_WAIT,    // cộng dồn: luồng chính ngủ chờ GPU
    NHIP_PHASE_WAIT,  // cộng dồn: luồng chính chờ các luồng phụ
    NHIP_CPU_LAST,    // mốc: lần nộp GPU cuối của khung
    NHIP_GPU_BUSY,    // cộng dồn: GPU vẽ
    NHIP_GPU_STARVED, // cộng dồn: GPU trống vì CPU chưa nộp
    NHIP_GPU_BUBBLE,  // cộng dồn: GPU trống dù việc đã xếp hàng
    NHIP_END,         // mốc: khung lên màn hình
    NHIP_FIELDS
} nhip_field;

typedef struct {
    _Alignas(64) _Atomic uint64_t frame; // số khung + 1; 0 là ô trống hoặc đang được dọn
    _Atomic uint64_t v[NHIP_FIELDS];
} nhip_slot;

typedef struct {
    _Atomic uint32_t version; // ghi sau cùng, nên thấy số này là trang đã sẵn sàng
    uint32_t bytes;
    uint64_t hz; // tần số đồng hồ chung (CNTFRQ_EL0 trên ARM64)
    nhip_slot slot[NHIP_FRAMES];
} nhip_ledger;

nhip_ledger *nhip_create(void *shared, size_t bytes, uint64_t hz); // vùng nhớ phải toàn 0 và căn 64 byte
nhip_ledger *nhip_attach(void *shared, size_t bytes);              // NULL nếu chưa có sổ hoặc khác phiên bản
void nhip_open(nhip_ledger *l, uint64_t frame, uint64_t now);      // chỉ luồng chính của game gọi
void nhip_add(nhip_ledger *l, uint64_t frame, nhip_field f, uint64_t ticks);
void nhip_mark(nhip_ledger *l, uint64_t frame, nhip_field f, uint64_t now);
bool nhip_read(const nhip_ledger *l, uint64_t frame, uint64_t out[NHIP_FIELDS]); // false nếu ô đã bị khung khác dùng

// ---- nhạc trưởng ----
enum { NT_KNOBS = 16 };
typedef enum { NT_UNTRIED, NT_ON, NT_OFF, NT_HARMFUL } nt_verdict;
typedef struct {
    int block;       // số khung mỗi đoạn A hoặc B
    int settle;      // số khung bỏ đi sau mỗi lần đổi
    int min_rounds;  // chưa đủ chừng này vòng thì chưa kết luận
    int max_rounds;  // số vòng A B B A tối đa cho một công tắc
    double min_gain; // khung phải ngắn đi ít nhất chừng này, 0.01 là 1%
    double t_keep;   // độ chắc cần có trước khi giữ
    double guard;    // một đoạn B dài hơn A quá mức này thì tắt ngay
} nt_config;
typedef struct {
    nt_config cfg;
    int knobs, trying, part, frames, rounds;
    uint32_t on;                       // các công tắc đang được giữ
    double sum[4], mean[4], g1, g2;    // g1, g2: tổng và tổng bình phương mức lợi từng vòng
    int kept[4];
    int strikes, strikes_needed;       // số lần đoạn B vượt mức guard ở công tắc đang thử; đủ strikes_needed lần (nt_init đặt 1) mới kết là có hại
    nt_verdict verdict[NT_KNOBS];
    double gain[NT_KNOBS];             // mức khung ngắn đi đo được, 0.03 là 3%
} nt_conductor;

nt_config nt_defaults(void);
void nt_init(nt_conductor *c, int knobs, nt_config cfg);
uint32_t nt_frame(nt_conductor *c, double ms); // gọi khi xong mỗi khung, trả về các công tắc cho khung kế tiếp
bool nt_done(const nt_conductor *c);
void nt_retry(nt_conductor *c, int knob);      // đổi cảnh, đổi nhiệt độ: thử lại một công tắc

void nt_preset(nt_conductor *c, int knob, nt_verdict v, double gain); // kết quả nhớ từ lần chơi trước; gọi ngay sau nt_init

// ---- nhịp trình ----
typedef struct { double interval, last, cushion, max_hold; } nhip_pacer;
void nhip_pace_init(nhip_pacer *p, double interval_ms, double max_hold_ms);
double nhip_pace(nhip_pacer *p, double ready_ms); // ảnh vẽ xong lúc ready: trả về lúc nên đưa lên màn hình
