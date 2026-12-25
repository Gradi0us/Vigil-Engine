# SOLUTION-v2: Điểm đáng nâng cấp của Vigil Engine 5.0, và phần bổ sung cho bản Gemini

**Created**: 2026-12-25
**Last Updated**: 2026-12-25 (UTC+7), sau khi đo thêm buổi sáng và đối chiếu bản Gemini với mã nguồn
**Research Target**: nâng cấp và tối ưu sâu Vigil Engine 5.0 từ số đo đêm 24 sang 25/12
**Mode**: Planning · **Level**: L3-Analyze · **Type**: SOLUTION · **Language**: vi
**Context**: `SOLUTION-v1-vigil-engine-ra-lai-thiet-ke.md`, `UPGRADE-v1-VigilEngine-5.x-Max_gemini.md`, `engine/` tại `1b3dd8d`
**Status**: Completed

Máy đo: vivo, Dimensity 9500, Android 17. Game: Elden Ring 1280x720, đứng yên trong map, chạy ngầm (không vẽ ra màn hình), mức `cao` + `gpu.astc=1`. Số ở đây dùng để so các cách với nhau. FPS thật khi chơi vẫn lấy theo SOLUTION-v1: 18 đến 21 khi máy nóng.

## Key Findings

| # | Finding | Chi tiết | Bằng chứng | Độ tin cậy |
|---|---|---|---|---|
| 1 | **"14,5 ms mất tích" đã tìm ra** | Luồng chính chạy 82% khung (trong đó 4 đến 5% nằm trong nhân hệ điều hành), chờ được cấp nhân 6%, ngủ chờ luồng phụ 12% | `schedstat`, 8 cửa sổ đo | CAO |
| 2 | **Mã đã dịch chỉ có 30% là đường chính** | Bảng tra ngược 33%, lối phụ và hằng số 23%, đầu khối 12% | đọc 30.000 khối của bản ghi mã | CAO |
| 3 | **Phóng to bảng tra khối không giúp FPS** | Va chạm giảm từ 38% còn 6%, nhưng cả hai cỡ đều ra 19,0 FPS | mô phỏng, rồi A/B 4 lượt | CAO |
| 4 | **Khoá tốn 9% luồng chính ở đúng hai lệnh** | Lệnh lấy khoá 5,2%, lệnh nhả 3,6%. Nới thứ tự nhớ không giúp gì | lấy mẫu, rồi A/B 4 cặp | CAO |
| 5 | **Xếp lại nhân không tăng FPS** | Bốn cách xếp đều ra 20,0 đến 20,6 FPS | A/B 16 cửa sổ | CAO |
| 6 | **Xung mới là trần lớn nhất** | Nhân lớn nhất chạy được 4,2 GHz, lúc nóng chỉ còn 1,7 đến 2,0 GHz | đọc xung lúc đo | CAO |
| 7 | **Bản Gemini đúng hướng ở phần lớn, có 10 chỗ cần sửa** | Quan trọng nhất: bỏ cả hai rào ở cửa API là không an toàn, và phần RAM, FPS bị cộng quá tay | mục 2 | CAO |

## Table of Contents

1. Một khung đi đâu
2. Bổ sung và sửa bản Gemini
3. Giả định bị lật
4. Các điểm nâng cấp, từng cách một
5. Ước tính, có đủ 30 FPS không
6. Thứ tự làm
7. Nhìn từ nhiều phía, và theo quy mô
8. Cách kiểm và cách lùi
9. Tổng hợp
10. Nguồn

---

## 1. Một khung đi đâu

**S**: engine mới ngang engine cũ, 18 đến 21 FPS khi nóng. **C**: cần 30, và SOLUTION-v1 nói luồng chính bận gần trọn khung. **Q**: nâng cấp chỗ nào thì đáng? **A**: sắp lại mã đã dịch trước, rồi giảm tổng công việc của mọi nhân để máy giữ được xung.

```
Khung khoảng 41 ms (24,3 FPS, máy còn mát)
├─ chạy mã của game và engine   ~32 ms  ████████████████████████████████
├─ trong nhân hệ điều hành       ~2 ms  ██
├─ sẵn sàng mà chưa có nhân    ~2,5 ms  ██▌
└─ ngủ chờ luồng phụ             ~5 ms  █████
```

**Sửa SOLUTION-v1:** câu "luồng chính hầu như không chờ" không đúng. Nó chờ khoảng 18% khung. Trong một khung ghi được trọn vẹn (45 ms) có 4 lần ngủ dài từ 0,36 tới 1,55 ms, đều do luồng phụ đánh thức. Không thấy lần nào chờ GPU.

Cũng trong đoạn đó, luồng chính đánh thức luồng khác 450 lần trong 66 ms, khoảng 300 lần mỗi khung. Mỗi lần là một lời gọi hệ thống. Đây là phần lớn của mục "trong nhân hệ điều hành", theo suy luận từ số lần, chưa đo riêng.

### Thời gian chạy mã nằm ở đâu

| Phần của luồng chính | Tỷ lệ |
|---|---:|
| Tính số nguyên | 37,7% |
| Đọc ghi thường | 20,1% |
| Rẽ nhánh | 16,1% |
| Đọc ghi có giữ thứ tự | 14,9% |
| Lệnh rào `dmb` | 6,5% |
| Dò xem có ai bắt dừng | 2,6% |
| Véc tơ | 2,2% |

Bảng tính trên mã đã dịch. Ngoài ra 15,5% luồng chính nằm ở mã C của engine và thư viện.

Mã rất phẳng: phải gộp 2.207 khối mới đủ 80% thời gian, 4.880 khối mới đủ 90%. Không có vòng lặp nhỏ nào để sửa tay. Ngoại lệ duy nhất là hai lệnh khoá ở mục 4.4.

## 2. Bổ sung và sửa bản Gemini

### 2.1 Chỗ đã đúng, giờ có số đo đỡ

| Mục Gemini | Kiểm được | Nhận định |
|---|---|---|
| `14,5 ms` nằm ngoài bộ đếm `:u` | Đúng, và đã tách xong ở mục 1 | Không cần làm Đợt 0 nữa |
| Chỉ 25 đến 35% mã là mã nóng | Đo được 30,5% | Đúng |
| Tách ba vùng mã (1A) | Mã nóng của luồng chính từ 5.001 trang còn 449 nếu xếp liền | Đúng, làm trước tiên |
| BC1, BC4, BC5 phình gấp đôi, BC6H gấp 8 | Đúng theo mã ở `d3d_bc.c` | Đúng về tỷ lệ, chưa biết game có bao nhiêu MB mỗi loại |
| `mem.nguoi` chỉ nên chạy lúc tải hoặc thiếu RAM | Hợp với 18,5 so với 18,3 | Nên làm |
| Không gộp rào giữa hai lần ghi | Đúng, gộp thì luồng khác có thể thấy cờ trước dữ liệu | Giữ nguyên tắc này |

### 2.2 Chỗ cần sửa trước khi giao ai làm

| # | Bản Gemini viết | Thực tế | Nên làm |
|---|---|---|---|
| 1 | Thu bảng tra còn 15 bit (1C) | Va chạm tăng từ 38% lên **64%** thời gian chạy theo mô phỏng. Phóng to thì không lợi, thu nhỏ thì chưa đo | Giữ 17 bit, xem mục 4.2 |
| 2 | Đổi **cả hai** rào ở cửa API thành NOP, "0 rủi ro" (1D, xếp hạng 1) | Rào thứ nhất giữ việc đọc cờ dừng đứng trước các lần đọc sau nó. Bỏ nó thì luồng có thể chạy tiếp với dữ liệu cũ sau khi bị dừng. Chỉ rào thứ hai là thừa | Bỏ một rào. Lợi rất nhỏ: toàn bộ đoạn mã chung, gồm cả cửa này, chỉ là 1,9% luồng chính |
| 3 | Gộp rào cho các lần ghi trong cùng một dòng 64 byte (1E, ý 2) | ARM không hứa thứ tự giữa hai lần ghi khác địa chỉ, kể cả cùng dòng | Bỏ ý này |
| 4 | Bỏ rào trước lệnh nguyên tử (1E, ý 1) | Mã hiện tại vốn không đặt rào ở đó (`jit.c:858`, `880`) | Không còn gì để làm |
| 5 | `gpu.luong` rút 3 đến 6 ms khỏi luồng chính (4D) | Driver Mali chỉ chiếm 1,7% luồng chính, tức khoảng 0,6 ms. Game đã tự ghi lệnh vẽ trên 7 luồng phụ | Hạ xuống P2, và chỉ đáng cho game DX11 một luồng |
| 6 | `XInput` 7/7 hàm chỉ trả hằng số (5C) | Các hàm đã nối vào tay cầm thật (`nt_gui.c:857`). Tệp `do-phu` tự sinh báo sai | Sửa bộ sinh báo cáo, không viết lại XInput |
| 7 | EAC cho ảnh pháp tuyến "mịn hơn RG8" (3A) | EAC nén có mất mát, mỗi khối 4x4 chỉ có 8 mức mỗi kênh. Bản mở nén RG8 mới gần như nguyên gốc | Vẫn dùng được, nhưng phải để người dùng tự bật như `gpu.astc` |
| 8 | RAM giảm 2,2 đến 3,0 GB (9.2) | Cộng đúng các dòng trong bảng đó chỉ được **0,7 đến 1,2 GB** | Mục tiêu thực tế là khoảng 8,3 đến 8,8 GB |
| 9 | `sched_setaffinity` bị chặn trên vivo; dùng cổng adb 5041 | Xếp nhân chạy được. Cổng 5037 chạy bình thường | Bỏ hai ghi chú này |
| 10 | Bộ thử đang hỏng ở `crt`, `chu_32`, `sys`, `seh`, `proc` (5A) | Cả năm **đều qua trên điện thoại** với mã hiện tại. Chỗ đỏ là bản chạy trên PC: container không có phông chữ (`chu_32`), và nhiều khả năng do bộ giả lập ARM không mở được tiến trình con (`proc`, `sys`) | Sửa môi trường thử trên PC để khỏi báo nhầm |

Ba chỗ nữa cần thận trọng:

- **Bộ nhớ có đệm cho dữ liệu tải lên (2B).** Game giữ vùng nhớ mở suốt và không báo đã ghi chỗ nào. Muốn dùng loại này thì trước mỗi lần nộp phải làm sạch cả vùng (184 MB), có thể đắt hơn phần tiết kiệm được. Chỉ hợp với vùng đọc ngược (READBACK), nơi CPU đọc nhiều.
- **Ảnh chỉ sống trên tile (2A).** Direct3D 12 không khai trước ảnh nào là tạm. Chỉ biết khi game dùng `BeginRenderPass` hoặc `DiscardResource`. Phải đếm xem game có dùng không trước khi viết.
- **Bảng thời gian 9.1 cộng cả phần GPU vào khung.** Khung đang nghẽn ở CPU, nên bớt việc GPU không rút ngắn khung trực tiếp. Nó chỉ giúp gián tiếp qua nhiệt, và phần đó chưa ai đo.

## 3. Giả định bị lật

| Giả định | Đo được | Kết luận |
|---|---|---|
| Bảng tra trượt nhiều thì chậm (cũng là giả thuyết của tôi) | 20 bit và 17 bit cùng 19,0 FPS, cùng khoảng 80 triệu xung mỗi khung | **Bác bỏ.** Va chạm có thật nhưng ít khi phải trả giá |
| Lệnh khoá đắt vì nó bắt xả hết hàng ghi (giả thuyết của chính tôi) | Dùng loại nhẹ hơn: 80,8 so với 80,2 triệu xung | **Bác bỏ.** Nhiều khả năng do nhiều nhân giành nhau cùng một ô khoá, cần đo thêm |
| Dành riêng nhân lớn nhất cho luồng chính thì nhanh hơn | 20,5 so với 20,6 FPS | **Bác bỏ.** Có lúc bớt chờ nhân (7,7 còn 2,8%) nhưng FPS trung bình không đổi |
| Trang lớn 2 MB sẽ gỡ nghẽn nạp lệnh | Máy này cấp 0 KB trang lớn | Không dùng được ở đây. Máy khác có thể cấp |
| Có vài vòng nóng để dịch kỹ | 90% thời gian trải trên 4.880 khối | `cpu.nong` phải làm trên diện rộng, công lớn hơn dự tính |

## 4. Các điểm nâng cấp, từng cách một

### 4.1 Mã đã dịch quá loãng

Bộ xử lý chờ nạp lệnh từ bộ nhớ 15% số xung, trong đó 11,8% là phải đi xa hơn bộ đệm L2.

| Cách | Lợi ước | Công | Rủi ro | Kết luận |
|---|---|---|---|---|
| Tách bốn vùng: đường chính, lối phụ + hằng số, bảng tra ngược, đầu khối | 3 đến 6% | 2 đến 3 đêm | Vừa: phải giữ đúng việc bỏ khối và cache trên đĩa | **Chọn (P0)** |
| Sau khi tách, xếp khối nóng theo thứ tự chạy | thêm 1 đến 3% | 2 đêm | Vừa | Làm tiếp (P1) |
| Chỉ nén bảng tra ngược (8 còn 3 đến 4 byte mỗi lệnh) | 1 đến 2% | 1 đêm | Thấp | Để sau, thừa nếu đã tách |

```c
// Trước: tất cả nằm liền nhau trong vùng chạy được
[Block 64B][đường chính][lối phụ][hằng số][bảng tra ngược] [Block 64B]...

// Sau: vùng chạy được chỉ còn mã, đường chính của các khối nằm sát nhau
NONG  : [đường chính][đường chính][đường chính]...
LANH  : [lối phụ + hằng số]...
SO    : Block[], bảng tra ngược     // malloc thường, không chạy được
bảng tra khối: { rip, mã } 16 byte  // hết phải đọc rip ngay trước mã
```

Lưu ý khi làm:

- Vùng mã giới hạn 128 MB để lệnh nhảy với tới. Hằng số ở xa phải đọc bằng cặp `ADRP` + `LDR`, vì `LDR` một lệnh chỉ với tới 1 MB. Nên để hằng số ở vùng lạnh gần đó, hoặc gom lại dùng chung.
- Bảng tra 16 byte mỗi ô thì cùng số ô tốn gấp đôi bộ nhớ (1 thành 2 MB). Theo mục 4.2, cỡ bảng không ảnh hưởng thấy được.

### 4.2 Bảng tra khối

Khi mã nhảy tới nơi không biết trước, nó tra bảng. Trượt bảng thì phải gọi hàm C `find_code` (1,2% luồng chính, chưa kể lưu và nạp lại thanh ghi).

| Cỡ | Bộ nhớ | Một ngăn | Hai ngăn, cùng bộ nhớ |
|---|---:|---:|---:|
| 15 bit (Gemini) | 256 KB | 63,8% | 57,9% |
| 17 bit (nay) | 1 MB | 37,8% | 29,0% |
| 18 bit | 2 MB | 25,4% | 15,4% |
| 19 bit | 4 MB | 12,6% | 3,1% |
| 20 bit | 8 MB | 5,9% | 0,8% |

Con số là phần thời gian chạy nằm ở khối có thể bị khối nóng khác đẩy khỏi bảng.

| Cách | Lợi | Công | Rủi ro | Kết luận |
|---|---|---|---|---|
| Tăng lên 20 bit | 0%, đã đo | một dòng | tốn thêm 7 MB, bảng to dễ trượt bộ đệm dữ liệu | **Bỏ** |
| Nhớ sẵn đích ngay tại chỗ nhảy (1C của Gemini) | dưới 1%, suy từ kết quả trên | 1 đêm | Vừa: phải xoá khi bỏ khối | Để sau (P2) |
| Hai ngăn, 18 đến 19 bit | tương tự 20 bit | nửa đêm | Thấp | Bỏ |

### 4.3 Luồng chính chờ 18% khung

| Cách | Lợi ước | Công | Rủi ro | Kết luận |
|---|---|---|---|---|
| Làm nhanh việc luồng chính đang đợi: mã của luồng phụ hưởng chung 4.1 | theo 4.1 | không thêm | Thấp | **Chọn** |
| Luồng phụ quay chờ vài micro giây trước khi ngủ, để luồng chính khỏi gọi hệ thống | tối đa 2 ms mỗi khung | nửa đêm | Quay chờ làm máy nóng, mà nhiệt đang là trần | **Thử có công tắc (P1)** |
| Ghim luồng vào nhân | 0% | | | Bỏ, đã đo |

### 4.4 Khoá: 9% ở hai lệnh

| Cách | Lợi | Công | Rủi ro | Kết luận |
|---|---|---|---|---|
| Tìm xem đó là khoá nào, bao nhiêu nhân cùng giành | biết đường sửa | nửa đêm | Không | **Chọn (P0, đo trước)** |
| Nếu là khoá vùng nhớ heap của engine: chia vùng theo luồng | có thể vài % | 1 đến 2 đêm | Vừa | Tuỳ kết quả đo |
| Nới thứ tự nhớ | 0% | | Rủi ro đúng sai | Bỏ, đã đo |

### 4.5 Nhiệt và xung

Cùng một cảnh, 23,2 FPS khi hai cụm nhân lớn còn 2,3 đến 2,4 GHz, và khoảng 19 FPS khi còn 1,7 đến 1,8 GHz. Vì vậy mọi việc bớt được ở **bất kỳ** nhân nào hay ở GPU đều có thể trả lại bằng xung.

| Cách | Lợi | Công | Rủi ro | Kết luận |
|---|---|---|---|---|
| Đo số jun mỗi khung, coi là thước đo thứ hai bên cạnh FPS | chọn đúng việc | nửa đêm | Không | **Chọn (P0)** |
| Giữ dữ liệu vẽ trên tile (`local_read`, 2C của Gemini) | chưa biết | 3 đến 5 đêm | Vừa | P1, sau khi đếm số lượt vẽ đủ điều kiện |
| Bớt lượt nạp và lưu ảnh khi không cần | chưa biết | 1 đến 2 đêm | Vừa | P1 |

Không có cách nào ở đây giảm chất lượng hình, và engine không can thiệp vào phần giữ nhiệt của máy.

### 4.6 RAM

| Cách | Lợi | Công | Rủi ro | Kết luận |
|---|---|---|---|---|
| Đếm MB theo từng loại ảnh BC trong map | biết ETC2, EAC đáng hay không | 1 giờ | Không | **Chọn (P0, đo trước)** |
| ETC2, EAC cho BC1, BC4, BC5 | tối đa một nửa số MB của ba loại đó | 1 đến 2 đêm | Giảm chất lượng ảnh | P1, người dùng tự bật |
| Chạy mã từ tệp ánh xạ (`cpu.anhxa`) | khoảng 100 MB thành trang bỏ được | 2 đêm | Vừa | P1, làm sau 4.1 vì đổi định dạng cache |

Gemini còn đề nghị giảm bản gốc BC giữ kèm. Phần này đã chặn ở 64 MB (`d3d_bc.c:640`), nên lợi tối đa cũng chỉ chừng đó.

## 5. Ước tính, có đủ 30 FPS không

```
Đang dùng khi nóng (SOLUTION-v1)          68 - 70 triệu xung mỗi khung
Tách và xếp lại mã (4.1)                  -4%  đến  -9%
Bớt đánh thức, sửa khoá (4.3, 4.4)        -1%  đến  -5%
                                          ─────────────
Cộng lại                                  -5%  đến -14%   →  từ 20 lên khoảng 21 - 23 FPS
Cần cho 30 FPS ở cùng xung                -33%
```

**Các việc nhỏ này không đủ để tới 30 FPS khi máy nóng.** Phần còn thiếu phải đến từ hai nguồn: `cpu.nong` (dịch lại cả đoạn, bớt số lệnh) và xung cao hơn nhờ máy mát hơn. Cả hai đều chưa có số đo để hứa. Mức 33,7 FPS trong bản Gemini dựa trên các khoản ở mục 2.2 dòng 5 và phần GPU cộng thẳng vào khung, nên tôi không dùng con số đó.

SOLUTION-v1 ghi "cần bớt khoảng 20%". Phép tính đó dựa trên việc dùng 80% khung, trong khi thực tế luồng chính đã chạy 82% khung và chỉ đạt khoảng 20 FPS. Ở cùng mức xung và cùng tỷ lệ chờ, từ 20 lên 30 FPS cần bớt một phần ba.

## 6. Thứ tự làm

| Ưu tiên | Việc | Lợi ước | Công | Dừng khi |
|---|---|---|---|---|
| P0 | Đo: khoá nào nóng, MB theo loại ảnh, jun mỗi khung, số lượt vẽ gộp được | chọn đúng việc | 1 đêm | có đủ bốn con số |
| P0 | Tách bốn vùng mã (4.1) | 3 đến 6% | 2 đến 3 đêm | chờ nạp lệnh không giảm được 3 điểm |
| P1 | Xếp khối nóng theo thứ tự chạy | 1 đến 3% | 2 đêm | như trên |
| P1 | Quay chờ ngắn trước khi ngủ (4.3) | tối đa 2 ms | nửa đêm | jun mỗi khung tăng |
| P1 | `local_read`, bớt nạp lưu ảnh (4.5) | qua nhiệt | 3 đến 5 đêm | số lượt đủ điều kiện quá ít |
| P1 | `cpu.nong` | 5 đến 15% | nhiều đêm | thử tay 20 vùng mà dưới 6% |
| P2 | `cpu.anhxa`, ETC2 và EAC | RAM | 3 đến 4 đêm | |
| P2 | `gpu.luong` cho game DX11 | tuỳ game | 4 đêm | |
| Nhanh | Bỏ rào thừa **thứ hai** ở cửa API | dưới 0,3% | 5 phút | |

```
LỢI LỚN  │ tách vùng mã            │ cpu.nong, local_read
─────────┼─────────────────────────┼──────────────────────
LỢI NHỎ  │ rào thứ hai             │ gpu.luong, ETC2
         └── CÔNG ÍT ──────────────┴── CÔNG NHIỀU
```

Làm được cùng lúc mà không giẫm chân nhau: tách vùng mã (`jit.c`), đếm ảnh và lượt vẽ (`d3d_*.c`), đo khoá (chỉ đo). `cpu.nong` và `cpu.anhxa` phải đợi tách vùng xong.

## 7. Nhìn từ nhiều phía, và theo quy mô

| Phía | Điều quan tâm | Nhận định |
|---|---|---|
| Kỹ thuật | Không làm hỏng thứ tự nhớ | Mọi đề xuất bỏ rào phải qua `tests/` trước, trừ khi chứng minh được |
| Người chơi | FPS khi đã nóng, không phải lúc vừa vào | Luôn báo số nóng |
| Vận hành | Lùi lại từng việc | Mỗi việc một công tắc, tắt là y như cũ |
| Bảo mật | Vùng mã vừa ghi vừa chạy được | Tách vùng còn giúp bảng tra và sổ khối ra khỏi vùng chạy được |

**Tổng hợp:** tách vùng mã là việc duy nhất mà cả hai tài liệu, số đo và kinh nghiệm bên ngoài cùng chỉ vào.

| Quy mô | Vấn đề chính |
|---|---|
| Một máy, một game (nay) | Xung và mã loãng |
| Nhiều game | Game DX11 một luồng có thể nghẽn ở driver, khác hẳn Elden Ring |
| Nhiều hãng chip | Trang lớn có thể lợi hoặc hại tuỳ máy, phải dò lúc chạy |

## 8. Cách kiểm và cách lùi

- Công tắc mới dự kiến: `cpu.tach`, `nhip.quay`. Mặc định tắt cho tới khi đo có lợi.
- Đổi qua lại trong cùng một lượt chơi: `android/out/nh.sh` cho FPS, triệu xung mỗi khung, phần chờ nhân, phần trong nhân hệ điều hành.
- Phép thử phải thêm khi tách vùng: bỏ khối lúc luồng khác đang chạy trong đó, mã tự sửa, mở lại từ cache trên đĩa.
- Sửa công cụ đo: lệnh ghi bản đồ mã (`jit_map`) ghi địa chỉ lệch 8 byte, làm các bảng theo từng lệnh đêm qua lệch hai lệnh. Các số trong tài liệu này đã bù.
- Lùi: đặt công tắc về 0, hoặc trong Vigil PC chọn Wine + Box64.

**Giới hạn của số đo:** một máy, một game, một chỗ đứng yên. Máy nóng dần nên chỉ so các cách trong cùng một lượt.

## 9. Tổng hợp

```
   Khung 41 ms
   ├── chạy mã 32 ms ──┬── mã loãng 30% ───► tách vùng (P0) ──► xếp thứ tự ──► cpu.nong
   │                   ├── bảng tra trượt ─► đã đo, không đáng
   │                   └── khoá 9% ────────► đo xem khoá nào (P0)
   ├── hệ điều hành 2 ms ◄── ~300 lần đánh thức ──► quay chờ ngắn (P1)
   ├── chờ nhân 2,5 ms ──► ghim nhân: đã đo, không lợi
   └── ngủ 5 ms ◄── luồng phụ làm chậm ──► hưởng chung từ tách vùng
                         │
   Mọi việc bớt được ────┴──► máy mát hơn ──► xung cao hơn ──► FPS
                              (đo bằng jun mỗi khung)
```

> "[...] significant instruction-cache benefits – other emulators typically cannot reuse code when branching to a new target." Dougall Johnson, về việc Rosetta 2 dịch mỗi lệnh đúng một lần

## 10. Nguồn

**Trong kho:** `engine/jit.c`, `engine/d3d_vk.c`, `engine/d3d_bc.c`, `engine/nt_d3d12.c`, `engine/nt_gui.c`, `engine/dieu_phoi.c`, và số đo trên điện thoại sáng 25/12/2026.

**Bên ngoài:**

| Loại | Nguồn | Dùng cho |
|---|---|---|
| Trích dẫn, blog kỹ thuật | [Why is Rosetta 2 fast?](https://dougallj.wordpress.com/2022/11/09/why-is-rosetta-2-fast/) [DATED 2022] | 4.1, trùng lặp mã |
| Bài báo | [Processor-Tracing Guided Region Formation in Dynamic Binary Translation](https://www.iis.sinica.edu.tw/papers/wuj/22203-F.pdf): dịch theo vùng, x86-64 sang ARM64 nhanh hơn trung bình 1,13 lần so với cách gom vệt thường | cơ sở ước `cpu.nong` |
| Ca thực tế | [Meta BOLT](https://engineering.fb.com/2018/06/19/data-infrastructure/accelerate-large-scale-applications-with-bolt/) [DATED 2018]: xếp lại mã nhanh thêm 2 đến 15%, tuỳ chương trình | cơ sở ước 4.1 |
| Tin mới | [FEX 2604](https://fex-emu.com/FEX-2604/), tháng 4/2026: trang lớn cho vùng mã giảm một nửa số lần trượt bảng địa chỉ lệnh | mục 3, trang lớn |
| Số liệu chip | [Đo nhân Arm](https://jia.je/hardware/2025/09/10/arm-core-development/) | cỡ bộ đệm lệnh của C1-Ultra |

## Document Lineage

| Version | Document | Focus | Status |
|---|---|---|---|
| v1 | SOLUTION-v1-vigil-engine-ra-lai-thiet-ke.md | Rà thiết kế theo số đo đêm | Còn dùng cho số FPS và RAM. Phần "luồng chính hầu như không chờ" và "cần bớt 20%" thay bằng tài liệu này |
| v1 | UPGRADE-v1-VigilEngine-5.x-Max_gemini.md | Đề xuất tới dòng mã | Còn dùng, đọc cùng mục 2 |
| v2 | SOLUTION-v2 (tệp này) | Điểm nâng cấp, đối chiếu | Current |

## Related Documents

| Document | Relationship |
|---|---|
| `THONG-KE-TOI-UU.md` | Danh sách công tắc và số đo từng cái |
| `CON-THIEU.md` | Phần API Windows còn thiếu |

Tài liệu nên viết tiếp: SPEC cho việc tách bốn vùng mã.
