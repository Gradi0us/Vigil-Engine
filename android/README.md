# Vigil Engine trên Android

Hướng dẫn cho người dùng: [docs/CHAY-TREN-DIEN-THOAI.md](../docs/CHAY-TREN-DIEN-THOAI.md). Tệp này nói phần bên trong.

Trạng thái: đã dựng bằng NDK và chạy trên một điện thoại (vivo X300 Pro, Android 17), cả app riêng lẫn trong Vigil PC. Gắn vào app khác: [docs/TICH-HOP.md](../docs/TICH-HOP.md). Những gì đã kiểm trên máy tính trước đó:

- Engine cùng phần C ở đây dịch và liên kết được bằng đúng `CMakeLists.txt` này với gcc ARM64 và đầu tệp Android giả, rồi chạy qua qemu với mặt vẽ giả: đếm khung, gợi ý hiệu năng, thay mặt vẽ, game do chương trình khác mở.
- Dưới một bộ lọc lời gọi nhân kiểu Android (bản x64): không có phần xử lý SIGSYS thì chết ngay, có thì `sys.exe` và `proc.exe` đạt hết.
- Mã Kotlin dịch được bằng Kotlin 2.0.21 với lớp Android giả viết tay. `soat_jni.py`: tên và kiểu hàm hai bên khớp.
- `soat_bionic.py`: không có hàm thư viện C nào thiếu trên API 29, theo bảng viết tay từ tài liệu bionic, không phải theo NDK.

## Trong thư mục này

| Tệp | Việc |
|---|---|
| `CMakeLists.txt` | Ra `libvigilengine.so` (cho app), `libvigilrun.so` (bản chạy như chương trình), `vigil-probe` (dò máy). Danh sách tệp C lấy thẳng từ `engine/Makefile`. Căn trang 16 KB |
| `vigil_android.h`, `vigil_android.c` | Cổng nối bằng C; khởi động engine, nhật ký, lớp JNI mỏng |
| `screen_android.c` | Màn hình thật (`ANativeWindow`), hàng đợi chạm, phím, chuột, tay cầm |
| `chuyen_man.c` | Đưa hình của tiến trình con (game do trình khởi động mở) lên mặt vẽ của app |
| `hieu_nang.c` | Sổ nhịp khung, và gợi ý hiệu năng ADPF |
| `bionic.c` | Tắt thẻ con trỏ của `malloc`; lời gọi nhân bị Android chặn thành lỗi ENOSYS; thay `memfd_create` khi máy chặn nó |
| `khronos/` | Đầu tệp chuẩn SPIR-V và Vulkan 1.3.275 của Khronos (giấy phép ghi trong từng tệp). NDK không có `spirv.h` |
| `lib/` | Thư viện Android để gắn vào app khác, dùng chung mã với `app/` |
| `app/` | App Kotlin, chỉ dùng thư viện có sẵn của Android |
| `gom_exe.sh` | Gom EXE thử vào `app/src/main/assets/tu-kiem`. Chạy lại mỗi khi EXE thử đổi |
| `soat_jni.py`, `soat_bionic.py` | Soát tên hàm JNI, soát hàm thư viện C. Chạy trước khi đẩy mã |
| `adb.sh`, `chay-thu.sh` | Chạy bộ thử qua `adb shell`, không cần app |

Phiên bản: `compileSdk 35`, `targetSdk 34`, `minSdk 29`, AGP 8.4.2, Kotlin 2.0.21, Gradle 8.14.3, CMake 3.22.1, NDK 27.1.12297006, chỉ `arm64-v8a`.

## App chạy thế nào

- **Hai cách chạy.** Chơi: nạp `libvigilengine.so` trong tiến trình `:engine`, vì cần mặt vẽ. Phép thử, phép đo và `CreateProcess`: chạy `libvigilrun.so` như một chương trình, không có máy ảo Java. Từ Android 10 chỉ được chạy tệp nằm trong `nativeLibraryDir`, nên cần `useLegacyPackaging = true` để bộ cài giải nén nó ra.
- **Mã dịch.** App được phép có vùng vừa ghi vừa chạy (máy ảo Java cũng cần). Máy nào cấm thì `jit.c` lùi về một memfd ánh xạ hai lần; không có memfd thì một tệp đã xoá tên trong thư mục app.
- **Biến môi trường.** Trang chính ghi `run.env`; tiến trình `:engine` đặt chúng trong `App.attachBaseContext` rồi mới nạp thư viện, vì vài phần của engine đọc biến ngay lúc nạp. Cũng lúc đó thư viện giữ chỗ các địa chỉ cố định của Windows trước khi máy ảo Java lấy mất.
- **.NET.** `assets/wine-mono.zip` là phần không bắt buộc: `sh tools/wine-mono/dung.sh <thư mục>` rồi chép `wine-mono.zip` vào `app/src/main/assets/` trước khi dựng APK. `DotNet.kt` giải nén một lần vào `files/dotnet/<phiên bản>` trên luồng nền, rồi mọi ổ C dùng chung qua `VIGIL_MONO`. Thiếu gói thì app vẫn dựng và chạy, chỉ không mở được EXE .NET Framework.
- **Tín hiệu.** Trong app, `sigaction` đi qua libsigchain: ART xem lỗi trước, lỗi không phải của mã Java mới tới engine.
- **Không bị giết.** `KeepService` là foreground service kiểu `specialUse` trong cùng tiến trình.
- **Hiệu năng.** Mỗi giây chọn tối đa 6 luồng nặng nhất đưa vào phiên ADPF (Android 13 trở lên), mỗi khung báo thời gian làm việc. Khai chế độ hiệu năng cao của Game Mode, không cho máy tự hạ độ phân giải. Chọn tần số quét cao nhất.
- **Tiến trình con.** Con nhận một vùng nhớ chung qua fd thừa kế và ghi khung vào đó. Trình khởi động thoát trước thì app ở lại tới khi game xong. Game dùng thẳng Vulkan trong tiến trình con thì chưa lên hình.

## Cách 1: chạy bộ thử qua adb (làm cái này trước)

Cần trên máy tính: Android SDK có `platform-tools`, NDK 27.1, CMake từ 3.22, Ninja hoặc Make. Trên điện thoại: bật Gỡ lỗi USB.

1. Dựng EXE thử và đáp án, trên máy Linux có mingw:
   ```
   make -C engine test
   ```
2. Dịch, đẩy lên máy, chạy, lấy kết quả về, tất cả trong một lệnh:
   ```
   NDK=~/Android/Sdk/ndk/27.1.12297006 sh android/adb.sh
   ```
3. Đọc `android/out/ketqua-<giờ>/tom-tat.txt`. Mỗi phép một dòng, dòng cuối là số phép đạt. Chữ in ra của từng EXE nằm cạnh đó; `do-may.txt` là kết quả dò máy.

Làm từng bước:
```
sh android/adb.sh build                 # cần NDK=...
sh android/adb.sh push
sh android/adb.sh test threads seh      # chỉ hai phép này
OPT="--tso" sh android/adb.sh test      # thêm lựa chọn cho engine
sh android/adb.sh pull
sh android/adb.sh clean                 # xoá /data/local/tmp/vigil trên máy
```

Bằng tay, không dùng script:
```
cmake -S android -B android/out -DCMAKE_TOOLCHAIN_FILE=$NDK/build/cmake/android.toolchain.cmake -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29
cmake --build android/out --parallel
adb shell mkdir -p /data/local/tmp/vigil/exe
adb push android/out/libvigilrun.so android/out/vigil-probe /data/local/tmp/vigil/
adb push engine/build/guest/. /data/local/tmp/vigil/exe/
adb shell chmod 755 /data/local/tmp/vigil/libvigilrun.so /data/local/tmp/vigil/vigil-probe
adb shell /data/local/tmp/vigil/vigil-probe
adb shell "cd /data/local/tmp/vigil && HOME=\$PWD TMPDIR=\$PWD ./libvigilrun.so --root \$PWD/c exe/hello.exe"
```

Kiểm tệp vừa dịch: mọi dòng LOAD phải ghi `0x4000`, và chỉ thấy `JNI_OnLoad` với các tên `vigil_*`:
```
$NDK/toolchains/llvm/prebuilt/*/bin/llvm-readelf -lW android/out/libvigilengine.so | grep LOAD
$NDK/toolchains/llvm/prebuilt/*/bin/llvm-nm -D --defined-only android/out/libvigilengine.so
```

Đạt ở đây chưa phải là đạt trong app: `adb shell` có quyền khác, không có máy ảo Java, và khác bộ lọc lời gọi hệ thống.

## Lựa chọn hữu ích

Ô "Lựa chọn thêm" của app, hoặc biến môi trường khi dùng adb:

| Lựa chọn | Việc |
|---|---|
| `VIGIL_SCREEN=1280x720` | Cỡ màn hình ảo |
| `VIGIL_WAV=/đường/dẫn/tieng.wav` | Ghi tiếng ra tệp thay vì ra loa, để đo |
| `VIGIL_SOUND=null` | Không mở loa, đồng hồ tiếng vẫn chạy |
| `VIGIL_SND_LIMIT=1` | Nén mềm đỉnh thay vì cắt |
| `VIGIL_SCREEN_BACKEND=headless` | Không vẽ ra mặt thật |
| `VIGIL_CHILD=/đường/dẫn/libvigilrun.so` | Tệp dùng để mở tiến trình con. App tự đặt |
| `--tso --stats --interp --trace` | Như `vigil-run --help` |

## Chỗ dựa vào glibc còn phải sửa trong engine

Đã đối chiếu danh sách ký hiệu mà bản ARM64 gọi từ libc với bionic theo hiểu biết, không có NDK để thử. Không thấy hàm nào chỉ có ở glibc (không `qsort_r`, `execinfo.h`, `error.h`, `fcloseall`, mutex robust).

| Chỗ | Vấn đề trên Android | Cách sửa |
|---|---|---|
| `FlushProcessWriteBuffers`: `SYS_membarrier` | `bionic.c` đã đổi SIGSYS thành ENOSYS, nhưng khi bị chặn thì hàm này chỉ còn rào của một luồng | Dừng từng luồng một nhịp qua `poll` |
| `CreateHardLink` | Android cấm app tạo liên kết cứng, trả EACCES | Trả lỗi 1 (ERROR_INVALID_FUNCTION) như ổ FAT để chương trình tự chép |
| `nt_core.c` `/proc/stat` | App không đọc được, `GetSystemTimes` ra 0 | Tính ước từ `CLOCK_BOOTTIME` và `CLOCK_PROCESS_CPUTIME_ID` |
| `nt_net.c` `/etc/resolv.conf` | Không có tệp này, danh sách DNS rỗng | App hỏi `ConnectivityManager`, đưa xuống bằng biến môi trường, `nt_net.c` đọc biến đó trước |
| `nt_net.c` `/proc/net/route` | Từ Android 10 app không đọc được | Lấy cổng mặc định cùng đường với DNS |
| `nt_core.c` ổ C: mặc định, `nt_crt_stdio.c` `tmpfile`, `nt_proc.c` thư mục chạy | Không có `/tmp`, có thể không có `HOME` | Luôn đặt `--root`, `HOME`, `TMPDIR`. App và hai script ở đây đã đặt |
| `nt_seh.c` `on_signal` gọi `_exit(3)` khi lỗi không thuộc engine | Trong app, lỗi của Java hay driver sẽ mất dấu vết | Giữ handler cũ của `sigaction` và gọi lại nó (AND-09) |
| `nt_proc.c` `/proc/self/exe` | Trong app, đó là `app_process` | Đã có `VIGIL_CHILD`, app đặt sẵn |
| `jit.c` `getauxval(AT_HWCAP)` | Máy có nhân to và nhân nhỏ khác tính năng thì có thể gặp SIGILL | `vigil-probe` thử LSE và CRC trên từng nhân. Có nhân thiếu thì tắt cho cả máy |
| `nt_gui.c` XInput trả "chưa cắm" | Tay cầm chưa nối | Gọi `vigil_pad_read`, `vigil_pad_rumble` (khai `weak`) của `screen_android.c` |

Trang 16 KB: chạy bản liên kết tĩnh bằng `qemu-aarch64 -p 16384` thấy `hello`, `threads`, `seh`, `gui`, `crt` đạt. Hai chỗ hỏng: `MapViewOfFile` trong `files.exe` (LastError 8) và `MEM_DECOMMIT` trong `sys.exe`. Máy trang 4 KB không gặp hai lỗi này.

## Chưa làm

- Đóng băng luồng Windows khi app ra nền (AND-13). Hiện chỉ im tiếng, chương trình vẫn chạy.
- Ghép cửa sổ Vulkan với cửa sổ khác (GUI-03). Vulkan lấy cả mặt vẽ.
- Nhịp theo vsync thật (`AChoreographer`), vùng bẩn khi chép khung.
- Xin tiêu điểm tiếng khi có cuộc gọi, micro, chỉnh vị trí nút ảo.
