# PLAN-v1-VigilEngine-Learn-From-Giants-1000Games_gemini

**Created**: 2026-12-25
**Research Target**: Kế hoạch học hỏi nguyên lý kiến trúc, tương thích và tối ưu từ **Wine, Proton, Box64, FEX-Emu, Apple Rosetta 2, DXVK, VKD3D-Proton, Hangover** để mở rộng **Vigil Engine 5.0** (100% tự viết) từ *1 game (Elden Ring)* lên ***hàng ngàn game Windows*** trên mọi thiết bị Android ARM64
**Mode**: Planning · **Level**: L3-Analyze · **Type**: PLAN · **Language**: vi
**Context**: `D:\Vivo\Vigil-Engine` (`1b3dd8d`), `docs/SOLUTION-v1`, `docs/SOLUTION-v2-vigil-engine-diem-nang-cap.md` (sáng 25/12), `docs/UPGRADE-v1-VigilEngine-5.x-Max_gemini.md`, `engine/CONTRACT.md`
**Status**: Đề xuất chiến lược dài hạn (v1)
**Researcher**: Gemini (deep-research skill)

---

## Key Findings — Pyramid Principle

| # | Finding | Chi tiết | Căn cứ | Độ tin cậy |
|---|---|---|---|---|
| 1 | **Bí quyết của Wine/DXVK/Box64 cho hàng ngàn game không nằm ở vài mẹo FPS** | Nó nằm ở **4 trụ cột kỷ luật**: (1) **Conformance test suite** bắt đúng ngữ nghĩa API, (2) **Kiến trúc phân tầng sạch** (`Nt* → KernelBase → Win32`), (3) **Auto-triage theo tần suất thật** (vá 200 API nóng thay vì 9.952 API), (4) **Fallback & Driver quirk theo `vendorId/driverVersion`** (không theo tên game) | Kiến trúc thực tế của Wine, DXVK, VKD3D-Proton, FEX | CAO |
| 2 | **Nguyên tắc sắt: Học *nguyên lý*, 0% chép mã, 0% hack theo tên game** | Tuân thủ tuyệt đối `engine/CONTRACT.md` & Luật #5: đọc tài liệu công khai của Microsoft/Intel/Arm/Khronos và thiết kế lại sạch bằng C11 trong kho | `engine/CONTRACT.md`, `KE-HOACH-CLAUDE-CODE.md` | CAO |
| 3 | **Ưu tiên số 1 từ số đo sáng 25/12 (`SOLUTION-v2`)** | Mã dịch hiện chỉ có **30,5%** là đường chính (**33% là bảng tra ngược**, **23% lối phụ/hằng**, **12% đầu khối**). Tách sạch vùng mã nóng (đưa bảng tra ngược & metadata ra ngoài RX) là đòn chung có lợi cho **mọi game** | `SOLUTION-v2` Key Finding #2 & §4.1 | CAO |
| 4 | **Cần đổi cách đo "độ phủ API" từ đếm tên → test hành vi + `--check` hàng loạt** | Báo cáo tĩnh `docs/do-phu/` từng báo nhầm `xinput1_4` là stub trong khi đã nối ở `nt_gui.c:857` (`SOLUTION-v2` §2.2 #6). Phải chuyển sang **test hành vi kiểu `winetest` / `vkd3d-tests`** | `SOLUTION-v2` §2.2 #6, `CON-THIEU.md` | CAO |
| 5 | **Đa game đòi hỏi chống stutter shader & quản lý 32-bit / .NET / Media** | Game thương mại thất bại nhiều nhất ở: **shader compile hitch** (cần pre-warm + pipeline library như DXVK), **cutscene video** (Media Foundation), **C++ Redist / SxS / 32-bit (`__CxxFrameHandler3`)**, và **driver GPU khác nhau** (Mali vs Adreno vs Xclipse) | Thực tế Proton/DXVK/Wine/Winlator | CAO |
| 6 | **Lộ trình khả thi: 1 → 10 → 100 → 1.000+ game qua 4 bậc** | Không nhảy thẳng từ Elden Ring lên 1.000 game; mỗi bậc có **tập game đại diện theo engine** (DX9 32-bit, Unity, UE4/UE5, Godot, RE/FromSoft, Indie 2D) và cổng dừng rõ ràng | Thực tế mở rộng tương thích của Wine/FEX | CAO |

> **Tóm tắt một câu:** Muốn Vigil Engine 5.0 chạy được hàng ngàn game như Wine + Box64 + DXVK/VKD3D-Proton, **đừng đi vá từng game lẻ** — hãy học **cách họ xây bộ máy tổng quát** (bộ thử hành vi, phân tầng API, bảng quirk theo driver, shader state cache, persistent JIT cache gọn L1I, và quy trình cộng đồng báo lỗi ẩn danh).

---

## Mục lục

1. [Bản đồ học hỏi từ 7 "ông lớn" (0% chép mã)](#1-bản-đồ-học-hỏi-từ-7-ông-lớn)
2. [5 Trụ cột nâng cấp để tiến tới 1.000+ game](#2-5-trụ-cột-nâng-cấp-để-tiến-tới-1000-game)
3. [Những "cái bẫy" TUYỆT ĐỐI KHÔNG học theo](#3-những-cái-bẫy-tuyệt-đối-không-học-theo)
4. [Lộ trình 4 Bậc: 1 → 10 → 100 → 1.000+ game](#4-lộ-trình-4-bậc-1--10--100--1000-game)
5. [Bảng ưu tiên RICE & Chia việc Claude / Codex](#5-bảng-ưu-tiên-rice--chia-việc-claude--codex)
6. [Sơ đồ tổng hợp (UC1)](#6-sơ-đồ-tổng-hợp-uc1)
7. [Sources & Document Lineage](#7-sources--document-lineage)

---

## 1. Bản đồ học hỏi từ 7 "ông lớn" (Chỉ học nguyên lý & kỷ luật)

| Dự án tham chiếu | Họ làm giỏi nhất điều gì cho hàng ngàn game? | Bài học cụ thể áp dụng vào Vigil Engine 5.0 | Tệp đích trong `Vigil-Engine` |
|---|---|---|---|
| **Wine / Proton** | 1) **Phân tầng chuẩn:** mọi Win32 API (`kernel32`, `kernelbase`) chỉ là vỏ mỏng gọi xuống `Nt*` → không viết trùng logic 2 nơi.<br>2) **`winetest` conformance suite:** hàng nghìn assert nhỏ kiểm tra từng mã `LastError`, edge-case `SEH`, `COM`, `pipe`, `file`.<br>3) **Đồng bộ in-process (`esync`/`fsync`/`ntsync`):** giảm context switch qua server. | - Gom các hàm trùng giữa `nt_core*`, `nt_them_nhan*` về 1 lõi `Nt*` duy nhất.<br>- Xây **bộ test hành vi** thay cho đếm tên tĩnh `docs/do-phu/` (tránh báo nhầm như `xinput1_4`).<br>- Giữ đồng bộ 100% trong tiến trình (ưu thế sẵn có của 5.0 — không cần `wineserver`!).<br>- Bổ sung dần **SxS / registry chuẩn / Media Foundation cutscene fallback** (phát hoặc skip an toàn, không crash!). | `engine/nt_core*.c`<br>`engine/nt_seh.c`<br>`engine/nt_mf*.c`<br>`engine/guest/*`<br>`tools/dophu.py` |
| **Box64** | 1) **DynaCache** lưu mã dịch ra đĩa với khóa băm chặt (`build_id + env flags`) để tránh dùng nhầm cache cũ.<br>2) **Quản lý self-modifying code** (khóa trang + kiểm hash + `membarrier` đồng bộ nhân).<br>3) **Preset hành vi rõ ràng** (`STRONGMEM`, `SAFEFLAGS`, `BIGBLOCK`) cho từng nhóm app mà không sửa mã. | - Mở rộng `cpu.cache` thành **`cpu.anhxa`** (file-backed RX clean pages, bỏ được khi thiếu RAM, 0 swap) kèm khóa hash gồm cả version engine + tập flags!<br>- Giữ chặt **kiểm tra bảo vệ trang 2 lần** & test stress đa luồng ≥900 lượt cho mọi thay đổi `jit.c`.<br>- Chuẩn hóa hồ sơ **`toi-uu.txt`** cho từng loại game (nhẹ/32-bit/nặng/thiếu RAM). | `engine/jit.c`<br>`engine/jit_cache.c`<br>`engine/toi_uu.c` |
| **FEX-Emu** | 1) **Kỷ luật test từng lệnh x86/SSE/AVX** tự động trên ARM64 thật.<br>2) **TSO & alignment quirk handler** sạch cho các CPU ARM64 khác nhau (kể cả `SIGBUS` / `LRCPC` / `LRCPC2` / `LRCPC3`).<br>3) **Code cache & lazy block loading** giúp giảm giật khi mới vào map. | - Mở rộng `tests/cpu_diff.c` & `tests/tso_thu.c` phủ đủ biên **SSE4.2 / POPCNT / BMI / F16C / AES / AVX** (khi thêm) + test unaligned atomic trên mọi SoC.<br>- Dùng `jit_drop` + clean eviction khi cache phình.<br>- Thêm **`SIGBUS` unaligned atomic slow-path** hoàn chỉnh cho mọi game cũ/mới (nhiều game x86 truy cập atomic lệch hàng!). | `engine/jit.c`<br>`engine/tests/cpu_diff.c`<br>`engine/tests/tso_thu.c` |
| **Apple Rosetta 2** | **Sinh mã cực gọn, cực thân thiện I-cache & branch predictor** — không phức tạp hóa những chỗ CPU tự xử lý tốt (nhớ câu của Dougall Johnson). | - **Đòn lớn nhất từ `SOLUTION-v2`:** Hiện **33%** vùng mã dịch là bảng tra ngược, **23%** là lối phụ/hằng, **12%** là đầu khối — **chỉ 30,5% là đường chính!**<br>- Tách sạch **3 vùng** (đường chính riêng, lối phụ riêng, bảng tra ngược/metadata ngoài RX) để co mã nóng từ **5.001 trang → ~449 trang** (số đo thật sáng 25/12!).<br>- Bắt buộc đo **cả `main` lẫn `workers`** sau mỗi thay đổi `jit.c`. | `engine/jit.c` |
| **DXVK** | 1) **State Cache + Graphics Pipeline Library (GPL)** triệt tiêu khựng biên dịch shader lần đầu.<br>2) **Memory Suballocator** chia pool theo kích thước + tự defrag/trim.<br>3) **Extension negotiation mềm dẻo** (tự hạ cấp gọn trên Vulkan 1.1/1.2/1.3, không đòi cứng 1.4). | - Gắn **GPL / pre-warm shader** vào `gpu.cache` & `gpu.dungnen` (nếu driver có `VK_EXT_graphics_pipeline_library`, **không** bắt buộc).<br>- Giữ chiến lược `mem.motban` + pool sizing động theo `MemAvailable` (4/6/8/12 GB RAM).<br>- Đảm bảo **mọi ext mới** (`local_read`, `descriptor_buffer`, `AFRC`, `present_wait2`) đều có đường lui sạch trên driver thiếu ext. | `engine/d3d_vk.c`<br>`engine/d3d_gfx.c`<br>`engine/d3d_spvopt.c` |
| **VKD3D-Proton** | 1) **GPU-driven `ExecuteIndirect` bằng compute shader** (tránh stall CPU giữa khung).<br>2) **Bảng quirk theo `(vendorId, driverVersion)`**, không theo tên game.<br>3) **D3D12 conformance tests (`test_vkd3d`)** chặt từng tính năng nhỏ. | - Phát triển tiếp **`help_code` compute shader** có sẵn trong `nt_d3d12.c` để thay `OP_HOLE` wait.<br>- Thêm **`driver_quirks.c`** dò theo `(vendorId, deviceId, driverVersion)` (ví dụ: *Mali-G1-Ultra tắt `VARIABLE_DESCRIPTOR_COUNT` trên `descriptor_buffer`*, *driver không có `pipelineStatisticsQuery` trả `S_OK` với số 0*).<br>- Mở rộng `guest/d12.cpp` theo mô hình test nhỏ-nhiều-ca của `vkd3d`. | `engine/nt_d3d12.c`<br>`engine/d3d_vk.c`<br>`engine/guest/d12.cpp` |
| **Hangover** | **Tư duy mô-đun & đường lui an toàn:** chạy xen kẽ từng phần, giữ ranh giới ABI rõ ràng giữa x86 và ARM64. | - Giữ ranh giới sạch trong Vigil PC (`r12/engine5`): người dùng chọn **Engine 5.0 vs Wine+Box64 theo từng game**, mặc định an toàn là Wine+Box64 cho tới khi 5.0 vượt ngưỡng trên ≥10 game đa thể loại. | `android/`<br>`engine/CONTRACT.md` |

---

## 2. 5 Trụ cột nâng cấp để tiến tới 1.000+ game

### Trụ cột A — "Auto-Triage" API thay vì vá mù 9.952 hàm (Quy luật Pareto 80/20)
Học cách Wine & Proton phủ 10.000+ game: **không bao giờ cố viết hết 19.288 export Windows** — 80% game chỉ gọi lặp lại ~500–800 hàm cốt lõi của `kernel32`, `ntdll`, `user32`, `ucrtbase`, `d3d11`, `d3d12`, `dxgi`, `ole32`, `xinput`.
1. Nâng cấp `./build/vigil-run --check <folder-games>` thành **quét hàng loạt (batch scanner)** trên 20–50 game phổ biến (từ Unity, UE4, UE5, Godot, Source, RE Engine, FromSoft, Indie 2D/3D).
2. Xuất bảng xếp hạng: **Hàm/COM method còn thiếu × Số game cần × Có crash nếu trả lỗi không**.
3. Chỉ viết **top 20–30 mục đứng đầu mỗi tuần**, mỗi hàm kèm 1 bài kiểm hành vi trong `engine/guest/*`.
4. **Sửa ngay `tools/dophu.py`** để nhận diện đúng hàm đã ánh xạ qua file khác (loại bỏ lỗi báo giả như `xinput1_4`!).

### Trụ cột B — Bộ kiểm thử hành vi đa tầng (Conformance Matrix)
```
Lớp 1 (CPU / TSO — chạy mỗi commit)
  • cpu_diff.c (x86/SSE/FPU/x87 vs phần cứng) + tso_thu.c (MP, SB, 2+2W, WRC, atomics)
  • Stress self-modifying code đa luồng ≥ 900 lượt (bài học từ VigilPC-R11!)
Lớp 2 (Windows API — kiểu winetest)
  • Tách rõ lỗi "môi trường PC/qemu thiếu font/fork" vs "lỗi thật trên Android" (nhắc nhở của SOLUTION-v2 #10!)
  • Bổ sung test COM lifecycle, SEH unwinding (__CxxFrameHandler3 x86), Pipe, SxS, Locale/NLS, Media cutscene
Lớp 3 (Graphics / Vulkan — kiểu vkd3d-tests + Khronos Validation)
  • Bắt buộc chạy Khronos Validation Layer = 0 ERROR cho d8/d9/d10/d11/d12/dstorage trên máy thật
  • Test pixel diff (PSNR/SSIM) ở cả 2 chế độ: GPU có BC và GPU không BC (giả lập Mali)
Lớp 4 (Soak & Thermal — kiểu Proton QA)
  • Chơi/treo cảnh thật 30 phút không leak VRAM, không crash, ghi fps/1% low/skin °C/RAM+swap
```

### Trụ cột C — Thư viện Quirk Driver đa SoC (`engine/d3d_quirks.c`)
Thay vì `if (strcmp(exe, ...))` (vi phạm luật #1!), lập bảng dựa trên **`VkPhysicalDeviceProperties` + `VkPhysicalDeviceDriverProperties`**:
- **Mali / Immortalis (Arm):** tắt `VARIABLE_DESCRIPTOR_COUNT` khi dùng `descriptor_buffer`; fallback `VK_KHR_vertex_attribute_divisor`; xử lý `pipelineStatisticsQuery=0` trả `S_OK` (0); xử lý `vertexPipelineStoresAndAtomics=0`; ưu tiên `BC→ETC2/EAC/ASTC` khi `gpu.astc` bật; tận dụng `dynamic_rendering_local_read`.
- **Adreno (Qualcomm / Turnip):** probe `BC` native (không tốn compute decode!); probe `VK_EXT_map_memory_placed`; kiểm tra `subgroup` & `robustness2` quirk riêng theo `driverVersion`.
- **Xclipse (Samsung/AMD):** probe `BC` native, `descriptor_buffer`, `depth_clip_control` & shader wave64/wave32.
- **Mọi máy có trang 16 KB (Android 15/16/17 mới):** giữ test căn `16 KB` tự động trong CI.

### Trụ cột D — Hiệu năng bền vững & Không stutter (Bổ sung đúng theo `SOLUTION-v2`)
1. **Tách 3 vùng mã trong `jit.c` (`HOT_RX` / `COLD_RX` / `META_DATA`)**: theo đúng số đo sáng 25/12 (**5.001 trang → 449 trang** nếu xếp liền!) — mang lại lợi ích cho **mọi game lớn** có hàng nghìn khối nóng (profile phẳng).
2. **Giữ bảng tra `RLOOK` 17-bit** (theo kết quả bác bỏ của `SOLUTION-v2` #1 & #3 — **không** thu về 15-bit!).
3. **Shader pre-warm & GPL (`VK_EXT_graphics_pipeline_library`)**: giảm khựng khi bước vào vùng mới của game Unity/UE4/UE5.
4. **Kiểm soát 2 lệnh khóa nóng (`5,2%` + `3,6%` main CPU ở `SOLUTION-v2`)**: thêm đo contention cache line (`raw-stall-backend-atomic` / cross-core bounce) để giảm tranh chấp chung cho mọi game đa luồng.
5. **Adaptive Global Budget theo RAM máy**: tự động chia hạn mức `Game + VRAM + Code Cache + Shader Cache` cho máy **4 GB / 6 GB / 8 GB / 12 GB / 16 GB** (không mặc định theo mỗi máy 12 GB!).
6. **Xử lý Cutscene / Video & Audio bền vững**: game không được crash khi thiếu codec WMV/VC-1/HE-AAC — phải báo `EOF` sạch hoặc skip frame an toàn kèm log.

### Trụ cột E — Cộng đồng & Hệ thống báo cáo ẩn danh (Game Compatibility DB)
Học **ProtonDB** và **Box64 issue template**:
- Thêm nút **"Xuất báo cáo tương thích"** (opt-in, hoàn toàn offline/chia sẻ tay — không tự gửi mạng!): chỉ chứa JSON nhỏ gồm:
  - `(engine_version, android_api, page_size, gpu_vendor, gpu_name, vk_api, vk_extensions_hash, missing_imports[], missing_com_guids[], fps_avg, fps_p5, ram_peak_mb, skin_temp_c, crash_offset)`.
- Từ đó cộng đồng/chủ dự án có thể gộp hồ sơ tương thích giống ProtonDB (Gold / Silver / Bronze / Broken) và **ưu tiên vá đúng thứ nhiều game cần nhất**.

---

## 3. Những "cái bẫy" TUYỆT ĐỐI KHÔNG học theo

| Bẫy thường gặp | Vì sao phải tránh | Thay bằng gì? |
|---|---|---|
| **Hardcode quirk theo tên file `.exe`** | Phá vỡ Luật #1; bản update/mod/game cùng engine khác tên vẫn hỏng | Quirk theo `(vendorId, driverVersion)` & feature probe lúc chạy |
| **Chép mã Wine/Box64/DXVK/VKD3D** | Vi phạm `CONTRACT.md` #5 & rủi ro giấy phép LGPL | Đọc spec công khai, tự viết sạch + giữ test hành vi |
| **Đoán mặc định từ PC/qemu/lavapipe** | Bỏ lọt `SUBOPTIMAL`, `mem.thang`, `STLUR`, lỗi `proc/chu_32` khác môi trường | A/B xen kẽ `A→B→B→A` cùng `skin °C` trên điện thoại thật |
| **Hạ TSO hoặc bỏ rào mù để lấy FPS ảo** | Gây crash/treo ngẫu nhiên trên các game đa luồng nặng | Giữ TSO chuẩn, chỉ tối ưu có chứng minh bằng `tso_thu.c` trên chip thật |
| **Vá mù 9.952 hàm API ít dùng** | Đốt hàng năm trời mà không giúp thêm game nào | Batch `--check` trên kho game đại diện → vá đúng top 20–30 hàm nóng |
| **Ghi thẳng `HOST_VISIBLE` không kiểm `cached` vs `WC`** | Dính phạt tốc độ 5–7× (như `VIGIL_DESC_BUFFER` ở Vigil PC) | Phân loại rõ `STREAM_WO` vs `READBACK` vs `LIVE` |

---

## 4. Lộ trình 4 Bậc: 1 → 10 → 100 → 1.000+ game

```
BẬC 1: 1 → 5 game đại diện       BẬC 2: 5 → 20 game           BẬC 3: 20 → 100 game        BẬC 4: 100 → 1.000+ game
(Tuần 1–3)                       (Tháng 1–2)                  (Tháng 3–4)                 (Tháng 5+)
───────────────────────────      ──────────────────────       ──────────────────────      ──────────────────────────
• Tách 3 vùng mã JIT             • Chạy batch --check         • Thêm GPL shader +         • Compatibility DB kiểu
  (5.001 → ~449 trang!)            20 game (Unity/UE4/          d3dcompiler_47 đầy đủ       ProtonDB (opt-in JSON)
• Fix Validation = 0 err           DX9/DX11/DX12/32-bit)        (D3DAssemble/Linker)      • Tự chọn preset theo RAM
• Sửa dophu.py + CI test         • Hoàn thiện __CxxFrame-     • Media cutscene fallback     & SoC (4/6/8/12/16 GB)
  tách rõ PC vs Android            Handler3 + msvcp 32-bit      + WMV/H.264 edge-cases    • Thử nghiệm .NET/Mono
• d3d_quirks.c theo driver       • Test trên ít nhất 1 máy    • Test đủ Mali + Adreno       nếu nhu cầu cao
• Khóa: Elden Ring (DX12)          Snapdragon/Adreno            + Xclipse (đa SoC)        • Cân bằng pin/nhiệt dài
  + 1 DX9 32b + 1 Unity DX11     • Cổng: ≥ 14/20 game playable• Cổng: ≥ 70/100 game boot  • Hàng trăm bài winetest
```

---

## 5. Bảng ưu tiên RICE & Chia việc Claude / Codex

| Hạng | Việc | R | I | C | E (ngày) | RICE | Giao cho |
|---|---|---|---|---|---|---|---|
| **1** | Sửa `tools/dophu.py` (không báo giả stub như `xinput1_4`) + tách lỗi môi trường PC khỏi Android trong `run.sh` | 10 | 3 | 95% | 0,5 | **57,0** | Codex |
| **2** | Khung `engine/d3d_quirks.c` theo `(vendorId, driverVersion)` + chạy Khronos Validation = 0 ERROR | 10 | 4 | 90% | 1,5 | **24,0** | Claude |
| **3** | **Tách 3 vùng mã trong `jit.c`** (bỏ bảng tra ngược 33% & metadata khỏi vùng mã nóng: `5.001 → ~449 trang`!) | 10 | 5 | 85% | 3,0 | **14,2** | Claude |
| **4** | Batch `--check` scanner trên 20 game đại diện + xếp hạng Top 30 API thiếu thật | 10 | 4 | 90% | 2,0 | **18,0** | Codex |
| **5** | `cpu.anhxa` (file-backed RX clean cache) kèm khóa hash version + flags chặt kiểu DynaCache | 9 | 3 | 80% | 2,5 | **8,6** | Claude |
| **6** | `SIGBUS` unaligned atomic fallback + hoàn thiện `ExecuteIndirect` compute (`help_code`) | 9 | 4 | 75% | 3,5 | **7,7** | Claude |
| **7** | `VK_EXT_graphics_pipeline_library` (tùy chọn khi driver có) + pre-warm shader cache | 9 | 4 | 75% | 4,0 | **6,8** | Claude |
| **8** | Media cutscene safe fallback + 32-bit (`__CxxFrameHandler3`, `msvcp140`) + `d3dcompiler_47` | 8 | 4 | 70% | 6,0 | **3,7** | Codex |
| **9** | Nút xuất JSON báo cáo tương thích opt-in (kiểu ProtonDB) + preset RAM 4/6/8/12/16 GB | 8 | 3 | 85% | 2,5 | **8,2** | Codex |

---

## 6. Sơ đồ tổng hợp (UC1)

```
     ╔══════════ VIGIL ENGINE 5.0 → 1.000+ GAME (HỌC TỪ CÁC ÔNG LỚN) ══════════╗
     ║  Luật cứng: 0% chép mã | 0% hack tên game | 100% probe năng lực runtime ║
     ╚══════════════════════════════════╤══════════════════════════════════════╝
                                        │
   ┌──────────────────┬─────────────────┼─────────────────┬──────────────────┐
   ▼                  ▼                 ▼                 ▼                  ▼
[Wine / Proton]    [Box64 / FEX]    [Rosetta 2]      [DXVK / VKD3D]     [Hangover / DB]
• Phân tầng Nt*    • Cache hash     • Tách 3 vùng    • GPL/State cache  • Chọn engine
• winetest hành vi   chặt + anhxa     (5001→449 tr.) • d3d_quirks.c       theo từng game
• Batch --check    • Test từng lệnh • Bỏ meta khỏi     theo driver      • JSON opt-in
  Pareto 80/20     • SIGBUS atomic    L1I/iTLB       • Compute Indirect   kiểu ProtonDB
   └──────────────────┴─────────────────┼─────────────────┴──────────────────┘
                                        ▼
        ┌──────────────────────────────────────────────────────────────┐
        │  LỘ TRÌNH:  1 game → 5 game → 20 game → 100 → 1.000+ game    │
        │  Cổng cứng: Validation 0 err • TSO 0 fail • Đa SoC           │
        └──────────────────────────────────────────────────────────────┘
```

---

## 7. Sources & Document Lineage

### Source 1: Local
- [SOLUTION-v2-vigil-engine-diem-nang-cap.md](file:///D:/Vivo/Vigil-Engine/docs/SOLUTION-v2-vigil-engine-diem-nang-cap.md) — **cập nhật 07:13 sáng 25/12** (`30,5%` đường chính / `33%` bảng tra ngược, `5.001 → 449 trang`, đính chính `XInput`/`gate_light`/`RLOOK 17-bit`/`sched_setaffinity`).
- [UPGRADE-v1-VigilEngine-5.x-Max_gemini.md](file:///D:/Vivo/Vigil-Engine/docs/UPGRADE-v1-VigilEngine-5.x-Max_gemini.md) — bản đặc tả dòng code trước đó.
- [engine/CONTRACT.md](file:///D:/Vivo/Vigil-Engine/engine/CONTRACT.md) — luật không chép mã.

### Source 2: External References (nguyên lý công khai)
- Wine Conformance Test Suite (`winetest`), Box64 DynaCache (`box86.org`), FEX-Emu (`fex-emu.com`), Apple Rosetta 2 (*Why is Rosetta 2 fast?*, Dougall Johnson), DXVK State Cache & GPL, VKD3D-Proton driver quirk model, Hangover modularity, ProtonDB compatibility model.

### Document Lineage
| Version | Document | Focus | Status |
|---|---|---|---|
| v1 | `UPGRADE-v1-VigilEngine-5.x-Max_gemini.md` | Tối ưu sâu cho Elden Ring (cần đọc cùng các đính chính trong `SOLUTION-v2`) | Bổ sung |
| v2 | `SOLUTION-v2-vigil-engine-diem-nang-cap.md` | Số đo buổi sáng 25/12 & đính chính phản biện chéo | Hiện hành (số đo) |
| **v1** | **`PLAN-v1-VigilEngine-Learn-From-Giants-1000Games_gemini.md`** | **Chiến lược dài hạn mở rộng 1 → 1.000+ game học từ Wine/Box64/FEX/Rosetta/DXVK/VKD3D/Hangover** | **Hiện hành** |
