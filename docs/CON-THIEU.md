# Còn thiếu và chưa kiểm

Cập nhật 24/12/2026 sau vòng sáu. Xếp theo mức chặn game thật. Mỗi dòng có tệp để bắt đầu.

## 1. Phải xong trước khi tin được vào engine trên máy thật

| Việc | Vì sao | Bắt đầu từ |
|---|---|---|
| Thứ tự đọc ghi bộ nhớ của bộ dịch CPU chưa thử trên chip thật | Đã sửa đủ trên giấy: mọi lượt đọc ghi giữ thứ tự như x86, trừ ngăn xếp mà bộ dịch chứng minh được là của riêng luồng (cả hàm không lấy địa chỉ ô nào trên đó). qemu trên máy tính không lộ được lỗi loại này. Nghi thì đặt `VG_TSO_STRICT=1` để rào mọi chỗ | `jit.c` (`private_at`, `scan_calm`), `tests/tso_thu.c` |
| Lớp kiểm lỗi Vulkan (validation layer) chưa chạy lần nào | Máy viết mã không có | `d3d_gfx.c` `nt_d3d12.c` `nt_vk.c` |
| GUID của DirectStorage ghi theo trí nhớ | Phải so với `dstorage.h` của Microsoft | `nt_dstorage.c` |

## 2. Chặn một số game

- **Java**: Java 17 (x64) đã chạy trên máy thật, gồm cửa sổ Swing. Java 8 mới thử trên máy tính; các bản khác chưa thử.
- **.NET Framework**: chạy bằng Wine Mono khi APK có kèm `wine-mono.zip` (xem `android/README.md`). Chưa có WPF (chỉ có phần không cần vẽ mà chương trình Windows Forms hay chạm tới: `HwndSource`, `DataFormats`, `EnableWindowsFormsInterop`), biểu đồ `DataVisualization`; .NET Core và .NET 5 trở lên chưa thử.
- **DirectStorage nén GDEFLATE**: trả lỗi, game nén tài nguyên kiểu này chưa chạy.
- **ExecuteIndirect** do GPU ghi: đúng kết quả nhưng phải chờ GPU giữa khung; nằm giữa một query thì bị bỏ qua, có nhật ký.
- **Ảnh BC trên GPU không đọc được BC**: mở nén ngay trên GPU, đúng hình nhưng tốn 4 tới 8 lần bộ nhớ. `gpu.astc` giữ nguyên cỡ nhưng mất chút chất lượng (BC7 51 dB, BC3 39 dB) và chưa chạy trên GPU nào: chỉ bật khi chủ dự án đồng ý. Không có ảnh chia ô (tiled) trên máy đó.
- **D3DX**: effect nhị phân `.fxo`, EffectPool, struct trong effect.
- **Direct3D 9**: trộn đỉnh theo chỉ số, `ProcessVertices` có đèn, nhân chặt của SM1 tới 3.
- **Direct3D 11, 12**: `SetResourceMinLOD`, class linkage động, sampler feedback, ray query, HDR10; mesh shader với đầu vào theo từng hình chưa vẽ thử.
- **HLSL**: hàm thành viên, double, profile 5_1.
- **Phim, tiếng**: H.264 xen kẽ (PAFF, MBAFF), WMV/VC-1, WMA, HE-AAC phần dải cao, XACT3, DirectMusic. Micro là thiết bị câm.
- **COM giữa các tiến trình** (proxy, stub của MIDL), typelib, moniker, PropertySheet, IME.
- **WinVerifyTrust** không bao giờ báo chữ ký hợp lệ, nên bộ cài nào đòi chữ ký sẽ từ chối.
- **Mạng bảo mật**: chưa kiểm thu hồi chứng chỉ, chưa có chứng chỉ phía khách, HTTP/2.
- **EXE 32 bit**: Direct2D, Direct3D 12, Vulkan, ngoại lệ C++ của Visual C++ x86 (`__CxxFrameHandler3`), `msvcp140` bản 32 bit; `sys`, `dxgi`, `sec`, `net` bản 32 bit còn vài mục sai; Direct3D 10 và 11 chép cả buffer mỗi lần Unmap.
- **Driver `.sys`**: R20 đã kiểm chứng hai mẫu thiết bị phần mềm KMDF 1.15 và 1.33 trong driver host thử nghiệm. Chưa hỗ trợ đầy đủ PnP, DMA, ngắt, phần cứng thật hay driver bảo vệ. Xem [ma trận KMDF](R20.0-NT-KERNEL-KMDF.md).

## 3. Hàm Windows

`python3 tools/dophu.py` và `python3 tools/so_wine.py THU_MUC_WINE --c`:

| | Có tên hàm | Trong đó chỉ có một câu trả lời cố định |
|---|---|---|
| Vigil Engine | 13.372 trên 19.288 | khoảng 2.300, phần lớn là mã lỗi đúng kiểu |
| Wine 12.0-rc3 | 12.829 trên 19.288 | khoảng 1.000 thân ghi "stub" |

Có tên hàm không có nghĩa là đúng bằng Wine: Wine được thử với hàng nghìn phần mềm thật suốt nhiều năm, engine này mới thử với EXE tự viết.

## 4. Có mã nhưng chưa thử được trên máy viết mã

Hàng đợi compute riêng, `VK_EXT_map_memory_placed` (`VIGIL_VK_PLACED=1`), ưu tiên bộ nhớ GPU, ASTC, mọi thứ riêng của Android (AAudio, lease của tệp dưới SELinux, kho chứng chỉ, ADPF), `msvcp140` với EXE do Visual C++ thật dựng.
