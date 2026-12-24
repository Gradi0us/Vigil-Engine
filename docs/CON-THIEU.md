# Còn thiếu và chưa kiểm

Cập nhật 24/12/2026 sau vòng năm. Xếp theo mức chặn game thật. Mỗi dòng có tệp để bắt đầu.

## Chặn nhiều game
- Ảnh BC trong Direct3D 11 và 12 trên GPU không đọc được BC: chưa có đường giải nén hay chuyển sang ASTC (`d3d_gfx.c`, `nt_d3d12.c`).
- Đọc qua con trỏ ngăn xếp và đọc véc tơ 16 byte chưa giữ đủ thứ tự x86 ở chế độ mặc định (`jit.c`).
- `msvcp140`, `concrt140`, `vcomp140` chưa có bản riêng: game phải kèm sẵn DLL.
- `ExecuteIndirect` đổi buffer hoặc địa chỉ gốc khi tham số do GPU ghi: lệnh vẽ bị bỏ, có ghi nhật ký (`nt_d3d12.c`).
- 4.300 hàm Windows mà Wine có còn engine chưa có.

## Chỉ vài game cần
- x87 của EXE 32 bit còn chậm (`jit.c`, `x87.c`).
- Typed buffer lệch lề trong Direct3D 12; `SetResourceMinLOD`; class linkage động; mesh shader với đầu vào theo từng hình chưa vẽ thử.
- D3DX: effect nhị phân `.fxo`, nạp mesh từ tệp X. Direct3D 9: trộn đỉnh theo chỉ số, `ProcessVertices` có đèn.
- Phim: H.264 xen kẽ thật (PAFF, MBAFF), HE-AAC, Media Session, MediaEngine. Tiếng: hiệu ứng vang và cân bằng của XAudio2, XACT.
- EXE 32 bit: SAFEARRAY, fiber, vài hàm mạng.

## Có mã nhưng chưa thử được trên máy viết mã
- Hàng đợi compute riêng, `VK_EXT_map_memory_placed`, ưu tiên bộ nhớ, lớp kiểm lỗi Vulkan, mọi thứ riêng của Android.
