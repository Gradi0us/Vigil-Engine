<p align="center"><img src="docs/anh/banner.svg" alt="Vigil Engine" width="100%"></p>

Vigil Engine là bộ tổ hợp hoàn chỉnh để điện thoại ARM64 chơi game PC x86-64: bộ nhớ, dịch CPU, Windows API, Direct3D, âm thanh và tay cầm nằm chung trong một engine, thay cho cả chuỗi Wine, Box64, DXVK và VKD3D ghép lại. Có sẵn trong app Vigil PC và gắn được vào app Android khác.

**[Tích hợp vào app của bạn](docs/TICH-HOP.md)** · [Chạy trên điện thoại](docs/CHAY-TREN-DIEN-THOAI.md) · [Số đo](docs/THONG-KE-TOI-UU.md) · [Việc còn thiếu](docs/CON-THIEU.md) · [English](#english)

## Đang ở đâu

**Phiên bản 1.0-rc** (25/12/2026), bản thử trước 1.0. Chạy được, chưa ổn định cho mọi game.

- Vào map và chơi được Elden Ring trong app Vigil PC, trên vivo X300 Pro (Dimensity 9500, 12 GB RAM, Android 17).
- **RAM vẫn là chỗ căng nhất.** Từ 1.0-rc, phần nguội của game được chuyển từ RAM nén xuống bộ nhớ máy, năm lần mở Elden Ring trong app sau đó không lần nào bị Android đóng. Cả năm lần đều bật `gpu.astc`, công tắc nén lại ảnh nên giảm nhẹ chất lượng; lần gần nhất thử tắt nó, trước bản này, thì chưa vào map được.
- Mỗi lần mở game nặng, engine ghi chừng 2,5 GB xuống bộ nhớ máy, tối đa 16 GB mỗi giờ và luôn chừa 3 GB trống. Tắt bằng `mem.odia=0`.
- **Mới thử trên đúng một điện thoại.** Engine dò khả năng của máy lúc chạy, không viết riêng cho máy hay game nào, nhưng Snapdragon, Exynos và máy ít RAM hơn chưa được kiểm.
- Không vượt, không giả và không tắt hệ thống chống gian lận. Game cần chúng có thể không chạy.

## So với Wine + Box64

Đối chiếu là chuỗi Wine 11, Box64 và VKD3D trong Vigil PC R11. Cùng điện thoại, cùng chỗ đứng trong Elden Ring, 1280x720, chiều 25/12/2026. Lượt nào cũng chờ vỏ máy nguội xuống dưới 28 độ mới mở game.

| | Wine + Box64 | Vigil Engine 1.0-rc | Chênh |
|---|---|---|---|
| FPS | 22,6 và 22,5 | 22,3, 23,1 và 22,5 | ngang nhau |
| CPU dùng cho mỗi khung | 211 ms | 187 ms | **-11%** |
| RAM và swap cả máy đang dùng | 13,9 GB | 13,1 GB | **-6%** |
| Số lệnh ARM cho cùng một đoạn mã x86 (sáu bài tính) | | | **-8% tới -24%** |

- RAM của Vigil Engine lấy từ hai lượt. Lượt còn lại dùng 16,3 GB vì đã hết hạn mức ghi của giờ đó, lúc ấy còn là 8 GB; sau đó hạn mức được nâng lên 16 GB.
- Vigil Engine chạy với hiệu năng cao và `gpu.astc`, nên hai bên không cùng chất lượng ảnh.
- Khoảng một phút đầu Vigil Engine được 25 tới 26 FPS, máy nóng lên thì còn khoảng 22.
- Số lệnh đếm trên máy tính, không phải trên điện thoại. Ít lệnh hơn không có nghĩa là nhanh hơn đúng chừng đó.
- Phần đồ hoạ chưa đo riêng so với DXVK và VKD3D nên chưa có số.

Bản trước dùng 17,3 GB ở cùng cảnh. Cách đo và mọi số khác ở [docs/THONG-KE-TOI-UU.md](docs/THONG-KE-TOI-UU.md).

## Ba lớp

| Lớp | Việc |
|---|---|
| Bộ nhớ | Địa chỉ của chương trình Windows là địa chỉ thật của máy. Chuyển phần nguội xuống bộ nhớ máy, trả lại phần bỏ đi trước khi máy cạn RAM |
| CPU | Dịch x86-64 sang ARM64, giữ đúng thứ tự nhớ của x86, lưu mã đã dịch ra đĩa để lần sau vào nhanh |
| Đồ hoạ | Direct3D 8 tới 12, OpenGL và Vulkan. Dịch DXBC, DXIL sang SPIR-V |

Mỗi cách tăng tốc là một công tắc có tên trong [`engine/toi_uu.h`](engine/toi_uu.h): bật tắt được, đo được trước và sau.

## Gắn vào app Android

```groovy
// settings.gradle
include ':vigilengine'
project(':vigilengine').projectDir = file('../Vigil-Engine/android/lib')

// app/build.gradle
dependencies { implementation project(':vigilengine') }
```

```kotlin
startActivity(Launch.intent(context, File("/đường/dẫn/game.exe"), emptyList()))
```

Còn vài dòng cấu hình bắt buộc, quyền đọc tệp và cách giữ save: xem [hướng dẫn tích hợp](docs/TICH-HOP.md).

## Chạy thử trên máy tính

Cần Ubuntu 24.04 với `gcc gcc-aarch64-linux-gnu qemu-user mingw-w64`.

```sh
cd engine
make all arm64 guest vkguest w32
./build/vigil-run build/guest/hello.exe a "b c"
./build/vigil-run --check game.exe   # liệt kê hàm Windows mà EXE cần nhưng engine chưa có
make test
```

![Demo 3D của một EXE Windows, chạy trên bản ARM64](docs/anh/khoi-arm64.png)

## Trong kho

| Thư mục | Nội dung |
|---|---|
| `engine/` | Engine bằng C11. Bản đồ các tệp ở đầu `vg.h`, luật viết ở `CONTRACT.md` |
| `engine/guest/`, `engine/tests/` | Chương trình Windows để thử, và bộ kiểm tra |
| `android/lib/` | Thư viện Android để gắn vào app |
| `android/app/` | App Vigil Engine riêng: tự kiểm, đo, mở EXE |
| `docs/` | Hướng dẫn, số đo, kế hoạch |

## Góp ý

Báo lỗi trong [Issues](https://github.com/Gradi0us/Vigil-Engine/issues), kèm tên máy, chip, phiên bản Android và nhật ký chạy. Đừng gửi tệp game, tệp save hay thông tin tài khoản.

Muốn sửa mã thì đọc `engine/CONTRACT.md` trước. Không nhận mã chép từ Wine, ReactOS, DXVK, VKD3D, Box64, FEX hay Mesa.

## Giấy phép

[Apache License 2.0](LICENSE). Bạn được dùng, sửa và phát hành lại, kể cả trong sản phẩm bán ra, miễn là giữ thông báo bản quyền, tệp [NOTICE](NOTICE) và ghi rõ tệp nào đã sửa. Đầu tệp Vulkan và SPIR-V trong `android/khronos/` thuộc Khronos Group, theo giấy phép ghi trong từng tệp. Gradle Wrapper theo Apache 2.0.

Dự án độc lập, không liên quan tới Microsoft, Valve hay hãng làm game nào.

## English

Vigil Engine runs Windows x64 and 32-bit programs on ARM64 Android and Linux without Wine or Box64. The Windows API is native ARM64 C, Direct3D 8 to 12 is implemented on Vulkan, and only the program's own x86 code is translated.

Version 1.0-rc is a release candidate, tested on a single phone so far. In Elden Ring at 1280x720 on a Dimensity 9500 it runs at the same frame rate as Wine + Box64 (about 22.5 FPS) with 11% less CPU time per frame and about 6% less memory in use, once cold game memory has been moved to storage (about 2.5 GB written per launch of a heavy game). Its runs used slightly reduced texture quality, the Wine + Box64 runs did not. To embed it in an Android app, follow the [integration guide](docs/TICH-HOP.md) (in Vietnamese, code samples included). Licensed under Apache 2.0.
