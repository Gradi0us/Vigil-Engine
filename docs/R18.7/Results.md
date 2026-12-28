# R18.7 Preview 519 — Vivo

APK com.vigil.engine đã cài. SHA256 0C3885D582CC0194C8AD998205388FC460F758A032C676071A82B7A9D8BDDD86.

- Tự động và Full Driver hiển thị trực tiếp. Standard và Custom trong Nâng cao. Giữ cấu hình năm bit và kế thừa. Auto nhận diện CEF không phân biệt hoa thường. Direct3D/Vulkan vẫn dùng chung và chỉ tạo thiết bị khi ứng dụng yêu cầu.
- D3D11 kiểm tra danh sách feature level trước khi tạo Vulkan device. Sửa 5 ca tham số sai. SetSearchPathMode kiểm tra cờ, xử lý khóa chế độ an toàn và đổi thứ tự SearchPath. Sửa 4 ca. Chưa xác minh toàn bộ quy tắc tìm DLL.
- tools/reference19.py biên dịch x64 MSVC và chạy cùng EXE trên PC và Vivo. Standard và Full mỗi bên khớp 1500/1500 giá trị so sánh. Bổ sung 130 môi trường, đường dẫn và DLL, 80 TCP/UDP loopback IPv4, 30 quyền tiến trình, 145 texture, 20 khởi tạo và tìm kiếm. Android 29/29 kiểm thử. Kết quả chỉ áp dụng cho các ca đã đo.
- FL9_1 đến FL11_0 khớp 6 danh sách. 100 bài upload và readback cùng 45 bài keyed mutex giữa hai thiết bị D3D trong cùng tiến trình khớp pixel. Chưa chứng minh FL11_1, DX12, shader, swapchain hoặc hiện hình trong game.
- gpu183.exe ngoài bộ trên vẫn lỗi giữa hai tiến trình. Standard DuplicateHandle 5, Full OpenSharedResource1 0x80070057. Cần triển khai backing GPU dùng chung thực sự và đồng bộ liên tiến trình trước stress. HoYoPlay chưa nghiệm thu.
- Android không có volume OTG trong lượt thử. Genshin 0x901 chưa kiểm chứng lại. Chưa hoàn thiện chính sách Auto nâng cao, module driver mở rộng, phân loại lỗi chứng chỉ, benchmark 5 lượt và nghiệm thu đa game. Không công bố R19.
