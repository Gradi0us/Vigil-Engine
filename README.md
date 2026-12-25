<p align="center"><img src="docs/anh/banner.svg" alt="Vigil Engine" width="100%"></p>

Vigil Engine là bộ tổ hợp hoàn chỉnh để điện thoại ARM64 chơi game PC x86-64: bộ nhớ, dịch CPU, Windows API, Direct3D, âm thanh và tay cầm nằm chung trong một engine, thay cho cả chuỗi Wine, Box64, DXVK và VKD3D ghép lại. Có sẵn trong app Vigil PC và gắn được vào app Android khác.

**[Tích hợp vào app của bạn](docs/TICH-HOP.md)** · [Chạy trên điện thoại](docs/CHAY-TREN-DIEN-THOAI.md) · [Số đo](docs/THONG-KE-TOI-UU.md) · [Việc còn thiếu](docs/CON-THIEU.md) · [English](#english)

## Đang ở đâu

Bản nghiên cứu. Chạy được, chưa ổn định cho mọi game.

- Vào map và chơi được Elden Ring trong app Vigil PC, trên vivo X300 Pro (Dimensity 9500, 12 GB RAM, Android 17).
- **RAM là điểm yếu lớn nhất.** Trong bốn lần mở game đó gần nhất, một lần Android đóng game vì thiếu RAM. Cả bốn lần đều đã bật `gpu.astc`, công tắc nén lại ảnh nên giảm nhẹ chất lượng; tắt nó thì chưa vào map được.
- **Mới thử trên đúng một điện thoại.** Engine dò khả năng của máy lúc chạy, không viết riêng cho máy hay game nào, nhưng Snapdragon, Exynos và máy ít RAM hơn chưa được kiểm.
- Không vượt, không giả và không tắt hệ thống chống gian lận. Game cần chúng có thể không chạy.

## So với Wine + Box64

Đối chiếu là chuỗi Wine 11, Box64 và VKD3D trong Vigil PC R11. Cùng điện thoại, cùng chỗ đứng trong Elden Ring, 1280x720, đo xen kẽ ngày 25/12/2026.

| | Wine + Box64 | Vigil Engine | Chênh |
|---|---|---|---|
| FPS | 21,8 và 22,1 | 21,5 | ngang nhau |
| CPU dùng cho mỗi khung | 216 ms | 201 ms | **-7%** |
| RAM và swap cả máy đang dùng | 14,2 GB | 17,3 GB | +22%, kém hơn |
| Số lệnh ARM cho cùng một đoạn mã x86 (sáu bài tính) | | | **-8% tới -24%** |

- Vigil Engine đo hai lượt nhưng chỉ một lượt có số, lượt kia bị đóng vì thiếu RAM. Nó chạy với hiệu năng cao và `gpu.astc`, nên hai bên không cùng chất lượng ảnh.
- Lúc đo, nhân lớn nhất của lượt Vigil Engine chạy 1,93 GHz, hai lượt kia 2,05 và 2,10 GHz do máy nóng.
- Số lệnh đếm trên máy tính, không phải trên điện thoại. Ít lệnh hơn không có nghĩa là nhanh hơn đúng chừng đó.
- Phần đồ hoạ chưa đo riêng so với DXVK và VKD3D nên chưa có số.

Bước tăng gần nhất: trả lại bộ nhớ của lệnh vẽ đã xong đưa cảnh này từ trung bình 16,1 lên 22,3 FPS (+38%, đo khi chạy ngầm). Cách đo và mọi số khác ở [docs/THONG-KE-TOI-UU.md](docs/THONG-KE-TOI-UU.md).

## Ba lớp

| Lớp | Việc |
|---|---|
| Bộ nhớ | Địa chỉ của chương trình Windows là địa chỉ thật của máy. Đẩy phần nguội ra swap, trả lại phần bỏ đi trước khi máy cạn RAM |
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

Kho **chưa có giấy phép mã nguồn mở**. Bạn xem được mã trên GitHub, còn muốn dùng lại, sửa hay phát hành trong sản phẩm của mình thì hãy hỏi chủ kho trước. Đầu tệp Vulkan và SPIR-V trong `android/khronos/` thuộc Khronos Group, theo giấy phép ghi trong từng tệp. Gradle Wrapper theo Apache 2.0.

Dự án độc lập, không liên quan tới Microsoft, Valve hay hãng làm game nào.

## English

Vigil Engine runs Windows x64 and 32-bit programs on ARM64 Android and Linux without Wine or Box64. The Windows API is native ARM64 C, Direct3D 8 to 12 is implemented on Vulkan, and only the program's own x86 code is translated.

It is a research build, tested on a single phone so far. In Elden Ring at 1280x720 on a Dimensity 9500 it runs at about the same frame rate as Wine + Box64 (21.5 against 22 FPS) with 7% less CPU time per frame, but it uses about 3 GB more memory, and Android closed one of the last four sessions for low memory. Those runs used slightly reduced texture quality. To embed it in an Android app, follow the [integration guide](docs/TICH-HOP.md) (in Vietnamese, code samples included). There is no open-source licence yet, so please ask before reusing the code.
