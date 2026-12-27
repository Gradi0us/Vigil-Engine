# Vigil Engine 2.0 — Kế hoạch tương thích game Windows trên Android ARM64

Ngày lập 27/12/2026 · Bản đề xuất, chưa phải cam kết phát hành. 2.0 là phiên bản kế hoạch. Mã nền gồm Vigil Engine 1.0-rc nhánh may-that/vivo tại 311bb09 kèm thay đổi cục bộ và Vigil PC nhánh r12/engine5 tại 97cd5e8.

## 1. Quyết định kiến trúc

Mục tiêu của người chơi là chọn EXE hoặc bộ cài, cài một lần, chơi, lưu rồi mở lại được. Không cần PC, ADB hay chọn thủ công Wine, GPU và biến môi trường. Mục tiêu kỹ thuật là tăng số game hoàn thành trọn chu trình đó, giữ chất lượng hình ảnh và giảm chi phí trên đường chạy phổ biến.

1. Giữ Vigil Engine làm mặc định. Giữ đường chạy cũ làm đối chứng khi bản đóng gói có hỗ trợ. Không đổi backend giữa phiên. Không làm Windows VM theo yêu cầu trước.
2. Dùng chung một Desktop và ổ C cho người chơi. Cô lập cache, cấu hình tương thích và thay đổi của bộ cài theo ứng dụng. Không nhân bản toàn bộ game. Luôn bảo vệ save khi quay lui.
3. Phân biệt ba loại dịch vụ. Dịch vụ EXE chạy trong môi trường Windows của engine. Thiết bị do engine triển khai có tên và khả năng công khai. Driver nhị phân chỉ vào tiến trình thử riêng sau khi qua kiểm tra khả năng. Không nạp mã Windows vào kernel Android.
4. Giữ mọi chức năng thử nghiệm sau công tắc riêng. Game không dùng driver không khởi động tiến trình driver, không tạo hàng đợi, không quét thư mục liên tục và không chèn kiểm tra vào từng lệnh JIT, lần vẽ hay khung âm thanh.
5. Với game cần thành phần kernel, DRM hoặc xác thực do nhà phát hành quản lý, chỉ dùng đường chạy được hỗ trợ. Nếu yêu cầu nằm ngoài mô hình này, ghi rõ giới hạn và giữ game trong báo cáo. Không giả trạng thái chạy, giả kết quả xác thực hoặc sửa tệp bảo vệ.

## 2. Đường cơ sở và điểm cần sửa ngay

| Khu vực | Bằng chứng hiện tại | Hệ quả |
|---|---|---|
| Nhật ký mã | Thư mục làm việc có mã D1–D7 và Desktop chưa nằm hết trong commit nền | Chụp manifest, danh sách tệp, diff, SHA-256 APK và ELF trước khi so A/B. Không lấy tên build 76 làm định danh duy nhất |
| D1 | engine/nt_core_sec.h và nt_driver_scm.h lưu cục bộ 32 dịch vụ, 128 handle. CreateService kiểm tra đường dẫn nhưng chưa lưu cấu hình đầy đủ. DRV_START trả 50 | Chưa thể chia sẻ giữa launcher, tiến trình con và lần mở sau |
| D2–D4 | engine/nt_driver_io.h và nt_driver_queue.h chỉ phục vụ VigilLabEcho khi bật VIGIL_DRIVER_LAB. 32 yêu cầu trên mỗi lần mở, bộ đệm thử tối đa 4 KiB | Chưa có thiết bị do driver nguyên bản tạo. Hết hạn chờ của ứng dụng khác với hủy I/O |
| D5 | engine/nt_core_ext.h trả 0xC0000061 cho NtLoadDriver và NtUnloadDriver. Đường NT thử chỉ đồng bộ, chưa nhận APC hoặc LAB_HOLD | Chưa có trình thực thi kernel Windows |
| D6 | tests/run_driver_guest.sh chạy EXE x64 và VigilBind.dll. VigilEcho.sys dùng MinGW và header KMDF 1.15, phụ thuộc provider riêng | Năm dấu PASS chưa chứng minh DriverEntry của tệp WDK độc lập đã chạy |
| D7 | Lượt trước ghi nhận 527 JVM đạt, 12 bỏ qua, 29 thư viện qua kiểm tra căn chỉnh. Có bài tranh chấp 2.048 yêu cầu | Chưa chứng minh chạy ổn trên thiết bị trang 16 KiB, chưa có số đo FPS của thay đổi D1–D7 |
| Đồ họa và bộ nhớ | README báo Elden Ring khoảng 22–23 FPS trên một Vivo. Năm lần mở có ASTC. Một lượt dùng 16,3 GB toàn máy khi chạm hạn mức ghi cũ | Không quy kết riêng cho một tối ưu. Phải thử cả khi hết ngân sách ghi, đo RAM riêng và toàn máy |

Các số liệu trên là hồ sơ trước đây. Chưa chạy lại trong lần lập kế hoạch. Danh sách CON-THIEU ngày 24/12 là nguồn giả thuyết. Đối chiếu từng mục với mã và phép thử mới, nhất là ASTC. Không lấy số tên API đã đăng ký làm tỷ lệ game chạy được.

## 3. Định nghĩa một game chạy được

Đơn vị đo là bộ gồm game, phiên bản, loại bản cài, launcher, thiết bị, bản hệ điều hành, driver GPU, backend, cấu hình và hash APK. Khóa bộ mẫu trước khi đo. Báo riêng từng máy và tổng hợp theo game, không đếm 10 lần chạy một game thành 10 game.

| Mức | Bằng chứng tối thiểu |
|---|---|
| L0 | Định dạng, kiến trúc, đường dẫn, dung lượng, phụ thuộc và quyền đọc được nhận diện |
| L1 | Cài hoặc nhập thành công, mở lại thư viện không mất game |
| L2 | EXE đúng và tiến trình con hoạt động, launcher chuyển quyền đúng |
| L3 | Menu có hình hợp lệ, thao tác tạo thay đổi dự kiến, âm thanh hoạt động nếu có |
| L4 | Vào cảnh chơi thực, di chuyển, camera, tương tác và tải cảnh tiếp theo |
| L5 | Chơi 30 phút, không treo, crash, LMK, lỗi hình hoặc input nghiêm trọng. Lưu, thoát sạch, mở lại và xác minh tiến trình chơi được giữ |
| L6 | Đạt L5 trong ba lượt độc lập, gồm ít nhất một lượt cache lạnh và một lượt cache ấm. Đạt ngân sách hiệu năng của nhóm game đã công bố |

Game không có save dùng bài kiểm tra tương đương như cấu hình và hoàn thành trận. Game online phải kiểm chứng phiên chơi hợp lệ. Nếu chưa có tài khoản hoặc quyền kiểm thử thì để chưa xác minh. Đếm Present, FPS HUD hay tiến trình sống chỉ là tín hiệu phụ.

- Tỷ lệ chơi được = số game đạt L5 trở lên / toàn bộ danh sách đã khóa. Báo kèm số L6, bị chặn, chưa thử và lỗi công cụ. Ví dụ 7 đạt, 1 bị chặn, 2 chưa thử là 7/10.
- Có thể công bố thêm tỷ lệ riêng cho nhóm không yêu cầu thành phần ngoài phạm vi. Không dùng tỷ lệ nhóm thay số tổng.
- Mốc 90% chỉ xét khi 90/100 game đã định trước đạt L5 trên cấu hình được nêu. Không suy rộng cho mọi thiết bị hoặc mọi game. Đánh giá đa thiết bị yêu cầu báo riêng từng tổ hợp và tỷ lệ giao nhau.
- Tách mục tiêu 60 FPS khỏi trần 60 FPS. 30 FPS tương ứng 33,3 ms mỗi khung, 60 FPS tương ứng 16,7 ms. Báo FPS thật, 1% low, p95/p99 thời gian khung và độ trễ thao tác. Không tính khung tạo thêm vào FPS gốc.

## 4. Luồng chạy chung

    Thư viện / Desktop → kiểm tra phụ thuộc → cấu hình theo khả năng
        → quản lý phiên → launcher → game → xác nhận L3/L4/L5
        ├─ PE, CPU x86/x64, bộ nhớ và đồng bộ ARM64
        ├─ NT, Win32, COM, registry, dịch vụ và IPC
        ├─ Direct3D, Vulkan, OpenGL, video, âm thanh và input
        ├─ ổ C, bộ cài, save, SSD và bộ nhớ đệm
        └─ khi cần → tiến trình thử driver riêng → thiết bị → hàng đợi I/O

Trước khi khởi chạy, đọc metadata EXE, DLL thường và delay-load, kiến trúc, manifest, phiên bản runtime và quyền truy cập thư mục. Đối chiếu thêm lỗi tải động lúc chạy. Không quét toàn bộ hàng trăm GB mỗi lần mở. Lưu kết quả theo phiên bản, kích thước và dấu sửa đổi. Đổi bản game, GPU, hệ điều hành hoặc engine thì xác nhận lại phần liên quan.

Mỗi quyết định chọn backend cần ghi lý do, khả năng đã kiểm chứng, khả năng còn thiếu và đường quay lui. Chỉ tự thử lại một lần nếu chưa vào game và chưa thay đổi dữ liệu người chơi. Không tự lặp đăng nhập, cài đặt, thanh toán hoặc ghi save. Nếu thiếu thành phần thì hiển thị tên, bước lỗi và cách xử lý hợp lệ.

## 5. Nhánh P0 chuyên sâu cho driver Windows

### D0 — Đóng băng bằng chứng trước khi mở rộng

- Tách commit Desktop, SCM, thiết bị thử và kiểm thử. Chụp trạng thái của cả hai repo, công cụ build, thư viện phân phối và các cờ thực sự bật. Tạo lại bản gốc và bản thử từ thư mục sạch.
- Dùng phần mềm tự viết để ghi kết quả Windows 11 x64, bao gồm mã trả về, LastError khi có ý nghĩa, NTSTATUS, số byte, thứ tự sự kiện, quyền và thời điểm giải phóng. So với Vigil cùng đầu vào. Không so địa chỉ hay PID tuyệt đối.
- Với Genshin, phân tách HoYoPlay và EXE chính. Thu lần lỗi đầu tiên có thể tái hiện, tiến trình, bước, mã lỗi và phụ thuộc. Không suy ra cứ có tên WDFLDR.SYS là thiếu một DLL hay game chắc chắn cần đúng một phiên bản KMDF.
- Đạt khi có báo cáo tái hiện lỗi và bài thử tối thiểu trên cả hai môi trường, hoặc ghi rõ phần chưa có máy đối chứng. Không gộp log Wine cũ với lỗi Vigil Engine mới.

### D1 — SCM thật cho nhiều tiến trình, ưu tiên dịch vụ EXE

1. Đưa quyền sở hữu dữ liệu dịch vụ về phiên Desktop. Bản ghi có tên, loại, đường dẫn đã chuẩn hóa, đối số, chế độ khởi động, phụ thuộc, quyền, trạng thái và mã thoát. Ghi thay đổi nguyên tử, kiểm tra phiên bản lược đồ, phục hồi sau ngắt điện.
2. Tách handle quản lý, handle dịch vụ và đối tượng tiến trình. Gắn thế hệ cho handle, kiểm quyền mở, truy vấn, thay đổi, chạy, dừng, xóa. Từ chối handle cũ hoặc sai phiên.
3. Bổ sung QueryServiceConfig, EnumServicesStatusEx, ChangeServiceConfig, ControlService, StartServiceCtrlDispatcher, RegisterServiceCtrlHandlerEx, SetServiceStatus và thông báo trạng thái theo nhu cầu kiểm thử. Kiểm cả ANSI, Unicode và kích thước buffer.
4. Triển khai STOPPED → START_PENDING → RUNNING → STOP_PENDING → STOPPED, mã lỗi khi khởi động thất bại, checkpoint và wait hint. Phát hiện phụ thuộc vòng. Xóa trì hoãn tới khi dịch vụ dừng và hết người giữ handle.
5. Chỉ chuyển RUNNING khi dịch vụ thật xác nhận. Dịch vụ driver chưa có backend trả lỗi rõ. Không dùng kết quả của thiết bị Echo thay thế.

**Nghiệm thu** — Hai EXE độc lập tạo, mở, truy vấn, dừng và xóa cùng dịch vụ. Thử tiến trình chết giữa chừng, mở lại Desktop, quyền thiếu và 1.000 vòng tạo/xóa không rò handle. Game không dùng dịch vụ không phải đợi SCM khởi động.

### D2 — Mô hình thiết bị, tên và quyền

- Chuẩn hóa namespace thiết bị, liên kết DOS, đối tượng file theo lần mở và quyền chia sẻ. Tách bảng đăng ký thiết bị khỏi bộ mã riêng của Echo. Tên trùng hoặc tên không tồn tại phải trả lỗi đúng.
- Mỗi lần mở có quyền, tham chiếu, trạng thái đóng và danh sách yêu cầu riêng. DuplicateHandle và kế thừa phải giữ đúng vòng đời. Phân biệt cleanup của lần mở cuối với giải phóng đối tượng cuối.
- Chỉ định tuyến IOCTL khi đúng loại đối tượng, đúng thiết bị và có quyền. Cùng mã IOCTL trên thiết bị khác phải tiếp tục đi đường cũ. Không ánh xạ tùy ý sang thiết bị vật lý Android.
- Bắt đầu từ engine/nt_core.c, nt_obj.h, nt_driver_io.h và nt_them_nhan2_inf.c. Kiểm lại các tệp thông thường, ổ đĩa, named pipe, socket và tay cầm.

**Nghiệm thu** — Hai thiết bị, bốn tiến trình, mở độc quyền và chia sẻ, đóng chéo, nhân đôi handle, thay tên, gỡ và mở lại. Không trả dữ liệu giữa hai thiết bị. Không còn phụ thuộc vào chuỗi VigilLabEcho trong file_open của bản phát hành.

### D3 — I/O có vòng đời rõ ràng

- Xây một mô hình yêu cầu dùng chung cho DeviceIoControl, NtDeviceIoControlFile, ReadFile và WriteFile. Trạng thái tạo, xếp hàng, đang xử lý, yêu cầu hủy, hoàn tất, thu hồi. Mỗi yêu cầu có mã phiên, mã lần mở, chủ sở hữu, số byte và trạng thái kết thúc.
- Làm METHOD_BUFFERED trước. Kiểm quyền, kích thước, tràn số, trường hợp đầu vào và đầu ra trùng nhau, buffer rỗng, trả thiếu và mã lỗi từng API. Phương thức khác chỉ bật khi đã kiểm chứng đủ vòng đời bộ nhớ.
- Hỗ trợ hoàn tất ngay và chờ, OVERLAPPED, IO_STATUS_BLOCK, event, IOCP, APC có điều kiện. Phải bảo đảm dữ liệu, số byte và trạng thái đã sẵn sàng trước khi đánh thức bên nhận. Không giữ khóa hàng đợi khi gọi callback.
- Thay mảng dịch chuyển tuyến tính khi có bằng chứng nghẽn. Thử hàng đợi vòng và danh sách rảnh có giới hạn. Ghi số lần đầy, bộ nhớ đỉnh và p99. Không tăng hàng đợi vô hạn để giấu kẹt.

**Nghiệm thu** — Cùng bộ dữ liệu cho Win32 và NT, đồng bộ và bất đồng bộ, so byte, trạng thái, số lần hoàn tất với Windows. Gửi tải 1, 8, 32, 64 và vượt giới hạn. Trả lỗi hữu hạn khi quá tải.

### D4 — Hủy, timeout và khôi phục

- CancelIo theo luồng, CancelIoEx theo yêu cầu hoặc toàn handle, NtCancelIoFile và NtCancelIoFileEx. Chọn duy nhất một bên được hoàn tất khi trả kết quả, hủy và đóng xảy ra đồng thời.
- Timeout của lệnh chờ không tự hủy I/O. Hạn xử lý riêng chỉ áp dụng nếu hợp đồng thiết bị quy định. Dùng đồng hồ đơn điệu. Khi Android tạm dừng, phân biệt thời gian host bị đóng băng với thời gian xử lý thực.
- Giữ tham chiếu tới sự kiện và vùng nhớ hợp lệ đến khi hoàn tất. Kiểm tra tái sử dụng handle, tiến trình chết, callback lồng nhau và mở lại phiên. Không ghi vào vùng nhớ đã giải phóng.
- Mô phỏng tiến trình dịch vụ chết trước, trong và sau khi trả dữ liệu. Thu hồi theo thế hệ, trả lỗi cho người chờ, không tự chạy lại thao tác ghi chưa biết kết quả.

**Nghiệm thu** — Giữ bài 2.048 yêu cầu làm kiểm tra nhanh. Bổ sung một triệu yêu cầu hỗn hợp, ít nhất 100 lần lỗi tiến trình, ASan/UBSan và kiểm tra tranh chấp trên nền tảng hỗ trợ. Không hoàn tất kép, không kẹt và không tăng số handle sau khi hàng đợi rỗng.

### D5 — NT và môi trường thực thi driver giới hạn

- Tách hai hợp đồng. API Nt/Zw cho ứng dụng phải so kết quả với Windows. Runtime driver mẫu phải có mô hình đối tượng, bộ nhớ, đồng bộ, thời gian và I/O riêng. Thành công của lớp thứ nhất không chứng minh lớp thứ hai.
- Lập bảng import từ các driver mẫu do dự án kiểm soát. Mỗi API có phiên bản, kiến trúc, hành vi, trường hợp lỗi, bài thử đối chiếu, trạng thái thiếu/một phần/đạt. Ưu tiên mục chặn nhiều mẫu nhất. Không dùng hàm luôn trả thành công.
- Thiết kế tiến trình thử tách riêng với ngân sách bộ nhớ, IPC theo phiên, timeout, dọn khi chết và quyền tối thiểu. Chỉ nhận fixture có nguồn và hash đã duyệt. Không dùng quyền root, không chuyển tiếp thao tác kernel của guest sang thiết bị thật.
- Mốc đầu là driver WDM không PnP do dự án tự viết. Kiểm PE x64, phụ thuộc, hợp đồng khởi tạo và dừng, dispatch create, close, buffered I/O. Phát hiện yêu cầu phần cứng, interrupt, DMA hoặc API chưa có thì dừng có lý do. Chưa bật nạp driver bên thứ ba.
- Mốc sau là hợp đồng WDF loader và KMDF cho cùng chức năng. Kiểm phiên bản binding, kích thước cấu trúc, cấu hình queue, object parent, context, tham chiếu, memory, callback, cleanup và rollback khi khởi tạo lỗi.

**Nghiệm thu** — Có dấu hiệu do chính driver mẫu phát ra khi khởi tạo, xử lý yêu cầu và dừng. Đổi một phép biến đổi trong driver rồi build lại phải làm kết quả đổi theo. Bỏ driver hoặc thiếu import phải thất bại. Nếu vẫn trả cùng kết quả thì đang đi nhầm đường thử.

### D6 — Ma trận WDK và mốc kiểm chứng độc lập

| Mẫu do dự án kiểm soát | Đo gì | Bằng chứng bắt buộc |
|---|---|---|
| A. EXE không dùng driver | Chi phí khi tắt | Không có tiến trình driver và không có queue phát sinh |
| B. VigilLabEcho | Đường Win32/NT hiện hữu | Kết quả, timeout, hủy, đóng, handle cũ |
| C. VigilClient và VigilBind | Hợp đồng WDF mô phỏng | Năm dấu PASS hiện có, ghi riêng |
| D. WDM x64 do WDK build | Hoạt động của driver độc lập | Không phụ thuộc VigilBind, có kết quả Windows và Vigil cùng hash |
| E. KMDF x64 do WDK build | Binding, queue và bộ nhớ | Phiên bản framework cụ thể, chạy cùng tập ca như D |
| F. Mẫu cố ý từ chối khởi tạo | Độ tin cậy | Dọn sạch sau lỗi, không để trạng thái RUNNING |
| G. Mẫu có thiết bị bị tháo | Vòng đời | Chờ, gỡ, hủy, mở lại, không còn callback muộn |

Máy build Windows cần compiler và WDK phù hợp, không chỉ Windows SDK hay header riêng. Chạy đối chứng trên môi trường Windows thử nghiệm riêng, không nạp driver thử vào máy làm việc chính. Lưu phiên bản công cụ, manifest, import, kết quả và SHA-256. Tách riêng build thành công, nạp thành công, chạy thành công, dừng thành công và hồi quy qua nhiều phiên.

**Điều kiện qua D6** — D và E đều chạy được cùng tệp nhị phân trên hai môi trường, đúng đầu ra và không dùng provider riêng. Chưa đạt mốc này thì không ghi “hỗ trợ driver WDK”. Dù qua D6 vẫn chỉ công bố các nhóm API đã xác minh.

### D7 — Tích hợp Android và quay lui

- Ba biến thể gồm bản đối chứng, bản chẩn đoán có fixture và bản người dùng. Tách mã lab khỏi gói phát hành bằng cờ build. Chỉ cho khởi động lab trong bản kiểm thử do dự án kiểm soát.
- Gắn versionCode riêng, hash APK, commit ứng dụng, commit engine, diff chưa commit, ABI, cờ build, chữ ký. Kiểm ELF, zipalign, cài mới, nâng cấp, quay lui, bảo toàn ổ C và save. Kiểm trực tiếp thiết bị 4 KiB và 16 KiB.
- Xác minh khi rút ADB, chuyển Home, khóa màn hình, đổi hướng, mất focus, bàn phím mềm, mất OTG, pin yếu và thu hồi bộ nhớ. Không gửi input khi khóa hoặc sai cửa sổ.
- Tắt riêng driver host khi lỗi. Không tắt chức năng Windows khác. Không thay runtime giữa phiên và không xóa dữ liệu để “khắc phục”.

**Nghiệm thu** — Bản tắt đi qua bộ hồi quy, bản bật qua D6 trên máy thật, bản người dùng không chứa fixture. Nếu D6 còn đỏ thì chỉ phát hành cải tiến user-mode đã đạt và ghi rõ giới hạn.

## 6. Các nhánh song song để tăng số game chạy được

Driver chỉ giải quyết một nhóm phụ thuộc. Đừng bắt game DX9 hay Java đợi KMDF. Các nhánh dưới đây dùng chung bộ đo ở mục 7.

| Mã | Công việc theo thứ tự | Điểm bắt đầu | Điều kiện nghiệm thu |
|---|---|---|---|
| P0-A | Quản lý cây tiến trình, job, kế thừa handle, chia sẻ cửa sổ, message queue, foreground, clipboard, IME | nt_proc.c, nt_ban.c, nt_user.c, Android PlayActivity | Launcher thoát nhưng game tiếp tục, đổi cửa sổ không mất chuột, nhập tiếng Việt ở màn tạo nhân vật và tải lại save |
| P0-B | Shared memory, mapped file, named pipe, mutex, event, semaphore, RPC/COM liên tiến trình, registry theo kiến trúc | nt_core.c, nt_thread.c, nt_com.c | Hai EXE x86/x64 giao tiếp, hủy được khi bên kia chết, không trả nhầm dữ liệu sau tái khởi động |
| P0-C | Cài EXE/MSI, bộ runtime C/C++, DirectX cũ, .NET Framework và .NET hiện đại theo nhu cầu game, launcher web | Kế hoạch Desktop G4/G5, nt_crt.c, nt_net.c và thư viện PC | Cài sạch, cập nhật, sửa, gỡ và phục hồi sau ngắt điện. Có bài .NET thật trước khi bật hỗ trợ. Dùng gói có quyền phân phối, kiểm nguồn và hash |
| P0-D | Xác minh PE32/PE32+, WOW, TLS, SEH, callback, SIMD, atomic, thứ tự bộ nhớ và mã tự sửa. Sau đó tối ưu liên kết khối JIT, phân bổ thanh ghi, cache mã, luồng chính | pe.c, jit.c, x86_32.c, nt_wow_*, nhip.c | So kết quả với trình thông dịch và Windows. Chạy stress trên ARM thật. Tắt riêng tối ưu lỗi. Cache phân biệt ISA, bản game và engine |
| P0-E | Đo peak theo vòng đời tài nguyên, heap, GPU, zram, major fault, swap, thời gian chờ I/O. Tách ngân sách logic RAM/VRAM khỏi tổng RAM dùng chung | bo_nho.c, d3d_vk.c, các cờ mem.odia và gpu.astc | Tải bản đồ 10 lần, chuyển vùng 30 phút, thử cạn hạn mức ghi, ổ gần đầy và Home. Không mất save, không tăng bộ nhớ vô hạn, không báo RAM ảo là RAM vật lý |
| P0-F | DX9–11 và OpenGL, kiểm shader, format, framebuffer, shader cache và presentation. DX12 và Vulkan kiểm hàng rào, barrier, descriptor, query, ExecuteIndirect, tiled resources, upload, residency | nt_d3d11.c, nt_d3d12.c, nt_vk.c, d3d_gfx.c, d3d_dxil.c, d3d_vk.c | So ảnh và readback với Windows trong cảnh cố định. Kiểm validation khi có thể. Không công bố feature level chỉ dựa trên tạo device. Thử từng GPU, gồm cả GPU không đọc BC |
| P0-G | SSD, đường dẫn Unicode và hoa thường, file lớn, map theo cửa sổ, đọc bất đồng bộ, prefetch có giới hạn, khả năng seek của nhà cung cấp file. Xác minh GDeflate và GUID DirectStorage | nt_dstorage.c, nt_core.c và Android Storage Access Framework | Chơi từ bộ nhớ trong và OTG, thử file trên 4 GiB với hệ tệp hỗ trợ, rút ổ lúc đọc và cài. Không làm hỏng save hay tải lại toàn bộ nếu dữ liệu còn tốt |
| P0-H | Bàn phím, chuột tương đối, gamepad, rung, touch, DPI, fullscreen, chuyển focus, âm thanh và video mở đầu | nt_dinput.c, nt_snd.c, snd.c, nt_mf và PlayActivity | Điều hướng từ menu tới map, camera không kẹt, không đứng ở phim mở đầu, kiểm đổi tai nghe/Bluetooth, đếm audio underrun và độ trễ thao tác |
| P1-I | Java ARM64, LWJGL và thư viện native của mod. Giữ đường x64 khi có DLL phụ thuộc kiến trúc | Trình chọn runtime, manifest Java và log khởi tạo | Cùng thế giới, cùng mod, so thời gian tải class, model, shader, GC, tick và FPS. Không tự chuyển khi thiếu JNI ARM64 |
| P1-J | Cơ sở dữ liệu tương thích có phiên bản. Lưu cấu hình dựa trên khả năng trước, ngoại lệ theo hash game khi có bằng chứng | Lớp chọn engine của Vigil PC và dữ liệu kiểm thử | Một game mới chưa có hồ sơ vẫn chạy theo khả năng máy. Mỗi ngoại lệ có test, lý do, ngày kiểm lại và cách bỏ |
| P2-K | Optics, RCAS, dynamic resolution rồi mới đánh giá FluidMotion, NPU và Lumina | Các kế hoạch hình ảnh của Vigil PC ngày 26/12 | Chỉ thử khi FPS gốc ổn định. Đo riêng chất lượng chữ, HUD, ghosting, điện năng và độ trễ. Không đưa vào bài đo tương thích mặc định |

Chính sách tối ưu chung — Sửa hành vi thiếu trong engine trước. Chỉ thêm hồ sơ riêng nếu lỗi đến từ khác biệt hợp lệ của phiên bản hoặc thiết bị. Mỗi lỗi tái hiện được phải sinh ra ứng dụng thử nhỏ hoặc cảnh hồi quy cố định. Không thêm nhánh theo tên game vào API nền.

## 7. Cách đo hiệu năng và ra quyết định

### 7.1 Bộ đo ít ảnh hưởng

- Ghi mốc bằng đồng hồ đơn điệu tại nhấn Play, mở EXE, DLL đầu/cuối, launcher chuyển quyền, thiết bị đồ họa, ảnh đầu, menu nhận input, bắt đầu tải, điều khiển được nhân vật, lưu và kết thúc.
- Mặc định dùng bộ đếm tổng hợp theo phiên, không ghi chuỗi mỗi lệnh, không chờ GPU lấy timestamp trong khung hiện tại. Chỉ lấy trace chi tiết trong cửa sổ ngắn khi có lỗi. Không có dữ liệu GPU thì để trống, không hiển thị 0%.
- Ghi thời gian CPU theo luồng, JIT compile/hit/miss, thời gian blocked, GPU timestamp nếu hỗ trợ, fence wait, upload, số pipeline biên dịch, VRAM logic, RSS/PSS, swap và băng thông đọc ghi. Không cộng các số có thể cùng chỉ một trang nhớ.
- Hàng đợi thử ghi p50/p95/p99 độ trễ, độ sâu cực đại, số lần đầy, hủy và hoàn tất muộn. Đếm CPU của dịch vụ và game riêng. Đo chi phí HUD bật/tắt riêng.
- Lưu log vòng giới hạn dung lượng ngay trên máy. Khi crash giữ phần cuối và mã phiên. Không xuất token, nội dung gõ, tài khoản, save hay đường dẫn cá nhân. Không gửi dữ liệu ra ngoài nếu người dùng chưa bật.

### 7.2 So sánh A/B

1. A là commit trước thay đổi, B là commit mới tắt driver, C là commit mới bật nhưng game không dùng, D là workload thật có yêu cầu driver. So A/B để thấy chi phí tích hợp, B/C để thấy chi phí chờ và C/D để đo chi phí sử dụng. Không so D với game hoàn toàn khác.
2. Cùng APK nếu chỉ đổi cờ. Khi buộc dùng hai build thì cho phép đúng cặp hash đã đăng ký, danh sách khác biệt đã rà và cùng điều kiện build. Không trộn bản chỉ vì trùng versionCode. Giữ bộ chấm cũ từ chối hash không xác định.
3. Cố định cảnh, camera, độ phân giải, trần FPS, chất lượng texture, nguồn điện, bản OS, mức pin, nhiệt ban đầu và trạng thái cache. Đo cả cắm sạc và không sạc nhưng báo riêng. Không ép xung hoặc vô hiệu hóa bảo vệ nhiệt.
4. Ba cặp xen kẽ để sàng lọc. Ít nhất năm cặp mỗi trạng thái cache khi quyết định phát hành. Nếu độ dao động vượt chênh lệch, tăng số lượt hoặc ghi chưa kết luận. Dùng trung vị chênh lệch theo cặp và khoảng dao động. Không bỏ lượt crash hay LMK.
5. Xác minh cùng hành trình bằng thay đổi hình ảnh và kết quả thao tác. Mất focus, khóa màn hình hoặc replay sai là lỗi công cụ. Giữ bằng chứng và đo lại. Chỉ kết luận LMK khi có bằng chứng gắn đúng PID và phiên.

### 7.3 Ngưỡng đề xuất, cần hiệu chỉnh sau vòng cơ sở

| Chỉ số khi game không cần driver | Điều kiện để bật mặc định |
|---|---|
| Chi phí chờ | Không thêm tiến trình hay worker, không timer đánh thức, không I/O định kỳ của driver |
| Bộ nhớ | PSS tăng tối đa 2 MiB ở cùng cảnh, không tăng theo số lần mở game |
| CPU và khung hình | CPU time/frame và p95 frame time tăng tối đa 2%, 1% low giảm tối đa 3%. Nếu nhiễu lớn hơn ngưỡng, chưa đạt bằng chứng |
| Khởi động | Trung vị tăng tối đa 2% hoặc 100 ms, lấy mức lớn hơn. Theo dõi mục tiêu dưới 10 giây tới menu cho nhóm nhẹ, báo riêng thời gian vào map của game nặng |
| Tính đúng | Không mất save, sai ảnh nghiêm trọng, crash, ANR, LMK do thay đổi hoặc kẹt điều khiển. Có bất kỳ lỗi nghiêm trọng nào thì dừng triển khai |
| Phiên dài | Ba phiên 30 phút và một phiên 2 giờ cho ứng viên phát hành trên máy đại diện. Ghi cả giảm xung, tăng nhiệt và cạn hạn mức ghi |

Đây là tiêu chí đánh giá dự kiến, không phải số đo đã đạt. Trường hợp giảm CPU mà FPS không tăng thì kiểm tra GPU, nhịp trình hình, thời gian chờ và giới hạn FPS trước khi tiếp tục tối ưu JIT.

## 8. Danh mục thử nghiệm và tình huống Genshin

### 8.1 Từ 1 đến 1.000 game

| Vòng | Thành phần | Cách ra quyết định |
|---|---|---|
| 1 | Elden Ring cùng phiên bản và bản sao save trên Vivo để duy trì chuẩn hiệu năng. Genshin là ca điều tra riêng ngay từ ngày đầu | Không dùng duy nhất Elden Ring để kết luận tương thích |
| 10 | Elden Ring, Genshin PC, OpenTTD, HuKhong20 nếu còn đủ dữ liệu. Bổ sung sáu game có quyền sử dụng đại diện DX9 x86, DX11 x64, Vulkan gốc, .NET, Unity và bộ cài MSI/launcher đa tiến trình | Ghi phiên bản, nguồn hợp lệ và API thật. Nếu thiếu game thì để trống và ghi chưa kiểm. Mẫu tổng hợp chỉ dùng chẩn đoán |
| 30 | Mở rộng nhóm nhiều lỗi nhất, thêm phim mở đầu, IME, tay cầm, nhiều launcher, offline, OTG và bản dịch có đường dẫn Unicode | Không làm tụt mức L của game đã đạt. Kiểm lại ít nhất ba game cho mỗi sửa đổi chung khi có đủ mẫu |
| 100 | Chọn trước theo mức phổ biến và đa dạng, dành 20 game chưa dùng khi phát triển. Chia tầng theo API, kiến trúc, launcher, online và yêu cầu driver | Công bố số đạt theo tầng và toàn mẫu, gồm cả 20 game giữ lại. Không điều chỉnh mẫu sau khi xem kết quả |
| 1.000 | Chạy định kỳ theo thay đổi, mở rộng từ dữ liệu cộng đồng có đồng ý. Tách kết quả tự báo khỏi lượt có bằng chứng tái lập | Danh mục 1.000 game là quy mô đánh giá, không phải tuyên bố 1.000 game đã chạy |

Ma trận phần cứng tối thiểu đề xuất gồm Vivo Mali hiện có, Adreno, Xclipse, một máy RAM thấp và một máy Android trang 16 KiB. Một máy có thể thỏa nhiều điều kiện. Đo máy thật tại mỗi mốc phát hành, xác nhận kích thước trang thực. Máy giả lập và QEMU chỉ kiểm logic. Mỗi game ghi kết quả bộ nhớ trong và OTG riêng khi hỗ trợ. Không mặc định ổ USB luôn nhanh hơn bộ nhớ trong.

### 8.2 Quy trình Genshin PC

1. Kiểm tra bản cài và nguồn chính thức, đường dẫn, phiên bản game và launcher, khả năng đọc tài nguyên, bộ nhớ trống. Đặt cùng một bản cài trên Windows đối chứng và Android khi có thể.
2. Đo HoYoPlay tới giao diện tương tác, kiểm tiến trình phụ, web, mạng, chứng chỉ, IPC và cập nhật. Kiểm EXE game riêng nếu nhà phát hành hỗ trợ cách mở đó. Không lấy lỗi launcher làm lỗi kernel.
3. Bắt lần lỗi đầu, ghi API, NTSTATUS, service type, tên module, PID cha/con, thời điểm so với tạo thiết bị đồ họa. Phân biệt thiếu tệp, không cấp quyền, API chưa hỗ trợ, dịch vụ không chạy, driver không tương thích và sự cố đồ họa.
4. Chuyển lỗi Win32/NT có thể tái hiện sang EXE tự viết. Sửa engine chung rồi chạy lại cùng phép thử Windows. Nếu nhà phát hành yêu cầu xác thực kernel ngoài khả năng runtime, đánh dấu BLOCKED_EXTERNAL và kiểm tra lại khi có thay đổi chính thức.
5. Khi khởi động hợp lệ, kiểm màn hình đăng nhập, vào thế giới, di chuyển, camera, dịch chuyển vùng, âm thanh, reconnect, thoát và mở lại. Người dùng tự thực hiện xác thực cá nhân. Không thu nội dung đăng nhập. Không tính màn hình đăng nhập là thành công.
6. Báo kết quả riêng cho PC x64. Bản Android hoặc streaming không được tính cho mục tiêu này.

### 8.3 Hồ sơ một lượt thử

Tối thiểu cần run_id, thời gian, game_build, launcher_build, exe_arch, apk_sha256, engine_commit, dirty_diff_hash, backend, flags, gpu_driver, android_api, page_bytes, physical_ram, storage_kind, cache_state, scene_id, mức L, lý do dừng, các mốc thời gian, thống kê khung, RAM, I/O, lỗi đầu, tình trạng lưu và lần mở lại. Mỗi trường chưa đo để null. Lưu cả kết quả hỏng và lý do loại khỏi so sánh tốc độ.

Phân loại theo nguyên nhân đầu tiên đã xác minh. TOOL_ERROR là lỗi công cụ. NOT_RUN là chưa chạy. BLOCKED_EXTERNAL là điều kiện bên ngoài. ENGINE_FAIL là lỗi tái hiện trong engine. INCONCLUSIVE là thiếu bằng chứng. PASS_L5 và PASS_L6 phải có dấu vết xác nhận. Chưa có nguyên nhân thì không tự gắn nhãn driver.

## 9. Thứ tự triển khai và phân công

Lịch dưới đây là khung lập kế hoạch cho bốn luồng công việc song song với một người chịu trách nhiệm tích hợp. Mỗi vòng dự kiến hai tuần, điều chỉnh sau vòng đầu. Không cam kết ngày hoàn thiện tương thích Windows hoặc ngày Genshin chạy được.

| Vòng | Luồng Windows và driver | Luồng CPU, bộ nhớ và I/O | Luồng GPU, giao diện | Luồng QA và tích hợp | Cổng chuyển vòng |
|---|---|---|---|---|---|
| 0, 3–5 ngày | D0, chốt lỗi Genshin hiện tại | Đo A/B chi phí khi tắt | Chụp cảnh chuẩn và dữ liệu khung | Khóa manifest, bản đối chứng, 10 game và máy sẵn có | Build tái lập, số liệu có nguồn, danh sách chưa đo |
| 1 | D1 và dịch vụ EXE, IPC cha/con | Stress JIT và đồng bộ | Desktop, focus và IME | Hai EXE + launcher + OpenTTD | Không mất phiên hoặc handle sau khi launcher thoát |
| 2 | D2, D3 đồng bộ | OTG, save, giảm sao chép có đo | DX9–11, Vulkan và trình hình | WDK build đối chứng và bộ cài | Mẫu B, C và D đối chứng có kết quả riêng |
| 3 | D3 bất đồng bộ và D4 | Áp lực swap, giới hạn ghi, rút SSD | DX12, shader, texture | Chạy 10 game, kiểm thử race | Không hoàn tất kép và không mất dữ liệu |
| 4 | D5 WDM trong tiến trình thử | Loader, ABI và bài đo khi không dùng driver | Input, audio, video | Windows so với Android, mở rộng 30 game nếu đủ | Mẫu D thực thi hoặc ghi rõ import chặn |
| 5–6 | D5 KMDF, D6 mẫu E–G | Cache JIT và bộ nhớ theo dữ liệu | Hồi quy đa GPU, .NET/MSI do nhóm Windows phối hợp | 30 game, thẩm định gói D7 | Chỉ đề xuất ứng viên nếu có đủ bằng chứng |
| Sau đó | Mở rộng theo lỗi thực, không đoán API | Java ARM64 và tối ưu chi phí còn lại | Optics/RCAS nếu đủ ngân sách | 100 rồi 1.000 game, lịch hồi quy | Tỷ lệ L5/L6 và giới hạn được công bố |

Giới hạn lịch — Bảy vòng đầu là kế hoạch điều tra và triển khai tăng dần, không phải dự toán hoàn chỉnh cho mọi driver. Nếu thiếu WDK, máy Windows đối chứng hoặc thiết bị đa GPU, tiếp tục các nhánh độc lập và giữ phần tương ứng chưa đạt. Nếu một hạng mục chậm hai vòng, thu nhỏ bài thử để xác định điểm chặn rồi đánh giá lại nguồn lực. Không hạ điều kiện nghiệm thu.

### Việc có thể giao ngay trong vòng 0

- [ ] Tách và lưu thay đổi cục bộ thành các nhóm có thể build lại. Ghi lại phiên bản APK cài trên Vivo, chữ ký, cờ, bản game, trạng thái cache và dung lượng trống.
- [ ] Chuẩn hóa công cụ đo cho hai bản dựng có hash đã đăng ký. Chạy EXE driver_lab với chế độ tắt và bật. Chạy kiểm thử native, QEMU, guest và test JVM. Lưu cả danh sách bỏ qua.
- [ ] Dựng mẫu hai EXE cho SCM và ghi kết quả trên Windows. Đặt ca âm cho quyền thiếu, khởi động lỗi, hủy và tiến trình chết.
- [ ] Thu bằng chứng Genshin PC mới trên đường chạy Vigil Engine, so với Wine cũ khi có sẵn. Ghi điểm dừng cụ thể thay vì đoán theo tên driver.
- [ ] Đo OpenTTD và Elden Ring ở A/B/C, không đổi chất lượng ảnh giữa các lượt. Nếu không đủ dữ liệu nêu lý do và tập trung lỗi đầu tiên.
- [ ] Chốt danh sách 10 game, công bố trạng thái từng game và lập ba lỗi tái hiện có ảnh hưởng rộng nhất cho vòng 1.

### Điều kiện dừng phát hành

Mất save, ghi nhầm dữ liệu giữa ứng dụng, báo dịch vụ chạy giả, crash lặp, sai hình nghiêm trọng, không điều khiển được, LMK hồi quy hoặc phát hiện thao tác ngoài thiết bị thử đều chặn bản liên quan. Quay lui riêng mô-đun phát sinh lỗi. Không coi bản đã build hoặc cài được là bản đã sẵn sàng chơi.

## 10. Tài liệu và cách tái kiểm

- [Tổng quan và số đo đã công bố](../README.vi.md), [mục còn thiếu](CON-THIEU.md), [bảng đo](THONG-KE-TOI-UU.md).
- [Kiến trúc Desktop G0–G6](PLAN-v1-vigil-desktop-one-windows-pc.md), [hướng dẫn tích hợp](INTEGRATION.md).
- [SCM thử nghiệm](../engine/nt_driver_scm.h), [thiết bị](../engine/nt_driver_io.h), [hàng đợi](../engine/nt_driver_queue.h), [API NT](../engine/nt_core_ext.h).
- [EXE kiểm thử](../engine/guest/driver_lab.c), [kịch bản EXE](../tests/run_driver_guest.sh), [bài kiểm thử native](../tests/run.sh). Các tệp chưa commit phải đi cùng tài liệu khi chia sẻ.

Từ thư mục Vigil-Engine trên Linux có đủ công cụ biên dịch và thư viện theo dự án, chạy từng lệnh và lưu exit code. Script WDF cần thêm hai đường dẫn tuyệt đối WDF_LAB tới tools/vigilwine/wdf của Vigil PC và KMDF115 tới bộ header 1.15. Thiếu hai biến này thì không được ghi WDF đã chạy.

```sh
sh tests/run.sh
make -C engine -j4
sh tests/run_driver_guest.sh "$PWD/engine/build/vigil-run"
python3 -B tools/dophu.py
```

Bộ đo API cần môi trường Linux có MinGW. Trong lần lập kế hoạch, Windows thiếu thư mục thư viện MinGW theo cấu hình công cụ và Docker Desktop chưa chạy. Vì vậy tài liệu không sử dụng phần trăm độ phủ API mới. Lần kiểm chứng tiếp theo cần lưu số hàm có tên, số hàm trả hằng, số hàm có bài đối chiếu và tỷ lệ L5 như bốn chỉ số tách biệt.
