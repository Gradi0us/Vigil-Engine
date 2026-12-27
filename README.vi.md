<p align="center"><img src="docs/anh/banner-vi.svg" alt="Vigil Engine" width="100%"></p>

Vigil Engine là bộ tổ hợp hoàn chỉnh để điện thoại ARM64 chơi game PC x86-64: bộ nhớ, dịch CPU, Windows API, Direct3D, âm thanh và tay cầm nằm chung trong một engine, thay cho cả chuỗi Wine, Box64, DXVK và VKD3D ghép lại. Có sẵn trong app Vigil PC và gắn được vào app Android khác.

<p align="center">
<img src="docs/anh/game.gif" alt="Elden Ring chạy trên điện thoại" width="480"><br>
<sub>Elden Ring trong app Vigil PC trên vivo X300 Pro, quay ngay trên máy lúc máy đang ấm. Game chạy 18 đến 26 FPS trong đoạn này, còn ảnh GIF phát khoảng 12.</sub>
</p>

**[Tích hợp vào app của bạn](docs/TICH-HOP.md)** · [Chạy trên điện thoại](docs/CHAY-TREN-DIEN-THOAI.md) · [Số đo](docs/THONG-KE-TOI-UU.md) · [Việc còn thiếu](docs/CON-THIEU.md) · [English](README.md)

## Đang ở đâu

**Phiên bản 1.0-rc** (25/12/2026), bản thử trước 1.0. Chạy được, chưa ổn định cho mọi game.

- Vào map và chơi được Elden Ring trong app Vigil PC, trên vivo X300 Pro (Dimensity 9500, 12 GB RAM, Android 17).
- **RAM vẫn là chỗ căng nhất.** Từ 1.0-rc, phần nguội của game được chuyển từ RAM nén xuống bộ nhớ máy, năm lần mở Elden Ring trong app sau đó không lần nào bị Android đóng. Cả năm lần đều bật `gpu.astc`, công tắc nén lại ảnh nên giảm nhẹ chất lượng; lần gần nhất thử tắt nó, trước bản này, thì chưa vào map được.
- Mỗi lần mở game nặng, engine có thể ghi chừng 2,5 GB xuống bộ nhớ máy. Hạn mức chỉ tính dữ liệu do RAM ảo ghi, mặc định 32 GB mỗi giờ, có thể chọn 16, 32, 64 hoặc 120 GB. RAM ảo chừa ít nhất 2 GB trống. Tắt RAM ảo bằng `mem.odia=0`.
- **Mới thử trên đúng một điện thoại.** Engine dò khả năng của máy lúc chạy, không viết riêng cho máy hay game nào, nhưng Snapdragon, Exynos và máy ít RAM hơn chưa được kiểm.
- Không vượt, không giả và không tắt hệ thống chống gian lận. Game cần chúng có thể không chạy.

<p align="center">
<img src="docs/anh/desktop.gif" alt="Màn hình chính Vigil PC" width="640"><br>
<sub>Màn hình chính Vigil PC trên cùng điện thoại.</sub>
</p>

### Mới sau 1.0-rc

- **Cài môi trường ngay trong app.** Trang Môi trường liệt kê Java, Visual C++, DirectX và các gói khác, cho biết từng game cần gì, tải từ trang của chính nhà phát hành, kiểm tệp rồi mới cài, và ghi lại thứ đã cài để gỡ được. Gói nào engine chưa chạy được thì trang ghi rõ là chưa.
- **Chạy được chương trình Java.** Java 17 có cửa sổ Swing đã chạy trên điện thoại. Engine giờ tự thấy khi chương trình sửa mã của chính nó, việc Java và Unity làm liên tục.
- **Vigil FluidMotion 2×** (mặc định tắt) chèn một khung vào giữa hai khung thật, dùng được với mọi game. Trong Elden Ring, 20 đến 24 khung thật thành 30 đến 41 khung hiện ra. Đổi lại mất vài khung thật, bấm nút trễ hơn một chút và viền vật chuyển động nhanh có thể nhoè. Bộ đếm hiện cả hai số.
- **Chín mức độ phân giải**, từ 848x480 đến 2560x1440.
- **Khi di chuyển, FPS không đều như bảng dưới.** Chạy vào vùng mới trong Elden Ring có lúc tụt còn 9 đến 16 FPS chừng mười giây rồi trở lại 25 đến 35. Đang sửa.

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
