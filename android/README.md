# Vigil Engine trên Android

Trạng thái: **chưa dịch bằng NDK và chưa chạy trên điện thoại nào.** Máy viết mã này không có NDK. Đã làm được tới đây:

- Cả engine cùng các tệp C ở đây dịch và liên kết được bằng đúng `CMakeLists.txt` này với gcc và clang (đích ARM64 Linux), dùng header Android giả.
- Bản đó chạy bộ thử qua qemu, trình hình vào mặt vẽ giả, thay mặt vẽ 60 lần giữa chừng, phát tiếng qua AAudio giả có lần đứt thiết bị.
- Mã Java mới được soát kiểu với lớp giả, chưa dựng thành APK.

## Trong thư mục này

| Tệp | Việc |
|---|---|
| `CMakeLists.txt` | Ra `libvigilengine.so` (cho app), `libvigilrun.so` (bản dòng lệnh), `vigil-probe` (dò máy). Căn trang 16 KB |
| `vigil_android.h` | Cổng nối bằng C, không dính JNI. Muốn gắn vào Vigil PC thì dùng đúng các hàm này |
| `vigil_android.c` | Khởi động engine, nhật ký, và lớp JNI mỏng |
| `screen_android.c` | Màn hình thật (`ANativeWindow`), hàng đợi chạm, phím, chuột, tay cầm |
| `bionic.c` | Việc phải làm trước tiên trên Android: tắt thẻ con trỏ của `malloc`, chọn màn hình |
| `app/` | App thử nhỏ: liệt kê EXE, chạy bộ thử, mở cửa sổ |
| `adb.sh`, `chay-thu.sh` | Chạy bộ thử qua `adb shell`, không cần app |

Phiên bản, theo app Vigil PC: `compileSdk 35`, AGP 8.4.2, Gradle 8.14.5, CMake 3.22.1, NDK 27.1 (`27.1.12297006`), chỉ `arm64-v8a`.
Khác một chỗ: `minSdk 29` thay vì 26. Dưới Android 10, mỗi biến `__thread` là một lời gọi hàm có thể cấp bộ nhớ, mà engine đọc nó trong signal handler. App chính vẫn giữ 26, chỉ ẩn engine mới trên máy cũ.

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

## Cách 2: app thử

Android Studio: File > Open, chọn thư mục `android/`, để nó tải SDK 35 và NDK 27.1, rồi bấm Run.

Dòng lệnh: thư mục này không kèm Gradle wrapper. Chép `gradlew`, `gradlew.bat`, `gradle/` từ kho Vigil PC sang (cùng Gradle 8.14.5), rồi:
```
cd android
echo "sdk.dir=$HOME/Android/Sdk" > local.properties
./gradlew :app:assembleDebug
adb install -r app/build/outputs/apk/debug/app-debug.apk
```
Thử đúng mức quyền của Vigil PC thì thêm `-PvigilTarget=28`.

Chép EXE vào app rồi mở "Vigil Thử" (mở app một lần trước để nó tạo thư mục):
```
adb push engine/build/guest/. /sdcard/Android/data/com.vigil.thu/files/exe/
```
- **Chạy bộ thử**: chạy từng EXE tự kiểm trong tiến trình sạch, kết quả ở `files/ketqua/bo-thu.txt`.
- **Chạm** một EXE: mở có cửa sổ, trong tiến trình `:engine`. Một ngón là chuột trái, thêm ngón thứ hai là chuột phải. Nút Back có bàn phím và đóng chương trình.
- **Giữ** một EXE: chạy như dòng lệnh, xem chữ in ra.

Lấy kết quả và nhật ký:
```
adb pull /sdcard/Android/data/com.vigil.thu/files/ketqua
adb logcat -s vigil
```

Nếu bộ thử báo không có `libvigilrun.so`: bản AGP đó không đóng gói tệp chạy. Chép nó vào `app/src/main/jniLibs/arm64-v8a/` rồi dựng lại (chưa kiểm AGP 8.4.2 làm thế nào).

## Lựa chọn hữu ích

Ô chữ trên cùng của app, hoặc biến môi trường khi dùng adb:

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
| `nt_crt_ext.h`: `CMPLX`, `CMPLXF` | Có thể không có, làm hỏng bản dịch. Clang với glibc cũng thiếu | Thêm `#ifndef CMPLX`, `#define CMPLX(a, b) ((double _Complex){ a, b })`, và bản `CMPLXF` tương tự |
| `Makefile`: thiếu `-ffp-contract=off` | gcc và clang gộp nhân với cộng trên ARM64, kết quả số thực có thể khác x86 | Thêm vào `FLAGS`. CMake ở đây đã có |
| `jit.c`, `nt_core.c`: `SYS_memfd_create`; `FlushProcessWriteBuffers`: `SYS_membarrier` | Bộ lọc của Android có thể trả SIGSYS và giết tiến trình thay vì trả lỗi | Xem `do-may.txt` trước. Bị chặn thì cài handler SIGSYS trả `-ENOSYS` (AND-08); `membarrier` thay bằng dừng luồng qua `poll` |
| `nt_core.c` `/proc/stat` | App không đọc được, `GetSystemTimes` ra 0 | Tính ước từ `CLOCK_BOOTTIME` và `CLOCK_PROCESS_CPUTIME_ID` |
| `nt_net.c` `/etc/resolv.conf` | Không có tệp này, danh sách DNS rỗng | App hỏi `ConnectivityManager`, đưa xuống bằng biến môi trường, `nt_net.c` đọc biến đó trước |
| `nt_net.c` `/proc/net/route` | Từ Android 10 app không đọc được | Lấy cổng mặc định cùng đường với DNS |
| `nt_core.c` ổ C: mặc định, `nt_crt_stdio.c` `tmpfile`, `nt_proc.c` thư mục chạy | Không có `/tmp`, có thể không có `HOME` | Luôn đặt `--root`, `HOME`, `TMPDIR`. App và hai script ở đây đã đặt |
| `nt_shared.c` luồng giờ | Ngăn xếp 64 KB, không xem kết quả `pthread_create` | Nâng lên 128 KB, hỏng thì tự cập nhật ngay khi bị đọc |
| `nt_seh.c` `on_signal` gọi `_exit(3)` khi lỗi không thuộc engine | Trong app, lỗi của Java hay driver sẽ mất dấu vết | Giữ handler cũ của `sigaction` và gọi lại nó (AND-09) |
| `nt_proc.c` `/proc/self/exe` | Trong app, đó là `app_process` | Đã có `VIGIL_CHILD`, app đặt sẵn |
| `jit.c` `getauxval(AT_HWCAP)` | Máy có nhân to và nhân nhỏ khác tính năng thì có thể gặp SIGILL | `vigil-probe` thử LSE và CRC trên từng nhân. Có nhân thiếu thì tắt cho cả máy |
| `nt_gui.c` XInput trả "chưa cắm" | Tay cầm chưa nối | Gọi `vigil_pad_read`, `vigil_pad_rumble` (khai `weak`) của `screen_android.c` |

Trang 16 KB: chạy bản liên kết tĩnh bằng `qemu-aarch64 -p 16384` thấy `hello`, `threads`, `seh`, `gui`, `crt` đạt. Hai chỗ hỏng: `MapViewOfFile` trong `files.exe` (LastError 8) và `MEM_DECOMMIT` trong `sys.exe`. Máy trang 4 KB không gặp hai lỗi này.

## Chưa làm

- Đóng băng luồng Windows khi app ra nền (AND-13). Hiện chỉ im tiếng, chương trình vẫn chạy.
- Ghép cửa sổ Vulkan với cửa sổ khác (GUI-03). Vulkan lấy cả mặt vẽ.
- Nhịp theo vsync thật (`AChoreographer`), vùng bẩn khi chép khung.
- Xin tiêu điểm tiếng khi có cuộc gọi, micro, nút ảo trên màn hình.
