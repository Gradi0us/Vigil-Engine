# PLAN-v5.0-duet: engine đồng bộ bộ nhớ, CPU, GPU

**Ngày:** 24/12/2026. **Tình trạng:** nghiên cứu. Ba mảnh lõi đã viết và qua bài kiểm trên máy chủ. Chưa mảnh nào chạy trên điện thoại.
**Phạm vi:** mọi game, mọi máy ARM64. Không giảm chất lượng hình, không đụng chống gian lận, không cần root, giữ Wine 11 gốc.
**Ký hiệu:** [đo] số từ điện thoại của dự án. [mây] chạy trên máy chủ. [mô hình] kết quả từ `sim/khung.py`. [mã] đọc trong mã nguồn. [ước] suy ra, chưa ai đo.

Bản đang chạy có file riêng, PLAN-v4.6.2-duet. Hai bên dùng chung công cụ đo trong kho này.

---

## 0. Đọc trong một phút

1. **Có xây được không: được.** Mượt theo nghĩa "các phần ăn khớp" là đúng thứ engine này nhắm tới.
2. **Có nên viết lại hết lõi không: không.** 71% CPU của game là chính mã của game [đo]. Viết lại mọi thứ khác cũng không đụng tới phần đó. Thứ đáng làm mới là **các chỗ nối**, nơi mỗi khung mất khoảng 10 đến 15 ms vì các bên chờ nhau.
3. **Ý chính của 5.0:** Memory, Forge và Prism không còn là ba engine chạy cạnh nhau. Chúng cùng nhìn một **sổ khung**, cùng một **bản đồ nhớ**, và cùng nghe một **nhạc trưởng**.
4. **Điểm mới nhất:** nhạc trưởng **tự làm phép đo đối chứng ngay trong lúc chơi**. Nó bật thử từng công tắc, so A B B A, giữ cái làm khung ngắn đi, bỏ cái còn lại. Nhờ vậy không cần cấu hình riêng cho từng máy hay từng game. Trong mô hình, nó tự đi từ **25,3 lên 28,4 FPS** và chưa lần nào giữ công tắc vô dụng hay có hại trong 60 lần chơi giả lập [mô hình].
5. **Làm từng nấc, mỗi nấc có điều kiện dừng.** Nấc đầu chỉ ghi sổ, không đổi hành vi gì.

---

## 1. Viết lại hết thì được gì

CPU của tiến trình game đi đâu, đo lúc nóng ngày 24/12 [đo]:

| Phần | Tỷ lệ | Viết lại có bớt được không |
|---|---|---|
| Mã của game, đã dịch sang ARM | 71,3% | Chỉ bớt được nếu bộ dịch giỏi hơn. Forge đang gọt dần, mỗi lần 3 đến 5% |
| Vòng quay chờ của game | 2,8% | Bớt được bằng cách nhường nhân |
| VKD3D (d3d12core) | 8,9% | Bớt được một phần nếu chạy bằng mã ARM gốc |
| ntdll và nhân hệ điều hành | 10,2% | Bớt được ít, đã gọt nhiều |
| Phần client của Prism | 3,3% | Bớt được nếu bỏ ranh giới tiến trình |

Ngoài ra Prism dùng 43% của một nhân ở tiến trình khác [đo].

**Ba mức làm mới, xếp theo cái được và cái mất:**

| Mức | Làm mới gì | Được gì | Mất gì |
|---|---|---|---|
| **A. Chỗ nối** | Sổ khung, bản đồ nhớ, lịch CPU, đồ thị khung, nhạc trưởng, nhịp trình | Đánh vào 10 đến 15 ms chờ nhau mỗi khung. Khung đều hơn | Vừa phải. Mỗi mảnh tắt được riêng |
| **B. VKD3D thành mã ARM gốc** | Bỏ bước dịch x86 cho phần đồ hoạ | Claude Code ước khoảng +3,5% [ước] | Ranh giới gọi hàm giữa game x86 và thư viện ARM. Ước 3 tới 6 tuần theo Claude Code |
| **C. Viết lại hết, gồm bộ dịch và Windows API** | Tất cả | Không có số nào cho thấy hơn A và B | Mất toàn bộ phần đã ổn. Lỗi mới ở chỗ khó tìm nhất |

**Đề xuất: làm A, đo xong mới quyết B. Không làm C.** Ý "làm mới lại hết các phần cốt lõi" của bạn đúng với phần nối, không đúng với phần dịch mã và Windows API.

---

## 2. Vấn đề thật: các bên nối đuôi nhau

Mô hình khớp với sáu số đo (chi tiết ở PLAN-v4.6.2-duet mục 3) cho bức tranh này:

```
CPU  ▏▓▓▏ngủ chờ GPU▕▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▏▓▓▏ngủ chờ GPU▕▓▓▓▓▓
GPU  ▓▓▓▓▓▓▓▓▓▓▓▓▓▏đói▕▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▓▏đói▕▓▓▓▓
                  ↑ GPU xong khung trước, CPU mới được làm tiếp
```

Mỗi mối nối hiện có một cách chờ riêng, không ai biết ai:

| Mối nối | Hiện chờ bằng gì | Mất khoảng |
|---|---|---|
| Luồng chính chờ luồng phụ | Quay vòng, giữ nhân mạnh nhất | 5 đến 8 ms mỗi khung [đo] |
| Luồng chính chờ GPU | Ngủ, qua năm chặng báo tin | 4 đến 7 ms [đo] |
| GPU chờ CPU nộp | Đứng không | 2,3 ms, cộng phần chưa rõ [đo] |
| GPU trống giữa hai việc | Rào chắn toàn phần mỗi lần nộp | 2,6 ms [đo] |
| CPU đọc vùng nhớ GPU | Đi thẳng ra RAM, không bộ đệm | Chưa đo |

Các con số này **chồng lên nhau**, không cộng được. Chỉ đường găng mới cho biết cái nào thật sự làm dài khung, nên công cụ `tools/duonggang.py` đi trước mọi thứ.

---

## 3. Năm luật của engine

1. **Khung là đơn vị.** Mọi vùng nhớ, mọi pha CPU, mọi lần nộp GPU đều mang số khung. Hỏi "vùng này dùng xong chưa" thành "khung 812 xong chưa".
2. **Một đồng hồ.** Mọi mốc dùng bộ đếm `CNTVCT_EL0` của ARM. Mọi tiến trình và mọi nhân đọc được, không cần gọi nhân hệ điều hành.
3. **Sổ sai thì chỉ chậm, không bao giờ sai hình.** Không quyết định nào về tính đúng được dựa vào sổ hay vào nhạc trưởng. Fence và rào chắn vẫn là thứ bảo đảm hình đúng.
4. **Tắt hết là về 4.6.** Mỗi mảnh có công tắc riêng.
5. **Không cấu hình theo tên máy hay tên game.** Chỉ hỏi khả năng, rồi đo tại chỗ.

---

## 4. Kiến trúc

```
        ┌───────────────────────── SỔ KHUNG (trang nhớ chung) ─────────────────────────┐
        │  mỗi khung: ai chờ ai, bao lâu                                               │
        └──▲──────────────▲────────────────▲──────────────────▲──────────────┬─────────┘
           │ ghi          │ ghi            │ ghi              │ ghi          │ đọc
   ┌───────┴──────┐ ┌─────┴───────┐ ┌──────┴────────┐ ┌───────┴──────┐ ┌─────▼────────┐
   │ BẢN ĐỒ NHỚ   │ │ LỊCH CPU    │ │ ĐỒ THỊ KHUNG  │ │ NHỊP TRÌNH   │ │ NHẠC TRƯỞNG  │
   │ Vigil Memory │ │ Vigil Forge │ │ Vigil Prism   │ │ Prism        │ │ thử A B B A  │
   └───────▲──────┘ └─────▲───────┘ └──────▲────────┘ └───────▲──────┘ └─────┬────────┘
           └──────────────┴────────────────┴──────────────────┴── công tắc ──┘
```

| Mảnh | Hiện nay | Trong 5.0 | Giữ nguyên |
|---|---|---|---|
| **Sổ khung** | Không có. Mỗi lần đo phải ghi Perfetto rồi viết script | 64 khung gần nhất, 8 số mỗi khung, một trang nhớ chung giữa game và Prism | |
| **Bản đồ nhớ** | Mỗi vùng nhìn thấy từ CPU đều không bộ đệm. Mỗi nơi giữ fence riêng để biết khi nào dùng lại | Mỗi vùng có vai trò và số khung dùng cuối (mục 5) | Cách Vigil Memory giữ app sống và quản lý RAM |
| **Lịch CPU** | Luồng chờ quay vòng. Hệ điều hành tự xếp 7 luồng phụ, 59% thời gian ở nhân nhỏ [đo] | Biết đang ở pha nào. Luồng chờ nhường nhân. Báo ADPF cả thời gian CPU lẫn GPU | Bộ dịch mã và cache mã dịch của Forge |
| **Đồ thị khung** | Prism gộp và nới rào chắn trong từng command buffer | Nhìn cả khung: gộp lượt, nới rào chắn giữa các lần nộp, quyết định nộp sớm hay gộp | Giao thức lệnh, bộ giải nén ảnh |
| **Nhịp trình** | Ảnh vẽ xong là đưa lên ngay | Giãn đều khoảng cách giữa hai ảnh | |
| **Nhạc trưởng** | Người đo bằng tay, sửa mặc định bằng tay | Tự thử, tự giữ, tự bỏ | |

---

## 5. Bản đồ nhớ

Mỗi vùng nhớ chung có **một vai trò** quyết định loại nhớ:

| Vai trò | CPU làm gì | GPU làm gì | Loại nhớ đúng | Hiện nay |
|---|---|---|---|---|
| Nạp lên (upload) | Ghi tuần tự | Đọc | Không bộ đệm, gộp ghi | Đúng |
| Đọc ngược (readback) | **Đọc** | Ghi | **Có bộ đệm**, làm mới khi khung xong | **Sai**, không bộ đệm [mã] |
| Descriptor cho shader | Ghi | Đọc | Không bộ đệm, gộp ghi | Đúng |
| Descriptor phía CPU | Đọc và ghi | Không | RAM thường | Đúng |
| Chỉ GPU | Không | Đọc và ghi | Nhớ riêng của driver, ảnh được nén | Có thể mất nén (K1 của 4.6.1) |

**Thu hồi theo khung.** Mỗi vùng ghi số khung cuối cùng GPU dùng tới. Sổ cho biết khung nào đã xong, nên một phép so sánh thay cho việc hỏi từng fence. Fence thật vẫn là thứ đánh dấu khung xong (luật 3).

**Dọn dẹp đúng lúc.** Vigil Memory chỉ nén hoặc trả RAM trong khoảng luồng chính ngủ chờ GPU, khi các nhân gần như rảnh [đo]. Không bao giờ dọn giữa một pha việc.

**Điều kiện dừng:** nếu `tools/bandocho.py` cho thấy dưới 2% thời gian chờ rơi vào nhớ chung với GPU thì bỏ phần đọc ngược có bộ đệm, chỉ giữ phần thu hồi theo khung.

---

## 6. Nhạc trưởng: tự đo đối chứng trong lúc chơi

### 6.1 Vì sao cần

Quy trình hiện nay: người dựng bản mới, vào đúng chỗ, đợi máy nguội, đo A rồi B, lặp lại, rồi đổi mặc định cho mọi máy. Cách đó đúng nhưng chậm, và kết quả chỉ đúng với một game trên một máy. Một công tắc lãi trên Vivo có thể lỗ trên máy khác.

### 6.2 Cách chạy

- Mỗi lần chỉ thử **một** công tắc, theo thứ tự A B B A, mỗi đoạn 32 khung, bỏ 4 khung đầu sau mỗi lần đổi.
- Thứ tự đó khử phần trôi đều của cảnh và nhiệt độ.
- Chỉ **giữ** khi khung ngắn đi ít nhất 1% và đủ chắc (t từ 3,5 trở lên, sau ít nhất 10 vòng).
- Đoạn nào chậm hơn 15% thì tắt ngay.
- Chỉ những công tắc **không đổi hình** mới được đưa cho nhạc trưởng. Công tắc cần so hình vẫn do người quyết.

### 6.3 Đã kiểm tới đâu

Trên khung giả lập có nhiễu 10%, cảnh trôi và khung giật, mỗi dòng 1.500 lần [mây]:

| Công tắc thật ra là | Được giữ lại | Mất bao lâu ở 25 FPS |
|---|---|---|
| Không đổi gì | 0,9% | 100 giây |
| Nhanh hơn 1% | 12% | 124 giây |
| Nhanh hơn 3% | 92% | 73 giây |
| Nhanh hơn 5% | 98% | 52 giây |
| Chậm hơn 2% | 0% | 50 giây |
| Chậm hơn 30% | 0% | 3 giây |

Đặt vào mô hình CPU và GPU chờ nhau, với sáu công tắc, 60 lần chơi [mô hình]:

| Công tắc | Được giữ |
|---|---|
| Thêm một khung đệm | 100% |
| Nới rào chắn | 100% |
| Luồng chờ nhường nhân | 43% |
| Ảnh nén | 20% |
| Công tắc vô dụng | 0% |
| Quay chờ lâu hơn (có hại) | 0% |

**Đọc cho đúng:** nó bắt được đòn lớn và không giữ bậy, nhưng **bỏ sót các đòn nhỏ dưới 3%**. Dò xong sáu công tắc mất khoảng 8 phút chơi. Vì vậy kết quả phải được nhớ lại cho lần sau theo từng game và từng máy, và chỉ thử lại khi cảnh hoặc nhiệt độ đổi hẳn. "Ảnh nén" cũng không bật tắt giữa chừng được trên máy thật, vì nó gắn với lúc tạo ảnh. Trong bảng này nó chỉ đại diện cho một đòn nhỏ phía GPU.

Nhiễu giả lập do tôi chọn. Cần đo nhiễu khung thật trên máy trước khi chốt các con số 32 khung và 3,5.

---

## 7. Nhịp trình: phần mắt thấy là "mượt"

FPS trung bình không đổi mà khung vẫn có thể giật, vì ảnh lên màn hình lúc 30 ms, lúc 50 ms. Bộ giãn nhịp giữ ảnh vẽ sớm lại một chút để hai ảnh cách nhau đều hơn.

Kết quả [mây]: độ lệch giữa hai ảnh từ 3,96 xuống 2,57 ms, **FPS giữ nguyên**, ảnh bị giữ trung bình 4,7 ms. Không bao giờ đưa lên ảnh chưa vẽ xong. Cái giá là điều khiển trễ thêm 4,7 ms.

Chưa tính nhịp quét của màn hình. Trên màn 120 Hz, khoảng cách phải là bội của 8,3 ms, nên bước sau là khoá vào nhịp đó qua `Choreographer`.

---

## 8. Đã có trong kho

| Tệp | Là gì | Kiểm bằng |
|---|---|---|
| `core/nhip.h`, `core/nhip.c` | Sổ khung, nhạc trưởng, nhịp trình | 9 phép kiểm, chạy cả bản có bộ dò lỗi bộ nhớ. Sổ: 19 triệu lần đọc trong lúc ghi, 0 lần lẫn khung |
| `tools/duonggang.py` | Đường găng CPU và GPU | Bớt 2% từng phần rồi so với phần nó báo, lệch khoảng 0,1 điểm |
| `tools/bandocho.py` | Luồng chờ dữ liệu từ đâu | 122.959 lệnh đối chiếu với Capstone, 0 địa chỉ sai |
| `sim/khung.py` | Mô hình khung hình | Khớp 5 số đo, đoán đúng số thứ 6 |

Chưa có: bản chạy trên ARM64 (đồng hồ, nhớ chung thật giữa game và Prism), và phần gắn vào app.

---

## 9. Lộ trình

| Nấc | Làm gì | Qua cổng khi | Dừng khi |
|---|---|---|---|
| **N0** | Đường găng từ bản ghi có sẵn. Chung với P0 của 4.6.2 | Có bảng ms mỗi khung cho từng mối nối | Các mối nối cộng lại dưới 10% đường găng: 5.0 không đáng làm, quay về gọt Forge |
| **N1** | Gắn sổ khung vào Prism và Forge, chỉ ghi | Khớp với Perfetto trong 5%. Tốn dưới 0,1% CPU | Tốn hơn 0,5% |
| **N2** | Nhạc trưởng chạy ở chế độ chỉ xem, ghi lại quyết định mà không áp dụng | Cùng chỗ, ba lần chơi, cùng kết luận với đo tay | Kết luận trái nhau quá một phần ba số lần |
| **N3** | Cho nhạc trưởng giữ công tắc không đổi hình: khung đệm, nhường nhân, gộp nộp | FPS trung vị tăng từ 5%, hình đúng, không treo | Dưới 2% sau khi đã sửa một vòng |
| **N4** | Bản đồ nhớ: vai trò, thu hồi theo khung, đọc ngược có bộ đệm nếu mục 5 cho phép | Bớt được thời gian chờ nhớ đo bằng `bandocho.py` | Theo mục 5 |
| **N5** | Đồ thị khung trong Prism: nới rào chắn giữa các lần nộp | GPU trống giữa hai việc giảm một nửa. Bộ thử VKD3D không thêm lỗi | Có sai hình không giải thích được |
| **N6** | Nhịp trình khoá vào màn hình | Lệch giữa hai ảnh giảm từ 25%, FPS không giảm | |
| **N7** | Xét lại mức B (VKD3D mã ARM gốc) | Chỉ khi đường găng cho thấy d3d12core từ 5% trở lên | |

N0 dùng lại nguyên bản ghi của Claude Code, nên **không tốn lượt chơi nào**. Đó cũng là nấc cho biết 5.0 có đáng làm hay không.

---

## 10. Trông đợi bao nhiêu

| Mốc | FPS lúc mát | Độ chắc |
|---|---|---|
| Nay | 25,4 | [đo] |
| Tới N3, chỉ khung đệm và các đòn CPU nhỏ | 27 đến 28 | [mô hình] |
| Tới N5, thêm GPU | 28 đến 30 | [mô hình] |
| Hết sạch chờ, chỉ còn việc thật của luồng chính | khoảng 35 | trần lý thuyết, **không đạt được trong thực tế** [ước] |

Lúc nóng thì thấp hơn khoảng 5 đến 8%.

---

## 11. Rủi ro

| Rủi ro | Xử lý |
|---|---|
| Khung đệm làm điều khiển trễ | Lựa chọn của người chơi, tắt mặc định |
| Game dùng waitable làm thứ duy nhất bảo vệ vùng nhớ | So hình từng game trước khi bật |
| Nhạc trưởng đổi công tắc gây giật | Chỉ nhận công tắc đổi được trong một khung. Thử tối đa một lần mỗi cảnh |
| Trang nhớ chung bị game ghi bậy | Sổ chỉ dùng để chọn tốc độ. Đọc ra số vô lý thì bỏ khung đó |
| Hai bên cùng sửa Prism | 5.0 nằm ở kho riêng cho tới N1, gắn vào sau khi 4.6.2 chốt |

---

## 12. Trùng tên với bản 5.0 cũ

Trong kho VigilPC đã có `PLAN-v5.0-VigilPC-Game-Engine.md`, nói về xử lý ảnh sau khi vẽ (làm nét, phóng ảnh, chèn khung, ánh sáng). Bản đó khác hẳn bản này. Tôi chưa sửa gì bên đó. Hai bản ghép được với nhau: chèn khung cần khung gốc đều, mà đó là việc của nhịp trình ở đây.

## 13. Chưa biết

1. Người đánh thức luồng chính là ai (N0).
2. Nhiễu khung thật trên máy lớn cỡ nào.
3. Ghi sổ từ trong mã đã dịch tốn bao nhiêu. Ước dưới 100 nano giây mỗi mốc, chưa đo.
4. Đồng hồ của GPU Mali quy về `CNTVCT_EL0` chính xác tới đâu.
5. Game khác Elden Ring có cùng kiểu chờ nhau không.
