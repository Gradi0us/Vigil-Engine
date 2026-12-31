// Chỗ nối trong nhóm Media Foundation: nt_mf.c (đối tượng cơ bản), nt_mf_ds.c (máy phát), nt_mf_engine.c (MediaEngine, MediaSession), nt_them_media2.c (hàm lẻ của mfplat, mf).
#pragma once
#include "nt_ext.h"
#include "mf_dec.h"

// ---- nt_mf.c: tạo đối tượng, đã có một lượt giữ ----
enum { MF_ATTR_SIZE = 128 };                                 // đối tượng có mặt IMFAttributes: để trống chừng này ở đầu rồi gọi mf_attr_embed. fn[1..32] được điền hộ, fn[0] là QueryInterface của người viết
void mf_attr_embed(void *at, const char *name, ApiFn *fn, int n, void (*destroy)(void *)); void mf_attr_copy(void *from, void *to);
void *mf_attrs(void); void *mf_type(void); void *mf_sample(void); void *mf_queue(void);
void *mf_event(u32 type, u32 status, const u8 *variant);     // variant: PROPVARIANT 24 byte hoặc NULL
u32 mf_event_put(void *queue, void *event);                  // nhận luôn lượt giữ của event
void *mf_buffer(u32 max, u32 align, int pitch, u32 rows, u32 sub, void *dev); // align: 2^n - 1. pitch khác 0: có IMF2DBuffer. dev: ID3D11Device, có thêm IMFDXGIBuffer
void *mf_result(void *obj, void *cb, void *state, u32 status);
u32 mf_job(void *result);                                    // gọi callback trên luồng việc; nhận luôn lượt giữ
u32 mf_post(void (*fn)(void *), void *who);                  // việc viết bằng C, cùng luồng với callback
bool mf_later(u32 ms, u64 handle, void *result, u64 *key);   // hẹn giờ hoặc chờ handle (0: không) rồi mf_job
bool mf_cancel(u64 key);
void *mf_device(void *manager);                              // ID3D11Device trong IMFDXGIDeviceManager, đã thêm lượt giữ
void *mf_handler(void *type);                                // IMFMediaTypeHandler
void *mf_activate(void);                                     // IMFActivate rỗng: tạo theo MFT_TRANSFORM_CLSID_Attribute
bool mf_url(const u16 *url, char *host, size_t cap);
u32 mf_file(int access, int mode, const char *host, void **out);
void mf_file_temp(void *bytes);
u32 mf_src_bytes(Src *s, void *bytestream);                  // đọc hết một IMFByteStream vào bộ nhớ
u32 mf_src_of(void *source, Src *s);                         // IMFMediaSource của ta: mở lại dữ liệu. E_NOTIMPL nếu là nguồn của chương trình
u32 mf_pitch(u32 sub, u32 w); u32 mf_size(u32 sub, u32 w, u32 h); bool mf_raw(u32 sub); // cỡ ảnh chưa nén
extern const Guid mf_mft_clsids[]; const char *mf_mft(int i, Guid *clsid, Guid *cat, u32 *major, const u32 **in, const u32 **out, const u16 **name);

// ---- nt_them_media2.c: đổi kiểu ----
u32 mf_wave_of(void *type, void **wfx, u32 *n);              // WAVEFORMATEX cấp bằng proc_alloc
u32 mf_vidfmt_of(void *type, void **fmt, u32 *n);            // MFVIDEOFORMAT, cũng vậy
u32 mf_repr(void *type, const Guid *what, void **out);       // AM_MEDIA_TYPE
u32 mf_repr_free(u8 *am);

// ---- nt_mf_engine.c: hàm xuất, ghép vào bảng của nt_them_media2.c ----
#define MFE_LIST(X) X("mf", MFCreateMediaSession) X("mf", MFCreateTopology) X("mf", MFCreateTopologyNode) X("mf", MFCreateTopoLoader) X("mf", MFGetTopoNodeCurrentType) X("mf", MFCreateVideoRendererActivate) X("mf", MFCreateAudioRendererActivate) X("mf", MFCreatePresentationClock) X("mf", MFGetService) X("mf", MFShutdownObject) X("mfplat", MFCreateSystemTimeSource)
#define MFE_DECL(dll, n) u64 mfe_##n(Cpu *c);
MFE_LIST(MFE_DECL)

// ---- nt_mf_ds.c: máy phát phim, một luồng, tiếng làm đồng hồ ----
typedef struct Player Player;
enum { P_STOP, P_PAUSE, P_RUN };
enum { NOTE_END, NOTE_FRAME, NOTE_SEEKED, NOTE_LOOPED };     // báo từ luồng phát, không giữ khoá nào
Player *mfp_open(Src *src, void (*note)(void *who, int what), void *who, bool keep); // keep: giữ khung mới nhất để mfp_frame lấy
void mfp_quit(Player *p);                                    // sau khi về không còn báo nữa
void mfp_state(Player *p, int st); void mfp_seek(Player *p, i64 at); i64 mfp_pos(Player *p);
void mfp_volume(Player *p, float left, float right); void mfp_loop(Player *p, bool on); void mfp_rate(Player *p, double rate);
void mfp_window(Player *p, u64 hwnd, const i32 *rect);       // rect: trái, trên, phải, dưới; NULL là đầy cửa sổ
typedef struct { int w, h, rate, ch; double fps; i64 dur; bool video, audio; } PlayInfo;
void mfp_info(Player *p, PlayInfo *o);
u64 mfp_frame_no(Player *p, i64 *pts);                       // số thứ tự khung đang giữ, 0 nếu chưa có
bool mfp_frame(Player *p, void (*fn)(void *who, const u32 *px, int w, int h), void *who); // gọi fn với khung BGRA mới nhất, đang giữ khoá

static inline u32 o_addref(void *o) { return o ? com_call(o, 1, 0, NULL) : 0; }
static inline u32 o_release(void *o) { return o ? com_call(o, 2, 0, NULL) : 0; }
static inline u32 o_query(void *o, const Guid *iid, void *out) { const u64 a[2] = { (u64)iid, (u64)out }; *(void **)out = NULL; return o ? com_call(o, 0, 2, a) : 0x80004003u; }
// IMFAttributes qua COM: dùng được cả với đối tượng của chương trình
static inline u32 o_get32(void *o, const Guid *k, u32 def) { u32 v = 0; const u64 a[2] = { (u64)k, (u64)&v }; return com_call(o, 7, 2, a) ? def : v; }
static inline bool o_get64(void *o, const Guid *k, u64 *v) { const u64 a[2] = { (u64)k, (u64)v }; return !com_call(o, 8, 2, a); }
static inline bool o_getg(void *o, const Guid *k, Guid *v) { const u64 a[2] = { (u64)k, (u64)v }; return !com_call(o, 10, 2, a); }
static inline void *o_getu(void *o, const Guid *k, const Guid *iid) { void *v = NULL; const u64 a[3] = { (u64)k, (u64)iid, (u64)&v }; return com_call(o, 17, 3, a) ? NULL : v; }
static inline void o_set32(void *o, const Guid *k, u32 v) { const u64 a[2] = { (u64)k, v }; com_call(o, 21, 2, a); }
static inline void o_set64(void *o, const Guid *k, u64 v) { const u64 a[2] = { (u64)k, v }; com_call(o, 22, 2, a); }
static inline void o_setg(void *o, const Guid *k, const Guid *v) { const u64 a[2] = { (u64)k, (u64)v }; com_call(o, 24, 2, a); }
static inline void o_setb(void *o, const Guid *k, const void *p, u32 n) { const u64 a[3] = { (u64)k, (u64)p, n }; com_call(o, 26, 3, a); }

// ---- nt_mf_mci.c: hàm mci* của winmm, ghép vào bảng của nt_xaudio.c ----
#define MCI_LIST(X) X(mciSendStringA) X(mciSendStringW) X(mciExecute) X(mciSendCommandA) X(mciSendCommandW) X(mciGetDeviceIDA) X(mciGetDeviceIDW) X(mciGetErrorStringA) X(mciGetErrorStringW) X(mciGetCreatorTask) X(mciGetYieldProc) X(mciSetYieldProc)
#define MCI_DECL(n) u64 mci_##n(Cpu *c);
MCI_LIST(MCI_DECL)
