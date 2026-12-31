# R38 · Đo thời gian dịch, tốc độ khung và nhiệt độ

**Kết quả đo Vivo** · [Menu, bản đồ và lần mở lại OpenTTD trên Vigil PC](R38-VIGIL-PC.md).

Công cụ [r38_measure.py](../tools/r38_measure.py) chỉ đọc dữ liệu đã thu. Chạy tại gốc kho Vigil Engine bằng Python 3 và PowerShell. Dữ liệu thô ở thư mục ngoài Git. Các số trong phần đối chiếu cũ dưới đây chỉ kiểm tra lại cách tính. Chưa có số đo R38 trên máy thật trong tài liệu này.

## Chạy nhanh trên đúng Vivo

Mỗi lần chạy [r32_parity.py](../tools/r32_parity.py) dùng thư mục riêng và hai thư viện ARM64 lấy từ APK, không cần thay bản đã cài. Công cụ kiểm SHA trên máy trước khi mở EXE. Dùng cùng thư mục mẫu GH20 đã đối chiếu bốn mã băm EXE với bản R32. Biến $candidate trỏ tới APK vừa dựng. So Engine Debug với Engine Debug hoặc đổi cả hai sang PC Release.

~~~powershell
$env:ANDROID_SERIAL = 'YOUR_DEVICE_SERIAL'
$fixtures = '..\docs\R1818\r31-675\driver675\GH20-bin'
$baseline = '..\docs\R34\B3-build\engine.apk'
$candidate = '.\android\app\build\outputs\apk\engine\debug\app-engine-debug.apk'
$root = '..\docs\R38\perf-' + (Get-Date -Format 'yyyyMMdd-HHmmss')
$cases = 's17_cpu_x64','s17_fs_x64','s17_cpu_x86','s17_fs_x86'
function Invoke-VigilR38Sample($apk, $label) {
    python -B tools/r32_parity.py --serial $env:ANDROID_SERIAL --apk $apk --exe-dir $fixtures --out "$root\$label" @cases
    if ($LASTEXITCODE -ne 0) { throw "Mẫu $label thất bại" }
}
Invoke-VigilR38Sample $baseline old0
Invoke-VigilR38Sample $candidate new0
python -B tools/r38_measure.py s17 --before "$root\old0" --after "$root\new0"
~~~

Chỉ dùng cặp đầu để kiểm tra luồng chạy. Khi cần so tốc độ, bỏ cặp khởi động này rồi chạy xen kẽ, đổi thứ tự từng cặp để giảm sai lệch do nhiệt. Giữ máy ở cùng trạng thái sạc và tác vụ nền.

~~~powershell
foreach ($i in 1..6) {
    if ($i % 2) {
        Invoke-VigilR38Sample $candidate "new$i"
        Invoke-VigilR38Sample $baseline "old$i"
    } else {
        Invoke-VigilR38Sample $baseline "old$i"
        Invoke-VigilR38Sample $candidate "new$i"
    }
}
$old = 1..6 | ForEach-Object { "$root\old$_" }
$new = 1..6 | ForEach-Object { "$root\new$_" }
python -B tools/r38_measure.py s17 --before @old --after @new
~~~

- Từng mẫu phải đúng SHA log, mã thoát host và guest, nội dung kiểm tra CPU hoặc hệ thống tệp. Công cụ từ chối gộp APK, thư viện hoặc cấu hình CPU khác nhau trong cùng nhóm, trùng log, sai EXE giữa hai nhóm, thiếu hay lẫn bộ đếm JIT. Cần giữ cùng Vivo và cùng biến thể APK vì báo cáo R32 không ghi model, serial hoặc tên gói.
- guest_us là trung vị năm vòng CPU hoặc ba vòng hệ thống tệp của từng tiến trình. jit_exit_us là tổng bốn bộ đếm build, restore, clear, link tại lúc thoát trên luồng khởi tạo JIT. Có mẫu x86 không ghi event=image nên dùng cùng điểm cuối cho cả hai kiến trúc. process_ms tính từ event=start tới event=exit, không bao gồm việc truyền APK. Không cộng ba giá trị này.
- Mỗi nhóm báo số tiến trình, trung vị và độ lệch tuyệt đối trung vị (MAD). delta_pct = 100 × (trung vị sau / trung vị trước − 1). Mức âm ứng với thời gian giảm. Một cặp chỉ cho số tham khảo. Nếu khác biệt cỡ độ phân tán, cần lặp lại. Chưa thể quy nguyên nhân cho một thay đổi mã cụ thể khi hai APK khác nhau ở nhiều mục.

## Đo trình khung trên màn hình

Mở đúng trò chơi qua PlayActivity, tắt FluidMotion và trình ghi hình, vào cùng bản lưu, hướng camera, chuyển động và độ phân giải. Chọn sẵn thiết bị trong ANDROID_SERIAL. Hai lần dùng cùng ứng dụng. Lệnh có --pc dành cho Vigil PC. Bỏ --pc cho Engine. Dùng --walk ở cả hai lần chỉ khi muốn gửi W/S và nhân vật có thể di chuyển an toàn. Mặc định không gửi phím.

~~~powershell
$clang = "$env:LOCALAPPDATA\Android\Sdk\ndk\27.1.12297006\toolchains\llvm\prebuilt\windows-x86_64\bin\aarch64-linux-android26-clang.cmd"
$clock = "$root\vigil_clock"
& $clang -O2 -o $clock tools/vigil_clock.c
python -B tools/vigil_frame_capture.py "$root\before" --clock $clock --seconds 20 --pc
# Sau khi chuyển sang bản mới, tải lại đúng cảnh và chờ mức nhiệt ban đầu tương đương.
python -B tools/vigil_frame_capture.py "$root\after" --clock $clock --seconds 20 --pc
python -B tools/r38_measure.py frames "$root\before" "$root\after"
~~~

Dùng tiền tố tệp không gồm đuôi. Có thể đưa một tiền tố để xem riêng. Trình thu kiểm tra đúng tiến trình, cửa sổ trước và sau phép đo. Trình đọc sử dụng [kiểm tra vòng đệm SurfaceFlinger](../tools/vigil_frame_report.py) có sẵn, loại mốc trùng, kiểm biên và đối chiếu số khung từng giây. Thời gian p50/p95 tính trên các khoảng giữa hai lần trình thực tế trong cửa sổ đo, lấy phần tử thứ ceil(p × n) với p từ 0 đến 1. longest_hold_in_window_ms tính cả khoảng chờ ở hai đầu. zero_frame_seconds đếm số giây không trình khung. FPS trình khung có thể gồm khung nhân tạo. Không xem số khung ở launcher là FPS của game.

Đọc riêng skin_c, battery_c, hal_cpu_c, hal_gpu_c, hal_soc_c và mức nhiệt Android os_level từ .skin nếu có. Các chỉ số HAL có thể cùng xuất phát từ một cảm biến. Không dùng nhiệt pin làm nhiệt chip. Hai lượt phải cùng tên gói, thời lượng và thao tác. Kiểm tra thủ công tên máy, game, mã APK, màn chơi và thiết lập vì tệp cũ không đủ các thuộc tính này. Lặp tối thiểu ba lần mở mới và ba lần trở lại từ nền, báo riêng hai trạng thái. Phép đo 20 giây không chứng minh mức ổn định dài hạn.

## Kiểm tra lại dữ liệu đã có

~~~powershell
python -B tools/r38_measure.py driver ..\docs\R34\B1\driver
python -B tools/r38_measure.py s17 --before ..\docs\R1818\r31-675\driver675\GH20bench --after ..\docs\R32\b6bench
python -B tools/r38_measure.py frames ..\docs\R1818\FPS665\pc101fast-a
python -B tools/r38_measure.py frames ..\docs\R1818\FPS665\pc101warm-a
python -B -m unittest discover -s tools -p 'test_r38_measure.py'
~~~

**R34 B1, cùng bản dựng.** Xác minh 28 log, bỏ cặp đầu, còn sáu lượt tắt và sáu lượt bật Full Driver cho mỗi mẫu x64. Nhiệt pin ghi nhận 35,1 °C. Tệp driver.json thiếu SHA APK và EXE nên chỉ so trong đợt.

| Mẫu | Tắt, µs | Bật, µs | Chênh lệch | MAD tắt / bật, µs |
|---|---:|---:|---:|---:|
| CPU | 3.926,5 | 3.924 | −0,064% | 4 / 2,5 |
| Hệ thống tệp | 14.882 | 14.960,5 | +0,527% | 19 / 88,5 |

**GH20 và R32 B6, mỗi bản một lượt.** Phép đo chỉ để tái hiện dữ liệu cũ.

| Mẫu | Thời gian guest GH20 → B6, µs | JIT GH20 → B6, µs |
|---|---:|---:|
| CPU x64 | 3.988 → 3.931 | 6.968 → 7.985 |
| CPU x86 | 3.914 → 3.933 | 6.176 → 7.349 |
| Tệp x64 | 15.192 → 15.058 | 9.185 → 9.877 |
| Tệp x86 | 15.356 → 15.053 | 9.841 → 9.817 |

**Elden Ring trên Vigil PC 1.0.1.** Hai cửa sổ đo có thời lượng khác nhau, giữ hai dòng riêng như [tài liệu gốc](benchmark.md).

| Phiên | Khung / giây đo | FPS | p50 / p95, ms | Nhiệt bề mặt, °C | Nhiệt pin, °C |
|---|---:|---:|---:|---:|---:|
| Mở mới | 550 / 20 | 27,50 | 33,081 / 49,622 | 30,4 → 32,6 | 22,0 → 22,9 |
| Quay lại từ Home | 784 / 36 | 21,78 | 49,626 / 49,630 | 28,9 → 31,5 | 23,1 → 23,9 |

**Genshin PC B3.** [Phiên b3history1](R34-DIRECT-PLAY.md) dừng sau 3.654 ms từ khi nạp ảnh EXE, mã 2301. Bộ đếm JIT trên luồng khởi tạo ghi tổng 464.638 µs, gồm 354.086 dựng, 20.757 khôi phục, 65.688 dọn và 24.107 liên kết. Chưa có cảnh chơi để đo FPS. Chưa xác định nguyên nhân thoát qua thời lượng này.
