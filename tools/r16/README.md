# R16 · Đối chiếu driver Windows với Vigil Engine

27/12/2026 · nhánh r16/driver-parity từ ad7d9aa. Mốc thử nghiệm engine độc lập. Không thay thế ứng dụng com.vigil.pc đang cài. Không thay đổi cấu hình bảo mật hay cài driver trên máy tính.

## Kết quả đo

| Bài | Đối chứng | R16 |
|---|---|---|
| probe.exe x64 chạy trên Windows 11 Pro 22621.2428 và Vivo V2502A | 51/90 trường hành vi khác trên APK Vigil PC 501 | 0/90 khác, lặp ba lượt và một lượt kiểm lại |
| Driver mẫu do dự án viết, dùng Microsoft WDK với FxDriverEntry và KMDF 1.15 | StartService lỗi 127 do thiếu import WdfLdrQueryInterface | Đạt 15 kiểm tra |
| Cùng mã nguồn, liên kết KMDF 1.33 | Cùng lỗi 127 | Đạt 15 kiểm tra |
| MinGW WDM, KMDF, thiết bị, tắt driver, dịch vụ | Không gộp với WDK | 133 + 74 + 138 + 5 + 48 = 398 kiểm tra đạt |

Hàm EnumDeviceDrivers cho số lượng 252 trên máy tính, 2 trên runtime. Đây là trường thứ 91 dùng làm thông tin môi trường. 90 trường còn lại có nhiều phép lặp cho buffer 0–13 byte, không phải 90 API độc lập. Kiểm thử thiết bị và Windows thực dùng cùng EXE truy vấn chỉ đọc. Riêng driver WDK và MinGW chỉ chạy trong tiến trình driver user-mode của Vigil, không nạp vào kernel Windows. Hai bản WDK dùng cùng mẫu phần mềm non-PnP. Chúng thực hiện tạo dịch vụ, mở thiết bị, IOCTL, lỗi thiếu chỗ, yêu cầu pending, CancelIoEx, nhận đúng một completion hủy, dừng, xác nhận đã dỡ và xóa dịch vụ.

Các phiên Android dùng thư viện trích từ APK qua ADB shell, prefix tạm riêng. Chưa đo hành vi dưới UID của ứng dụng hoặc game thương mại. Một số ca âm WDM/KMDF chủ ý làm tiến trình driver thử nghiệm dừng và kiểm tra host xử lý. Không dùng số lần thử này để suy ra tỉ lệ tương thích ứng dụng.

- APK cũ c076293814534563047410b792e25e661265205d170fe342eec1e8a3634c7f34
- APK debug com.vigil.engine R16 9296196ea2f09cbe508e15c3ba9a3f3bbcbf2ce0983c19e09549113a0ef70776
- libvigilengine.so R16 bf9f32f3c423796b132d926dd9890d9a29cf3ffe3836c9a67021cc4a1f2da8a8
- Chữ ký APK và zipalign -P 16 đã kiểm tra. Vivo thử với trang 4 KiB.
- Hồ sơ cục bộ D:/Vivo/docs/driver-compare/r16-baseline, r16-final và r16-check. comparison.csv trong r16-final có số trước và sau. Hai bản APK có nền khác nhau, kết quả đo cho biết hành vi từng bản. Không dùng để so tốc độ.

## Phạm vi đã thay đổi

- IOCTL_STORAGE_GET_DEVICE_NUMBER trên ổ tích hợp cần đủ 12 byte. Khi thiếu, Win32 trả 122, NT trả C0000023, không ghi đè IOSB và không phát IOCP. MOUNTDEV_QUERY_DEVICE_NAME giữ phép thử trả một phần. Đã sửa kỳ vọng sai của bộ tự kiểm cũ.
- WdfLdrQueryInterface có điểm vào để loader giải quyết import. Khi hỏi giao diện tùy chọn chưa có, trả STATUS_NOINTERFACE. Chưa có triển khai class extension. Việc liên kết được import không chứng minh driver đã gọi nó.
- Thêm WdfRegistryQueryMultiString và WdfRegistryAssignMultiString tại 237 và 243 theo wdffuncenum.h 1.33. Kiểm tra dữ liệu UTF-16 và hoàn tác khi lỗi. Mở rộng test hủy khi đang giữ tham chiếu. 158/458 vị trí có ánh xạ, còn 300 vị trí fallback. Có vị trí dùng chung handler hoặc hành vi chưa đủ.
- NT dùng một nhóm CPU với chỉ số liên tục. Kiểm tra group, index, số CPU và ánh xạ hai chiều. Tham chiếu [KeQueryActiveProcessorCountEx](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-kequeryactiveprocessorcountex), [KeGetProcessorNumberFromIndex](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-kegetprocessornumberfromindex), [KeGetProcessorIndexFromNumber](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-kegetprocessorindexfromnumber).
- CM_Get_DevNode_Status từ chối flag sai. GetDevicePowerState kiểm tra handle và loại thiết bị. Chỉ ổ đĩa ảo được mô hình hóa là luôn bật. Chưa có toàn bộ PnP, DMA hay chuyển trạng thái nguồn D0–D3.

## Chạy lại trên Windows với ADB USB

Từ gốc kho, dùng Docker image vigil-engine5:u2404 có MinGW, Android SDK, NDK 27.1, JDK và Python 3. Dựng hai mẫu theo [hướng dẫn WDK](wdk/README.md). Không chạy client WDK ngoài môi trường kiểm thử Vigil.

~~~powershell
docker run --rm --network none -v "${PWD}:/src" -w /src/tools/r16 vigil-engine5:u2404 x86_64-w64-mingw32-gcc -O2 -Wall -Wextra -Werror probe.c -o probe.exe -lsetupapi -lpsapi -lcfgmgr32
docker run --rm --network none -v "${PWD}:/src" -w /src/engine vigil-engine5:u2404 make -j2 build/guest/driver.exe build/guest/thietbi.exe build/guest/kmdf.exe build/guest/dichvu.exe
Push-Location android
.\gradlew.bat --max-workers=3 :app:assembleDebug
Pop-Location
python -B tools/r16/compare.py --apk android/app/build/outputs/apk/debug/app-debug.apk --out "$env:TEMP/vigil-check-$(Get-Date -Format yyyyMMddHHmmss)" --wdk "$env:TEMP/vigil-r16-wdk/build-33" --wdk "$env:TEMP/vigil-r16-wdk/build-15" --guests
~~~

Mỗi lượt cần thư mục đầu ra mới. wdk0 và wdk1 đánh theo thứ tự tham số. Không truyền --wdk thì không chạy mẫu WDK. Không truyền --guests thì chỉ chạy probe và các mẫu WDK được chọn. Thử lại trên máy trang 16 KiB, xác minh dưới UID app, mở rộng fixture bằng driver phần mềm độc lập khác, ưu tiên các hàm thiếu theo trace và test bất đồng bộ trước khi đổi mặc định he.driver.
