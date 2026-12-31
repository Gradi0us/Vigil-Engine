# Vigil Engine R31 · Kế hoạch hoàn thiện Direct3D FL11_1

Mốc đối chiếu ngày 29/12/2026 · R31.4.4-preview · build 661 · nhánh engine/r31-fl111

## 1. Quyết định cho bản này

Gom công việc vào **một bản ứng viên R31 FL11_1**, một APK, một bộ tiêu chí. Các mã A–J là hạng mục nội bộ có thể tích hợp độc lập. Không tăng phiên bản sau mỗi shader. Không chuyển việc khó sang đợt sau chỉ vì bài thử riêng đã xanh. Nếu chưa đạt, giữ kênh preview và FL11_0 trên cấu hình chưa đủ điều kiện. Không ép nhận dạng GPU hoặc sửa kết quả truy vấn để qua bài thử.

Ba kết luận phải báo riêng: (1) máy này có tạo được thiết bị 11_1 qua API công khai, (2) hành vi đã đối chứng tới đâu, (3) game có chạy và đạt hiệu năng hay chưa. Không lấy một kết luận thay cho hai kết luận kia. Mục tiêu nội bộ không phải chứng nhận chính thức.

## 2. Dữ liệu gốc có thể kiểm tra lại

Đã chạy lại ref693.exe bằng libvigilrun.so trên Vivo qua Wi-Fi, thư mục riêng của build 661, VIGIL_HISTORY=1. SHA-256 thư viện trùng bộ QA 661. Xem [log rút gọn](R31-661-caps.txt).

| Phép đo | Kết quả | Ý nghĩa và hành động |
|---|---|---|
| required / native / partial / missing | 511 / 509 / 2 / 2 | Chỉ bit 0x002 trong 9 nhóm nội bộ chưa đạt. Đây là mặt nạ bit, không phải tỷ lệ hoàn thành. |
| Yêu cầu riêng 11_1 | 0x887A0004, selected=0 | Không có thiết bị thỏa yêu cầu. |
| Yêu cầu 11_1 rồi 11_0 | 0xb000, 56 kiểm tra, 1 bị chặn, exit 4 | Không đánh dấu đạt dù failures=0. |
| ForcedSampleCount | 0,1,4,8 thành công, 16 trả 0x80070057 | Vulkan mask 31 có bit 16. nt_d3d11.c chặn 16 ở mức thấp. Chưa chứng minh raster 16 mẫu. |
| formats_missing | 0 | Chỉ xét 6 mã 85,86,115,41,42,43. Không đại diện toàn bộ DXGI. |
| Giới hạn | 8 MRT, 1024 luồng, CB alignment 16 | Cần thử ràng buộc đồng thời và đúng kết quả. |
| QA 661 trước đó | ref700/701 mỗi bài 54, ref702 62, D11 607, D12 222 | Đúng trong phạm vi mẫu. Hai biến thể ref659 4044 vẫn exit 4. |
| HoYoPlay | Bản 649 ghi callback -2 sau 30.086 ms | Dữ liệu cũ, cần tái hiện trên cùng APK. Không gán nguyên nhân cho GPU. |

## 3. Công việc khởi động ngay

| Thứ tự | Nhánh | Đầu ra để nhập mã | Phụ thuộc |
|---|---|---|---|
| 1 | A, B | Bộ đo dùng được cho mọi build và kiểm tra trước khi chạy draw | Bắt đầu cùng lúc |
| 2 | C, D, E | Replay tổng quát, atomic có phụ thuộc, đếm thực tessellation | Dùng hợp đồng B |
| 3 | F, G | Giới hạn bộ nhớ, 64 UAV và đồng bộ tài nguyên | Chạy song song C–E |
| 4 | H, I | Raster 16 mẫu, logic, định dạng và các API nền | Dùng bài thử độc lập ngay từ đầu |
| 5 | J | Kiểm định tích hợp, đo hồi quy, quyết định phát hành | A–I |
| Song song | K | Launcher, game, RPC và driver | Không chờ J để thu log |

**Việc sửa đầu tiên là B.** Trong vs_uav_draw, có thể dispatch VS trước khi gs_atomic_draw phát hiện tổ hợp không hỗ trợ. Cần tái hiện nguy cơ có tác dụng phụ dù không có ảnh. Tách bước kiểm tra trước khi tiếp tục mở rộng thuật toán.

## 4. Phạm vi kỹ thuật và tiêu chí nghiệm thu

### A · P0 · Thay bộ chấm điểm cố định

- tools/fl111_r31.py đang khóa hash build 650 và tên qa650. Giữ bộ lịch sử, thêm trình chạy nhận APK, thư mục kết quả, serial, manifest EXE, đối chiếu hash thư viện trong APK với runtime thật trước mỗi phiên.
- Mỗi ca lưu build, hash EXE/DXBC, driver, API Vulkan, mã trả về, số kiểm tra kỳ vọng, kết quả, blocked/skipped, thời gian, checksum ảnh và buffer. Tách Windows, Android native và Android replay. Không dùng log cũ nếu tiến trình chưa chạy.
- Thêm ca âm giả lập log thiếu, trùng, timeout, exit 4, lỗi GPU, sai hash, thiếu một stage và đọc toàn số 0. Tất cả phải làm bộ chấm từ chối. Các biến thể QA700 dùng cùng tiền tố nên cần ID từ tên EXE và hash.
- Lặp 3 lần lạnh và 3 lần nóng với cùng shader. So byte cho integer, dung sai theo định dạng cho float. Atomic khác thứ tự thì so tập giá trị hợp lệ, không bắt thứ tự tùy ý của Windows.

### B · P0 · Không ghi nửa chừng, không mất draw âm thầm

- engine/d3d_gfx.c tại vs_uav_draw, gs_atomic_draw, gs_sum_draw và draw_ready. Xây mô tả bất biến trước dispatch gồm stage, topology, số patch, input/output, UAV, view, vùng alias, counter, indirect và dung lượng scratch.
- Kiểm tra toàn bộ chuỗi, cấp descriptor, tạo pipeline và dự trù bộ nhớ trước lệnh có thể ghi. Không fallback lần hai sau khi đã thay đổi UAV. Khi không thể thực thi, báo lỗi tại bước tạo có thể trả HRESULT hoặc đánh dấu lỗi tương thích trong phiên QA cho Draw dạng void. Tuyệt đối không tính lượt đó là thành công.
- Thử VS có tăng counter rồi DS yêu cầu hệ số động không hỗ trợ, GS sai arity, descriptor hết, scratch thiếu, indirect rỗng. Dùng sentinel hai phía và kiểm tra draw hợp lệ ngay sau. Mục tiêu không ghi một phần, không nhân đôi, không sai state sau lỗi.
- Tách dữ liệu native, emulated_verified, partial, missing. Khi triển khai cơ chế chọn, chỉ loại khỏi missing các bit đã chứng minh đầy đủ theo thiết bị và driver. Không xóa trực tiếp CAP_VERTEX_STORE11.

### C · P0 · Vertex Shader và dữ liệu đầu vào

- engine/d3d_sm5.c, d3d_gfx.c, d3d_vs_args.comp, d3d_vs_replay.vert. Thay giới hạn layout cố định bằng bảng theo chữ ký DXBC. Giữ đường nhanh cho layout phổ biến, cache theo chữ ký, định dạng, stride và kiểu chỉ số.
- Thử 0,1,7,8 và giới hạn hợp lệ theo stage. Bao gồm semantic đóng gói, khoảng trống thanh ghi, float/int/uint, FP16, UNORM/SNORM, nhiều slot, per-instance step-rate, base vertex âm hợp lệ, start instance, VB không gắn và offset biên.
- Đối chiếu cả SV_Position, VertexID, InstanceID, PrimitiveID, interpolation, clip/cull, ảnh cuối và UAV. Mẫu chỉ chạy PS nhận dữ liệu không đủ để chứng minh HS/GS nhận đúng. Kiểm tra stream output kết hợp UAV riêng.

### D · P0 · Atomic và phụ thuộc dữ liệu

- ref702 chỉ chứng minh add 1 → cộng bias → dịch bit → OR tại từ khác trong cùng raw UAV. Duy trì đường rút gọn khi chứng minh được tương đương. Không suy rộng sang mọi Interlocked.
- Phân tích truy cập đọc/ghi theo thanh ghi và địa chỉ. Nếu giá trị cũ tham gia nhánh, vị trí, màu, chỉ số hay ghi sang UAV khác, thực thi shader theo invocation bằng compute và truyền kết quả qua buffer. Từ chối phép gộp nếu có alias chưa chứng minh an toàn.
- Thử Add, And, Or, Xor, Min/Max signed/unsigned, Exchange, CompareExchange, CompareStore, append/consume, counter reset/keep. Dùng raw, structured, typed và texture hợp lệ. Kiểm tra cùng địa chỉ, khác từ, khác view, tràn số, ngưỡng 31/32/33, lane không hoạt động.
- Tách HS, DS, GS riêng rồi kết hợp VS→HS→DS→GS→PS với CS tạo args. Bổ sung shader cố ý dùng giá trị cũ trong raster để bắt lỗi chỉ cập nhật tổng. Chỉ chấm trường hợp có ngữ nghĩa xác định, không áp thứ tự cho dữ liệu race.

### E · P0 · Tessellation và Geometry động

- Giới hạn hiện tại của chuỗi atomic trả giá trị là tam giác integer đơn vị hoặc patch bị loại. Không áp công thức ba đỉnh cho mọi patch.
- Đối chiếu tri/quad/isoline, integer/pow2/fractional_even/fractional_odd hợp lệ, hệ số từ CB, theo PrimitiveID, tính trong shader. Thử 0,1,2,3, biên phân số, tối đa hợp lệ, NaN và patch bị cull xen kẽ.
- Đề xuất hai đường. GPU có hỗ trợ thì giữ native. GPU thiếu thì thử compute theo patch, đếm và prefix sum, sinh tọa độ miền, chạy DS, tổ chức primitive, chạy GS và xuất kết quả cho raster. Chỉ dùng số đếm có tính toán sẵn khi không cần giá trị từng invocation. Đo sai khác quy tắc chia miền trước khi nhận phương án này.
- GS cần triangle/line/point, adjacency, instancing, Emit/Cut, output biến thiên, nhiều stream khi hợp lệ. So số patch, primitive, UAV, stream output, checksum vùng ảnh. Nếu không tái tạo đúng quy tắc chia miền thì còn chặn FL11_1.

### F · P0 · Không bỏ qua draw lớn

- Thử 65.534/65.535/65.536 invocation mỗi chiều, scratch ngay dưới/bằng/trên 16 MiB, phép nhân vượt 32 bit và zero count. GPU tạo indirect và indexed indirect. Không cấp phát theo số liệu chưa xác thực.
- Chia dispatch có offset gốc và giữ ID toàn cục. Bảo toàn ranh giới patch, thứ tự strip và parity, restart 0xffff/0xffffffff, adjacency. Không chạy lại side effect khi cần lặp đỉnh để nối strip. Kiểm tra danh sách có chỉ số lặp với Windows.
- Dùng vùng nhớ theo vòng đời fence, tái sử dụng view theo thế hệ buffer. Không chờ GPU trên CPU để đọc count từng draw. Nếu thiếu bộ nhớ trả chẩn đoán có kích thước yêu cầu, không đổi draw hợp lệ thành rỗng.

### G · P0 · 64 UAV và đồng bộ

- u63 đơn lẻ không chứng minh 64 slot đồng thời. Thử 1/8/9/32/63/64 với dữ liệu phân biệt từng slot. OM kết hợp 0/1/8 RTV và số UAV còn hợp lệ, giữ/reset counter, chuyển giữa CS và đồ họa, null binding và rebind.
- Theo dõi vùng byte hoặc subresource theo tài nguyên gốc, không chỉ con trỏ view. Tách alias hợp lệ khỏi xung đột cần hủy binding theo D3D. Thử RAW/WAR/WAW, copy→compute→indirect→draw→readback, deferred context, command list và phục hồi state.
- Barrier Vulkan đúng stage/access, kể cả indirect command read và vertex input. Kiểm tra bằng validation nếu thiết bị cho phép. Stress 1.000 vòng đổi view và 10.000 draw nhỏ, không lỗi dữ liệu hoặc tăng vô hạn descriptor.

### H · P0 · ForcedSampleCount, logic và định dạng

- nt_d3d11.c tại CreateRasterizerState1 và CheckFeatureSupport. Tạo bài thử Vulkan độc lập cho 16 mẫu không attachment, sau đó thử đường D3D nội bộ tách khỏi mức công bố. Không xóa rào 11_0 để làm xanh kết quả.
- Kiểm tra 0,1,4,8,16 và ca không hợp lệ. Đọc coverage bằng UAV với tam giác phủ toàn phần, cạnh, scissor, sample mask. Kiểm tra kết hợp depth, output depth, per-sample, RTV theo quy tắc API. So HRESULT và nội dung với Windows.
- Tất cả 16 logic operation với mẫu 0, toàn 1, xen kẽ, write mask và định dạng hợp lệ. So integer theo bit. Kiểm tra trạng thái blend không hợp lệ.
- Sinh bảng DXGI theo đặc tả Microsoft cho từng format và mục đích sử dụng. Phân loại bắt buộc, tùy chọn, cấm. So FORMAT_SUPPORT/2, tạo resource/view và thử load/store/filter/blend/resolve/atomic thật. Ưu tiên BGR 16, R32, typeless, depth, sRGB, BC. Không coi hỗ trợ tùy chọn trên PC là bắt buộc với Vivo.

### I · P0 · API tạo thiết bị và tính nhất quán

- Kiểm tra D3D11CreateDevice và CreateDeviceAndSwapChain với chỉ 11_1, danh sách 11_1→11_0, chỉ 11_0, danh sách mặc định và đối số lỗi. Không yêu cầu danh sách mặc định chọn 11_1. Đối chiếu GetFeatureLevel, QueryInterface và CheckFeatureSupport độc lập.
- So từng trường D3D11_OPTIONS và OPTIONS1. Đặc biệt CB offset/range, partial update, MapNoOverwrite, ClearView, CopySubresourceRegion1, Discard, overlapping copy, shader double và chia sẻ. Kiểm tra đúng tính bắt buộc trước khi coi copy=0 hoặc forced_mrt=0 là lỗi.
- Chạy ref692, ref659 mặc định và hai biến thể chỉ số. Kiểm thử D3D11/DXGI chia sẻ giữa hai tiến trình do dự án sở hữu, quyền truy cập hợp lệ, lifetime, keyed mutex và đóng handle. Tách lỗi chia sẻ khỏi việc công bố FL.

### J · P0 · Nghiệm thu một bản duy nhất

| Điều kiện | Phải đạt trước khi bật trên cấu hình đã thử |
|---|---|
| API công khai | Yêu cầu riêng 11_1 thành công, chọn b100, không override. 11_0 vẫn hoạt động. |
| Chức năng | Tất cả mục bắt buộc A–I có đối chứng. Không blocked, skipped bắt buộc, mismatch, crash, timeout hay silent drop. |
| Hồi quy | ref693 đầy đủ, ref659 cả ba cách chạy, ref671/692/694–702, d11 và d12. Không chỉ dựa số checks. |
| Thiết bị | Vivo/Mali và đối chứng Windows trước. Adreno và Xclipse phải có kết quả riêng trước khi tuyên bố hỗ trợ các dòng đó. GPU chưa kiểm thử ghi rõ chưa xác minh. |
| Hiệu năng | So 661 và RC cùng độ phân giải, dữ liệu và driver. 3 cặp A/B xen kẽ, 60 giây làm nóng rồi 180 giây đo mỗi lượt. Tắt framegen khi đo FPS gốc. |
| Ngưỡng nội bộ đề xuất | Trên đường cũ, trung vị frame time không tăng quá 5%, p95 không quá 10%, đỉnh PSS không tăng quá 10%. Nếu độ nhiễu vượt ngưỡng thì đo lại. Đường mới ghi chi phí tuyệt đối, không so với draw bị bỏ qua. |
| Khôi phục | Giữ APK 661, khóa cache theo schema và driver, kiểm tra cài nâng cấp và quay về đường 11_0 không mất save. |

Ghi CPU submit, GPU timestamp nếu có, p50/p95/p99, 1% low, wait/fence, bytes replay, PSS/swap, nhiệt và device lost. Không tự tạo số GPU khi thiếu bộ đếm. Không yêu cầu bài chơi 30 phút trong đợt này.

### K · Tồn đọng độc lập, thực hiện song song

| Ưu tiên | Vấn đề | Thí nghiệm và điều kiện đóng |
|---|---|---|
| P0 | HoYoPlay Waiting | Ba lượt riêng biệt. Gắn ID cùng yêu cầu qua DNS, TCP, TLS, HTTP, đọc cuối, IOCP/thread pool, callback và UI. So host/path đã bỏ token với Windows, ghi status và elapsed. Đạt khi cấu hình hợp lệ được áp dụng và Waiting biến mất ổn định. Mục tiêu nội bộ dưới 5 giây trong mạng tương đương. |
| P0 | Genshin 0x8FD / 0x901 | So mở trực tiếp và qua launcher, kiểm phiên bản, quyền thư mục, OTG, dung lượng, DLL, service, mã thoát đầu tiên, thời điểm tạo D3D và khung đầu. Nếu thoát trước D3D thì tách khỏi lỗi FL. Đạt khi vào màn hình tương tác và lặp lại ba lần. Không sửa game hoặc vô hiệu hóa bảo vệ. |
| P0 | RPC, COM, dịch vụ và mạng | Hai tiến trình thử riêng, marshal qua apartment, timeout, hủy IOCP, restart service, TLS và chứng chỉ chuẩn. Không hạ xác thực. Tách lỗi dịch vụ khỏi mất kết nối. |
| P1 | NT/KMDF | Chạy lại driver mẫu WDK 1.15/1.33, thêm PnP, power, I/O target, surprise removal, timeout và cancel đồng thời. Kiểm tra đúng một completion, không reference treo. Nâng P0 khi có log chặn khởi động. |
| P1 | RAM, OTG, CPU và game | Kiểm tra mở map Elden Ring, HuKhong20 và ứng dụng D3D11 độc lập khi có dữ liệu. So page fault, swap, I/O và biên dịch shader. Tách lỗi driver, LMK và lỗi tệp. Không ghi đè save. |

## 5. Quy tắc kết thúc và bàn giao

- Mỗi lỗi có lệnh tái hiện, log trước và sau, EXE kiểm chứng, hash APK, thiết bị, commit, kết quả Windows, kết quả Android và giới hạn. Lưu log đã lọc thông tin đăng nhập. Báo trạng thái đạt / sai / bị chặn / chưa chạy.
- Nếu còn một mục bắt buộc chưa đạt, bản preview vẫn có thể dùng cải tiến riêng ở 11_0. Không mở 11_1 cho người chơi. Chỉ công bố phạm vi trên máy đã đo, không hứa tương thích mọi game.
- Không chờ hoàn tất đồ họa mới sửa launcher. Không dùng việc launcher hoạt động làm bằng chứng Direct3D đạt chuẩn.

## 6. Tài liệu và mốc nguồn

- [Microsoft – Bảng feature level, UAV và số mẫu](https://learn.microsoft.com/en-us/windows/win32/direct3d11/overviews-direct3d-11-devices-downlevel-intro)
- [Microsoft – D3D11_RASTERIZER_DESC1](https://learn.microsoft.com/en-us/windows/win32/api/d3d11_1/ns-d3d11_1-d3d11_rasterizer_desc1)
- [Microsoft – Bảng định dạng bắt buộc và tùy chọn FL11_1](https://learn.microsoft.com/en-us/windows/win32/direct3ddxgi/format-support-for-direct3d-11-1-feature-level-hardware)
- [Kết quả build 661](R31.4.4-FL111.md) và [tồn đọng launcher và WDK](R30.1.4-649.md).
