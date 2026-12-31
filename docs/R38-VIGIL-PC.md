# Vigil PC · Chơi game Windows trực tiếp trên Android

31/12/2026 · Vivo V2502A · Bản thử C4 · [Dữ liệu đối chiếu](R38-C4-evidence.json) · [Kế hoạch kiến trúc và nguồn tham khảo](R31.5.0-ANDROID-PC-PLAN.md)

**Vigil PC đã mở thẳng Kho game.** Trên Vivo, OpenTTD 15.3 bản Windows x64 chạy từ bộ nhớ trong, tạo được bản đồ, lưu, thoát và nạp lại sau khi cập nhật. Genshin Impact bản Windows trên OTG khởi chạy được tiến trình rồi tự đóng trước màn hình đầu tiên. Chưa có cơ sở để công bố tỷ lệ game chơi được.

## Mở game trên máy đã cài

1. Mở **Vigil PC → + Thêm game → Thư mục game**. Nếu máy dùng tiếng Anh, chọn **Game library → + Add game → Game folder**.
2. Chọn thư mục chứa cả EXE và dữ liệu kèm theo. Chọn EXE chính nếu có nhiều tệp. Với game cần launcher, giữ điểm vào mà nhà phát hành hỗ trợ. Khi trình chọn tệp chỉ cấp một EXE, Vigil cho phép chọn lại thư mục. Nếu ứng dụng yêu cầu chép dữ liệu, xem dung lượng trống trước khi đồng ý.
3. Chạm thẻ **Chơi ngay**. Trên Vivo đã có thẻ **Openttd**. Trong game chọn **Load Game → Unnamed, 1950-03-09.sav → Load**. Ván đang tạm dừng. Chạm biểu tượng tạm dừng góc trên trái để chạy tiếp.
4. Nhấn Quay lại để mở điều khiển và đóng chương trình khi đã lưu. **Công cụ** vẫn cho phép dùng Desktop. Giữ các phiên đang chạy và thiết lập cửa sổ riêng của từng game.

### Vì sao lại có hai ứng dụng?

[Gradle](../android/app/build.gradle.kts) đóng gói cùng mã lõi thành hai gói với dữ liệu riêng. Người chơi chỉ cần **Vigil PC** (com.vigil.pc). **Vigil Engine** (com.vigil.engine) dành cho thử nghiệm và đo lỗi. Không cần bật Engine trước. Cấu hình, ổ C và dữ liệu riêng của hai ứng dụng không tự đồng bộ. Trong bài OpenTTD, game lưu ở thư mục của chính nó.

[PcHomeActivity](../android/app/src/main/kotlin/com/vigil/engine/PcHomeActivity.kt) dùng [HomeLaunch](../android/app/src/main/kotlin/com/vigil/engine/HomeLaunch.kt) để kiểm tra phiên, rồi mở [PlayActivity](../android/app/src/main/kotlin/com/vigil/engine/PlayActivity.kt) ở chế độ toàn màn hình. Desktop phục vụ trình cài đặt, công cụ và chương trình chạy cửa sổ. [LibraryUi](../android/app/src/main/kotlin/com/vigil/engine/LibraryUi.kt) xử lý quyền đọc và chọn EXE. Thẻ trong kho chỉ cho biết đã thêm đường dẫn.

| Dữ liệu đặt ở đâu | Máy thực thi EXE | Cần PC khi chơi | Đã kiểm chứng |
|---|---|---|---|
| Bộ nhớ điện thoại | Vivo | Không cần PC để dựng hình | OpenTTD vào bản đồ và nạp lại |
| Ổ OTG | Vivo | Không cần PC để dựng hình | Genshin tự đóng sớm |
| Máy tính cung cấp một phần tệp qua USB | Vivo | Có | [Thí nghiệm riêng R34](R34-DIRECT-PLAY.md) trong Engine Debug. PC Release C4 không chứa đường thử này |
| Chơi từ xa như [Moonlight](https://moonlight-stream.org/) | PC | Có | Mô hình tham khảo, chưa triển khai trong đường chơi trên |

ADB gửi thao tác, chụp màn hình, cài bản cập nhật và thu số đo trong bài thử. Điện thoại tự nạp EXE, dịch mã x86/x64 sang ARM64, xử lý API Windows và xuất hình. Đây là lớp tương thích chạy tệp Windows. Việc biên dịch lại một game thành ứng dụng Android riêng cần mã nguồn và quyền phù hợp.

## Hướng phát triển và tài liệu trong thư mục

- [Claude](PLAN-v1-vigil-desktop-one-windows-pc.md) đề xuất một môi trường Windows dùng chung, quản lý cửa sổ và liên lạc giữa tiến trình. Giữ các phần này dưới mục Công cụ, đưa việc chọn game lên đầu.
- [Gemini](RCA-v1-Genshin-0x8FD-And-HoYoPlay-Fix-Plan_gemini.md) phân biệt lỗi chờ của HoYoPlay và mã thoát của tiến trình game. Cần theo dõi cả hai tiến trình độc lập. Các giả thuyết về luồng và môi trường chưa giải thích được mã 2301.
- Đây là kết luận từ tài liệu và mã nguồn trên đĩa. Chưa xác nhận hai trợ lý đang hoạt động trực tiếp.

| Tham khảo | Áp dụng cho Vigil | Bằng chứng cần có |
|---|---|---|
| [GameNative](https://github.com/utkarshdalal/GameNative) | Thẻ game, hồ sơ từng tựa và trạng thái tương thích theo thiết bị | Đánh dấu riêng đã thêm, đã chạy, đã chơi và lỗi |
| [Winlator](https://github.com/brunodev85/winlator/blob/v11.3.0/README.md) và [Box64](https://github.com/ptitSeb/box64) | Giữ bộ dịch của Vigil. Đối chiếu cách thiết lập từng game và chi phí dịch mã | Cùng điện thoại, EXE, dữ liệu, cảnh, nhiệt độ, độ phân giải và chế độ nguồn |
| [DXVK](https://github.com/doitsujin/dxvk) | So ảnh Direct3D và chi phí dịch sang Vulkan bằng cùng mẫu | Ảnh đọc ngược, shader, thời gian khung và lỗi khi tạo thiết bị |
| [GameHub](https://play.google.com/store/apps/details?id=com.xiaoji.egggame&hl=en) | Học cách trình bày thư viện và hỗ trợ tay cầm, ghi rõ máy nào chạy game | Trang ứng dụng có mô tả chơi đám mây. Chưa xác minh kiến trúc mọi phiên bản |

Chưa có phép đo đối đầu Winlator gốc hoặc GameHub trên cùng Vivo. Bản VigilPC cũ dựa trên dự án khác phải ghi riêng. [Bảng so sánh Windows và Vivo](R32-SO-SANH.md) nêu giới hạn phần cứng. Đã kiểm tra lại các trang dự án và tài liệu kỹ thuật qua HTTP trực tiếp khi công cụ duyệt web trả 404. GitHub giới hạn lượt đọc trang Winlator. Đã mở lại [README gốc của bản 11.3.0](https://raw.githubusercontent.com/brunodev85/winlator/v11.3.0/README.md). Đối chiếu [khảo sát R34](R34-DIRECT-PLAY.md).

## Thực nghiệm OpenTTD

Bản PC Release C2 tạo ván mới, tạm dừng và lưu **Unnamed, 1950-03-09.sav**. Sau khi đóng game, dừng ứng dụng và cập nhật tại chỗ lên C4, thẻ game vẫn còn. C4 mở lại một tiến trình mới từ thẻ. Cửa sổ nạp báo bản đồ 256 × 256, tháng 3/1950. Sau khi nạp, ngày 9/3, số dư £99.616 và trạng thái tạm dừng khớp với ảnh trước khi đóng. Bỏ tạm dừng, thời gian tiến đến 24/3. Cả tệp cũ ngày 16/1 và tệp mới giữ nguyên SHA-256 sau phép thử.

| Cảnh, mỗi lượt 20 giây | Khung được Android trình bày | Trung bình mỗi giây | P95 khoảng cách khung | Khoảng dài nhất |
|---|---:|---:|---:|---:|
| Menu C2 | 1.181 | 59,05 | 16,563 ms | 314,666 ms |
| Bản đồ chạy C2 | 1.200 | 60,00 | 16,563 ms | 33,124 ms |
| Bản đồ chạy lại C4 | 1.201 | 60,05 | 16,564 ms | 33,127 ms |

Nguồn là dấu thời gian SurfaceFlinger theo [phương pháp R38](R38-MEASURE.md). Góc nhìn đứng yên trong khi mô phỏng chạy. Android có thể trình bày nhiều khung trùng nội dung. Khoảng giữ khung dài nhất ở menu là 314,666 ms. Chưa thử một phiên dài 15 phút, âm thanh, tay cầm vật lý hay toàn bộ quy trình trên máy cài sạch và rút ADB. Không suy từ mẫu 20 giây sang hiệu năng game 3D khác. C4 có thay đổi về [tần số hiển thị](../android/app/src/main/kotlin/com/vigil/engine/DisplayCadence.kt), [tay cầm](../android/app/src/main/kotlin/com/vigil/engine/ControllerState.kt) và [cache JIT](R38-JIT.md). Hai mẫu jit_trim và jit_index chạy trên ARM64 Vivo đều báo OK.

## Genshin Impact PC

**Vigil PC Release C4.** Chọn thư mục trên OTG và chọn GenshinImpact.exe. Khi chạm thẻ, ứng dụng vào PlayActivity. Mẫu đầu thấy tiến trình ở 0,83 giây sau thao tác. Mẫu ở 5,20 giây đã về Kho game. Hộp thoại báo game tự đóng sau 3 giây. Hai khoảng thời gian dùng điểm bắt đầu khác nhau. Không đọc được mã thoát từ hộp thoại này.

**Engine Debug.** Ba lượt C1 và hai lượt C4 trên OTG đều ghi mã thoát Windows 2301 (0x000008FD). C4 gồm một lượt có bộ đếm API và một lượt tắt lịch sử. Cả hai đều để tệp tạm nội bộ. Bộ chạy không yêu cầu đóng tiến trình. Lượt có bộ đếm ghi 22 lần nạp thư viện thành công, 2 lần đăng ký chờ thành công, 67 truy vấn biến môi trường không tìm thấy, 2 truy vấn luồng trong đó 1 thành công. Số lần tạo cửa sổ cấp cao và vào API tạo thiết bị đồ họa được theo dõi đều bằng 0.

Chưa có diễn giải chính thức cho mã thoát này. Việc có tệp driver trong thư mục, một truy vấn luồng sai kích thước hoặc 67 lần tìm biến không có giá trị chưa xác định được nguyên nhân. Không dùng giới hạn 11.1 để giải thích lỗi xảy ra trước khi game gọi tạo thiết bị. [Đối chiếu Genshin](R34-STARTUP-REVIEW.md) và [hồ sơ hỗ trợ](R31-Genshin-Support.md) lưu các mốc trước.

## Chi phí khởi động mẫu thử

Sáu cặp chạy B3 và C3 xen kẽ trên Vivo. Trung vị toàn lượt do công cụ trên PC ghi, gồm chi phí ADB, tạo tiến trình và chạy chương trình.

| EXE thử | B3 | C3 |
|---|---:|---:|
| CPU x64 | 266 ms | 266 ms |
| CPU x86 | 266 ms | 250 ms |
| Tệp x64 | 265 ms | 289 ms |
| Tệp x86 | 265 ms | 297 ms |

Hai bài tệp chậm hơn ở C3. Phép đo chưa tách thời gian ADB, bộ nhớ đệm và I/O của chương trình. Chưa kết luận tăng tốc ở C4. Kết quả gốc ở D:/Vivo/docs/R38/real/C3old0…5 và C3new0…5.

## Chất lượng bản tích hợp

| Hạng mục | Kết quả và giới hạn |
|---|---|
| 34 mẫu Win32 | Mỗi gói có một bộ đạt 68/68 lượt, gồm 34 trên Windows và 34 trên Vivo. Một lượt trong bộ Engine ban đầu và một lượt lặp riêng trên PC mất kết nối ADB trước khi EXE chạy. Lưu riêng các log lỗi kết nối. Đã chạy lại trọn bộ Engine |
| Bộ nạp DLL và chờ luồng R36 | Mỗi kiến trúc x86 và x64 trên từng gói đạt 370 kiểm tra nạp và 229 kiểm tra chờ |
| Direct3D ở mức 11.0 | Hai gói vượt bài cơ bản 12.395 pixel. Mẫu mở rộng u1 khớp 25 từ dữ liệu. Mẫu adjacency đạt 1.120 và structured đạt 96 kiểm tra. u1 là phép thăm dò riêng của Vigil, xem [đối chứng Windows](R37-VALIDATE.md) |
| Direct3D ở mức 11.1 | Các yêu cầu nghiêm ngặt trả 0x887A0004. Nhật ký required=511, native=509, missing=2. [Mã chọn cấp thiết bị](../engine/nt_d3d11.c) xác định thiếu vertexPipelineStoresAndAtomics. Xem [Vulkan](https://docs.vulkan.org/refpages/latest/refpages/source/VkPhysicalDeviceFeatures.html) và [bảng mức Direct3D](https://learn.microsoft.com/en-us/windows/win32/direct3d11/overviews-direct3d-11-devices-downlevel-intro). Giữ 11.0 |
| Công cụ và Android | 192/192 bài Python. Mỗi biến thể Debug có 86 đạt, 1 bỏ qua khi thử tạo liên kết tượng trưng, 0 lỗi. Gradle dựng được Engine Debug, PC Debug và PC Release |

### Ưu tiên tiếp theo

1. **Genshin khởi động.** Dùng cùng EXE, dữ liệu đầy đủ và phiên bản trên Windows và Vivo. Tách các lượt mở trực tiếp và qua launcher chính hãng. So sánh mốc mở tệp, thư mục làm việc, tạo tiến trình và cửa sổ bằng API công khai. Chỉ sửa sai khác lặp lại với mẫu độc lập. Mốc tiếp theo là giao diện game thật duy trì 60 giây. Tôn trọng cơ chế bảo vệ và dừng trước thao tác tài khoản.
2. **Chơi tại chỗ.** Cài sạch trên thiết bị thử riêng, rút ADB, thử thêm thư mục từ bộ nhớ trong và OTG. Kiểm tra chuyển nền, thiếu ổ, tiếp tục phiên, lưu, cập nhật, âm thanh và tay cầm trong 15 phút. Xử lý lần khựng ở menu bằng đo lặp cùng cảnh.
3. **Đồ họa.** Giữ đường 11.0 hoạt động. Thử 11.1 trên GPU có tính năng còn thiếu. Đối chiếu tạo thiết bị, dữ liệu ghi bởi shader, kiểm tra 64 UAV đồng thời và kết quả hình trước khi nâng cấp. Lượt 11.1 bị chặn vẫn tính là chưa đạt.
4. **Độ phủ.** Chốt trước 20 game có đối chứng hợp lệ trên Windows, gồm x86/x64, các API đồ họa và launcher. Mỗi game phải vào cảnh, điều khiển, có âm thanh, chơi ổn định 15 phút, lưu và nạp lại khi hỗ trợ. Cần ít nhất 19/20 để vượt 90% trong bộ này. Giữ cả ca bị chặn và chưa thử trong mẫu số. Đánh giá Genshin riêng.

## Hồ sơ cục bộ

- Thư mục D:/Vivo/docs/R38/Vigil-PC-C4 chứa bản thử, [trang tổng hợp](../../docs/R38/Vigil-PC-C4/index.html), ảnh, SHA-256 và dữ liệu đối chiếu. Bản PC Release 1.0.1 (511) ký bằng khóa debug theo cấu hình dự án, chỉ dùng để thử nội bộ. Bản Engine Debug có mã 675. Không phát hành lên kho ứng dụng.
- D:/Vivo/docs/R34/morning/C4 giữ log Gradle, kết quả Win32, ảnh và thư mục game chứa nhật ký hai lần chạy. C2 giữ ảnh trước và sau cập nhật. D:/Vivo/docs/R38/real giữ các tệp đo khung hình. Lịch sử thử R34 về nguồn dữ liệu qua USB độc lập với các lượt OTG ở đây.
- [Bằng chứng](R38-C4-evidence.json) ghi mã băm APK, EXE, tệp nguồn chính, ảnh và báo cáo từng nhóm. Đây là mã băm kiểm tra nhất quán, không xác nhận nhà phát hành. Ảnh minh họa lấy từ màn hình máy thử.
