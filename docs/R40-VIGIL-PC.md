# Vigil PC · Chạy game Windows trực tiếp trên Android

31/12/2026 · Bản thử E2 · Vivo V2502A · [APK nội bộ](../../docs/R40/Vigil-PC-E2/Vigil-PC-1.0.1-E2-arm64.apk) · [Bằng chứng](../../docs/R40/Vigil-PC-E2/evidence.json) · [Kế hoạch nền tảng](R31.5.0-ANDROID-PC-PLAN.md)

## Quyết định cho sản phẩm

**Người chơi chỉ cần Vigil PC.** Khi đã thêm game, chạm thẻ để vào thẳng phiên toàn màn hình. Có thể giữ thẻ rồi chọn **Ghim ra màn hình chính** để Android tạo lối tắt nếu trình khởi chạy hỗ trợ. Khi mở từ biểu tượng, app vẫn kiểm tra đường dẫn, thư viện phụ thuộc và phiên đang chạy. [Android mô tả cách ghim](https://developer.android.com/develop/ui/views/launch/shortcuts/creating-shortcuts). Cần thử bước xác nhận trên launcher Vivo.

Hai gói Android được tạo từ [cùng dự án](../android/app/build.gradle.kts). Vigil PC chứa bộ chạy và lõi đồ họa. Vigil Engine dành cho nhà phát triển kiểm tra lỗi. Mỗi gói có vùng dữ liệu riêng. Giữ gói cũ nếu còn save hoặc cấu hình bên trong. Desktop vẫn hữu ích khi cần chạy trình cài đặt hoặc mở nhiều cửa sổ. Mỗi game có thể chọn ổ C mặc định hoặc một trong bốn ổ riêng. Dùng cùng ổ cho trình cài và game. Save ghi cạnh EXE vẫn phụ thuộc thư mục game.

| Nguồn game | Máy thực thi | Cách dùng |
|---|---|---|
| Bộ nhớ trong | Điện thoại | Thêm cả thư mục chứa EXE, DLL và dữ liệu. Chọn EXE chính hoặc launcher chính hãng. |
| USB OTG | Điện thoại | Giữ ổ cắm và quyền đọc. Đo thời gian đọc riêng với bộ nhớ trong. |
| PC cung cấp tệp qua cáp | Điện thoại | Thí nghiệm [R34](R34-DIRECT-PLAY.md) cần máy tính cấp tệp. Đường thử này thuộc Engine Debug. |
| Chơi từ xa | PC | [Moonlight](https://moonlight-stream.org/) nhận hình từ máy tính. Đây là phương án cho người đã có máy tính chạy game. |

**Vì sao một lần chạm vẫn cần lõi?** EXE Windows gọi các API và dùng mã máy khác ứng dụng Android ARM64. [Kho game](../android/app/src/main/kotlin/com/vigil/engine/PcHomeActivity.kt) chuyển thông tin game cho [Launch](../android/app/src/main/kotlin/com/vigil/engine/Launch.kt) và [PlayActivity](../android/app/src/main/kotlin/com/vigil/engine/PlayActivity.kt). Bộ nạp đọc EXE/DLL, bộ dịch chạy lệnh x86/x64 trên ARM64, lớp tương thích xử lý tệp, tiến trình, đầu vào, âm thanh. Direct3D đi qua Vulkan rồi ra màn hình Android. Một số game vẫn cần mạng hoặc dịch vụ của hãng. Để tạo bản Android gốc riêng cho từng tựa, cần quyền chuyển nền tảng, mã nguồn và tích hợp lại các phần phụ thuộc hệ điều hành.

## Claude và Gemini đang giải quyết phần nào

- [Kế hoạch của Claude ngày 25/12](PLAN-v1-vigil-desktop-one-windows-pc.md) hướng đến môi trường Windows trên điện thoại, quản lý cửa sổ và giao tiếp giữa các tiến trình. Giữ phần này để hỗ trợ launcher và game con. Người chơi có thể vào game trực tiếp qua Kho game.
- [Phân tích của Gemini ngày 29/12](RCA-v1-Genshin-0x8FD-And-HoYoPlay-Fix-Plan_gemini.md) tách lỗi tiến trình Genshin thoát sớm khỏi hiện tượng HoYoPlay chờ. Tài liệu dựa trên các bản cũ. Cần đo lại từng giả thuyết trên bản hiện tại. Chưa xác nhận được nguyên nhân của mã 2301.

Đây là nội dung các tệp trên đĩa. Chưa xác minh hoạt động trực tiếp của hai phiên trợ lý.

## Đối chiếu sản phẩm và dự án

| Nguồn đã mở | Điều rút ra cho Vigil | Cách kiểm chứng |
|---|---|---|
| [GameNative](https://gamenative.app/) | Thư viện game PC chạy cục bộ trên Android. Ưu tiên đường thêm game, chơi và mở lại. | Đếm thao tác từ màn hình chính đến cảnh chơi, kiểm tra chọn sai EXE và mất quyền. |
| [GameHub trên Google Play](https://play.google.com/store/apps/details?id=com.xiaoji.egggame&hl=en) | Tham khảo giao diện quản lý game và điều khiển. Chưa xác minh cơ chế thực thi của từng chế độ bằng mã nguồn. | Chỉ đưa vào so hiệu năng khi đã xác nhận cùng cơ chế chạy tại máy và cùng bản game. |
| [Winlator](https://github.com/brunodev85/winlator) | Xem cách Wine và Box86/Box64 phối hợp để chạy ứng dụng Windows trên Android. Dùng bản gốc làm đối chứng. | Cùng EXE, dữ liệu, độ phân giải, thiết bị và cảnh. Phân biệt [bản fork trong kho](R31-WINLATOR-MATRIX.md) với bản gốc. |
| [DXVK](https://github.com/doitsujin/dxvk) | Đối chiếu cách chuyển Direct3D 8 đến 11 qua Vulkan. | So kết quả bộ đệm, ảnh và thời gian dựng từng khung. Tách chi phí tạo shader lần đầu. |
| [Microsoft](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/nf-d3d11-d3d11createdevice) | Danh sách mặc định bắt đầu từ 11.0. Yêu cầu 11.1 phải được đưa vào danh sách. | Kiểm tra thứ tự yêu cầu và mức được trả về. Lưu kết quả tự kiểm theo thiết bị Vulkan. |

Các trang trên đã được truy cập trực tiếp ngày 31/12. [Danh sách địa chỉ](../../docs/R40/Vigil-PC-E2/sources.json) ghi trạng thái truy cập. Chưa có phép đo cùng điều kiện để xếp hạng Vigil và các ứng dụng khác.

## E2 đã chạy tới đâu

| Hạng mục | Kết quả | Phạm vi |
|---|---|---|
| Đồ họa Direct3D 11.1 | 324/324 lượt, gồm 162 Windows và 162 Vivo | 27 chương trình × 3 vòng × 2 trạng thái bộ nhớ đệm × 2 nền tảng. Chưa chứng minh hỗ trợ mọi tính năng hay mọi game. |
| [EXE kiểm thử](../../docs/R40/Vigil-PC-E2/full-check.json) | 11 bài × 2 nền tảng, 22/22 | Tệp, DirectInput, tiến trình con, registry, tính toán âm thanh, D3D9, D3D11, DLL/TLS. Chưa xác nhận chất lượng loa và tay cầm thật. |
| [Beacon Bay.exe trong APK](../../docs/R40/Vigil-PC-E2/verified.json) | Thử lại đúng tên trên Windows và Vivo, cả hai thoát 0 | Cùng mã băm với game mẫu đã thử. Bốn nhấp mô phỏng, hai nước giải màn đầu, ghi và đọc lại trạng thái tạm, bốn lần xuất khung, 64 mẫu điểm ảnh. |
| Android | 97 đạt, 1 bỏ qua trong mỗi cấu hình Engine Debug, PC Debug và PC Release | Bài rejectLinkedDrive phụ thuộc khả năng tạo liên kết tượng trưng trên Windows. |
| [OpenTTD 15.3 Windows x64](R38-VIGIL-PC.md) | C4 đã vào bản đồ và nạp lại ván trên Vivo | Bằng chứng từ bản cũ, chưa đo lại qua giao diện E2. |
| [Genshin PC và HoYoPlay](../../docs/R39/R39-VIGIL-PC.md) | Engine D3 chạy trực tiếp ba lần từ OTG, cả ba tự thoát 0x8FD trước màn hình đầu tiên | Chưa đăng nhập, chưa chơi được. Lượt Full Driver không thấy tạo cửa sổ chính hoặc thiết bị đồ họa. Chưa có căn cứ quy nguyên nhân cho GPU hay hệ thống bảo vệ. |

R39 D4 đạt 318/324. Cả sáu lượt trượt thuộc ref713 trên Vivo. E2 giữ thứ tự các mức ứng dụng yêu cầu và [ghi nhớ phép tự kiểm thành công](../engine/r39_caps.h) cho cùng thiết bị, nên yêu cầu thấp hơn vẫn đọc đúng mức tối đa đã xác minh. ref713 đạt 12/12. ref714 dùng [biến thể yêu cầu 11.1](../tools/ref714_111.cmd) ở cả hai tiến trình. Một phần ghi bộ nhớ của vertex shader dùng compute trên GPU thiếu chức năng tương ứng. Không dùng số lượt kiểm thử API để ước tính phần trăm game chơi được.

**Cách thử bản E2** · APK com.vigil.pc 1.0.1 (511) ký khóa debug, dùng nội bộ. Cùng tên gói và chứng chỉ với C4. E2 chưa được cài lên máy. Các phép đo E2 chạy thư viện lấy từ APK qua ADB, chưa đi qua màn hình ứng dụng. Mở **Kho game → Công cụ → Chơi thử Beacon Bay** sau khi cập nhật. Mục tiêu là bật sáng cả 16 ô. Chạm một ô sẽ đảo ô đó và các ô kề ngang dọc. Màn đầu có thể giải bằng ô hàng 2 cột 2 và hàng 3 cột 3. Kiểm tra lưu tạm chỉ có trong chế độ tự kiểm. [Mã nguồn](../engine/guest/r40_play.cpp) và [cách dựng](../tools/build_r40_play.cmd).

## Thứ tự triển khai đề xuất

1. **Kiểm tra đường chơi thực tế.** Dùng máy thử có bản sao save. Cập nhật từ C4, mở Beacon Bay qua menu, chạm hai ô, chuyển màn, ra nền và trở lại. Ghim OpenTTD, mở từ biểu tượng, lưu, thoát, nạp lại. Thử cả khi rút ADB. Xác nhận không mở hai phiên khi chạm liên tiếp.
2. **Xác nhận một game 3D có đối chứng.** Chọn game Windows Direct3D 11 có quyền sử dụng, chạy cùng phiên bản và cảnh trên Windows và Vivo. Đạt khi vào được cảnh điều khiển, có hình và tiếng, chơi 15 phút, lưu và nạp được nếu game hỗ trợ. Ghi thời gian đến cảnh đầu, thời gian khung hình trung vị, p95, p99, RAM và nhiệt độ. Tách bộ nhớ trong với OTG.
3. **Đo các điểm nghẽn.** Ưu tiên lỗi xảy ra trước khi khởi tạo đồ họa. Đối chiếu tiến trình cha và con, thư mục làm việc, DLL, quyền tệp và log chính thức của game. Với Genshin giữ nguyên tệp và cơ chế bảo vệ của hãng. Chỉ công nhận mốc đăng nhập nếu chính cửa sổ game hiển thị ổn định 60 giây.
4. **Kiểm tra độ phủ.** Chốt trước 20 game sử dụng hợp lệ, có x86/x64, D3D9/11 và nhiều loại launcher. Chạy đối chứng Winlator gốc, thêm một máy Adreno. Tính cả ca chưa thử và bị chặn. Muốn vượt 90% trong mẫu này cần ít nhất 19/20 đạt tiêu chí chơi. Ghi kết quả riêng cho từng máy và từng game.
5. **Phát hành sau khi kiểm chứng.** Tách chữ ký và số phiên bản phát hành khỏi bản thử. Xác minh đường cập nhật, sao lưu và khôi phục save. Công bố danh sách game theo trạng thái mở được, vào cảnh, chơi ổn định và lỗi đã biết.

### Hồ sơ kỹ thuật

Trong D:/Vivo/docs/R40/E2 có gradle.log, strict-recheck.json, strict với báo cáo gốc, full-check với kết quả kiểm thử và verified với lượt chạy đúng tên. Lần đầu thử tên có khoảng trắng trong spaced-out đã qua bên trong game nhưng bộ đọc nhật ký phân biệt hoa thường. Đã sửa [công cụ](../tools/r32_parity.py) và chạy lại cả hai bộ. Cảnh báo đọc tham số Mali có trong log ở một số lượt. Kết quả đọc điểm ảnh và mã thoát vẫn đạt.
