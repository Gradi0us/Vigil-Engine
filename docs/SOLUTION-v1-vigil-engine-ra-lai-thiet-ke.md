# SOLUTION-v1: Rà lại thiết kế Vigil Engine 5.0 theo số đo thật

**Created**: 2026-12-25
**Last Updated**: 2026-12-25 05:10 (UTC+7), bản đầu, sau đêm đo trên điện thoại
**Research Target**: thiết kế Vigil Engine 5.0 (dịch mã, bộ nhớ, đồ hoạ), kế hoạch PLAN-v5.0-duet
**Mode**: Planning · **Level**: L3-Analyze · **Language**: vi
**Status**: Completed

Máy đo: vivo, Dimensity 9500, 12 GB, Android 17. Game: Elden Ring, 1280x720, cùng một chỗ trong map. Các cách sửa nhắm mọi máy ARM64 và mọi game, nhưng **mới đo trên một máy và một game nặng**.

## Key Findings

| # | Finding | Chi tiết | Bằng chứng | Độ tin cậy |
|---|---|---|---|---|
| 1 | **FPS gấp đôi, ngang engine cũ** | Dưới 10 lên khoảng 18 đến 21 khi máy nóng. Vigil PC cũ cùng chỗ: 19 đến 21 | FPS ghi trong app | CAO |
| 2 | **Chưa đạt 30 FPS** | Cần bớt khoảng 20% số xung của luồng chính và máy phải giữ được xung | đếm xung CPU | CAO |
| 3 | **Nghẽn nằm ở luồng chính của game** | Nó làm việc gần trọn khung 49 ms, có 15 đến 20 ms trong đó 7 luồng phụ ngồi chờ | lấy mẫu theo từng ms | CAO |
| 4 | **Phần chờ nhau không còn là mỏ vàng** | Kế hoạch của Duet dựa trên 10 đến 15 ms chờ nhau đo ở engine cũ. Ở engine mới, luồng chính hầu như không chờ | như trên | CAO |
| 5 | **Không bật "Tiết kiệm RAM ảnh" thì Elden Ring bị Android tắt lúc vào map** | GPU Mali này không đọc được ảnh BC, mở nén tốn 4 đến 8 lần | lý do LOW_MEMORY | CAO |
| 6 | **`mem.nguoi` chưa cho thấy lợi FPS** | 18,5 khi tắt, 18,3 khi bật | A/B xen kẽ trong app, 4 đoạn mỗi bên | TRUNG BÌNH |

## Table of Contents

1. Bức tranh một khung
2. Các giả định bị lật
3. Vấn đề và cách giải
4. Số đo trước và sau
5. Tính xem 30 FPS cần gì
6. Thứ tự làm tiếp
7. Nhìn từ nhiều phía, và theo quy mô
8. Cách kiểm và cách lùi
9. Tổng hợp
10. Nguồn

---

## 1. Bức tranh một khung

**S**: engine mới chạy được Elden Ring trong map. **C**: dưới 10 FPS và bị tắt vì thiếu RAM. **Q**: thiết kế sai ở đâu? **A**: sai ở vài chỗ nối do engine tự gây ra. Sửa xong thì còn lại chi phí thật của luồng chính.

```
Một khung, khoảng 49 ms
Luồng chính  ████████████ logic game ████████████▓▓▓▓ ghi lệnh vẽ ▓▓▓▓█
7 luồng phụ  ░░░░ chờ 15-20 ms ░░░░▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓░░
Đưa ảnh lên                                                          ▏không còn chặn
```

Luồng chính mỗi khung: 68 đến 70 triệu xung, 100 đến 105 triệu lệnh ARM, xung thực tế 1,9 đến 2,15 GHz.

| Xung của luồng chính mất vào đâu | Tỷ lệ |
|---|---:|
| Chờ phía thực thi (chờ dữ liệu khoảng 35%, chờ phép tính khoảng 24%, hai phần chồng nhau) | 57% |
| Chờ nạp lệnh, vì mã đã dịch dài tới 102 MB | 18% |
| Giữ đúng thứ tự nhớ kiểu x86, nằm rải trong hai dòng trên | tối đa 15% |

## 2. Các giả định bị lật

| Giả định trong thiết kế | Đo được | Kết luận |
|---|---|---|
| Lệnh rào bộ nhớ (`dmb`) là chi phí chính | Bỏ hẳn thứ tự chỉ bớt khoảng 14 trên 69 triệu xung, và game sập | Giữ đủ thứ tự. Không còn món lớn ở đây |
| Mỗi khung mất 10 đến 15 ms vì các bên chờ nhau | Đúng với engine cũ (71% CPU là mã game). Ở engine mới luồng chính bận gần trọn khung | Sổ khung và nhạc trưởng chỉ nên làm sau |
| Giữ khung đều thì mượt hơn | Cách làm là cho luồng chính ngủ: 16,9 so với 19,5 FPS khi tắt | Tắt ở mức cao. Muốn đều thì hẹn giờ hiện ảnh, không bắt CPU ngủ |
| Dọn RAM giỏi thì đủ | Thứ lớn nhất là bản thừa: đệm tải lên 1.201 MB, còn 184 MB sau khi sửa | Xoá bản thừa trước, dọn sau |
| Đo trên Xeon với bộ vẽ bằng CPU đoán được máy thật | Swapchain dựng lại mỗi khung và luồng con bị nhốt vào ít nhân đều không lộ trên PC | Chỉ số đo trên điện thoại mới được quyết mặc định |

## 3. Vấn đề và cách giải

### P1. Swapchain bị dựng lại mỗi khung

Driver trả `SUBOPTIMAL` vì màn hình xoay, engine hiểu là phải dựng lại.

| Cách | Lợi | Công | Rủi ro | Kết luận |
|---|---|---|---|---|
| Chỉ dựng lại khi kích thước đổi thật hoặc `OUT_OF_DATE` | Lớn | Nhỏ | Thấp | **Chọn, đã làm** |
| Tự xoay ảnh trong shader | Lớn, bớt việc cho bộ ghép hình | Vừa | Vừa | Để sau |
| Đếm giờ, dựng lại thưa hơn | Vừa | Nhỏ | Vẫn giật | Bỏ |

Kiểm: `tests/vk_thu.c` giả lập driver luôn trả `SUBOPTIMAL`, bắt tạo tối đa 2 lần.

### P2. Luồng con thừa hưởng nhân của luồng mẹ

Game hỏi số nhân và chỉ thấy một, nên chỉ mở một luồng phụ.

| Cách | Lợi | Công | Rủi ro | Kết luận |
|---|---|---|---|---|
| Trả luồng con về đủ nhân khi tạo, sửa câu trả lời CPU set | Lớn | Nhỏ | Thấp | **Chọn, đã làm** |
| Tự ghim từng luồng vào nhân | Chưa chắc | Vừa | Sai trên chip khác | Bỏ |
| Để Android tự xếp hết | Vừa | Không | Luồng chính rơi vào nhân nhỏ | Bỏ |

### P3. Giữ thứ tự nhớ kiểu x86

| Cách | Lợi | Công | Rủi ro | Kết luận |
|---|---|---|---|---|
| Đọc ghi bằng lệnh có sẵn thứ tự (LRCPC3) khi chip có, một rào cho cả dãy chép | Nhỏ, đo riêng 20,13 lên 20,29, nằm trong nhiễu | Vừa | Thấp | **Chọn, bật ở mức cao** |
| Bỏ thứ tự ở nơi "có vẻ" an toàn | Tối đa 15% | Nhỏ | Game sập | Bỏ |
| Chứng minh từng vùng nhớ là của riêng luồng | Một phần của 15% | Lớn | Vừa | Để sau |

### P4. Khoá của Windows phải đi qua hàm C

| Cách | Lợi | Công | Rủi ro | Kết luận |
|---|---|---|---|---|
| Lấy và nhả khoá ngay trong mã dịch, tắc mới gọi C (`cpu.khoa`) | Phần khoá trên luồng chính 24% còn 9%, FPS +1,6% | Vừa | Vừa | **Chọn, bật ở mức cao** |
| Gộp nhiều lần khoá | Chưa rõ | Lớn | Cao | Bỏ |
| Giữ nguyên | Không | Không | Không | Mặc định khi tắt |

Phần khoá giảm nhiều mà FPS tăng ít: phần lớn là thời gian chờ dữ liệu, chỉ chuyển sang chỗ khác.

### P5. RAM

| Cách | Lợi | Công | Rủi ro | Kết luận |
|---|---|---|---|---|
| Xoá bản thừa: đệm tải lên, command buffer cũ | Đệm 1.201 còn 184 MB; phần driver giữ 602 còn 110 MB | Vừa | Thấp | **Chọn, đã làm** |
| Mã hoá ảnh BC sang ASTC cùng cỡ (`gpu.astc`) | Đủ để Elden Ring không bị tắt | Đã có | Giảm nhẹ chất lượng ảnh | **Người dùng tự bật** |
| Đổi BC1, BC4, BC5 sang ETC2, EAC cùng cỡ | Gần như trùng phần `gpu.astc` đã bớt | Vừa | Cũng có sai số | Để sau, chưa viết |
| Đẩy phần nguội ra swap (`mem.nguoi`) | Chưa thấy trong FPS | Đã có | Lỗi trang tăng sau mỗi lần bật | Để tắt mặc định, chỉ có ở mức cao |

Sau khi sửa, map vẫn dùng khoảng 9 GB (4,6 RAM và 4,9 swap). Riêng vùng game tự xin là 6 GB đã khai, và engine không cắt được phần này.

### P6. Các mảnh chỉ có tên

`cpu.nong`, `cpu.anhxa`, `gpu.luong` có tên nhưng chưa có mã. Đã ẩn khỏi giao diện để không ai tưởng bật là có tác dụng.

## 4. Số đo trước và sau

| | Trước | Sau | Vigil PC cũ |
|---|---:|---:|---:|
| Đứng trong map, lúc vừa vào | dưới 10 | 25 | |
| Đứng trong map, máy đã nóng | dưới 10 | 18 đến 21 | 19 đến 21 |
| Chạy vòng quanh | chưa đo | 18,7 (thấp nhất 12,9; 95% số khung dưới 63 ms) | chưa đo cùng cách |
| Bị Android tắt trong map | có, sau khoảng 107 giây | không, 5 lượt, lượt dài nhất khoảng 7 phút | |

Điều kiện "sau": trong app, trên màn hình, hiệu năng cao và "Tiết kiệm RAM ảnh" cùng bật. **Tắt "Tiết kiệm RAM ảnh" thì vẫn bị tắt lúc vào map.** FPS so với engine cũ là ngang, có lúc hơi thấp hơn, không phải nhanh hơn.

## 5. Tính xem 30 FPS cần gì

```
Khung cho phép ở 30 FPS     33,3 ms
Xung khi nóng               khoảng 1,9 - 2,15 GHz  →  63 - 72 triệu xung nếu dùng trọn khung
Dùng được khoảng 80%        51 - 57 triệu xung (chừa chỗ cho khung nặng)
Đang dùng                   68 - 70 triệu xung
Cần bớt                     khoảng 20%
```

Đây là phép ước, vì xung không nhân thẳng theo thời gian khi nghẽn ở bộ nhớ. Mọi cách nhỏ đã thử cho 1 đến 2% mỗi cái, nên 20% phải đến từ việc đổi cách xếp mã, không phải từ thêm công tắc.

## 6. Thứ tự làm tiếp

Lợi ở bảng này là ước, chưa đo.

| Ưu tiên | Việc | Nhắm vào | Lợi ước | Công |
|---|---|---|---|---|
| P0 | Tách phần ít chạy của mã dịch ra xa, xếp khối nóng cạnh nhau | 18% chờ nạp lệnh | 3 đến 8% | 1 đến 2 đêm |
| P0 | `cpu.nong`: dịch lại vùng nóng thành cả đoạn, giữ thanh ghi qua khối | số lệnh mỗi khung | 5 đến 15% | nhiều đêm |
| P1 | Gộp hai rào ở cửa gọi API | chi phí mỗi lời gọi | 1 đến 2% | nửa đêm |
| P1 | Hẹn giờ hiện ảnh thay cho ngủ | độ đều của khung | 0% FPS | 1 đêm |
| P2 | ETC2, EAC cho BC1, BC4, BC5 | RAM | nhỏ khi đã có ASTC | 1 đêm |
| P2 | Nhạc trưởng tự thử công tắc | tự chỉnh theo máy | nhỏ, vì các đòn còn lại dưới ngưỡng 3% nó bắt được | nhiều đêm |

```
LỢI LỚN  │ xếp lại mã nóng        │ cpu.nong
─────────┼────────────────────────┼──────────────────
LỢI NHỎ  │ gộp rào, hẹn giờ ảnh   │ nhạc trưởng, ETC2
         └── CÔNG ÍT ─────────────┴── CÔNG NHIỀU
```

Dừng một hướng khi hai lần đo liền không hơn 2%.

## 7. Nhìn từ nhiều phía, và theo quy mô

| Phía | Điều quan tâm | Nhận định |
|---|---|---|
| Kỹ thuật | Đúng trước, nhanh sau | Bộ thử điện thoại qua, trừ vài mục đã biết ở Direct3D 10, 11, 12 và âm thanh |
| Người chơi | Vào được, không bị tắt | Được, nếu bật hai công tắc |
| Vận hành | Lùi lại dễ | Engine chọn theo từng game, mặc định vẫn là Wine + Box64 |
| Bảo mật | Không đụng chống gian lận | Giữ nguyên |

**Tổng hợp:** engine mới đủ để dùng thử, chưa đủ để thay engine cũ.

| Quy mô | Vấn đề chính |
|---|---|
| Một máy, một game (nay) | FPS và RAM |
| Nhiều game | Hàm Windows còn thiếu, EXE 32 bit, .NET |
| Nhiều hãng chip | Driver Adreno, Xclipse chưa thử lần nào; chip không có LRCPC3 sẽ chậm hơn |

## 8. Cách kiểm và cách lùi

- Mỗi thay đổi về tốc độ hay RAM có công tắc riêng trong `engine/toi_uu.h`. Riêng P1 và P2 là sửa lỗi nên không có công tắc.
- PC: bộ `make test`. Điện thoại: `android/chay-song-song.sh`.
- FPS: đổi xen kẽ A B B A trong cùng một lượt chơi, vì máy nóng làm lượt sau luôn thấp hơn.
- Lùi: trong Vigil PC, ⋯ → Nâng cao → Engine → Wine + Box64.

## 9. Tổng hợp

```
Lỗi tự gây (P1 swapchain, P2 nhân, ngủ giữ nhịp) ──sửa──► dưới 10 → ~20 FPS
Bản thừa trong RAM (P5) ──xoá──► + gpu.astc ──► không bị tắt
                                                   │
Thứ tự nhớ (P3), khoá (P4) ──gọt──► +1 đến 2% mỗi cái
                                                   ▼
             Còn lại: luồng chính, 69 triệu xung mỗi khung
                   │ 18% nạp lệnh        │ chờ dữ liệu, số lệnh
                   ▼                     ▼
              xếp lại mã nóng        cpu.nong
                   └────► mục tiêu 55 triệu xung = 30 FPS
```

> "We should forget about small efficiencies, say about 97% of the time: premature optimization is the root of all evil. Yet we should not pass up our opportunities in that critical 3%." Donald Knuth, 1974

## 10. Nguồn

**Trong kho:** `docs/PLAN-v5.0-duet-Engine-Dong-Bo.md`, `docs/CON-THIEU.md`, `docs/THONG-KE-TOI-UU.md`, `docs/BO-SUNG-v1-VigilEngine-Gap-Audit.md`, `engine/toi_uu.h`, `tests/vk_thu.c`, và bản ghi FPS trên điện thoại đêm 24 sang 25/12/2026.

**Bên ngoài:**

| Nguồn | Dùng cho |
|---|---|
| [Android: cấp phát bộ nhớ trong game](https://developer.android.com/games/optimize/memory-allocation) | P5 |
| [Android: bị tắt vì thiếu RAM](https://developer.android.com/games/optimize/vitals/lmk) | P5 |
| [Android: giới hạn bộ nhớ mới của app](https://android-developers.googleblog.com/2026/08/app-broader-memory-limits.html) | P5 |
| [Arm: Vulkan trên máy di động](https://developer.arm.com/community/arm-community-blogs/b/mobile-graphics-and-gaming-blog/posts/vulkan-mobile-best-practices-and-management) | P1 |
| [Vulkan Samples: dùng lại command buffer](https://docs.vulkan.org/samples/latest/samples/performance/command_buffer_usage/README.html) | P5 |
| Knuth, D. (1974). Structured Programming with go to Statements. ACM Computing Surveys 6(4) | trích dẫn, ghi theo trí nhớ, chưa mở lại bản gốc |

Không tìm được ca thực tế của công ty khác có số liệu đủ tin để so, nên không nêu.

## Document Lineage

| Version | Document | Focus | Status |
|---|---|---|---|
| | PLAN-v5.0-duet-Engine-Dong-Bo.md | Thiết kế gốc | Còn dùng, mục 2 và 10 cần đọc cùng tài liệu này |
| v1 | SOLUTION-v1 (tệp này) | Rà theo số đo thật | Còn dùng cho số FPS và RAM |
| v2 | SOLUTION-v2-vigil-engine-diem-nang-cap.md | Đo thêm, sửa hai điểm của v1: luồng chính có chờ khoảng 18% khung, và 30 FPS cần bớt khoảng một phần ba số xung | Current |
