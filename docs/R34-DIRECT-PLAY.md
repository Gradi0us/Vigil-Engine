# Vigil trên Android · Chạy trực tiếp và thử dữ liệu PC qua USB

**Kết quả sau R34** · [C4 đã triển khai mở game từ thư viện và đo trên bản PC Release](R38-VIGIL-PC.md). Những nhận xét bên dưới thuộc bản B3.

31/12/2026 · Vivo V2502A · Nhánh `engine/r31-fl111` · [Kế hoạch sản phẩm](R31.5.0-ANDROID-PC-PLAN.md) · [Số liệu B3](R34-USB-evidence.json)

**Điện thoại đã chạy được một game Windows từ bộ nhớ trong. Genshin PC vẫn dừng trước màn hình đầu tiên.** Với OpenTTD 15.3 x64, lượt [GH20](R31.5.0-GH20.md) đã tạo ván, điều khiển, lưu và mở lại. ADB gửi thao tác và lấy ảnh trong bài thử. Vivo thực thi EXE và xuất hình tại chỗ. Mốc này thuộc bản GH20 và gói Engine, chưa xác nhận trên giao diện PC Release B3.

## Claude và Gemini đang giải quyết phần nào

[Đề xuất Desktop của Claude](PLAN-v1-vigil-desktop-one-windows-pc.md) tập trung vào môi trường Windows dùng chung, quản lý cửa sổ và giao tiếp giữa các tiến trình. [Phân tích của Gemini](RCA-v1-Genshin-0x8FD-And-HoYoPlay-Fix-Plan_gemini.md) tách hiện tượng HoYoPlay chờ phản hồi khỏi tiến trình Genshin thoát sớm. Các tài liệu thuộc những mốc cũ hơn mã hiện tại. Không có căn cứ xác nhận hai phiên trợ lý đang hoạt động theo thời gian thực.

## Vì sao có hai ứng dụng

`com.vigil.engine` là bản cho người phát triển. `com.vigil.pc` đóng gói cùng mã lõi với giao diện PC. Hai gói có thư mục dữ liệu riêng. [Điểm vào PC Release](../android/app/src/pcRelease/kotlin/com/vigil/engine/MainActivity.kt) hiện chuyển ngay tới Desktop. Đây là lựa chọn của giao diện. [Launch.intent](../android/app/src/main/kotlin/com/vigil/engine/Launch.kt) đã có thể mở game toàn màn hình qua PlayActivity.

**Đề xuất phát hành một ứng dụng Vigil PC.** Màn hình đầu là Kho game. Người dùng thêm thư mục, chọn EXE hoặc launcher chính hãng rồi bấm **Chơi**. Giữ cấu hình và ổ C theo hồ sơ, cho phép mở Desktop khi cần cài phụ thuộc hoặc quản lý cửa sổ. Với giao diện hiện tại, có thể nhấn giữ biểu tượng và chọn **Mở toàn màn hình** khi Desktop rảnh. Chưa thay màn hình khởi đầu trong R34.

Có ba cách cung cấp dữ liệu cần phân biệt.

| Cách chơi | Nơi chạy EXE và dựng hình | Cần máy tính khi chơi | Mức kiểm chứng |
|---|---|---|---|
| Đặt game trong bộ nhớ máy hoặc ổ OTG | Vivo | Không, nếu đủ tệp và phụ thuộc | OpenTTD đã chơi từ bộ nhớ trong. Genshin đầy đủ trên OTG dừng 2301 ở [B6](R32-VIVO.md). |
| Đọc một phần dữ liệu từ PC qua USB | Vivo | Có, PC cung cấp tệp | Chỉ có trong Engine Debug R34. Mẫu đọc tệp đạt. Genshin dừng trước khi yêu cầu khối dữ liệu lớn. |
| Chơi từ xa hoặc đám mây | Máy từ xa | Cần máy chủ đang chạy | Ngoài mục tiêu thực thi game tại chỗ. |

## Điều học được từ các dự án khác

- [Winlator 11.3](https://github.com/brunodev85/winlator/blob/v11.3.0/README.md) kết hợp Wine với Box86/Box64. [Box64](https://github.com/ptitSeb/box64) tập trung thực thi mã x86-64. Vigil đã có bộ dịch lệnh, lớp API Windows và đường đồ họa riêng. Ưu tiên giữ các phần đã đo được, dùng cùng EXE kiểm tra ở các môi trường để tìm sai khác. Bản VigilPC cũ trong thư mục bên cạnh là một nhánh khác. Chưa có phép đo tốc độ đối đầu với Winlator gốc trên máy này.
- [DXVK](https://github.com/doitsujin/dxvk) dịch D3D8 đến 11 sang Vulkan. [vkd3d-proton](https://github.com/HansKristian-Work/vkd3d-proton) xử lý D3D12. Chia bài thử theo phiên bản API, đo cả kết quả hình ảnh, bộ nhớ, đồng bộ và thời gian khung. Việc nhúng thêm một thư viện cần đánh giá giao diện với bộ nạp Windows, WSI, trình điều khiển và giấy phép.
- [Proton](https://github.com/ValveSoftware/Proton/tree/proton_10.0) tích hợp khả năng chạy game Windows vào Steam trên Linux. [Valve](https://partner.steamgames.com/doc/steamhardware/proton) mô tả các phụ thuộc vào hỗ trợ của từng trò chơi. Bài học cho Vigil là ghi trạng thái tương thích theo bản game, thiết bị và hồ sơ chạy. Giữ nguyên dịch vụ và cơ chế bảo vệ của nhà phát hành.
- [GameHub trên Google Play](https://play.google.com/store/apps/details?id=com.xiaoji.egggame) mô tả thư viện, tay cầm và chơi đám mây. Có thể học cách tổ chức giao diện. Mô tả đó chưa đủ để khẳng định kiến trúc thực thi của mọi bản GameHub. Xem thêm [phương án GameNative và đối chiếu chi tiết](R31.5.0-ANDROID-PC-PLAN.md).

Các nguồn trên đã được đọc trực tiếp qua trang dự án và tài liệu chính thức. Công cụ tìm kiếm trả lỗi định tuyến. Trang hỗ trợ cấu hình của HoYoverse trả HTTP 403 khi thử lại. Chưa có diễn giải từ nhà phát hành về 2301.

## Kết quả khởi động trên Vivo

Mỗi dòng là một phiên riêng của Engine Debug B3, mã ứng dụng 675. Bộ chạy trên PC so sánh SHA-256 của EXE và APK, kiểm tra thư mục tạm nội bộ và trạng thái lưu trữ công cộng ở hai đầu phiên. Hai lượt qua USB còn kiểm tra mã tiến trình trong biên nhận, cổng và số mục. Khi so sánh cần giữ riêng giới hạn của từng chế độ ghi log.

| Phiên | Nguồn dữ liệu | Quan sát | Mã thoát Windows |
|---|---|---|---|
| b3local0 | Bộ khởi động nội bộ | 0 cửa sổ cấp cao nhất, 0 lượt vào DXGI factory, 0 lượt vào hàm tạo thiết bị | 2301 |
| b3host0 | Gắn dữ liệu PC, đếm API | Các mốc trên đều bằng 0. PC chỉ phục vụ 1 byte kiểm tra. | 2301 |
| b3history1 | Gắn dữ liệu PC, ghi lịch sử | ExitProcess sau 3,654 giây kể từ lúc nạp EXE. PC chỉ phục vụ 1 byte kiểm tra. | 2301 |

Hai phiên b3pc và b3history0 báo lỗi gắn dữ liệu trước khi chạy EXE. Lượt B2 thiếu bằng chứng gắn ổ. Các lượt này không được tính là kết quả của game. Ở lần thử tiếp theo ADB báo mất quyền kết nối. Chưa hoàn tất lượt tắt ghi lịch sử trên B3 và chưa xác minh dọn dẹp trên điện thoại sau lần ngắt cuối. Máy chủ cục bộ đóng khi kết thúc tiến trình thử. Tệp tạm, thông tin phiên cũ và bộ dữ liệu thử khoảng 1,62 GiB có thể còn trong cache riêng của Engine. Không xóa dữ liệu người dùng.

**Giới hạn suy luận.** Hai nguồn khác nhau về số tệp và cấu hình. Cả hai phiên USB hợp lệ đều không có yêu cầu đọc khối nào ngoài phép kiểm tra của lớp gắn ổ. Điều này làm giảm ưu tiên tối ưu băng thông cho lỗi khởi động hiện tại. Vẫn cần kiểm tra việc tra cứu tên, thuộc tính tệp và các đường đọc khác. Chưa chứng minh mọi tệp đều dùng được hoặc cơ chế bảo vệ gây lỗi. [ExitProcess](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-exitprocess) nhận mã từ chương trình. Giá trị 253 ở phía host chỉ giữ 8 bit thấp của 0x000008FD. Giữ nguyên mã 2301 khi đối chiếu.

## Bộ đọc theo khối

Bộ thử sao chép 6.037 tệp, 1.744.348.022 byte vào vùng thử. Bốn tệp bổ sung nằm ngoài chỉ mục chính. Trong 8.733 mục có 2.700 tệp với tổng kích thước 161.006.397.037 byte được giữ ở PC. [Công cụ chuẩn bị](../tools/r34_usb.py) kiểm tra chỉ mục. [Máy chủ](../tools/r34_store.py) chỉ lắng nghe vị trí loopback với cổng tạm và phân biệt từng phiên. [Bộ đọc](../engine/vg_usb_reader.h) lấy khối tối đa 1 MiB. [Lớp tích hợp](../android/qa_usb.c) giới hạn 128 tệp cache, 1.536 MiB mỗi tiến trình và giữ trống ít nhất 4 GiB khi cấp khối. Chưa có cơ chế thu hồi theo mức sử dụng trong phiên. Ánh xạ vùng lớn có thể chạm trần. Chưa nên bật cho người chơi.

Ban đầu ánh xạ tệp đúng nhưng ReadFile có thể nhận số 0 từ tệp thưa. B2 chuyển đường đọc đĩa trong nt_core qua cùng bộ đệm. Bài thử ngắt kết nối ghi lỗi đọc 1117 và lỗi ánh xạ 8. B3 thêm phép kiểm tra 1 byte và biên nhận gắn ổ. [Mẫu EXE tự viết](../engine/guest/r34_io.c) kiểm tra từ hai handle, tên khác hoa thường, ranh giới, EOF, đọc tuần tự và ánh xạ. Trên B3, mẫu kiểm đúng 8.388.731 byte, 0 lỗi, 10 yêu cầu gồm 9 khối và 1 lần kiểm tra. Lượt đọc tuần tự đầu sau khi thử các biên mất khoảng 355 ms, lần lặp mất 8,45 ms. Đây là một mẫu đã có sẵn vài khối trong cache. Không dùng để dự đoán FPS hoặc thời gian tải một màn game.

## Full Driver và tốc độ

Trên Vivo với bản B1, mỗi chương trình mẫu x64 có 14 lượt xen kẽ. Bỏ hai lượt đầu, mỗi cấu hình còn 6 lượt. Bảng dùng trung vị của các trung vị từng lượt, đơn vị micro giây. Tệp đo gốc nằm ở D:/Vivo/docs/R34/B1/driver/driver.json.

| Mẫu | Tắt | Full Driver | Thay đổi thời gian |
|---|---:|---:|---:|
| CPU | 3.926,5 | 3.924 | −0,06% |
| Hệ thống tệp | 14.882 | 14.960,5 | +0,53% |

Chênh lệch dưới 1% trong hai mẫu nhỏ. Chưa đo được tác động lên FPS, độ trễ khung hình hoặc thời gian khởi động game thật. Cấu hình Full Driver bật đồng thời driver, dịch vụ, Desktop dùng chung, báo cáo HID và sự kiện chia sẻ. Ba phiên Genshin B3 trong bảng dùng cấu hình đã lưu, trong năm tùy chọn này chỉ bật báo cáo HID. Chưa có đối chứng Full Driver trên chính Genshin B3. Đề xuất giữ tùy chọn theo game cho tới khi có số đo thực tế.

## Kiểm thử và gói đã dựng

- Trên Vivo B2, cả hai lõi Engine và PC đạt 39/39 kiểm tra thông tin ổ đĩa và 72/72 kiểm tra đồng hồ trên mỗi kiến trúc x86 và x64. Xem [đồng hồ](R34-CLOCK.md) và [thông tin tệp](R34-VOLUME.md). Các thay đổi này vẫn chưa làm Genshin qua mốc 2301.
- Trên B2, cả hai chạy đạt 24/25 mục của bộ R32 khi tính cả mẫu đồ họa mặc định. Mẫu r32_gfx thoát 4 ở cấu hình mặc định và đạt khi chạy riêng với --fl110. Giữ riêng kết quả này. [Tài liệu D3D11](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/nf-d3d11-d3d11createdeviceandswapchain) phân biệt mức được yêu cầu và mức được thiết bị hỗ trợ. Hai lượt API của game chưa đi tới hàm tạo thiết bị.
- Hai gói B3 được dựng lại trong `D:\Vivo\docs\R34\B3-build`. Engine Debug có SHA-256 `f8f0bd2aa5eeb3b875f46697cd27c63ac63c49a9e4fe3f086d4f82bed794d5a7`. PC Release có SHA-256 `ee4e789bda860dc0c3a7b0fd69c60f58d24f07e388d89552208e6d198600dc57`. Thư viện native PC Release trùng B2. Cấu hình CMake loại đường đọc USB thử khỏi Release. Mỗi bộ kiểm thử Android Debug có 70 đạt, 1 bỏ qua, 0 lỗi. Việc mất kết nối ngăn chạy lại toàn bộ bộ kiểm thử Vivo trên B3.
- Bộ Python đạt 177/177 bài, gồm 9 bài mới về trạng thái gắn ổ và kiểm tra chứng cứ. Chạy lại báo cáo cục bộ bằng `python -B tools/r34_report.py ..\docs\R34` tại gốc kho. Công cụ đối chiếu kết quả đã ghi và tạo bản tổng hợp có mã băm. Biên nhận trực tiếp được kiểm trong lúc chạy, báo cáo ngoại tuyến chỉ có cờ đã xác nhận và log. Dùng `python -B -m unittest discover -s tools -p "test_*.py"` để chạy bộ kiểm thử Python.

## Thứ tự phát triển đề xuất

1. **Đưa Kho game lên đầu.** Dùng lại PlayActivity, cấu hình từng EXE, nhắc cấp quyền đọc và xử lý phiên đang chạy. Kiểm tra trên chính PC Release bằng OpenTTD từ lần cài sạch tới lúc chơi, lưu, thoát, mở lại mà không dùng ADB. Tách thử nâng cấp để bảo đảm giữ nguyên ổ C và dữ liệu lưu.
2. **Điều tra mốc khởi động Genshin.** Dùng cùng phiên bản game và cấu hình, tách mở EXE trực tiếp khỏi launcher. Kiểm tra bộ đếm biến môi trường rỗng và LastError trước theo [kế hoạch](R34-STARTUP-REVIEW.md). So sánh lỗi API công khai bằng mẫu độc lập trên Windows và Vivo. Giữ thông tin tài khoản, nội dung truyền qua mạng và cơ chế bảo vệ ngoài phạm vi đo. Dừng và liên hệ nhà phát hành nếu cần hỗ trợ chính thức.
3. **Hoàn thiện đồ họa.** Chạy cùng mẫu D3D11 trên Windows, Vigil và Winlator gốc nếu có. Kiểm tra ảnh chuẩn, kết quả tạo thiết bị, mức tính năng thực, swapchain, Present, khôi phục sau nền và chuyển hướng màn hình. Đo p50/p95 thời gian khung, RAM đỉnh, nhiệt và âm thanh qua 15 phút ở cảnh cố định. Xử lý FL11.1 theo [kế hoạch chuyên biệt](R31-FL111-Completion-Plan.md). Chỉ đưa D3D12 vào nhánh riêng khi có mẫu và bằng chứng phần cứng.
4. **Đo khả năng chơi.** Chốt trước danh sách và kịch bản Windows hợp lệ, gồm game 2D, 3D, x86, x64, có và không cần launcher. Tách đạt, lỗi, bị chặn và chưa thử. Với 20 game có đối chứng hợp lệ, cần ít nhất 19 game hoàn thành kịch bản để vượt 90%. Báo Genshin riêng. Số lần gọi API thành công không đo được tỷ lệ game chơi được.
