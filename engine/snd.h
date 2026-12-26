// Lớp tiếng chung. Phần khai trong nt_ext.h (snd_open, snd_start...) là đủ cho một nguồn phát đơn giản;
// tệp này thêm những gì nt_snd.c, winmm và app Android cần.
//
// Luật của luồng trộn: hàm SndFill chạy trên luồng trộn, có khi là luồng tiếng thời gian thực của Android.
// Trong đó không gọi mã Windows, không chờ khoá lâu, không cấp bộ nhớ, không ghi nhật ký.
// Việc phải gọi mã Windows (callback của XAudio2, waveOut) chạy trên luồng tạo bằng thread_start_host.
#pragma once
#include "nt_ext.h"

enum { SND_RATE = 48000, SND_BLOCK = 480, SND_MAX_CH = 8 };

// Giữ khoảng ghi trong nửa vòng, tối đa 60 ms kể cả khi loa Bluetooth trễ hơn.
static inline u64 snd_write_lead(u64 frames, u32 freq, u64 lag) {
    u64 lead = lag + freq / 100 + 1, cap = (u64)freq * 60 / 1000;
    if (!cap) cap = 1;
    if (lead > cap) lead = cap;
    return lead > frames / 2 ? frames / 2 : lead;
}

// ---- nguồn phát ----
void snd_rate(SndVoice *v, double rate);           // đổi tần số nguồn ngay cả khi đang phát
void snd_count_underruns(SndVoice *v, bool on);    // tắt cho nguồn mà hết dữ liệu là chuyện bình thường
double snd_pos(SndVoice *v);                       // số khung nguồn đã ra tới loa. Không bao giờ lùi
u64 snd_taken(SndVoice *v);                        // số khung nguồn luồng trộn đã lấy đi
u64 snd_underruns(SndVoice *v);                    // NULL: tổng của mọi nguồn
u64 snd_now(void);                                 // CLOCK_MONOTONIC, nano giây

// ---- đầu ra ----
void snd_master(float gain);                       // âm lượng của cả engine
float snd_peak(void);                              // đỉnh của khối vừa trộn, 0..1
bool snd_loop_open(void); u64 snd_loop_now(void); void snd_loop_read(u64 *at, float *out, int n); // thu lại tiếng đang phát: hai kênh, 48 kHz. Đọc chỉ trong hàm SndFill
void snd_background(bool on);                      // app ra nền: im loa nhưng các nguồn vẫn được lấy đúng nhịp, để luồng tiếng của game không kẹt
typedef struct { const char *backend; u64 blocks, underruns, late, restarts; int latency, voices; } SndStats;
void snd_stats(SndStats *s);

// ---- đổi tần số, dùng riêng được ----
typedef struct SndKernel SndKernel;
typedef struct {
    int ch, have;                                  // have: số khung đang nằm trong đệm
    double pos;                                    // khung nguồn ứng với mẫu ra kế tiếp
    _Atomic double step;                           // khung nguồn mỗi mẫu ra
    SndKernel *_Atomic kernel;
    float *buf, *tmp;                              // buf: từng kênh nằm riêng
} SndRs;
typedef void (*SndPull)(void *who, float *out, int frames); // phải đủ số khung; hết dữ liệu thì tự điền 0
bool snd_rs_init(SndRs *r, int ch);
void snd_rs_free(SndRs *r);
void snd_rs_step(SndRs *r, double step);           // có thể dựng bộ lọc mới (chậm), nên không gọi trong luồng trộn
void snd_rs_read(SndRs *r, float *out, int frames, SndPull pull, void *who); // out xen kẽ kênh
void snd_rs_push(SndRs *r, const float *in, int frames); // nạp trước, thay cho pull. Mỗi lần không quá 2000 khung
double snd_rs_ahead(const SndRs *r);               // số khung nguồn đã lấy vào mà chưa ra

// ---- định dạng và giải mã ----
typedef struct { u16 tag, ch, bits, align, block; u32 rate, mask; int ncoef; const u8 *coef; } SndFormat; // tag: 1 PCM, 2 MS ADPCM, 3 số thực, khác: không hiểu
bool snd_format(SndFormat *f, const void *waveformatex);   // false: không phát được. coef trỏ vào chính WAVEFORMATEX
void snd_decode(const SndFormat *f, const void *in, float *out, int frames); // PCM, số thực
int snd_adpcm(const SndFormat *f, const u8 *in, u32 bytes, float *out);       // một khối MS ADPCM, trả số khung
void snd_downmix(int ch, float m[2][SND_MAX_CH]);  // hệ số trộn ch kênh xuống hai kênh

// ---- phát từng khối, cho waveOut và PlaySound (nt_snd.c) ----
typedef struct SndWave SndWave;
typedef void (*SndWaveDone)(void *who, void *tag);  // chạy trên luồng của engine, gọi mã Windows được. tag là của snd_wave_write
u32 snd_wave_open(SndWave **out, const void *waveformatex, SndWaveDone done, void *who); // trả mã MMSYSERR: 0, 7 hết bộ nhớ, 32 định dạng lạ
u32 snd_wave_write(SndWave *w, const void *data, u32 bytes, u32 plays, void *tag);       // chép dữ liệu ngay. plays: phát mấy lần, ~0 là mãi mãi
void snd_wave_pause(SndWave *w, bool on);
void snd_wave_reset(SndWave *w);                    // bỏ mọi khối; về khi các khối đã được trả qua done
void snd_wave_break(SndWave *w);                    // thôi lặp khối đang phát
void snd_wave_volume(SndWave *w, u32 lr);           // 16 bit thấp là trái, 16 bit cao là phải
void snd_wave_speed(SndWave *w, double ratio);
u64 snd_wave_bytes(SndWave *w);                     // số byte đã ra tới loa kể từ lần reset cuối
bool snd_wave_busy(SndWave *w);                     // còn khối chưa trả
void snd_wave_close(SndWave *w);                    // bỏ nốt khối còn lại rồi hủy
