// Bộ giải mã phim và tiếng, bộ tách tệp của Vigil. Không dính gì tới Windows: nt_mf.c và nt_quartz dùng chung.
#pragma once
#include "vg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- H.264 (mf_h264.c): 8 bit 4:2:0 hoặc đen trắng, ảnh nguyên khung ----
typedef struct H264 H264;
typedef struct {
    const u8 *pl[3]; int stride[2];              // pl[1], pl[2] luôn có, kể cả phim đen trắng
    int w, h;                                    // đã cắt theo SPS
    i64 pts; bool key, full;                     // full: dải 0..255
    int matrix, sar_w, sar_h;                    // matrix theo H.273: 1 là 709, 5 và 6 là 601, 2 là không ghi
} VidFrame;
H264 *h264_new(void);
void h264_free(H264 *h);
bool h264_config(H264 *h, const u8 *avcc, size_t n);      // khối avcC của MP4; đặt luôn cỡ độ dài NAL
void h264_send(H264 *h, const u8 *data, size_t n, i64 pts); // một ảnh; tự nhận Annex B nếu chưa có avcC
bool h264_get(H264 *h, VidFrame *f, bool drain);          // theo thứ tự chiếu; con trỏ sống tới lần gọi sau
void h264_reset(H264 *h);                                 // sau khi tua: bỏ hết ảnh đang giữ, giữ SPS và PPS
bool h264_info(const H264 *h, int *w, int *h_, double *fps); // từ SPS cuối
const char *h264_error(const H264 *h);                    // NULL, hoặc lý do không giải mã được (chữ cố định)

// ---- tiếng: ra số thực 32 bit xen kẽ ----
typedef struct Aac Aac;
Aac *aac_new(const u8 *asc, size_t n);                    // AudioSpecificConfig; NULL nếu không phải AAC-LC
Aac *aac_new_plain(int rate, int channels);
void aac_free(Aac *a); void aac_reset(Aac *a);
int aac_rate(const Aac *a); int aac_channels(const Aac *a);
int aac_decode(Aac *a, const u8 *d, size_t n, float *out); // 1024 khung, 0 nếu hỏng. out đủ 1024 * 8
typedef struct Mp3 Mp3;
Mp3 *mp3_new(void); void mp3_free(Mp3 *m); void mp3_reset(Mp3 *m);
typedef struct { int bytes, rate, ch, samples, layer, kbps; } Mp3Head;
bool mp3_head(const u8 *d, size_t n, Mp3Head *h);         // d phải có ít nhất 4 byte
int mp3_decode(Mp3 *m, const u8 *d, size_t n, float *out); // một khung có cả đầu; trả số khung mẫu. out đủ 1152 * 2
int ima_block(const u8 *d, size_t n, int ch, int per_block, float *out);   // IMA ADPCM của WAV (0x11)
int msadpcm_block(const u8 *d, size_t n, int ch, int per_block, const i16 *coef, int ncoef, float *out);

// ---- tách tệp (mf_demux.c) ----
typedef struct Src { i64 (*read)(struct Src *, u64 at, void *buf, u64 n); void (*close)(struct Src *); u64 size; void *p; int fd; } Src;
bool src_file(Src *s, const char *host);
void src_memory(Src *s, void *data, u64 n);               // nhận luôn vùng nhớ, free khi đóng
enum { TRK_VIDEO = 1, TRK_AUDIO = 2 };
#define CC4(a, b, c, d) ((u32)(a) | (u32)(b) << 8 | (u32)(c) << 16 | (u32)(d) << 24)
typedef struct { u64 off; u32 size; bool key; i64 dts, pts; i32 dur; } Unit; // thời gian: 100 ns
typedef struct {
    int kind; u32 codec;                                  // CC4: 'H264' 'AAC ' 'MP3 ' 'PCM ' 'FLT ' 'IMA ' 'MSAD' 'NV12' 'RGB ' hoặc mã gốc nếu không hiểu
    u8 *extra; u32 extra_n;                               // avcC, AudioSpecificConfig, hệ số MS ADPCM
    int w, h, rot; double fps; int rate, ch, bits, align, per_block; u32 bitrate;
    Unit *u; u32 n, cap;
    i64 dur;
} Track;
typedef struct { Src src; Track *trk; int ntrk; i64 dur; char kind[8]; } Media;
Media *media_open(Src *src, const char **why);            // nhận src; NULL và why nếu tệp lạ
void media_free(Media *m);
u32 track_find(const Track *t, i64 at, bool key);         // đơn vị chứa mốc at; key: lùi về ảnh nguyên gần nhất

// ---- một luồng đã giải mã (mf_demux.c) ----
typedef struct Dec Dec;
Dec *dec_open(Media *m, int track, const char **why);
void dec_free(Dec *d);
void dec_seek(Dec *d, i64 at);
bool dec_video(Dec *d, VidFrame *f, i64 *dur);            // false: hết phim
int dec_audio(Dec *d, const float **pcm, i64 *pts);       // số khung mẫu, 0: hết

// ---- màu (mf_yuv.c) ----
void yuv_bgra(const VidFrame *f, u8 *out, i64 pitch);     // pitch âm: ảnh lật
void yuv_nv12(const VidFrame *f, u8 *out, i64 pitch, int rows); // rows: số hàng Y của đệm đích
void yuv_yuy2(const VidFrame *f, u8 *out, i64 pitch);
void yuv_i420(const VidFrame *f, u8 *out, i64 pitch, int rows);

// Cửa cho bộ giải mã phần cứng (MediaCodec trên Android). Yếu: không ai cài thì dùng bộ viết tay.
// op 0: mở (in là avcC); 1: đưa một ảnh nén; 2: lấy một ảnh NV12 ra VidFrame; 3: tua; 4: đóng. *state là của bên cài.
__attribute__((weak)) bool vigil_hw_video(int op, void **state, const u8 *in, size_t n, i64 *pts, VidFrame *out);
