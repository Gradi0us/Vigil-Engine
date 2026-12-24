# Chạy Vigil Engine trên điện thoại

Dành cho máy tính Windows đã có Android Studio. App tên **Vigil Engine** (`com.vigil.engine`), cài riêng, không đụng tới app Vigil PC.

> **Chưa kiểm trên máy thật.** Mã được viết trên một máy không có NDK và không có điện thoại, nên tới giờ chưa có APK nào được dựng và chưa dòng nào chạy trên Android.
> Đã kiểm được: engine và phần C của app dịch, liên kết được cho ARM64 Linux và chạy qua trình giả lập với mặt vẽ giả; mã Kotlin dịch được với lớp Android giả; tên hàm giữa Kotlin và C khớp nhau; mọi hàm thư viện C mà engine gọi đều có trên Android 10 theo bảng tra tay.
> Lần dựng đầu có thể vấp lỗi nhỏ. Gửi lại nguyên văn lỗi là đủ để sửa.

Cần: điện thoại ARM64 chạy Android 10 trở lên, cáp USB, chừng 10 GB trống trên máy tính nếu chưa có NDK.

## 1. Tải và mở

1. Tải kho về, ví dụ `git clone <địa chỉ kho> C:\vigil-engine`. Đường dẫn nên ngắn, không dấu, không khoảng trắng.
2. Android Studio: **File > Open**, chọn thư mục `C:\vigil-engine\android` (chọn đúng thư mục `android`, không phải thư mục gốc).
3. **Settings > Languages & Frameworks > Android SDK**, thẻ **SDK Tools**, bật **Show Package Details**, chọn:
   - NDK (Side by side) **27.1.12297006**
   - CMake **3.22.1**
   - ở thẻ SDK Platforms: **Android 15 (API 35)**
4. Chờ Gradle đồng bộ xong. Studio hỏi nâng cấp Android Gradle Plugin thì bấm bỏ qua.

## 2. Dựng và cài

1. Điện thoại: bật **Tùy chọn nhà phát triển > Gỡ lỗi USB**. Máy Vivo bật thêm **Cài đặt qua USB**. Cắm cáp, bấm Cho phép.
2. Chọn máy ở thanh trên, bấm **Run** (▶). Lần đầu dịch engine mất vài phút.

Muốn dùng dòng lệnh: trong thư mục `android`, chạy `gradlew.bat :app:installDebug`.

Đo tốc độ thì dùng bản **release** (**Build > Select Build Variant > release**). Phần C của hai bản được dịch tối ưu như nhau, chỉ khác phần Kotlin.

## 3. Tự kiểm (làm trước tiên)

1. Mở app, vào **Tự kiểm**, bấm **Bắt đầu**. Để màn hình mở, chờ vài phút.
2. Mỗi dòng là một chương trình thử: `đạt` hoặc `SAI`. Dòng cuối là tổng.
3. Bấm **Gửi kết quả**: tệp `tu-kiem-<giờ>.txt` được chép vào `Download/Vigil` và mở bảng chia sẻ.

EXE thử đã nằm sẵn trong app. Muốn làm lại chúng (cần Linux hoặc WSL có mingw): `make -C engine guest vkguest test`, rồi `sh android/gom_exe.sh`.

## 4. Bảng tối ưu

1. Vào **Tối ưu**. Sạc máy, tắt tiết kiệm pin, để máy nguội.
2. **Đo nhanh**: so tắt hết, mặc định, bật hết. **Đo từng công tắc**: thêm từng cái một, lâu hơn nhiều.
3. **Gửi bảng**: tệp `toi-uu-<giờ>.txt`.

Các phép đo này không vẽ ra màn hình thật, nên đúng cho CPU và phần dịch lệnh vẽ, chưa nói được FPS khi chơi. FPS khi chơi thì đo như mục 6.

## 5. Gửi lại hai tệp

- `tu-kiem-<giờ>.txt`
- `toi-uu-<giờ>.txt`

Cả hai ở `Download/Vigil` sau khi bấm nút gửi; bản gốc ở `Android/data/com.vigil.engine/files/ketqua`. Chúng có tên máy, chip, phiên bản Android và chữ các chương trình thử in ra; không có tài khoản hay tệp cá nhân.

## 6. Chạy game và đo FPS

Thử theo thứ tự: `khoi` (vẽ bằng CPU), `vkcube`, `d3d11cube`, `d3d12cube` trong nhóm "mẫu thử", rồi mới tới game.

- **Chép game vào app**: chọn thư mục game, app chép vào chỗ riêng. Không cần quyền gì, đọc tệp nhanh nhất.
- **Thêm thư mục game**: chạy tại chỗ, cần quyền truy cập mọi tệp. App giải thích rồi mở đúng trang cài đặt.
- Chạm để mở. Giữ để thêm tham số, xem chữ in ra, hoặc xem game còn cần hàm Windows nào mà engine chưa có.
- Trong lúc chơi, nút Back mở menu: bàn phím, nút ảo, kiểu chuột, số FPS, công tắc đổi được ngay, đóng chương trình.

Mỗi lần chơi ghi một tệp `fps-<tên>-<giờ>.csv`, mỗi giây một dòng: FPS, thời gian khung trung bình, p95, lâu nhất, mức nhiệt, số lần hụt tiếng. Trang **Kết quả** tính sẵn trung bình và 5% giây tệ nhất. So hai cấu hình thì chơi cùng một đoạn ít nhất hai phút, máy nguội như nhau.

## 7. Lỗi hay gặp

| Thấy | Làm |
|---|---|
| `NDK not configured` hoặc `No version of NDK matched` | Cài đúng số NDK ở mục 1, hoặc sửa `ndkVersion` trong `android/app/build.gradle.kts` theo bản đang có (từ r27) |
| `CMake '3.22.1' was not found` | Cài CMake 3.22.1 ở thẻ SDK Tools |
| `Unsupported class file major version` | **Settings > Build Tools > Gradle > Gradle JDK**: chọn bản đi kèm Studio (jbr-17 hoặc jbr-21) |
| Lỗi khi dịch tệp `.c` | Gửi lại mười dòng đầu của lỗi, trong thẻ Build |
| Lúc dựng báo `thiếu libvigilrun.so` | Bản Gradle đó không đóng gói chương trình chạy. Chép `libvigilrun.so` từ `android/app/build/intermediates/cxx/...` vào `android/app/src/main/jniLibs/arm64-v8a/`, dựng lại |
| Mở game rồi thoát ngay | Trang **Kết quả**, xem `nhat-ky.txt`. Đầu trang có lý do thoát theo Android |
| Lý do thoát là thiếu bộ nhớ | Đóng app khác, hạ độ phân giải ở trang Chương trình |
| Ra nền một lúc thì mất game | Cài đặt > Pin > cho Vigil Engine chạy nền. Vivo: thêm vào danh sách tự khởi động |
| Tiến trình con bị giết trên Android 12 trở lên | **Tùy chọn nhà phát triển > Tắt hạn chế tiến trình con** (Disable child process restrictions), có từ Android 14 |
| `INSTALL_FAILED_USER_RESTRICTED` | Bật Cài đặt qua USB |

Lấy nhật ký qua cáp: `adb logcat -s vigil`, và `adb pull /sdcard/Android/data/com.vigil.engine/files/ketqua`.

## 8. Chưa có

- Game do trình khởi động mở: hình đi qua CPU nên chậm hơn, và game dùng thẳng Vulkan thì chưa lên hình. Nếu được, hãy mở thẳng EXE của game.
- Ra nền thì tắt tiếng, chương trình vẫn chạy chứ chưa đứng lại.
- Cửa sổ Vulkan hoặc Direct3D phủ cả màn hình, chưa ghép với cửa sổ khác.
- Micro, và đổi vị trí nút ảo.
