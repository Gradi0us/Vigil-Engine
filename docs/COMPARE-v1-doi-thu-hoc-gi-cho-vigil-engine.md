# COMPARE-v1: Đối thủ làm tốt gì, và Vigil Engine nên học gì

**Created**: 2026-12-26
**Last Updated**: 2026-12-26 (UTC+7): bản đầu, giao gói H1
**Status**: Đang làm
**Cách học**: chỉ đọc ghi chú phát hành và tài liệu công khai để lấy ý tưởng. Không mở, không chép mã của dự án nào. Không làm các tính năng né phần mềm chống gian lận.

## Key Findings

| # | Kết luận | Bằng chứng | Độ tin cậy |
|---|---|---|---|
| 1 | **Đáng làm nhất: đọc Volatile Metadata.** Trình biên dịch của Microsoft ghi sẵn trong EXE những lệnh nào thật sự cần giữ thứ tự bộ nhớ. Engine đang giữ thứ tự cho mọi lượt đọc ghi | Box64 0.3.6 đã làm. The Witcher 3 DX11 có 28.843 điểm đánh dấu, DX12 có 30.589, một game Unreal 5 có 137.611. Kho engine chưa có mã đọc bảng này | CAO là có dữ liệu. CHƯA ĐO lợi bao nhiêu |
| 2 | **Elden Ring không được lợi từ ý 1**: EXE bị bọc bảo vệ, không có bảng | đọc đầu tệp EXE | CAO |
| 3 | **GPU chia ô là chỗ cả DXVK lẫn VKD3D-Proton mới đầu tư năm nay**: thu hẹp vùng vẽ, dời lệnh xoá, nối lại pass bị cắt | DXVK 3.1, VKD3D-Proton 3.0.1. Engine đã có dời lệnh xoá và bớt cắt pass, nhưng vùng vẽ luôn là cả ảnh (`d3d_gfx.c`, `nt_d3d12.c`) | CAO |
| 4 | **Engine đã ngang hoặc đi trước ở vài chỗ**: lưu mã dịch bật sẵn, giấu nhân to nhỏ khỏi game, trang lớn cho vùng mã, ADPF | mục 2 | CAO |
| 5 | **Đối thủ trên Android hơn rõ ở số game chạy được và tiện ích**: kho game, lưu đám mây, cấu hình sẵn cho từng game | GameNative 1.4, Winlator 11 | CAO |

## 1. Việc nên học, xếp theo thứ tự làm

| Gói | Ý tưởng | Học từ | Engine hiện có | Lợi mong đợi | Công |
|---|---|---|---|---|---|
| **H1** `cpu.danhdau` | Đọc Volatile Metadata: lệnh không bị đánh dấu thì đọc ghi thường, có độ lệch, không rào | Box64 | Chưa | Luồng chính game dịch bằng Visual Studio đời mới. Lợi nhất ở lệnh véc tơ, đang phải rào `DMB` | Vừa |
| **H2** `gpu.vung` | Vùng vẽ chỉ bao phần thật sự vẽ, không phải cả ảnh | DXVK 3.1 | Luôn cả ảnh | Bớt nạp, lưu bộ nhớ, bớt nóng. Chỉ đúng khi phần ngoài vùng được giữ nguyên | Vừa |
| **H3** `gpu.noi` | Pass bị cắt ở ranh giới command list thì tạm dừng rồi nối tiếp | VKD3D-Proton 3.0.1 | `gpu.tile` có một phần | Game DX12: Elden Ring, The Witcher 3 DX12 | Vừa, tuỳ driver |
| **H4** | Hẹn giờ hiện khung bằng `VK_EXT_present_timing`, `VK_GOOGLE_display_timing` nếu máy có | DXVK 3.2 | `nhip.deu` tự ngủ | Hình đều hơn, không thêm FPS | Nhỏ |
| **H5** | Xoá UAV bằng lệnh xoá ảnh hoặc đổ buffer khi được | VKD3D-Proton 3.1 | Cần kiểm `clear_uav` | Game compute nhiều | Nhỏ |
| **H6** | Direct3D 9 đời cũ: một shader chung chạy ngay, bản riêng dựng ở luồng nền | DXVK 3.0 | Không thấy | Game cũ khỏi khựng khi gặp hiệu ứng mới | Lớn |
| **H7** | Lưu ảnh BC đã giải nén ra đĩa | Winlator 10.1 | Đã giải song song, chưa lưu | Vào màn nhanh hơn, đổi lấy dung lượng máy. Phải có trần dung lượng | Vừa |
| **H8** | Tính sẵn sin, cos, atan của x87 trong mã dịch | FEX 2604, 2605 (tự báo nhanh 2 tới 4 lần ở các lệnh này) | `cpu.x87` có phép cơ bản, sin và cos gọi hàm | Game 32 bit cũ. Có đổi độ chính xác nên phải có công tắc riêng | Vừa |
| **H9** | Ghi nơi GPU treo khi mất thiết bị | DXVK 3.0.2 | Có mốc giờ, chưa gắn với lỗi mất thiết bị | Tìm lỗi nhanh hơn | Nhỏ |

Phần app: tiếp quản lưu đám mây và kho game là việc lớn, đợi chủ dự án chọn. Cấu hình sẵn từng game trái với hướng "tối ưu nền chung" nên không học.

## 2. So từng phần

| Phần | Đối thủ mạnh nhất | Họ làm tốt | Vigil Engine |
|---|---|---|---|
| Dịch CPU | FEX 2612, Box64 0.4.4 | Volatile Metadata (Box64), lưu mã ra đĩa, bộ lệnh AVX mới, x87 nhanh | Lưu mã bật sẵn, trần 384 MB, tự bỏ tệp cũ. Có AVX2, SHA. Chưa có Volatile Metadata và AVX-VNNI |
| Tên CPU | FEX 2603 giấu nhân to nhỏ vì vài game hỏng | | Vốn đã báo một tên chung |
| Trang lớn cho mã | FEX 2604: giảm nửa số lần trượt bảng địa chỉ | | Đã có, đo thấy lợi nhỏ trên vivo |
| Direct3D 9 tới 11 | DXVK 3.2 | Nhiều năm sửa lỗi từng game, shader gọn, dựng ở luồng nền | Đủ API, số game đã thử còn ít |
| Direct3D 12 | VKD3D-Proton 3.2 | Rất nhiều game, dò tia, Shader Model 6.9 | Chạy được Elden Ring, chưa dò tia |
| API Windows | Wine 11 | Rộng nhất, NTSYNC trong nhân Linux | 85,5% hàm có tài liệu; 9 trên 23 phần mềm thật chạy đúng |
| Đồng bộ luồng | Wine 11 cần nhân Linux 6.14 có `ntsync` | | Tự làm trong tiến trình, không cần nhân hỗ trợ |
| Android, GPU Mali | GameNative 1.4, Winlator 11.3 | Kho game, lưu đám mây, nhiều driver, phóng hình bằng NPU | Một engine liền khối, ít CPU hơn Wine + Box64 khoảng 10% ở Elden Ring, FPS ngang |
| Hình ảnh | GameNative, Winlator Ludashi | FSR, SGSR, sinh khung | Độ nét đang viết |

## 3. Gói H1: cách làm và điều kiện dừng

```
EXE ─→ Load Config ─→ VolatileMetadata ─┬─ bảng điểm: lệnh PHẢI giữ thứ tự
                                        └─ bảng vùng: nơi thông tin có hiệu lực
lệnh trong vùng, không có trong bảng điểm ─→ đọc ghi thường
lệnh khác, tệp khác, bảng hỏng            ─→ như hiện nay
```

- Lệnh có `LOCK`, `XCHG` luôn giữ nguyên thứ tự. Bảng sai cỡ, trỏ ra ngoài, không tăng dần: bỏ cả bảng.
- Bản lưu mã phải phân biệt lúc bật và lúc tắt.
- **Đúng:** toàn bộ phép thử thứ tự bộ nhớ, `threads`, và kho phần mềm thật qua như trước.
- **Đáng giữ:** chu kỳ luồng chính của The Witcher 3 giảm từ 3% trở lên, đo xen kẽ. Dưới mức đó thì để tắt.

## 4. Giả định bị lật

1. *"Đối thủ nhanh hơn vì có mẹo giấu kín."* Ở Elden Ring, engine và Wine + Box64 ra FPS ngang nhau (22,3 tới 23,1 so với 22,5 tới 22,6). Trần là nhiệt và xung.
2. *"Cứ học là FPS tăng."* DXVK 3.0 nói thẳng bộ dịch shader mới không nhằm tăng tốc, mà bớt RAM và lỗi.
3. *"Mẹo hay ở máy này thì hay ở máy khác."* FEX dùng `DC ZVA` tăng một game từ 55 lên 70 FPS trên AmpereOne, rồi phải tắt ở chip khác vì bằng hoặc chậm hơn. Nên mọi gói đều có công tắc và phép đo riêng.

## 5. Nguồn

- FEX: [2603](https://fex-emu.com/FEX-2603/), [2604](https://fex-emu.com/FEX-2604/), [2605](https://fex-emu.com/FEX-2605/), [2607](https://fex-emu.com/FEX-2607/), [2609](https://fex-emu.com/FEX-2609/), [2610](https://fex-emu.com/FEX-2610/), [2612](https://fex-emu.com/FEX-2612/)
- Box64: [các bản phát hành](https://github.com/ptitSeb/box64/releases) (0.3.6: Volatile Metadata; 0.4.4: DynaCache mặc định)
- DXVK: [các bản phát hành](https://github.com/doitsujin/dxvk/releases) (3.0, 3.1, 3.2)
- VKD3D-Proton: [các bản phát hành](https://github.com/HansKristian-Work/vkd3d-proton/releases) (3.0.1, 3.1, 3.2)
- Wine 11: [thông báo](https://raw.githubusercontent.com/wine-mirror/wine/wine-11.0/ANNOUNCE.md)
- [Winlator](https://github.com/brunodev85/winlator/releases), [GameNative](https://github.com/utkarshdalal/GameNative/releases), [Winlator Ludashi](https://github.com/StevenMXZ/Winlator-Ludashi/releases)
- Số đo của engine: [THONG-KE-TOI-UU.md](THONG-KE-TOI-UU.md) mục 9 và 10

Chưa tìm được tài liệu kỹ thuật công khai đủ sâu về Microsoft Prism, Apple D3DMetal và GameHub, nên không kết luận gì về ba bên này.

## Document Lineage

| Bản | Tài liệu | Trạng thái |
|---|---|---|
| v1 | COMPARE-v1-doi-thu-hoc-gi-cho-vigil-engine.md | Hiện hành |
