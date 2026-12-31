# SPEC-v1-vigil-ui-kit — Hợp đồng chung cho giao diện Vigil PC

**Created**: 2026-12-31 · **Status**: Active
Mọi người làm giao diện đọc tệp này trước. Muốn đổi điều ghi ở đây thì ghi đề nghị vào `KET-QUA.md`, không tự đổi.

## 1. Đích
Giao diện dùng như macOS 27: thanh menu, Dock, cửa sổ ba nút, Cài đặt có thanh bên. Màn hình thật 800 × 360 dp (2800 × 1260 px, mật độ 3,5), ngang, dùng ngón tay là chính, có thể cắm chuột và bàn phím.
Bốn điều đã duyệt: mở app vào Desktop có cửa sổ Kho game mở sẵn; phông Inter; màu nhấn mặc định xanh dương; sáng tối tự theo máy.

## 2. Luật
1. View thuần và Android SDK. minSdk 29. Không thêm thư viện, không Compose, không XML layout.
2. Viết mới. Không chép mã AndroidLiquidGlass hay dự án khác.
3. Không dùng tài sản của Apple: logo, biểu tượng, hình nền, SF Symbols, phông San Francisco. Trong app và mã không ghi chữ "macOS", "Mac", "Apple", "Finder", "Spotlight", "Launchpad". Biểu tượng tự vẽ bằng `Path`.
4. Màu, cỡ, góc, phông chỉ lấy từ `ui/theme/Theme.kt` (`Ui`, `Palette`, `Dim`, `Type`). Không viết mã màu tại chỗ, trừ hình biểu tượng.
5. Chữ hiển thị luôn có hai thứ tiếng qua `Look.t(vi, en)`. Câu ngắn, tiếng Việt tự nhiên, không từ kỹ thuật thừa.
6. Không đổi tên hay ý nghĩa khóa lưu đang có. Khóa mới chỉ gồm các hằng trong `Ui`.
7. Không kiểm tra theo tên máy, tên game. Tính năng Android kiểm bằng `SDK_INT` hoặc đo.
8. Đứng yên thì không vẽ khung nào. Không vòng lặp, không hẹn giờ lặp khi không có gì đổi. Mọi `Choreographer`, `postDelayed`, bộ nhận sự kiện đều gỡ khi view rời cửa sổ.
9. Không cấp phát trong `onDraw`, `onTouchEvent`, mỗi khung của hiệu ứng.
10. Vùng chạm từ 40 dp; hình có thể nhỏ hơn. Mọi nút có `contentDescription`, đạt được bằng phím Tab, Enter, mũi tên và có viền tiêu điểm khi dùng bàn phím.
11. Mã Kotlin gọn, mỗi tệp dưới 400 dòng, không cảnh báo. Ghi chú tiếng Việt ngắn, nói lý do chứ không kể lại mã. Phần tính toán tách khỏi View để thử được bằng JUnit thường.

## 3. Lớp nền và kính (`ui/glass`)
Chữ ký ở `GlassPane.kt` là cố định: `Backdrop`, `BackdropSource`, `GlassStyle`, `GlassPane(radius, area, press)`.
- Kính nằm NGOÀI và SAU `BackdropSource` mà nó nhìn. Không đặt kính trong nguồn của chính nó.
- Kính không chồng trực tiếp lên kính. Vùng nội dung của cửa sổ là nền đặc `palette.window`.
- Android 13+: mờ, tăng màu, thấu kính ở viền. Android 12: mờ, tăng màu. Android 10–11 hoặc canvas không có GPU: ảnh mờ dựng sẵn.

## 4. Chuyển động (`ui/motion`)
```kotlin
class Motion(view: View, response: Float, damping: Float, set: (Float) -> Unit) {
  val value: Float; val velocity: Float; val running: Boolean
  fun to(target: Float, velocity: Float = this.velocity, end: (() -> Unit)? = null)  // đổi đích giữa chừng vẫn liền mạch
  fun snap(v: Float); fun stop(): Float      // stop trả vận tốc
}
object Springs { WINDOW_OPEN(.38,.90) WINDOW_CLOSE(.22,1) MINIMIZE(.45,1) ZOOM(.35,1) MOVE(.40,1)
                 SHEET(.30,1) PAGE(.28,1) KNOB(.25,.70) OVERVIEW(.42,.95) GAME(.45,1) DOCK(.22,1) }
class Genie(overlay)    // hút ảnh cửa sổ xuống Dock bằng drawBitmapMesh, một biến tiến độ, quay ngược được
class DragTracker       // bám 1:1, vận tốc, dự đoán điểm dừng, kéo quá mép thì nặng dần
```
- Chạm xuống là đổi hình ngay. Hiệu ứng bắt đầu từ vị trí đang thấy, giữ vận tốc.
- `Ui.calm(context)`: thay mọi hiệu ứng bằng mờ dần 150 ms.

## 5. Bộ thành phần (`ui/kit`)
```kotlin
class Toggle(c)            { var checked; var onChange: ((Boolean)->Unit)? }           // 40×24 dp, núm giọt kính khi giữ
class Slider(c)            { var value: Float; var steps: Int; var onChange; var onDone }
class Segmented(c, names)  { var index; var onChange }
class PopButton(c, names)  { var index; var onChange }                                  // chữ + mũi tên đôi, mở MenuPopup
class PushButton(c, text, kind: PLAIN|PRIMARY|DANGER)
class IconButton(c, icon: Icon, label)
class SearchField(c, hint) { var onQuery: ((String)->Unit)?; fun clear() }
class Stepper / Radio / Check / Progress (vòng và thanh)
class Row(c)               { title, note, icon, right: View?, info, onClick }            // hàng 44 dp trở lên
class Group(c)             { fun add(row); header; footer }                              // nhóm bo góc, tự kẻ đường ngăn
class Sidebar(c)           { items: List<Item(id, icon, tint, title, badge)>; selected; onSelect }
class Toolbar(c)           { back, forward, title, subtitle, right views }
class MenuPopup            // menu xổ: mục, dấu chọn, phím tắt, đường ngăn, menu con; giữ rồi kéo để chọn; mở ngay, đóng mờ dần
class Sheet / Alert        // trượt từ dưới thanh tiêu đề của cửa sổ chủ; nút mặc định ăn phím Enter, Esc là hủy
class Notice               // thẻ thông báo góc phải trên, vuốt phải để bỏ
enum class Icon            // nét vẽ tự làm, ô 24×24, nét 1,75, đầu tròn; ít nhất 45 hình
object AppIcon             // biểu tượng ứng dụng vuông bo liên tục cho Dock: Apps, Files, Library, Settings, Trash, Windows
```
Mỗi thành phần có đủ: thường, rê chuột, bấm, tiêu điểm bàn phím, khóa; sáng và tối.

## 6. Bố cục
| Phần | Quy định |
|---|---|
| Thanh menu | cao 28; trái: dấu Vigil, tên chương trình in đậm, Tệp, Sửa, Xem, Cửa sổ, Trợ giúp; phải: bàn phím, pin, tìm, trung tâm điều khiển, ngày giờ |
| Dock | giữa đáy, cách mép 6; ứng dụng Vigil, vạch ngăn, game ghim, vạch ngăn, cửa sổ thu nhỏ, thùng rác |
| Cửa sổ | góc 16; ba nút đỏ vàng xanh góc trái; thanh bên sát mép tới tận trên; bóng sâu khi ở trước, nhạt khi ở sau |
| Cài đặt | 700 × 326; thanh bên 176 có ô tìm; nội dung là các Group; góc nhóm 11 |

## 7. Các mục Cài đặt
Đầu thanh bên: thẻ Vigil PC (thông tin máy). Rồi: Chung · Giao diện · Desktop và Dock ┃ Hiệu năng · Đồ họa · Bộ nhớ · Phần cứng ảo ┃ Windows · Tay cầm và bàn phím · Ổ đĩa và save ┃ Nâng cao.
Mỗi thiết lập khai báo bằng dữ liệu để Cài đặt chung, cài đặt từng game và ô tìm dùng cùng một nguồn. Không thiết lập nào đang có bị mất.
