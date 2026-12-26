# Kho thử Vigil

Dùng Python 3.11 trở lên. Từ thư mục gốc trên Linux hoặc WSL, dùng một thư mục riêng ngoài kho mã.

```sh
K="$HOME/ve5-kho"
python3 tools/kho_thu.py tai --kho "$K" -j 3
python3 tools/kho_thu.py chay --kho "$K" --lenh 'engine/build/vigil-run {exe} {args}' -j 2
python3 tools/kho_thu.py bang --kho "$K"
python3 tools/kho_thu.py dien-thoai --kho "$K" --runner android/out/libvigilrun.so -j 2
```

- Thêm tên như `jq love` vào lệnh tải hoặc chạy để chọn gói. Sau khi tải, chỉ cần lặp lệnh chạy. Mẫu lệnh tách theo cú pháp POSIX, không qua shell. Dùng đường dẫn tuyệt đối cho đối số chỉ tệp của trình chạy. Không chạy trực tiếp EXE trên Windows.
- Lệnh điện thoại cần `VG_DEV`, ADB và hai thư viện cạnh nhau từ `sh android/adb.sh build`. Mỗi lần chỉ xóa rồi tạo lại `/data/local/tmp/ve5/kho` trên máy đã chọn.
- Bộ cài chỉ chạy qua Vigil. Riêng 7-Zip cần MinGW x64 hoặc môi trường MSVC x64 để dịch `tools/kho_msi.c`, hoặc đặt sẵn `kho-msi.exe` trong `$K`. Vigil nhận `msiexec.exe /i … /qn` ở tiến trình con (`engine/nt_proc.c:1244`, `engine/nt_msi.c:1502`).
- `bang` đọc `ket-qua.json` của lần chạy gần nhất. Xem ảnh PPM, log và sổ TSV trong `$K/<tên>/<bản>/run-*`. Gói có SHA256 trống sẽ ghi mã lần tải đầu vào tệp `sha256` cạnh gói. Khi mã sai, kiểm tra nguồn trước khi xóa tệp `goi` để tải lại.
- Cửa sổ đạt khi có ảnh khác màu giữa các điểm tại khung N, N+5 hoặc N+30. Máy tính dừng sớm khi thấy ảnh đạt. Điện thoại chờ đến khi thoát hoặc hết hạn rồi xét ảnh. CLI và bộ cài cần mã thoát đúng cùng chữ yêu cầu nếu có. Kết quả chỉ xác nhận dấu hiệu khởi động hoặc cài đặt.
- Chạy kiểm ngoại tuyến bằng `python3 tools/test_kho_thu.py`.

## Đối chiếu với engine

| Biến | Nơi đọc |
|---|---|
| `VIGIL_ROOT`, `HOME` | `engine/nt_core.c:1102` |
| `VIGIL_OPT=so.thieu=1`, `VIGIL_THIEU` | `engine/toi_uu.c:45`, `engine/nt_thieu.c:58`, `engine/pe.c:880,1172,1239` |
| `VIGIL_SHOT` | `engine/screen.c:222,406–410`, khung bắt đầu từ 1 ở dòng 123, PPM ở dòng 186 |
| `VIGIL_SCREEN_BACKEND=headless` | `android/chuyen_man.c:66`, `android/vigil_android.c:112` |

`TMPDIR` dành cho tệp tạm của hệ điều hành như trong `android/chay-thu.sh:6`. Bảng gộp hai loại `import` và `GetProcAddress`, mỗi chương trình chỉ tính một lần cho mỗi hàm.
