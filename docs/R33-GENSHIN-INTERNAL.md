# R33 · Kế hoạch đêm 31/12/2026 trên Vivo V2502A

> [Cập nhật R34 ngày 31/12/2026](R34-DIRECT-PLAY.md) · B3 đã kiểm tra kết nối bộ đọc dữ liệu PC. Genshin chưa yêu cầu khối dữ liệu lớn trước khi thoát. Các kế hoạch và tình trạng bên dưới là mốc R33.

## Kết quả thực đo

**Chưa vào được đăng nhập.** Cả 6 lượt mở trực tiếp Genshin PC trong Vigil Engine đều tự thoát 2301 (0x000008FD). Vòng thử đầu kết thúc lúc 00:20:30 theo đồng hồ PC. Chỉ mở Genshin trong vòng này. Đã cài cập nhật bản thử Engine A2. Chưa thử game qua giao diện gói PC release ở vòng này.

[Đối chiếu log và mã băm](R33-GENSHIN-evidence.json) · [Mốc B6 qua OTG](R32-VIVO.md) · [Mốc qua HoYoPlay](R32-STARTUP.md)

| Bản và cách chạy | Nguồn EXE | Kết quả quan sát |
|---|---|---|
| B6 đếm API | Nội bộ | 2301. Tạo cửa sổ cấp cao nhất, vào DXGI factory và vào hàm tạo thiết bị đều bằng 0. DNS thành công 2, gửi có dữ liệu 10, nhận có dữ liệu 48. |
| B6 ghi lịch sử | Nội bộ | ExitProcess sau 3.181 ms từ mốc nạp ảnh. |
| A2 đếm API | Nội bộ | 2301. Ba mốc giao diện và đồ họa vẫn bằng 0. Mạng 2, 10 và 70 theo thứ tự trên. |
| A2 ghi lịch sử | Nội bộ | ExitProcess sau 3.634 ms từ mốc nạp ảnh. |
| A2 tắt ghi lịch sử và đếm API | Nội bộ | 2301. Không có số đo đồ họa từ lượt này. |
| A2 đếm API với ổ C mới | Nội bộ, đã xác nhận ổ C thử riêng | 2301. Ba mốc giao diện và đồ họa vẫn bằng 0. Mạng 2, 10 và 82. |

Cả ba lượt đếm API đều ghi nạp thư viện 22/22, đăng ký chờ 2/2, truy vấn luồng thành công 1/2, không ghi nhận mở output_log.txt. Có hai lần mở tệp thất bại trong báo cáo API. Ở lượt lịch sử riêng có hai dấu vết tìm cấu hình SSL. Không ghép các phiên thành một chuỗi sự kiện. Truy vấn luồng lỗi kích thước rồi có truy vấn thành công. Không có căn cứ để sửa mã trả về chỉ vì nó xuất hiện sát lúc thoát. Hai số thời gian riêng lẻ không đủ kết luận có hồi quy tốc độ.

### Đã tách nguồn game đến đâu

- EXE và thư mục tạm ở vùng riêng của ứng dụng. Đối chiếu đúng 349/349 tệp của bộ thử, 1.189.348.417 byte. Không thấy liên kết mềm. Ở hai lượt B6, lệnh kiểm tra liên kết ban đầu dùng nhầm dấu phân cách Windows, nên chỉ dùng làm tham khảo. Đã kiểm tra độc lập bằng đường dẫn Android và sửa lỗi trước bốn lượt A2.
- Android vẫn nhận ổ USB trong lúc thử. Các lượt A2 kiểm tra đường dẫn và môi trường chạy không tham chiếu ổ rời. Chưa xác minh tình huống tháo hẳn ổ. Lần sau bộ chạy chỉ chấp nhận khi không có ổ public đang gắn ở cả hai đầu phép đo.
- PC có sẵn bộ HoYoPlay. Đã đối chiếu khớp 8,733/8,733 tệp theo ba danh sách cục bộ với tổng dung lượng 162,748,987,393 byte, khoảng 151.6 GiB. Kết quả kiểm tra toàn bộ là đạt. Đây là kiểm tra nhất quán với danh sách tại chỗ. SHA-256 EXE trên PC trùng bản khởi động. Không mở game trên PC trong vòng đo này.
- Bản A2 đã qua 10/10 chương trình thử R33 trên mỗi lõi Engine và PC trong vòng kiểm tra trước khi giới hạn sang Genshin. Các phép thử này liên quan đến DLL, môi trường, socket, tiến trình và luồng. Chưa có phép đo diện rộng về game đạt.

### Việc tiếp theo và điều kiện dừng

1. **Đối chứng khởi động.** Ưu tiên thử với USB ADB và OTG đã tháo. Kiểm tra số máy, nguồn sạc, vùng lưu trữ và hash trước khi mở. Giữ nguyên phiên bản và phân biệt mở trực tiếp với HoYoPlay. Ghép mốc bằng tiến trình và thời gian. Không suy từ mã 253 của máy chủ ra mã Windows nếu thiếu log 32 bit.
2. **Xác định khác biệt đầu tiên.** Đối chiếu đường dẫn và lỗi mở tệp, hoạt động tiến trình con, kích thước bộ đệm và kết quả truy vấn. Chỉ sửa API Windows khi có mẫu độc lập và đối chứng trên Windows. Ghi nhóm lỗi tổng hợp, không thu bí mật hay lưu nội dung mạng. Không can thiệp vào cơ chế bảo vệ.
3. **Thử đủ dữ liệu khi không dùng OTG.** Trên Vivo hiện tại, thử nghiệm đề xuất là để ứng dụng Windows và GPU chạy trên Vivo, PC cung cấp dữ liệu tĩnh đã kiểm tra qua đường truyền USB riêng. Cần PC bật suốt phiên nếu dùng cách này. ADB không tự ánh xạ thư mục Windows thành ổ game. Trước hết viết bộ đọc ngoại tuyến trên dữ liệu giả. Chưa mở máy chủ hay chia sẻ thư mục thật.
4. **Kiểm tra bộ đọc trước khi tích hợp.** Chỉ đọc tệp trong danh sách cho phép. So kết quả đọc tuần tự, đọc ngẫu nhiên qua ranh giới khối, EOF, đọc đồng thời và ánh xạ tệp với bản gốc. Dành vùng riêng cho lưu game và tệp tạm. Áp hạn mức cache, kiểm tra phiên bản khi thay đổi, xử lý mất kết nối bằng lỗi I/O có thể thử lại. Đo độ trễ p50/p95, số byte đọc, tỉ lệ trúng cache và dung lượng trống. Chỉ kết nối sau thử nghiệm cục bộ và xác nhận phương án chia sẻ.
5. **Đồ họa và chứng minh chơi được.** Khi có cửa sổ và lời gọi đồ họa, ghi mức tính năng, kết quả tạo thiết bị, swapchain, Present và ảnh khung hình thực của game. Chỉ tính chơi được khi hoàn thành kịch bản bên dưới. Nếu vẫn dừng trước cửa sổ với bộ đầy đủ, ưu tiên chẩn đoán của nhà phát hành và ví dụ Win32 độc lập.

### Giao việc qua đêm

Đã tạo lịch bốn lượt dự kiến 00:45, 02:45, 04:45 và 06:45 ngày 31/12/2026 theo giờ Việt Nam. Các lượt chỉ được làm trên PC. Lịch đang bật và kế thừa môi trường của phiên này. Việc truy cập máy ở thời điểm chạy chưa được xác minh. Xem [nhật ký qua đêm](R33-NIGHT.md) để kiểm tra kết quả thực tế. Nếu không có thay đổi được ghi nhận, không tính lượt đó là đã hoàn thành. Giờ trong bảng dưới đây là dự kiến công việc, không phải cam kết chạy liên tục.

## Quyết định trước lượt đo

Cửa sổ thử đầu chỉ dành cho Genshin PC từ 00:11 đến 00:21 giờ Việt Nam. Máy dùng ADB qua Wi-Fi. Tệp khởi động và thư mục tạm đều phải ở bộ nhớ trong. Sau đó chỉ xử lý trên PC. Không tự mở khóa, nhập tài khoản, chép đè game hay xóa dữ liệu để lấy chỗ.

**Mốc gốc.** [B6](R32-VIVO.md) khởi chạy bản đầy đủ qua OTG, hai lần trả 2301 (0x000008FD). Lịch sử ghi ExitProcess sau 3.429 ms. Phiên API đo 0 cửa sổ cấp cao nhất, 0 DXGI factory và 0 lần vào hàm tạo thiết bị. Chưa có căn cứ kết luận GPU, mạng, driver hay dịch vụ nào gây ra mã này. [S15](R32-STARTUP.md) phân biệt chỉ dấu của launcher và của tiến trình game.

**Điều kiện lưu trữ.** Còn 14 GiB, thư mục trên USB chiếm khoảng 154 GiB theo du, gồm khoảng 150 GiB StreamingAssets. Bản nội bộ riêng của app khoảng 1,1 GiB, không có liên kết mềm. EXE, hai DLL ở gốc và tệp SYS khớp SHA-256 với nguồn. config.ini khác và thiếu các kho AssetBundles, AudioAssets, VideoAssets. Chỉ dùng để đo khởi động, không coi là bản cài đầy đủ. Dùng cùng một bộ tệp nội bộ cho cả hai bản Engine. So sánh với OTG chỉ mang tính tham khảo.

## Trình tự

1. Chạy B6 trên bản nội bộ bằng chính PlayActivity. Ghi mốc tiến trình và lượt API tách riêng, kiểm tra tệp tạm nội bộ. So với bản tích hợp A2 (cùng mã 675, phân biệt bằng SHA-256). Dừng nếu máy bận, màn hình khóa hoặc xảy ra bất thường.
2. Nếu cùng mã thoát trước cửa sổ, khoanh vùng các lệnh Windows công khai có sự khác biệt tái hiện. Kiểm tra xem bộ đếm và lịch sử có đang thu cùng nhóm API. Chỉ dùng dữ liệu tổng hợp, không thu nội dung kết nối hay thông tin tài khoản.
3. Nếu tiến xa hơn, kiểm tra tệp thiếu so với gói cài đầy đủ. Nếu đến đồ họa, ghi mức D3D thực được cấp, kết quả tạo swapchain, khung hình đầu và cửa sổ. Không khai báo khả năng vượt quá thiết bị.
4. Bằng chứng chấp nhận lần lượt là ảnh đăng nhập ổn định 60 giây, tải thế giới với bộ dữ liệu hợp lệ, chơi liên tục 15 phút có điều khiển và âm thanh, sau đó đóng và mở lại. Để người dùng tự đăng nhập. Nếu nhà phát hành yêu cầu một môi trường chưa được hỗ trợ, ghi rõ giới hạn và giữ nguyên các thành phần bảo vệ.
5. Muốn kiểm chứng chơi đủ game không dùng OTG, cần máy có đủ bộ nhớ cho bản PC được xác minh, tệp tạm và khoảng trống cập nhật. Đo kích thước tệp thật trước khi quyết định. Dung lượng do du báo phụ thuộc cụm cấp phát. Có thể đánh giá nguồn tệp chỉ đọc qua mạng nội bộ nếu muốn dùng PC làm nguồn tệp, nhưng phải xác minh quyền truy cập, tính toàn vẹn và khả năng ghi riêng trước khi dùng.

## Sau khi cắm sạc

Lịch tự động chỉ làm việc trên PC. Ưu tiên đọc lại log và kiểm tra chênh lệch Win32 có thể tái hiện. Lưu kết quả từng bản, giữ B6 để quay lại. Chỉ kết luận khi có đối chứng.

| Khoảng dự kiến | Công việc trên PC | Điều kiện bàn giao |
|---|---|---|
| 00:21–01:00 | Đối chiếu mã thoát 32 bit, thời điểm và giai đoạn dừng. Kiểm tra hash | Tách riêng dữ liệu nào thiếu và chỉ dấu nào thực sự bằng 0 |
| 01:00–03:00 | Kiểm tra vòng đời DLL, tiến trình, luồng, đường dẫn, sự kiện mạng. Ưu tiên điểm có dấu hiệu trong log | Mỗi lỗi có mẫu nhỏ chạy được trên Windows với kết quả dự kiến |
| 03:00–05:00 | Sửa hẹp lỗi tái hiện được, biên dịch hai biến thể ARM64. Kiểm tra dữ liệu thu thập ngoại tuyến | Gói thử có mã băm, nhật ký xây dựng và danh sách thay đổi |
| 05:00–07:00 | Lập báo cáo và xếp hàng phép thử tiếp theo có giá trị, chưa chạy lại trên điện thoại | Ghi rõ mốc cuối cùng quan sát được, điều kiện còn thiếu và rủi ro hồi quy |

## Định nghĩa đích trên 90%

Đề xuất chốt trước tập ứng dụng và tình huống người dùng trên Windows, cùng bản, cùng dữ liệu, cùng điều kiện. Đếm ứng dụng hoàn thành toàn bộ thao tác đã định, chia cho tổng số ứng dụng có đối chứng Windows hợp lệ. Giữ cả mục chưa chạy và mục bị chặn trong mẫu số khi Windows đã đạt. Chốt trước cách phân tầng theo x86, x64, DirectX, Vulkan, chế độ ngoại tuyến và trình khởi chạy. Tách riêng số chưa kiểm, lỗi, bị chặn và các đối chứng không hợp lệ. Với 20 game cần ít nhất 19 game đạt, và Genshin phải đạt độc lập. Không quy số phép API hay số lượt chạy lặp sang tỉ lệ chơi được. Hiện chưa có bộ đối chứng đại diện đủ để công bố tỷ lệ này.

## Tái kiểm tra ngoại tuyến

Các lệnh sau chạy tại thư mục dự án trên PC. Không lệnh nào cần kết nối điện thoại. Công cụ tổng hợp giữ nguyên trường thiếu và từ chối mã thoát mâu thuẫn. Thư mục đầu ra phép kiểm tệp PC phải mới và nằm ngoài thư mục game.

~~~powershell
python -B tools/r33_internal_report.py ..\docs\R33\internal
python -B -m unittest discover -s tools -p 'test_r33_genshin.py'
python -B tools/r33_pc_manifest.py 'C:\Program Files\HoYoPlay\games\Genshin Impact game' ..\docs\R33\pc-recheck
~~~

Đã đạt 33/33 phép kiểm ngoại tuyến của bốn nhóm kiểm tra công cụ. Log thô và APK nằm ở thư mục cục bộ bên cạnh dự án trong docs/R33. Bản JSON đi kèm chỉ lưu thống kê và mã băm. Các trường public_media bằng null chỉ ra thiếu bản ghi riêng cho phiên đó.

- [Đọc lại kết quả](../tools/r33_internal_report.py)
- [Kiểm tra bộ game PC](../tools/r33_pc_manifest.py)
- [Kiểm tra công cụ bằng dữ liệu mẫu](../tools/test_r33_genshin.py)
- [Bộ đo Vivo với chế độ internal-gs](../tools/vivo_r21.py)
