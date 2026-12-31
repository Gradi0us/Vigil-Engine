# vigilpc

Rust edition 2021, std, Rust 1.88 trở lên. Dựng từ thư mục này với các target đã cài. Trên Linux đặt ANDROID_NDK_HOME trỏ vào NDK 27, chạy `sh build.sh android` để lấy `target/aarch64-linux-android/release/libvigilpc.so`. Trong Docker Linux x86-64 có Rust và target musl chạy `sh build.sh musl` để thử rồi lấy `target/x86_64-unknown-linux-musl/release/loi_thu`. Bỏ đối số để chạy cả hai. Thử JNI trên máy có JDK 21 sau `cargo build --lib` bằng `java -Xcheck:jni tests/Core.java target/debug/vigilpc.dll` (Linux dùng libvigilpc.so).

## Giao diện

Nạp thư viện vigilpc. Hai hàm native thuộc com.vigil.engine.Core là `call(Int, ByteArray, Int): ByteArray` và `cancel(Int)`. Bin thử nhận `loi_thu OP 'JSON' [FD]`. JSON UTF-8 tối đa 96 KiB, 32 trường ngoài cùng, sâu 24 cấp. Thêm `"id":123` để hủy từ luồng khác. ID dương duy nhất khi đang chạy, 0 nếu bỏ qua. Tối đa 32 việc. Các op 4–6 dùng chung khóa ghi và trả lỗi bận ngay nếu đang có giao dịch.

| Op | Ví dụ JSON vào | JSON ra |
|---|---|---|
|1| `{"path":"a.exe"}` | `{"name":"a.exe","version":"1.0.0.0","bits":64,"imports":["d3d11.dll"]}` |
|2| `{"path":"a.exe"}` | `{"png":"..."}` chứa Base64 PNG |
|3| `{"path":"games"}` | `{"truncated":false,"games":[{"path":"main.exe","score":70}]}` |
|4| `{"path":"library","data":[]}` | `{"ok":true}` |
|4| `{"path":"library"}` | `{"data":[],"recovered":false}` |
|5| `{"path":"save","archive":"a.vsave"}` | `{"ok":true}` |
|6| `{"path":"a.vsave","dest":"save"}` | `{"ok":true,"backup":"save.bak-..."}` |
|7| `{"path":"a.exe"}` | `{"sha256":"...","match":null}` |
|8| `{"path":"games"}` | `{"bytes":123,"files":1}` |

FD mặc định -1. Trên Unix op 1, 2, 6, 7 có thể dùng FD của tệp thường thay path. Op 1 nhận thêm name cho tên hiển thị, version lấy từ VS_FIXEDFILEINFO, rỗng nếu thiếu. Op 5 có thể thay archive bằng FD ghi tệp rỗng ở ngoài cây nguồn. Dùng FD riêng khi chạy vì op 5–7 thay đổi vị trí đọc/ghi. Caller giữ FD mở và tự đóng. Dùng đường dẫn thư mục thuộc app với cha tin cậy, có sẵn. Op 7 nhận thêm sha256 gồm 64 ký tự hex để trả match true/false.

Lỗi dạng `{"error":{"code":1,"text":"..."}}`. Mã 1 dữ liệu sai, 2 I/O, 3 quá giới hạn, 4 hủy, 5 bận, 6 thiếu icon. Hủy được kiểm giữa các khối và mục, không ngắt syscall đang chờ.

Op 3 tối đa 20.000 mục, 10 cấp con, 10 giây, 32 EXE tốt nhất. Ứng viên chính đứng đầu, đường dẫn tương đối. Op 8 tính tổng kích thước logic, tối đa 200.000 mục và 10 cấp con. Cả hai bỏ qua symlink. Op 4 lưu SHA-256 nhị phân trước JSON và giữ một .bak, dữ liệu null nếu chưa có sổ. Nếu bản chính hỏng, đọc bản dự phòng và báo recovered. Ghi kế tiếp thay bản chính.

Op 1 trả thêm `arch:"arm64"` cho PE ARM64 và `clr:true` nếu có thư mục CLR. Op 3 với `jars:true` còn liệt kê JAR (điểm 0) cho màn hình thử và desktop. Mặc định vẫn chỉ tìm EXE.

Op 4 khi đọc có thể truyền thêm `legacy` là đường dẫn sổ JSON thuần của bản thử. Chỉ nhập khi chưa có cả sổ chính lẫn .bak, giữ nguyên tệp cũ.

Op 6 với `{"dest":"save","recover":true}` và fd -1 chỉ khôi phục giao dịch bị ngắt, trả `{"ok":true}`. Gọi khi mở app, dưới cùng khóa liên tiến trình với nhập save. Nhật ký .restore đánh dấu gói đã kiểm tra. Nếu thiếu đích, hoàn tất từ .tmp-… hoặc trả lại .bak-… nếu mất bản tạm. Nếu đích đã có thì giữ nguyên. Bản cũ nằm cạnh đích.

## VSAVE v1

Số nguyên little endian. Magic 8 byte `56 53 41 56 45 00 01 00`. Mỗi khối mở đầu u16, bit 15 chỉ thư mục, 15 bit thấp là số byte UTF-8 của tên tương đối phân cách bằng /. Khối thư mục kết thúc sau tên, khai báo trước con. Khối tệp tiếp theo có u64 kích thước, u64 giây Unix, u32 nano giây, nội dung gốc và SHA-256 nhị phân 32 byte của nội dung. u16 bằng 0 kết thúc, cấm byte dư. Kiểm tra toàn vẹn nội dung không xác thực nguồn gốc.

Tối đa 2.048 mục, tên tương đối 1.024 byte, mỗi thành phần 255 byte, tổng thành phần gốc và dạng so sánh hoa thường 64 KiB. Cấm symlink, đường dẫn tuyệt đối, dấu hai chấm, gạch ngược và thành phần rỗng hoặc kết thúc bằng dấu chấm hay khoảng trắng. Giải vào thư mục mới cùng cha, kiểm xong chuyển đích cũ thành bản sao lưu rồi đổi tên thư mục mới. Nếu đổi tên mới lỗi sẽ thử trả bản cũ về. Backup null khi đích chưa tồn tại.
