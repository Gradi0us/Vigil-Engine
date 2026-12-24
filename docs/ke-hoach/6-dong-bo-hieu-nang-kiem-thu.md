# Chương 6: Đồng bộ, hiệu năng và kiểm thử

Chương này gồm hai nửa: 20 việc SYN lo cho CPU, bộ nhớ, GPU và màn hình thôi chờ nhau, và 24 việc TST lo cho mỗi thay đổi đều được chứng minh là đúng.
Khác với Vigil PC 4.6.x, mã đã dịch, Windows API, lớp Vulkan và chỗ trình ảnh nay nằm trong **một tiến trình**. Vì vậy sổ khung không cần nhớ chung nữa, và engine tự biết ai đánh thức ai.
Thứ tự làm nửa SYN: ghi sổ và phân loại chờ trước (SYN-01 tới SYN-06), rồi mới tới từng đòn (SYN-07 tới SYN-18), cuối cùng để nhạc trưởng tự chọn (SYN-19, SYN-20). Mỗi việc ở đây nói rõ phần nào do chương khác làm.
Thứ tự làm nửa TST: TST-01, TST-15, TST-19, TST-20 đi đầu tiên, trước cả việc của các chương khác, vì chúng quyết định nhiều người có làm song song được hay không.
Rủi ro 1: phần việc của driver Vulkan trước đây chạy ở tiến trình Prism, tốn 43% một nhân [đo], nay dồn vào luồng của game. Chưa ai biết phần nào là driver, phần nào là phí qua lại giữa hai tiến trình.
Rủi ro 2: mô hình khung hình chỉ khớp với một game trên một máy. Mọi con số lãi dưới đây chỉ dùng để xếp thứ tự việc, không phải lời hứa.
Rủi ro 3: các giá trị kỳ vọng trong bộ thử hiện do người viết đặt ra từ tài liệu, chưa lần nào chạy trên Windows thật (TST-05).
Ký hiệu: [đo] từ điện thoại của dự án, chạy bản 4.6.x. [mây] chạy trên máy chủ. [mô hình] từ `sim/khung.py`. [mã] đọc trong mã nguồn. [web] tài liệu ngoài. [ước] suy ra. [đếm] đếm trong kho. "Chưa kiểm" là chưa ai xác nhận.

## Ngân sách một khung 33,3 ms

Số lấy từ mô hình trong `sim/khung.py`, bộ tham số `FIT`, 8 hạt giống, 500 khung mỗi hạt. Cột đích dùng: hai khung xếp hàng, luồng chính bớt 8%, pha luồng phụ bớt 12%, GPU bớt 5%, khe GPU còn một phần ba. Hai đường CPU và GPU chạy cùng lúc, nên mỗi đường tự cộng đủ một khung.

| Khoản | Nay | Đích | Nguồn |
|---|---:|---:|---|
| Luồng chính làm việc | 28,0 | 25,8 | [mô hình]. Số đo gần nhất là 86 triệu chu kỳ mỗi khung ở q68 [đo] |
| Pha luồng phụ mà luồng chính phải đợi | 6,2 | 5,5 | [mô hình] |
| Đánh thức qua lại, 9 lượt mỗi khung | 1,2 | 1,2 | [mô hình], 0,13 ms một lượt là giả định |
| Luồng chính ngủ chờ GPU | 4,0 | 0,7 | [mô hình]. Đo được 4 tới 7 ms [đo] |
| **Đường CPU** | **39,4** | **33,1** | 39,4 ms khớp số [đo] |
| GPU vẽ | 34,2 | 32,5 | 34,2 là [đo], 32,5 là [mô hình] |
| GPU trống dù việc đã xếp hàng | 1,8 | 0,5 | [mô hình]. Đo được 2,6 ms [đo] |
| GPU đói vì CPU chưa nộp | 3,5 | 0,1 | [mô hình]. Đo được 2,3 ms và 3,5 ms chưa rõ [đo] |
| **Đường GPU** | **39,4** | **33,1** | |

Đọc thêm từ cùng mô hình:

| Trường hợp | Khung trung bình | Mức 95% |
|---|---:|---:|
| Đích, máy mát | 33,1 ms | 40,2 ms |
| Đích, máy nóng (CPU chậm thêm 8%) | 34,9 ms | 42,0 ms |
| Đủ các đòn trừ khung đệm | 36,4 ms | 42,5 ms |
| Đích, nhưng pha luồng phụ dài hơn nay 20% vì phải gánh việc của driver | 34,4 ms | 41,5 ms |

Vậy 33,3 ms là mức **trung bình** lúc mát, chưa phải mức thấp nhất. Không có khung đệm thì mục tiêu này không đạt được bằng các đòn ở đây [mô hình].

Phần engine tự tiêu phải nằm gọn trong các mức sau, vượt là lỗi chặn nhập mã:

| Khoản của engine | Trần mỗi khung | Nguồn |
|---|---|---|
| Ghi sổ và sự kiện chờ, cộng mọi luồng | 0,03 ms, tức 0,1% | mức cho phép của kế hoạch 5.0, chưa đo |
| Nhạc trưởng và đọc sổ | 0,01 ms | [ước] |
| Lần đường găng ở luồng nền | 0,3% một nhân | [ước] |
| Dịch mã trên luồng chính sau khi vào cảnh | 1 ms ở 99% số khung | mục tiêu của CPU-18 |
| Việc driver Vulkan trên luồng game | chưa biết | Prism dùng 43% một nhân, tức khoảng 17 ms CPU mỗi khung 39,4 ms [đo], gồm cả giải mã vòng lệnh lẫn driver |

## Các đòn của 4.6.1 và 4.6.2 sang engine mới

| Đòn cũ | Trong engine mới | Việc |
|---|---|---|
| N1, thêm một khung đệm | **Đi tiếp.** Không sửa VKD3D nữa, engine giữ chính cái semaphore đó | D3-14, SYN-07 |
| N2, đường găng từ bản ghi Perfetto | **Đổi.** Chạy ngay trong app, vì engine tự ghi ai đánh thức ai | SYN-05 |
| N3, đọc ngược không bộ đệm | **Đổi.** Lỗi cũ do Prism chỉ cấp `system-uncached`. Nay DXVK và VKD3D thấy đúng loại nhớ driver đưa ra. Vẫn phải đo | SYN-13 |
| K1, giữ nén ảnh khung | **Đi tiếp** ở chương 3. Hai điều dễ quên: cờ phải tính bằng cùng một hàm cho `vkCreateImage` và `vkGetDeviceImageMemoryRequirements`, và hai ảnh giống hệt cùng sống ở một chỗ trong heap thì phải giữ `ALIAS_BIT` | D3-37 |
| K2, vá khe GPU giữa hai lần nộp | **Đi tiếp**, cùng luật ba điều kiện. Phần sửa cờ `RING_STATUS_WAIT` và `SUBMIT_BATCH` biến mất cùng vòng lệnh | SYN-16, D3-29, D3-36 |
| K3, nhường nhân | **Đi tiếp**, dễ hơn, vì bộ dịch và lớp chờ cùng một nhà | SYN-08, SYN-10 |
| K4, ghi descriptor thẳng | **Mất phần khó.** Không còn chia sẻ bộ nhớ qua tiến trình. Nhưng lỗi driver còn nguyên: texel buffer qua descriptor buffer đúng 0 trên 20 lần [đo], nên lớp Vulkan phải tự thử lúc mở máy rồi mới cho thấy phần mở rộng này | D3-26, D3-12 |
| Rút ngắn đường báo GPU xong | **Đổi.** Năm chặng (driver, luồng chờ của Prism, vòng nhớ, luồng `vkd3d_fence`, luồng chính) còn ba | D3-29, SYN-09 |
| Bớt phí client Vulkan, 3,3% CPU của game [đo] | **Mất hẳn**, không còn đóng gói lệnh | D3-01 |
| Ghim luồng chính vào nhân mạnh nhất, tách phiên ADPF, bỏ thêm rào bộ nhớ | **Không làm lại.** Đã đo, không lãi | không |
| Sổ khung ở trang nhớ chung giữa game và Prism | **Mất.** Thành biến thường trong tiến trình. Bố cục giữ nguyên để công cụ ngoài đọc được | SYN-01 |

## Bảng công tắc

Mọi công tắc nằm trong một bảng (SYN-02). Tên cũng là biến môi trường. "Đổi nóng" là đổi được giữa hai khung. Chỉ dòng ghi "được" ở cột nhạc trưởng mới giao cho nó tự thử. Công tắc của chương khác, ví dụ `VIGIL_WAIT` của NT-04, cũng đăng ký vào đây.

| Công tắc | Mặc định | Đổi nóng | Nhạc trưởng | Việc |
|---|---|---|---|---|
| `VIGIL_LEDGER` | bật | không | không | SYN-01, SYN-04 |
| `VIGIL_LATENCY` 0, 1, 2 | 0 | chỉ tăng | không, vì đổi độ trễ điều khiển | SYN-07 |
| `VIGIL_BUFFERS` 0, 1 | 0 | khi tạo swapchain | không | SYN-07 |
| `VIGIL_SPIN` 0, 1, 2 | 1 | được | được | SYN-08 |
| `VIGIL_WAKE` | tắt | được | được | SYN-09 |
| `VIGIL_DONATE` | tắt | được | được | SYN-10 |
| `VIGIL_BOOST` | tắt | được | được | SYN-11 |
| `VIGIL_HINT` | tắt | được | được | SYN-12 |
| `VIGIL_READBACK` | theo driver | không | không | SYN-13 |
| `VIGIL_SUBMIT_THREAD` | tắt | được, sau khi hàng cạn | được | SYN-15 |
| `VIGIL_BARRIER` | tắt | được | sau khi qua TST-09 | SYN-16 |
| `VIGIL_PACE` | tắt | được | không, vì không đổi FPS | SYN-17 |
| `VIGIL_IDLE_WORK` | tắt | được | được | SYN-18 |
| `VIGIL_CONDUCT` 0, 1 xem, 2 áp dụng | 1 | được | không | SYN-19 |
| `VIGIL_THERMAL` | tắt | được | không | SYN-20 |
| `VIGIL_NULL_GPU` | tắt | được | không, chỉ để đo | SYN-06 |
| `VIGIL_SYNC=0` | | | | tắt mọi dòng trên cùng lúc |

## Phần A: đồng bộ và hiệu năng

### SYN-01 · Gắn sổ khung vào mọi đường trình
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: không
- **Vì sao:** sổ nay chỉ nằm trong `screen.c`, chỉ thấy khung GDI, và chỉ ba trong tám ô được ghi. Mọi đòn sau đều cần biết khung dài vì đâu.
- **Làm:**
  - Tách `screen_ledger`, đồng hồ và bộ đếm khung ra `sync.c`, `sync.h`. `screen.c` chỉ còn việc của màn hình.
  - Các đường trình phải báo `sync_present()`: `screen_show`, `gui_present_image`, `UpdateLayeredWindow`, `vkQueuePresentKHR`, `SwapBuffers` của OpenGL. DXGI và D3D9 đi qua Vulkan nên không báo lần hai.
  - Nhiều cửa sổ hay nhiều swapchain: khung tính theo mặt trình có diện tích lớn nhất trong 60 lần trình gần đây. Mặt khác được đếm riêng, không mở khung mới.
  - Đầu khung với game là lúc lần trình trước trả về trên luồng trình. Với chương trình cửa sổ, giữ `screen_touch` như nay.
  - Mỗi lần nộp GPU mang số khung đang mở, nên thời gian GPU được cộng đúng khung dù GPU chạy trễ một hai khung.
  - Sổ phiên bản 2: thêm ô cho giờ nhập liệu, giờ ảnh lên màn hình thật, thời gian dịch mã, số lần nộp, thời gian ở trong từng nhóm API. Tăng `NHIP_VERSION` để công cụ cũ từ chối đọc.
  - Sửa hai lỗi có sẵn trong `screen.c`: `begun` là biến thường mà nhiều luồng cùng ghi, và lượt ngủ giãn nhịp đang giữ `show_lock`.
- **Đạt khi:** `khoi.exe`, một mẫu D3D11 và một mẫu OpenGL đều có đủ mốc ở trên 99% số khung. Khung dài trong sổ lệch dưới 5% so với Perfetto. Bật tắt sổ không làm FPS lệch quá sai số đo của TST-11.
- **Lùi:** tốn quá 0,5% CPU thì chỉ giữ mốc đầu và cuối khung.

### SYN-02 · Một bảng công tắc, luật an toàn và mức phí
Mốc: M1 | Cỡ: S | Mức: bắt buộc | Cần trước: không
- **Vì sao:** nay công tắc là các lời gọi `getenv` rải trong `screen.c`, `nt_core.c`, `jit.c`. Vigil PC từng đo nhầm vì không biết công tắc có thật sự chạy hay không [đo, q11 và q12].
- **Làm:**
  - `knobs.c`: mảng `{tên, kiểu, mặc định, đổi nóng, có thể đổi hình, việc nào lo, lý do đang ở giá trị này}`. Nguồn giá trị theo thứ tự ưu tiên: biến môi trường, tệp của từng app, kết quả nhạc trưởng, mặc định.
  - Đổi lúc đang chạy qua một ô nguyên tử mà mỗi khung đọc một lần. Trên Android nghe thuộc tính `debug.vigilengine.*`, tránh trùng với `debug.vigil.*` của 4.6.x.
  - `vigil-run --knobs` in cả bảng, kèm "đã áp dụng ở khung số mấy" và lý do nếu bị từ chối.
  - Luật an toàn viết thành phép thử: không đoạn mã nào được dùng sổ hay kết quả nhạc trưởng để bỏ một fence, một rào hay một lần chờ. Mỗi công tắc phải có bài thử chạy ở cả hai giá trị.
  - Chống hỏng dây chuyền: hai lần liền tiến trình chết trong 60 giây đầu thì lần sau mở với `VIGIL_SYNC=0` và báo người dùng.
  - `tests/bench_sync.c` đo giá từng lần ghi sổ, từng sự kiện chờ, trên nhân nhỏ và nhân lớn.
- **Đạt khi:** `grep getenv` chỉ còn trong `knobs.c`. Bộ thử chạy đạt với mọi công tắc bật và với `VIGIL_SYNC=0`. Bảng phí nằm trong kết quả của TST-01.

### SYN-03 · Một đồng hồ cho CPU, GPU và màn hình
Mốc: M2 | Cỡ: M | Mức: bắt buộc | Cần trước: SYN-01, D3-01
- **Vì sao:** CPU đo bằng `CNTVCT_EL0`, Android báo giờ quét bằng `CLOCK_MONOTONIC`, GPU có đồng hồ riêng. Không quy về một thì không biết bên nào chờ bên nào.
- **Làm:**
  - Cộng dồn thời gian thì đọc `CNTVCT_EL0` không kèm `isb`, chỉ mốc đầu và cuối khung mới cần `isb`.
  - Cặp điểm (CNTVCT, MONOTONIC) lấy lại mỗi giây, nội suy ở giữa. Máy ngủ rồi dậy thì bỏ cặp cũ.
  - GPU: dùng `VK_KHR_calibrated_timestamps` nếu driver có. Không có thì kẹp giữa giờ nộp và giờ fence báo xong, lấy giao của nhiều lần để thu hẹp khoảng lệch.
  - Lớp Vulkan chèn hai câu hỏi giờ vào đầu và cuối mỗi lần nộp, qua command buffer riêng đã ghi sẵn, không chen vào giữa lượt vẽ. Đọc kết quả ở khung sau, không bao giờ chờ.
  - `timestampValidBits` bằng 0 thì chỉ dùng giờ nộp và giờ fence, đánh dấu là số thô.
  - `gpu_work_period` của hệ thống chỉ dùng để đối chiếu lúc phát triển, vì app thường có lẽ không đọc được, chưa kiểm.
- **Đạt khi:** tổng thời gian GPU bận trong một phút lệch dưới 5% so với Perfetto trên ít nhất hai họ GPU. FPS không giảm quá 0,5% khi bật.
- **Lùi:** driver làm chậm vì câu hỏi giờ thì chỉ hỏi ở một phần tư số khung.

### SYN-04 · Phân loại mọi lần chờ, ghi ai đánh thức ai
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: SYN-01
- **Vì sao:** câu hỏi "luồng chính ngủ để chờ ai" treo suốt 4.6.x vì phải có Perfetto mới trả lời được. Engine này sở hữu cả hai đầu của mọi lần chờ.
- **Làm:**
  - Mỗi luồng một vòng đệm 1.024 ô, mỗi ô 24 byte: giờ bắt đầu, độ dài, loại, người đánh thức, đối tượng (băm địa chỉ), chỗ gọi trong mã khách. Chỉ luồng đó ghi, không khoá.
  - Chỉ ghi khi đã thật sự ngủ, tức sau khi phần quay ngắn trong `park`, `cs_enter`, `srw_write_slow`, `srw_read_slow` thất bại. Đường nhanh không tốn thêm lệnh nào.
  - Người đánh thức: `finish()` ghi `self->id` vào `Waiter` ngay trước `unpark`. Khoá nằm trên ô nhớ của game (critical section, SRW, condition variable, `WaitOnAddress`) dùng bảng băm 1.024 ô, người nhả ghi số luồng và giờ ngay trước `futex_wake`.
  - Loại chờ: event, mutex, semaphore, luồng, đồng hồ, critical section, SRW, condition variable, địa chỉ, thông điệp, `Sleep`, đọc ghi tệp, cổng hoàn tất, fence và semaphore Vulkan, lấy ảnh swapchain, dịch mã, biên dịch shader, khoá của engine (`big`, `mu`, khoá GUI). Mỗi loại một hằng số, thiếu loại thì bộ thử báo sai.
  - Cộng dồn vào sổ của khung: chờ GPU, chờ luồng phụ, chờ khác. Chờ nhân (đã được đánh thức mà chưa có nhân) là khoảng giữa giờ `futex_wake` và giờ chạy lại.
- **Đạt khi:** bài thử `threads.exe` có bản ghi mà mọi lần ngủ trên 50 micro giây đều có người đánh thức hoặc ghi rõ là đồng hồ. So với `sched_waking` của Perfetto trên máy thật, đúng người từ 99% số lần trở lên.

### SYN-05 · Đường găng chạy ngay trong app
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: SYN-03, SYN-04
- **Vì sao:** các khoản chờ chồng lên nhau nên không cộng được. Chỉ đường găng mới cho biết bớt 1 ms ở đâu thì khung ngắn đi 1 ms.
- **Làm:**
  - Viết lại hàm `walk` của `tools/duonggang.py` bằng C trong `sync_path.c`, đọc vòng đệm của SYN-04 và khoảng GPU của SYN-03. Chạy ở luồng nền ưu tiên thấp, mỗi 2 giây một lần trên 32 khung gần nhất.
  - Chép dữ liệu ra vùng riêng trước khi lần, ô nào bị ghi đè giữa chừng thì bỏ cả khung đó.
  - Kết quả gồm sáu nhóm: mã game trên luồng chính, luồng phụ, chờ nhân, GPU vẽ, GPU trống, trễ báo tin. Kèm ba hàm Windows và ba cặp luồng chiếm nhiều nhất.
  - Hiện ở bảng thông số của AND-18, và ghi một dòng JSON mỗi 10 giây vào nhật ký.
  - Xuất bản ghi ra dạng mà `tools/duonggang.py` đọc được, để hai bản mã soát lẫn nhau.
- **Đạt khi:** trên 20 bản ghi, hai bản mã cho kết quả lệch dưới 1 điểm phần trăm. Bớt thử 5% việc ở một nhóm bằng công tắc giả thì khung ngắn đi đúng phần nó đoán, lệch dưới 0,5 điểm. Phần "không rõ" dưới 5%.

### SYN-06 · Chế độ thử trần: GPU rỗng và CPU phát lại
Mốc: M2 | Cỡ: S | Mức: nên | Cần trước: D3-01, SYN-01
- **Vì sao:** nhiều việc của 4.6.x bớt được chu kỳ CPU mà FPS đứng yên, vì GPU che mất. Có chế độ này thì mới biết trần của từng bên.
- **Làm:**
  - GPU rỗng: lớp Vulkan bỏ qua `vkCmdDraw*` và `vkCmdDispatch*` trong 20 giây, trừ lượt nằm trong câu hỏi đếm che khuất và lượt ghi vùng nhớ mà CPU sẽ đọc. Hình hỏng là bình thường, chỉ để đo.
  - CPU phát lại: giữ nguyên các lần nộp của một khung rồi nộp lại liên tục, để biết GPU một mình chạy được bao nhiêu khung.
  - Chỉ bật được từ dòng lệnh hoặc bản dựng thử, có chữ báo trên màn hình, tự tắt sau 20 giây.
- **Đạt khi:** một mẫu D3D11 cố ý nghẽn CPU cho FPS tăng dưới 3% ở chế độ GPU rỗng, mẫu cố ý nghẽn GPU cho FPS tăng trên 50%.

### SYN-07 · Quyết định số khung xếp hàng
Mốc: M4 | Cỡ: S | Mức: bắt buộc | Cần trước: SYN-05, D3-14, D3-24
- **Vì sao:** đòn lớn nhất trong mô hình, +9,4% FPS mà không bớt lệnh nào [mô hình]. Có ích cho mọi game mà CPU và GPU thay nhau đứng chờ.
- **Làm:** D3-14 dựng vật chờ và công tắc 0, 1, 2 khung. Việc này lo phần D3D12 không phải sửa DLL, và lo lúc nào nên bật.
  - D3D12 kiểu waitable: VKD3D gọi `CreateSemaphoreA(NULL, 1, 16, NULL)` [mã], rồi đưa cho game một bản sao bằng `DuplicateHandle`. Engine nhận ra bằng ba dấu hiệu: nơi gọi nằm trong `d3d12core.dll`, số đầu là 1, số tối đa là 16. Khi đó cộng `VIGIL_LATENCY` vào số đầu. VKD3D còn một semaphore nội bộ cùng số tối đa nhưng số đầu là 2, không đụng tới. Thiếu một dấu hiệu thì không làm gì và ghi lý do.
  - D3D12 kiểu fence riêng của game: **không được** báo xong sớm. Chỉ các đòn khác giúp được.
  - D3D9 tới D3D11: đặt tuỳ chọn số khung trễ tối đa của DXVK qua tệp cấu hình engine sinh ra. Tên tuỳ chọn kiểm lại mỗi lần nâng bản.
  - `VIGIL_BUFFERS=1` cộng một ảnh vào `minImageCount` khi tạo swapchain, trong giới hạn driver cho.
  - Lúc nào gợi ý cho người chơi: đường găng cho thấy trong cùng khung, luồng chính ngủ chờ GPU trên 2 ms và GPU đói trên 1 ms. Không có dấu hiệu đó thì bật lên chỉ thêm trễ.
  - Trong app đây là lựa chọn "Mượt hơn, điều khiển trễ thêm khoảng một khung". Tắt mặc định.
- **Đạt khi:** mẫu D3D11 và D3D12 có tải CPU, GPU chỉnh được, đặt gần mức cân bằng, tăng từ 5% FPS. Độ trễ do D3-19 đo tăng không quá một khung. TST-09 không thấy khác hình.
- **Lùi:** thấy sai hình ở một game thì giữ tắt cho game đó. Lý do thường là game coi waitable là thứ duy nhất bảo vệ vùng nhớ.

### SYN-08 · Quay chờ có bậc thang
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: CPU-26, SYN-04
- **Vì sao:** luồng chính của Elden Ring quay chờ 12% thời gian ở lõi vòng lặp, 22% nếu tính cả hàm bao [đo], trên nhân mạnh nhất. `PAUSE` nay dịch thành không lệnh nào [mã].
- **Làm:**
  - CPU-26 nhận ra vòng chờ và phát lệnh chờ rẻ. Việc này đặt chính sách, chung cho vòng chờ của game, `cs_enter`, `srw_*`, `park`, `Sleep(0)`, `SwitchToThread`.
  - Bậc 1: quay có `isb` tới khoảng 40 micro giây. Bậc 2: LDAXR và WFE trên đúng ô nhớ, tự tỉnh theo nhịp sự kiện của nhân hoặc hạn của WFET. Bậc 3: ngủ từng đoạn 50 micro giây bằng `clock_nanosleep`, sau khi đặt `PR_SET_TIMERSLACK` về 1 cho luồng đó.
  - Mỗi chỗ chờ nhớ độ dài trung bình của 16 lần gần nhất trong bảng băm theo địa chỉ mã. Thường xong trong bậc 1 thì không lên bậc 3. Thường dài hơn 200 micro giây thì vào bậc 2 ngay.
  - Vòng có đọc `RDTSC` hay `QueryPerformanceCounter` là vòng canh giờ: ngủ tối đa một nửa thời gian còn lại, 100 micro giây cuối thì quay.
  - `Sleep(0)` và `SwitchToThread` gọi dồn dập mà không có luồng nào khác chờ nhân thì chuyển sang bậc 2, vì `sched_yield` khi đó trở về ngay.
  - Chỉ bật bậc 3 khi số luồng muốn chạy nhiều hơn số nhân. Bài thử trên Linux thật: 4 luồng phụ trên 4 nhân thì pha ngắn đi 13 tới 15%, nhưng còn dư nhân thì dài thêm 1 tới 3% [mây].
- **Đạt khi:** chu kỳ tiêu trong vòng chờ của bài thử giảm từ một nửa. Độ trễ thức dậy ở mức 99% tăng không quá 60 micro giây. FPS của `khoi.exe` nhiều luồng không giảm.
- **Lùi:** `VIGIL_SPIN=0` về đúng cách quay hiện nay.

### SYN-09 · Đo và rút ngắn một lượt đánh thức
Mốc: M5 | Cỡ: M | Mức: nên | Cần trước: SYN-04, NT-04, D3-29
- **Vì sao:** luồng chính của Elden Ring đánh thức khoảng 130 lượt mỗi khung, và 15.400 trong 15.406 lượt là có ích [đo], nên không bỏ được lượt nào, chỉ làm từng lượt rẻ đi. NT-04 bỏ khoá chung `big`. Phần còn lại là độ trễ thức dậy.
- **Làm:**
  - Đo bốn đoạn: GPU xong, luồng chờ fence dậy, `SetEvent`, luồng game có nhân. Tách theo loại nhân và theo nhân đang ngủ sâu hay nông.
  - Luồng chờ fence của D3-29: ưu tiên cao, được dùng nhân lớn, không làm thêm việc nào khác.
  - Đón trước: sổ biết GPU thường xong lúc nào. Luồng chờ ngủ tới trước giờ đoán 200 micro giây, rồi hỏi `vkGetSemaphoreCounterValue` theo bậc 2 của SYN-08. Đoán trật quá nửa số lần trong 64 khung thì tự tắt. Cách này chỉ đổi kiểu chờ, không bao giờ báo sớm.
  - Gọi nhiều luồng một lượt: gọi luồng có nhân lớn trống trước, gọi `futex_wake` sau khi đã nhả hết khoá.
  - Mô hình hoá thuật toán khoá của NT-04 bằng một bộ dò mọi thứ tự chạy trên máy chủ, 3 luồng, 3 đối tượng, gồm event tự tắt, `PulseEvent` và chờ kiểu "tất cả".
- **Đạt khi:** từ GPU xong tới lúc luồng chính chạy lại: trung vị dưới 100 micro giây, mức 99% dưới 300. Bộ dò thứ tự không thấy treo hay mất lượt.
- **Lùi:** mô hình chỉ cho +0,4% FPS khi báo nhanh hơn 0,2 ms [mô hình], nên phần đón trước là việc cuối cùng, bỏ được.

### SYN-10 · Nhường nhân và xếp luồng theo pha
Mốc: M5 | Cỡ: M | Mức: nên | Cần trước: SYN-04, SYN-08, NT-05
- **Vì sao:** luồng phụ nằm 59% thời gian trên nhân nhỏ, trong khi ba nhân lớn chỉ bận 49 tới 53% [đo]. Khi luồng chính chờ, nhân mạnh nhất bị giữ không.
- **Làm:**
  - Sức từng nhân đọc từ `cpu_capacity`, tập nhân được phép đọc từ `Cpus_allowed_list` và đọc lại mỗi khi app trở lại màn hình.
  - Vai trò luồng suy từ sổ, trả qua `luong_vai_tro` của NT-05: luồng chính là luồng trình ảnh hoặc luồng nằm nhiều nhất trên đường găng. Luồng phụ là luồng được luồng chính đánh thức từ hai lần mỗi khung. Tiếng, nhập liệu và việc nền của engine tự khai vai trò.
  - Lúc luồng chính vào bậc 2 hoặc 3 của SYN-08: chọn luồng phụ đang ở nhân yếu nhất, mở `sched_setaffinity` của nó sang nhân luồng chính vừa nhường.
  - Lúc đánh thức luồng phụ: còn nhân lớn trống mà nó đang nằm nhân nhỏ thì cho phép nhân lớn trước. Cuối pha còn từ ba luồng trở xuống thì chuyển luồng ở nhân nhỏ lên.
  - Mỗi luồng tối đa một lần chuyển mỗi pha. Hết pha trả tập nhân về như cũ. Cách hiểu `SetThreadAffinityMask` của game theo NT-05.
  - Không ghim cứng luồng chính. Ghim đã đo ở 4.6.x và không lãi.
- **Đạt khi:** ở chế độ GPU rỗng, phần thời gian của pha việc giảm từ 39% xuống dưới 35%. Xung của luồng chính không tụt quá 3%. FPS không giảm ở game chỉ có một hai luồng.
- **Lùi:** máy mà mọi nhân như nhau, hoặc `sched_setaffinity` bị từ chối, thì tự tắt và ghi lý do.

### SYN-11 · Người giữ khoá mượn ưu tiên của người chờ
Mốc: M3 | Cỡ: M | Mức: nên | Cần trước: SYN-04
- **Vì sao:** một luồng nền giữ critical section rồi bị đẩy khỏi nhân thì luồng chính đứng theo. Khoá của Windows chiếm khoảng 9% chu kỳ luồng chính ở bản cũ [đo].
- **Làm:**
  - Không dùng `FUTEX_LOCK_PI`: ô nhớ phải theo dạng của nhân Linux, trái với `LockCount` mà Windows quy định. Theo mã nhân Linux mà tôi biết, cách đó cũng không truyền mức `nice` của luồng thường. Chưa kiểm trên nhân của máy.
  - Tự làm: người chờ quá 200 micro giây đọc `owner` trong `CritSec`, tra ra `ThreadObj`, đặt `nice` của người giữ bằng mức của mình và mở nhân lớn cho nó. Người giữ thấy cờ `boosted` lúc nhả khoá thì tự trả về mức cũ.
  - Khoá lồng nhau: đếm số khoá đang được mượn, về 0 mới trả. Chuỗi A chờ B chờ C: đi tối đa bốn bước, gặp vòng thì dừng.
  - Mutex có `owner` sẵn nên dùng chung. SRW không ghi ai giữ, chỉ ghi được người ghi, nên thêm bảng băm địa chỉ tới số luồng, chỉ điền sau khi đã có người ngủ chờ.
  - `GetThreadPriority` luôn trả số game đặt, không lộ mức đang mượn.
- **Đạt khi:** bài thử ba luồng (thấp giữ khoá, trung quay hết mọi nhân, cao chờ khoá) có thời gian chờ mức 99% giảm từ năm lần trở lên. `threads.exe` không đổi kết quả.

### SYN-12 · Đưa số thật cho ADPF
Mốc: M3 | Cỡ: S | Mức: nên | Cần trước: SYN-03, AND-16
- **Vì sao:** AND-16 mở phiên gợi ý và chọn luồng. Nhưng gợi ý sai thời gian còn tệ hơn không gợi ý, và 4.6.x chưa từng báo thời gian GPU.
- **Làm:**
  - Mỗi khung đưa ba số: tổng, CPU, GPU, lấy từ sổ. Thời gian CPU là phần làm việc của luồng chính cộng pha luồng phụ trên đường găng, **không** gồm lúc quay chờ và lúc ngủ.
  - Đích là nhịp SYN-17 đang giữ. Không giãn nhịp thì đích là trung vị 64 khung bớt 10%, để hệ thống có chỗ nâng xung.
  - Danh sách luồng chỉ cập nhật khi vai trò luồng đổi và giữ nguyên quá 60 khung.
  - Vào cảnh mới, nạp game: báo tải tăng một lần nếu API có hàm đó, rồi thôi.
- **Đạt khi:** Perfetto thấy phiên nhận đúng ba số. Chạy A B B A theo TST-11 ở máy nóng: giữ bật nếu khung trung vị ngắn đi từ 1%.
- **Lùi:** tách phiên ADPF ở 4.6.x không lãi [đo]. Lần này cũng không lãi thì tắt mặc định và ghi số.

### SYN-13 · Bản đồ vai trò của vùng nhớ GPU
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: D3-04, MEM-10
- **Vì sao:** luồng chính mất 38,6% chu kỳ để chờ dữ liệu [đo], chưa ai biết bao nhiêu trong đó là nhớ chung với GPU. Game PC đọc vùng đọc ngược từng byte, vì trên PC vùng đó có bộ đệm.
- **Làm:**
  - Lớp Vulkan ghi vai trò cho mỗi `vkAllocateMemory`: nạp lên, đọc ngược, chỉ GPU, descriptor, đệm tạm. Suy từ cờ loại nhớ, cờ sử dụng của buffer gắn vào, và việc có `vkMapMemory` hay không.
  - Đếm mỗi khung: số byte CPU ghi và đọc theo vai trò. Phần đọc suy từ mẫu của CPU-29 rơi vào vùng, dùng lại phép giải mã địa chỉ trong `tools/bandocho.py`.
  - Đọc ngược: D3-04 xếp ưu tiên loại nhớ `HOST_CACHED`. Loại đó mà không `HOST_COHERENT`, trong khi tầng trên tưởng là có, thì lớp Vulkan gọi `vkInvalidateMappedMemoryRanges` đúng các đoạn vừa chép, lúc fence báo xong.
  - Nạp lên: giữ gộp ghi, không bộ đệm. Cảnh báo một lần nếu game đọc lại vùng này quá 1 MB mỗi khung.
  - Cung cấp hàm `sync_mem_role(địa chỉ)` cho MEM-10, CPU-29 và bộ báo lỗi.
- **Đạt khi:** mẫu `đọc ngược ảnh 1080p mỗi khung` nhanh hơn từ 5 lần so với loại không đệm, và đúng từng byte. Có bảng tỷ lệ chờ theo vai trò cho Elden Ring.
- **Lùi:** bảng đó cho thấy dưới 2% thời gian chờ rơi vào nhớ chung với GPU thì dừng ở phần đếm.

### SYN-14 · Thu hồi theo khung
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: SYN-01
- **Vì sao:** engine có nhiều thứ chỉ được bỏ khi chắc chắn không ai còn dùng: đệm tạm giải nén ảnh BC, command buffer phụ, câu hỏi giờ, `Surf` đang trình. Mỗi nơi tự giữ fence là tốn và dễ sai.
- **Làm:**
  - `sync_retire(hàm, con trỏ, byte)`: cho vào hàng của khung đang mở. Hàng của khung N chỉ được dọn khi fence của lần nộp cuối thuộc khung N đã báo xong, và mọi luồng đã qua một điểm yên.
  - Điểm yên của luồng CPU dùng chung kỷ nguyên với CPU-15, không làm cơ chế thứ hai.
  - Dọn ở lúc luồng chính ngủ chờ GPU, mỗi lượt tối đa 0,2 ms, còn lại để lượt sau. Đang nạp cảnh thì dọn hết.
  - Trần byte: hàng dài quá mức thì dọn ngay cả khi đang bận, để không phình RAM.
  - Fence thật quyết định khung xong. Sổ chỉ dùng để tìm nhanh.
- **Đạt khi:** chạy 100.000 khung với 32 lượt cho vào mỗi khung, bộ nhớ giữ phẳng, bản dựng có ASan không báo dùng sau khi trả. Đặt GPU chậm giả 5 khung vẫn đúng.

### SYN-15 · Giá của driver và luồng nộp riêng
Mốc: M5 | Cỡ: M | Mức: nên | Cần trước: D3-09, D3-29, SYN-05
- **Vì sao:** phần việc driver trước đây ở tiến trình Prism, nay chạy trên luồng game. Elden Ring nộp 8,8 lần mỗi khung với 57 command buffer [đo]. Nếu pha luồng phụ vì thế dài thêm 20% so với nay thì khung mất khoảng 1,3 ms [mô hình].
- **Làm:**
  - Đo trước: thời gian của `vkQueueSubmit2`, `vkQueuePresentKHR`, `vkCmd*`, `vkUpdateDescriptorSets` trên từng luồng, bằng bản đếm giờ của lớp Vulkan. So với 43% một nhân của Prism cũ để biết phần nào từng là driver.
  - Luồng nộp: hai hàm đầu vào một hàng đợi một chiều, một luồng riêng gọi driver. Chép sâu mọi mảng và chuỗi `pNext`, vì người gọi có thể trả vùng nhớ ngay.
  - Lỗi trả về trễ một lần gọi: nhớ `VK_ERROR_DEVICE_LOST` và `VK_ERROR_OUT_OF_DATE_KHR` rồi trả ở lần sau. `vkQueueWaitIdle`, `vkDeviceWaitIdle` và lời huỷ đối tượng phải chờ hàng cạn.
  - Phần gộp lần nộp thuộc D3-29. Thêm một luật: có ai chờ hoặc hỏi fence, semaphore, `vkAcquireNextImageKHR`, hay khi trình thì xả ngay, và không giữ quá 200 micro giây. Nếu không, game hỏi fence trong vòng lặp sẽ treo.
  - Phần ghi lệnh `vkCmd*` không dời đi được. Nếu nó nặng thì D3-09 và D3-36 lo.
- **Đạt khi:** có bảng chia 43% đó ra thành driver và phí. Thời gian nộp trên luồng game giảm từ 70%. Bộ thử đồng bộ D3D12 không thêm lỗi. Bài hỏi fence liên tục không trễ quá 0,3 ms.
- **Lùi:** việc nộp chiếm dưới 0,5 ms mỗi khung trên đường găng thì không làm luồng nộp.

### SYN-16 · Nới rào chắn giữa hai lần nộp
Mốc: M5 | Cỡ: M | Mức: nên | Cần trước: SYN-15, D3-08
- **Vì sao:** D3-36 nới rào bên trong một command buffer. Việc này lo rào **giữa hai lần nộp**: sau mỗi `ExecuteCommandLists`, VKD3D chèn một rào "mọi việc xong hết" [mã]. Trên GPU chia ô, rào đó cấm lượt sau xếp hình học khi lượt trước còn vẽ điểm ảnh. Trong mô hình, khe còn một phần ba cho +1,3% FPS [mô hình].
- **Làm:**
  - Lúc ghi lệnh, đánh dấu command buffer chỉ có một rào từ `ALL_COMMANDS` tới `ALL_COMMANDS` và `HOST`.
  - Lúc nộp, thay bằng hai rào hẹp: việc trước phần điểm ảnh chặn mọi thứ, phần điểm ảnh chỉ chặn điểm ảnh, tính toán, chép và CPU đọc.
  - Quét SPIR-V lúc tạo shader, dùng chung bộ soi với D3-36, để biết ba điều: shader điểm ảnh có ghi vùng nhớ, shader đỉnh có đọc ảnh, shader đỉnh có ghi vùng nhớ. Có một điều, hoặc không rõ, thì giữ rào đầy đủ ở ranh giới đó.
  - Chuyển phép thử luật trong phụ lục A của 4.6.1 thành `tests/rao.py`: 231.323 chuỗi lệnh ngẫu nhiên với đủ ba điều kiện cho 0 lần sót thứ tự [mây].
  - D3D11 qua DXVK: chỉ đếm, chưa nới. DXVK tự đặt rào hẹp hơn, phần này chưa kiểm.
- **Đạt khi:** `tests/rao.py` cho 0 lần sót. Thời gian GPU trống dù đã có việc giảm một nửa trong một cảnh game thật. TST-09 không thêm lỗi.
- **Lùi:** có một sai hình không giải thích được thì tắt cho mọi game, không chỉ game đó.

### SYN-17 · Thuật toán giãn nhịp theo lưới quét
Mốc: M3 | Cỡ: S | Mức: bắt buộc | Cần trước: SYN-01
- **Vì sao:** FPS trung bình không đổi mà mắt vẫn thấy giật khi hai ảnh cách nhau lúc 30 lúc 50 ms. `nhip_pace` nay đặt cứng 60 Hz và không biết giờ quét. AND-15 và D3-19 cùng gọi hàm này. Phần gọi Android nên gộp làm một khi bắt tay vào.
- **Làm:**
  - `nhip_pacer` nhận thêm giờ quét gần nhất và độ dài một nhịp. Trả về mốc trình là một nhịp quét thật, không phải một con số ms.
  - Chọn số nhịp cho mỗi khung, ví dụ 3 nhịp 8,3 ms cho 40 FPS trên màn 120 Hz. Chỉ đổi khi 30 khung liền cho thấy nên đổi, để không nhấp nhô giữa hai mức.
  - Không giữ ảnh quá một nhịp. Lỡ nhịp thì trình ở nhịp kế, không đuổi theo.
  - Màn hình đổi tần số giữa chừng: giữ đích theo ms, tính lại số nhịp.
  - Chương trình cửa sổ: `DwmFlush` và lượt gom nét vẽ 16 ms trong `released()` dùng cùng lưới này thay cho 60 Hz tự tính.
  - Thử bằng màn hình giả của TST-23: 60, 90, 120, 144 Hz, tải trôi, khung giật, nhịp quét lệch 0,1%.
- **Đạt khi:** độ lệch giữa hai ảnh giảm từ 25%, FPS giảm không quá 1%, ở cả bốn tần số. Bản không có lưới đã đạt 3,96 xuống 2,57 ms, giữ ảnh trung bình 4,7 ms [mây].

### SYN-18 · Việc nền chạy vào khe rảnh
Mốc: M5 | Cỡ: M | Mức: bắt buộc | Cần trước: CPU-18, SYN-04, D3-34
- **Vì sao:** dịch mã nền, biên dịch shader, ghi kho mã, dọn nhớ đều tranh nhân với pha việc của game. Sai lúc thì tự engine gây giật.
- **Làm:**
  - Một bộ xếp việc `sync_idle(ưu tiên, hàm, ước tính ms)`. Nguồn việc: bản dịch nấc 2 và dịch trước của CPU-18, kho mã của CPU-19, tạo pipeline trước của D3-34, dọn của SYN-14, trả RAM của MEM-11, ghi cache của D3-21.
  - Khe rảnh: luồng chính đang ngủ chờ GPU và số luồng chạy ít hơn số nhân. Việc phải tự chia thành miếng dưới 1 ms và hỏi `sync_should_stop()` giữa các miếng. Đầu pha mới thì cờ dừng bật.
  - Đang nạp cảnh: 10 khung liền không có lượt vẽ mới, hoặc không trình quá 300 ms. Khi đó dùng mọi nhân.
  - Luồng biên dịch của DXVK và VKD3D là luồng của khách. Nhận ra qua module chứa điểm vào, hạ ưu tiên lúc đang chơi, nâng lại khi luồng chính đứng chờ đúng luồng đó. SYN-11 lo phần nâng.
- **Đạt khi:** lượt chơi thứ hai có số khung dài hơn hai lần trung vị, trong 5 phút đầu, giảm từ một nửa so với tắt. Lúc đang chơi, việc nền không làm trung vị khung dài thêm quá 0,5%.

### SYN-19 · Nhạc trưởng trong engine
Mốc: M5 | Cỡ: M | Mức: bắt buộc | Cần trước: SYN-02, SYN-05
- **Vì sao:** một công tắc lãi trên máy này có thể lỗ trên máy khác. Luật của dự án là không cấu hình theo tên máy hay tên game, nên phải đo tại chỗ.
- **Làm:**
  - Gọi `nt_frame` ở mỗi lần trình. Chỉ đưa vào các dòng ghi "được" trong bảng công tắc.
  - Thước đo: độ dài khung, chỉ khi game không bị ghìm bởi nhịp quét hay bộ giới hạn FPS. Đang bị ghìm thì đo phần làm việc trên đường găng.
  - Bỏ khung: nạp cảnh, cửa sổ mất tiêu điểm, đổi độ phân giải, nhiệt đổi mức, vừa dịch mã quá 2 ms.
  - Hiệu chỉnh `block`, `settle`, `t_keep` bằng nhiễu thật: ghi 20 phút khung thật rồi chạy lại phép thử của `tests/test_nhip.c` trên chuỗi đó. Nay các số này dựa trên nhiễu giả 10%.
  - Lưu kết quả trong máy, một tệp cho mỗi app: khoá là băm EXE, họ driver và bản driver, phiên bản engine, mức nhiệt. Lần sau bật sẵn công tắc đã giữ, rồi soát lại hai vòng. Khoá đổi thì bỏ kết quả. Tệp hỏng thì coi như chưa có. Không gửi đi đâu.
  - Đi hai nấc: nấc xem chỉ ghi "tôi sẽ giữ cái này". Nấc áp dụng chỉ mở sau khi nấc xem khớp với đo tay từ hai phần ba số lần.
  - Biết trước giới hạn: nó bắt được 92% số đòn 3% nhưng chỉ 12% số đòn 1% [mây]. Đòn nhỏ phải đo tay.
- **Đạt khi:** trên máy thật, công tắc vô dụng được giữ dưới 2% số lần, công tắc cố ý làm chậm 5% bị loại 100%. Ba lần chơi cùng chỗ cho cùng kết luận.
- **Lùi:** không qua nấc xem thì dừng ở đó và dùng nó như công cụ đo.

### SYN-20 · Giữ mức ổn định khi máy nóng
Mốc: M6 | Cỡ: M | Mức: nên | Cần trước: SYN-12, SYN-19
- **Vì sao:** vỏ máy từ 36 độ trở xuống so với 38 độ, FPS chênh khoảng 9% [đo]. Người chơi chịu được 27 FPS đều hơn là 30 rồi tụt 24.
- **Làm:**
  - Đọc dự báo nhiệt và mức nhiệt từ AND-16 mỗi 10 giây, ghi vào sổ.
  - Các việc được phép làm, theo thứ tự: dừng việc nền của SYN-18, cho vòng chờ xuống bậc 2 và 3 sớm hơn, đưa luồng không nằm trên đường găng về nhân nhỏ, báo ADPF ưu tiên tiết kiệm cho nhóm luồng phụ của engine.
  - Các việc **không** được tự làm: hạ độ phân giải, hạ thiết lập hình, bỏ lượt vẽ, thu nhỏ hình, bật chèn khung.
  - "Khoá mức giữ được" là lựa chọn của người chơi: engine đoán FPS giữ được trong 20 phút từ đường nhiệt rồi trình đều ở mức đó. Tắt mặc định.
- **Đạt khi:** chơi 30 phút cùng cảnh, FPS 5 phút cuối không thấp hơn lúc tắt, và năng lượng mỗi khung giảm từ 5%. Chất lượng hình y nguyên theo TST-09.

## Phần B: kiểm thử và tổ chức mã

### TST-01 · Dàn máy thử và bảng kết quả tự động
Mốc: M1 | Cỡ: L | Mức: bắt buộc | Cần trước: không
- **Vì sao:** nay chỉ có `run.sh` in ra màn hình, chạy trên Linux x64 và qemu. Không ai so được hôm nay với hôm qua, và chưa kết quả nào đến từ ARM64 thật.
- **Làm:**
  - `tests/danh-sach.toml`: mỗi phép thử một mục gồm mã, EXE, tham số, kiểu chấm (tự kiểm, so từng byte, so hình, ngưỡng số), hạn giờ, mốc bắt buộc, nơi chạy được. `run.sh` thành lời gọi mỏng.
  - `tools/dan.py` có bốn nơi chạy: máy chủ x64 thông dịch, ARM64 qua qemu, điện thoại qua AND-39 và AND-40, máy Windows của TST-05. Thiếu máy thì ghi "không chạy", không ghi "đạt".
  - Bốn mức: `nhanh` dưới một phút cho mỗi lần sửa, `đủ` trước khi nhập, `đêm` cho fuzz và chạy lâu, `máy` cần điện thoại.
  - Trước khi chạy trên điện thoại: so băm của mọi tệp đã đẩy với tệp vừa dựng. Vigil PC từng đo nhầm bản cũ ở ba lượt, q11, q12 và q68 [đo].
  - Mỗi kết quả một dòng JSON: mã thử, nơi chạy, bản mã, công tắc, đạt hay sai, thời gian, số đo, mã thoát, tệp đính kèm. Không có số sê ri, tên người, đường dẫn riêng.
  - `tools/bang.py` dựng một trang HTML tĩnh: bảng phép thử theo ngày, đường của từng số đo, danh sách mới hỏng và mới sửa.
  - Phép thử lúc đạt lúc sai: đánh dấu, vẫn tính là sai, không tự chạy lại cho tới khi đạt.
- **Đạt khi:** một lệnh chạy hết 12 mục hiện có ở ba nơi chạy và ra một bảng. Cố ý làm hỏng một hàm thì bảng chỉ đúng phép thử và bản mã đầu tiên bị hỏng.

### TST-02 · Bản dựng có bộ dò lỗi
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: không
- **Vì sao:** engine là C, chia sẻ địa chỉ với chương trình khách. Một lần ghi lố có thể hiện ra rất xa chỗ sai. Tôi đã thử dựng nhanh trên máy chủ, kết quả ở bảng dưới [mây].
- **Làm:**

| Bộ dò | Kết quả thử trên bản hiện nay | Việc còn lại |
|---|---|---|
| ASan, x64, thông dịch | Cả 7 EXE thử đạt, với điều kiện đặt `use_sigaltstack=0`. Để mặc định thì `threads` và `seh` chết lúc luồng tắt, nhiều khả năng vì engine thay ngăn xếp tín hiệu của ASan. Chưa bật dò rò rỉ | Đưa vào `make asan`, bật dò rò rỉ |
| UBSan, x64 | 6 EXE đạt, một lỗi thật: `memcpy` nhận con trỏ NULL ở `decode.c:63` | Sửa, rồi coi mọi báo cáo là lỗi |
| TSan, x64 | `threads` có 15 cảnh báo: 9 là dữ liệu của khách đi qua `ld` và `sto`, 6 nằm trong `nt_thread.c` (`cs_try`, `cs_enter`, `slist_push`, `InterlockedPopEntrySList`, `alarm_main`). `seh` treo quá 200 giây | Loại `ld`, `sto` khỏi phép dò. Xét từng cái trong 6. Tìm vì sao `seh` treo |
| HWASan, ARM64 | Chưa thử | Theo AND-41, phần C, không JIT |
| MTE | Chưa thử, cần máy có hỗ trợ | Để sau, dùng chung MEM-03 |

  - Bộ dò không thấy được lỗi trong mã do JIT sinh ra. Phần đó dựa vào `jit_diff` và chế độ thông dịch.
  - Bản dựng thử thêm `VIGIL_FAIL_ALLOC=n`: lần cấp nhớ thứ n của engine trả NULL.
- **Đạt khi:** `make asan ubsan tsan` chạy hết bộ thử với 0 báo cáo ngoài danh sách loại trừ, mỗi dòng loại trừ có lý do. Chạy mỗi đêm.

### TST-03 · Fuzz bộ giải mã và bộ dịch
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: CPU-06
- **Vì sao:** CPU-06 quét hết bảng mã theo hàng lối. Fuzz tìm thứ không ai nghĩ tới: chuỗi lệnh lạ, lệnh vắt qua hai trang, mã bị đổi giữa chừng.
- **Làm:**
  - Mốc đầu tiên [mây]: 400.000 chuỗi 16 byte ngẫu nhiên, `decode.c` và Capstone cùng độ dài ở 355.383 chuỗi. 38.681 chuỗi chỉ Capstone hiểu, phần lớn là lệnh vào ra và đặc quyền. 4.287 chuỗi chỉ mình hiểu, nhiều nhất là x87 và `POP`. 1.649 chuỗi lệch độ dài, gần hết là `F4`, mã mà engine dùng làm cửa API. Không lỗi bộ nhớ.
  - Ba mục tiêu cho libFuzzer: `decode` ở sát cuối trang, `execute` một lệnh từ trạng thái ngẫu nhiên, `build` của `jit.c` với cả khối.
  - Hai trọng tài cho độ dài lệnh là Capstone và Zydis, để biết ai sai khi lệch nhau. Giấy phép cho dùng trong bộ thử, chưa kiểm lại.
  - `jit_diff` thêm: khối dài sát 128 lệnh, hai luồng cùng dịch một khối, sửa mã trong lúc luồng khác chạy nó, tắt từng khả năng (`VG_NO_LSE`), và cỡ `JIT_REGION` nhỏ.
  - Ca hỏng được thu nhỏ tự động rồi cất vào `tests/ca-hong/`, chạy lại trong mức `nhanh`.
- **Đạt khi:** 8 giờ mỗi mục tiêu không có ca hỏng mới. Mọi chỗ lệch với hai trọng tài nằm trong danh sách có lý do.

### TST-04 · Fuzz bộ nạp PE và mọi tệp lạ
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: không
- **Vì sao:** người dùng sẽ mở EXE tải về, bị cụt, bị nén. Bộ nạp nay tin hầu hết các số trong tệp. Thử nhanh: sửa vài byte của `hello.exe` thành 4.000 bản rồi chạy `--check`, **56 bản làm engine chết vì SIGSEGV** [mây]. Phần lớn ở `tls_register` (`pe.c:295`) và `bind_imports` (`pe.c:363`).
- **Làm:**
  - Một hàm duy nhất `pe_at(m, rva, byte)` trả NULL khi ra ngoài ảnh. Mọi chỗ đọc bảng nhập, xuất, dời chỗ, TLS, tài nguyên, unwind đều đi qua nó. Kiểm cả phép cộng tràn 32 bit.
  - Tệp sai thì trả mã lỗi như Windows: `ERROR_BAD_EXE_FORMAT` với `LoadLibrary`, một dòng rõ ràng với EXE chính. Không bao giờ chết, không cấp quá cỡ khai trong tệp.
  - Vòng lặp vô hạn: chuỗi dời chỗ có cỡ 0, hàm xuất chuyển tiếp vòng tròn, tài nguyên trỏ về chính nó. Mỗi vòng có trần.
  - Mục tiêu fuzz thứ hai trở đi: ICO, BMP, con trỏ chuột, tài nguyên hộp thoại, INI, tệp registry, WAV, SPIR-V của SYN-16, và phông chữ khi GUI-11 có.
  - Bộ tệp mẫu do mình dựng bằng mingw-w64. Có thể dùng thêm bộ PE dị dạng công khai, giấy phép chưa kiểm.
- **Đạt khi:** một triệu bản sửa của năm EXE và ba DLL, 0 lần chết, 0 lần treo quá 5 giây, chạy dưới ASan.

### TST-05 · Kết quả chuẩn từ Windows thật
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: TST-01
- **Vì sao:** `files`, `sys`, `threads`, `seh`, `gui` tự kiểm bằng giá trị do người viết đặt ra. Chưa ai chạy chúng trên Windows, nên phép thử và engine có thể cùng sai một kiểu. Chủ dự án có một máy PC Windows.
- **Làm:**
  - `tests/win/chay.ps1`: nhận một thư mục, chạy mọi EXE trong danh sách, ghi stdout, mã thoát, thời gian, tệp sinh ra, số bản dựng của Windows. Không cần quyền quản trị, chỉ ghi trong thư mục đó.
  - Kết quả vào `tests/chuan/<số bản dựng>/`, gồm cả bản ghi thông điệp và điểm ảnh của GUI-02. Trước khi cất, thay tên máy, tên người dùng, đường dẫn bằng chữ chung.
  - Dòng "SAI" trên Windows nghĩa là phép thử viết sai: sửa phép thử trước, rồi mới sửa engine.
  - Hai cách Windows khác nhau giữa các bản thì ghi cả hai, engine theo bản mà nó tự nhận (nay là 19045).
  - EXE của TST-07 có thể gọi hàm lung tung, nên trên Windows chỉ chạy trong máy ảo hoặc Windows Sandbox.
  - Mỗi EXE thử mới bắt buộc có kết quả chuẩn trước khi được tính là "đạt". Chưa có thì bảng ghi "chưa đối chiếu".
- **Đạt khi:** cả năm EXE tự kiểm và `crt`, `cpu`, `cpp`, `go`, `khoi` đã chạy trên ít nhất một bản Windows 10 hoặc 11. Mỗi chỗ khác đã được sửa hoặc ghi lý do.

### TST-06 · Phép thử chỉ có nghĩa trên phần cứng thật
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: CPU-02, AND-40
- **Vì sao:** qemu trên máy x86 không bao giờ đảo thứ tự ghi nhớ, không có bộ đệm lệnh riêng từng nhân, không có nhân lớn nhỏ. "Đạt qua qemu" không nói gì về ba thứ đó.
- **Làm:**
  - Thứ tự ghi nhớ: chạy các dạng của CPU-02 trên mọi cặp loại nhân, lúc mát và lúc nóng, trong khi các nhân khác bận. Ghi số lần thấy kết quả cấm và số lần bản đối chứng bỏ rào thấy đảo. Forge từng thấy 47 lần trên 150.000 vòng khi tắt giữ thứ tự [đo]. Số 0 không phải bằng chứng, nên luôn kèm số của bản đối chứng.
  - Mã sửa lúc đang chạy: một luồng ghi lại hàm, luồng khác trên cụm nhân khác chạy hàm đó, 10 triệu vòng. Bản cũ từng sai 10 trên 24 lượt ở dạng này [đo].
  - Trạng thái số thực: NaN, số quá nhỏ, cách làm tròn. So `cpu_diff --hash` của máy với bản băm từ CPU x86.
  - Di chuyển luồng giữa nhân nhỏ và nhân lớn trong lúc chạy `jit_diff`, vì hai loại nhân có thể khác khả năng.
  - Trang 16 KB: chạy trọn bộ thử trên máy ảo 16 KB của Android nếu chưa có máy thật.
- **Đạt khi:** bốn nhóm chạy trong mức `máy` trên máy của chủ dự án, 0 kết quả sai. Bản đối chứng thấy đảo ở ít nhất hai dạng.

### TST-07 · Fuzz tham số của Windows API
Mốc: M3 | Cỡ: L | Mức: nên | Cần trước: TST-05
- **Vì sao:** game thật gọi hàm với con trỏ NULL, cỡ sai, handle đã đóng, và trông vào mã lỗi. Hàm C của engine chạy thẳng nên một tham số lạ làm chết cả tiến trình.
- **Làm:**
  - Bảng nguyên mẫu `tests/api.txt`: tên hàm, kiểu từng tham số (handle loại nào, con trỏ vào hay ra, cỡ, cờ, chuỗi A hoặc W). Người thêm hàm mới phải thêm một dòng. Dựng bản đầu từ tiêu đề mingw-w64.
  - `guest/fuzzapi.exe` đọc bảng, sinh giá trị biên: 0, -1, handle sai loại, con trỏ lệch, trang chỉ đọc, chuỗi không có số 0 ngay trước trang cấm, cỡ sát tràn. Cùng hạt giống ra cùng chuỗi.
  - Chấm: hàm trả lỗi hoặc ngoại lệ Windows C0000005 đều được. Engine chết, treo hoặc ghi ra ngoài đệm là sai.
  - Chạy cùng hạt giống trên Windows trong máy ảo, so giá trị trả về và `GetLastError`. Khác nhau thì thành danh sách việc, xếp theo số game gọi hàm đó.
  - Danh sách cấm gọi: tắt máy, xoá ngoài thư mục thử, đổi mật khẩu, gửi mạng.
- **Đạt khi:** mỗi hàm có thân của kernel32, ntdll, user32, gdi32 qua 10.000 lần gọi không làm chết engine. Tỷ lệ khớp mã lỗi với Windows có trong bảng và chỉ được tăng.

### TST-08 · Bộ thử công khai và kho chương trình thật
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: TST-01
- **Vì sao:** EXE do mình viết chỉ gọi thứ mình đã nghĩ tới. Bộ thử và phần mềm của người khác mới lộ chỗ thiếu.
- **Làm:** `tests/kho.toml` ghi nguồn, băm, giấy phép, cách chấm. Tệp tải về lúc chạy, không cất trong kho. Chỉ chạy như hộp đen. Không đọc mã của Wine hay ReactOS để viết engine.

| Nhóm | Thứ dùng được | Giấy phép | Chấm bằng gì |
|---|---|---|---|
| Windows API | Bộ thử tương thích của Wine, mỗi DLL một EXE | LGPL 2.1 trở lên. Cách phát hành kèm: chưa kiểm, nên chỉ chạy, không phát | Số phép đạt, so với chính EXE đó trên Windows |
| Windows API | Bộ thử của mingw-w64, bộ rostests của ReactOS | chưa kiểm từng tệp, ReactOS là GPL | như trên |
| Ngôn ngữ | Thư viện chuẩn Go với `go test -exec`, bộ thử Rust với runner riêng | BSD, MIT hoặc Apache 2.0 | Số gói đạt, mốc là Windows |
| Ngôn ngữ | libc++ của LLVM, bộ thử Python bản nhúng, Lua | Apache 2.0 có ngoại lệ, PSF, MIT | Số phép đạt |
| Số thực | Berkeley TestFloat | BSD, chưa kiểm lại | Sai số 0 với SSE |
| Dòng lệnh | zlib, SQLite có `speedtest1`, 7-Zip có `7z b`, OpenSSL, FFmpeg | zlib, public domain, LGPL và phần unRAR, Apache 2.0, LGPL hoặc GPL | So từng byte với bản Linux |
| .NET | Mẫu của dotnet: JIT, NativeAOT, WinForms | MIT | Đầu ra, hình. Thuộc M7 |
| 2D | Notepad++, PuTTY, OpenTTD với bộ hình tự do | GPL, MIT, GPL 2 | Hình và kịch bản bấm |
| 3D nhẹ | ioquake3 với OpenArena, bản dựng Quake với LibreQuake, GZDoom với Freedoom, SuperTuxKart, Xonotic | GPL cho mã, dữ liệu theo từng dự án, chưa kiểm từng gói | Bản ghi chơi có sẵn, FPS, hình |
| Bộ dựng game | Mẫu Godot tự xuất. Mẫu Unity, Unreal tự xuất | Godot MIT. Unity và Unreal theo điều khoản riêng, chưa kiểm được phép dùng trong bộ thử tự động tới đâu | Hình, 10 phút không lỗi |

  - Mốc M1 cần Lua, zlib, SQLite, `7z b`, một phần thư viện chuẩn Go. M3 cần cả nhóm 2D, 3D nhẹ và Godot. Game thương mại chủ dự án đã mua chỉ chạy tay trên máy của họ, không vào kho, không chụp hình cất lại.
  - Mỗi mục có danh sách "biết là sai" kèm lý do. Sai ngoài danh sách là hỏng, và đạt ngoài dự kiến cũng phải cập nhật danh sách.
- **Đạt khi:** ít nhất 20 mục chạy tự động mỗi đêm. Thư viện chuẩn Go đạt từ 95% số gói mà Windows đạt. Bộ thử Wine của kernel32, ntdll, user32, gdi32 có số đạt trong bảng.

### TST-09 · Đưa so hình và bộ thử đồ hoạ vào dàn máy
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: TST-01, D3-08
- **Vì sao:** nới rào, thêm khung đệm, bỏ cờ ảnh đều có thể làm sai hình mà không báo lỗi. Chương 3 làm công cụ so (D3-08) và chạy bộ thử lớn (D3-31). Việc này biến chúng thành cổng chặn mà ai cũng tin được.
- **Làm:**
  - Phép so chính: cùng máy, cùng đoạn thu, bật với tắt đúng một công tắc. So giữa hai GPU chỉ dùng ngưỡng rộng.
  - Tự đo nhiễu: chạy cùng cấu hình hai lần trước, mức khác giữa hai lần đó là ngưỡng của ảnh ấy.
  - Ba thước đo cùng lúc: điểm lệch nhiều nhất, tỷ lệ điểm lệch quá 2 mức, và SSIM theo ô 32×32 để ô rác nhỏ không bị trung bình che mất.
  - Ảnh GDI phải giống từng điểm so với chuẩn Windows của GUI-02, trừ chữ.
  - Mỗi lần nhập chạy khoảng 30 mẫu nhỏ. Mỗi đêm chạy bộ thử của VKD3D-Proton và tập con của Vulkan CTS theo D3-31, mỗi bài so ba bên: gốc trên driver, qua engine, và lượt hôm trước.
  - EXE thử mang tên bất kỳ, vì có bản VKD3D chỉ tạo được thiết bị khi EXE mang tên một game [đo].
  - Giấy phép: Vulkan CTS và lớp kiểm của Khronos theo Apache 2.0, bộ thử VKD3D-Proton theo LGPL 2.1, mẫu DirectX của Microsoft theo MIT. Bộ thử riêng của DXVK: chưa kiểm.
  - Không chụp màn hình Android. Ảnh của game thương mại chỉ nằm trên máy của chủ dự án, kho chỉ giữ con số.
- **Đạt khi:** cố ý bỏ một rào, đổi một định dạng ảnh, lệch một điểm ảnh thì cả ba đều bị bắt. 100 lần chạy giống nhau không báo sai lần nào.

### TST-10 · Thử đơn vị cho từng mảnh C
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: không
- **Vì sao:** ngoài `cpu_diff`, `jit_diff` và `test_nhip.c`, mọi phép thử hiện nay phải đi qua cả một EXE. Sai một phép tính vùng cắt cũng chỉ hiện ra thành một ảnh lạ.
- **Làm:**
  - `tests/don/`: mỗi mảnh một tệp C nối thẳng với tệp nguồn, không cần khách, chạy dưới một giây, chạy cả bản có ASan và UBSan.
  - Các mảnh trước tiên: đổi chữ `w2a`, `a2w` với UTF-16 hỏng, đường dẫn (`..`, UNC, tên dài, dấu tiếng Việt), bảng handle, phép vùng `rgn_*`, chép và co giãn ảnh, in và đọc số của CRT, tách dòng lệnh, đọc bảng PE, bộ khoá và hàng chờ, `nhip.c`.
  - Dùng phép thử theo tính chất chứ không chỉ theo ví dụ: hợp hai vùng rồi trừ một vùng thì không còn điểm chung, đổi chữ đi rồi về phải như cũ, in rồi đọc lại phải ra đúng số.
  - Vùng cắt và chép ảnh: so với bản viết chậm mà hiển nhiên đúng, trên kích cỡ nhỏ ngẫu nhiên.
  - Một khung thử nhỏ tự viết, không thêm thư viện ngoài. In cùng dạng JSON của TST-01.
- **Đạt khi:** mỗi tệp sau khi chẻ ở TST-19 có ít nhất một tệp thử đi kèm. Toàn bộ chạy dưới 20 giây trong mức `nhanh`. Mười lỗi cố ý cài vào các mảnh trên bị bắt cả mười.

### TST-11 · Cách đo tốc độ cố định
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: SYN-01, TST-01
- **Vì sao:** cùng một thiết lập, hai lần mở game từng cho 21,7 và 19,3 FPS [đo]. Không có quy trình thì đòn 3% nào cũng "có lãi" hoặc "không lãi" tuỳ hôm.
- **Làm:**
  - Hai điều kiện: mát là vỏ máy từ 36 độ trở xuống lúc bắt đầu, nóng là từ 38 độ và đã chơi 15 phút. Hai lượt được so phải lệch dưới 1 độ. Pin trên 30%, độ sáng cố định, ghi có cắm sạc hay không.
  - Cùng chỗ trong game, cùng hướng nhìn, đứng yên, đợi 30 giây cho hết dịch mã. Chỗ đo ghi bằng lời trong `tests/cho-do.md`.
  - Công tắc đổi nóng được: A B B A trong **cùng một lần mở**, mỗi đoạn 60 giây, ít nhất 4 vòng. Không đổi nóng được: ít nhất 5 lần mở mỗi bên, xen kẽ.
  - Bỏ lượt khi: nhiệt lệch, có thông báo chen vào, FPS chưa phẳng, băm tệp không khớp.
  - Báo: trung vị khung, mức 95% và 99%, trung bình của 1% khung chậm nhất, triệu chu kỳ mỗi khung, thời gian GPU, năng lượng từ bộ đo pin, đường găng. Luôn kèm khoảng tin cậy 95% bằng cách lấy mẫu lại theo từng đoạn, không theo từng khung.
  - Kết luận chỉ có ba chữ: lãi, lỗ, chưa phân biệt được. Khoảng tin cậy chứa 0 thì là chữ thứ ba.
  - Bộ đo nhỏ, không cần game: `khoi.exe`, Lua, `7z b`, `speedtest1`, chuyền tay hai luồng, giá một lời gọi API, chép nhớ. Chạy cố định trên một nhân lớn rồi một nhân nhỏ.
  - Dùng lại phần giữ máy thức, đọc nhiệt, chấm điểm của `tools/vivo` trong kho Vigil PC, bỏ các chỗ gắn với một máy.
- **Đạt khi:** đo A với chính A mười lần, không lần nào ra "lãi" hay "lỗ". Đòn giả bớt 3% việc được nhận ra ít nhất 8 trên 10 lần.

### TST-12 · Đối chứng với bản Wine và Box64
Mốc: M6 | Cỡ: M | Mức: bắt buộc | Cần trước: TST-11, AND-24
- **Vì sao:** đây là định nghĩa của M6. Không đo cùng máy cùng cảnh thì không được nói là ngang hay vượt.
- **Làm:**
  - Cùng điện thoại, cùng bản game, cùng bản lưu, cùng thiết lập hình, cùng bản DXVK và VKD3D. Khác bản thì phải ghi và đo thêm một lượt đổi chéo.
  - Bộ cảnh: ba chỗ trong Elden Ring ngoại tuyến, hai game D3D11, một game D3D9, năm mục của bộ đo nhỏ. Mỗi chỗ đo mát và nóng.
  - Các số so: khung trung vị, 1% khung chậm nhất, số lần giật quá 100 ms trong 10 phút, thời gian từ lúc bấm tới màn hình đầu, RAM cao nhất, năng lượng mỗi khung, độ trễ điều khiển.
  - So từ M1 với chương trình dòng lệnh, không đợi tới M6, để biết sớm bộ dịch kém Box64 ở đâu. Bản cũ có kho mã dịch, nên đo riêng lượt đầu và lượt sau.
  - Mỗi chỗ thua phải có một dòng: thua ở nhóm nào của đường găng, việc nào sẽ sửa.
- **Đạt khi:** M6 qua khi khung trung vị và 1% chậm nhất đều "không lỗ" ở mọi cảnh và "lãi" ở ít nhất một nửa, không cảnh nào sai hình, RAM không cao hơn.

### TST-13 · Chạy lâu, bào mòn và thiếu tài nguyên
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: TST-01
- **Vì sao:** bộ thử hiện dài vài giây. Rò handle, vùng mã JIT không trả, đồng hồ tràn chỉ hiện sau hàng giờ.
- **Làm:**
  - Chạy lâu: `khoi.exe` 10 giờ, một game tự do 3 giờ theo kịch bản. Mỗi phút ghi RAM, số fd, số luồng, số handle, số byte mã dịch, FPS. Đường nào đi lên đều là hỏng.
  - Lặp: mở và đóng một chương trình 500 lần, tạo và huỷ cửa sổ, luồng, swapchain 10.000 lần, nạp và gỡ DLL 10.000 lần.
  - Thiếu: hết RAM (`VIGIL_FAIL_ALLOC`), hết chỗ trên đĩa, hết fd, hết luồng, tệp bị mất giữa lúc đọc. Engine phải trả mã lỗi Windows.
  - Giờ: chạy với đồng hồ đẩy gần mốc tràn 32 bit của `GetTickCount`, đổi giờ hệ thống, đổi múi giờ giữa chừng.
  - Điện thoại: khoá màn hình, cuộc gọi, xoay, sang app khác 10 phút rồi quay lại, theo AND-13.
- **Đạt khi:** 10 giờ `khoi.exe` có RAM cuối không quá RAM ở phút thứ 10 cộng 5 MB. Các vòng lặp không để lại handle hay fd nào. Không ca thiếu tài nguyên nào làm chết engine.

### TST-14 · Bảng độ phủ và cổng chặn trước khi nhập mã
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: TST-01, TST-15
- **Vì sao:** `tools/dophu.py` đếm 4.634 trên 19.288 hàm đã có tên [đếm], nhưng "có tên" không nói là đúng. Và nay không có gì chặn một thay đổi làm hỏng việc cũ.
- **Làm:**
  - Bảng độ phủ có bốn mức cho mỗi hàm: thiếu, hằng số, có thân, có phép thử đã đối chiếu Windows. Mức cuối lấy từ danh sách hàm mà EXE thử thật sự gọi (đếm trong `native_call`).
  - Thêm cột "số chương trình trong kho cần hàm này", lấy từ `--check` trên TST-08, để biết làm hàm nào trước.
  - Độ phủ dòng mã bằng `llvm-cov` trên bản thông dịch, theo tệp. Phần đã biết yếu: đường lỗi.
  - Cổng chặn, thiếu một là không nhập: dịch sạch cảnh báo ở x64, ARM64 và Android, mức `đủ` đạt, bộ dò lỗi 0 báo cáo, không hàm nào tụt mức, độ phủ dòng của tệp bị sửa không giảm quá 1 điểm, bộ đo nhỏ không chậm quá 3% theo luật của TST-11, có phép thử cho phần mới, đã có người khác đọc.
  - Sửa lỗi thì phép thử phải sai trước khi sửa và đạt sau khi sửa.
  - Vượt cổng chỉ do chủ dự án cho phép, có một dòng lý do trong lời ghi, và mở luôn một việc để trả nợ.
- **Đạt khi:** ba thay đổi hỏng cố ý (sai kết quả, rò nhớ, chậm 10%) đều bị chặn. Bảng tự cập nhật sau mỗi lần nhập.

### TST-15 · Hàm rỗng phải lên tiếng
Mốc: M1 | Cỡ: S | Mức: bắt buộc | Cần trước: không
- **Vì sao:** 692 hàm trong bảng chỉ trả một hằng số [đếm]. `CreateMenu` trả thành công mà không có menu. Khi game chạy sai, không ai biết nó đã dựa vào hàm nào.
- **Làm:**
  - Ba loại, khai ngay ở bảng: `REAL`, `CONST_OK(lý do)` là hằng số đúng với Windows trong hoàn cảnh của mình, và `STUB(giá trị, việc sẽ làm)`.
  - `Api` thêm trường cờ. `native_call` gặp `STUB` lần đầu thì in một dòng: tên hàm, giá trị trả, module và độ lệch nơi gọi. Mỗi hàm một lần cho cả tiến trình, bằng một phép đổi nguyên tử, sau đó không tốn gì.
  - `vigil-run --strict` dừng ở lần gọi `STUB` đầu tiên. `--stubs` in tổng kết lúc thoát, xếp theo số lần gọi.
  - Hàm có thân mà bỏ qua một cờ hay tham số cũng phải báo, bằng `TODO_API("cờ %x", v)`, cùng cơ chế.
  - Đây là phần nền ở M1. NT-39 dựa vào nó để cho hàm **thiếu** trả lỗi thay vì dừng, và để xếp thứ tự việc.
  - Bỏ cách đoán bằng biểu thức chính quy trong `tools/dophu.py`, đọc thẳng cờ này.
  - Trả "thành công" giả là chỗ nguy hiểm nhất. Nếu Windows có cách trả lỗi mà chương trình xử lý được thì trả lỗi.
- **Đạt khi:** không còn dòng `Z(...)` nào thiếu loại. Chạy một chương trình có menu thì nhật ký có đúng một dòng cho `CreateMenu`. Bảng của TST-14 khớp với cờ trong mã.

### TST-16 · Nhật ký và bản ghi vết
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: SYN-01
- **Vì sao:** nay `--trace` gọi `fprintf` cho từng lời gọi, chậm tới mức đổi cả lỗi cần tìm. Phần còn lại là vài chục câu `fprintf` và `log_api` tự do.
- **Làm:**
  - Một hàm `vlog(nhóm, mức, ...)` với 8 nhóm: cpu, nhớ, tệp, luồng, cửa sổ, đồ hoạ, tiếng, nạp. Bốn mức: lỗi, cảnh báo, tin, chi tiết. Nhóm tắt chỉ tốn một lần đọc và một lần nhảy.
  - Vết lời gọi API vào vòng đệm nhị phân của từng luồng: giờ, số hàm, 4 tham số, giá trị trả, 48 byte mỗi lượt. `tools/docvet.py` đọc ra chữ, lọc theo hàm, theo luồng, theo khung.
  - Giữ 4.096 lượt cuối mỗi luồng ngay cả khi không bật `--trace`, để gói báo lỗi có "20 lời gọi cuối". Bật được bằng công tắc vì có phí, đo trước khi để mặc định.
  - Vết cho Perfetto: khung, chờ, dịch mã, nạp module, qua `ATrace` theo AND-41.
  - Dòng nhật ký có số khung và số luồng Windows. Chữ tiếng Việt, tên hàm giữ nguyên.
  - Theo luật riêng tư của AND-30. Tham số kiểu chuỗi chỉ hiện khi người dùng tự bật.
- **Đạt khi:** bật vết đầy đủ làm `khoi.exe` chậm dưới 5%. Tắt thì không đo được khác biệt. `grep fprintf` ngoài `log.c` và phần stdio của khách là 0.

### TST-17 · Gói báo lỗi
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: TST-16, AND-41
- **Vì sao:** người dùng chỉ nói "game văng". Một gói đủ dữ liệu thay được nhiều lượt hỏi qua lại.
- **Làm:**
  - Một tệp zip gồm: phiên bản và bản mã của engine, bảng công tắc kèm lý do, khả năng máy (loại nhân, RAM, phiên bản Android, driver GPU, cỡ trang), danh sách module kèm băm và bản, thanh ghi khách, ngăn xếp khách lần theo `.pdata`, ngăn xếp máy, vết API cuối, 64 khung cuối của sổ, các hàm rỗng đã gọi, 200 dòng nhật ký cuối.
  - Lúc hỏng chỉ dùng các hàm an toàn trong bộ xử lý tín hiệu, ghi vào tệp đã mở sẵn. Phần nén làm ở lần mở sau, theo AND-10.
  - Không có: số sê ri, tên người, đường dẫn đầy đủ, chữ đã gõ, tệp của game, nội dung bộ nhớ. Người dùng xem trước rồi tự chia sẻ.
  - `tools/mogoi.py` mở gói, tra ký hiệu, so với danh sách lỗi đã biết theo băm của ngăn xếp.
  - Treo cũng phải ra gói: không trình ảnh và không lấy thông điệp 20 giây thì chụp ngăn xếp mọi luồng và "ai chờ ai" từ SYN-04, rồi để người dùng quyết định.
- **Đạt khi:** năm kiểu hỏng cố ý (trong C, trong mã khách, khoá chéo, hết RAM, thiếu hàm) đều ra gói mà người khác tìm được đúng chỗ chỉ từ gói đó.

### TST-18 · CI trên GitHub Actions
Mốc: M1 | Cỡ: S | Mức: bắt buộc | Cần trước: TST-14
- **Vì sao:** cổng chặn chỉ có tác dụng khi máy tự chạy nó. Kho đang để riêng tư nên phút chạy có hạn.
- **Làm:**
  - Số liệu tra ngày 23/12/2026 trên tài liệu GitHub [web]: gói Free có 12 đô la tính toán mỗi tháng cho kho riêng tư, tương đương khoảng 2.000 phút Linux 2 nhân giá 0,006 đô la. Linux ARM64 giá 0,005 và có cho kho riêng tư, 2 nhân. Windows giá 0,010. Máy tự có thì không trừ phần này. Gói của tài khoản đang dùng: chưa kiểm.
  - Mỗi lần đẩy nhánh: dịch ba bản và mức `nhanh`, dùng cache của trình dịch. Huỷ lượt cũ khi có lượt mới. Chỉ sửa tài liệu thì bỏ qua phần dịch.
  - Trước khi nhập: mức `đủ` trên máy ARM64 của GitHub. Đây là ARM64 thật nên nhanh hơn qemu và chạy được cả phép thử thứ tự ghi nhớ. Loại nhân khác điện thoại nên không thay được TST-06.
  - Mỗi đêm: bộ dò lỗi, fuzz, kho chương trình. Để trên máy tự có của chủ dự án nếu có, để không tốn phút.
  - Máy tự có chỉ chạy mã từ nhánh của kho, không bao giờ từ bản sao của người lạ. Điện thoại nối vào máy đó, và chỉ mức `máy` được dùng.
  - Máy Windows của GitHub chạy TST-05 cho phần dòng lệnh. Đó là bản Windows Server, nên phần cửa sổ vẫn cần PC thật.
  - Khoá phiên bản của mọi action theo băm. Không để khoá bí mật trong lượt chạy của nhánh.
- **Đạt khi:** lượt `nhanh` dưới 5 phút. Tổng một tháng làm việc bình thường nằm trong phần có sẵn, theo bảng dùng phút của GitHub.
- **Lùi:** hết phút thì `tools/dan.py` chạy y hệt trên máy của người làm, kết quả JSON đính kèm vào lần nhập.

### TST-19 · Chẻ các tệp lớn
Mốc: M1 | Cỡ: L | Mức: bắt buộc | Cần trước: không
- **Vì sao:** `nt_core.c` dài 3.811 dòng và gồm 31 mục từ registry tới `ole32`. Hai người cùng thêm hàm là đụng nhau. Phải chẻ **trước** khi các chương khác bắt đầu.
- **Làm:** chỉ dời chỗ, không đổi hành vi, mỗi tệp một lần nhập.

| Tệp nay | Dòng | Thành |
|---|---:|---|
| `nt_core.c` | 3.811 | `nt_base.c` chữ, lỗi, handle, giờ · `nt_vm.c` bộ nhớ ảo, heap, ánh xạ · `nt_file.c` đường dẫn, tệp · `nt_console.c` · `nt_proc.c` môi trường, tiến trình, psapi · `nt_nls.c` lịch, NLS, FormatMessage · `nt_reg.c` INI, registry, advapi32 · `nt_shell.c` shlwapi, shell32, version · `nt_ole.c` ole32, oleaut32 · `ntdll.c` |
| `nt_user.c` | 2.364 | `user_queue.c` hàng đợi, gửi, hẹn giờ · `user_win.c` lớp, tạo, vị trí, hủy · `user_paint.c` ghép, trình, vô hiệu, DC, khung viền · `user_input.c` · `user_ctl.c` điều khiển, DefWindowProc, hộp thoại |
| `nt_gdi.c` | 2.278 | `gdi_surf.c` mặt ảnh, trộn, chép, DIB · `gdi_dc.c` đối tượng, DC, vùng cắt, bảng màu · `gdi_draw.c` tô, hình · `gdi_text.c` |
| `nt_crt_stdio.c`, `nt_crt.c` | 2.074, 1.980 | `crt_file.c`, `crt_printf.c`, `crt_scan.c`, `crt_start.c`, `crt_str.c`, `crt_math.c`, `crt_misc.c` |
| `jit.c` | 1.752 | `jit_emit.c` bộ phát, `jit_int.c`, `jit_sse.c`, `jit_cache.c` vùng mã và nối khối, `jit.c` dịch khối. Trạng thái chung vào `struct Trans` của CPU-18 |
| `nt_thread.c` | 1.666 | `th_lock.c` critical section, SRW, condition variable, WaitOnAddress · `th_obj.c` đối tượng và chờ · `th_life.c` luồng, dừng, TLS · `th_pool.c` |
| `interp.c` | 1.496 | `interp.c`, `interp_sse.c`, `x87.c` |

  - Hàm `static` dùng qua ranh giới mới thì vào tiêu đề nội bộ của nhóm (`core_in.h`, `user_in.h`, `gdi_in.h`, `jit_in.h`), không vào `nt.h`.
  - Bảng hàm: mỗi tệp một bảng `const Api` riêng, gom bằng một danh sách trong `api.c`. Bảng 200 dòng dài trong `nt_gui.c` chia về tệp của từng hàm. Không còn bảng chung nào mà mọi người cùng sửa.
  - Kiểm mỗi lần dời: danh sách hàm xuất trước và sau giống nhau, `make test` giống từng dòng, tốc độ dịch của `jit_diff bench` không đổi.
- **Đạt khi:** không tệp nào trên 1.200 dòng, trừ bảng dữ liệu. `git log --follow` còn lần được lịch sử.

### TST-20 · Luật viết mã và cách nhiều người làm cùng lúc
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: TST-19
- **Vì sao:** mỗi tệp do một người viết, nên có ba tên macro khai báo hàm (`F`, `FN`, `API`) với bảy bản định nghĩa, ba kiểu bảng, và 1.023 trên 21.008 dòng dài quá 160 cột [đếm]. Sắp tới có nhiều người và nhiều trợ lý cùng viết.
- **Làm:**
  - Một macro khai báo hàm Windows cho mọi tệp, tên có DLL ở trước như `nt_gdi.c` đang làm. Một cách báo lỗi `fail(c, mã)`. Một cách đọc tham số.
  - `.clang-format` với cột tối đa 160. Định dạng lại cả kho một lần, ghi băm lần đó vào `.git-blame-ignore-revs`. Bảng dữ liệu được miễn.
  - Cờ dịch: `-Wall -Wextra -Wshadow -Werror`, thêm bản dịch bằng clang của NDK. Chú thích tiếng Việt, tên tiếng Anh, chỉ giải thích lý do.
  - Tiêu đề hợp đồng gồm `vg.h`, `nt.h`, `nt_obj.h`, `screen.h`, `sync.h`. Đổi hợp đồng là một lần nhập riêng, nhỏ, đi trước, sửa hết nơi dùng. Viết lại `CONTRACT.md`, bản nay còn nói không được sửa `vg.h`.
  - Mỗi hợp đồng ghi rõ: ai cấp ai trả, gọi khi đang giữ khoá nào, có gọi vào mã khách không. Thứ tự khoá toàn engine nằm một chỗ, bản dựng thử tự kiểm thứ tự đó lúc chạy.
  - `docs/SO-HUU.md` và `CODEOWNERS`: mỗi tệp một người giữ tại một thời điểm. Một việc trong kế hoạch là một nhánh, một cây làm việc riêng, và một danh sách tệp được phép sửa.
  - Phiếu giao việc gồm: mã việc, tệp được sửa, hợp đồng phải theo, phép thử phải đạt, điều cấm. Cần sửa ngoài danh sách thì dừng và báo, không tự sửa.
  - Người khác đọc trước khi nhập. Bắt buộc hai người với: JIT, thứ tự ghi nhớ, khoá, ngoại lệ, lớp Vulkan.
  - Luật nguồn: không chép mã Wine, ReactOS, Box64, FEX, Mesa. Mỗi hàm khó ghi tài liệu công khai nào đã dùng.
- **Đạt khi:** `make style` đạt cả kho. Bốn nhánh song song ở bốn chương nhập trong một ngày mà không xung đột ở tệp mã nào. Bộ kiểm thứ tự khoá chạy hết bộ thử với 0 báo cáo.

### TST-21 · Phiên bản, phát hành engine và tài liệu
Mốc: M1 | Cỡ: S | Mức: bắt buộc | Cần trước: TST-18
- **Vì sao:** Vigil PC từng đo nhầm bản cũ vì mã bản dựng là hằng số [đo]. AND-45 lo phát hành app, còn engine cần luật riêng.
- **Làm:**
  - Số bản `5.x.y`: x tăng ở mỗi mốc hoặc khi đổi định dạng lưu, y cho sửa lỗi. `vigil-run --version` in số bản, băm mã nguồn, băm từng DLL đi kèm, cờ dịch. Cây mã chưa sạch thì có chữ "bẩn".
  - Dữ liệu có phiên bản riêng: kho mã dịch, kết quả nhạc trưởng, registry, bộ nhớ đệm pipeline. Gặp bản lạ thì bỏ phần đệm, không bao giờ bỏ bản lưu hay registry.
  - Điều kiện ra bản: mức `đủ` và `máy` đạt, chạy lâu đạt, so tốc độ với bản trước không lỗ, danh sách lỗi đã biết đã cập nhật. Bản mới luôn lùi được về bản trước.
  - `CHANGELOG.md` tiếng Việt: thêm gì, sửa gì, **chưa chạy được gì**. Kèm giấy phép của DXVK và VKD3D-Proton cùng cách lấy mã nguồn, theo AND-37.
  - Tài liệu tối thiểu, mỗi tệp một chủ đề: kiến trúc một trang, cách thêm một hàm Windows, cách thêm một lệnh x86, thứ tự khoá, cách đo, cách đọc gói lỗi. Bảng công tắc và bảng độ phủ sinh từ mã, không viết tay.
  - Một script đọc kế hoạch: đúng định dạng, mã "Cần trước" có thật, không vòng tròn, mỗi việc một mốc. Chạy trong CI.
- **Đạt khi:** hai lần dựng cùng bản mã ra cùng băm. Người chưa từng xem mã thêm được một hàm Windows có phép thử chỉ nhờ tài liệu.

### TST-22 · Danh sách nợ kỹ thuật của bản đầu
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: TST-15
- **Vì sao:** bản 5.0.0 viết nhanh. Nợ không ghi ra thì sẽ bị tưởng là đã xong.
- **Làm:** giữ `docs/NO.md`, mỗi dòng có chỗ trong mã, hậu quả, việc trả. Bản đầu tiên:

| Nợ | Chỗ | Việc trả |
|---|---|---|
| Đổi quyền một trang mã là xoá cả bảng khối, vùng mã cũ không bao giờ trả | `code_changed`, `jit_flush` | CPU-15 |
| Một khoá `mu` cho mọi luồng khi dịch mã | `jit_block` | CPU-18 |
| Một khoá `big` cho mọi đối tượng chờ | `nt_thread.c` | NT-04 |
| Thiếu hàm là `die()`, không ghi được gì thêm | `native_call` | NT-39, TST-17 |
| `F4` ở bất cứ đâu cũng thành cửa API | `decode.c`, `native_call` | CPU-06 |
| `PAUSE` không sinh lệnh nào | `jit.c` | CPU-26, SYN-08 |
| x87 chạy bằng số 128 bit mềm, `qsort` gọi ngược từng lần so | `interp.c`, `nt_crt.c` | CPU-12, CPU-27 |
| Ngủ giãn nhịp trong lúc giữ `show_lock`, nhịp 60 Hz đặt cứng | `screen.c` | SYN-01, SYN-17 |
| Bộ nạp tin số trong tệp, 56 trên 4.000 tệp hỏng làm chết engine | `pe.c` | TST-04 |
| 6 cảnh báo tranh chấp trong `nt_thread.c`, `seh` treo dưới TSan | `nt_thread.c`, `nt_seh.c` | TST-02 |
| 692 hàm trả hằng số không báo gì | bảng `Z(...)` | TST-15 |
| Giá trị kỳ vọng chưa đối chiếu Windows | `guest/*.c` | TST-05 |
| Chưa dòng mã nào chạy trên ARM64 thật | cả kho | CPU-01, AND-40 |

  - Mỗi câu "tạm" hay "chưa" trong mã phải mang mã việc. Script báo câu nào không có.
  - Đầu mỗi mốc soát lại danh sách. Nợ ảnh hưởng tính đúng phải trả trước khi qua mốc.
- **Đạt khi:** qua M1 thì các dòng thuộc CPU-06, CPU-15, TST-02, TST-04, TST-05, TST-15 đã xoá. Mọi dòng còn lại có mã việc và mốc.

### TST-23 · Phép thử bằng máy giả cho phần đồng bộ
Mốc: M3 | Cỡ: M | Mức: nên | Cần trước: SYN-04, SYN-17
- **Vì sao:** lỗi đồng bộ hiện ra một lần trong hàng triệu lượt, và cần cả GPU lẫn màn hình. Có máy giả thì tái hiện được trên máy chủ.
- **Làm:**
  - GPU giả: một thư viện Vulkan nhỏ chỉ đủ hàng đợi, fence, semaphore, swapchain, thời gian vẽ đặt theo kịch bản hoặc theo số đo của SYN-03. Không vẽ gì.
  - Màn hình giả có nhịp quét 60, 90, 120, 144 Hz và nhịp trôi, thay cho `AChoreographer`.
  - Chèn trễ: bản dựng thử ngủ ngẫu nhiên ở mỗi `lock`, `unlock`, `futex_wait`, `futex_wake`, theo hạt giống ghi lại được.
  - Cập nhật `sim/khung.py` cho engine một tiến trình: bỏ chặng Prism, thêm việc driver trên luồng game. Chỉ dùng để dự đoán sau khi khớp lại với số đo của chính engine này. Bộ tham số hiện nay khớp với bản 4.6.x.
- **Đạt khi:** một lỗi cố ý (báo fence trước khi xong, quên xả lần nộp đang giữ) bị bắt dưới 5 phút trên máy chủ. Mô hình mới đoán đúng ba số để riêng trong 5%.

### TST-24 · Kiểm khi nâng DXVK, VKD3D và driver
Mốc: M3 | Cỡ: S | Mức: nên | Cần trước: TST-09
- **Vì sao:** SYN-07 nhận semaphore của VKD3D qua dấu hiệu, SYN-16 nhận rào theo hình dạng. Nâng bản là các dấu hiệu đó có thể đổi mà không ai báo.
- **Làm:**
  - Mỗi dấu hiệu có một phép thử riêng chạy trên đúng DLL đang đóng gói. Không còn khớp thì đòn đó tự tắt và phép thử báo sai, không đoán.
  - Tệp `dll.lock` ghi bản, băm, nơi lấy, giấy phép của mọi DLL đi kèm. Đổi một dòng là chạy TST-09 và ba cảnh của TST-11.
  - Driver đổi sau một lần cập nhật Android: khoá của kết quả nhạc trưởng và bộ đệm pipeline có bản driver, nên tự bỏ. Bài thử driver của D3-12 chạy lại ở lần mở đầu.
  - Giữ bản DLL trước trong gói một thời gian, để người dùng lùi được bằng một nút.
- **Đạt khi:** thay DLL bằng một bản cố ý khác, engine chạy đúng với đòn đã tắt và bảng chỉ ra dấu hiệu nào không khớp.

## Bảng soát sót

| Nhóm | Việc |
|---|---|
| Đường trình: GDI, cửa sổ mờ, Vulkan, DXGI, D3D9, OpenGL | SYN-01 |
| Hàm chờ kernel32, ntdll: event, mutex, semaphore, đồng hồ, luồng, nhiều đối tượng | SYN-04, SYN-09 cùng NT-04 |
| Critical section, SRW, condition variable, `WaitOnAddress`, `InitOnce` | SYN-04, SYN-08, SYN-11 |
| `Sleep`, `SwitchToThread`, `PAUSE`, vòng quay của game | SYN-08 cùng CPU-26 |
| Fence, semaphore, `vkAcquireNextImageKHR`, `vkQueueWaitIdle` | SYN-04, SYN-09, SYN-15 cùng D3-29 |
| Độ trễ khung: waitable swapchain, `SetMaximumFrameLatency`, số ảnh | SYN-07 cùng D3-14 |
| Ưu tiên và nhân: `SetThreadPriority`, `SetThreadAffinityMask`, chọn nhân lớn nhỏ | SYN-10, SYN-11 cùng NT-05 |
| `avrt` (luồng tiếng ưu tiên cao) | SYN-10 giữ vai trò, hàm của DLL ở chương 4 |
| Nhịp quét: `SyncInterval`, `DwmFlush`, `WaitForVBlank`, thống kê khung | SYN-17 cùng AND-15, D3-14, D3-19 |
| ADPF, nhiệt, chế độ game | SYN-12, SYN-20 cùng AND-16 |
| Nhớ chung với GPU, đọc ngược, thu hồi | SYN-13, SYN-14 cùng MEM-10, D3-04 |
| Descriptor buffer | D3-26, kiểm bằng TST-09 |
| Nộp lệnh, rào chắn, nén ảnh | SYN-15, SYN-16 cùng D3-29, D3-36, D3-37 |
| Dịch mã nền, biên dịch shader, bộ đệm pipeline | SYN-18 cùng CPU-18, CPU-19, D3-21, D3-34 |
| Chèn khung, phóng ảnh, làm nét | **không làm** ở đây: đổi hình hoặc thêm khung giả, thuộc kế hoạch xử lý ảnh riêng của Vigil PC |
| Tự hạ độ phân giải hay thiết lập khi nóng | **không làm**: trái luật giữ nguyên chất lượng hình |
| Sửa xung CPU, GPU bằng root | **không làm**: không cần root là luật. `uclamp` đã bị Android từ chối [đo] |
| VKD3D và DXVK thành mã ARM gốc | **chưa làm**: D3-38, chỉ bắt tay khi SYN-05 cho thấy phần đó từ 5% đường găng |
| Thử đơn vị, đối chiếu, fuzz, bộ dò lỗi | TST-10, TST-02, TST-03, TST-04, TST-07 |
| So với Windows thật | TST-05 cùng GUI-02, NT-22 |
| Thứ tự ghi nhớ, mã tự sửa, nhân lớn nhỏ, trang 16 KB | TST-06 cùng CPU-02 |
| Bộ thử công khai, chương trình thật, game nguồn mở | TST-08 |
| Vulkan, D3D9, D3D11, D3D12, so hình | TST-09, TST-24 cùng D3-08, D3-31 |
| Tốc độ và so với Wine cùng Box64 | TST-11, TST-12 |
| Chạy lâu, rò rỉ, thiếu tài nguyên | TST-13 |
| Độ phủ, hàm rỗng, cổng chặn | TST-14, TST-15 cùng NT-39 |
| Nhật ký, vết, gói lỗi | TST-16, TST-17 cùng AND-30, AND-41 |
| CI, phiên bản, tài liệu | TST-18, TST-21 |
| Chẻ tệp, luật mã, làm song song, nợ | TST-19, TST-20, TST-22 |
| Thử chống gian lận, bảo vệ bản quyền | **không làm**: không hỗ trợ, không vượt, không giả mạo. EXE bị chặn thì báo rõ |
