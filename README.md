# Vigil Engine 5.0

Engine đồng bộ bộ nhớ, CPU và GPU cho Vigil PC. **Đang ở giai đoạn nghiên cứu.** Chưa có gì ở đây được gắn vào app hay chạy trên điện thoại.

| Thư mục | Có gì |
|---|---|
| `docs/PLAN-v5.0-duet-Engine-Dong-Bo.md` | Thiết kế, lý do, lộ trình và điều kiện dừng |
| `core/` | Phần lõi C11: sổ khung, nhạc trưởng, nhịp trình |
| `tools/duonggang.py` | Lần đường găng của khung hình qua CPU lẫn GPU từ bản ghi Perfetto |
| `tools/bandocho.py` | Luồng đang chờ dữ liệu từ vùng nhớ nào |
| `sim/khung.py` | Mô hình khung hình, khớp với số đo ngày 24/12/2026 |
| `tests/` | Bài kiểm cho mọi thứ ở trên |

Chạy hết bài kiểm (khoảng 10 giây, cần gcc, Python 3 và gói `capstone`):

```
sh tests/run.sh
```
