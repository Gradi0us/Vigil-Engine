# Kế hoạch bàn giao Vigil Engine 5.0 cho Claude Code

Bản 2, 24/12/2026, sau vòng viết thứ sáu. Tệp này đủ để bắt đầu làm, không cần đọc cuộc trò chuyện nào. Đọc hết mục 0 tới 3 trước khi gõ lệnh.

## 0. Bạn đang cầm cái gì

Vigil Engine 5.0 là engine viết từ số không để chạy EXE Windows trên điện thoại ARM64. Không dùng Wine, Box64, DXVK hay VKD3D-Proton: bộ dịch CPU, hàm Windows, Direct3D 8 tới 12, bộ dịch shader, OpenGL, tiếng, phim đều là mã trong kho này. Kho Vigil PC (Wine cộng Box64) vẫn là bản đang dùng và **không bị kho này thay đổi gì**.

| Đã kiểm | Chưa kiểm |
|---|---|
| Mọi phép thử của `make test` trên x64, và trên ARM64 qua trình giả lập qemu; mọi tệp C dịch được bằng clang (NDK là clang) | **Chưa có APK nào được dựng**: máy viết mã không có NDK |
| Direct3D 8 tới 12, DirectStorage, OpenGL so từng điểm ảnh, trên Vulkan chạy bằng CPU, kể cả khi giả làm GPU không đọc được ảnh BC | **Chưa chạy trên điện thoại nào, chưa chạm driver Mali hay Adreno** |
| EXE tự viết: C, C++ (mingw và kiểu Visual C++), Go, Lua, 32 và 64 bit; vài phần mềm mã nguồn mở dựng lại | **Chưa chạy một game thương mại nào** |

Vậy phần lớn giá trị của bạn nằm ở chỗ máy trên mây không làm được: dựng thật, chạy thật trên Vivo, đo thật, rồi sửa.

## 1. Luật, không được phá

1. Không giảm chất lượng hình. Không cấu hình theo tên game hay tên máy: chỉ dò năng lực lúc chạy.
2. Không vượt, không giả mạo chống gian lận. Game có chống gian lận mức nhân thì chỉ chơi ngoại tuyến theo cách hãng cho phép, không thì bỏ.
3. Mỗi thay đổi về tốc độ hay RAM có công tắc riêng trong `engine/toi_uu.h`, tắt đi phải chạy y như trước. Chưa đo được lợi trên máy thật thì để mặc định tắt.
4. `make test` đạt hết rồi mới đẩy lên git. Sửa một lỗi thì thêm một phép thử bắt được đúng lỗi đó.
5. Không chép mã Wine, ReactOS, DXVK, VKD3D, Box64, FEX, Mesa. Đọc tài liệu công khai rồi tự viết.
6. Hàm chưa viết phải trả lỗi đúng kiểu Windows và ghi nhật ký, không giả vờ xong.
7. Không đụng app Vigil PC cho tới bước G. App 5.0 cài riêng, tên gói `com.vigil.engine`.

## 2. Bản đồ mã

`engine/CONTRACT.md` là luật viết, đầu `engine/vg.h` là bản đồ. Tóm tắt:

| Việc | Tệp trong `engine/` |
|---|---|
| Bộ dịch CPU x86 sang ARM64, cache mã | `decode.c` `interp.c` `jit.c` `jit_cache.c` `x87.c` `x86_32.c` |
| Nạp EXE, DLL, ngoại lệ | `pe.c` `nt_seh.c` |
| Nhân Windows: bộ nhớ, tệp, luồng, tiến trình | `nt_core*` `nt_thread.c` `nt_proc.c` `nt_shared.c`; hàm thêm ở `nt_them_nhan*` |
| Sổ RAM, trả vùng không dùng, dọn trong khe trống của khung | `bo_nho.c` |
| Sổ công tắc tối ưu, nhạc trưởng tự chọn | `toi_uu.h` `toi_uu.c` `dieu_phoi.c`, `core/` |
| Máy vẽ chung trên Vulkan | `d3d_vk.c` (bộ nhớ, thiết bị) `d3d_gfx.c` (Direct3D 8 tới 11) `nt_d3d12.c` |
| Direct3D, DXGI, D3DX, DirectDraw | `nt_d3d9.c` `nt_d3d11.c` `nt_dxgi.c` `nt_d3dx*.c` `nt_d3d8.c` `nt_ddraw.c` |
| Ảnh BC cho GPU không đọc được BC; tệp đi thẳng vào GPU | `d3d_bc.c`; `nt_dstorage.c` |
| Thư viện C++ của Visual C++, OpenMP | `nt_msvcp*.c`, nguồn ở `guest/msvc/`; `nt_omp.c` |
| Dịch shader | `d3d_sm3.c` `d3d_sm5.c` `d3d_dxil.c`, biên dịch HLSL `nt_d3dc.c`, rút gọn `d3d_spvopt.c` |
| Cửa sổ, vỏ, chữ | `nt_gui.c` `nt_user.c` `nt_gdi.c` `nt_them_cuaso2*` |
| Tiếng, phim, tay cầm | `nt_snd.c` `nt_xaudio.c` `mf_*` `nt_mf*` `nt_dinput.c` |
| Mạng, TLS, chứng chỉ | `nt_net.c` `nt_them_mang2*` |
| EXE 32 bit | `nt_wow*`, bảng sinh bởi `tools/gen_wow.py` |
| App Android | `android/`, đọc `android/README.md` |

Lệnh hay dùng, trên Linux hoặc WSL2 Ubuntu 24.04 (`gcc gcc-aarch64-linux-gnu qemu-user mingw-w64 libvulkan-dev mesa-vulkan-drivers`):

```
cd engine
make -j8 all arm64 guest vkguest w32     # dựng
sh tests/run.sh nhanh                    # khoảng 4 phút; bỏ "nhanh" thì thêm Direct3D bản ARM64
PHAN="3d" sh tests/run.sh nhanh          # một phần: loi exe w32 linux 3d arm3d. Chạy các phần song song được
./build/vigil-run --check game.exe       # liệt kê hàm Windows mà EXE cần nhưng engine chưa có
VIGIL_OPT=tat ./build/vigil-run x.exe    # tắt mọi lớp tối ưu, việc đầu tiên khi nghi lớp nào gây lỗi
```

## 3. Thứ tự làm

Mỗi bước có điều kiện đạt. Chưa đạt thì không sang bước sau, trừ khi ghi rõ là làm song song được.

### A. Dựng cho Android (nửa buổi đầu)

1. Cài NDK 27.1.12297006, CMake 3.22.1. Chạy `python3 android/soat_jni.py` và `python3 android/soat_bionic.py`.
2. `NDK=... sh android/adb.sh build`. Lỗi biên dịch với clang của NDK là chuyện chắc sẽ có vài chỗ: sửa tại gốc, giữ cho gcc vẫn sạch cảnh báo.
3. Dựng APK bằng Android Studio theo `docs/CHAY-TREN-DIEN-THOAI.md`.

**Đạt khi:** có `libvigilrun.so` và APK debug lẫn release, `make test` trên máy tính vẫn xanh.

### B. Chạy bộ thử trên Vivo V2502A

1. `NDK=... sh android/adb.sh` (dựng, đẩy, chạy, kéo kết quả). Đọc `tom-tat.txt` và `do-may.txt`.
2. Mở app, trang **Tự kiểm**. Hai đường khác nhau: shell không bị SELinux của app chặn, app thì có. Phải đạt cả hai.
3. Lỗi xử lý theo thứ tự: chết tiến trình, sai kết quả, sai nhịp thời gian.

**Đạt khi:** mọi EXE không dùng 3D đạt trong app: `files sys threads seh gui proc com sec net chu gdip ram nhan2 cuaso2 mang2 msvcp msvc mf snd pad dialog`, và các bản `_32`. **Dễ hỏng nhất:** xem mục 4.

### C. Thứ tự đọc ghi trên chip thật

qemu trên máy tính không lộ được lỗi loại này, nên đây là phép thử chỉ bạn làm được.

1. Bản sửa thứ tự đọc ghi đã ghép. Mặc định chỉ bỏ rào ở ngăn xếp chắc chắn là của riêng luồng. `VG_TSO_STRICT=1` rào mọi chỗ: game sập ngẫu nhiên hay treo khi nhiều luồng thì thử nó trước, hết lỗi tức là phần phân tích ngăn xếp trong `jit.c` (`private_at`) còn sót.
2. Dựng `engine/tests/tso_thu.c` và `engine/tests/jit_diff.c` bằng NDK, chạy trên điện thoại, ghim luồng vào nhân to, nhân nhỏ, rồi lẫn lộn. Mỗi bài ít nhất 100 triệu lượt.
3. Chạy lại với `VG_TSO_MODE=dmb`, `rcpc`, `stlr`.

**Đạt khi:** 0 kết quả bị cấm ở chế độ mặc định. Có một kết quả cấm thì dừng ở đó: ghi lại bài nào, nhân nào, chế độ `VG_TSO_MODE` nào rồi mới sửa. Chạy thêm một lượt không giữ thứ tự (sửa tay `tso = false` trong phép thử) để biết phép thử có đủ sức bắt lỗi không.

### D. Vulkan và Direct3D trên driver Mali

1. Theo thứ tự `vkinfo`, `vkcube`, `d3d9cube`, `d3d11cube`, `d3d12cube`, rồi `d9 d8 d10 d11 d12 d3dx d2d gl`.
2. Bật lớp kiểm lỗi của Khronos (validation layer) một lượt cho mỗi EXE. Trên máy viết mã chưa có lớp này nên **chưa từng chạy**: chắc chắn sẽ có báo lỗi thật.
3. So ảnh chụp với `docs/anh/`.
4. Ghi `vkinfo` của máy thật vào `docs/`: có đọc BC không, có ASTC không, có mấy họ hàng đợi, có `VK_EXT_map_memory_placed` không. Vài lớp chỉ bật được khi biết những điều này.
5. `dstorage.exe`: so MB/s và RAM thêm khi `mem.tepgpu` tắt và bật. So GUID trong `nt_dstorage.c` với `dstorage.h` của Microsoft trước khi thử game dùng DirectStorage.

**Đạt khi:** số phép đạt bằng bản x64, lớp kiểm lỗi không báo lỗi nào.

### E. Đo từng lớp tối ưu trên máy thật

1. Trang **Tối ưu** của app, hoặc `python3 tools/thongke.py --vong 8`. Máy cắm sạc, nguội dưới 33 °C, mỗi lớp ít nhất 5 cặp xen kẽ A B B A.
2. Ghi kết quả đè lên cột "điện thoại" trong `docs/THONG-KE-TOI-UU.md`. Lớp nào có lợi chắc thì bật mặc định, lớp nào hại thì tắt và ghi lý do.
3. Đo riêng RAM: `ram.exe a`, `b`, `c`, `d` với `mem.khe`, `mem.nguoi`, `mem.tep` bật và tắt. Xem `VmRSS`, `VmSwap`, số lỗi trang lớn mỗi giây, khung chậm nhất.
4. Bốn công tắc đang tắt vì chưa chứng minh được lợi trên máy tính: `mem.nguoi`, `mem.tranglon`, `nhip.ngu`, `mem.tep`. Chúng nhắm đúng vào điện thoại thiếu RAM, nên máy thật mới là nơi quyết.

**Đạt khi:** mỗi công tắc có một dòng số đo trên Vivo và một mặc định có lý do.

### F. Game thật đầu tiên

Chọn từ dễ tới khó, chỉ game bạn sở hữu, không chống gian lận:

1. Game 2D hoặc 3D nhẹ, Direct3D 9, 32 bit.
2. Game Unity 64 bit, Direct3D 11.
3. Game Unreal Engine 4, Direct3D 11 rồi 12.
4. Elden Ring ngoại tuyến, sau cùng.

Mỗi game: `--check` trước, viết hàm còn thiếu kèm phép thử, chạy, đọc `nhat-ky.txt`. Sau 3 game mà mỗi game mới vẫn cần hơn 100 hàm chưa có thì dừng bước này, báo lại, và chuyển sang hướng dự phòng ở mục 6.

**Đạt khi:** một game Direct3D 11 chơi được 30 phút không sập, có tệp `fps-*.csv`.

### G. So với Vigil PC và gắn vào app

1. Cùng game, cùng cảnh, cùng độ phân giải, máy nguội như nhau: FPS trung bình, 5% giây tệ nhất, RAM, swap, xung và nhiệt. Mẫu bảng ở mục 5.
2. Chỉ khi 5.0 bằng hoặc hơn ở **ít nhất một game** mới gắn vào Vigil PC, dạng thư viện dựng sẵn, chọn theo từng app, **tắt sẵn**.

## 4. Những chỗ nhiều khả năng hỏng trên máy thật

| Chỗ | Vì sao nghi | Nhìn vào đâu trước |
|---|---|---|
| Vùng mã vừa ghi vừa chạy | SELinux của app khác shell | `jit.c` có hai đường lùi: memfd ánh xạ hai lần, tệp đã xoá tên |
| Địa chỉ cố định dưới 4 GB | Máy ảo Java có thể đã chiếm | `App.attachBaseContext` giữ chỗ trước; EXE 32 bit cần nhất |
| Trang 16 KB | Máy mới có thể dùng | Đã căn khi liên kết, chưa chạy thử |
| Ảnh nén BC trên Mali | Nhiều driver Mali không đọc BC | `d3d_bc.c` mở nén bằng compute. Tốn RAM gấp 4 tới 8; xem `gpu.astc` ở `docs/CON-THIEU.md` |
| Tệp ánh xạ có lease | SELinux có thể cấm `F_SETLEASE` | `nt_core.c`, `mem.tep` phải tự tắt |
| `madvise`, `pagemap`, lease của tệp | SELinux có thể chặn | `bo_nho.c`, bị chặn thì phải tự tắt lớp đó và ghi nhật ký |
| Hàng đợi compute riêng | Vulkan chạy bằng CPU chỉ có một hàng đợi nên chưa từng chạy | `dev_queue` trong `d3d_vk.c` |
| Nhịp khung | qemu không có màn hình thật | `core/nhip.c`, công tắc `nhip.*` |

## 5. Mẫu báo cáo mỗi lần chạy

```
Ngày, commit, máy, Android, driver Vulkan, nhiệt lúc bắt đầu và kết thúc
Bước (A tới G):
Lệnh đã chạy:
Đạt / tổng:
Sai: tên phép thử, dòng SAI, 20 dòng cuối của nhật ký
Đã sửa: tệp, nguyên nhân gốc, phép thử mới
Còn vướng, cần chủ dự án quyết:
```

| | FPS TB | 5% tệ nhất | RAM | Swap | Lỗi trang lớn/giây | Xung CPU/GPU | Nhiệt |
|---|---|---|---|---|---|---|---|
| Vigil PC, commit ... | | | | | | | |
| Vigil Engine 5.0, tắt hết | | | | | | | |
| Vigil Engine 5.0, mặc định | | | | | | | |

## 6. Hướng dự phòng

Nếu bề rộng Windows là thứ chặn (bước F), không bỏ công: bộ dịch CPU, máy vẽ Direct3D trên Vulkan, bộ dịch shader, sổ RAM và nhạc trưởng đều là khối tách được, đem vào bản Wine đang chạy từng khối một, mỗi khối một công tắc.

## 7. Việc còn dở trong mã

Đủ ở `docs/CON-THIEU.md`, xếp theo mức chặn game. Đừng làm theo thứ tự danh sách: làm theo thứ mà game ở bước F thật sự đòi.

So với Wine 12.0-rc3, trên 19.288 hàm của 60 DLL: engine có tên 13.372 hàm, Wine 12.829. Khoảng 2.300 hàm của engine chỉ trả một câu cố định (Wine khoảng 1.000). Wine có 20 driver `.sys` giả lập, engine không có cái nào.

## 8. Hỏi chủ dự án trước khi làm

Đổi app Vigil PC, xoá dữ liệu trên điện thoại, cài thêm phần mềm, mua hay tải game, đăng gì ra ngoài, thêm thư viện của bên thứ ba, đổi giấy phép kho, bật `gpu.astc` (có mất chút chất lượng hình).
