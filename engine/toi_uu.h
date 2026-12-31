// Các lớp tối ưu riêng của Vigil. Mỗi lớp là một công tắc: bật tắt được, đếm được, đo được trước và sau.
// Luật: không lớp nào đổi hình hay đổi kết quả của chương trình; tắt hết thì engine chạy như bản không tối ưu; không lớp nào dành riêng cho một game hay một máy.
//
//   VIGIL_OPT="cpu.cache=0;gpu.merge=1"   đặt tay       VIGIL_OPT=tat   tắt hết       VIGIL_OPT=bat   bật hết
//   VIGIL_STATS=1 hoặc vigil-run --toi-uu  in bảng khi đóng chương trình
//   Tệp cấu hình (nếu có): $VIGIL_ROOT/ProgramData/Vigil/toi-uu.txt hoặc VIGIL_OPT_FILE, mỗi dòng một công tắc "tên=0" hay "tên=1", # là chú thích. VIGIL_OPT thắng tệp.
#pragma once
#include "vg.h"
#include "canh.h"
#include <stdio.h>
#include <stdlib.h>

enum { CS_BUCKETS = 16384, CS_PROBES = 8 };
typedef struct { _Atomic u64 key, calls, busy, nested; } CsSample;
extern CsSample *cs_samples;
extern bool lock_release, lock_trace;
extern _Atomic u32 lock_serial;
void lock_sites(FILE *f, u64 top) __attribute__((weak));
enum JitReason { JR_HASH, JR_COLLISION, JR_RACE, JR_BUILD, JR_RESTORE, JR_NOSPACE,
    JR_DROP, JR_EVICT, JR_FLUSH, JR_PROBE, JR_NOFILE, JR_NOKEY, JR_CORRUPT,
    JR_UNREADABLE, JR_CHANGED, JR_QUEUE, JR_VM, JR_DENY, JR_BEFORE, JR_AFTER, JR_REUSE, JR_EXTRA, JR_COUNT };
extern _Atomic u64 jit_reasons[JR_COUNT];
static inline void jit_note(enum JitReason reason) {
    if (cs_samples) atomic_fetch_add_explicit(&jit_reasons[reason], 1, memory_order_relaxed);
}
enum JitStage { JT_BUILD, JT_RESTORE, JT_CLEAR, JT_LINK, JT_COUNT };
extern _Atomic u64 jit_ticks[JT_COUNT], jit_freq, jit_frames;
void cs_sample(u64 addr, int field);
void opt_counters(FILE *f);
enum WaitReason { WR_SLEEP, WR_RACE, WR_WAKE, WR_EMPTY, WR_WOKEN, WR_CV, WR_ADDR, WR_YIELD, WR_PAUSE, WR_NAP, WR_SKIP, WR_COUNT };
extern _Atomic u64 wait_reasons[WR_COUNT];
static inline void wait_note(enum WaitReason reason, u64 n) {
    if (cs_samples) atomic_fetch_add_explicit(&wait_reasons[reason], n, memory_order_relaxed);
}


// X(mã, "tên", mặc định, đổi được giữa lúc chạy, "việc nó làm")
enum { IMAGE_NPU_DEFAULT = 0 };
#define IMAGE_SETTINGS(X) X(NET, "hinh.net", 3) \
    X(OPTICS, "hinh.optics", 5) \
    X(TILE, "hinh.tile", 100) \
    X(TACHCANH, "hinh.tachcanh", 1) \
    X(FLUID, "hinh.fluid", 2) \
    X(FLOW, "hinh.flow", 1) \
    X(NPU, "hinh.npu", 1)
enum {
#define X(id, name, maxval) IMAGE_##id,
    IMAGE_SETTINGS(X)
#undef X
    IMAGE_COUNT
};
extern _Atomic u8 image_level[IMAGE_COUNT];
bool image_set(const char *name, int level);

// Mỗi chuỗi khung giữ một bộ đếm riêng. Chỉ đề nghị cỡ cho lần Reset tới.
typedef struct {
    double ms[120], budget;
    int count, hot, cool, age, ratio, filter, ceiling;
    bool calibrated, dirty;
} OpticsAuto;
void optics_calibrate(OpticsAuto *a, int ceiling, int fps, bool busy,
                      double native_ms, int probe_ratio, double probe_ms);
void optics_frame(OpticsAuto *a, double gpu_ms, bool generated, bool compiled);

#define OPTS(X) \
    X(GPU_VET,     "gpu.vet",      0, 0, "ghi pass GPU khi mất thiết bị") \
    X(SYNC_MAN,    "nhip.man",     0, 0, "hẹn khung theo giờ hiển thị Vulkan") \
    X(WOW_BUFFER, "wow.buffer", 0, 0, "chỉ chép phần buffer Direct3D 10/11 đã đổi khi Unmap x86") \
    X(SYS_SERVICES, "he.dichvu",   0, 0, "AUTO_START") \
    X(CPU_SMC,     "cpu.tusua",    1, 0, "theo dõi mã khách tự sửa không báo") \
    X(CPU_CACHE,   "cpu.cache",    1, 0, "lưu mã đã dịch ra đĩa, lần sau khỏi dịch lại") \
    X(CPU_FENCE,   "cpu.rao",      1, 0, "bỏ rào chắn bộ nhớ ở chỗ chắc chắn không ai khác thấy") \
    X(CPU_RET,     "cpu.ve",       1, 0, "đoán sẵn chỗ về của lời gọi hàm") \
    X(CPU_FUSE,    "cpu.gop",      1, 0, "gộp nhiều lệnh x86 thành một lệnh ARM") \
    X(CPU_IDIOM,   "cpu.chep",     1, 0, "nhận ra vòng chép, xóa, so bộ nhớ và thay bằng bản ARM64") \
    X(MEM_HEAP,    "mem.heap",     1, 0, "HeapAlloc có ngăn riêng cho từng luồng, không giành khóa") \
    X(MEM_HUGE,    "mem.tranglon", 0, 0, "xin trang lớn cho vùng mã dịch và heap lớn") \
    X(MEM_DIRECT,  "mem.thang",    1, 0, "GPU đọc thẳng vùng CPU vừa ghi, bỏ một lần chép khi máy dùng chung bộ nhớ") \
    X(MEM_COLD,    "mem.nguoi",    0, 1, "đẩy phần nguội của chương trình ra swap trước, giữ phần nóng trong RAM") \
    X(MEM_BACK,    "mem.tra",      1, 1, "trả ngay cho máy vùng chương trình đã bỏ: heap trống, ngăn xếp dưới đỉnh, khối tạm") \
    X(MEM_SINGLE,  "mem.motban",   1, 0, "ảnh và buffer đồ hoạ chỉ giữ một bản, không giữ thêm bản của CPU") \
    X(MEM_FILE,    "mem.tep",      0, 0, "đọc tệp lớn bằng ánh xạ, trang sạch bỏ được mà khỏi tốn swap") \
    X(MEM_TRIM,    "mem.apluc",    1, 1, "máy sắp thiếu RAM thì dọn cache của engine theo thứ tự rẻ trước") \
    X(MEM_EMPTY,   "mem.rong",    0, 0, "trả khối Vulkan rỗng khi ít RAM") \
    X(MEM_DRAIN,   "mem.doigpu",  0, 0, "chờ phần đã nộp để thu hồi khi sát ngưỡng RAM") \
    X(MEM_POOL,    "mem.bolenh",  0, 0, "trả kho lệnh đã nghỉ khi ít RAM") \
    X(MEM_ROOM,    "mem.conlai",  0, 0, "giới hạn ngân sách DXGI theo RAM còn dùng được") \
    X(MEM_REAL,    "mem.ramthat", 0, 0, "báo RAM khả dụng không nâng sàn") \
    X(MEM_BUDGET,  "mem.ngansach", 0, 0, "GPU chung RAM: báo cho game bộ nhớ đồ hoạ theo RAM thật của máy, để game tự chọn mức vừa") \
    X(MEM_GUEST,   "mem.maygame",  0, 1, "báo cho game số RAM còn lại sau phần của điện thoại và của GPU, để game tự giữ cache vừa sức; không từ chối lần xin nào") \
    X(MEM_SHADER,  "mem.shaderxong", 0, 1, "pipeline dựng xong thì trả shader module của driver, lúc cần lại nạp từ đĩa") \
    X(MEM_DISK,    "mem.odia",     1, 1, "phần nguội mà máy đã đẩy vào zram thì chuyển hẳn xuống ổ đĩa, trả RAM thật cho máy; nội dung y nguyên") \
    X(MEM_FRAME,   "mem.khe",      1, 1, "dọn RAM trong khe trống của khung, không dọn giữa lúc game đang dựng hình") \
    X(MEM_CMD,     "mem.lenh",     1, 0, "danh sách lệnh Direct3D 12 đã ghi lại thì trả command buffer cũ ngay khi GPU xong, không đợi bộ cấp Reset") \
    X(MEM_LEAN,    "mem.lenhdu",   1, 1, "command buffer nghỉ chỉ giữ vừa đủ số đang cần, phần thừa trả RAM lại cho driver") \
    X(MEM_JUNK,    "mem.huy",      1, 0, "bộ nhớ GPU đã bỏ thì chỉ đợi làn còn việc chưa nộp, không đợi cả làn đang rảnh") \
    X(MEM_TOGPU,   "mem.tepgpu",   1, 0, "tệp đi thẳng vào bộ nhớ GPU đọc được, không qua bản tạm") \
    X(CPU_GATE,    "cpu.cua",      1, 0, "ra khỏi hàm API không chờ xả hàng ghi: bên muốn dừng luồng chịu phí bằng membarrier") \
    X(CPU_D3DGATE, "cpu.cuahinh",  0, 0, "ra khỏi hàm ghi lệnh vẽ Direct3D 12 chỉ giữ thứ tự của cờ dừng, không đợi mọi lần đọc trước đó về đủ") \
    X(CPU_L3,      "cpu.l3",       0, 0, "chip có LRCPC3 thì đọc ghi véc tơ bằng LDAPUR, STLUR: vẫn đủ thứ tự x86 mà không tốn lệnh rào") \
    X(CPU_RELEASE, "cpu.nha",      1, 0, "ghi bằng STLR thay cho rào DMB rồi STR: vẫn đủ thứ tự x86, đoạn mã ghi nhiều đỡ khoảng nửa số chu kỳ") \
    X(CPU_DEADREG, "cpu.boghi", 0, 0, "bỏ phép ghi thanh ghi chết khi cờ cũng không dùng") \
    X(CPU_SSELOGIC,"cpu.gopsse", 0, 0, "gộp sao chép và logic SSE trên thanh ghi") \
    X(CPU_LOOKHASH, "cpu.trabam", 1, 0, "trộn bit cao khi tra đích gián tiếp") \
    X(CPU_PAGEVM, "cpu.tratrang", 0, 0, "tra quyền trang từ VM và PE") \
    X(CPU_PAGEHASH, "cpu.bamtrang", 0, 0, "dùng chung băm trang mã chỉ đọc") \
    X(CPU_CLUSTER, "cpu.phuchoi", 0, 0, "phục hồi cụm nhánh trực tiếp") \
    X(CPU_JTIME, "cpu.dodich", 0, 0, "đo thời gian dịch luồng chính theo khung") \
    X(SYNC_SKIPWAKE, "nhip.botgoi", 0, 0, "bỏ đánh thức khi chưa ai ngủ") \
    X(CPU_FRAMELOG,"cpu.ghikhung", 0, 0, "Ghi khung chậm") \
    X(CPU_AHEAD_ENABLE,"cpu.dichtruoc", 0, 0, "Dịch trước nhánh trực tiếp") \
    X(CPU_BUILDTHREAD,"cpu.dichphu", 0, 0, "chuyển dựng khối hụt sang luồng dịch") \
    X(CPU_LIGHTLOCK,"cpu.khoanhe", 0, 0, "dò khóa trước CAS và dịch TryEnter trực tiếp") \
    X(CPU_LOCK,    "cpu.khoa",     0, 0, "lấy và nhả critical section, SRW ngay trong mã dịch; tắc khóa mới gọi hàm C") \
    X(CPU_DIRECT,  "cpu.goc",      0, 0, "dịch thẳng các lệnh hệ thống và lệnh bit hay gặp, đọc thẳng ô mà hàm API một dòng trả về, thay vì gọi hàm C") \
    X(CPU_VEC,     "cpu.vecto",    0, 0, "trong một dãy chép véc tơ cùng địa chỉ gốc chỉ rào một lần; khác nơi, đọc ghi thường, gọi hàm và rẽ nhánh thì vẫn giữ đủ thứ tự") \
    X(CPU_X87,     "cpu.x87",      0, 0, "dịch thẳng phép tính x87 của EXE 32 bit thay vì gọi hàm") \
    X(CPU_SPLIT,   "cpu.tach",     0, 0, "xếp đường chính của các khối mã sát nhau, lối phụ và bảng tra để riêng, cho bộ nạp lệnh đỡ hụt") \
    X(CPU_MAP,     "cpu.anhxa",    0, 0, "chạy mã đã lưu ngay từ tệp ánh xạ: trang sạch, máy bỏ được mà không tốn swap") \
    X(GPU_ASTC,    "gpu.astc",     0, 0, "Nén ảnh khi GPU không đọc được BC (0 tắt, 1 Quality 4x4, 2 Medium 6x6, 3 Performance 8x8)") \
    X(IO_DIR,      "io.thumuc",    1, 0, "nhớ danh sách thư mục, khỏi dò hoa thường mỗi lần mở tệp") \
    X(IO_AHEAD,    "io.doctruoc",  0, 1, "đọc trước tệp khi thấy đọc tuần tự") \
    X(GPU_MERGE,   "gpu.gop",      1, 1, "gộp các lượt vẽ cùng đích") \
    X(GPU_LOAD,    "gpu.nap",      1, 1, "không nạp và không lưu ảnh khi không ai cần nội dung cũ") \
    X(GPU_TILE,    "gpu.tile",     0, 0, "bớt nạp, lưu và cắt pass D3D12") \
    X(GPU_BARRIER, "gpu.rao",      1, 1, "rào chắn đúng tầng cần, gộp lại một chỗ") \
    X(GPU_PACKED,  "gpu.nen",      1, 0, "giữ ảnh ở dạng nén của GPU, chỉ mở khi thật sự cần") \
    X(GPU_COMMON,  "gpu.chung",    0, 0, "dùng shader chung khi chờ pipeline D3D8/9") \
    X(GPU_ASYNC,   "gpu.dungnen",  1, 1, "dựng pipeline trước ở luồng nền ngay khi có shader") \
    X(GPU_PCACHE,  "gpu.cache",    1, 0, "lưu shader và pipeline đã dựng ra đĩa") \
    X(GPU_EARLY,   "gpu.som",      0, 0, "nộp ngay khi rảnh, giới hạn thời gian gom khi bận") \
    X(GPU_THREAD,  "gpu.luong",    0, 0, "ghi lệnh vẽ ở luồng riêng, luồng game khỏi chờ driver") \
    X(GPU_LOOK,    "gpu.tra",      1, 1, "tra địa chỉ GPU và ngăn descriptor không lấy khoá") \
    X(GPU_NEAR,    "gpu.nho",      0, 1, "mỗi luồng nhớ ngăn descriptor và buffer vừa tra: tra lại chỉ là so sánh, không có rào chắn") \
    X(GPU_SPV,     "gpu.shader",   1, 0, "rút gọn shader sau khi dịch: bỏ lệnh thừa, tính sẵn hằng") \
    X(GPU_ASK,     "gpu.hoi",      0, 1, "đếm điểm che khuất ngay trong pass đang vẽ, mốc giờ thì ghi lúc pass hết: khỏi cắt pass quanh từng query") \
    X(GPU_INDIRECT, "gpu.indirect", 0, 1, "đọc bộ đếm ExecuteIndirect ngay trên GPU") \
    X(GPU_DEDUP,   "gpu.trung",    1, 1, "bỏ trạng thái và descriptor đặt lại y như cũ") \
    X(DESK_SHARE,  "ban.chung",    0, 0, "cửa sổ của mọi tiến trình nằm chung một màn hình, thấy nhau và gửi thư cho nhau được") \
    X(SYNC_AUDIO,  "nhip.tieng",   0, 0, "XAudio2 tăng đệm khi hụt và giảm dần khi đã êm") \
    X(SYNC_PACE,   "nhip.deu",     1, 1, "giãn đều lúc đưa khung lên màn hình") \
    X(SYNC_BUFFER, "nhip.dem",     0, 1, "thêm một khung đệm để CPU và GPU chạy gối nhau") \
    X(SYNC_TAIL,   "nhip.cuoi",    0, 0, "với nhip.vai, ưu tiên nhân mạnh cho luồng vừa hoàn tất nhóm") \
    X(SYNC_SHORT,  "nhip.ngungan", 0, 0, "với nhip.ngu, giới hạn ngủ khi quay chờ còn 25 us") \
    X(SYNC_PARK,   "nhip.ngu",     0, 1, "luồng quay vòng chờ thì cho ngủ, nhường nhân cho luồng có việc") \
    X(SYNC_POWER,  "nhip.dosuc",   0, 0, "đo sức từng cụm nhân ở nền cho nhip.vai và nhip.nhan") \
    X(SYNC_ROLE,   "nhip.vai",     0, 1, "chia luồng theo sức nhân") \
    X(SYNC_CORE,   "nhip.nhan",    0, 1, "xếp luồng nặng của khung lên nhân lớn") \
    X(SYNC_BATCH,  "nhip.nop",     1, 1, "gộp các lần nộp lệnh nhỏ cho GPU") \
    X(SYNC_LOAD,   "nhip.tai",     0, 1, "lúc tải (không có khung mới mà vẫn có luồng nặng) vẫn giữ gợi ý hiệu năng, khỏi để máy hạ xung") \
    X(API_ERRORS, "so.loi", 0, 0, "tổng hợp lỗi API vào VIGIL_LOI") \
    X(MISSING, "so.thieu", 0, 0, "ghi các hàm và giao diện còn thiếu vào VIGIL_THIEU") \
    X(SYNC_LEAD,   "nhip.tuchon",  0, 0, "nhạc trưởng tự bật thử từng công tắc và giữ cái làm khung ngắn đi") \
    X(CPU_MARK,    "cpu.danhdau",  0, 0, "nới thứ tự đọc ghi theo Volatile Metadata của PE x64") \
    X(DRIVER,      "he.driver",    0, 0, "nạp driver .sys thuần phần mềm trong một tiến trình riêng. Tắt thì StartService trên driver trả lỗi 50 như trước") \
    X(GPU_AREA,    "gpu.vung",     0, 0, "thu vùng nạp và lưu theo lượt vẽ") \
    X(GPU_JOIN,    "gpu.noi",      0, 0, "nối lượt vẽ qua danh sách Direct3D 12") \
    X(GPU_CLEAR,   "gpu.xoa",      0, 0, "xoá UAV bằng mẫu bit trực tiếp") \
    X(MEM_PAGES, "mem.capdan", 0, 0, "cấp dần heap buffer DEFAULT nếu GPU hỗ trợ sparse alias") \
    X(GPU_SMOOTH, "gpu.napdeu", 0, 0, "chia lô COPY theo khung, nén từ nguồn và dùng lại ASTC khi đủ mip") \
    X(GPU_BC_FILE, "gpu.bctep", 0, 0, "chuyển bản BC gốc D3D12 ra tệp sau khi thu hồi lệnh") \
    X(MEM_LIMIT, "mem.tran", 0, 0, "trần RAM thật của tiến trình") \
    X(MEM_PAGE, "mem.ramao", 0, 0, "dung lượng RAM ảo riêng") \
    X(MEM_CACHE, "mem.demao", 0, 0, "đệm trang RAM ảo") \
    X(MEM_QUOTA, "mem.hanmuc", 0, 0, "báo hạn mức ghi ổ") \
    X(MEM_REWRITE, "mem.ghilai", 0, 0, "giảm ghi lại ô ít thay đổi") \
    X(MEM_HOT, "mem.onong", 0, 0, "co đệm theo bậc và giữ ô đọc lại") \
    X(MEM_EARLY, "mem.daysom", 0, 0, "dự trữ theo tốc độ GPU") \
    X(MEM_WASTE, "mem.ghithua", 0, 0, "chờ dữ liệu ổn định trước khi ghi RAM ảo") \
    X(MEM_CHUNK, "mem.khuc", 0, 0, "cấp heap buffer theo khúc") \
    X(MEM_DYNAMIC, "mem.dong", 0, 0, "cấp và thu hồi vùng đệm theo nhu cầu") \
    X(MEM_STALE, "mem.anhnguoi", 0, 0, "thống kê ảnh không gắn bảng 60 giây") \
    X(CPU_UNLOCK,  "cpu.nhakhoa", 0, 0, "nhả khóa chưa tắc bằng STLR") \
    X(CPU_INLINELOCK,"cpu.khoathang", 0, 0, "dịch tại chỗ gọi khóa qua IAT") \
    X(GPU_BC_COLD, "gpu.bcnguoi",  0, 0, "giữ BC gốc trong RAM thường tới khi sửa hoặc chép giữa hai ảnh") \
    X(CPU_IAT, "cpu.iat", 0, 0, "đoán đích gọi qua ô nhập lệch hàng") \
    X(GPU_CHEAP, "gpu.nenre", 1, 0, "bỏ phép tính thừa khi nén ASTC") \
    X(MEM_PREPARE, "mem.dontruoc", 1, 0, "dọn lúc rảnh theo mức tăng RAM của chương trình") \
    X(MEM_YIELD, "mem.nhuongdot", 1, 0, "nhường băng thông swap lúc nghẽn") \
    X(MEM_PROTECT, "mem.giunong", 1, 0, "ưu tiên thu hồi trang đã thăm dò nguội") \
    X(MEM_RESIDENT, "mem.itdoc", 0, 0, "dọn ô ít swap trước để giảm đọc lại") \
    X(MEM_SAMPLE, "mem.maunen", 0, 0, "hoãn ghi ô dễ nén lúc dọn trước") \
    X(MEM_ECO, "mem.nhannho", 0, 0, "chọn nhân tiết kiệm khi khởi động luồng dọn") \
    X(MEM_BC_MIP, "mem.mipbc", 0, 0, "cấp bản gốc BC theo mip truy cập") \
    X(MEM_BC_STAGE, "mem.tambc", 0, 0, "giới hạn vùng tạm chuyển BC theo chiều rộng GPU") \
    X(MEM_VK_DROP, "mem.trangay", 0, 0, "trả ngay khối Vulkan hết người dùng") \
    X(MEM_VK_REUSE, "mem.tandung", 0, 0, "tìm lại mảnh Vulkan còn vừa trước khi cấp khối mới") \
    X(GPU_SCOPE, "gpu.tangrao", 0, 0, "giới hạn tầng shader và đầu vào vertex của rào D3D12") \
    X(GPU_FIXED_FMT, "gpu.donfmt", 0, 0, "bỏ quyền đổi format cho ảnh đã định kiểu đủ điều kiện") \
    X(MEM_VK_BUDGET, "mem.cutru", 0, 0, "thu hồi khối trống theo ngân sách Vulkan") \
    X(MEM_BC_BACK, "mem.bclanh", 0, 0, "ghi nền bản BC nguội D3D12 khi thiếu bộ nhớ") \
    X(MEM_RT_POOL, "mem.chungdich", 0, 0, "dùng lại mảnh cho đích vẽ không cần khối riêng") \
    X(GPU_RT_LIST, "gpu.nendich", 0, 0, "giới hạn view đích màu để giữ nén mặc định") \
    X(MEM_VRAM_LOG, "mem.dovram", 0, 0, "đo phân bổ Vulkan và lệnh chạm trong 5 giây") \
    X(NT_ADDR, "he.diachi", 0, 0, "trả ngay khi địa chỉ chờ đã đổi") \
    X(NT_WAIT, "he.cho", 0, 0, "tra nhóm handle chờ trong một lần khóa") \
    X(NT_REG, "he.sodangky", 0, 0, "nhớ giá trị registry vừa đọc theo handle") \
    X(RAM_AUDIT, "mem.keram", 0, 0, "kê byte RAM phía CPU") \
    X(RAM_DUAL, "mem.trajit", 0, 0, "trả mã hết dùng trên ánh xạ JIT kép") \
    X(RAM_POOL, "mem.bangjit", 0, 0, "giới hạn phần dư bảng JIT và trả khi xóa mã") \
    X(RAM_ZERO, "mem.day0", 0, 0, "trả dãy trang 0 trong ô nguội trước khi ghi") \
    X(RAM_IDLE, "mem.demnguoi", 0, 0, "trả trang đệm sao chép khi nghỉ") \
    X(VRAM_HEAP, "mem.datgon", 0, 0, "cấp heap buffer theo vùng đặt") \
    X(VRAM_RUSH, "mem.dontang", 0, 0, "trả khối Vulkan nguội khi tăng nhanh") \
    X(VRAM_FENCE, "mem.trarao", 0, 0, "kiểm tra sớm hàng huỷ D12") \
    X(VRAM_SPLIT, "mem.tachdem", 0, 0, "tách buffer và staging của mem.dovram") \
    X(VRAM_STREAM, "mem.bclo", 1, 0, "lưu nền BC D3D12 theo lô ngay khi hết lệnh") \
    X(VRAM_FINE, "mem.demmin", 0, 0, "cắt đuôi heap DEFAULT theo 64 KiB") \
    X(VRAM_BATCH, "mem.tranap", 0, 0, "trả upload nội bộ khi lô hoàn tất") \
    X(MEM_UP_PATCH, "mem.napdem", 0, 0, "gộp cập nhật buffer vào bản nạp chưa gửi") \
    X(RAM_PROBE, "mem.dotre", 0, 0, "đo đọc thử một trang tệp ổ đĩa") \
    X(RAM_LEARN, "mem.nhotuoi", 0, 0, "nhớ ô và vùng cấp phát quay lại sớm") \
    X(RAM_CLUSTER, "mem.doccum", 0, 0, "đọc trước trong vùng cấp phát khi luồng chính lỗi trang") \
    X(CPU_X15_EDGE, "cpu.noico", 0, 0, "giữ cờ qua nhảy tới khối rẽ đã dịch") \
    X(CPU_X15_ZERO, "cpu.rezero", 0, 0, "rẽ theo kết quả OR/XOR khi hai đường ghi đè cờ") \
    X(CPU_X15_SPIN, "cpu.quaynhe", 0, 0, "Chờ đọc trước khi thử lại khóa") \
    X(CPU_X15_PAIR, "cpu.haidich", 0, 0, "tra ô thứ hai khi trùng đích gián tiếp") \
    X(SYNC_BALANCE, "nhip.canbang", 0, 0, "1 nhận Present và gỡ ghim con, 2 giữ nhân, 3 ưu tiên luồng được chờ") \
    X(SYNC_LIBRARY, "nhip.thuvien", 0, 0, "gỡ ghim khi mở Vulkan và AAudio") \
    X(SYNC_GROUP, "nhip.nhom", 0, 0, "mở rộng nhóm luồng nặng trong phiên ADPF") \
    X(MEM_RETRY, "mem.nghiquet", 0, 0, "giãn lượt quét RAM ảo khi không có vùng lạnh để thu hồi trong lúc chơi") \
    X(GPU_SAMPLE, "gpu.laymau", 0, 0, "đo GPU trên 4 trong 16 khung, giữ đủ mẫu khi ghi chi tiết") \
    X(SYNC_SPREAD, "nhip.chia", 0, 1, "thử chia nhóm việc song song lên các nhân riêng khi đang trình khung") \
    X(GPU_VRS, "gpu.vrs", 0, 0, "thử tô 2×2 cho bề mặt đục D3D12, có thể mất chi tiết") \
    X(GPU_CREW, "gpu.nhomdich", 0, 0, "mở rộng nhóm biên dịch pipeline theo hàng chờ và tập CPU cho phép")
enum {
#define X(id, name, def, live, what) OPT_##id,
    OPTS(X)
#undef X
    OPT_COUNT
};
extern int opt_ram_mb, opt_page_mb, opt_cache_mb;
extern _Atomic u8 vg_opt[OPT_COUNT];              // gpu.astc có bốn mức, cpu.ghikhung có ba mức, còn lại 0/1
extern _Atomic u64 vg_opt_hits[OPT_COUNT], vg_opt_gain[OPT_COUNT]; // số lần dùng tới, và lượng tiết kiệm (đơn vị do nơi đếm tự chọn, ghi bằng opt_unit)
static inline u8 opt_compression(void) {
    u8 n = atomic_load_explicit(&vg_opt[OPT_GPU_ASTC], memory_order_relaxed);
    return n <= 3 ? n : 0;
}
static inline bool opt_on(int id) { return atomic_load_explicit(&vg_opt[id], memory_order_relaxed); }
static inline void opt_count(int id, u64 gain) { atomic_fetch_add_explicit(&vg_opt_hits[id], 1, memory_order_relaxed); if (gain) atomic_fetch_add_explicit(&vg_opt_gain[id], gain, memory_order_relaxed); } // chỗ rất nóng thì tự cộng dồn rồi gọi một lần
void opt_unit(int id, const char *unit);          // "byte", "lệnh", "lần chép"...
void opt_init(void);                              // đọc VIGIL_OPT. Gọi lại nhiều lần không sao; tự chạy trước main
// Ra khỏi hàm API: tắt in_api rồi xem poll, và hai việc này không được đảo. gate_light: luồng ra chỉ đọc ghi thường, còn bên bật poll gọi stop_fence()
// sau khi bật và trước khi tin in_api (run.c). Không có membarrier thì gate_light tắt, luồng ra tự chờ như trước.
extern bool gate_light;
void gate_init(void);                             // trước khi có luồng thứ hai và trước jit_init
void stop_fence(void);
int opt_find(const char *name);                   // -1 nếu không có
extern _Atomic u64 cpu_ahead_wasted;
void cpu_ahead_report(FILE *f);
void opt_report(FILE *f);
void man_sample(u64 gap, u64 period);
void opt_live(char *line);                       // đổi công tắc lúc đang chạy (lệnh "opt" của VIGIL_LIVE). Cùng cú pháp với VIGIL_OPT; chuỗi bị cắt vụn
void opt_load(const char *path);                  // đọc tệp cấu hình; không có tệp thì thôi. Không đụng công tắc đã đặt bằng VIGIL_OPT
bool opt_pinned(int id);                          // người dùng đã đặt tay: nhạc trưởng không được đổi
void opt_info(int id, const char **name, bool *def, bool *live);
bool opt_fast(int id);                            // nằm trong mức "cao"
bool opt_ready(int id);                           // false: mới đặt tên, chưa có mã

// ---- nhịp khung (dieu_phoi.c) ----
// Nơi trình khung (dxgi, d3d9, d3d12, opengl, vulkan) gọi. Mọi hàm rẻ và gọi được từ nhiều luồng. Mọi mốc giờ là ns của CLOCK_MONOTONIC.
void frame_present(void);                         // khung vừa được chương trình trình ra: chốt sổ khung này, mở sổ khung sau
void frame_wait_gpu(u64 ns);                      // luồng chương trình vừa ngủ chờ GPU chừng này
void frame_gpu_busy(u64 ns);                      // GPU vừa bận chừng này cho một khung
void frame_submit(void);                          // một lần nộp lệnh
int frame_depth(int wanted);                      // số khung được phép bay cùng lúc, theo nhip.dem
i64 frame_next_time(i64 now, i64 period);         // mốc nên trình khung này, theo nhip.deu. period: chu kỳ màn hình nhân interval của game, 0 là game không muốn chờ. Không bao giờ sớm hơn now; bên gọi tự ngủ
void frame_gpu_name(const char *name);            // tên GPU, để nhạc trưởng nhớ kết quả riêng cho từng máy
void role_last(void);
// Android activity lifecycle. The caller is the same, unpinned UI thread on each transition.
void role_app_background(bool background);
bool role_presenting(void);
void role_guest(u32 id);
void role_dependency(int tid, u32 guest);
// Bài thử riêng có thể không liên kết dieu_phoi.c.
static inline bool library_begin(void) {
    extern bool role_library(bool) __attribute__((weak));
    return opt_on(OPT_SYNC_LIBRARY) && role_library && role_library(true);
}
static inline void library_end(bool entered) {
    extern bool role_library(bool) __attribute__((weak));
    if (entered && role_library) role_library(false);
}
static inline void role_auxiliary(void) {
    extern void role_worker(void) __attribute__((weak));
    if (role_worker && atomic_load_explicit(&vg_opt[OPT_SYNC_BALANCE], memory_order_relaxed) >= 2) role_worker();
}
static inline int role_create(pthread_t *thread, const pthread_attr_t *attr, void *(*fn)(void *), void *arg) {
    extern int role_spawn(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *) __attribute__((weak));
    if (role_spawn) return role_spawn(thread, attr, fn, arg);
    return pthread_create(thread, attr, fn, arg);
}
// Only occupy spare processors on a backlog. Workers sleep when idle.
static inline int compile_limit(int cores, bool d12, bool elastic) {
    if (cores < 1) cores = 1;
    int usual = d12 && cores > 6 ? 4 : cores > 2 ? 2 : 1;
    if (!elastic) return usual;
    // Keep space for guest threads and driver-internal work. Seven concurrent
    // builders serialized in a shared driver on an eight-core phone.
    int limit = d12 ? 6 : 4;
    int target = (cores * 3 + 4) / 8;
    return target < 1 ? 1 : target > limit ? limit : target;
}
static inline int compile_capacity(int fallback) {
    extern int role_capacity(void) __attribute__((weak));
    int allowed = role_capacity ? role_capacity() : 0;
    return allowed > 0 && (fallback <= 0 || allowed < fallback) ? allowed : fallback;
}
static inline int compile_workers(int online, bool d12) {
    int n = compile_limit(compile_capacity(online), d12, opt_on(OPT_GPU_CREW));
    // Internal A/B control. A cap may only reduce the eligible pool.
    const char *cap = getenv("VIGIL_COMPILER_CAP");
    if (cap && cap[0] >= '1' && cap[0] <= '7' && !cap[1] && cap[0] - '0' < n)
        n = cap[0] - '0';
    return n;
}
static inline void compile_role(void) {
    extern void role_background(void) __attribute__((weak));
    extern void role_worker(void) __attribute__((weak));
    if (role_worker && opt_on(OPT_GPU_CREW)) role_worker();
    else if (role_background) role_background();
}
void core_child(void);                            // luồng mới gọi lúc bắt đầu: bỏ phần nhân thừa hưởng từ luồng đã được nhip.nhan xếp chỗ
void frame_session(const char *exe);              // main.c gọi khi đã biết EXE và thư mục gốc
void frame_report(FILE *f);                       // tóm tắt khung; không in gì nếu chương trình không vẽ khung nào
// ---- luồng quay vòng chờ (nt_thread.c, theo nhip.ngu) ----
void spin_pause(u32 n);                           // luồng vừa chạy n lệnh PAUSE liền nhau
void spin_clock(void);                            // luồng vừa hỏi giờ
