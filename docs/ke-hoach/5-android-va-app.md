# Chương 5: Android và ứng dụng Vigil PC

Chương này đưa engine từ "chạy được trên Linux ARM64 giả lập" thành "engine thứ hai trong Vigil PC", nằm cạnh bản Wine và Box64, chọn riêng cho từng app và mặc định tắt.
Gồm tám phần: dịch và đóng gói (AND-01 tới 04), tiến trình và luật của Android (05 tới 12), màn hình và nhập (13 tới 18), tệp (19 tới 23), giao diện (24 tới 31), dữ liệu người chơi (32, 33), phát hành (34 tới 38), quy trình phát triển và kiểm thử (39 tới 45).
Thứ tự làm: 01, 02, 39, 40 để có số đo trên máy thật. Kế đó 05, 07, 08, 09, 03. Rồi 13, 17, 19, 24, 25, 29 để có một vòng chơi trọn vẹn. Phần còn lại theo mốc.
Điểm thuận: engine không chạy tệp thực thi nào nằm trong thư mục dữ liệu, nên không bị buộc giữ `targetSdkVersion 28` như bản Wine hiện nay.
Ba rủi ro lớn nhất:
1. Vùng địa chỉ dưới 4 GB. Tiến trình app sinh từ Zygote đã có sẵn heap và ảnh khởi động của ART ở đó, nên trang `0x7FFE0000` và phần mềm 32 bit có thể không có chỗ (AND-05, AND-06).
2. Trọn game và engine nằm chung một tiến trình lớn. Android giết tiến trình đó khi thiếu RAM là mất phiên chơi (AND-10, AND-12).
3. Quyền đọc thư mục game lớn khác nhau theo đời Android và kênh phân phối (AND-20, AND-21, AND-36).
Quy ước nguồn: "đã đọc" kèm tên trang là điều đọc được trong lần viết này. "chưa kiểm" là hiểu biết chung, phải thử trên máy hoặc đọc nguồn trước khi dựa vào.

## A. Dịch và đóng gói

### AND-01 · Dịch engine bằng NDK và đóng gói
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: không
- **Vì sao:** Makefile hiện chỉ biết `gcc` và `aarch64-linux-gnu-gcc`, tức là glibc. Chưa có tệp nào của engine chạy được trên Android.
- **Làm:**
  - Thêm `engine/android/CMakeLists.txt` và đích `make android` gọi NDK qua tham số `NDK=`. Khoá một bản NDK và ghi vào `engine.json`. App đang dùng NDK 24 cho mã cũ và 27.1 cho `native-runtime`, engine dùng 27.1 hoặc mới hơn và không đụng hai bản kia.
  - Đích dịch là `aarch64-linux-android29`. Từ API 29 clang dùng TLS thật của ELF. Dưới mức đó mỗi lần đọc `self` là một lời gọi hàm có thể cấp bộ nhớ, không an toàn trong signal handler. App vẫn giữ `minSdkVersion 26`, chỉ ẩn engine mới trên máy dưới Android 10.
  - Ra hai tệp từ cùng mã nguồn: `libvigilengine.so` cho tiến trình app, và `libvigilrun.so` là tệp chạy PIE mang tên `.so` để bộ cài giải nén vào `nativeLibraryDir`.
  - Cờ: `-O2 -fvisibility=hidden -ffp-contract=off -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384 -Wl,-z,relro,-z,now -Wl,--no-undefined -Wl,--gc-sections -Wl,--build-id=sha1`. `-ffp-contract=off` cần thiết vì clang có thể gộp nhân và cộng thành FMA, làm sai kết quả so với x86. Thêm `-fno-strict-aliasing` nếu bộ thử cho thấy cần.
  - Xuất đúng các hàm `vigil_*` và `JNI_OnLoad` qua version script. Mọi ký hiệu khác ẩn, vì trong cùng app đã có hơn hai mươi thư viện `.so` khác.
  - Liên kết động với libc, libm, liblog, libandroid. Không liên kết tĩnh libc vì driver Vulkan do linker của máy nạp. Nếu sau này có mã C++ thì dùng `c++_static` và ẩn ký hiệu, để không đụng `libc++_shared.so` của app.
  - Bản phát hành chạy `llvm-strip --strip-unneeded`. Bản còn ký hiệu cất theo build-id trong thư mục `symbols/`, là thứ AND-41 dùng để đọc dấu vết lỗi.
- **Đạt khi:** `make android` ra hai tệp không cảnh báo mới. `llvm-readelf -lW` cho thấy mọi đoạn LOAD căn 16384. `llvm-nm -D` chỉ thấy tên trong version script. `hello.exe` in đúng chữ trên một máy thật qua `adb shell`.
- **Lùi:** nếu clang của NDK cho kết quả số thực khác gcc ở `cpu_diff`, tách `interp.c` ra dịch với `-O1` để khoanh lệnh lệch rồi sửa mã, không tắt tối ưu cả engine.

### AND-02 · Sửa mọi chỗ dựa vào glibc
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-01
- **Vì sao:** bionic khác glibc ở vài chỗ mà bộ dịch không báo, chỉ hỏng lúc chạy.
- **Làm:**
  - `dladdr` trong `on_signal` của `nt_seh.c`: bionic phải giữ khoá của linker, nên lỗi xảy ra đúng lúc một luồng khác đang `dlopen` có thể treo (chưa kiểm trên máy). Thay bằng so khoảng: bảng `region[]` của `jit.c`, khoảng mã của chính engine lấy từ `__ehdr_start` và `etext`, còn lại coi là mã lạ.
  - `static __thread u8 alt[32768]` cũng ở `nt_seh.c`: đổi sang `mmap` 64 KB có trang canh ở đáy, trả lại ngăn xếp tín hiệu cũ và gỡ vùng nhớ khi luồng tắt. bionic đã cấp sẵn ngăn xếp tín hiệu cho mỗi pthread, nên phải lưu cái cũ.
  - Con trỏ có thẻ: từ Android 11, `malloc` của app nhắm API 30 trở lên có thể trả con trỏ mang thẻ ở byte cao nhất (chưa kiểm lại trên nguồn). `malloc` của `nt_crt.c` và `HeapAlloc` đang đưa thẳng con trỏ đó cho mã Windows, vốn hay cất dữ liệu vào 16 bit cao. Tắt bằng `android:allowNativeHeapPointerTagging="false"` và `mallopt(M_BIONIC_SET_HEAP_TAGGING_LEVEL, M_HEAP_TAGGING_LEVEL_NONE)` ngay đầu `vigil_init`, trước khi có luồng nào.
  - scudo dừng cả tiến trình khi chương trình giải phóng hai lần. Windows thật nhiều khi bỏ qua. Ghi nguyên nhân này vào AND-29. Heap riêng của engine là việc của chương 1.
  - Kiểm giá trị trả về của mọi `pthread_create`. `nt_shared.c` xin ngăn xếp 64 KB và không xem kết quả. Mọi cỡ ngăn xếp phải là bội của trang máy và chừa chỗ cho TLS tĩnh.
  - Không có `/tmp` và có thể không có `HOME`: `vigil_init` nhận đường dẫn gốc, thư mục tạm và thư mục cache từ app, không đoán. Hàm tìm thư mục tạm ở `nt_crt_stdio.c` lùi về "." phải bỏ.
  - `/proc/stat` bị chặn với app nên `GetSystemTimes` ra toàn 0. Tính thay bằng `CLOCK_BOOTTIME` và `CLOCK_PROCESS_CPUTIME_ID`, ghi rõ đây là số ước.
  - `nhip_ledger page` căn 4096: đổi thành 16384 nếu trang này được chia sẻ giữa hai tiến trình.
- **Đạt khi:** `sys.exe`, `threads.exe`, `seh.exe`, `files.exe` tự kiểm đạt trong tiến trình app trên Android 10 và trên một máy Android 14 trở lên. Một phép thử mới gây lỗi truy cập trong lúc luồng khác gọi `dlopen` 10.000 lần mà không treo. Địa chỉ `malloc` trả cho Windows luôn dưới 2^47.

### AND-03 · Những điều chỉ đúng trong qemu
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-01, CPU-01
- **Vì sao:** 550.000 khối JIT đã đạt, nhưng qemu chạy trên máy x86 che mất lỗi thứ tự bộ nhớ và lỗi cache lệnh. Hai loại lỗi này chỉ lộ trên chip thật, thường dưới dạng treo ngẫu nhiên.
- **Làm:** viết `engine/tests/may_that.c`, chạy trước cả bộ thử EXE:
  - Thứ tự nhớ: các mẫu MP, SB, LB, IRIW viết bằng mã x86, dịch qua JIT, chạy 10 triệu vòng trên từng cặp nhân mạnh và nhân nhỏ. Kết quả x86 cấm thì phải bằng 0.
  - Cache lệnh: một luồng sinh khối và vá chỗ nhảy, luồng khác trên nhân khác chạy ngay. Có cả hai kiểu vùng mã của `new_region`.
  - Lệnh nguyên tử vắt qua ranh giới 16 byte và 64 byte: chip thật có thể báo SIGBUS, qemu thì không. Đường xử lý phải vẫn nguyên tử giữa các luồng.
  - `AT_HWCAP` đọc một lần cho cả máy: chạy thử một lệnh LSE và một lệnh CRC trên từng nhân sau khi ghim luồng. Nhân nào báo SIGILL thì tắt tính năng đó cho cả máy.
  - Đồng hồ: `CNTFRQ_EL0` trên máy thật khác qemu. Kiểm `QueryPerformanceFrequency` nhân chia không tràn sau 30 ngày bật máy, và `CNTVCT` không lùi khi luồng đổi nhân.
  - Đọc `ESR` trong khung tín hiệu: nếu nhân của máy không ghi bản ghi `0x45535201` thì `arm_stores` phải ra cùng kết quả đọc hay ghi.
- **Đạt khi:** `may_that` chạy 0 lỗi trong 30 phút trên ít nhất hai họ chip khác nhau, và vẫn đạt khi bật `VG_JIT_DUAL`, `VG_NO_LSE`.
- **Lùi:** mẫu nào sai thì tạm phát rào chắn đầy đủ quanh nhóm lệnh đó và mở việc cho chương 1.

### AND-04 · Cổng nối và gói AAR cho Vigil PC
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-01
- **Vì sao:** kho engine và kho VigilPC phải đi độc lập, vì bản 4.6.x đang sửa liên tục.
- **Làm:**
  - Tệp `engine/android/vigil_android.h`: `VigilConfig` có trường đầu là cỡ và số hiệu giao diện, rồi thư mục gốc, bảng ổ đĩa, đường dẫn EXE, tham số, biến môi trường, tệp thiết lập, fd của nhật ký và fd của hồ sơ lỗi. Các hàm: `vigil_init`, `vigil_start`, `vigil_pause`, `vigil_resume`, `vigil_stop`, `vigil_surface_set`, `vigil_surface_clear`, `vigil_input`, `vigil_trim`, `vigil_stats`.
  - Lớp Java mỏng `EngineBridge` trong AAR. Mọi luật chọn lựa nằm ở app, engine chỉ nhận lệnh.
  - Đầu ra là `vigil-engine-android-<phiên bản>.aar` gồm hai `.so`, lớp Java, `engine.json` (phiên bản, số giao diện, API tối thiểu, SHA-256 từng tệp, danh sách công tắc và mặc định), giấy phép.
  - VigilPC nhận qua thư mục `.vigil/engine5/` và thuộc tính Gradle `vigilEngine5`, kiểm SHA-256 lúc dựng, đúng cách `app/build.gradle` đang làm với gói âm thanh. Không có thuộc tính thì APK không chứa byte nào của engine mới.
  - `main.c` tách thành phần dòng lệnh và `vigil_start` dùng chung, bỏ biến toàn cục `g_argv` trỏ vào `argv` của máy.
- **Đạt khi:** dựng APK 4.6.x không có `vigilEngine5` cho ra danh sách tệp giống hệt trước. Bật lên thì chỉ thêm hai `.so` và lớp của AAR. Số giao diện lệch thì app báo "engine không khớp" thay vì sập.

## B. Tiến trình và luật của Android

### AND-05 · Tiến trình riêng cho engine
Mốc: M1 | Cỡ: L | Mức: bắt buộc | Cần trước: AND-02, AND-04
- **Vì sao:** engine đổi signal handler, chiếm vùng địa chỉ cố định và kết thúc bằng `_exit`. Không thể ở chung với màn hình thư viện.
- **Làm:**
  - `EngineActivity` khai `android:process=":engine"`, `exported="false"`, `singleTask`, giữ `configChanges` như `XServerDisplayActivity`. Activity nằm ngay trong tiến trình engine, nên Surface, cảm ứng, tiếng và Vulkan không phải qua ranh giới tiến trình. Đây là điểm khác lớn so với đường Vortek hiện nay.
  - Không dùng `isolatedProcess`: thuộc tính này chỉ có cho service, và tiến trình cô lập mất quyền tới tệp của app, mạng, có thể cả thiết bị GPU (chưa kiểm phần GPU).
  - Thiết lập đi qua một tệp JSON ghi sẵn cùng một mã phiên dùng một lần trong Intent. Không đọc `SharedPreferences` từ hai tiến trình, vì lớp đó không đồng bộ giữa tiến trình.
  - Mã Windows chạy trên pthread riêng, không bao giờ trên luồng giao diện. Chỉ một luồng gọi ngược Java được gắn vào máy ảo.
  - Vùng địa chỉ: ngay trong `JNI_OnLoad`, trước mọi thứ khác, thử giữ trang `0x7FFE0000`, vùng `0x140000000` và vùng dưới 4 GB còn trống bằng `MAP_FIXED_NOREPLACE`. In bản đồ `/proc/self/maps` phần dưới 4 GB vào nhật ký một lần cho mỗi đời máy. Nếu trang giờ của Windows đã bị chiếm thì chuyển sang tiến trình sạch (AND-06).
  - Mỗi lần chơi là một tiến trình mới. Thoát game là tiến trình tự kết thúc, nên không có trạng thái cũ sót lại.
- **Đạt khi:** mở và thoát `gui.exe` 100 lần liên tiếp, mỗi lần một PID mới, tiến trình chính không đổi PID, RAM tiến trình chính không tăng quá 5 MB. Bảng địa chỉ bị chiếm có trong nhật ký của ít nhất bốn đời Android.
- **Lùi:** nếu ART chiếm địa chỉ bắt buộc trên một đời máy, dùng AND-06 và chuyển ảnh qua `AHardwareBuffer`.

### AND-06 · Tiến trình sạch, không có ART
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-02, AND-04
- **Vì sao:** cần cho ba việc: chạy bộ thử bằng đúng quyền của app, tiến trình con của `CreateProcess` (NT-01 xây trên việc này), và phần mềm 32 bit vốn cần trọn 4 GB đầu. Gọi `fork` rồi chạy tiếp trong tiến trình có ART là không an toàn.
- **Làm:**
  - Chạy `nativeLibraryDir/libvigilrun.so` bằng `posix_spawn`. Tệp này nằm trong vùng cài đặt chứ không trong thư mục nhà. Trang thay đổi của Android 10 (đã đọc) chỉ cấm `execve` tệp trong thư mục nhà ghi được. Cần `extractNativeLibs="true"`, hiện app đã bật.
  - Đặt `PR_SET_PDEATHSIG` là SIGKILL và kiểm lại PID cha ngay sau đó, để không có tiến trình mồ côi, như khi launcher của Wine thoát mà để lại tiến trình con.
  - Truyền ổ cắm Unix, trang sổ khung và fd nhật ký qua số fd cố định. Đóng mọi fd khác.
  - Hiện hình từ tiến trình này: gửi `AHardwareBuffer` và fence qua ổ cắm về `EngineActivity`, bên đó trình bằng `ASurfaceTransaction`. Phần này chỉ làm khi AND-05 báo cần hoặc khi tới phần mềm 32 bit.
  - Tiến trình kiểu này bị Android 12 trở lên tính là "tiến trình ma" (xem AND-11), nên game chính vẫn ưu tiên `EngineActivity`.
- **Đạt khi:** `hello.exe` tới `cpp.exe` đạt trong tiến trình sinh từ app. Giết tiến trình cha thì con mất trong 1 giây. Vùng dưới 4 GB trống ít nhất 3 GB liền trên máy thử, hoặc con số thật được ghi lại.

### AND-07 · Bộ nhớ chạy mã, W^X và SELinux
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-05
- **Vì sao:** không có trang chạy được thì chỉ còn bộ thông dịch, quá chậm cho mọi game.
- **Làm:** ghi bảng luật dưới đây vào mã dưới dạng phép dò, không dưới dạng niềm tin.

| Việc | Nhắm API 28 | Nhắm API 29 trở lên | Căn cứ |
|---|---|---|---|
| `execve` tệp trong thư mục nhà của app | được | bị cấm | đã đọc `app_neverallows.te` và trang thay đổi Android 10 |
| `dlopen` tệp `.so` trong thư mục nhà | được | được, nhưng có dòng `auditallow` nên có thể bị siết sau này | đã đọc `untrusted_app_all.te` |
| Vùng nặc danh vừa ghi vừa chạy (`execmem`) | được | được | `app_neverallows.te` không cấm. Dòng cho phép ở tệp khác, chưa kiểm |
| `memfd` ánh xạ hai lần, một ghi một chạy | được | được | chưa kiểm |
| Mở thẳng `/dev/ashmem` | được | bị cấm, phải dùng `ASharedMemory` | đã đọc trang thay đổi Android 10 |
| `io_uring`, `userfaultfd` | bị cấm | bị cấm | đã đọc `app_neverallows.te` |

  - `new_region` thêm phép thử thật: ghi hai lệnh, xoá cache, chạy, so kết quả, cho cả hai cách. Ghi cách đã chọn vào `vigil_stats`. Công tắc `VG_JIT_DUAL` đã có trở thành ba giá trị: tự chọn, một vùng, hai vùng.
  - Hỏng cả hai cách thì báo người dùng "Máy này không cho phép dịch mã" trong AND-28, vẫn cho chạy bộ thông dịch để mở phần mềm nhẹ. Một số bản Android tăng cường bảo mật có công tắc chặn riêng cho app.
  - Hai vùng nhớ dùng `memfd` tính vào RAM chia sẻ, phải cộng đúng ở AND-12.
  - Giữ nguyên điều đã đúng: `prot_host` không bao giờ trả `PROT_EXEC` cho trang của Windows. Thêm một phép kiểm lúc chạy thử để không ai vô tình đổi. Nhờ vậy EXE nằm trên thẻ nhớ gắn `noexec` vẫn chạy.
- **Đạt khi:** phép dò chạy trong tiến trình app với `targetSdkVersion` 28 và 35 trên Android 10 tới đời mới nhất đang có, kết quả nằm trong bảng của TST-01. Bộ thử EXE đạt với cả hai cách.

### AND-08 · Bộ lọc lời gọi hệ thống và SIGSYS
Mốc: M1 | Cỡ: S | Mức: bắt buộc | Cần trước: AND-02
- **Vì sao:** app Android bị lọc lời gọi hệ thống. Gọi nhầm một số bị cấm thường là SIGSYS và mất tiến trình, chứ không phải lỗi `ENOSYS` như trên Linux (chưa kiểm theo từng đời máy).
- **Làm:**
  - Mọi lời gọi thô của engine đi qua `sys_try(nr, ...)`. Lần đầu tiên thử từng số trong một luồng có handler SIGSYS: handler đặt `x0 = -ENOSYS` rồi về. Kết quả lưu thành bảng có hay không.
  - Danh sách hiện có trong mã: `futex` (gồm `FUTEX_CMP_REQUEUE_PRIVATE`), `memfd_create`, `membarrier`, `getrandom`, `gettid`. Danh sách dự kiến và đường lùi: `rseq` (không dùng), `io_uring` (không dùng, đã đọc là bị cấm), `userfaultfd` (thay bằng `mprotect` và SIGSEGV), `futex_waitv` (thay bằng futex riêng mỗi luồng như `nt_thread.c` đang làm), `process_vm_readv`, `perf_event_open`, `sched_setattr` (không dựa vào).
  - `membarrier` không có thì `FlushProcessWriteBuffers` gửi yêu cầu dừng qua `poll` cho từng luồng.
  - Handler SIGSYS giữ lại suốt phiên, ghi số lời gọi vào hồ sơ lỗi, để thư viện khác trong tiến trình không làm mất game.
- **Đạt khi:** phép thử cố ý gọi năm số bị cấm và một số không tồn tại, tiến trình vẫn sống và nhận `ENOSYS`. Bảng có hay không được ghi cho mỗi đời Android.

### AND-09 · Tín hiệu khi có và không có ART
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-02, AND-05
- **Vì sao:** engine dựa vào SIGSEGV cho trang canh, trang giờ và SEH. ART cũng dùng SIGSEGV, và bộ ghi lỗi của Android nối vào cùng chỗ.
- **Làm:**
  - `sigaction` trong tiến trình app đi qua lớp nối tín hiệu của ART: ART xem trước, không phải của nó mới tới engine. Đo giá một lần lỗi trang trong cả hai loại tiến trình. Chênh nhiều thì chuyển các chỗ hay lỗi sang kiểm bằng mã.
  - Cài handler sau khi Activity đã tạo xong, lưu lại handler cũ của từng tín hiệu. Lỗi không thuộc mã đã dịch, không thuộc engine và không thuộc luồng Windows thì gọi handler cũ để Android ghi tombstone. Hiện `on_signal` gọi `_exit(3)` trong trường hợp này.
  - Không đụng SIGQUIT (ART dùng để ghi dấu vết khi app treo), SIGUSR1, và các tín hiệu thời gian thực mà bionic giữ riêng.
  - Mặt nạ tín hiệu: luồng Windows mở SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGTRAP, SIGSYS và chặn phần còn lại.
  - Bộ báo lỗi kiểu bên thứ ba không được gắn vào tiến trình `:engine`.
  - Luồng giao diện không bao giờ chờ khoá của engine quá 100 mili giây, để không bị báo "ứng dụng không phản hồi".
- **Đạt khi:** `seh.exe` đạt trong tiến trình app và trong tiến trình sạch. Một lỗi cố ý trong mã Java của `:engine` vẫn ra tombstone hoặc dấu vết ART bình thường. Bảng số đo giá một lần lỗi trang có trong báo cáo.

### AND-10 · Khi tiến trình engine chết và mở lại
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-05
- **Vì sao:** `die()` gọi `_exit(127)`, game có thể tự thoát, Android có thể giết vì thiếu RAM. Người chơi phải luôn biết chuyện gì đã xảy ra.
- **Làm:**
  - Tệp phiên `files/engine5/run/<mã phiên>.json` ghi từng bước: STARTING, LOADED, FIRST_FRAME, RUNNING, EXIT kèm mã, CRASH kèm loại. Ghi bằng tệp tạm rồi đổi tên.
  - Tiến trình chính theo dõi bằng `linkToDeath` trên một Binder do `EngineActivity` gửi qua service, cộng với việc đọc tệp phiên mỗi lần thư viện hiện lại. Kết hợp `ApplicationExitInfo` (Android 11 trở lên) để phân biệt thiếu RAM, lỗi mã, người dùng vuốt bỏ.
  - Android có thể dựng lại Activity sau khi tiến trình chết. `onCreate` kiểm mã phiên dùng một lần: đã dùng rồi thì `finish()` ngay, không bao giờ tự chạy lại game.
  - Không tự mở lại. Màn hình AND-29 có nút "Chơi lại". Ba lần liên tiếp chết trước FIRST_FRAME thì AND-35 vào cuộc.
  - Lúc mở app, dọn tiến trình con còn sót theo UID và thời điểm sinh, không chỉ theo PID.
- **Đạt khi:** giết `:engine` bằng `kill -9`, bằng lỗi mã, bằng vuốt khỏi danh sách và bằng ép hết RAM: bốn trường hợp ra bốn lời giải thích đúng, thư viện hiện lại trong 2 giây, game không tự chạy lại.

### AND-11 · Chạy nền, service, tiến trình ma, giữ máy thức
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-05
- **Vì sao:** người chơi hay rời game để trả lời tin nhắn rồi quay lại.
- **Làm:**
  - Mặc định khi rời màn hình là đóng băng game (AND-13), không cần chạy nền. Service nền trước chỉ giữ cho tiến trình khó bị giết hơn.
  - Dùng lại `ForegroundService` ở tiến trình chính. Service này buộc (`bindService`) vào một service rỗng trong `:engine` để hai bên cùng mức ưu tiên.
  - Loại service: bản hiện tại khai `mediaPlayback`. Trang loại service của Android (đã đọc) mô tả loại này là tiếp tục phát tiếng hay hình từ nền, và nói từ Android 14 phải khai loại cho mọi service nền trước. Bản nhắm API 34 trở lên khai `specialUse` kèm thuộc tính `PROPERTY_SPECIAL_USE_FGS_SUBTYPE` ghi rõ "giữ phiên phần mềm Windows của người dùng". Loại này bị xét khi đưa lên cửa hàng (đã đọc). Bị từ chối nâng cấp thì game vẫn chạy, như mã hiện nay đang làm.
  - Tiến trình ma: Android 12 trở lên giới hạn số tiến trình con do app tự sinh và giết tiến trình con ngốn CPU khi app ở nền (chưa kiểm con số từng đời máy). Tiến trình khai bằng `android:process` không thuộc loại này, là một lý do nữa để chọn AND-05. Tiến trình con của Windows phải bị đóng băng ngay khi app rời màn hình.
  - Giữ máy thức: khi chơi dùng `FLAG_KEEP_SCREEN_ON`. Khoá đánh thức một phần chỉ bật khi người dùng chọn "chạy tiếp khi tắt màn hình", và tự nhả khi phiên chết.
  - Trạng thái Android đóng băng tiến trình nền: sau khi rã đông, đồng hồ nhảy xa. Xử lý chung ở AND-13.
- **Đạt khi:** rời game 30 phút với màn hình tắt rồi quay lại: phiên còn sống trên máy đủ RAM, tiến trình dùng dưới 1% một nhân lúc đóng băng, không còn khoá đánh thức nào trong `dumpsys power` sau khi thoát.

### AND-12 · RAM, thiếu bộ nhớ và giới hạn của từng máy
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: AND-07, AND-10, MEM-01
- **Vì sao:** hồ sơ của Vigil PC đã ghi nhiều lần bị giết với lý do LOW_MEMORY khi chơi Elden Ring, kể cả lúc đang ở trước mặt.
- **Làm:**
  - Một bảng sổ RAM trong engine: nhớ của game, mã đã dịch, bảng tra khối, bộ đệm tệp, ART, GPU. In ra HUD và nhật ký. Không cộng trùng trang chia sẻ.
  - Ngân sách tính từ `/proc/meminfo`, `getMemoryInfo().threshold` và RAM tổng, không dùng hằng số theo máy. `GlobalMemoryStatusEx` báo số đã trừ phần dành cho Android, để game tự chọn mức tải hợp lý.
  - Nấc xử lý khi căng: bỏ bộ đệm tệp, bỏ khối mã lạnh (cần bộ thu hồi mã của chương 1), gợi ý nén trang lạnh bằng `madvise`, cuối cùng ghi tệp phiên "sắp thiếu RAM". Không nấc nào đổi chất lượng hình.
  - Nối `onTrimMemory` và các tín hiệu mà `MemoryEngine.java`, `MemoryPressure.java` đang tính, qua `vigil_trim(mức)`. Chính sách ở app, việc làm ở engine.
  - Đời Android mới có thể áp trần RAM cho từng app theo RAM máy (chưa kiểm). Đọc lý do trong `ApplicationExitInfo` để nhận ra trần này và ghi thành loại riêng.
  - `RLIMIT_NOFILE`, số vùng ánh xạ tối đa của tiến trình: đọc lúc khởi động. Bảng trang của `VirtualProtect` 4 KB có thể xé vùng nhớ thành hàng chục nghìn mảnh, phải đếm và cảnh báo khi quá 80% giới hạn.
- **Đạt khi:** một EXE thử cấp phát dần tới mức căng: engine đi đủ các nấc theo thứ tự trong nhật ký. Trên máy 6 GB, 8 GB và 12 GB, tổng trong sổ RAM lệch với PSS của Android dưới 5%.

## C. Màn hình và nhập

### AND-13 · Vòng đời Surface, đóng băng và chạy tiếp
Mốc: M1 | Cỡ: L | Mức: bắt buộc | Cần trước: AND-05, GUI-01
- **Vì sao:** Surface mất mỗi lần rời app, tắt màn hình, đổi cửa sổ. Dùng tiếp một Surface đã mất là sập.
- **Làm:**
  - `SurfaceView` với `SurfaceHolder.Callback`. `surfaceCreated` gọi `vigil_surface_set` kèm số thế hệ. `surfaceDestroyed` gọi `vigil_surface_clear` và chỉ về khi engine đã thả hết tham chiếu, tối đa 500 mili giây rồi ghi lỗi.
  - Đường vẽ bằng CPU của GUI-01 trình bằng `ANativeWindow_lock` ở bản đầu. Đường Vulkan của D3-01 huỷ và dựng lại swapchain, trả `VK_ERROR_SURFACE_LOST_KHR` hoặc giữ game chờ cho tới khi có Surface mới, để game không thấy cửa sổ bị mất.
  - Đóng băng: `vigil_pause` đặt `poll` cho mọi luồng Windows, chờ từng luồng về ranh giới lệnh hoặc xác nhận đang nằm chờ trong API, ngừng tiếng, ngừng nộp GPU. Thay cho việc gửi SIGSTOP từ ngoài như hiện nay, vốn từng để sót tiến trình đứng mãi.
  - Đồng hồ khi chạy tiếp: có công tắc "dừng giờ trong lúc đóng băng" cho `QueryPerformanceCounter`, `GetTickCount64`, `timeGetTime` và trang giờ, dùng chung một độ lệch. Giờ thật (`GetSystemTime`) luôn đúng. Mặc định bật, tắt được cho phần mềm mạng.
  - Cửa sổ Windows nhận `WM_ACTIVATEAPP` với giá trị 0 trước khi đóng băng và 1 sau khi chạy tiếp.
- **Đạt khi:** `khoi.exe` qua 200 vòng rời app, quay lại, tắt mở màn hình tự động không sập, không treo, khung đầu lên trong 500 mili giây. CPU lúc đóng băng dưới 1%.

### AND-14 · Xoay, chia đôi, máy gập, hình trong hình, màn hình ngoài
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-13
- **Vì sao:** cùng một game phải sống qua mọi thay đổi cỡ cửa sổ, và người dùng máy gập, máy tính bảng, màn hình rời là nhóm chơi nhiều.
- **Làm:**
  - Tự xử lý `configChanges` gồm cả `density` và `smallestScreenSize` như Activity cũ. Đổi cỡ chỉ đổi phép co giãn khi trình, không đổi độ phân giải mà game đang dùng.
  - Bốn kiểu vừa khung: giữ tỷ lệ có viền, kín màn hình, đúng từng điểm, và theo cỡ của game. Toạ độ chạm và chuột đi qua cùng một ma trận ngược.
  - Vùng tai thỏ và thanh điều hướng: ẩn thanh hệ thống, cho lựa chọn vẽ dưới tai thỏ, nút ảo luôn nằm trong vùng an toàn.
  - Hình trong hình: tiếp tục chạy, tắt nút ảo, giới hạn nhịp trình. Dùng tỷ lệ của game trong khoảng Android cho phép như `enterFloatingWindow` đang làm.
  - Chia đôi và cửa sổ tự do: chỉ đóng băng ở `onStop`, không phải ở `onPause`.
  - Màn hình ngoài: `Presentation` hoặc mở Activity trên màn hình đó, bàn điều khiển cảm ứng ở lại điện thoại. Rút dây thì trở về trong một khung.
  - Máy nhắm API 36 trên màn hình lớn có thể bỏ qua khoá hướng xoay (chưa kiểm). Vì vậy Activity phải chạy đúng cả khi đứng dọc.
- **Đạt khi:** kịch bản tự động xoay 20 lần, gập mở 20 lần trên máy giả lập gập, vào ra hình trong hình 20 lần: không mất phiên, chạm đúng điểm với sai số dưới 1 điểm ảnh của game.

### AND-15 · Tần số quét và nhịp trình
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-13, SYN-01
- **Vì sao:** màn 60, 90, 120, 144 Hz cho nhịp khung khác nhau. Khung 30 hình mỗi giây rơi sai nhịp thì vẫn giật dù số trung bình đẹp.
- **Làm:**
  - Báo nhịp mong muốn bằng `ANativeWindow_setFrameRate` khi có, chọn chế độ qua `preferredDisplayModeId` khi người dùng ép.
  - Lấy mốc quét từ `AChoreographer`, trên Android 13 trở lên lấy thêm mốc trình dự kiến của khung. Đưa vào `nhip_pacer` làm lưới, thay cho giãn đều theo đồng hồ.
  - Trình theo mốc: `VK_GOOGLE_display_timing` hoặc `ASurfaceTransaction_setDesiredPresentTime` tuỳ máy có gì.
  - Giới hạn khung là lựa chọn của người chơi, tắt mặc định. Không tự hạ độ phân giải.
- **Đạt khi:** `khoi.exe` khoá 30 và 60 hình trên màn 120 Hz: trên 99% khoảng cách khung đúng bội của một nhịp quét, đo bằng Perfetto. Tổng số khung không giảm so với lúc tắt quá 1%.

### AND-16 · ADPF, nhiệt, chế độ game và nhân CPU
Mốc: M3 | Cỡ: M | Mức: nên | Cần trước: AND-05, SYN-01
- **Vì sao:** máy nóng là mất hiệu năng. Hiện `FrameHints.java` phải xin gợi ý cho luồng của tiến trình khác và có lúc bị từ chối. Engine mới có mọi luồng trong cùng tiến trình nên bỏ được vướng mắc đó.
- **Làm:**
  - Phiên gợi ý bằng `APerformanceHint` ngay trong engine: danh sách luồng lấy từ sổ khung, tức luồng nằm trên đường găng, không phải luồng tốn CPU nhất. Báo riêng thời gian CPU và GPU trên máy hỗ trợ. Máy dưới API 33 gọi qua Java, dưới API 31 bỏ qua.
  - Nhiệt: đọc `AThermal_getThermalHeadroom` và mức nhiệt, ghi vào sổ khung. Nhạc trưởng chỉ được đổi công tắc không đổi hình. Mức nhiệt nghiêm trọng thì báo người chơi, không tự giảm hình.
  - Chế độ game: đọc `GameManager.getGameMode`, báo trạng thái đang tải và đang chơi. Trong `game_mode_config.xml` tắt việc hệ thống tự thu nhỏ hình (`allowGameDownscaling`) và tự ép nhịp khung (tên thuộc tính chưa kiểm lại), vì hai việc đó đổi chất lượng hình.
  - Nhân CPU: app không tự đổi được nhóm nhân của Android. Đọc `sched_getaffinity` sau mỗi lần trở lại màn hình trước, ánh xạ lên số nhân Windows. `SetThreadAffinityMask` của game chỉ là gợi ý, để game không tự nhốt mình vào nhân nhỏ. Số đo cũ của dự án ghi việc kẹp xung qua `sched_setattr` bị nhân hệ điều hành từ chối, nên không dựa vào.
- **Đạt khi:** Perfetto thấy phiên gợi ý với đúng luồng chính của game, có thời gian CPU mỗi khung. Bật tắt bằng một công tắc và so A B B A theo quy trình đo của SYN-01.

### AND-17 · Dùng lại nút ảo, tay cầm, chuột và bàn phím của Vigil PC
Mốc: M1 | Cỡ: L | Mức: bắt buộc | Cần trước: AND-13, INP-01
- **Vì sao:** người dùng đã có hồ sơ nút ảo cho từng game. Không thể bắt họ làm lại.
- **Làm:**
  - `InputControlsView`, `TouchpadView`, `ControlElement` và `GamepadHandler` đang gọi thẳng `XServer` và `WinHandler`. Tách giao diện `GuestInput` gồm phím, chuyển chuột tương đối, đặt chuột tuyệt đối, nút, cuộn, trạng thái tay cầm, rung, chữ. Bản cũ là `XServerInput`, bản mới là `EngineInput` gọi `vigil_input`.
  - Tệp hồ sơ `.icp` và liên kết tay cầm giữ nguyên định dạng. Bảng đổi từ `XKeycode` sang mã quét và mã phím ảo của Windows, có phép thử cho đủ mọi phím.
  - Sự kiện đi qua một vòng đệm không khoá, một bên ghi một bên đọc, mang thời điểm gốc của Android. Gộp các bước di chuột nhưng không gộp nhấn và nhả.
  - Bắt con trỏ khi có chuột ngoài và cảm ứng nhiều ngón như bản cũ. Mất tiêu điểm thì nhả hết phím đang giữ.
  - Bàn phím mềm: `InputConnection` thật để gõ tiếng Việt có dấu, chữ ghép gửi vào INP-01, không giả từng phím.
- **Đạt khi:** mười hồ sơ có sẵn trong `assets/inputcontrols` chạy trên cả hai engine với cùng một bản ghi thao tác và cho cùng chuỗi phím trong `gui.exe`. Độ trễ từ chạm tới `WM_*` có số đo trong bảng. Toàn bộ phép thử nhập của bản 4.6 vẫn đạt sau khi tách giao diện.

### AND-18 · Menu trong game, bảng thông số, bảng tạm
Mốc: M3 | Cỡ: M | Mức: nên | Cần trước: AND-13, AND-17
- **Vì sao:** thoát, đổi nút ảo, bật bàn phím, xem FPS là việc người chơi làm hằng ngày.
- **Làm:**
  - Ngăn kéo giống bản cũ: bàn phím, nút ảo, kiểu vừa khung, bảng thông số, cửa sổ nổi, trình quản lý tiến trình của engine, thoát. Thoát gửi `WM_CLOSE`, chờ có báo đang chờ, rồi mới buộc dừng.
  - Bảng thông số đọc `vigil_stats` từ sổ khung: khung mỗi giây, khung chậm nhất 1%, thời gian chờ, số khối dịch, RAM. Dùng lại `FpsOverlay`.
  - Bảng tạm hai chiều chỉ bật khi người dùng chọn. Android báo người dùng mỗi lần app đọc bảng tạm, nên chỉ đọc lúc game hỏi hoặc lúc bấm dán.
  - Mở địa chỉ web từ `ShellExecute`: hiện địa chỉ và hỏi trước, chỉ nhận http và https.
- **Đạt khi:** đủ mục trên chạy với `gui.exe`. Thoát sạch trả về thư viện trong 3 giây với mã thoát thật của chương trình.

## D. Tệp

### AND-19 · Thư mục ổ C: và ánh xạ ổ đĩa
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-04
- **Vì sao:** engine hiện chỉ biết C: và Z:. Z: là gốc `/`, thứ app Android hầu như không đọc được. Game của người dùng nằm ở Download, thẻ nhớ, ổ OTG.
- **Làm:**
  - Bố cục: `files/engine5/pc/<số>/c` là ổ C:, `files/engine5/pc/<số>/pc.json` là thiết lập, `files/engine5/versions/` là engine tải riêng, `cache/engine5/` là mã đã dịch và shader. Tách hẳn khỏi `vpc11-*` và `vpc17-*` của Wine.
  - Bảng ổ đĩa trong `nt_core.c` thay cho hai trường hợp cứng ở `path_host`, `path_win`, `GetDriveType`, `GetLogicalDrives`: chữ cái, thư mục thật hoặc nguồn SAF, loại (cố định, tháo được), chỉ đọc hay không, nhãn, số sê ri ổn định.
  - Mặc định giống `Container.DEFAULT_DRIVES`: D: là Download, E: là kho chung. Ổ có game đang chạy được gắn vào chữ cái riêng, tối thiểu là đúng thư mục game. Z: tắt trong bản phát hành.
  - Đường dẫn chỉ được phân giải bên trong gốc của ổ. Liên kết mềm trỏ ra ngoài bị từ chối.
  - Thư mục hệ thống trong C: tạo từ một danh sách, không chép cây tệp lớn, nên tạo "PC mới" gần như tức thì.
  - Báo dung lượng trống thật của từng ổ qua `GetDiskFreeSpaceEx`.
- **Đạt khi:** `files.exe` đạt khi thư mục làm việc nằm lần lượt ở C:, D: và một ổ gắn riêng. Tạo PC mới dưới 1 giây trên máy thử. Đường dẫn cố thoát ra ngoài gốc bị từ chối trong phép thử.

### AND-20 · Chạy game lớn tại chỗ, không chép
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-19, AND-36
- **Vì sao:** game vài chục GB không thể chép vào vùng riêng của app.
- **Làm:** ba đường theo thứ tự tốt dần tới kém dần, app dò và chọn:
  - Đường tệp thật tới kho chung. Bản nhắm API 28 dùng quyền đọc ghi kiểu cũ như hiện nay. Bản nhắm API 30 trở lên cần quyền truy cập mọi tệp, là quyền phải giải trình khi lên cửa hàng (chưa kiểm điều kiện mới nhất).
  - Thư mục riêng của app trên kho chung và trên thẻ nhớ (`getExternalFilesDirs`): không cần quyền, đường tệp thật, nhưng gỡ app là mất. Phải nói rõ với người dùng, và không bao giờ dùng làm nơi mặc định cho game họ đã có.
  - Thư mục do người dùng chọn qua SAF (AND-21).
  - Kiểm một lần khi nhập: đọc được, ghi được, tệp lớn hơn 4 GB được (thẻ FAT32 thì không), tạo tệp tạm được. Kết quả hiện thành câu dễ hiểu.
  - Nơi game không ghi được: tuỳ chọn lớp phủ, tệp ghi đi vào `pc/<số>/overlay/<chữ ổ>`, đọc thì xem lớp phủ trước. Game gốc không bị đổi.
- **Đạt khi:** một thư mục game thử trên 50 GB mở được từ bộ nhớ trong, thẻ nhớ và ổ OTG mà dung lượng app không tăng quá 100 MB. Lớp phủ qua được `files.exe` với gốc chỉ đọc.

### AND-21 · Thư mục SAF bằng fd
Mốc: M3 | Cỡ: L | Mức: nên | Cần trước: AND-19
- **Vì sao:** trên bản nhắm API mới không có quyền mọi tệp, SAF là cách duy nhất để đọc thư mục người dùng chọn.
- **Làm:**
  - Tách lớp tệp trong `nt_core.c` thành bảng hàm: mở, xem, liệt kê, tạo, đổi tên, xoá, cắt. Một bản POSIX, một bản SAF gọi sang luồng Java riêng.
  - Bản SAF: `takePersistableUriPermission`, chỉ mục cả cây thư mục lưu trên đĩa gồm tên, id, cỡ, giờ, là thư mục hay không. Mở tệp lấy fd rồi tách khỏi Java. Từ đó đọc, ghi, `mmap` đi thẳng nhân, không qua Java nữa.
  - Giữ một bể fd cho tệp dữ liệu lớn mà game mở đi mở lại. Tôn trọng giới hạn fd ở AND-12.
  - Đổi tên và ghi đè nguyên tử không có thật trong SAF: ghi tệp tạm vào lớp phủ rồi chép lại, có nhật ký để phục hồi khi mất điện.
  - Khi có đường tệp thật tới cùng chỗ thì luôn ưu tiên đường tệp thật.
- **Đạt khi:** `files.exe` đạt trên ổ SAF, trừ danh sách ngoại lệ ghi rõ. Mở lại 10.000 tệp nhỏ chậm không quá hai lần đường tệp thật ở lần chạy thứ hai.
- **Lùi:** hỏng trên một số máy thì gợi ý thư mục riêng của app trên kho chung và nói rõ cái giá phải trả.

### AND-22 · Tốc độ kho chung và chữ hoa thường
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-19
- **Vì sao:** `path_host` dò từng tên bằng cách đọc cả thư mục mỗi khi hoa thường không khớp. Trên kho chung chạy qua FUSE việc này rất đắt, mà game mở hàng chục nghìn tệp.
- **Làm:**
  - Bộ đệm thư mục trong engine: mỗi thư mục một bảng băm từ tên đã gập hoa thường sang tên thật, kèm giờ sửa của thư mục. Kiểm lại bằng một lần `stat`, và cập nhật ngay khi chính engine tạo, đổi tên hay xoá.
  - Thử đường dẫn nguyên văn trước, chỉ dò khi thiếu. Nhớ cả kết quả "không có", vì game hay hỏi tệp vắng mặt.
  - Kho chung thường không phân biệt hoa thường nhưng thẻ định dạng khác thì có thể khác: dò lúc gắn ổ bằng một tệp thử, không đoán.
  - Không dùng liên kết mềm, liên kết cứng, `chmod` trên kho chung. Hàm Windows tương ứng trả lỗi đúng loại.
  - Đo đọc tuần tự, đọc ngẫu nhiên 64 KB, `mmap` và liệt kê trên bốn nơi: vùng riêng của app, kho chung, thẻ nhớ, OTG. Từ đó chọn cỡ đọc trước. Tệp nóng nhỏ có thể sao vào cache trong máy, có công tắc.
- **Đạt khi:** phép thử mở 20.000 tên sai hoa thường trong thư mục 5.000 tệp trên kho chung: lần sau nhanh hơn cách hiện nay ít nhất mười lần, 0 kết quả sai khi có tiến trình khác thêm bớt tệp.

### AND-23 · Rút thẻ nhớ hoặc ổ OTG giữa chừng
Mốc: M3 | Cỡ: S | Mức: bắt buộc | Cần trước: AND-10, AND-20
- **Vì sao:** Vigil PC đã có cơ chế canh ổ rời. Engine mới có thêm một nguy cơ: đọc trang của tệp đã `mmap` trên ổ vừa mất sinh SIGBUS.
- **Làm:** nhận thông báo gắn và tháo ổ, dùng lại `DriveIdentity` để biết đúng ổ đã trở về. Ổ mất thì API tệp trả `ERROR_DEVICE_NOT_CONNECTED`, SIGBUS trên vùng tệp chuyển thành ngoại lệ `EXCEPTION_IN_PAGE_ERROR`. Đóng băng game, hiện hộp thoại chờ cắm lại hoặc thoát. Android có thể tự giết tiến trình còn mở tệp trên ổ bị tháo (chưa kiểm), nên phiên phải ghi trạng thái trước.
- **Đạt khi:** rút OTG trong lúc `khoi.exe` đọc tệp từ đó: không sập không rõ lý do, thông báo đúng, cắm lại trong 30 giây thì chạy tiếp nếu tiến trình còn.

## E. Giao diện

### AND-24 · Chọn engine cho từng app
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-05
- **Vì sao:** engine mới phải thử được trên một game mà không đụng tới phần còn lại.
- **Làm:**
  - Khoá mới `engine.` theo đúng kiểu `key("cpu."+đường dẫn)` trong `VigilHomeFragment`, giá trị `wine` hoặc `vigil5`, thiếu khoá là `wine`. Thêm khoá vào hai danh sách đã có: lúc xoá game khỏi thư viện và lúc đổi đường dẫn game, nếu không sẽ sót thiết lập cũ.
  - Rẽ nhánh ngay đầu `startGame`: `vigil5` thì dựng Intent cho `EngineActivity`. Nhánh cũ giữ nguyên từng dòng.
  - Trang của game có mục "Engine: Wine (mặc định) hoặc Vigil 5 (thử nghiệm)", kèm một câu nêu thứ chưa chạy được. Mục này chỉ hiện khi APK có engine, máy qua phép dò AND-28 và người dùng đã bật "Tính năng thử nghiệm".
  - Không chọn theo tên game hay tên máy. Được phép gợi ý dựa trên kết quả AND-25 của chính tệp đó.
  - Mỗi app nhớ kết quả gần nhất trên từng engine: chưa thử, lên hình, chơi được, hỏng kèm mã.
- **Đạt khi:** cài đè lên bản 4.6.x không game nào đổi engine. Bật và tắt cho một game không đổi khoá nào của game khác. Có phép thử JUnit cho cả hai danh sách khoá.

### AND-25 · Màn hình "Kiểm tra EXE này"
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-06
- **Vì sao:** `vigil-run --check` đã biết EXE thiếu hàm nào. Người dùng cần biết trước khi mất công thử.
- **Làm:**
  - Thêm `--check --json`: kiến trúc, loại cửa sổ, danh sách DLL, mỗi hàm thiếu kèm mức (chưa viết, chỉ trả hằng số), DLL nằm cạnh EXE hay thiếu, có .NET, có D3D nào, có cần quyền quản trị.
  - Chạy trong tiến trình của AND-06 với giới hạn 10 giây và giới hạn RAM, vì tệp PE hỏng có thể làm bộ nạp vấp. Chế độ này không chạy lệnh nào của EXE.
  - App tóm thành ba mức: "Có thể chạy", "Thiếu N hàm, có thể hỏng ở một số chỗ", "Chưa chạy được vì...". Ghi thêm rằng hàm lấy bằng `GetProcAddress` không thấy được khi kiểm tĩnh.
  - Gộp với `GameRequirements` đang có để không đọc PE hai lần khác nhau. Trình điều khiển nhân `.sys` và chống gian lận: ghi "không hỗ trợ", không gợi ý cách vượt.
  - Nút "Chép kết quả" ra chữ thuần không có đường dẫn.
- **Đạt khi:** chạy trên toàn bộ EXE thử, một EXE 32 bit, một EXE .NET, một tệp cắt cụt và 500 tệp PE bị làm hỏng ngẫu nhiên: không lần nào làm sập app, phân loại đúng.

### AND-26 · Thiết lập từng app và ghi đè DLL
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-24
- **Vì sao:** DXVK, VKD3D-Proton và thư viện đi kèm game cần được chọn bản tích hợp hay bản của game.
- **Làm:**
  - Tệp `app.json` có số phiên bản lược đồ: tham số dòng lệnh, thư mục làm việc, độ phân giải ảo, kiểu vừa khung, giới hạn khung, ngôn ngữ báo cho game, phiên bản Windows báo cho game, hồ sơ nút, biến môi trường, ổ gắn thêm, công tắc của engine, bảng ghi đè DLL.
  - Ghi đè DLL: mỗi tên một trong bốn giá trị: tích hợp trước, của game trước, chỉ tích hợp, tắt. Truyền vào `module_load` qua `VigilConfig`. Lõi `ntdll`, `kernel32`, `user32` không cho đổi.
  - Giao diện hai tầng: phần thường có sáu mục, phần nâng cao gấp lại. Công tắc lấy tên và giải thích từ `engine.json`, nên thêm công tắc không phải sửa app.
  - Nút "Về mặc định", nút xuất và nhập thiết lập. Nhập từ tệp lạ thì chỉ nhận khoá biết trước, không nhận biến môi trường và đường dẫn tuyệt đối.
- **Đạt khi:** mỗi khoá có một phép thử đi từ giao diện tới giá trị mà EXE thử đọc được. Tệp thiết lập của phiên bản cũ hơn và mới hơn đều mở được, khoá lạ được giữ nguyên.

### AND-27 · Nhập game và phần mềm
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-20, AND-25
- **Vì sao:** thư viện Vigil PC đã tìm được game, gói nén và biểu tượng. Engine mới phải dùng cùng một cửa.
- **Làm:** dùng lại `GameDiscovery`, `GameArchive`, `GameCatalog`, chỉ thêm bước chạy AND-25 cho EXE được chọn. Nhiều EXE trong một thư mục thì xếp hạng theo cỡ, biểu tượng, tên thư mục và cho người dùng chọn. Lấy tên và biểu tượng từ tài nguyên PE. Lối tắt `.lnk` đọc bằng bộ đọc MSLink có sẵn. Bộ cài MSI và EXE cài đặt thuộc M7, ở đây chỉ nhận ra và nói "hãy cài bằng Wine rồi chuyển sang". Lối tắt ngoài màn hình chính mở đúng game và đúng engine.
- **Đạt khi:** nhập ba kiểu (thư mục, gói zip, một EXE lẻ) từ bộ nhớ trong, thẻ nhớ và SAF đều ra mục có tên và biểu tượng đúng. Nhập không chép dữ liệu game, trừ khi người dùng chọn giải nén.

### AND-28 · Lần chạy đầu và dò khả năng máy
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-07, AND-08
- **Vì sao:** một máy không qua phép dò cơ bản phải biết ngay và được nói rõ, thay vì sập ở game đầu tiên.
- **Làm:**
  - Chạy khi người dùng bật tính năng thử nghiệm, không chạy lúc mở app. Các bước: trang 4 KB hay 16 KB, vùng mã, bảng lời gọi hệ thống, LSE từng nhân, vùng địa chỉ thấp, Vulkan (bản, driver, mở rộng cần cho D3-01), RAM, chỗ trống.
  - Sau đó chạy ba EXE nhỏ kèm trong gói: tính toán, luồng, cửa sổ. Kết quả lưu kèm phiên bản hệ điều hành, bản engine và bản driver. Một trong ba thứ đó đổi thì dò lại.
  - Trang kết quả nói bằng câu thường: "Máy này chạy được phần mềm 2D. Chưa đủ cho game DirectX 12 vì driver thiếu ...".
  - Hỏi quyền đúng lúc cần, giải thích trước khi hỏi, từ chối vẫn dùng được phần còn lại.
- **Đạt khi:** toàn bộ phép dò xong dưới 20 giây trên máy yếu nhất trong ma trận, hoặc bỏ dở an toàn. Giả lập từng bước hỏng bằng công tắc thử thì ra đúng câu giải thích.

### AND-29 · Màn hình báo hỏng bằng tiếng Việt
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-09, AND-10
- **Vì sao:** hiện engine in một dòng ra stderr rồi thoát. Trên Android dòng đó mất luôn.
- **Làm:**
  - Hồ sơ lỗi ghi vào một vùng `mmap` của tệp mở sẵn, chỉ bằng lệnh an toàn trong signal handler: loại, mã ngoại lệ Windows, module và độ lệch, tên hàm API cuối cùng của mười luồng gần nhất, 16 thanh ghi, 32 địa chỉ trả về trên ngăn xếp, bản engine, bản driver, mức RAM. `die()` cũng ghi vào đây trước `_exit`.
  - Engine chỉ ghi mã và số, không ghi câu. App dịch mã thành câu qua `strings.xml`.
  - Bảng câu cho ít nhất: thiếu hàm Windows, thiếu DLL, chương trình 32 bit, chương trình cần .NET, lệnh CPU chưa hỗ trợ, hết RAM, Android dừng app, driver đồ hoạ mất kết nối, đọc tệp lỗi, chương trình tự thoát với mã khác 0, engine treo, không rõ.
  - Mỗi câu gồm chuyện gì đã xảy ra, dữ liệu có mất không, nên làm gì tiếp. Nút: chơi lại, mở bằng Wine, chép nhật ký, lưu tệp nhật ký.
  - Treo: luồng canh thấy không có khung mới, không có lời gọi API và luồng chính quay vòng quá 20 giây thì hỏi người dùng, không tự giết.
- **Đạt khi:** mỗi loại trong bảng có một EXE thử gây đúng lỗi đó và ra đúng câu. Hồ sơ đọc được sau `kill -9` ngay sau khi ghi. Người không biết kỹ thuật đọc và làm theo được, thử với ít nhất ba người.

### AND-30 · Nhật ký và quyền riêng tư
Mốc: M1 | Cỡ: S | Mức: bắt buộc | Cần trước: AND-29
- **Vì sao:** nhật ký chép ra dễ bị dán lên mạng. Đường dẫn, tên người dùng, chữ gõ vào game không được nằm trong đó.
- **Làm:**
  - Stdout và stderr của engine nối vào ống, app đọc và ghi vòng tối đa 4 MB cho mỗi phiên, giữ 20 tệp gần nhất, cùng con số với `LaunchJournal`. Không ghi ra logcat trong bản phát hành.
  - Mức thường chỉ ghi mốc và mã. `--trace` in tham số API, chỉ bật bằng tay cho một lần chạy, có dòng cảnh báo ở đầu tệp.
  - Lọc hai lần: lúc ghi thay gốc đường dẫn bằng `<game>`, `<c>`, và lúc xuất đi qua `Diagnostic73`. Không bao giờ ghi phím gõ, bảng tạm, nội dung cửa sổ, nội dung tệp, địa chỉ mạng.
  - App không tự gửi gì ra ngoài. Chia sẻ là hành động của người dùng, có xem trước nguyên văn.
- **Đạt khi:** phép thử chạy một phiên có tên người dùng, email, đường dẫn và mã bí mật giả rồi tìm trong mọi tệp nhật ký và bản xuất: 0 lần thấy. Phiên 10 giờ không vượt 4 MB.

### AND-31 · Trợ năng và ngôn ngữ
Mốc: M3 | Cỡ: S | Mức: nên | Cần trước: AND-24, AND-29
- **Vì sao:** app đã có tiếng Việt, Anh, Nga, Bồ Đào Nha. Phần mới không được là chỗ duy nhất trộn ngôn ngữ.
- **Làm:** mọi câu nằm trong `strings.xml`, tiếng Việt và tiếng Anh đủ 100%, hai tiếng còn lại lùi về tiếng Anh. Mọi nút có nhãn cho trình đọc màn hình, vùng chạm từ 48 dp, chữ phóng 200% không cắt, không dùng màu làm dấu hiệu duy nhất. Dùng được thư viện bằng tay cầm và bàn phím. Nút ảo có tuỳ chọn to hơn, tương phản cao, giữ thay cho nhấn liên tiếp. Ngôn ngữ báo cho game là thiết lập riêng, không lấy theo giao diện. Khi TalkBack bật, màn chơi có một câu mô tả và lối thoát.
- **Đạt khi:** Accessibility Scanner không còn lỗi mức nặng ở mọi màn mới. Phép thử tĩnh không thấy chuỗi viết cứng trong mã Java mới.

## F. Dữ liệu của người chơi

### AND-32 · Chuyển hồ sơ giữa Wine và engine mới
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: AND-19, AND-33
- **Vì sao:** người chơi Elden Ring trên Wine phải tiếp tục được đúng bản lưu của mình, và quay lại Wine khi muốn.
- **Làm:**
  - Hai bên không bao giờ dùng chung một ổ C:. Mọi việc là chép có kiểm tra, bên nguồn chỉ đọc, và chỉ chạy khi không phiên nào đang mở.
  - Bảng ánh xạ: người dùng `xuser` của Wine thành `vigil`, cho `Documents`, `Saved Games`, `AppData/Roaming`, `AppData/Local`, `AppData/LocalLow`, `Users/Public`, `ProgramData`. Bỏ `windows`, thư viện của Wine, thư mục tạm và cache shader.
  - Registry: đọc định dạng chữ của `user.reg` và `system.reg`, viết bộ đọc từ mô tả định dạng, không chép mã Wine. Chỉ lấy `HKCU\Software` và nhánh hãng, tên game trong `HKLM\Software`. Bỏ khoá của Wine và khoá đường dẫn hệ thống. Engine hiện giữ registry trong bộ nhớ và mất khi thoát, nên phần ghi registry xuống đĩa của chương 2 phải xong trước.
  - Đường dẫn trong registry và tệp cấu hình đổi chữ ổ theo AND-19, chỉ đổi ở giá trị nhận ra chắc chắn là đường dẫn.
  - Giao diện liệt kê bản lưu tìm thấy, ngày, cỡ, cho chọn chiều chép. Cả hai bên cùng có bản lưu khác nhau thì luôn hỏi và sao lưu bên bị ghi đè.
  - Bản lưu gắn với tài khoản cửa hàng game: chép nguyên tệp, không sửa nội dung, không đổi mã tài khoản.
- **Đạt khi:** chép đi rồi chép về cho cùng SHA-256 với từng tệp lưu. Ngắt điện giả lập ở mười thời điểm: bên nguồn luôn nguyên, bên đích là bản cũ hoặc bản mới, không có nửa vời. Một game thật nhận đúng bản lưu theo hai chiều.

### AND-33 · Sao lưu và phục hồi
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-19
- **Vì sao:** engine mới sẽ có lỗi. Mất bản lưu là lỗi không thể tha thứ.
- **Làm:**
  - Trước mỗi phiên chạy bằng `vigil5`, chụp các thư mục lưu của app đó nếu có đổi, giữ năm bản gần nhất và một bản đầu tiên. Tổng cỡ có trần, vượt trần thì nói rõ là đang bỏ qua.
  - Mở rộng `SaveExport`: hiện chỉ tìm `Saved Games`, `My Games` và vài thư mục cạnh EXE, thiếu `AppData/Roaming`, `Local`, `LocalLow` là chỗ nhiều game dùng, trong đó có Elden Ring.
  - Gói sao lưu là zip kèm danh sách SHA-256, xuất ra nơi người dùng chọn. Phục hồi kiểm hết gói trước khi ghi, chống đường dẫn thoát ra ngoài, giới hạn cỡ giải nén.
  - Sao lưu cả một PC gồm thiết lập, registry và danh sách game, không gồm dữ liệu game.
  - Manifest hiện đặt `allowBackup="false"`. Giữ nguyên, nói rõ rằng gỡ app là mất ổ C:, và gợi ý xuất gói trước.
- **Đạt khi:** phục hồi trên máy khác cho đúng từng byte. Gói bị sửa một byte, gói có đường dẫn `..` và gói phình to đều bị từ chối trước khi ghi tệp nào.

## G. Phát hành

### AND-34 · Cập nhật engine riêng với app
Mốc: M6 | Cỡ: L | Mức: nên | Cần trước: AND-04, AND-35
- **Vì sao:** engine đổi nhanh hơn app nhiều. Tải lại một APK trên 150 MB cho vài MB mã là lãng phí.
- **Làm:**
  - Gói `.vep` là zip không nén gồm `libvigilengine.so`, các DLL đồ hoạ, `engine.json`. Chữ ký Ed25519 trên bản kê, khoá công khai nằm trong APK, có hai khoá để thay được khi một khoá lộ. Kiểm chữ ký trước khi giải nén, kiểm SHA-256 từng tệp sau đó.
  - Giải vào `versions/<phiên bản>/`, đặt chỉ đọc rồi mới `System.load`. Đời Android mới có thể đòi thư viện nạp động phải là tệp chỉ đọc (chưa kiểm).
  - `libvigilrun.so` không chạy được từ thư mục nhà khi nhắm API 29 trở lên (AND-07). Vì vậy bản trong APK là phần khởi động rất nhỏ, chỉ nạp thư viện đúng phiên bản.
  - Luôn giữ bản đi kèm APK, bản đang dùng và bản trước. Chống hạ cấp bằng số thứ tự trong bản kê, trừ khi người dùng tự chọn bản cũ trên máy.
  - Ba lần liên tiếp chết trước khung đầu ở bản mới, trong khi bản cũ từng chạy được, thì tự quay về bản cũ và báo.
  - Chỉ tải khi người dùng bấm, có số MB, có nút huỷ, tải tiếp được. Bản lên cửa hàng không có tính năng này: chính sách cửa hàng không cho tải mã thực thi từ nơi khác (chưa kiểm câu chữ hiện hành), nên ở đó engine chỉ đi theo APK.
- **Đạt khi:** gói sai chữ ký, sai băm, sai số giao diện, thiếu chỗ và mất mạng giữa chừng đều để nguyên bản đang dùng. Ép bản mới hỏng thì tự lùi sau đúng ba lần.

### AND-35 · Công tắc ngắt và kế hoạch lùi
Mốc: M1 | Cỡ: S | Mức: bắt buộc | Cần trước: AND-10, AND-24
- **Vì sao:** luật của dự án là mỗi thay đổi có công tắc riêng, và tắt hết phải về đúng bản 4.6.
- **Làm:** năm tầng, từ hẹp tới rộng:
  - Công tắc từng tính năng của engine, trong `app.json`.
  - Engine của từng app (AND-24).
  - Công tắc chung "Tắt engine Vigil 5" trong Cài đặt. Bật lên thì mọi app chạy Wine, không xoá dữ liệu.
  - Tự ngắt theo app: ba lần liên tiếp chết trước khung đầu thì lần sau đề nghị mở bằng Wine. Không tự đổi khi chưa hỏi.
  - Danh sách phiên bản engine bị thu hồi, có chữ ký, đi kèm lần kiểm cập nhật mà người dùng bấm. Không có kênh điều khiển ngầm từ xa.
  - Ở tầng phát hành: dựng lại APK không có thuộc tính `vigilEngine5` phải luôn làm được.
- **Đạt khi:** ở mỗi tầng, bật rồi tắt trả app về trạng thái cũ, chứng minh bằng so khoá thiết lập và danh sách tệp ngoài `files/engine5`. Phép thử chạy tự động trước mỗi bản phát hành.

### AND-36 · targetSdk và kênh phân phối
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-07
- **Vì sao:** app đang nhắm API 28 vì phải chạy Wine và Box64 giải nén trong thư mục nhà. `app_neverallows.te` (đã đọc) ghi rõ ngoại lệ này chỉ dành cho API 28 trở xuống. Engine mới không cần ngoại lệ đó.
- **Làm:**
  - Hai biến thể Gradle: `full` nhắm API 28 có cả hai engine, phát dưới dạng tệp APK. `engine5` nhắm API mới nhất, chỉ có engine mới, đủ điều kiện kỹ thuật để xin lên cửa hàng.
  - Mọi mã mới phải đúng ở cả hai mức nhắm. Danh sách khác biệt cần thử: vùng mã, thẻ con trỏ, quyền tệp, loại service, tràn viền màn hình, hướng xoay, thông báo, Intent ngầm, bộ lọc gói.
  - Trang 16 KB: trang hướng dẫn của Android (đã đọc) nói app nhắm API 35 trở lên trên cửa hàng phải chạy được với trang 16 KB, và từ ngày 1 tháng 2 năm 2027 bản cập nhật không đạt sẽ không phát hành được. Thư viện để không nén trong APK cần AGP từ 8.5.1, trong khi app đang ở 8.4.2 và dùng kiểu nén. Kiểm bằng `zipalign -c -P 16 -v 4`.
  - Android đời mới có thể chặn cài app nhắm API quá thấp. Mức chặn hiện thấp hơn 28 (chưa kiểm cho đời mới nhất), theo dõi mỗi đời.
  - Bản lên cửa hàng cần: mẫu khai an toàn dữ liệu, lý do cho `specialUse` và quyền tệp, xếp hạng nội dung. Không kèm game, không gợi ý nguồn game lậu.
- **Đạt khi:** hai biến thể dựng được từ cùng mã nguồn và cùng qua bộ thử AND-40. Biến thể `engine5` không chứa tệp nào của Wine hay Box64.
- **Lùi:** cửa hàng từ chối thì kênh chính vẫn là tệp APK, không đổi thiết kế engine để chiều cửa hàng.

### AND-37 · Giấy phép và ghi công
Mốc: M2 | Cỡ: S | Mức: bắt buộc | Cần trước: AND-04
- **Vì sao:** từ M2 gói bắt đầu mang phần mềm của người khác.
- **Làm:**
  - DXVK (zlib): giữ nguyên lời ghi bản quyền, nói rõ nếu có sửa. VKD3D-Proton (LGPL 2.1): phát dưới dạng DLL rời thay được qua AND-26, kèm toàn văn giấy phép, đúng mã nguồn và cách dựng của bản đã phát. Các thư viện con của hai bên liệt kê riêng.
  - Kho VigilPC mang giấy phép LGPL 2.1. Engine phải chọn và ghi giấy phép của mình trước lần phát hành đầu, rồi kiểm sự tương thích khi nằm chung APK. Đây là quyết định của chủ dự án.
  - Phông chữ: không kèm phông của Microsoft. Chọn phông có giấy phép mở cùng độ rộng chữ, kèm giấy phép. Người dùng tự thêm phông của họ được.
  - Mã nén và giải mã tiếng, hình: ưu tiên `MediaCodec` của máy, không kèm bộ giải mã có bằng sáng chế.
  - Thư viện chạy của Visual C++ và DirectX: không kèm, chỉ dùng bản người dùng có.
  - Màn "Giấy phép" sinh từ thư mục `licenses/`. Bước dựng hỏng nếu có tệp nhị phân không thuộc mục nào.
  - Quy trình viết sạch: mỗi thay đổi lớn ghi tài liệu công khai đã dựa vào, để chứng minh không chép mã Wine, ReactOS, Box64, FEX, Mesa.
- **Đạt khi:** phép thử dựng liệt kê mọi tệp nhị phân trong APK kèm giấy phép, 0 mục trống. Mã nguồn LGPL tải được từ địa chỉ ghi trong app. Nhờ người có chuyên môn xem lại trước bản công khai, vì phần này chưa phải ý kiến pháp lý.

### AND-38 · Ngân sách dung lượng
Mốc: M2 | Cỡ: S | Mức: nên | Cần trước: AND-01
- **Vì sao:** engine nhỏ là một lợi thế thật. Hiện bản ARM64 có khoảng 1,4 MB mã trong tệp 5,9 MB còn ký hiệu, còn riêng thư mục tài nguyên của app đã 152 MB.
- **Làm:** đặt trần và cho bước dựng hỏng khi vượt: `libvigilengine.so` sau khi gọn 6 MB, `libvigilrun.so` 200 KB, DLL đồ hoạ đã nén 12 MB, phông 8 MB, tổng phần engine trong APK 25 MB. Ổ C: mới tạo dưới 10 MB. Cache mã và shader có trần người dùng chỉnh được, mặc định theo chỗ trống, xoá phần cũ nhất trước. Màn "Dung lượng" cho thấy từng phần và nút xoá.
- **Đạt khi:** bảng cỡ từng phần in ra ở mỗi lần dựng, so với lần trước. Tăng quá 5% phải có lời giải thích trong mô tả thay đổi. Các trần trên là đề xuất, chỉnh sau khi có số thật của M2.

## H. Phát triển và kiểm thử

### AND-39 · Đường làm việc bằng ADB
Mốc: M1 | Cỡ: S | Mức: bắt buộc | Cần trước: AND-01
- **Vì sao:** vòng sửa, dịch, chạy trên máy phải dưới một phút thì mới sửa được lỗi hằng ngày.
- **Làm:**
  - `make android-push` đẩy engine và EXE thử vào `/data/local/tmp/vigil`. `make android-test` chạy bản `run.sh` viết cho `sh` và toybox của Android, không dựa vào `/tmp` hay trình dịch trên máy, và so kết quả ở phía máy tính.
  - `tools/adb.py` luôn nhận số sê ri qua tham số hoặc biến môi trường, từ chối khi có nhiều máy, không ghi số sê ri vào nhật ký trong kho. Giữ các luật an toàn đã có của VigilPC: không chụp màn hình Android, không chạm vào app khác, trả máy về trạng thái cũ.
  - Chạy trong `adb shell` khác chạy trong app: khác miền SELinux, có thể khác bộ lọc lời gọi hệ thống. Kết quả ở đây chỉ để sửa nhanh, không được tính là "đạt trên máy".
- **Đạt khi:** từ một thay đổi trong `interp.c` tới kết quả bộ thử trên máy dưới 60 giây với cáp USB, không tính lần dịch đầu.

### AND-40 · Chạy bộ thử trong đúng tiến trình của app
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-05, AND-06, AND-39
- **Vì sao:** chỉ trong tiến trình app mới gặp đúng SELinux, bộ lọc, ART, thẻ con trỏ và giới hạn RAM.
- **Làm:**
  - Một app thử nhỏ trong kho engine, `vigil-thu`, dùng chính AAR của AND-04. Có hai nút: chạy trong `:engine` và chạy trong tiến trình sạch. Có hai bản nhắm API 28 và API mới nhất.
  - Điều khiển bằng `am instrument`: chọn nhóm thử, số vòng, công tắc. Ra một tệp JSON: tên phép thử, kết quả, thời gian, mã thoát, thông tin máy không gồm số sê ri hay tên người.
  - Gồm: `cpu_diff` với kết quả chuẩn tính sẵn từ CPU x86 vì trên máy không có x86 để so, `jit_diff`, `may_that`, chín EXE của `make guest`, `cpp`, `go`, `khoi` so ảnh.
  - Kết quả đổ vào bảng của TST-01.
- **Đạt khi:** một lệnh chạy hết trên một máy và ra bảng. Đây là điều kiện "mọi EXE thử đạt trên máy" của M1.

### AND-41 · Perfetto, simpleperf, lldb và đọc dấu vết lỗi
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-39
- **Vì sao:** mã đã dịch không có tên hàm. Không có công cụ thì mỗi lỗi trên máy là một lần đoán.
- **Làm:**
  - Vết `atrace` cho khung, nạp module, xoá mã, đóng băng, chờ GPU, tắt sẵn và gần như không tốn khi tắt. Bản cấu hình Perfetto có lịch CPU, tần số, nhiệt, `gpu_work_period` nếu máy cho.
  - Bản đồ mã đã dịch: ghi địa chỉ ARM sang địa chỉ x86 và tên module theo dạng tệp ký hiệu của simpleperf, kèm một script gộp mẫu về từng hàm Windows.
  - lldb: script đẩy `lldb-server`, bỏ qua SIGSEGV của engine, lệnh `vg-regs`, `vg-bt`, `vg-mod` đọc trạng thái khách.
  - `tools/dauvet.py`: nhận tombstone hoặc hồ sơ AND-29, tra build-id trong `symbols/`, in ra hàm C và vị trí trong EXE.
  - Bản dựng có HWASan cho riêng phần C, chạy bộ thử không JIT.
- **Đạt khi:** với một lỗi cố ý trong `nt_gdi.c` và một lỗi trong mã Windows, công cụ chỉ ra đúng dòng và đúng độ lệch. Một bản ghi Perfetto 10 giây mở được trong `tools/duonggang.py`.

### AND-42 · Ma trận máy
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-40, TST-01
- **Vì sao:** dự án mới đo trên một họ chip. "Mọi máy ARM64" chỉ là lời nói cho tới khi có số từ các họ khác.
- **Làm:** phủ các ô sau, một máy có thể phủ nhiều ô:

| Trục | Cần có | Nếu không có máy thật |
|---|---|---|
| Android | 10, 11, 12, 13, 14, 15, 16 và đời mới hơn nếu máy thử đã lên | máy ảo ARM64 chính thức cho phần không cần GPU |
| Họ chip | Snapdragon có Adreno, Dimensity có Mali, Exynos có Xclipse, Tensor, một chip phổ thông | dịch vụ mượn máy từ xa, chỉ với app thử, không đưa game lên |
| Nhân CPU | có và không có LSE, có và không có LSE2, máy trộn nhân khác đời | tắt bằng công tắc |
| RAM | 4, 6, 8, 12, 16 GB trở lên | đặt trần bằng công tắc |
| Trang nhớ | 4 KB và 16 KB | máy ảo 16 KB của Android |
| Kho | bộ nhớ trong, thẻ nhớ FAT32 và exFAT, OTG | không có thay thế |
| Màn hình | 60, 90, 120, 144 Hz, máy gập, máy tính bảng | máy ảo gập |

  - Mỗi ô có ba mức: chưa thử, đạt bộ thử, chơi được. Trong app chỉ nói "đã thử trên" với ô từ mức hai trở lên. Tên máy chỉ để ghi kết quả, không để bật tắt tính năng.
  - Lỗi riêng của một driver chỉ được né sau khi có phép thử nhỏ tái hiện, và né theo kết quả phép thử đó chứ không theo tên.
- **Đạt khi:** M3 cần ít nhất ba họ GPU, hai cỡ trang, bốn đời Android và hai mức RAM ở mức hai. M6 cần đủ mọi ô trong cột "Cần có" hoặc ghi rõ ô trống.

### AND-43 · Kiểm thử giao diện tự động
Mốc: M3 | Cỡ: M | Mức: nên | Cần trước: AND-24, AND-29
- **Vì sao:** phần lớn lỗi người dùng gặp nằm ở vòng đời, quyền và thiết lập, không nằm trong bộ dịch.
- **Làm:** JUnit cho phần luật thuần như dự án đang làm. UiAutomator cho hai mươi kịch bản: lần chạy đầu, từ chối quyền, nhập game, kiểm EXE, đổi engine, chơi, rời và quay lại, xoay, hình trong hình, thoát, hỏng, chép nhật ký, sao lưu, phục hồi, chuyển hồ sơ, tắt chung, cập nhật hỏng, hết chỗ, rút ổ, đổi ngôn ngữ. Ảnh khung hình lấy từ chính engine qua `VIGIL_SHOT`, không chụp màn hình Android. Phát lại thao tác bằng `VIGIL_INPUT`. Chạy trên máy ảo ARM64 ở mỗi thay đổi, trên máy thật trước mỗi bản phát hành.
- **Đạt khi:** hai mươi kịch bản đạt ba lần liên tiếp trên máy ảo và hai máy thật. Phép thử chập chờn quá 2% bị sửa hoặc gỡ, không chạy lại cho tới khi đạt.

### AND-44 · Sống chung với bản 4.6.x
Mốc: M1 | Cỡ: S | Mức: bắt buộc | Cần trước: không
- **Vì sao:** kho VigilPC đang có nhiều nhánh song song cho 4.6.x. Hai hướng cùng sửa một tệp là mất việc của nhau.
- **Làm:**
  - Mã engine ở kho riêng cho tới khi qua cổng 1. Kho VigilPC chỉ nhận AAR đã khoá băm và phần nối.
  - Phần nối nằm trong gói Java mới `com.winlator.engine5`. Tệp cũ được phép đụng: manifest, `app/build.gradle`, `VigilHomeFragment` (một chỗ rẽ nhánh và hai danh sách khoá), bốn lớp nhập ở AND-17, `strings.xml`. Mỗi tệp một thay đổi nhỏ, đi riêng, không đổi hành vi cũ, người giữ 4.6.x xem trước.
  - Nhánh `engine5/<việc>` tách từ nhánh chính, nhập lại đều, không tách từ nhánh thử nghiệm. Không sửa Box64, Wine, Vortek, VKD3D của 4.6.x từ nhánh này.
  - Hai bên không chung: thư mục dữ liệu, cache, tệp nhật ký, tên thư viện `.so`, thuộc tính `debug.vigil.*`. Chung: thư viện game, hồ sơ nút, `DeviceProfile`, công cụ đo.
  - Cổng 1, cho nối vào app sau công tắc ẩn: AND-40 đạt trên hai họ chip, AND-35 đạt, bộ thử 4.6.x không đổi kết quả. Cổng 2, cho người dùng thấy mục thử nghiệm: AND-29, AND-30, AND-33 xong và ba phần mềm thật chạy được. Cổng 3, gợi ý mặc định cho một app: ngang hoặc hơn Wine trên cùng máy, cùng cảnh, theo quy trình của M6. Không có cổng nào gỡ Wine.
- **Đạt khi:** với công tắc tắt, APK có engine và APK 4.6.x không có engine cho cùng kết quả bộ thử và cùng số đo khởi động trong sai số. Quy tắc nằm trong tệp hướng dẫn của cả hai kho.

### AND-45 · Danh sách phát hành
Mốc: M3 | Cỡ: S | Mức: bắt buộc | Cần trước: AND-35, AND-37, AND-40, AND-42
- **Vì sao:** một bản phát hành quên một bước là mất bản lưu của người chơi.
- **Làm:** `tools/phathanh.py` chạy và ghi một bản kê có băm, dừng ở bước đỏ đầu tiên:
  - Cây mã sạch, đúng thẻ phiên bản, dựng hai lần ra cùng băm.
  - Căn 16 KB của ELF và zip, không có `TEXTREL`, chỉ xuất ký hiệu cho phép, không có đường dẫn máy dựng, khoá hay mật khẩu trong tệp nhị phân.
  - Bộ thử AND-40 trên các máy bắt buộc, kịch bản AND-43, năm tầng của AND-35.
  - Nâng cấp từ hai bản trước, cài mới, gỡ rồi cài lại, phục hồi sao lưu.
  - Giấy phép, bảng dung lượng, ký hiệu đã cất, ghi chú phát hành tiếng Việt nêu cả thứ chưa chạy được.
  - Phát theo đợt nhỏ trước. Dừng đợt khi tỷ lệ hỏng do người thử báo cao hơn bản trước. Bước ký và phát do chủ dự án bấm.
- **Đạt khi:** chạy thử toàn bộ trên một bản nội bộ, rồi diễn tập lùi về bản trước thành công và không mất bản lưu.

## Bảng soát sót

| Nhóm | Mã việc lo |
|---|---|
| NDK, clang, cờ liên kết, trang 16 KB của ELF, ký hiệu, thư viện động hay tĩnh | AND-01, AND-36, AND-45 |
| bionic: `dladdr`, TLS, ngăn xếp luồng, ngăn xếp tín hiệu, scudo, thẻ con trỏ, `/tmp`, `/proc` | AND-02 |
| Giả định chỉ đúng trong qemu: thứ tự nhớ, cache lệnh, LSE lệch hàng, nhân khác đời, đồng hồ | AND-03, CPU-01 |
| Trang 16 KB lúc chạy, địa chỉ thấp dưới 4 GB | MEM-01, AND-05, AND-06 |
| Ranh giới giữa kho engine và app, AAR, số giao diện | AND-04, AND-44 |
| `android:process`, tiến trình cô lập | AND-05. Tiến trình cô lập: không làm, vì chỉ dành cho service và mất quyền tệp, mạng |
| Tiến trình con, tiến trình ma, tiến trình mồ côi | AND-06, AND-11, NT-01 |
| W^X, `execmem`, `memfd`, ashmem, SELinux | AND-07 |
| seccomp, SIGSYS, `rseq`, `io_uring`, `userfaultfd` | AND-08. Ba thứ cuối: không dùng, vì bị cấm hoặc không chắc có |
| Tín hiệu, ART, tombstone, treo giao diện, bộ báo lỗi bên thứ ba | AND-09 |
| Chết, mở lại, `ApplicationExitInfo` | AND-10, AND-29 |
| Service nền trước, khoá đánh thức, đóng băng nền | AND-11, AND-13 |
| RAM, giết vì thiếu bộ nhớ, trần fd, trần số vùng nhớ | AND-12 |
| Surface, tắt màn hình, xoay, chia đôi, hình trong hình, máy gập, màn hình ngoài | AND-13, AND-14 |
| 90, 120, 144 Hz, `AChoreographer`, giờ trình | AND-15, SYN-01 |
| ADPF, nhiệt, chế độ game, nhóm nhân CPU | AND-16 |
| Pin | AND-11, AND-15, AND-16. Hạ hình để tiết kiệm pin: không làm, trái luật giữ chất lượng hình |
| Nút ảo, tay cầm, chuột, bàn phím mềm, rung, gõ tiếng Việt | AND-17, INP-01 |
| Menu trong game, thông số, bảng tạm, mở web | AND-18 |
| Tiếng xuống máy, mất tiêu điểm âm thanh, đổi tai nghe | SND-01, phần dừng và chạy tiếp ở AND-13 |
| Mạng, quyền mạng, đổi Wi-Fi sang 4G | NET-01. App đã khai quyền `INTERNET` |
| Vulkan, driver, driver Adreno tự chọn | D3-01. AND-28 chỉ dò và báo |
| Thư mục ổ C:, ổ D: tới Y:, Z: | AND-19 |
| Game lớn tại chỗ, quyền mọi tệp, thẻ nhớ, OTG, FAT32 | AND-20, AND-22, AND-23 |
| SAF | AND-21 |
| Chữ hoa thường, FUSE, đọc trước | AND-22 |
| Chọn engine, kiểm EXE, ghi đè DLL, nhập game | AND-24, AND-25, AND-26, AND-27 |
| Lần đầu, quyền, dò máy | AND-28 |
| Báo hỏng, nhật ký, riêng tư | AND-29, AND-30 |
| Gửi số liệu sử dụng về máy chủ | không làm: app không tự gửi gì ra ngoài |
| Trợ năng, dịch giao diện | AND-31 |
| Registry, bản lưu, bố cục C: giữa hai engine | AND-32 |
| Sao lưu, phục hồi, gỡ cài đặt | AND-33 |
| Tải engine riêng, chữ ký, lùi bản | AND-34, AND-35 |
| Công tắc ngắt, danh sách thu hồi | AND-35 |
| targetSdk, cửa hàng, khai báo quyền | AND-36 |
| DXVK, VKD3D-Proton, phông, bộ giải mã, thư viện Microsoft | AND-37 |
| Cỡ APK, cỡ cache | AND-38 |
| ADB, bộ thử trên máy, Perfetto, simpleperf, lldb | AND-39, AND-40, AND-41 |
| Đời Android, họ chip, RAM, cỡ trang | AND-42, TST-01 |
| Thử giao diện, danh sách phát hành | AND-43, AND-45 |
| Bộ cài MSI, trình khởi chạy, .NET, 32 bit | M7, chương khác. AND-25 và AND-27 chỉ nhận ra và báo |
| Máy ARM 32 bit, máy x86, ChromeOS x86 | không làm: engine chỉ sinh mã ARM64 |
| Android dưới 10 | không làm cho engine mới, vì TLS và nhiều hàm hệ thống thiếu. Wine vẫn dùng được từ Android 8 |
| Quyền root, sửa hệ thống | không làm: mọi thứ phải chạy trên máy nguyên bản |
| Chống gian lận, bảo vệ bản quyền, trình điều khiển nhân `.sys` | không hỗ trợ, chỉ nhận ra và báo ở AND-25 |
