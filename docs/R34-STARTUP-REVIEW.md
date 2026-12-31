# R34 · Genshin PC trước khi khởi tạo đồ họa

> [Cập nhật R34 ngày 31/12/2026](R34-DIRECT-PLAY.md) · Hai lượt B3 đã xác nhận ổ thử. Mỗi lượt chỉ truyền 1 byte kiểm tra trước khi Genshin thoát 2301.

Đối chiếu ngoại tuyến ngày 31/12/2026, giờ Việt Nam. Dùng 10 lần mở trực tiếp đã ghi của [R33](R33-GENSHIN-INTERNAL.md) và đợt USB ADB tiếp theo. Không mở thêm game trong bước rà soát này.

**Kết luận.** Tháo OTG, đổi ổ C thử và tắt ghi lịch sử đều chưa giúp bộ khởi động nội bộ vượt mã thoát 2301 (`0x000008FD`). Phép thử có giá trị nhất tiếp theo là thay riêng nguồn dữ liệu bằng **bộ PC đầy đủ đã xác minh**, với EXE và phần lớn điều kiện chạy giữ nguyên. Bốn lượt USB ADB vẫn dùng 349 tệp nội bộ. Chưa lượt nào trong mười lượt này đọc bộ game PC qua dây USB. Chưa xác định nguyên nhân 2301.

## Dữ liệu tái kiểm

Cùng versionCode 675, phân biệt B6 và A2 bằng tiền tố SHA-256 APK `a1b79b59` và `cc8b422e`. Mỗi nhãn dưới đây ứng với một tiến trình độc lập. Cột nhận đếm số lần recv trả số dương. Cột thời gian lấy từ lịch sử trực tiếp, mốc đầu là sự kiện nạp ảnh, mốc cuối là ExitProcess. Dấu — là không đo.

| Bản | Nhãn | Ổ public khi kiểm tra | Lần nhận | Đến thoát (ms) | Mã Windows |
|---|---|---|---:|---:|---:|
| B6 | b6api | Thiếu bản ghi riêng | 48 | — | 2301 |
| B6 | b6trace | Thiếu bản ghi riêng | — | 3.181 | 2301 |
| A2 | a2localApi | Có | 70 | — | 2301 |
| A2 | a2localFresh | Có | 82 | — | 2301 |
| A2 | a2localTrace | Có | — | 3.634 | 2301 |
| A2 | a2localNormal | Có | — | — | 2301 |
| A2 | usbapi | Không | 76 | — | 2301 |
| A2 | usbfresh | Không | 86 | — | 2301 |
| A2 | usbtrace | Không | — | 3.379 | 2301 |
| A2 | usbnormal | Không | — | — | 2301 |

- Bốn lần USB ADB đều xác nhận không có ổ public ở đầu và cuối. Bộ sưu tập cũ ghi USB vẫn gắn trong đợt đầu. Hai lượt B6 thiếu xác nhận riêng. Thay đổi cả phương thức ADB và trạng thái ổ đĩa nên không dùng chênh lệch thời gian giữa các lần đơn lẻ để kết luận nhanh hay chậm.
- Cả 10 tệp bằng chứng ghi nguồn `internal-startup-subset`, TEMP nội bộ, `he.driver=0`, `he.dichvu=0`, `ban.chung=0`. Không dùng các lượt này để kết luận mức tiêu hao Full Driver. [Lượt cũ có Full Driver](R31.5.0-CLIENT-OTG.md) cũng từng thoát 2301. Thử nghiệm ở bản khác chỉ có giá trị tham khảo.
- Năm lượt API đều có đúng một báo cáo trùng mã thoát 32 bit trong log. Mỗi lượt ghi 2 DNS thành công, 10 send có dữ liệu, nạp thư viện thành công 22/22 lần gọi, đăng ký chờ thành công 2/2, truy vấn luồng thành công 1/2, 5 lần đi qua đường mở hoặc tạo tệp được đo. Không khẳng định đã đọc đủ mọi DLL và tài nguyên.
- Năm lượt API đều ghi **0** cho cửa sổ cấp cao nhất, cửa sổ con, cửa sổ chỉ nhận thông báo, vào DXGI factory, vào hàm tạo thiết bị, yêu cầu LocalLow, mở output_log, tạo tiến trình, mở SCM, nạp driver, DeviceIoControl, truy vấn volume và dung lượng đĩa được đo. [Mã bộ đếm](../engine/nt_thieu.c) giới hạn các giá trị này ở một tập hàm được chỉ định. Ví dụ bộ đếm mở tệp ở api_enter bao gồm CreateFileA/W và CreateFile2. Không thể dùng số 5 làm tổng số thao tác hệ thống tệp.
- Hai lượt bình thường chỉ xác nhận trạng thái thoát. Ba lượt lịch sử cho thấy lệnh ExitProcess. Không ghép các bộ đếm ở lần khác vào một chuỗi giả định. Giữ nguyên DWORD của tiến trình khách. Giá trị 253 ở phía host chỉ khớp 8 bit thấp.

## Điểm cần sửa trong cách đo

**Ưu tiên kiểm chứng bộ đếm biến môi trường.** Mỗi lượt API có 67 lần GetEnvironmentVariableA được gán lỗi 203 và `environment_found=0`. Không suy ra có 67 biến phân biệt hay môi trường Windows trống. [api_result](../engine/nt_thieu.c) dùng điều kiện `r || !after`. [r33_env.c](../engine/guest/r33_env.c) lại kiểm tra chính xác trường hợp truy vấn thành công biến rỗng với bộ đệm một ký tự trả 0 và giữ nguyên LastError khác 0. Nếu ngay trước đó một biến khác vắng mặt để lại 203, phép đếm ở đầu ra có thể gán nhầm. Đây là nguy cơ sai phép đo có thể kiểm tra độc lập, chưa chứng minh xảy ra ở game.

1. Dùng một chương trình thử tự viết với tên biến giả. Cho biến A vắng, đặt biến B bằng chuỗi rỗng, C bằng chuỗi có một ký tự. Chuẩn bị cả ba trước khi bắt đầu đo. Đọc A rồi B liên tiếp, sau đó đặt LastError bằng 0, 203 và giá trị đánh dấu trước từng lần đọc B. Lặp với bản ANSI và Unicode, kích thước bộ đệm 0, 1 và đủ chứa. Ghi mã trả và lỗi cuối trên Windows và Vigil. Đối chiếu cả khối môi trường kế thừa của tiến trình con qua [r33_process.c](../engine/guest/r33_process.c).
2. Trong bản QA, phân loại ngay tại nơi tra cứu biến thành vắng, có giá trị rỗng, có giá trị, thiếu chỗ và lỗi khác, hoặc báo chưa rõ nếu chỉ có kết quả đầu ra. Mỗi lượt chỉ tăng một nhóm. Giữ nguyên LastError của khách, không ghi tên, giá trị hoặc nội dung môi trường. Tắt QA phải bỏ qua phần đo.
3. Điều kiện đạt là tổng nhóm bằng số lần kết thúc truy vấn và trường hợp B không bị ghi là vắng vì lỗi của A. Nếu bộ đếm chính xác vẫn thấy 67 lần vắng, chỉ kiểm tra nhóm Windows thông dụng đã định trước trong ứng dụng mẫu. Không tạo biến tùy đoán cho game.

## Tách dấu hiệu trùng thời điểm khỏi nguyên nhân

| Dấu hiệu | Đánh giá | Cách phân biệt |
|---|---|---|
| Hai CreateFileW lỗi đường dẫn 3 trong mỗi lần đếm. Mỗi lịch sử riêng có hai lỗi nhóm ssl_config | [Đối chứng Windows trước](R31.5.0-CLIENT-OTG.md) cũng thiếu tệp cấu hình SSL mặc định. Chưa biết hai bộ ghi có cùng thao tác | So phân loại tệp và kết quả ngay trong cùng lượt, không ghi đường dẫn. Chỉ nâng ưu tiên khi có lỗi tệp bắt buộc, lỗi đọc thực hoặc bằng chứng xác thực thất bại. Giữ nguyên TLS và kho chứng chỉ |
| usbtrace có 49 lượt WSAWaitForMultipleEvents trả về, 11 hết thời hạn, dài nhất 132.787 µs | Thời hạn từng thao tác dưới 133 ms. Chưa thấy bằng chứng đây là hiện tượng chờ 30 giây của launcher. DNS và I/O dương chưa xác nhận máy chủ chấp nhận phiên | So mẫu socket vòng cục bộ với trả lời phân mảnh, EOF, đóng có trật tự và lỗi từ chối kết nối. Đo kết quả cuối và trạng thái sự kiện. Không yêu cầu số lần chờ giống nhau |
| Lần đăng ký chờ cuối ở 3.375 ms trong usbtrace, sau 4 ms thì thoát. Một truy vấn luồng sai kích thước rồi một truy vấn đúng cỡ | Đăng ký thành công chưa yêu cầu callback chạy ngay. Cặp truy vấn chưa chứng minh lỗi nghiêm trọng. Các lệnh chờ còn dở lúc tiến trình thoát chưa chứng minh deadlock | Chỉ kết luận sai callback sau khi chương trình độc lập xác nhận điều kiện kích hoạt, chưa hủy và còn sống cho đến khi hết thời hạn. Không đổi giá trị trả về chỉ vì sát mốc thoát |
| Máy Windows đối chứng thấy tiêu đề Direct3D ở mẫu 6.781 ms sau Open, chọn FL11.1 | Mốc ban đầu và cách lấy mẫu khác usbtrace. Lượt Windows này chưa chứng minh bắt buộc FL11.1. Mẫu FL11.1 riêng từng báo 0x887A0004 ở [S15](R31.5.0-S15.md) | Tiếp tục bài đồ họa riêng. Với game chỉ mở nhánh điều tra tạo thiết bị khi đã thấy lời gọi và kết quả tương ứng trong cùng tiến trình |
| CreateProcessW trên PC thường từng trả 740 khi yêu cầu nâng quyền | Sự kiện trước tạo tiến trình khác với tiến trình đã chạy rồi tự thoát | Dùng kết quả qua Open mặc định làm mốc. Không đổi quyền hoặc chỉnh manifest |
| Qua HoYoPlay có báo cáo thoát 0 và 2301 trong cùng phiên | [R32](R32-STARTUP.md) thiếu thông tin gắn tên tiến trình trong bộ đếm. Không thể gán kết quả đồ họa của báo cáo khác cho game | Ghi nhãn vai trò ứng dụng, ID phiên và quan hệ cha con tạm thời ngay lúc tạo báo cáo. Không ghi dòng lệnh, tham số đăng nhập hay dữ liệu truyền |

## Thứ tự kiểm chứng tiếp

1. **P0 · Xác minh nguồn game.** Bộ PC khớp 8.733 mục của ba danh sách tại chỗ, 162.748.987.393 byte. Kiểm kê riêng tệp cấu hình và tệp hỗ trợ không có trong danh sách, chỉ dùng số lượng và trạng thái khớp. EXE khớp không bảo đảm cấu hình khớp. [Hồ sơ nội bộ](R33-GENSHIN-INTERNAL.md) ghi config.ini khác OTG. So bản PC thực tế trước khi quyết định hai đầu có đồng nhất. Không thay đổi tệp gốc. Trên 14 GiB trống chỉ dùng cache giới hạn, vùng ghi riêng và dữ liệu gốc chỉ đọc.
2. **P0 · Tách lỗi đường truyền khỏi thiếu dữ liệu.** Trước hết kiểm tra đọc thường, liệt kê, mở lại, ánh xạ, ranh giới khối, tệp lớn, EOF, đọc đồng thời và đứt đường truyền bằng ứng dụng mẫu. Trên cùng APK thử A với bộ nội bộ, B với chính bộ đó qua đường đọc mới, C với dữ liệu đầy đủ qua cùng đường. Giữ cấu hình giống nhau khi hợp lệ, nếu khác phải ghi thành biến riêng. Ghi số lần tra cứu không có trong chỉ mục, lỗi đọc, byte thực, lượt trúng cache và p95 theo lớp tệp. Chỉ tính C hợp lệ nếu xác nhận được đường đọc đúng, bao gồm thành phần ngoài danh sách cần thiết. Nếu A và B khác, sửa đường truyền trước khi suy luận từ C. Nếu B và C khác, lặp B–C để kiểm tra khả năng tái hiện.
3. **P0 · Chẩn đoán do hãng cung cấp.** So sự có mặt, kích thước và thời điểm thay đổi của output_log.txt, mihoyocrash và driverError.log trước và sau cùng lượt. Tách bốn trạng thái vắng, không đổi, có thay đổi và không đọc được. So mốc tiêu đề, khởi tạo Unity, tạo thiết bị, Present đầu, hình đăng nhập ổn định 60 giây. Nếu C hợp lệ mà vẫn dừng ở cùng mốc, ngừng lặp mù, giữ gói số liệu tối thiểu theo [hồ sơ hỗ trợ](R31-Genshin-Support.md) để người dùng quyết định liên hệ hãng. Không gửi tệp, tài khoản hoặc log thô.
4. **P1 · Chi phí Full Driver.** Dùng bài Windows độc lập đã vào vòng lặp ổn định. So tắt cả hai, chỉ dịch vụ nếu được hỗ trợ, và Full Driver. Xác nhận cờ thực ở mỗi lần. Chạy xen kẽ A–B–B–A, ít nhất 5 cặp sau làm nóng, tách lần cache nguội, cùng nhiệt độ và cảnh. Ghi CPU nền khi nhàn, RSS/PSS, số lần thức dậy, thời gian khởi tạo và p50/p95 khung hình khi có tải. Đặt ngưỡng trước phép đo, chẳng hạn chênh p95 tối đa 5% cho cùng cảnh và không tăng số luồng nền khi chưa dùng dịch vụ. Báo chưa đủ dữ liệu nếu độ dao động vượt ngưỡng. Không lấy ba thời gian thoát làm benchmark.
5. **Tiêu chí nghiệm thu.** Cần thấy đúng cửa sổ game, khung hình giao diện thật duy trì 60 giây. Dừng trước thao tác tài khoản. Mốc chơi được còn yêu cầu nạp thế giới, điều khiển, âm thanh, duy trì 15 phút và mở lại. Không quy đổi số lượt kiểm API thành tỷ lệ chơi game.

## Kiểm tra lại trên PC

Chạy từ gốc dự án. Công cụ đọc lại tệp có sẵn và kiểm tính nhất quán của mã thoát. Dùng riêng các tệp *.apis.json cho bảng kết quả lỗi, *.evidence.json cho cờ và thống kê chờ. Hash trong báo cáo do công cụ tính từ tệp hiện tại, không phải chữ ký của nhà phát hành.

~~~powershell
python -B tools/r33_internal_report.py ..\docs\R33\internal
python -B tools/r33_internal_report.py ..\docs\R33\usb-check
~~~

[Hồ sơ đã kiểm tra trước](R31-Genshin-Support.md) dẫn ba trang của HoYoverse về [yêu cầu bản PC](https://support.hoyoverse.com/hc/en-us/articles/52089402685593-What-are-the-system-requirements-to-play-Genshin-Impact), [lỗi phổ biến](https://support.hoyoverse.com/hc/en-us/articles/52089434317593-How-do-I-fix-common-game-errors-and-error-codes) và [thu thập khi game đóng](https://support.hoyoverse.com/hc/en-us/articles/50333960026137-What-should-I-do-if-my-Genshin-Impact-is-crashing-lagging-or-freezing). Hồ sơ ghi bản PC yêu cầu Windows 64 bit. Chưa có xác nhận chính thức về mã 2301 hoặc khả năng hỗ trợ EXE PC dưới Vigil. Trong lượt rà soát này công cụ duyệt web trả lỗi định tuyến 404 nên không xác minh được nội dung mới của hãng.
