# Thống kê các lớp tối ưu của Vigil Engine

Đo ngày 24/12/2026 sau vòng viết thứ sáu, lúc máy rảnh. Máy: Xeon 2,3 GHz, 4 nhân. Bản ARM64 chạy qua qemu, GPU là bộ vẽ bằng CPU (lavapipe). **Không phải điện thoại: đọc bảng này để biết lớp nào làm việc, đừng đọc thành FPS.**

Cách đo: tắt rồi bật xen kẽ, 4 cặp, trung vị. "Chắc" là cả bốn cặp cùng chiều hoặc là số đếm. Chạy lại: `python3 tools/thongke.py --may x64 --vong 4 --lop <tên>`.

## 1. Lợi rõ ngay trên máy tính

| Lớp | Mặc định | Bài đo | Tắt | Bật | Chênh |
|---|---|---|---|---|---|
| `mem.tra` trả vùng RAM đã bỏ | bật | heap thả rồi để yên 9 giây | 223 MB | 59 MB | -74% |
| `mem.tra` | bật | 64 luồng ngủ 8 giây | 61,5 MB | 33,7 MB | -45% |
| `mem.motban` ảnh chỉ giữ một bản | bật | 200 khung, lúc yên | 320 MB | 71 MB | -78% |
| `mem.motban` | bật | 300 ảnh RGBA 1024 | 1.984 MB | 1.607 MB | -19% |
| `mem.motban` | bật | 300 ảnh BC7 1024 | 640 MB | 457 MB | -29% |
| `mem.motban` | bật | 2.000 buffer nhỏ | 64 MB | 20 MB | -69% |
| `mem.tepgpu` tệp đi thẳng vào GPU | bật | DirectStorage 64 MB, RAM thêm | 24,3 MB | 0,3 MB | -99% |
| `mem.tepgpu` | bật | DirectStorage 64 MB, tốc độ chép | 4.160 MB/s | 11.587 MB/s | gấp 2,8 |
| `mem.heap` heap không giành khoá | bật | cấp phát ở 4 luồng | 218 ns | 132 ns | -39% |
| `io.thumuc` nhớ danh sách thư mục | bật | mở tệp gõ sai hoa thường | 138 µs | 32 µs | -77% |
| `cpu.cache` lưu mã đã dịch | bật | mở lại chương trình, số lệnh ARM | 20,3 triệu | 17,2 triệu | -15% |
| `cpu.chep` nhận ra vòng chép | bật | vòng chép viết tay, lệnh mỗi byte | 5,50 | 0,17 | -97% |
| `nhip.ngu` luồng quay vòng thì ngủ | tắt | chờ một tín hiệu 3 ms, CPU đốt | 3,09 ms | 0,67 ms | -78% |

DirectStorage so với cách game thường làm (ReadFile, memcpy, upload): 1.324 tới 1.661 MB/s và tốn thêm 54 tới 65 MB RAM. Tệp nằm sẵn trong bộ đệm của máy nên đây là chi phí chép, không phải tốc độ đĩa.

## 2. Có lợi ở bài riêng, đo ở vòng trước, máy có tải

| Lớp | Mặc định | Bài đo | Tắt | Bật |
|---|---|---|---|---|
| `mem.motban` với texture MANAGED của Direct3D 9 | bật | 300 ảnh DXT5: RAM | 839 MB | khoảng 590 MB |
| | | 300 ảnh DXT5: nạp lâu hơn | 4,1 s | 5,0 s |
| `gpu.gop`, `gpu.nap` | bật | cảnh nhiều lượt vẽ: số lượt | 12 | 5 |
| | | ước tính MB đọc ghi bộ nhớ ngăn mỗi khung | 33 và 41 | 6 và 11 |
| `gpu.trung` | bật | Direct3D 12, 5.000 pipeline | 6,7 tới 8,9 s | 0,16 tới 0,18 s |
| `gpu.shader` | bật | số lệnh shader từ HLSL | | -66% |
| `gpu.cache` | bật | tạo một pixel shader từ lần thứ hai | 0,08 ms | 0,01 ms |

## 3. Chưa thấy lợi, hoặc có giá phải trả

| Lớp | Mặc định | Kết quả | Nên làm gì |
|---|---|---|---|
| `mem.khe` dọn RAM trong khe trống | bật | Máy có tải, khung nặng: khung quá 16,7 ms từ 62 còn 9 trên 270. Máy rảnh: không khác (1 so với 2 trên 432), thời gian dựng hình 6,98 còn 5,81 ms | Đo trên Vivo |
| `mem.thang` GPU đọc thẳng vùng CPU ghi | bật | Khối xoay Direct3D 11 tốn thêm 6,5% CPU | Đo trên Vivo, không lợi thì tắt |
| `gpu.shader` | bật | Khối xoay Direct3D 11 tốn thêm 3,4% CPU vì phải rút gọn shader lúc mở | Có lợi khi shader nặng và khi `gpu.cache` đã có |
| `mem.motban` | bật | DXT5 nạp chậm hơn khoảng 1 giây trên 300 ảnh, khoá đọc lại chờ GPU 6 ms | Chấp nhận đổi lấy RAM |
| `nhip.ngu` | tắt | Bớt CPU nhưng thức dậy trễ hơn: 4 thành 18 µs, việc nhiều luồng 2 thành 42 µs | Chỉ bật nếu Vivo nóng vì quay vòng |
| `mem.nguoi` đẩy phần nguội ra swap | tắt | Chưa chứng minh được lợi | Vivo thiếu RAM mới là nơi quyết |
| `mem.tranglon` | tắt | Đọc rải nhanh hơn 32% nhưng RAM có thể từ 4 lên 256 MB | Giữ tắt |
| `mem.tep` | tắt | Đọc tệp 256 MB: 260 còn 4 MB cần swap; cần lease của nhân, app Android có thể cấm | Thử trên Vivo |
| `io.doctruoc` `gpu.rao` `gpu.nen` `gpu.dungnen` `nhip.deu` `nhip.dem` `nhip.nop` | bật, trừ `io.doctruoc` và `nhip.dem` | Trong nhiễu ở các bài nhỏ này | Đo với game thật |
| `gpu.astc` | tắt | Giữ cỡ ảnh nhưng mất chút chất lượng | Chủ dự án quyết |
| `cpu.x87` | tắt | EXE 32 bit: nhân ma trận 794 còn 234 ms, thiên thể 1.148 còn 209 ms; bài dài 60.000 bước 9,7 còn 0,3 s | Bật khi đã thử với game 32 bit thật |
| `cpu.nong` `gpu.luong` `cpu.anhxa` | tắt | Chưa có mã trong kho | |

## 4. Bật hết so với tắt hết

| Bài | Tắt hết | Bật | Chênh |
|---|---|---|---|
| Cấp phát ở 4 luồng | 199 ns | 137 ns | -31% |
| Mở tệp gõ sai hoa thường | 96 µs | 29 µs | -70% |
| 8 luồng việc trên 4 nhân, CPU đốt mỗi khung | 23,9 ms | 11,8 ms | -51% (gồm cả `nhip.ngu`) |

## 5. So với bộ máy của Vigil PC mới nhất trên git

Vigil PC lấy ở nhánh `r11/measure` (`d4e91d2`) và `forge/split` (`6865dce`), chạy với đúng cài đặt của app. Chỉ phần dịch CPU so thẳng được trên máy tính. Cùng một mã nguồn, cả hai giữ thứ tự ghi nhớ.

**Số lệnh ARM phải chạy** (triệu lệnh, đếm từng lệnh, đã trừ phần khởi động, chạy lại ra y hệt):

| Bài | Vigil Engine 5.0 | Vigil PC | Chênh |
|---|---|---|---|
| mã kiểm CRC | 4,08 | 5,16 | -21% |
| gọi hàm đệ quy | 5,83 | 7,18 | -19% |
| sàng số nguyên tố | 20,02 | 26,45 | -24% |
| nhân ma trận | 133,66 | 147,49 | -9% |
| mô phỏng thiên thể | 17,93 | 19,50 | -8% |
| trộn số nguyên | 34,00 | 40,00 | -15% |

- Engine mới cần ít lệnh hơn ở cả sáu bài. Nhưng ở ma trận và thiên thể, engine dùng gấp đôi số lượt đọc có giữ thứ tự (19,4 so với 9,7 triệu ở ma trận), loại lệnh có thể đắt hơn trên chip.
- **Thời gian đo qua qemu thì ngược lại**: cộng sáu bài, engine mới 3,3 s, Vigil PC 1,9 s. qemu kiểm địa chỉ ở từng lượt đọc có thứ tự nên phạt đúng chỗ engine dùng nhiều. Không biết chip thật nghiêng về bên nào. Phải đo trên Vivo.
- Bản trước của tệp này ghi engine mới nhanh hơn 22 tới 30%. **Số đó sai, bỏ đi**: đo lúc cài đặt của Vigil PC chưa đúng bản đang dùng, và tính cả bài sắp xếp, nơi Vigil PC gọi thư viện Linux rồi gọi ngược về mã x86, chuyện không xảy ra khi chạy game qua Wine.
- Hai EXE do hai trình biên dịch khác nhau dựng, nên chênh vài phần trăm không nói lên điều gì.
- FPS, RAM khi chơi và độ ổn định **chưa so được**: engine mới chưa chạy trên điện thoại, còn Vigil PC đang chạy Elden Ring 22 tới 26 FPS trên máy thật.

## 6. Bản sửa thứ tự đọc ghi, ghép tối 24/12

Triệu lệnh ARM, trong ngoặc là số lượt đọc và ghi có giữ thứ tự:

| Bài | Trước, chế độ lỏng (có thể sai) | Trước, rào mọi chỗ | Nay |
|---|---|---|---|
| gọi hàm đệ quy | 5,83 (0) | 6,62 (1,20) | 5,83 (0) |
| sắp xếp | 21,46 (2,12) | 21,58 (2,56) | 21,55 (2,53) |
| in số ra chữ | 25,48 (1,90) | 26,10 (2,54) | 26,00 (2,43) |
| mô phỏng thiên thể | 8,93 (1,53) | 8,99 (1,63) | 9,01 (1,63) |

Đúng thứ tự như bản rào mọi chỗ. Lợi nhiều ở mã gọi hàm dày, gần như không đổi ở mã tính toán. Thêm công tắc `cpu.x87`: EXE 32 bit dùng số thực kiểu cũ nhanh hơn ít nhất 3 lần ở bài tính nặng, kết quả khớp từng bit, vẫn để tắt cho tới khi thử với game thật.

## 7. Đo trên điện thoại, sáng 25/12

Elden Ring, cùng chỗ đứng trong map, 1280x720, chạy trong app Vigil PC trên màn hình thật, máy nóng (vỏ 41 tới 43 độ).

| Lượt | Engine | FPS | Xung nhân 7 / nhân 5 |
|---|---|---|---|
| 1 | Wine + Box64 (R11) | 19,9 | 1,93 / 2,20 GHz |
| 2 | Vigil Engine, mức cao, `gpu.astc` | 21,8 | 1,83 / 2,20 GHz |
| 3 | Vigil Engine, mức cao, `gpu.astc` | 21,7 | 1,75 / 2,20 GHz |
| 4 | Wine + Box64 (R11) | 19,4 | 1,77 / 2,20 GHz |

**Đo lại buổi trưa thì hai bên ngang nhau, xem mục 9.** Ở lượt đo sáng này hơn khoảng 11%. Hai điều phải kèm theo con số này: engine mới có nén ảnh ASTC (giảm nhẹ chất lượng), và tắt `gpu.astc` thì Android đóng game vì thiếu RAM trước khi vào map. Mỗi lượt của bản cũ chỉ có một tới hai mốc FPS.

Các công tắc mới:

| Công tắc | Kết quả | Ghi chú |
|---|---|---|
| `gpu.hoi` | GPU 41,9 xuống 36,5 ms mỗi khung (-13%), số pass 297 xuống 167 | có trong mức cao |
| `gpu.nho` | 7 luồng dựng hình bớt khoảng 2,5% chu kỳ | có trong mức cao |
| `cpu.cuahinh` | bớt khoảng 0,5%: phần chờ chuyển sang chỗ đọc descriptor | có trong mức cao |
| `cpu.tach` | không gộp vào mức cao: một lần văng chưa rõ nguyên nhân | mặc định tắt |

Đã đo và bỏ, để khỏi làm lại:

- Ghi theo dãy bằng `STLUR`: dãy từ 4 lệnh ghi trở lên chỉ chiếm 0,4% luồng chính.
- Nhả khoá bằng ghi thường: lợi khoảng 1%, nhưng mỗi lần có luồng ngủ chờ khoá phải gọi `membarrier`, nên dễ mất hết. Bỏ theo phép tính, chưa dựng thử.
- Trang lớn: luồng chính chờ TLB 5,2% (dữ liệu) và 1,2% (mã). Máy đã tự cấp trang 64 KB cho bộ nhớ riêng.

Trần xung là của hệ thống, theo nhiệt độ vỏ. Một luồng quay một mình, không có game: vỏ từ 36 độ trở lên chỉ được 2,3 GHz, từ 35,5 xuống tới 32,2 độ được 2,75 GHz, trong khi nhân lớn nhất ghi 4,21 GHz.

## 8. Trưa 25/12: dồn swap mới là thứ kéo FPS xuống

**Kết luận:** command buffer nghỉ trong driver giữ hơn 700 MB. Trả lại chỗ đó (`mem.lenhdu`, mặc định bật) thì cảnh trong map của Elden Ring từ trung bình 16,1 lên 22,3 FPS, không đụng tới hình.

Đo ở máy vivo, cùng cảnh, mức cao, `gpu.astc`, chạy ngầm, mỗi lượt 3 mốc:

| Lượt | `mem.lenhdu` | FPS | Trang kéo từ swap mỗi giây |
|---|---|---|---|
| 1 | tắt | 17,0 / 13,6 / 13,7 | 63.000 / 70.000 / 59.000 |
| 2 | bật | 22,7 / 23,7 / 20,6 | 9.000 / 8.000 / 26.000 |
| 3 | tắt | 16,6 / 13,2 / 22,7 | 67.000 / 87.000 / 25.000 |

Trong một lượt, FPS đi ngược với số trang kéo từ swap. Lượt nào swap yên thì cũng được khoảng 23 FPS.

Heap của tiến trình lúc ở trong map (`mallinfo`), khoảng 2.060 MB khi tắt, 1.340 MB khi bật mà chỉ bỏ số bản thừa; bật đầy đủ còn trả cả RAM cũ của bản dùng lại:

| Ai giữ | MB |
|---|---|
| 132 command buffer nằm không, mỗi bản giữ mức lớn nhất từng ghi | 635 |
| 8.800 pipeline | 366 |
| Khoảng 7.000 shader module (gồm bản SPIR-V của engine cho khoảng cắt) | 123 |
| Kho pipeline của driver | 57 |
| Phần của engine | khoảng 340 |

`vkResetCommandPool` thường không trả gì trên driver này; phải có `RELEASE_RESOURCES`.

Mức cao có thêm `cpu.goc` (dịch thẳng RDTSC, MXCSR, PUSHF/POPF, lệnh bit trên bộ nhớ, TlsGetValue): bớt khoảng 1% chu kỳ, FPS không đổi ngoài sai số.

Giá của lệnh ARM giữ thứ tự nhớ, đo bằng vòng lặp riêng: `LDAPUR` gần như miễn phí ở mọi nhân; `LDR + DMB ISHLD` khoảng 8 chu kỳ ở nhân lớn, 14 ở nhân nhỏ; `DMB ISHST + STR` hơn ghi thường khoảng 5; `STLUR` khoảng 17 ở nhân lớn nhưng không tốn gì ở bốn nhân nhỏ.

## 9. So lại với Wine + Box64, trưa 25/12, trong app

Elden Ring, cùng chỗ đứng, 1280x720, engine mới có `mem.lenhdu`, mức cao và `gpu.astc`. Mỗi lượt đo 24 giây, tắt game giữa các lượt.

| Lượt | Engine | FPS | Số nhân CPU dùng | RAM và swap cả máy | Nhân 7 / nhân 5 | Vỏ |
|---|---|---|---|---|---|---|
| 1 | Wine + Box64 (R11) | 21,8 | 4,70 | 14,35 GB | 2,05 / 2,40 GHz | 39,4 độ |
| 2 | Vigil Engine | Android đóng vì thiếu RAM | | | | |
| 3 | Vigil Engine | 21,5 | 4,33 | 17,29 GB | 1,93 / 2,20 GHz | 40,8 độ |
| 4 | Wine + Box64 (R11) | 22,1 | 4,78 | 13,95 GB | 2,10 / 2,40 GHz | 40,0 độ |

Ngang nhau về FPS. Con số hơn 11% buổi sáng không lặp lại. Engine mới tốn ít CPU hơn khoảng 7% mỗi khung nhưng nhiều hơn khoảng 3 GB, và còn bị đóng vì thiếu RAM. Lượt đo riêng trước đó trong app, máy mát hơn: 23,1 FPS khi đứng yên, 23,8 khi di chuyển.

Lúc chưa mở game, máy đang dùng 7,9 GB.

## 10. Bản 1.0-rc, chiều 25/12: phần nguội xuống bộ nhớ máy, chia luồng theo sức nhân

**Kết luận:** `mem.odia` bớt chừng 4 GB mà không mất FPS, bật mặc định. `nhip.vai` thêm 1 tới 2% FPS, nằm trong mức cao.

### `mem.odia`

zram nằm ngay trong RAM, nên trang bị đẩy ra đó vẫn tốn chỗ. Ô 2 MB nào máy đã tự đẩy ra từ 3/4 trở lên thì engine chuyển hẳn xuống một tệp trong bộ nhớ máy. Đo ngầm, mức cao và `gpu.astc`, cùng cảnh:

| Lượt | `mem.odia` | FPS | RAM và swap cả máy |
|---|---|---|---|
| 1 | tắt | 26,8 | 17,8 GB |
| 2 | bật | 21,8 | 14,0 GB |
| 3 | bật | 25,9 | 13,5 GB |
| 4 | tắt | 24,9 | 17,9 GB |
| 5 | bật | 25,3 | 14,2 GB |

Lượt 2 có bật thêm `mem.shaderxong` và chậm hơn hẳn, chưa rõ vì sao; lượt 3 và 5 không lặp lại. `mem.shaderxong` và `mem.maygame` chưa cho thấy lợi gì nên vẫn tắt.

### `nhip.vai`

Engine đọc sức từng nhân lúc chạy. Luồng game bận nhất được ở tầng nhân mạnh, luồng khác nhường nhân mạnh nhất, việc nền ở tầng yếu. Bật tắt xen kẽ trong cùng một phiên, mỗi đoạn 10 giây:

| Phiên | Tắt | Bật | Số cặp |
|---|---|---|---|
| Máy đang nóng dần | 23,1 | 23,6 | 7 |
| Máy nóng hẳn (vỏ 41 độ), có đo xung thật | 22,4 | 22,5 | 6 |

Lợi ít vì bộ xếp lịch của Android vốn đã đặt luồng này lên nhân lớn, lúc nóng còn tự chuyển sang nhân kế.

### So với Wine + Box64 trong app

Lượt nào cũng chờ vỏ xuống dưới 28 độ rồi mới mở game, đo 24 giây khi đứng yên trong map.

| Lượt | Engine | FPS | Số nhân CPU dùng | RAM và swap cả máy | Vỏ lúc đo xong |
|---|---|---|---|---|---|
| 1 | Wine + Box64 | 22,6 | 4,78 | 13,64 GB | 39,8 độ |
| 2 | Vigil Engine | 22,3 | 4,18 | 12,60 GB | 39,2 độ |
| 3 | Wine + Box64 | 22,5 | 4,75 | 14,17 GB | 39,4 độ |
| 4 | Vigil Engine | 23,1 | 4,26 | 16,28 GB (hết hạn mức ghi 8 GB mỗi giờ) | 38,9 độ |
| 5 | Vigil Engine, hạn mức 16 GB | 22,5 | 4,27 | 13,55 GB | 39,0 độ |

Hai lượt khác bắt đầu lúc máy còn nóng nên không tính.

## Tối ưu chung cho mọi chương trình (25/12)

Đo bằng chương trình thật, việc cố định, ghim một nhân lớn, đếm chu kỳ CPU nên không phụ thuộc xung và nhiệt.

### `cpu.nha`: ghi bằng STLR, bật mặc định

x86 bắt các lượt ghi hiện ra đúng thứ tự. Trước đây mỗi lượt ghi có một lệnh rào `DMB ISHST` đứng trước. Trên nhân lớn, rào và ghi tốn 6 chu kỳ, còn `STLR` chỉ 1. Kiểu ghi `STLR` từng thử và thấy chậm là do `LDAPUR` đứng sau nó phải đợi 16 chu kỳ; `LDAPR` không kèm độ lệch thì không bị.

| Chương trình | Rào | `cpu.nha` | Chênh |
|---|---|---|---|
| SQLite | 7.120 M | 3.603 M | -49% |
| OpenTTD, 6.000 nhịp | 1.156 M | 973 M | -16% |
| zstd | 712 M | 618 M | -13% |
| Lua, `cpu`, `khoi` (một luồng, vốn không cần rào) | | | trong khoảng 0,5% |
| Luồng chính của Elden Ring, mỗi khung | 93 M | 62 đến 77 M | -18 đến -33% |

Nhân nhỏ: SQLite -34%, zstd -21%, OpenTTD -5%. Phép thử thứ tự bộ nhớ trên điện thoại: hàng chục triệu lượt, 0 kết quả bị cấm. Mới đo trên một chip (Dimensity 9500); chip khác có thể khác, tắt bằng `cpu.nha=0`.

**FPS trong game chưa có số tin được.** Các lượt đo ngầm hôm nay rơi vào nhóm nền của Android: máy ép RAM của tiến trình ra swap và hạ xung, bật hay tắt `cpu.nha` đều tụt xuống dưới 6 FPS sau vài chục giây. Phải đo lại trong app, máy mở khóa.

### Bộ lưu mã dịch và REP MOVS

- Một hàm trả kết quả bằng cờ từng làm cả bộ lưu bị bỏ: OpenTTD dịch lại 27.215 khối mỗi lần mở, nay khoảng 155.
- Chỗ đọc ghi lệch mốc 16 byte được nhớ lại: 867 lần vấp mỗi lần mở, nay 6.
- `REP MOVS` chồng lấn chép theo khối tăng gấp đôi thay vì từng byte. Ba việc cộng lại: OpenTTD bớt 24 đến 26% chu kỳ, chưa kể `cpu.nha`.

## FluidMotion và mã tự sửa (26–27/12)

Elden Ring trong app, 1600x720, `cao`, `gpu.astc=3`, `gpu.bctep=1`, cùng điện thoại. Mỗi dòng một lượt nên chênh dưới 2 FPS chưa kết luận được.

| Cấu hình | FPS thật, đứng yên | Ghi chú |
|---|---|---|
| `cpu.tusua=0` | 27 đến 30 | mốc |
| `cpu.tusua=1`, bản đầu | 20 đến 22 | coi cả mã trong EXE là tự sửa, đã bỏ |
| `cpu.tusua=1`, bản hiện tại | 25 đến 28 | chỉ theo dõi mã sinh lúc chạy |
| `hinh.fluid=2` | 20 đến 24, hiện ra 30 đến 41 | GPU thêm 9 đến 18 ms mỗi khung sinh |

Khi nhân vật chạy liên tục (40 giây): trung bình 25,3, thấp nhất 9, nửa sau 30,1. Từ nay số FPS trong game đo lúc di chuyển.
