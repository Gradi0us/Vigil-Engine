# BO-SUNG-v1: Kiểm Toán Phần Thiếu & Lỗi Thực Tế Của Vigil Engine 5.0 (API, Driver, CPU, Android)

**Created**: 2026-12-24
**Research Target**: Rà soát toàn diện những gì **Vigil Engine 5.0** còn thiếu hoặc lỗi so với driver Mali-G1 Ultra thật, Windows API, Android 17 / SELinux và đối chiếu kinh nghiệm thực tế từ **Vigil PC R11**
**Mode**: Planning · **Level**: L3-Analyze · **Type**: RESEARCH (tài liệu bổ sung cho `KE-HOACH-CLAUDE-CODE.md` & `CON-THIEU.md`) · **Language**: vi
**Context**: `D:\Vivo\Vigil-Engine` (`db585d4` + working tree), `D:\Vivo\ve-codex` (`8bf8217`), `android/out/{thu1.txt, tk.txt, clock.log, vk.json}`, `docs/do-phu/*.md` (65 DLLs), và bài học thực tế từ `D:\Vivo\VigilPC-R11`
**Status**: Tài liệu bổ sung sẵn sàng để nạp vào kế hoạch & chia việc cho Claude / Codex
**Researcher**: Gemini (deep-research skill)

---

## Key Findings — Pyramid Principle

| # | Finding | Chi tiết | Bằng chứng | Độ tin cậy |
|---|---|---|---|---|
| 1 | **Tiến độ nền rất tốt nhưng còn cụm lỗi lõi trên máy thật** | Trong app (`tk.txt`, Vivo V2502A / Android 17 / kernel `6.12.81-4k`) đã đạt **55/60** (`proc`, `snd`, `d11`, `d10_32`, `d11_32` còn SAI); chạy shell đầy đủ (`thu1.txt`) còn lộ thêm **`d12` (15 sai), `d9`/`d9_32` (crash `0x50`), `dstorage` (6 sai), `msvc` (crash), `pad`, `seh`, `sys`** | `android/out/tk.txt`, `android/out/thu1.txt` | CAO |
| 2 | **3 lỗi thật trong `engine/d3d_vk.c` khi chạy trên Mali-G1-Ultra MC12** | (1) `:105` chỉ hỏi `VK_EXT_vertex_attribute_divisor` trong khi Mali chỉ có **`VK_KHR_vertex_attribute_divisor`**; (2) `:531` chặn cứng `LAZILY_ALLOCATED_BIT` (mất MemoryType 2); (3) `:532` ưu tiên `coherent` (Type 0 uncached/WC) hơn `cached` (Type 1) → nguy cơ chậm **5–7×** như `VIGIL_DESC_BUFFER` ở Vigil PC | `engine/d3d_vk.c:105,530-536`, `android/out/vk.json` | CAO |
| 3 | **Mali-G1-Ultra thiếu 8 tính năng/ext D3D11/12 PC nhưng có 6 ext rất mạnh chưa bật** | Thiếu: `BC`, `pipelineStatisticsQuery`, `vertexPipelineStoresAndAtomics`, `shaderFloat64`, `depthBounds`, `sparseBinding`, `fillModeNonSolid`, `depth_clip_control`. Có sẵn nhưng chưa dùng: `dynamic_rendering_local_read`, `image_compression_control (+swapchain)`, `descriptor_buffer`, `maintenance5/6/7`, `present_wait2`, `ray_query` | `android/out/vk.json`, `engine/d3d_vk.c:99-128` | CAO |
| 4 | **Độ phủ API thực tế: `9.336 / 19.288` (`48,4%`), thiếu `9.952` hàm + nhiều stub ngầm** | Khác với con số "13.372 tên hàm" (có alias/stub), 65 báo cáo trong `docs/do-phu/` chỉ có **9.336** hàm đã có. Nặng nhất: `ntdll`, `ucrtbase`, `setupapi`, `gdi32`, `rpcrt4`, `ole32`; đặc biệt **`xinput1_4` có 7/7 tên nhưng cả 7 mới trả hằng số!** | `docs/do-phu/*.md` (65 tệp) | CAO |
| 5 | **Lệch nặng ở `d3d12` / `d3d11` / `d3dcompiler_47` / `COM`** | `d12` hỏng 15 mục (`UAV/SRV`, `ClearUAVFloat`, `6 lớp & mip`, `ảnh đặt chồng`, hộp DXBC, `ExecuteIndirect` chờ GPU); `d3dcompiler_47` thiếu `D3DAssemble`/`D3DCreateLinker`/`D3DDecompressShaders`; `nt_them_cuaso2_ole.c` có 21 `E_NOTIMPL`, `nt_com.c` 17, `nt_d3d12.c` 8, `nt_d3d11.c` 7 | `thu1.txt`, `docs/do-phu/`, static scan | CAO |
| 6 | **Tử huyệt hiệu năng CPU của 5.0 chưa sửa** | Ở chế độ TSO chặt mặc định, bài **`gọi hàm đệ quy` chậm gấp 2,5× Vigil PC (`0,356 s` vs `0,144 s`)** và **gấp 2× chế độ lỏng (`0,175 s`)** — cực nguy hiểm cho game thật gọi hàm liên tục | `docs/THONG-KE-TOI-UU.md` §5 | CAO |
| 7 | **Bẫy Android/SELinux đã xác nhận trên Vivo V2502A** | `PAGEMAP_SCAN` & `uclamp` & `sched_setaffinity` (từ `run-as`) bị chặn; `mTHP 64 KB` không được cấp (`4.567/4.567` mapping 4 KB trong Vigil PC); `/sys/module/mali_kbase/parameters/large_page_conf` không mở được; ADB dùng **`-P 5041`** | `thu1.txt`, `VigilPC-R11/.vigil/q73.smaps`, `AGENTS.md` | CAO |

> **Tóm tắt một câu:** Vigil Engine 5.0 **đã chứng minh khả năng dựng và chạy 55/60 bài tự kiểm ngay trên Vivo V2502A**, nhưng để chạy được **game thương mại thật** (đặc biệt DX11/DX12/tay cầm/nhập DLL) cần ưu tiên vá **3 nhóm gốc rễ**: (1) cụm lỗi runtime đang FAIL trên máy (`d12`, `d11`, `d10`, `d9`, `dstorage`, `proc`, `snd`, `pad`, `msvc`, `seh`, `sys`), (2) ánh xạ đúng **capability & memory type của Mali-G1-Ultra** trong `d3d_vk.c`, và (3) vá **API/stub thật sự chặn game** (`xinput1_4`, `WLDAP32`, `setlocale/NLS`, `d3dcompiler_47`, `COM`) kèm tối ưu **`call/ret` TSO chặt** trong `jit.c`.

---

## Mục lục

1. [Ảnh chụp lỗi thật trên Vivo V2502A (`tk.txt` & `thu1.txt`)](#1-ảnh-chụp-lỗi-thật-trên-vivo-v2502a)
2. [Ma trận Driver Vulkan Mali-G1-Ultra MC12 (`vk.json` vs `d3d_vk.c`)](#2-ma-trận-driver-vulkan-mali-g1-ultra-mc12)
3. [Kiểm toán độ phủ Windows API (`docs/do-phu/` — 65 DLLs)](#3-kiểm-toán-độ-phủ-windows-api)
4. [Các điểm `E_NOTIMPL` / Stub / Thiếu sót COM & Shader](#4-các-điểm-e_notimpl--stub--thiếu-sót-com--shader)
5. [Lỗ hổng CPU JIT, TSO, và Android/SELinux](#5-lỗ-hổng-cpu-jit-tso-và-androidselinux)
6. [Bảng bổ sung còn thiếu so với `KE-HOACH-CLAUDE-CODE.md` & `ve-codex`](#6-bảng-bổ-sung-cho-ke-hoach-claude-code-và-ve-codex)
7. [INVERSION — 3 giả định cần chỉnh lại](#7-inversion--3-giả-định-cần-chỉnh-lại)
8. [Ưu tiên xử lý (RICE) & Thứ tự giao việc cho Claude / Codex](#8-ưu-tiên-xử-lý-rice--thứ-tự-giao-việc)
9. [Góc nhìn & Quy mô (UC5 + Maturity Ladder)](#9-góc-nhìn--quy-mô)
10. [Sơ đồ tổng hợp (UC1)](#10-sơ-đồ-tổng-hợp)
11. [Sources, Lineage & Token Summary](#11-sources-lineage--token-summary)

---

## 1. Ảnh chụp lỗi thật trên Vivo V2502A

**Môi trường đo (`tk.txt`, 19:57 ngày 24/12/2026):** `vivo V2502A`, **Android 17 (API 37)**, **Mediatek MT6993 (Dimensity 9500)**, **Mali-G1-Ultra MC12**, kernel `6.12.81-android16-6-g653286294e02-abogki584972954-4k`, trang nhớ `4096 byte`, 8 nhân.

| Nhóm | Bài thử | Kết quả `tk.txt` (app) | Kết quả `thu1.txt` (shell) | Chi tiết lỗi / Chẩn đoán gốc |
|---|---|---|---|---|
| **P0 Đồ hoạ DX12** | `d12` | đạt (sau khi sửa?) | **SAI (15 lỗi)** | `UAV, SRV gốc và hằng gốc: 32 ô sai`; `ClearUnorderedAccessViewFloat: 00000000 cần ff0080ff`; `6 lớp và mip: 629 ô sai`; `ảnh đặt chồng 1 & 2: 00000000`; `không thấy mã shader trong hộp DXBC`; `shader dùng tài nguyên không có trong root signature`; `ExecuteIndirect` chờ GPU |
| **P0 Đồ hoạ DX11** | `d11` / `d11_32` | **SAI (mã 1)** | **SAI (5 lỗi)** | `tessellation thống kê: 0/13`; `stream 0 ra buffer 0: 0/20`; `stream 1 ra buffer 1: 0/101`; `SO_STATISTICS_STREAM0/1: 0/1, 0/9` → **Mali không có `pipelineStatisticsQuery` (`0.0`)** + kiểm tra `geometryStreams` / transform feedback stream 1! |
| **P0 Đồ hoạ DX10** | `d10` / `d10_32` | `d10` đạt / `d10_32` **SAI** | **SAI (1 lỗi)** | `SAI trộn màu` (blend state / dual-source hoặc format blend trên Mali) |
| **P0 Đồ hoạ DX9** | `d9` / `d9_32` | đạt | **SAI (mã 5, crash)** | `ngoại lệ c0000005 ... đọc địa chỉ 0x50` (`d9_32.exe+0x3feb`) — null-pointer dereference! |
| **P0 DirectStorage** | `dstorage` | đạt | **SAI (6/34 lỗi)** | `tệp tới buffer của GPU`, `tệp tới một vùng của ảnh`, `bộ nhớ tới buffer`, `dữ liệu tự giải nén tới buffer`, `đo: cách thường đúng dữ liệu` → lỗi đồng bộ/barrier hoặc copy trên Mali |
| **P0 Tiến trình / Pipe** | `proc` | **SAI (mã 1)** | **SAI (21/76 lỗi)** | `CreateNamedPipe` (`LastError 5`), `quá số bản`, `khách nối vào` (`LastError 6`), `thông điệp 1/rỗng` → lỗi đường ống / quyền dưới Android |
| **P0 Hệ thống** | `sys` | đạt | **SAI (4/307 lỗi)** | `NtCreateNamedPipeFile không tên` (`LastError 127`), `mở đầu kia theo handle`, `ghi/đọc qua ống`, `đầu kia đóng` (`LastError 6`) |
| **P0 Âm thanh** | `snd` | **SAI (mã 6)** | **SAI (6/122 lỗi)** | `mỗi 10 ms một event`, `IAudioClock chạy đúng giờ thật`, `lượng tiếng đã ghi khớp thời gian`, `con trỏ ghi đi trước con trỏ phát`, `con trỏ phát đúng giờ thật` → **đã sửa ở `snd.c`, nhưng `tests/snd_clock.c` còn lỗi link `wow_on` (`clock.log`)** |
| **P1 C++ / SEH** | `msvc` | đạt | **SAI (mã 3, crash)** | Crash ngay trong `msvc` (`rsp=00000074e617dbc8`) — cần kiểm tra lại sau khi đồng bộ `nt_seh.c` / `jit.c` |
| **P1 SEH** | `seh` | đạt | **SAI (1/40 lỗi)** | `SAI __fastfail: mã thoát 0xC0000409` |
| **P1 Tay cầm** | `pad` | đạt | **SAI (mã 1)** | `HỎNG dòng 60: !IDirectInput8_CreateDevice(di, &pad_guid, &j, NULL)` — chưa có thiết bị ảo/joystick mặc định khi không cắm tay cầm! |
| **P2 Cảnh báo driver** | *(nhiều bài)* | — | log spam | `Could not open module param file '/sys/module/mali_kbase/parameters/large_page_conf'` (từ driver Mali trên Android 17) |

---

## 2. Ma trận Driver Vulkan Mali-G1-Ultra MC12

Trích trực tiếp từ `D:\Vivo\Vigil-Engine\android\out\vk.json` đối chiếu với `D:\Vivo\Vigil-Engine\engine\d3d_vk.c`:

### 2.1 Queue Family & Memory Types (RẤT QUAN TRỌNG)

| Mục | Giá trị thật trên Mali-G1-Ultra MC12 | Hành vi hiện tại của `d3d_vk.c` | Vấn đề / Việc cần sửa |
|---|---|---|---|
| **Queue Family** | **1 họ duy nhất**, `flags = 23` (`GFX\|CMP\|XFER\|PROTECTED`), **`queueCount = 2`** | Hỗ trợ nhưng chưa test 2 queue cùng họ trên máy thật | Xác nhận không giả định `computeQueueFamily != graphicsQueueFamily` |
| **MemoryType 0** | `flags = 7` (`DEVICE_LOCAL \| HOST_VISIBLE \| HOST_COHERENT`) — uncached/WC | `:532` (`MEM_GPU && direct`) và `:535` (`MEM_LIVE`) **chọn Type 0 trước** | **Cảnh báo đỏ:** Ghi từ CPU x86 dịch xuống uncached/WC chậm **5–7×** (đã chứng minh ở `VigilPC-R11` sáng 24/12!) |
| **MemoryType 1** | `flags = 11` (`DEVICE_LOCAL \| HOST_VISIBLE \| HOST_CACHED`) — **cached, non-coherent** | Chỉ ưu tiên ở `MEM_READBACK` | Nên dùng **Type 1 + `vkFlushMappedMemoryRanges`** cho descriptor buffer/CPU-written heap & shadow buffer |
| **MemoryType 2** | `flags = 17` (`DEVICE_LOCAL \| LAZILY_ALLOCATED`) | **`:531` trả `-1` (loại bỏ hoàn toàn!)** | Mất lợi thế lớn nhất của GPU tile-based: transient depth/stencil/MSAA attachments không tốn DDR khi giữ trên tile! |
| **MemoryType 3** | `flags = 33` (`DEVICE_LOCAL \| PROTECTED`) | Loại bỏ (đúng) | Giữ nguyên |

### 2.2 Features THIẾU trên Mali-G1-Ultra (phải có fallback/emulation rõ ràng)

| Feature / Extension | `vk.json` | Tác động game D3D11/12 | Trạng thái trong `d3d_vk.c` |
|---|---|---|---|
| `textureCompressionBC` | `0.0` (KHÔNG) | Mọi game DX11/12 dùng BC1–BC7 | Có `d3d_bc.c` (compute decode) — cần đo RAM & `gpu.astc` |
| `pipelineStatisticsQuery` | `0.0` (KHÔNG) | **`d11`/`d11_32` đang FAIL!** Game đọc stat bị lỗi nếu trả fail | Trả `S_OK` với số `0` hợp lệ (đã ghi ở `ve-codex/VIEC-CODEX.md` #4) |
| `vertexPipelineStoresAndAtomics` | `0.0` (KHÔNG) | Chặn FL11_1 cứng; shader VS/DS/GS có UAV sẽ lỗi | Cần cảnh báo & xử lý graceful (không crash tạo pipeline) |
| `shaderFloat64` | `0.0` (KHÔNG) | HLSL `double` không chạy natively | Chưa có emulation FP64 (`CON-THIEU.md` §2) |
| `depthBounds` | `0.0` (KHÔNG) | `OMSetDepthBounds` (D3D12) | Cần fallback no-op + log |
| `sparseBinding` | `0.0` (KHÔNG) | Tiled resources / Resident Streaming | Trả capability `TIER_0` chuẩn |
| `fillModeNonSolid` | `0.0` (KHÔNG) | Chế độ wireframe | Đã đọc (`d->fill_modes`), cần fallback sang SOLID kèm log |
| `VK_EXT_depth_clip_control` | `False` | Clip space Z `[0,1]` D3D vs `[-1,1]` GL/VK | Kiểm tra `VK_EXT_depth_clip_enable` hoặc patch Z trong SPIR-V |
| `VK_EXT_vertex_attribute_divisor` | **`False`** | **Lỗi thật tại `d3d_vk.c:105`!** | **Bắt buộc thêm fallback `VK_KHR_vertex_attribute_divisor` (`True`!)** + check `supportsNonZeroFirstInstance` |
| `VK_EXT_descriptor_heap` | `False` | VKD3D 3.2 style heap | Không dùng; đi qua `VK_EXT_descriptor_buffer` |
| `VK_EXT_map_memory_placed` | `False` | Tối ưu 32-bit guest mapping | Giữ tắt theo probe |
| `VK_EXT_shader_atomic_float` | `False` | Compute shader atomic float | Cần emulate bằng `CAS` loop trong `d3d_sm5`/`d3d_dxil` |
| `VK_EXT_mesh_shader` | `False` | UE5 / game mới | Báo capability không hỗ trợ |

### 2.3 Extensions MẠNH CÓ SẴN trên Mali-G1-Ultra nhưng `d3d_vk.c` CHƯA KHAI THÁC

| Extension (`vk.json = True`) | Giá trị mang lại cho Vigil Engine 5.0 |
|---|---|
| **`VK_KHR_dynamic_rendering_local_read`** | Giải pháp chuẩn nhất cho deferred rendering / G-buffer trên Mali tile-based (đọc attachment ngay trên tile, cắt băng thông DDR cực mạnh!) |
| **`VK_EXT_image_compression_control` + `_swapchain`** | Điều khiển nén **AFRC** (fixed-rate compression) cho swapchain & render target cuối → giảm băng thông DDR & hạ nhiệt |
| **`VK_EXT_descriptor_buffer`** | Giảm mạnh chi phí `vkUpdateDescriptorSets` (lưu ý **quirk Mali-G1-Ultra từ Vigil PC**: phải **tắt `VARIABLE_DESCRIPTOR_COUNT`** trên descriptor buffer layout nếu không texel buffer trả **0/20** → hình đen!) |
| **`VK_KHR_maintenance5`, `6`, `7`** | Tốt cho DX12 dynamic rendering, sized index bind, usage flags2 |
| **`VK_KHR_present_wait2`** | Đồng bộ pacing khung hình chuẩn xác hơn `nanosleep`/polling |
| **`VK_KHR_ray_query` + `VK_KHR_acceleration_structure`** | Sẵn nền cho DXR 1.1 tier sau (tuy chưa ưu tiên) |
| **`VK_KHR_vertex_attribute_divisor`** | **Bắt buộc** thay cho `EXT` đang thiếu ở `d3d_vk.c:105` |

---

## 3. Kiểm toán độ phủ Windows API (`docs/do-phu/` — 65 DLLs)

**Tổng thực tế từ 65 file `.md`:** **`9.336 / 19.288` hàm (`48,4%`) — còn thiếu `9.952` hàm.**

*(Ghi chú: `CON-THIEU.md` ghi 13.372 vì tính thêm tên gộp/alias; còn `docs/do-phu/*.md` đếm trực tiếp theo export từng DLL.)*

### 3.1 Top 15 DLL thiếu nhiều hàm nhất (theo số lượng tuyệt đối)

| DLL | Có / Tổng | Tỷ lệ | Thiếu | Mức chặn game |
|---|---:|---:|---:|---|
| `ntdll` | 944 / 2.336 | 40,4% | **1.392** | Rất cao (lõi Windows, pipe, threadpool, TLS, SEH) |
| `ucrtbase` | 1.433 / 2.685 | 53,4% | **1.252** | Cao (CRT, locale, math, wide/multibyte) |
| `setupapi` | 10 / 759 | 1,3% | **749** | Trung bình (controller, audio/device enum) |
| `gdi32` | 351 / 971 | 36,1% | **620** | Trung bình (font, launcher UI) |
| `rpcrt4` | 14 / 572 | 2,4% | **558** | Trung bình (COM/DCOM/installer) |
| `ole32` | 108 / 527 | 20,5% | **419** | Cao (COM apartment, storage, clipboard) |
| `advapi32` | 469 / 868 | 54,0% | **399** | Cao (registry, crypto, event log, service) |
| `user32` | 621 / 961 | 64,6% | **340** | Cao (window, raw input, IME, DPI) |
| `kernel32` | 1.306 / 1.617 | 80,8% | **311** | Cao (pipe, fiber, job, memory) |
| `dnsapi` | 10 / 288 | 3,5% | **278** | Thấp–TB (game online/launcher) |
| `shell32` | 115 / 386 | 29,8% | **271** | TB (đường dẫn KnownFolder, drag-drop, shortcut) |
| `iphlpapi` | 88 / 347 | 25,4% | **259** | TB (mạng, adapter info) |
| `cfgmgr32` | 27 / 278 | 9,7% | **251** | TB (device enum, controller) |
| `crypt32` | 77 / 298 | 25,8% | **221** | TB–Cao (HTTPS, chứng chỉ, verify) |
| `mfplat` | 26 / 241 | 10,8% | **215** | Cao (cutscene video trong game!) |

### 3.2 Các DLL game CỐT LÕI có lỗ hổng nguy hiểm (kể cả khi % cao)

| DLL | Có / Tổng | Điểm mù / Thiếu cụ thể |
|---|---|---|
| **`xinput1_4`** | 7 / 7 *(100% tên)* | **CẢ 7/7 hàm mới chỉ trả hằng số!** (`XInputGetState`, `XInputSetState`, `XInputGetCapabilities`, `XInputGetBatteryInformation`, `XInputGetKeystroke`, `XInputGetAudioDeviceIds`, `XInputEnable`) → **mọi game dùng tay cầm Xbox sẽ không nhận nút!** |
| **`d3d12`** | 7 / 17 | Thiếu `D3D12CoreCreateLayeredDevice`, `D3D12CoreRegisterLayers`, `D3D12DeviceRemovedExtendedData` (DRED — một số game UE4/UE5 gọi lúc init), `D3D12PIX*` |
| **`d3d11`** | 4 / 51 | Thiếu `D3D11CreateDeviceForD3D12` (D3D11on12), `D3D11CoreCreateLayeredDevice`, `CreateDirect3D11DeviceFromDXGIDevice` |
| **`dxgi`** | 5 / 57 | Thiếu `D3DKMT*` (một số game/engine query VRAM/adapter qua KMT), `ApplyCompatResolutionQuirking` |
| **`d3dcompiler_47`** | 16 / 29 | Thiếu **`D3DAssemble`**, **`D3DCreateLinker`**, **`D3DCreateFunctionLinkingGraph`**, **`D3DDecompressShaders`**, `D3DCompressShaders` |
| **`mf` / `mfreadwrite`** | 5/91, 4/5 | Thiếu `MFCreateSinkWriterFromMediaSink`, `MFCreateNamedPropertyStore`, `ConvertPropVariant`, `CopyPropertyStore` (nhiều game crash khi phát cutscene intro) |
| **`winmm`** | 123 / 209 | `joyGetDevCapsA/W`, `auxGet*` mới trả hằng số |
| **`wldap32`** | *(đang vá ở `ve-codex`)* | Đã bổ sung 245 ordinal + 177 stub lỗi (`ve-codex/KET-QUA.md`), **nhưng chưa merge về `Vigil-Engine` và chưa chạy test nhập DLL** |
| **DLL = 0%** | `avifil32` (0/76), `dcomp` (0/12), `dxva2` (0/38), `msacm32` (0/44), `quartz` (0/9) | Gặp game cũ (DirectShow/AVI/ACM) hoặc app dùng DirectComposition sẽ chặn |

---

## 4. Các điểm `E_NOTIMPL` / Stub / Thiếu sót COM & Shader

Quét tĩnh toàn bộ `engine/*.c`:

| Tệp | `E_NOTIMPL` | Trọng tâm cần rà (theo `ve-codex/VIEC-CODEX.md` #5) |
|---|---:|---|
| `nt_them_cuaso2_ole.c` | **21** | OLE/drag-drop/storage — ảnh hưởng installer & launcher |
| `nt_com.c` | **17** | COM class/proxy/typelib/moniker |
| `nt_them_cuaso2_vo.c` | **14** | Shell COM (`IShellItem`, `IFileDialog`, `KnownFolder`) |
| `nt_them_cuaso2_dll.c` | **11** | DLL exports bổ sung |
| `nt_d3d12.c` | **8** | **Ưu tiên cao:** COM D3D12 còn thiếu + 15 lỗi `d12` (`UAV/SRV`, `ClearUAVFloat`, `ExecuteIndirect`) |
| `nt_d3d11.c` | **7** | **Ưu tiên cao:** `PIPELINE_STATISTICS`, `SO_STATISTICS` stream 1..3 |
| `nt_them_cuaso2_win.c` | **6** | Windowing / UX |
| `nt_mf.c` / `nt_mf_ds.c` / `nt_mf_engine.c` | **5 + 4 + 3 = 12** | Media Foundation video/cutscene |
| `nt_ddraw.c` / `nt_wic.c` / `nt_them_media2.c` | **4 + 3 + 3 = 10** | DirectDraw (game cũ), WIC ảnh, Media2 |
| `nt_dstorage.c` / `nt_dinput.c` | **2 + 2** | **Ưu tiên cao:** DirectStorage (đối chiếu GUID `dstorage.h` + sửa 6 lỗi) & DirectInput8 (`pad` hỏng dòng 60) |

**Thiếu hụt ngoài danh sách `E_NOTIMPL` (từ `CON-THIEU.md` + `thu1.txt`):**
- **.NET / CLR:** chưa có (chặn nhiều game Unity/C#/launcher).
- **Driver `.sys`:** 0 driver (so với 20 ở Wine).
- **EXE 32-bit:** thiếu `Direct2D`, `Direct3D 12`, `Vulkan`, **`__CxxFrameHandler3`** (ngoại lệ C++ MSVC x86), `msvcp140` 32-bit; `d10/d11` 32-bit chép cả buffer mỗi lần `Unmap`.
- **DirectStorage:** chưa hỗ trợ nén **GDEFLATE**; **chưa đối chiếu GUID trong `nt_dstorage.c` với `dstorage.h` thật của Microsoft**.
- **Video/Audio:** thiếu WMV/VC-1, WMA, H.264 xen kẽ (PAFF/MBAFF), HE-AAC dải cao, XACT3, DirectMusic, micro.
- **Mạng:** `WinVerifyTrust` luôn báo không hợp lệ (chặn bộ cài ký số); chưa có HTTP/2, client cert, thu hồi chứng chỉ.
- **Cũ chưa hợp nhất:** 4 lớp tối ưu (`cpu.nong`, `gpu.luong`, `cpu.x87`, `cpu.anhxa`) chưa có mã.

---

## 5. Lỗ hổng CPU JIT, TSO, và Android/SELinux

1. **Tử huyệt `gọi hàm đệ quy` (`THONG-KE-TOI-UU.md` §5):**
   - Engine 5.0 chế độ chặt mặc định: **`0,356 s`** vs **Vigil PC (Box64): `0,144 s`** (**chậm 2,5×!**) và vs chế độ lỏng 5.0: **`0,175 s`** (**chậm 2×!**).
   - Game AAA gọi hàm/virtual call hàng chục nghìn lần/khung → **bắt buộc ghép bản sửa TSO rẻ hơn đã nhắc trong `CON-THIEU.md` §1** và kiểm chứng trên nhân C1-Premium/Ultra thật bằng `tso_thu.c` (chú ý bài học từ Vigil PC: **`STLUR` đi liền trước `LDAPUR` chậm vọt lên 56–67 chu kỳ**, trong khi `DMB ISHST` gom nhóm chỉ 8,7–14,5 chu kỳ!).
2. **Build/Test bug đang vướng ngay lúc này:**
   - `engine/tests/snd_clock.c` không link trên Linux do thiếu `wow_on` (`android/out/clock.log`) — **đã vá trong `ve-codex`**, cần sync về `Vigil-Engine` và chạy `gcc`.
   - `setlocale` / `NLS`: `Vigil-Engine` đang tạo `nt_nls.c` / `nt_nls_tab.c` nhưng `ve-codex/VIEC-CODEX.md` #3 (`nt_crt.c` dùng `nt_nls.h`) chưa xong.
3. **Bẫy Android 17 / SELinux trên Vivo V2502A (rút từ `VigilPC-R11`):**
   - **`PAGEMAP_SCAN`**, **`uclamp` (`EPERM`)**, **`sched_setaffinity` từ `run-as` (`EACCES`)** đều bị chặn → `bo_nho.c` và `hieu_nang.c` bắt buộc dò & fallback êm.
   - **`mTHP 64 KB` (`mem.tranglon`)**: `q73.smaps` của Vigil PC xác nhận `4.567/4.567` mapping đều `4 kB` (`AnonHugePages: 0 kB`).
   - **ADB cổng `5041`** (`adb -P 5041`) — không dùng cổng `5037` mặc định.

---

## 6. Bảng bổ sung cho `KE-HOACH-CLAUDE-CODE.md` và `ve-codex`

Nếu thêm vào `KE-HOACH-CLAUDE-CODE.md` (bản 2 → bản 2.1), cần chèn đúng **6 mục bổ sung** sau:

1. **Mục 3.C (TSO):** Thêm phép đo **chi phí chu kỳ** của `dmb` / `rcpc` / `stlr` cho mẫu `store + acquire` (`LDAPUR`) trên C1-Premium/Ultra — không chỉ đo 0 lỗi.
2. **Mục 3.D (Mali):**
   - Thêm kiểm tra **`VK_KHR_vertex_attribute_divisor`** (thay cho `EXT` thiếu).
   - Thêm kiểm tra **`HOST_CACHED` (Type 1 + flush)** vs `Type 0` (uncached/WC) & **`LAZILY_ALLOCATED` (Type 2)** cho transient attachments.
   - Ghi sẵn quirk **`VARIABLE_DESCRIPTOR_COUNT`** trên `VK_EXT_descriptor_buffer` gây texel buffer 0/20 (hình đen) trên Mali-G1-Ultra.
   - Bật đo số render pass & `load+store`/khung (Vigil PC từng dính 178–182 pass/khung trên Elden Ring).
3. **Mục 3.F (Game thật):** Thay điều kiện dừng *"3 game × >100 hàm"* bằng trần thời gian cứng (**DX9 32-bit: 2–3 ngày; Unity DX11 64-bit: 3–5 ngày**), quá hạn rút sang Kế hoạch B (tách khối ghép vào Wine).
4. **Mục 3.G (So sánh với Vigil PC):** Bắt buộc ghi **nhiệt độ vỏ (`skin °C`)**, **`main Mcyc`**, **`all Mcyc`** cạnh FPS (mốc đối chứng `VigilPC-R11.6`: ~22–24 FPS nóng / ~25–26 FPS mát).
5. **Mục 4 (Bẫy Android):** Thêm `PAGEMAP_SCAN`, `uclamp`, `sched_setaffinity`, `mTHP 64 KB = 0 kB`, và dòng cảnh báo `/sys/module/mali_kbase/parameters/large_page_conf`.
6. **Mục 7 (API thực tế):** Đính kèm bảng độ phủ thực từ `docs/do-phu/` (**`9.336/19.288 = 48,4%`**) và cờ đỏ **`xinput1_4` (7/7 stub hằng số)**.

---

## 7. INVERSION — 3 giả định cần chỉnh lại

1. **Giả định sai #1: "Engine 5.0 đã có 13.372/19.288 hàm nên tương thích ngang Wine."**
   → *Lật ngược:* `docs/do-phu/*.md` đếm được **`9.336/19.288` (`48,4%`)**, `xinput1_4` có 7/7 tên nhưng **0 hàm thật**, và 0 driver `.sys`.
   → *Chân lý:* Đo độ sẵn sàng bằng **số API thật mà game ở Bước F gọi** (`--check` + test hành vi), không bằng tổng số tên.

2. **Giả định sai #2: "Engine 5.0 nhanh hơn Box64 22% tổng nên CPU đã ngon."**
   → *Lật ngược:* Con số `-22%` trong `THONG-KE-TOI-UU.md` §5 bị kéo bởi riêng bài `sắp xếp` (`0,224` vs `1,164 s`); trong khi **`gọi hàm đệ quy` chậm gấp 2,5× Box64 (`0,356` vs `0,144 s`)** và 5.0 thua 4/7 bài!
   → *Chân lý:* Sửa đường `call/ret` TSO chặt và đo lại trên **chip C1 thật** (không tin qemu).

3. **Giả định sai #3: "Lỗi `d3d_vk.c` chỉ là driver Mali khó tính."**
   → *Lật ngược:* `vk.json` chứng minh `d3d_vk.c:105` tự bỏ qua **`VK_KHR_vertex_attribute_divisor`** (có sẵn!) và `:531` tự loại **`LAZILY_ALLOCATED` (Type 2)**, còn `:532` tự chọn Type 0 uncached!
   → *Chân lý:* Nhiều lỗi/chậm là do **chọn sai flag/memory type trong `d3d_vk.c`**, sửa rất rẻ.

---

## 8. Ưu tiên xử lý (RICE) & Thứ tự giao việc

`RICE = (Reach × Impact × Confidence) ÷ Effort (ngày làm việc)`.

| Hạng | Mảng | Việc cụ thể | R | I | C | E | RICE | Giao cho |
|---|---|---|---|---|---|---|---|---|
| **1** | **Driver** | Sửa `d3d_vk.c:105` hỗ trợ `VK_KHR_vertex_attribute_divisor` + `:531-535` tận dụng Type 1 (`HOST_CACHED` + flush) & Type 2 (`LAZILY_ALLOCATED`) | 10 | 4 | 90% | 1,0 | **36,0** | Claude (lead) |
| **2** | **DX11** | `d11`/`d11_32`: `PIPELINE_STATISTICS` + `SO_STATISTICS` stream 1..3 trả `S_OK` (0 hợp lệ) khi thiếu `pipelineStatisticsQuery` | 10 | 4 | 85% | 1,0 | **34,0** | Codex (`VIEC-CODEX` #4) |
| **3** | **Runtime** | Sync `snd_clock.c` (`wow_on`) + sửa 5 bài FAIL `tk.txt` (`proc`, `snd`, `d10_32`) + `d9`/`d9_32` crash `0x50` | 10 | 3 | 85% | 1,5 | **17,0** | Claude + Codex |
| **4** | **DX12** | Sửa cụm 15 lỗi `d12` (`UAV/SRV`, `ClearUAVFloat`, `6 lớp & mip`, `ảnh đặt chồng`, DXBC box) + `dstorage` (6 lỗi + verify GUID `dstorage.h`) | 9 | 5 | 70% | 2,5 | **12,6** | Claude |
| **5** | **Input** | Nối thật **`xinput1_4`** (hiện 7/7 stub hằng số!) + sửa `pad` (`IDirectInput8_CreateDevice` hỏng dòng 60) | 9 | 4 | 80% | 2,5 | **11,5** | Codex |
| **6** | **CPU** | Sửa chi phí **`call/ret` TSO chặt** (`0,356 s` → ≤ `0,15 s`) + ghép bản sửa TSO rẻ hơn (`CON-THIEU.md` §1) + chạy `tso_thu.c` kèm đo tốc độ `dmb`/`rcpc`/`stlr` | 10 | 5 | 65% | 3,0 | **10,8** | Claude (lead) |
| **7** | **API/CRT** | Hoàn thiện `setlocale`/`NLS` (`nt_crt.c`) + merge `WLDAP32` ordinals từ `ve-codex` + thêm `D3DAssemble`/`D3DDecompressShaders` nếu game cần | 8 | 3 | 75% | 2,0 | **9,0** | Codex |
| **8** | **GPU Ext** | Bật `VK_KHR_dynamic_rendering_local_read` + `VK_EXT_image_compression_control` (AFRC) + `VK_EXT_descriptor_buffer` (tắt `VARIABLE_DESCRIPTOR_COUNT`!) | 9 | 4 | 65% | 4,0 | **5,9** | Claude |
| **9** | **SEH/MSVC** | Vá `msvc` crash + `seh` (`__fastfail` `0xC0000409`) + 32-bit `__CxxFrameHandler3` | 8 | 4 | 60% | 4,0 | **4,8** | Claude |
| **10** | **Validation** | Chạy Khronos validation layer cho `d9`/`d10`/`d11`/`d12`/`dstorage` trên Vivo V2502A | 10 | 3 | 90% | 1,5 | **18,0** | Claude (máy thật) |

---

## 9. Góc nhìn & Quy mô

| Perspective | Key Concern | Verdict |
|---|---|---|
| **Kỹ thuật (Engine)** | `d3d_vk.c` đang bỏ lỡ capability sẵn có của Mali & `jit.c` thua 2,5× ở `call/ret` | Vá #1 → #2 → #4 → #6 trước khi chạy game nặng |
| **Người chơi** | Chưa nhận tay cầm Xbox (`xinput1_4` stub), phim/tiếng lỗi | Đưa #5 (`xinput1_4` + `pad`) và #3 (`snd`) lên ưu tiên đầu |
| **QA / Độ tin cậy** | Chưa chạy validation layer, `tk.txt` (55/60) ≠ `thu1.txt` (nhiều fail hơn) | Bắt buộc chạy #10 & đồng nhất test app vs shell |
| **Chiến lược dự án** | Tránh sa lầy vô hạn vào 9.952 hàm Windows còn thiếu | Bám cổng dừng Bước F; giữ **Kế hoạch B** (tái sử dụng `mem.motban`, `gpu.gop`, `cpu.chep` trong `VigilPC`) |

**Tổng hợp:** Vigil Engine 5.0 đã đi được chặng đầu rất nhanh (55/60 trong app trên Vivo V2502A). Tập trung đúng 10 việc RICE ở mục 8 sẽ đưa nó từ "chạy demo tự kiểm" sang **sẵn sàng thử game DX9/DX11 thật** một cách có kiểm soát.

**Maturity Ladder:**
- *Startup (hiện tại — 1 máy, 0 game thương mại):* Vá cụm lỗi P0 (`d3d_vk.c`, `d11`, `d12`, `dstorage`, `proc`, `snd`, `xinput1_4`, `call/ret` TSO).
- *Scale-up (3–5 game DX9/11/12, 2–3 SoC):* Bắt buộc fallback theo capability (Adreno vs Mali vs Xclipse), validation layer sạch 0 lỗi, kiểm chứng `--check` tự động.
- *Enterprise (phát hành rộng):* Hệ thống chữ ký/WinVerifyTrust, .NET/CLR hoặc tách rõ phạm vi hỗ trợ, telemetry crash & hồi quy tự động.

---

## 10. Sơ đồ tổng hợp (UC1)

```
            ╔══════════════ VIGIL ENGINE 5.0: BỔ SUNG & VÁ LỖI (v1) ══════════════╗
            ║  Hiện trạng Vivo V2502A: App 55/60 | Shell lỗi nặng d12/d11/d9/snd  ║
            ╚══════════════════════════════════╤══════════════════════════════════╝
                                               │
        ┌──────────────────────────────────────┼──────────────────────────────────────┐
        ▼                                      ▼                                      ▼
 ┌───────────────────┐                ┌───────────────────┐                ┌───────────────────┐
 │ 1. DRIVER (Mali)  │                │ 2. API & RUNTIME  │                │ 3. CPU / ANDROID  │
 ├───────────────────┤                ├───────────────────┤                ├───────────────────┤
 │ • KHR_divisor     │                │ • xinput1_4 (7/7  │                │ • Fix call/ret    │
 │   (sửa dòng 105)  │                │   đang stub!)     │                │   TSO (0,356→0,15)│
 │ • Type 1 CACHED   │◄── d3d11/12 ──►│ • pad / dinput8   │◄── SELinux ───►│ • Đo dmb/rcpc/stlr│
 │ • Type 2 LAZY     │   không crash  │ • proc / sys pipe │   & 4KB page   │ • Tránh PAGEMAP_  │
 │ • Tắt VAR_DESC_CNT│                │ • dstorage GUID   │                │   SCAN / uclamp / │
 │ • local_read/AFRC │                │ • WLDAP32 + NLS   │                │   mTHP 64 KB      │
 └─────────┬─────────┘                │ • 9.952 hàm thiếu │                └─────────┬─────────┘
           │                          └─────────┬─────────┘                          │
           └───────────────────┬────────────────┴────────────────────────────────────┘
                               ▼
                 ┌───────────────────────────────────────────┐
                 │  VALIDATION LAYER + 60/60 APP & SHELL     │
                 │  → Thử Game #1 (DX9) → Game #2 (Unity)    │
                 │  → Quá trần 3–5 ngày: rút sang Kế hoạch B │
                 └───────────────────────────────────────────┘
```

---

## 11. Sources, Lineage & Token Summary

### Source 1: Local (`D:\Vivo\Vigil-Engine`, `D:\Vivo\ve-codex`, `D:\Vivo\VigilPC-R11`)
- `D:\Vivo\Vigil-Engine\android\out\tk.txt`, `thu1.txt`, `clock.log`, `vk.json`
- `D:\Vivo\Vigil-Engine\engine\d3d_vk.c` (`:95-190`, `:520-565`)
- `D:\Vivo\Vigil-Engine\docs\do-phu\*.md` (65 DLLs), `CON-THIEU.md`, `THONG-KE-TOI-UU.md`
- `D:\Vivo\ve-codex\KET-QUA.md`, `VIEC-CODEX.md`
- `D:\Vivo\VigilPC-R11\.vigil\q73.smaps`, `q69.log`, `docs\PLAN-v4.7-VigilPC-ThreeEngines-Reset.md`

### Source 2: External (tham chiếu nhất quán với `PLAN-v4.7`)
- [Arm Mali Vulkan Best Practices — AFBC/AFRC](https://developer.arm.com/documentation/)
- [VKD3D-Proton 3.2 Releases](https://github.com/HansKristian-Work/vkd3d-proton/releases)
- [Factorio FFF #446](https://factorio.com/blog/post/fff-446) (mốc trần dịch x86→ARM: +11–35%)
- *Arancini* (ASPLOS 2026) — tối ưu TSO barrier trên kiến trúc bộ nhớ yếu

### Document Lineage
| Version | Document | Focus | Status |
|---|---|---|---|
| v1 | `KE-HOACH-CLAUDE-CODE.md` (bản 2) | Bàn giao chạy A→G | Đang dùng |
| v1 | `CON-THIEU.md` | Ghi chú phần thiếu trước khi chạm máy thật | Bổ sung bởi tệp này |
| **v1** | **`BO-SUNG-v1-VigilEngine-Gap-Audit.md`** | **Audit lỗi thật trên Vivo V2502A, `vk.json`, 65 DLLs & RICE** | **Sẵn sàng nạp vào kế hoạch** |

### Token Summary
```
Files scanned:    12 local sources + 65 do-phu markdowns + vk.json | ~38,000 tokens
External queries: 0 (reused verified citations from PLAN-v4.7)
Output:           ~4,800 tokens
TOTAL:            ~42,800 tokens
Budget status:    OK
```
