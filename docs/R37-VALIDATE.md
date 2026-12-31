# R37 · Kiểm chứng dựng hình Direct3D 11 trên Windows và Vigil

**Bổ sung đối chứng Vivo** · [C4 khớp mẫu 11.0 và bị chặn ở 11.1](R38-VIGIL-PC.md). Các số bên dưới là phép đo Windows gốc.

Ngày 31/12/2026. Bộ mẫu x64 kiểm tra ảnh do Direct3D thực sự dựng vào texture ngoài màn hình. Mỗi lượt yêu cầu đúng một feature level. Mức `b000` là 11.0, `b100` là 11.1. Nếu tạo thiết bị thất bại, mẫu báo bị chặn và dừng, không thử lại ở mức thấp hơn.

## Đối chứng Windows đã chạy

Biên dịch bằng MSVC x64, thư mục chứng cứ cục bộ `D:\Vivo\docs\R37\probe1`. Tệp `windows.json` chứa lệnh, mã thoát, SHA-256 và từng dòng kết quả. Mỗi trường hợp có một tệp `*-windows.log` riêng.

| Tham số r37_gfx | Mức yêu cầu | GPU mặc định của Windows | WARP | Số sai khác trong mỗi lượt chạy được |
|---|---|---|---|---|
| Không truyền tham số | 11.1, VS ghi u63 | Đạt | Đạt | 0/12.395 pixel và 0/25 từ UAV |
| `--uav1` | 11.1, VS ghi u1 | Đạt | Đạt | 0/12.395 pixel và 0/25 từ UAV |
| `--fl110` | 11.0 cơ bản | Đạt | Đạt | 0/12.395 pixel |
| `--fl110 --uav1` | 11.0, thăm dò VS ghi u1 | Bị chặn | Bị chặn | CreateVertexShader trả `0x80070057`, chưa vẽ |

Cả hai đường Windows đều tạo được thiết bị 11.0 ở dòng cuối. Phép thử này chủ đích quan sát phần mở rộng chạy lại shader của Vigil trên phần cứng thiếu vertex stores. Nếu Vigil dựng đúng ảnh và ghi đúng UAV ở đó, vẫn ghi riêng kết quả tại `b000`. Không cộng phép thử đó vào số lượt đạt 11.1.

| Mẫu đi kèm | Kết quả trên Windows | Mục đích |
|---|---|---|
| [r32_gfx](../engine/guest/r32_gfx.cpp) | 40/40 ở b100, `--fl110` bị chặn khi tạo VS | Sát biên scratch 16 MiB, draw trực tiếp và gián tiếp, mask pixel shader và vùng canh |
| [r32_opts](../engine/guest/r32_opts.cpp) | 3.456/3.456 ở b000 trên phần cứng và trên WARP | ClearView trên mip và lát cắt của texture 3D, immediate và deferred |
| [r32_vk](../engine/guest/r32_vk.cpp) | Chọn b100, 0 pixel sai | Sao chép texture có pitch và vị trí lệch, chấp nhận cả 11.0 |

Hai lệnh `r37_gfx --unknown` và `r37_gfx --fl110 --fl110` trả 3 như dự kiến. Bộ kiểm tra log vượt qua 5 phép thử offline, bao gồm phát hiện thiếu dòng, trùng dòng, checksum sai, thiếu mã thoát hoặc sai hash.

## Phép đo

[Trình mẫu](../engine/guest/r37_gfx.cpp) dựng một tam giác phủ texture RGBA8 UNORM 67 × 37. Vertex shader xuất tọa độ để nội suy. Pixel shader mã hóa vị trí vào kênh đỏ và lục, ghi giá trị nhận từ VS vào kênh lam. Mỗi lần vẽ đọc ngược cả 2.479 pixel, bao gồm nền ngoài hình chữ nhật cắt. Ở chế độ UAV, ba đỉnh ghi ba từ 32 bit phân biệt vào giữa buffer với hai từ canh. Lệnh rỗng phải giữ nguyên cả năm từ.

| Lệnh | Miền cắt [trái, trên, phải, dưới) | Checksum b000 cơ bản | Checksum có ghi UAV |
|---|---|---|---|
| Draw | 0, 0, 67, 37 | `005e2b4c` | `de442b4c` |
| DrawIndexed, bắt đầu tại chỉ số 1 | 3, 2, 65, 34 | `340f2468` | `dfbb2468` |
| DrawInstancedIndirect, offset 16 byte | 1, 4, 53, 36 | `c38c9a88` | `801c9a88` |
| DrawInstancedIndirect, offset 32 byte, không có instance | Cả ảnh giữ màu xóa | `1379e108` | `1379e108` |
| DrawIndexed qua command list | 5, 6, 66, 37 | `e7410ad2` | `8f8b0ad2` |

Đọc từng hàng theo `RowPitch`, so sánh chính xác cả từ RGBA, bỏ qua byte đệm. Checksum là giá trị 32 bit trên từng từ RGBA theo thứ tự hàng. [Trình đối chiếu](../tools/r37_gfx_check.py) dựng lại giá trị mong đợi độc lập trên CPU. Nó kiểm tra cả 5 dòng, số pixel, số từ, mức thiết bị, mã thoát và mã băm. Khi gặp sai khác, tìm `xy=` hoặc `word=` trong log để biết tọa độ hoặc chỉ số sai đầu tiên của từng lệnh.

## Chạy lại

Từ thư mục gốc dự án trong PowerShell với Visual Studio C++ và Windows SDK. Dùng một đường dẫn đầu ra chưa tồn tại. [Tệp dựng](../tools/build_r37_gfx.cmd) tạo DXBC tại bước biên dịch nên thiết bị chỉ nhận EXE đã nhúng shader.

```powershell
$bin = Join-Path $env:TEMP ("r37-" + [guid]::NewGuid().ToString("N"))
.\tools\build_r37_gfx.cmd $bin
if ($LASTEXITCODE) { throw 'build failed' }
& "$bin\r37_gfx.exe" --warp
& "$bin\r37_gfx.exe" --warp --uav1
& "$bin\r37_gfx.exe" --warp --fl110
& "$bin\r37_gfx.exe" --warp --fl110 --uav1
python -m unittest tools.test_r37_gfx_check -v
```

Để so sánh cùng EXE trên Windows và Vivo, đặt `$serial` thành serial ADB của điện thoại và `$apk` thành đường dẫn đến APK cần đo. Chạy riêng từng APK Engine và PC với thư mục mới. [Runner R32](../tools/r32_parity.py) dùng thư viện từ APK, đối chiếu SHA-256 trên máy, chạy qua libvigilrun và lưu `results.json` cùng các log thô.

```powershell
$out = Join-Path $env:TEMP ("r37-run-" + [guid]::NewGuid().ToString("N"))
$cases = @('r37_gfx','r37_gfx --uav1','r37_gfx --fl110','r37_gfx --fl110 --uav1',
           'r32_gfx','r32_gfx --fl110','r32_opts','r32_vk')
python tools/r32_parity.py --serial $serial --apk $apk --exe-dir $bin --out $out --timeout 90 --windows @cases
python tools/r37_gfx_check.py $out --exe-dir $bin --windows
```

- Runner R32 đánh dấu mọi mã thoát khác 0. Dù runner trả 1, vẫn kiểm từng dòng vì phép thăm dò `--fl110 --uav1` và `r32_gfx --fl110` có thể trả 4 trên Windows. Trình đối chiếu riêng chỉ chấm ba chế độ bắt buộc của `r37_gfx` và ghi riêng thăm dò nếu có. Xem `r32_*` trong báo cáo gốc.
- EXE R37 trả 0 khi khớp toàn bộ, 1 khi sai dữ liệu hoặc mức thiết bị, 2 khi lỗi API, 3 khi sai tham số, 4 khi bị chặn. Mục `blocked-device` trên 11.1 luôn khiến kiểm chứng thất bại.
- SHA-256 các EXE của lượt này được ghi dưới đây. Khi biên dịch bằng SDK khác, dùng hash đúng của bộ EXE mới và chạy lại cả hai phía.

| EXE | SHA-256 |
|---|---|
| r37_gfx | `b6760e2eba303fcf875cadf49e8f7d117152072257fd33da5f4e10a5393cda8d` |
| r32_gfx | `f18c57c9cb8f10e4cfa19adaf06c396d8b5ab5e065b7aaeeb9c034ff2fd21a6e` |
| r32_opts | `8ce2d7378dd3c11e24eb951d1265164ec2bd0bc1bdccb9a35f5fc44b797c28fe` |
| r32_vk | `43b4b21299bafdb0e9d9c4f0be6fc99100266fa1943cbbf8ce57777568ca0e44` |

## Phạm vi kết luận

Số đo ở đây là đối chứng Windows. Kết quả Vivo cần gắn đúng hash APK và nhật ký riêng của từng lượt. Ghi thành công vào u63 chỉ xác minh một slot cao, chưa xác nhận 64 UAV đồng thời. Các phép thử chưa bao phủ toàn bộ tessellation, geometry, đa mẫu hay present lên màn hình. Chúng không đo FPS, mức tương thích tổng thể hoặc nguyên nhân thoát của game trước khi vào Direct3D.
