# Chương 1: CPU và bộ nhớ

Chương này gồm mọi việc để chạy đúng và nhanh mã x86, và để bộ nhớ của máy Android cư xử như bộ nhớ của Windows. Có 32 việc CPU và 12 việc MEM.

- **Thứ tự làm:** chạy lõi trên máy thật và dựng công cụ dò lỗi (CPU-01, CPU-02, CPU-29, CPU-30). Rồi nền bộ nhớ và vùng mã (MEM-01 tới MEM-03, CPU-15). Rồi đủ lệnh (CPU-06 tới CPU-14). Rồi hết khựng (CPU-18, CPU-19). Cuối cùng mới gọt cho nhanh (CPU-21 tới CPU-25, CPU-28), và 32 bit ở M7.
- **Rủi ro 1, thứ tự ghi nhớ:** qemu chạy trên máy x86 không cho thấy việc ARM đảo thứ tự đọc ghi. Lỗi loại này chỉ hiện trên điện thoại, hiếm và khó lặp lại.
- **Rủi ro 2, vùng địa chỉ:** máy có thể chỉ có 39 bit địa chỉ, trang 16 KB, và vùng thấp đã bị Android chiếm. Engine cho địa chỉ khách trùng địa chỉ máy, nên không né được bằng một phép cộng rẻ tiền.
- **Rủi ro 3, vùng mã:** hiện mỗi lần đổi quyền một trang có mã là quên toàn bộ mã đã dịch mà không trả lại bộ nhớ. Game có JIT, bộ giải nén hay nhiều DLL sẽ vừa khựng vừa phình bộ nhớ.
- **Số đang có, đo qua qemu, không phải trên điện thoại:** 1,59 lệnh ARM cho mỗi lệnh x86 trên tám vòng lặp nóng khi chưa giữ thứ tự ghi nhớ. Tính cả lối phụ, hằng số và bản sao lệnh thì 37,7 byte ARM cho mỗi lệnh x86.
- Chữ "dịch" nghĩa là đổi mã x86 thành mã ARM64. "Khối" là đơn vị dịch, "khách" là chương trình Windows, "máy" là điện thoại.

## Những chỗ sai hoặc hổng đã thấy khi đọc mã

Các dòng dưới đây đọc hoặc thử được trong mã hiện tại, ghi kèm việc sẽ sửa.

| Chỗ | Thấy gì | Việc |
|---|---|---|
| `decode.c` | `8F` với trường reg khác 0 vẫn thành POP, nên lệnh XOP bị hiểu nhầm. Lệnh dài hơn 15 byte vẫn được nhận. LOCK trên thanh ghi hay trên MOV vẫn được nhận | CPU-06 |
| `decode.c` | `F4` ở bất kỳ đâu cũng là cửa API, kể cả khi đó là HLT thật của chương trình | CPU-06 |
| `interp.c` `bad_insn` | Lệnh lạ và UD2 gọi `die()`, engine tắt luôn thay vì ném ngoại lệ Windows | CPU-06 |
| `jit.c` `atomic_at` | `CASAL` so sánh hụt thì không ghi gì, nên có thể không còn là rào đầy đủ như `LOCK CMPXCHG` của x86 | CPU-02 |
| `jit.c` `Ea.stk` | Mọi địa chỉ qua RSP đều bỏ rào, trong khi biến trên ngăn xếp vẫn có thể được luồng khác đọc | CPU-02, CPU-04 |
| `jit.c` `wait_link` | Vá cả lệnh nhảy có điều kiện trong mã đang chạy. Tài liệu Arm chỉ bảo đảm việc này cho vài lệnh như B, BL, NOP | CPU-01 |
| `jit.c` `adc` | `ADC [mem]` đổi cờ trước khi ghi. Nếu lượt ghi vấp trang canh rồi chạy lại thì CF đã khác | CPU-17 |
| `jit.c` phép số thực | NaN do phép tính sinh ra mang dấu dương của ARM, x86 cho dấu âm. Bài thử hiện bỏ qua khác biệt này | CPU-13 |
| `run.c` `code_changed` | Bỏ qua địa chỉ và độ dài, lần nào cũng xoá hết | CPU-15 |
| `nt_core.c` `vm_free` | Trên máy trang 16 KB, trả lại một mẩu 4 KB rồi cấp lại thì còn dữ liệu cũ, không phải toàn 0 | MEM-01 |
| `pe.c` `map_image` | Cả module để đọc ghi được. Chương trình ghi vào vùng chỉ đọc sẽ không bị báo lỗi | MEM-02 |
| `nt_core.c` `vm_alloc` | Nhận cờ MEM_WRITE_WATCH và MEM_TOP_DOWN mà không làm gì, cũng không báo lỗi | MEM-04, MEM-09 |

## CPU: chạy đúng trên máy thật

### CPU-01 · Chạy lõi CPU trên máy ARM64 thật
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-01
- **Vì sao:** tới nay mọi thứ chỉ qua qemu. Bộ đệm lệnh, việc vá mã đang chạy và khác biệt giữa nhân lớn với nhân nhỏ chỉ lộ ra trên chip thật.
- **Làm:**
  - Dịch `jit_diff` bằng NDK, chạy trên từng nhân một bằng `sched_setaffinity`, rồi chạy lại khi luồng bị chuyển nhân liên tục.
  - Tệp mới `hostcpu.c`: đọc HWCAP, HWCAP2, rồi thử thật từng lệnh trên từng nhân với bẫy SIGILL. Chỉ bật tính năng nào mọi nhân đều chạy được, vì đã có chip khai LSE mà chỉ cụm nhân nhỏ có.
  - Dọn bộ đệm theo cỡ dòng nhỏ nhất trong mọi nhân. Đọc `CTR_EL0` ở từng nhân thay vì tin giá trị đọc lần đầu của `__builtin___clear_cache`.
  - Đồng bộ nhân sau khi ghi đè mã đã từng chạy: `membarrier` loại SYNC_CORE. Nếu nhân hệ điều hành từ chối thì gửi tín hiệu cho mọi luồng để mỗi luồng chạy ISB.
  - Trong mã có thể đang chạy, chỉ vá lệnh `B`. Lệnh nhảy có điều kiện luôn trỏ tới một `B` ở lối phụ, và `B` đó mới được vá.
  - Thử ba cách xin vùng mã: vừa ghi vừa chạy, hai ánh xạ của một memfd, và ghi rồi đổi quyền. Ghi lại cách nào máy nào cho.
  - Bảng lỗi chip `errata[]` theo MIDR, mỗi dòng có đường tránh và công tắc. Không theo tên điện thoại.
- **Đạt khi:** `jit_diff` 0 sai trên từng cụm nhân của ít nhất ba dòng chip khác hãng, và 1 giờ vừa dịch vừa vá bằng 8 luồng không lỗi.
- **Lùi:** tính năng nào thử hỏng thì tắt riêng và dùng đường cũ. Không xin được vùng mã thì chạy thông dịch và báo rõ cho người dùng.

### CPU-02 · Phép thử thứ tự ghi nhớ trên phần cứng
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: CPU-01
- **Vì sao:** mọi game nhiều luồng dựa vào thứ tự ghi nhớ chặt của x86. qemu trên máy x86 không bao giờ cho thấy lỗi này.
- **Làm:**
  - `tests/thutu.c` sinh mã x86 cho các dạng chuẩn: MP, LB, SB có MFENCE, 2+2W, IRIW, S, R, MP qua con trỏ, MP với MOVDQU, cờ nằm trên ngăn xếp luồng khác, và SB mà rào là một `LOCK CMPXCHG` so sánh hụt.
  - Mỗi dạng chạy hàng triệu vòng, đổi khoảng cách địa chỉ (cùng dòng, khác dòng, khác trang), đổi cặp nhân (lớn với lớn, lớn với nhỏ).
  - Kèm bản đối chứng cố ý bỏ rào. Bản này phải thấy đảo thứ tự, nếu không thì bài thử quá yếu để kết luận.
  - Sửa `atomic_at`: sau CASAL hụt, thêm `DMB ISH` ở nhánh hụt. Bỏ ngoại lệ RSP cho tới khi CPU-04 chứng minh được chỗ nào an toàn.
- **Đạt khi:** không kết quả nào x86 cấm xuất hiện, và bản đối chứng có thấy ít nhất hai dạng bị đảo.

### CPU-03 · Giữ thứ tự bằng LDAPR và STLR, chọn theo máy
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: CPU-02
- **Vì sao:** hiện mỗi lần đọc kèm một `DMB ISHLD`, mỗi lần ghi kèm một `DMB ISHST`. Lệnh đọc và ghi có thứ tự sẵn thường nhẹ hơn rào, nhưng điều này phải đo trên từng nhân.
- **Làm:**
  - Bốn kiểu phát lệnh trong `ld`, `st`, `vld`, `vst`: rào như nay; `LDAPR` và `STLR` với địa chỉ gộp vào một thanh ghi; `LDAPUR` và `STLUR` khi có LRCPC2; các dạng cho NEON và cặp thanh ghi khi có LRCPC3.
  - Lệch hàng: các lệnh này báo lỗi khi chạm qua ranh giới. Có LSE2 thì chỉ lỗi khi vắt qua mốc 16 byte. Bắt SIGBUS, giải mã lệnh, vá chỗ đó thành nhảy tới bản dùng rào, rồi chạy tiếp. Không tốn NOP chờ sẵn trên đường chính.
  - Chỗ đã vá ghi vào bảng theo rip để lần dịch sau chọn đúng ngay, và để CPU-19 cất được. Đọc NEON khi chưa có LRCPC3 thì giữ rào. Hai lượt đọc cách nhau chỉ phép tính vẫn cần rào ở giữa.
  - Lúc mở máy chạy bài đo 20 mili giây cho từng kiểu rồi chọn. Có công tắc để ép kiểu.
- **Đạt khi:** CPU-02 đạt ở cả bốn kiểu. Trên máy thật, kiểu được chọn không chậm hơn kiểu rào ở bất kỳ vòng nào của `jit_diff bench`.
- **Lùi:** về kiểu rào. Kiểu này luôn đúng.

### CPU-04 · Bỏ rào cho dữ liệu riêng của luồng
Mốc: M6 | Cỡ: M | Mức: nên | Cần trước: CPU-03, CPU-21
- **Vì sao:** phần lớn lượt đọc ghi quanh RSP và RBP là biến riêng, rào ở đó là phí. Nhưng bỏ bừa thì sai với biến ngăn xếp mà luồng khác nhìn thấy.
- **Làm:**
  - Phân tích trong từng hàm (ranh giới lấy từ `.pdata`): ô ngăn xếp nào không bị LEA lấy địa chỉ và không truyền ra ngoài thì là riêng, được bỏ rào.
  - PUSH và POP giữ thanh ghi, địa chỉ trả về, vùng 32 byte dành sẵn cho tham số: riêng nếu hàm không lấy địa chỉ chúng.
  - Dữ liệu qua GS (TEB) và ô TLS: riêng. Mã trong module có bảng volatile metadata của MSVC: chỉ giữ thứ tự ở những lệnh bảng đó đánh dấu, có công tắc. Gộp rào: hai lượt ghi vào ô riêng nằm giữa hai lượt ghi chung không cần rào riêng.
- **Đạt khi:** CPU-02 đạt, kể cả dạng cờ trên ngăn xếp. Số rào chạy thật trong bộ thử game giảm từ 20% trở lên, đếm bằng CPU-29.
- **Lùi:** tắt phân tích, coi mọi ô ngăn xếp là chung.

### CPU-05 · Lệnh nguyên tử lệch hàng, khoá vắt dòng, và 16 byte
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: CPU-02
- **Vì sao:** `odd_lock` chỉ loại trừ các lệnh lệch hàng với nhau. Một lệnh LOCK thẳng hàng của luồng khác vẫn chen vào giữa được. CMPXCHG16B có trong nhiều danh sách không khoá của game mà nay phải gọi về C.
- **Làm:**
  - Lệch nhưng nằm trong một ô 8 hoặc 16 byte: vòng CASAL hoặc CASPAL trên ô bao ngoài. Cách này nguyên tử thật với mọi lệnh khác. Có LSE2 thì dùng thẳng lệnh LSE khi không vắt mốc 16 byte.
  - Vắt mốc 16 byte: dừng thế giới ngắn. Bật `poll` của mọi luồng, chờ chúng tới điểm dừng hoặc đang ở trong API, làm phép tính, rồi thả. Đếm và báo ra log vì rất đắt.
  - CMPXCHG16B và CMPXCHG8B dịch thẳng bằng CASPAL. Máy không LSE thì dùng LDAXP và STLXP.
  - Địa chỉ nằm trong bộ nhớ không đệm của GPU: lệnh độc quyền có thể không chạy, xem MEM-10.
- **Đạt khi:** bài mới trong `threads.c`: 8 luồng, 10 triệu lần LOCK XADD vào cùng ô lệch 1 tới 15 byte, xen với luồng thẳng hàng, tổng đúng. Danh sách không khoá dùng CMPXCHG16B chạy 10 phút không hỏng.

### CPU-06 · Bộ giải mã chặt, mã sai thành ngoại lệ Windows
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: không
- **Vì sao:** chương trình dùng UD2 để tự báo hỏng, INT 29h để tắt nhanh, và nhiều lớp bảo vệ cố ý chạy lệnh cấm để xem ngoại lệ có đúng không. Nay engine tắt luôn.
- **Làm:**
  - `Insn` thêm trường `trap`: lệnh lạ (C000001D), lệnh đặc quyền (C0000096), LOCK sai chỗ (C000001E, cần kiểm lại trên Windows thật), điểm dừng, từng bước. `execute()` gọi `raise()` rồi `fault_entry` đọc `trap` để chọn mã. JIT kết thúc khối tại đó.
  - LOCK chỉ hợp lệ với ADD OR ADC SBB AND SUB XOR INC DEC NOT NEG XADD CMPXCHG CMPXCHG8B CMPXCHG16B BTS BTR BTC XCHG khi đích là bộ nhớ.
  - Sửa các dòng của `decode.c` trong bảng đầu chương. `66 63` đọc 2 byte. Dạng bộ nhớ của MOVMSKPS, MOVMSKPD, PMOVMSKB, PEXTRW `C5` là lệnh lạ. Dài quá 15 byte là lỗi truy cập. REX đứng trước tiền tố khác thì bị bỏ qua.
  - `F4` chỉ là cửa API khi rip nằm trong vùng `stubs`. Nơi khác là HLT, tức lệnh đặc quyền. CLI, STI, IN, OUT, RDMSR, MOV CR cũng vậy.
  - INT 29h thành C0000409 và thoát ngay, không qua bộ xử lý nào. INT 2Dh, INT 3 dài `CD 03` và INT1 `F1` theo đúng mã và đúng rip mà Windows báo.
- **Đạt khi:** `tests/giaima.c` quét mọi cặp tiền tố, bảng mã, byte mã lệnh và ModRM, so độ dài và tính hợp lệ với `objdump`, 0 khác ngoài danh sách đã ghi lý do. `seh.exe` thêm 12 ca trap đều đạt.

### CPU-07 · Các lệnh 64 bit còn lại và cờ AF
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: CPU-06
- **Vì sao:** thiếu một lệnh hiếm là game dừng. EMMS, FXSAVE64 và ENTER có trong thư viện cũ. Mã đo cấu hình máy dùng LSL và CLWB.
- **Làm:**
  - ENTER với mọi mức lồng; MOV, PUSH, POP với thanh ghi đoạn; LSL, LAR, VERR, VERW với các selector chuẩn của Windows (0x33, 0x2B, 0x53, 0x23); RETF và IRETQ về cùng chế độ; PUSHF và POPF 16 bit; SGDT, SIDT, SMSW trả giá trị giống Windows cho phép đọc.
  - EMMS, CLWB, CLFLUSHOPT, CLDEMOTE, PTWRITE, RDPID, RDFSBASE và nhóm của nó. SYSCALL dừng ở một hàm chung, phần tra số hiệu do chương 2 lo.
  - AF: thêm hai trường `af_a`, `af_b` lưu toán hạng của lệnh cộng trừ cuối cùng. Trong JIT coi AF là cờ thứ sáu để phân tích cờ sống. Chỉ LAHF, PUSHF, trạng thái khi có ngoại lệ, và nhóm DAA của 32 bit mới đọc, nên gần như không tốn gì. TF: POPF bật TF thì khối kế chỉ dài một lệnh rồi ném 80000004.
- **Đạt khi:** `cpu_diff` so cả AF với CPU thật và thêm các lệnh trên, 0 sai. Quét tĩnh bằng `tools/quetlenh.py` trên thư mục game không còn lệnh 64 bit nào thiếu mà không có tên trong bảng cuối chương.

## CPU: lệnh mở rộng và số thực

### CPU-08 · Khung AVX: giải mã VEX và nửa trên 128 bit
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: CPU-06
- **Vì sao:** nhiều game đời mới đòi AVX mới chịu chạy. ARM chỉ có 32 thanh ghi 128 bit và engine đã dùng 16 cái cho XMM, nên nửa trên cần chỗ riêng.
- **Làm:**
  - `Cpu` thêm `V128 xh[16]` đặt sau các trường mà JIT đang dựa vào. `Insn` thêm toán hạng thứ ba `v`, thứ tư `is4`, bit `L` và `W`. Bảng `rows` thêm cột VEX: có cho phép 256 bit không, có cấm `vvvv` khác 1111 không.
  - Trong khối, nửa trên nằm tạm ở v8 tới v15, cấp theo kiểu dùng gần nhất, có bit bẩn, cất về `xh` ở cửa ra khối và trước khi gọi C. `enter` phải cất d8 tới d15 theo luật gọi hàm của ARM.
  - Lệnh VEX 128 bit phải xoá nửa trên. Dịch mỗi khối theo một bit chế độ "mọi nửa trên đang bằng 0". Ở chế độ đó lệnh 128 bit không tốn thêm gì, và VZEROUPPER gần như miễn phí. Bit chế độ nằm trong khoá tra khối và trong giá trị so ở `indirect()`. Lệnh SSE kiểu cũ giữ nguyên nửa trên. VZEROALL, VZEROUPPER, và lối ra khối cập nhật bit chế độ.
  - Lệnh trộn hai nửa (VPERM2F128, VINSERTF128, VEXTRACTF128) làm trên cặp thanh ghi, có đường riêng cho hằng số hay gặp.
- **Đạt khi:** `jit_diff` có thêm loại ca VEX trộn với SSE cũ và VZEROUPPER, 200.000 khối, 0 sai. Mã chỉ dùng SSE không dài thêm lệnh nào so với trước.

### CPU-09 · AVX, AVX2, FMA, F16C đủ lệnh
Mốc: M3 | Cỡ: XL | Mức: bắt buộc | Cần trước: CPU-08
- **Vì sao:** khai AVX2 trong CPUID thì phải có đủ, vì thư viện như trình giải nén, vật lý và âm thanh chọn nhánh theo đúng bit đó.
- **Làm:**
  - Dạng VEX của mọi lệnh SSE đang có, ba toán hạng nên bớt được một lần chép. Phần lớn là hai lệnh NEON giống nhau cho hai nửa, sinh bằng bảng `vops` sẵn có.
  - Riêng của AVX2: VPERMD, VPERMQ, VPERMPS, VPBROADCAST các cỡ, VPSLLV, VPSRLV, VPSRAV, VPBLENDD, VMASKMOV, VPMASKMOV, VTESTPS, VPMOVMSKB 32 bit.
  - VMASKMOV: làn bị che không được gây lỗi dù nằm ở trang cấm. Dò từng làn bằng C khi địa chỉ sát cuối trang.
  - VGATHER: nạp từng làn, xoá bit che của làn đã xong, và khi vấp lỗi giữa chừng phải để lại đúng phần đã làm.
  - FMA: 132, 213, 231 về FMLA và FMLS, chọn dạng ít chép nhất. Cẩn thận dấu của số 0 ở FNMSUB và thứ tự lan NaN.
  - F16C: FCVTL và FCVTN, đổi kiểu làm tròn quanh lệnh khi hằng số khác MXCSR. Bộ thông dịch viết trước, làm chuẩn cho JIT.
- **Đạt khi:** `cpu_diff` chạy trên CPU x86 có AVX2 phủ mọi mã lệnh trong nhóm, ít nhất 2.000 ca mỗi lệnh, 0 sai. Không lệnh nào trong nhóm còn phải gọi C, trừ gather và dạng che sát trang.

### CPU-10 · BMI, ADX, AES, PCLMUL, SHA, số ngẫu nhiên, và nhóm tuỳ chọn
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: CPU-08
- **Vì sao:** mã giải nén và băm của game dùng BMI2 và AES. Có lệnh tương ứng của ARM nên lợi lớn so với nhánh dự phòng.
- **Làm:**
  - BMI1, BMI2: ANDN, BEXTR, BLSI, BLSMSK, BLSR, BZHI, MULX, RORX, SARX, SHLX, SHRX. PDEP và PEXT dùng BDEP, BEXT nếu có SVE2 BITPERM, không thì mặt nạ biết trước lúc dịch thành chuỗi dịch bit, còn lại là vòng lặp trong hàm chung.
  - ADCX, ADOX: giữ hai chuỗi nhớ riêng, CF ở NZCV và OF ở w26.
  - AESENC, AESDEC và các dạng cuối: AESE với khoá 0, AESMC, rồi XOR khoá. AESIMC, AESKEYGENASSIST. PCLMULQDQ bằng PMULL và PMULL2, chú ý khi hai toán hạng là cùng thanh ghi. SHA1 và SHA256 bằng lệnh mật mã của ARM, cần đổi thứ tự làn. RDRAND, RDSEED lấy từ `getrandom` theo lô, luôn đặt CF.
  - Tuỳ chọn, mặc định không khai trong CPUID: VAES và VPCLMULQDQ 256 bit, GFNI, AVX-VNNI bằng USDOT và nhóm nhân cộng 16 bit của NEON.
  - Máy không có lệnh mật mã: bảng tra trong C, và CPUID vẫn có thể khai vì kết quả vẫn đúng.
- **Đạt khi:** đúng với bộ véc tơ chuẩn của NIST cho AES và SHA, `cpu_diff` 0 sai cho mọi lệnh trong nhóm.

### CPU-11 · CPUID, XGETBV, XSAVE và CONTEXT có AVX
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: CPU-09, CPU-10
- **Vì sao:** chương trình hỏi máy bằng ba đường: CPUID, `IsProcessorFeaturePresent`, và trang KUSER. Ba đường phải nói giống nhau, nếu không thì chọn nhánh sai.
- **Làm:**
  - Một bảng `features[]` duy nhất trong `cpuid.c` sinh ra cả ba đường, cùng `GetEnabledXStateFeatures`. Nay CPUID khai một chip đời Nehalem không có lá 7.
  - Công tắc mức: `sse42`, `avx`, `avx2`. Mặc định là mức cao nhất đã qua đủ phép thử. Người dùng hạ được cho game nào chạy sai.
  - Lá 4, 0xB, 0x1F theo số nhân thật. Không khai chip lai, vì vài game cũ xử lý sai chip lai.
  - XSAVE, XRSTOR, XSAVEOPT, XSAVEC với x87, SSE, AVX, đúng bố cục và đúng lá 0xD. XGETBV trả 7.
  - CONTEXT mở rộng: InitializeContext, CopyContext, LocateXStateFeature, SetXStateFeaturesMask, vùng CONTEXT_EX trong ngoại lệ, Get và SetThreadContext, và khi SEH khôi phục trạng thái.
- **Đạt khi:** EXE thử đổi YMM trong bộ xử lý ngoại lệ rồi chạy tiếp cho kết quả đúng. Chương trình in thông tin CPU của bên thứ ba thấy đúng mức đã chọn. Đổi công tắc không cần dịch lại engine.

### CPU-12 · x87 và MMX chạy trong JIT
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: CPU-07
- **Vì sao:** mọi lệnh x87 nay gọi về C, còn sin, cos, log thì tính bằng số thực 128 bit mềm. Thư viện toán của mingw dùng chúng, và game 32 bit đời cũ gần như chỉ dùng x87.
- **Làm:**
  - Đường nhanh bằng số thực kép: trong một khối theo dõi vị trí đỉnh ngăn xếp lúc dịch, giữ tối đa 8 ô trong v8 tới v15 (chung kho với CPU-08). Chỉ dùng khi điều khiển x87 đang ở độ chính xác 53 hoặc 24 bit, vốn là mặc định của Windows. Chương trình dịch bằng mingw tự đặt 64 bit lúc mở, nên rơi vào đường đúng.
  - Đường đúng 80 bit: giữ `F80` hiện có trong `interp.c`, vốn đã cộng, nhân, chia bằng số nguyên, nhưng gọi thẳng hàm chuyên cho từng phép thay vì qua `execute`. Dùng khi độ chính xác là 64 bit, hoặc khi hàm có FLD, FSTP 80 bit.
  - Lỗi hay gặp của đường nhanh: chép 8 byte số nguyên qua FILD rồi FISTP 64 bit làm mất bit. Nhận ra mẫu này và chép thẳng số nguyên.
  - FSIN, FCOS, FPTAN, FPATAN, F2XM1, FYL2X: thay `sinl` và họ của nó bằng đa thức trên số nguyên 128 bit. Rút gọn góc bằng số pi 66 bit như tài liệu Intel ghi, vì tính quá đúng cũng là khác CPU thật. FPREM, FPREM1 giữ đúng các bit thương.
  - MMX dùng chung ô với x87: dịch bằng nửa dưới của NEON, đặt lại nhãn và đỉnh ngăn xếp, EMMS xoá nhãn. Công tắc: nhanh, đúng, hoặc tự chọn theo từng hàm.
- **Đạt khi:** `cpu_diff` 0 sai ở chế độ đúng, kể cả cờ trạng thái, riêng nhóm sin, cos, log được lệch một đơn vị ở chữ số cuối. Ở chế độ nhanh, khác biệt tối đa là phần làm tròn đã ghi trong tài liệu. Bài gọi `sin` của mingw một triệu lần nhanh gấp ít nhất 5 lần hiện nay trên cùng máy.
- **Lùi:** game sai vật lý thì chuyển sang chế độ đúng cho riêng chương trình đó.

### CPU-13 · Số thực đúng kiểu x86
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: CPU-01
- **Vì sao:** dấu của NaN, cách coi số quá nhỏ là 0, và ngoại lệ số thực khác nhau giữa hai loại chip. Khác biệt nhỏ làm hỏng phát lại, mạng đồng bộ theo bước, và hiếm khi cả hình ảnh.
- **Làm:**
  - FZ và DAZ nay gộp làm một bit. Có FEAT_AFP thì tách đúng bằng FIZ, và dùng AH cho dấu NaN, luật MIN và MAX. Không có AFP thì giữ như nay và chỉ sửa ở chế độ chính xác.
  - Dùng NEP của AFP để phép một làn giữ nguyên các làn trên, bỏ được lệnh `ins` sau mỗi ADDSS. MIN, MAX còn một lệnh thay vì hai.
  - Chế độ NaN chính xác, có công tắc: sau phép tính, nếu kết quả là NaN mà đầu vào không phải thì đặt dấu âm. Bật mặc định khi có AFP.
  - RCPPS, RSQRTPS cho cùng kết quả ở bộ thông dịch và JIT, và sai số dưới mức Intel công bố.
  - Ngoại lệ số thực mở mặt nạ trong MXCSR hay điều khiển x87: ARM thường không bẫy được, nên khi có mặt nạ mở thì dịch lại với kiểm FPSR sau từng phép, rồi ném đúng mã trong nhóm C000008D tới C0000093. Mã chính xác Windows x64 báo cho từng ca cần kiểm trên Windows thật. Dùng FEAT_FlagM, FlagM2 cho cờ so sánh số thực và đảo CF nếu máy có.
- **Đạt khi:** `jit_diff` so cả dấu NaN ở chế độ chính xác, 0 sai. `seh.exe` thêm ca chia 0 số thực có mở mặt nạ, đạt.

### CPU-14 · Bộ thử lệnh phủ hết bảng mã
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: CPU-06
- **Vì sao:** thêm hàng trăm dạng lệnh mới mà không có bộ thử tự sinh thì chắc chắn sai ở đâu đó.
- **Làm:**
  - `cpu_diff` sinh ca từ chính bảng `rows`, để lệnh mới tự có bài thử. Báo cáo liệt kê lệnh nào có dưới 1.000 ca.
  - Giá trị đầu vào có chủ đích: số 0 hai dấu, NaN hai loại, vô cực, số quá nhỏ, số sát mốc tràn, độ dịch bằng và vượt cỡ, trùng thanh ghi nguồn với đích, địa chỉ sát cuối trang.
  - `jit_diff` thêm chuỗi lệnh lấy từ mã thật: `tools/laykhoi.py` cắt các khối phổ biến trong EXE thử thành ca thử.
  - Chạy trên hai hãng CPU x86. Chỗ Intel và AMD khác nhau thì ghi lại và chọn Intel.
- **Đạt khi:** mọi dòng của bảng cuối chương ghi "đã có" đều có từ 1.000 ca trở lên và 0 sai, chạy trong `make test`.

## CPU: vùng mã và sự thật của chương trình

### CPU-15 · Vùng mã: bỏ đúng chỗ, thu hồi, có trần
Mốc: M1 | Cỡ: L | Mức: bắt buộc | Cần trước: MEM-02
- **Vì sao:** `code_changed` xoá mọi thứ, còn vùng cũ thì không bao giờ trả. 256 vùng 64 MB là quá sức điện thoại. Chương trình nạp nhiều DLL dính lỗi này ngay ở M1.
- **Làm:**
  - Mỗi trang khách 4 KB có mã giữ danh sách khối chạm vào nó. `code_changed(at, bytes)` chỉ bỏ các khối đó: gỡ khỏi `hash`, trả ô `look` về `nowhere`, và gỡ nối.
  - Mỗi khối giữ danh sách chỗ nối tới nó. Khi bỏ khối, vá các `B` đó về lối phụ của chúng và đưa vào danh sách chờ, để sau này nối tới bản dịch mới. Nay khối cũ vẫn nối với nhau, nên luồng đang quay trong đó không thấy mã mới.
  - Chia vùng mã thành miếng 4 MB. Miếng bị bỏ gắn số kỷ nguyên. Mỗi luồng ghi kỷ nguyên mới nhất khi đi qua `loop()`, khi đang ở trong API thì tính là không đứng trong mã dịch. Khi mọi luồng đã qua thì miếng được dùng lại, sau `membarrier`.
  - Trần tổng theo RAM máy. Chạm trần thì bỏ miếng cũ nhất mà bộ lấy mẫu của CPU-29 không thấy chạy gần đây.
  - Giữ một dải 128 MB liền nhau từ đầu để `B` luôn với tới. Ngoài dải thì qua `st_look`. Bỏ `malloc` cho từng `Block`, gộp vào `Head` trong miếng.
- **Đạt khi:** nạp và gỡ một DLL 10.000 lần, bộ nhớ không tăng quá 8 MB. Đổi quyền một trang chỉ bỏ khối của trang đó, thấy qua `--stats`. Bài thu nhỏ `JIT_REGION` chạy 8 luồng một giờ không lỗi.

### CPU-16 · Mã tự sửa, JIT của chương trình và bộ giải nén
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: CPU-15, MEM-02
- **Vì sao:** Mono, V8, LuaJIT, thư viện móc hàm và EXE nén đều viết mã rồi chạy. x86 không bắt buộc gọi FlushInstructionCache, nên không thể chờ chương trình báo.
- **Làm:**
  - Khi dịch khối từ trang ghi được, gỡ quyền ghi ở máy. Lượt ghi đầu gây SIGSEGV, xử lý: bỏ khối của trang, trả quyền ghi, chạy lại lệnh. Hệ điều hành ghi vào trang đó, như khi ReadFile đọc mã vào, thì trả EFAULT chứ không báo tín hiệu, nên API phải mở trang trước.
  - Trang bị ghi liên tục thì chuyển kiểu: để ghi tự do, và mỗi khối ở trang đó tự so lại băm byte nguồn khi vào. Sau một thời gian yên thì quay về kiểu gỡ quyền.
  - Máy trang 16 KB: một trang máy chứa bốn trang khách, dữ liệu và mã hay nằm chung. Dùng kiểu tự so sớm hơn, theo số lần vấp.
  - Khối tự sửa chính nó: khi địa chỉ ghi nằm trong khối đang chạy thì dừng khối sau lệnh đó, dịch lại phần sau.
  - Vá đè 5 tới 14 byte đầu hàm khi luồng khác đang chạy, kiểu của thư viện móc hàm: các trang ấy thuộc module nên phải bỏ khối ngay trong bộ xử lý lỗi trước khi lượt ghi được chạy lại. Mã sinh ở vùng chỉ có quyền đọc ghi rồi đổi sang chạy được: chỉ dịch khi được phép chạy, theo CPU-17.
- **Đạt khi:** EXE thử `tusua.exe`: tự sửa trong khối, sửa từ luồng khác, viết 1 triệu hàm nhỏ vào vùng quay vòng, đều cho kết quả đúng mà không gọi Flush. Một EXE nén bằng UPX chạy được.
- **Lùi:** công tắc luôn tự so băm. Chậm nhưng đúng.

### CPU-17 · Ngoại lệ chính xác, lệnh dở dang và quyền chạy
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: CPU-06, MEM-02
- **Vì sao:** .NET, Go và vài engine game cố ý vấp lỗi rồi chạy tiếp. Khi đó mọi thanh ghi và cờ phải đúng như trước lệnh.
- **Làm:**
  - Lệnh đọc, tính, ghi: khi cờ cũ còn cần cho chính lệnh đó (ADC, SBB, RCL, INC giữ CF) thì cất NZCV vào w26 trước khi ghi, hoặc ghi trước rồi mới đặt cờ. Bảng `Slot` thêm kiểu "cờ cũ ở w26".
  - `Slot` ghi thêm giá trị đang nằm tạm của CPU-08, CPU-12 và CPU-21 để `jit_sync` dựng lại đủ trạng thái.
  - REP MOVS, STOS, CMPS, SCAS: chia theo trang, cập nhật RCX, RSI, RDI sau mỗi đoạn, nên khi vấp lỗi thanh ghi cho thấy đúng tiến độ. Đoạn dài thì dò `poll` giữa chừng. Lệnh chạm hai trang: dò trang sau trước khi ghi trang đầu.
  - Quyền chạy: `build()` hỏi bảng trang của MEM-02. Trang không có quyền chạy thì ném lỗi truy cập với tham số 8. Khối không vượt sang trang như vậy. Tiến trình 64 bit luôn bật, 32 bit theo cờ NXCOMPAT và `SetProcessDEPPolicy`.
  - MOVAPS lệch hàng: x86 báo lỗi, nay engine cho qua. Thêm công tắc kiểm chặt, mặc định tắt vì cho qua thì không hại chương trình đúng.
  - DR0 tới DR3: giữ giá trị khi đọc lại. Điểm dừng chạy làm được bằng cách cắt khối tại địa chỉ đó. Điểm dừng dữ liệu để sau.
- **Đạt khi:** `jit_diff` thêm loại ca đặt trang cấm ngẫu nhiên, so trạng thái lúc lỗi với bộ thông dịch, 100.000 ca, 0 sai. Bộ thử `runtime` của Go về con trỏ rỗng đạt.

### CPU-18 · Dịch ở luồng nền, nhiều nấc, không khựng
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: CPU-15, CPU-29
- **Vì sao:** lần đầu vào cảnh mới, mã chưa dịch nên khung bị kéo dài. Mọi luồng còn tranh nhau một khoá `mu` và một bộ biến tĩnh.
- **Làm:**
  - Gom biến tĩnh của `jit.c` (`in`, `lo`, `cold`, `lit`, `ep`...) vào `struct Trans`, mỗi luồng dịch một bản. Mỗi luồng có miếng vùng mã riêng, khoá `mu` chỉ giữ lúc đăng khối và nối.
  - Nấc 1: bộ dịch hiện nay, chạy ngay trên luồng gặp mã mới. Nấc 2: bản tối ưu của CPU-21, chạy ở luồng nền ưu tiên thấp trên nhân nhỏ hoặc nhân rảnh.
  - Chọn khối nóng bằng lấy mẫu của CPU-29, không chèn bộ đếm vào mã. Vòng lặp dài được thay bản mới tại cửa có dò dừng.
  - Dịch trước: khi nạp module, đọc `.pdata` để có danh sách hàm, luồng nền đi theo các lệnh gọi thẳng từ hàm đã chạy. Có hạn mức byte để không tốn RAM và pin.
  - `readable()` nay tốn hai lời gọi hệ thống cho mỗi trang. Thay bằng tra MEM-02, chỉ hỏi hệ điều hành khi trang không có trong bảng. Báo thời gian dịch trên từng khung vào sổ khung.
- **Đạt khi:** trên máy thật, chạy lần đầu một cảnh thử, tổng thời gian dịch trên luồng chính không quá 1 mili giây ở 99% số khung sau khi vào cảnh. Tám luồng cùng gặp mã mới không chậm hơn một luồng.
- **Lùi:** tắt nấc 2 và dịch trước, còn đúng như nay.

### CPU-19 · Kho mã dịch trên đĩa
Mốc: M5 | Cỡ: L | Mức: bắt buộc | Cần trước: CPU-16, CPU-18
- **Vì sao:** Elden Ring có hàng chục MB mã. Dịch lại từ đầu mỗi lần mở làm máy nóng và khựng ở đúng những chỗ đã đi qua.
- **Làm:**
  - Khoá: băm 256 bit của các section mã lúc vừa nạp, số bản engine, tính năng ARM đang dùng, và mọi công tắc ảnh hưởng tới mã sinh ra. Vùng mã không thuộc module (JIT của chương trình) không cất.
  - Mã không phụ thuộc chỗ nằm: địa chỉ hàm C, `look` và hằng số chung đọc qua x28. Địa chỉ khách ghi thành danh sách dời, sửa khi module nằm chỗ khác. Chỗ nối giữa khối cất dưới dạng rip tương đối.
  - Mỗi khối kèm băm byte nguồn. Lúc lấy ra so lại với bộ nhớ, vì bộ giải nén hay móc hàm có thể đã sửa trang.
  - Tệp chỉ đọc sau khi đóng, ghi tạm rồi đổi tên, có tổng kiểm từng trang 16 KB. Sai một trang thì bỏ trang đó và dịch lại. Lần chạy trước bị tắt giữa chừng khi dùng kho thì lần này kiểm toàn bộ.
  - An toàn: tệp này là mã máy sẽ được chạy, nên chỉ nằm trong thư mục riêng của app, quyền 0600, không bao giờ đọc từ thẻ nhớ, bản sao lưu hay nguồn tải về. Engine không phải hộp cát: chương trình Windows chạy với quyền của app, nên tổng kiểm chỉ chống hỏng, không chống phá.
  - Trần mỗi module 256 MB, tổng theo chỗ trống, bỏ theo lần dùng cuối. Có nút xoá.
- **Đạt khi:** lần mở thứ hai dịch lại dưới 2% số khối của lần đầu. Đảo ngẫu nhiên 1.000 byte trong tệp thì chương trình vẫn chạy đúng. Đổi bất kỳ công tắc nào cũng không lấy nhầm mã cũ.

## CPU: mã nhanh hơn

### CPU-20 · Gọi, trả về và nhảy gián tiếp
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: CPU-15
- **Vì sao:** nay RET của khách thành BR qua bảng tra, nên bộ đoán địa chỉ trả về của chip bỏ không. Mã C++ gọi hàm rất dày. Đo trên bộ dịch hiện dùng của Vigil PC, 5,6% mẫu của luồng chính nằm ở nhảy gián tiếp.
- **Làm:**
  - CALL phát `BL`, và cất cặp (rip trả về, địa chỉ ARM trả về) vào vòng 64 ô trong `Cpu`, x23 trỏ đỉnh (nay x23 là nháp trong `call_execute`, phải dời). RET lấy cặp ra, so rip, đúng thì `RET` của ARM, sai thì tra bảng và chỉnh lại vòng. Dùng vòng thay vì ngăn xếp máy để longjmp, fiber và unwind không làm tràn. Vòng bị xoá khi luồng đi qua điểm dừng sau một lần bỏ miếng mã, để không trả về mã đã thu hồi.
  - Khối đi tiếp sau CALL: cửa trả về nằm ngay sau `BL`, giữ nguyên hằng số địa chỉ đã biết.
  - Nhảy gián tiếp tại một chỗ mà gần như luôn tới một đích: nấc 2 chèn một phép so với đích đó rồi nhảy thẳng.
  - Gọi qua bảng nhập `call [IAT]` và mẩu `jmp [IAT]`: đọc ô, so với đích lúc dịch, đúng thì nhảy thẳng. Vẫn đọc lại ô mỗi lần nên móc hàm vẫn có tác dụng.
  - Bảng `look` nay 131.072 ô dùng chung, trỏ thẳng. Đo tỷ lệ trượt, nếu trên 2% thì đổi sang hai đường.
- **Đạt khi:** `fib` và bài gọi hàm ảo nhanh hơn từ 25% trở lên trên máy thật. Bộ đếm phần cứng cho số lần đoán sai nhánh giảm. Bài longjmp, fiber, ngoại lệ C++ vẫn đạt.

### CPU-21 · Bộ dịch nấc 2: dạng trung gian và siêu khối
Mốc: M6 | Cỡ: XL | Mức: bắt buộc | Cần trước: CPU-17, CPU-18
- **Vì sao:** 71% thời gian CPU của game là mã của chính game. Muốn vượt cách dịch từng lệnh thì phải nhìn được nhiều khối một lúc.
- **Làm:**
  - `ir.c`: dạng trung gian tuyến tính kiểu gán một lần, có nút riêng cho đọc ghi khách, cờ, điểm lỗi và cửa ra. `opt.c` tối ưu, `emit.c` phát lệnh bằng bộ phát sẵn có.
  - Đơn vị dịch: siêu khối đi theo hướng nóng từ hồ sơ, tối đa vài trăm lệnh, nối qua nhánh, vòng lặp và hàm nhỏ. Vòng lặp trọn trong một siêu khối giữ giá trị trong thanh ghi suốt vòng.
  - Chèn thẳng hàm con ngắn khi biết đích: vẫn ghi địa chỉ trả về lên ngăn xếp khách, trừ khi CPU-04 chứng minh không ai đọc.
  - Cấp thanh ghi: 16 thanh ghi khách giữ chỗ cố định ở cửa vào và ra. Bên trong, giá trị chết nhường chỗ. Ô ngăn xếp riêng được nâng thành thanh ghi.
  - Bỏ đọc lặp chỉ khi luật ghi nhớ của x86 cho phép: cùng luồng, cùng địa chỉ, không có khoá hay rào ở giữa. Không đảo hai lượt đọc.
  - Mỗi điểm có thể lỗi giữ bản đồ dựng lại trạng thái khách, dùng chung `Slot` của CPU-17.
- **Đạt khi:** `jit_diff` và CPU-30 đạt với nấc 2. Trên máy thật, bộ đo CPU của TST-01 nhanh hơn nấc 1 từ 20% trở lên tính trung bình nhân, không bài nào chậm hơn 3%.
- **Lùi:** tắt nấc 2 toàn bộ hoặc theo từng hàm bằng CPU-30.

### CPU-22 · Bỏ cờ thừa, gộp hằng số và các mẫu ngắn
Mốc: M6 | Cỡ: M | Mức: nên | Cần trước: CPU-21
- **Vì sao:** trình biên dịch Windows để lại vài chục mẫu lặp đi lặp lại. Mỗi mẫu bớt một hai lệnh.
- **Làm:**
  - Cờ sống tính trên cả hàm từ `.pdata` thay vì nhìn 16 lệnh như `live_at`. Cờ không sống qua CALL và RET theo luật gọi hàm x64, có công tắc cho mã viết tay.
  - Gộp hằng số và địa chỉ: chuỗi LEA, địa chỉ module lặp lại, bảng rẽ nhánh đọc từ vùng chỉ đọc.
  - Mẫu: CMP rồi CMOV thành CCMP và CSEL, SBB r,r, phép chia cho hằng số, MOVZX sau SETCC, TEST rồi JS, hai lần so liền nhau thành CCMP, DIV 64 bit với RDX bằng 0 bỏ nhánh kiểm. Đọc ghi hai ô liền nhau thành LDP, STP khi CPU-03 cho phép về thứ tự.
  - Quy trình: `tools/mau.py` đếm mẫu trong khối nóng thật rồi xếp hạng. Không thêm mẫu nào chỉ vì thấy hay.
- **Đạt khi:** số lệnh ARM trên mỗi lệnh x86 trong khối nóng, có tính trọng số số lần chạy, giảm từ 10% trở lên so với CPU-21 khi mới xong.

### CPU-23 · Vòng chép, dò chuỗi và lệnh REP
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: CPU-17
- **Vì sao:** REP MOVS, STOS nay đi qua C kèm cất đủ trạng thái và rào toàn phần. Chép ngắn vài chục byte rất phổ biến nên phần phụ lớn hơn phần việc.
- **Làm:**
  - REP MOVSB, MOVSQ, STOSB, STOSQ trong JIT: dưới 64 byte làm bằng LDP, STP của NEON ngay tại chỗ, dài hơn thì gọi hàm chép viết bằng hợp ngữ, chỉ cất thanh ghi mà hàm đó phá. Không dùng `DC ZVA` nếu trang đích có thể là bộ nhớ GPU không đệm (MEM-10).
  - Giữ đúng nghĩa khi chồng nhau: chép tiến với đích cao hơn nguồn 1 byte là cách lặp mẫu, không phải memmove.
  - REPNE SCASB và REPE CMPSB: dò 16 byte một lần bằng NEON, không đọc quá trang.
  - Vòng lặp chép 1, 4, 8, 16 byte mà nấc 2 nhận ra thì đổi thành bản rộng hơn, có kiểm chồng nhau và kiểm trang.
  - Thứ tự: x86 cho phép các lượt ghi trong một lệnh chuỗi hiện ra lộn xộn, nên chỉ cần rào ở hai đầu.
- **Đạt khi:** `jit_diff` có ca chuỗi mọi độ dài 0 tới 300, mọi độ lệch, có chồng nhau, 0 sai. Chép 32 byte bằng REP MOVSB nhanh gấp ít nhất 5 lần nay trên máy thật.

### CPU-24 · Bố trí mã: tách phần nóng, thu nhỏ phần phụ
Mốc: M6 | Cỡ: M | Mức: nên | Cần trước: CPU-15, CPU-21
- **Vì sao:** đo trên bộ dịch hiện dùng của Vigil PC: chip trượt bộ đệm lệnh gần 9 lần mỗi 1.000 lệnh, và gần 30% số byte trong trang nóng không phải mã. Engine mới có cùng bệnh vì lối phụ, hằng số và bản sao lệnh nằm xen giữa các khối.
- **Làm:**
  - Mỗi miếng vùng mã chia hai phần: phần nóng chứa đường chính, phần lạnh ở miếng khác chứa lối phụ, `Rec`, `Slot`. Đường chính chỉ còn hằng số thật sự được đọc.
  - `Rec` nay chép nguyên `Insn` cho mỗi lệnh gọi C. Thay bằng rip rồi giải mã lại, vì đó là đường chậm.
  - Nấc 2 xếp các siêu khối hay gọi nhau cạnh nhau theo hồ sơ. Căn 16 hoặc 32 byte chỉ ở đầu vòng lặp nóng.
- **Đạt khi:** byte trên đường chính cho mỗi lệnh x86 giảm từ 30% trở lên. Số lần trượt bộ đệm lệnh trên máy thật giảm, đo bằng `simpleperf stat`.

### CPU-25 · Chọn lệnh NEON tốt hơn
Mốc: M6 | Cỡ: M | Mức: nên | Cần trước: CPU-09, CPU-21
- **Vì sao:** game tính ma trận và xương nhân vật bằng SSE và AVX. Nhiều lệnh nay đổi thành 3 tới 6 lệnh NEON.
- **Làm:**
  - MOVMSKPS, PMOVMSKB theo sau là TEST hay so với hằng số: thay bằng UMAXV, UMINV hoặc SHRN, không cần dựng mặt nạ.
  - SHUFPS nối tiếp nhau: gộp hoán vị, chọn EXT, ZIP, UZP, TRN, INS, chỉ dùng TBL khi hết cách, và giữ bảng TBL trong thanh ghi suốt vòng lặp.
  - MULPS rồi SHUFPS cùng một làn: FMUL theo làn. MULPS rồi ADDPS không được gộp thành FMA vì đổi cách làm tròn.
  - DPPS, HADDPS, PSADBW, PMADDWD, BLENDV khi mặt nạ vừa so xong thì bỏ bước lan bit dấu. Biết các làn trên không ai đọc nữa thì bỏ lệnh giữ làn. Hai nửa AVX giống nhau thì xếp xen kẽ cho chip chạy song song.
- **Đạt khi:** vòng nhân ma trận SSE từ 1,57 xuống 1,3 lệnh ARM mỗi lệnh x86 trong `jit_diff bench`. Kết quả từng bit không đổi.

### CPU-26 · PAUSE, vòng quay chờ và đồng hồ TSC
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: CPU-01
- **Vì sao:** PAUSE nay không phát lệnh nào, nên vòng chờ quay hết tốc lực, tốn pin và cướp nhân của luồng đang làm việc. RDTSC nay đi qua C và `clock_gettime`.
- **Làm:**
  - PAUSE: phát ISB hoặc YIELD, chọn bằng phép đo lúc mở máy để được cỡ vài chục nano giây.
  - Nhận ra vòng chờ: khối ngắn quay về chính nó, chỉ đọc một ô nhớ rồi so, có PAUSE. Chờ bằng LDAXR và WFE, hoặc WFET nếu có, trên đúng ô đó. Có hạn thời gian vì ô có thể do GPU ghi.
  - Quay quá lâu mà ô không đổi: nhường nhân bằng `sched_yield`, có công tắc cho nhạc trưởng thử. Ghi thời gian quay vào sổ khung.
  - RDTSC, RDTSCP: đọc CNTVCT_EL0 rồi nhân hệ số tính sẵn thành 2,5 GHz, năm sáu lệnh ngay trong mã. Cùng nguồn với QueryPerformanceCounter và trang KUSER để ba đồng hồ không lệch nhau. Bộ đếm có thể chỉ cỡ 20 MHz, nên hai lần đọc liền nhau có thể bằng nhau. LFENCE trước RDTSC thành ISB.
- **Đạt khi:** RDTSC dưới 20 nano giây trên máy thật. Bài hai luồng chuyền tay nhau qua vòng chờ không chậm hơn bản không có việc này, và chu kỳ CPU tiêu tốn giảm từ một nửa trở lên.

### CPU-27 · Giá của lời gọi API và gọi ngược
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: CPU-20
- **Vì sao:** mỗi lời gọi API cất và nạp lại cả 32 thanh ghi. `qsort` trong bài `cpu` chiếm 1,285 trên 1,699 giây qua qemu vì mỗi lần so sánh là một lần gọi ngược.
- **Làm:**
  - Cửa API: khối của mẩu `F4` thành lời gọi thẳng tới hàm C, không qua `execute`. Chỉ cất những thanh ghi mà C có thể phá, và nạp lại đúng những thanh ghi đó.
  - Thêm cờ cho từng dòng của bảng `Api`: `LEAF` nghĩa là không gọi ngược, không ngủ, không ném ngoại lệ. Hàm `LEAF` không cần `in_api`. Nếu dịch nó với `-mgeneral-regs-only` thì C không đụng XMM nên không phải cất XMM nào.
  - Phát thẳng trong mã cho nhóm nóng nhất, theo hồ sơ thật: GetLastError, SetLastError, GetCurrentThreadId, TlsGetValue, FlsGetValue, QueryPerformanceCounter, Enter, Leave và TryEnterCriticalSection khi không tranh chấp, SRWLock khi không tranh chấp.
  - Gọi ngược: `guest_call` cất ít hơn, bỏ `sigsetjmp` ở lần gọi ngắn bằng cách ghi khung để unwind tự tìm.
  - qsort, bsearch và các hàm gọi ngược dày viết thành mẩu mã x86 của riêng engine, nằm trong trang cửa API. Khi đó mỗi lần so sánh là khách gọi khách, không rời mã dịch.
- **Đạt khi:** một lời gọi `LEAF` rỗng dưới 15 nano giây, `qsort` nhanh gấp 5 lần nay, cùng máy thật. `threads.exe` và `seh.exe` vẫn đạt.

### CPU-28 · Thay hàm nóng của chương trình bằng hàm viết sẵn
Mốc: M6 | Cỡ: L | Mức: nên | Cần trước: CPU-14, CPU-27, CPU-30
- **Vì sao:** game nối tĩnh thư viện C nên memcpy, memset, strlen, sinf, powf của nó là mã x86, engine không thay được bằng bảng nhập.
- **Làm:**
  - Nhận ra hàm bằng băm byte từ `.pdata` sau khi che phần phụ thuộc địa chỉ. `thunks.txt` ghi băm, tên, quy ước gọi. Danh sách do `tools/bamham.py` sinh từ các EXE thử mà ta tự biên dịch với từng bản CRT. Chỉ cất băm, không cất mã của ai.
  - Chỉ đổi mã đã dịch, không đụng byte của chương trình, nên phần tự kiểm của chương trình vẫn thấy mã gốc.
  - Hàm thay phải cùng kết quả từng bit. memcpy, memset, strlen làm được ngay. Hàm toán chỉ thay khi có bản cho cùng bit trên toàn miền thử, nếu không thì để JIT dịch.
  - Chế độ kiểm: chạy cả hai bản, so kết quả và vùng nhớ đã ghi, lệch thì tắt băm đó và ghi log. Hàm chép không đọc quá cuối vùng, vì có thể chạm trang canh.
- **Đạt khi:** 10 triệu lần gọi ở chế độ kiểm trong bộ thử không lệch lần nào. Công tắc tắt riêng từng tên hàm.

### CPU-29 · Bộ lấy mẫu và bản đồ mã cho công cụ đo
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: CPU-01
- **Vì sao:** không biết khối nào nóng thì mọi việc tối ưu là đoán. Công cụ của Android không hiểu mã sinh lúc chạy.
- **Làm:**
  - Mỗi luồng một `timer_create` theo thời gian CPU, 500 lần mỗi giây khi bật. Bộ xử lý tín hiệu ghi pc và rip khách vào vòng đệm riêng của luồng, dùng bảng `region`, `Head`, `Slot` sẵn có.
  - Xuất ba dạng: `perf-PID.map`, jitdump, và bảng riêng gồm rip, module, tên hàm khách, số mẫu, byte x86 và ARM. `simpleperf` đọc được hai dạng đầu tới đâu thì chưa kiểm, nên luôn có dạng thứ ba.
  - `tools/khoinong.py`: ghép mẫu với bảng, in khối nóng, kèm mã x86 và ARM cạnh nhau.
  - Đếm sự kiện: số khối, khối bị bỏ và lý do, lần gọi về `execute` theo tên lệnh, trượt `look`, vấp trang mã, lệch hàng. In qua `--stats` và đưa vào sổ khung.
- **Đạt khi:** tổng mẫu khớp thời gian CPU của luồng trong 3%. Bật lấy mẫu làm chậm dưới 1%. Tắt thì không tốn gì.

### CPU-30 · Chạy đối chiếu trong chương trình thật và dò khối sai
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: không
- **Vì sao:** ca ngẫu nhiên không bắt hết lỗi. Khi một game sai hình, cần chỉ ra đúng khối nào dịch sai.
- **Làm:**
  - `--doi-chieu=N`: cứ N khối thì chụp trạng thái, cho bộ thông dịch chạy các lệnh của khối và ghi nhật ký giá trị cũ của ô nhớ, hoàn lại, rồi cho mã dịch chạy và so thanh ghi, cờ sống, ô nhớ đã ghi.
  - Bỏ qua khối có lệnh nguyên tử, API, RDTSC, hoặc ô nhớ bị luồng khác đổi giữa chừng. Đếm số khối bị bỏ qua.
  - `--jit-khoang=a-b`: chỉ dịch những khối có băm rip nằm trong khoảng, còn lại chạy thông dịch hoặc nấc 1. `tools/dokhoi.py` chia đôi khoảng tới khi còn một khối, theo mã thoát, băm ảnh hoặc câu trả lời của người thử. Dò theo công tắc: cùng cách chia đôi nhưng trên danh sách công tắc và danh sách lệnh.
  - Ghi vết: `--vet` cất rip và băm thanh ghi mỗi khối, để so hai lần chạy một luồng. Muốn lặp lại được thì đồng hồ, số ngẫu nhiên và địa chỉ cấp phát đi theo hạt giống cố định.
- **Đạt khi:** cố ý chèn một lỗi vào bộ dịch, công cụ tìm ra đúng khối trong dưới 40 lần chạy. Cả bộ EXE thử chạy ở `--doi-chieu=1`, 0 khác.

## CPU: chế độ 32 bit

### CPU-31 · Giải mã và dịch mã 32 bit
Mốc: M7 | Cỡ: XL | Mức: bắt buộc | Cần trước: CPU-07, CPU-12, CPU-14
- **Vì sao:** rất nhiều game đời cũ, bộ cài và trình khởi chạy là 32 bit.
- **Làm:**
  - `decode()` nhận tham số chế độ. Khác biệt: `40` tới `4F` là INC, DEC; `62` là BOUND; `C4`, `C5` là LES, LDS khi ModRM là bộ nhớ, còn không là VEX; nhóm DAA, DAS, AAA, AAS, AAM, AAD; PUSHA, POPA; INTO; PUSH, POP đoạn; JMP, CALL FAR; không có địa chỉ theo RIP; địa chỉ 16 bit qua tiền tố 67.
  - JIT: 8 thanh ghi khách giữ chỗ cũ, luôn giữ bất biến "nửa cao bằng 0". Tính địa chỉ bằng phép cộng 32 bit để quấn vòng đúng, rồi dùng thanh ghi 64 bit. 8 thanh ghi còn trống dùng cho x87 và nấc 2.
  - x87 dày đặc: giữ đỉnh ngăn xếp qua ranh giới khối bằng cách đưa giá trị đỉnh vào khoá khối. Bộ thông dịch thêm nhánh 32 bit cho PUSH, POP, CALL, RET và chuỗi. Bit chế độ nằm trong khoá khối, `look` và kho trên đĩa.
- **Đạt khi:** `cpu_diff` 32 bit trên CPU thật có từ 2 triệu lệnh, 0 sai. `jit_diff` 32 bit từ 200.000 khối, 0 sai. `crt.exe` và `cpu.exe` bản 32 bit khớp bản Linux.

### CPU-32 · Không gian 32 bit: 4 GB thấp, đoạn FS, cổng sang 64 bit
Mốc: M7 | Cỡ: L | Mức: bắt buộc | Cần trước: CPU-31, MEM-01
- **Vì sao:** con trỏ 32 bit phải nằm dưới 4 GB. TEB nằm sau FS. Vài chương trình tự nhảy sang mã 64 bit của WOW64.
- **Làm:**
  - Tiến trình 32 bit giữ sẵn dải 0x10000 tới 0x7FFEFFFF, hoặc tới gần 4 GB nếu EXE có cờ LARGEADDRESSAWARE. Mọi thứ khách nhìn thấy (ngăn xếp, TEB, heap, cửa API, view) cấp trong đó. Dữ liệu riêng của engine thì không.
  - Không lấy được dải thấp vì máy đã chiếm: dùng gốc cộng thêm trong x23, đọc ghi dạng `[x23, w, uxtw]`. Chậm hơn và cần dời con trỏ khi vào API, nên chỉ là đường lùi.
  - FS trỏ TEB32, GS trỏ TEB64. MOV FS đọc lại giá trị selector chuẩn 0x53, CS 0x23, SS 0x2B.
  - Nhảy xa sang selector 0x33 đổi chế độ khối thành 64 bit và quay lại qua 0x23. Có công tắc. Việc này phục vụ chương trình bình thường, không nhằm qua mặt lớp bảo vệ nào. Bộ nhớ GPU ánh xạ phải rơi vào dưới 4 GB: dùng phần mở rộng Vulkan cho chọn địa chỉ, xem MEM-10.
  - Gọi API kiểu stdcall và đổi cấu trúc do chương 2 và các chương khác lo. Chương này lo CPU và chỗ nằm.
- **Đạt khi:** EXE 32 bit cấp được 1,8 GB khi không có cờ và 3,5 GB khi có cờ. Bài nhảy qua lại 32 và 64 bit một triệu lần đúng.
- **Lùi:** máy không cho dải thấp thì báo "không chạy được chương trình 32 bit trên máy này" nếu đường gốc cộng thêm cũng hỏng.

## Bộ nhớ

### MEM-01 · Trang 16 KB và vùng địa chỉ thấp
Mốc: M1 | Cỡ: L | Mức: bắt buộc | Cần trước: AND-01
- **Vì sao:** Windows làm việc theo trang 4 KB, còn điện thoại mới có thể dùng trang 16 KB. EXE thường muốn nằm ở 0x140000000, trang KUSER ở 0x7FFE0000. Tiến trình app Android thường đã có ART nằm trong vùng thấp.
- **Làm:**
  - Engine chạy trong tiến trình con sạch, mở bằng `exec` tệp trong thư mục thư viện của app, nên không có ART. Việc đầu tiên trong `main`, trước khi tạo luồng và nạp driver, là giữ các dải 0x10000 tới 0x7FFFFFFF và 0x140000000 tới 0x200000000 bằng PROT_NONE.
  - Dò số bit địa chỉ bằng cách thử `mmap` từ cao xuống thấp. Không suy ra từ cỡ trang hay tên máy. Ghi vào log.
  - Trang máy lớn hơn 4 KB: mỗi trang máy có 4 hoặc nhiều trang con với quyền riêng. Mặc định lấy hợp quyền như `region_apply` nay làm.
  - Trang con là trang canh hoặc NOACCESS mà nằm chung với trang đang dùng: khoá cả trang máy, vấp lỗi thì xem trang con nào. Đúng trang con bị cấm thì ném ngoại lệ, còn lại thì bộ thông dịch chạy riêng lệnh đó, đọc ghi qua `/proc/self/mem` (chưa kiểm trên Android) hoặc mở quyền trong lúc dừng các luồng khác. Vấp quá nhiều lần thì chuyển về hợp quyền và ghi log.
  - Trả lại mẩu nhỏ hơn trang máy: ghi 0 vào phần đó lúc trả, để cấp lại vẫn thấy toàn 0.
  - Ánh xạ tệp với vị trí bội 64 KB chạy được trên cả hai cỡ trang. Kiểm lại TEB, ngăn xếp, vùng mã, và mọi con số 4096 viết cứng trong `jit.c` (`readable`, `fetch`).
- **Đạt khi:** toàn bộ `make test` đạt trên máy 4 KB và trên máy hoặc máy ảo 16 KB. Bài mới `trang.exe` thử quyền từng trang 4 KB cạnh nhau, 0 sai. EXE không có bảng dời vẫn nằm đúng ImageBase.
- **Lùi:** không giữ được dải thấp thì EXE có bảng dời vẫn chạy, EXE không có thì báo lỗi rõ.

### MEM-02 · Bảng trang của khách
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: MEM-01
- **Vì sao:** thông tin về một địa chỉ nay nằm ở ba nơi: bảng `regions`, danh sách module, và `mincore`. JIT, mã tự sửa, ghi theo dõi và VirtualQuery đều cần một câu trả lời nhanh, đúng, không khoá.
- **Làm:**
  - Bảng cây hai hay ba tầng theo số trang 4 KB, tầng lá 1 MB cấp khi cần. Mỗi trang 32 bit: trạng thái, quyền, trang canh, loại, có mã đã dịch, đang theo dõi ghi, là bộ nhớ GPU. Đọc không cần khoá, dùng được trong bộ xử lý tín hiệu.
  - Vùng giữ chỗ là một bản ghi, không cấp mảng theo số trang. Nay giữ 256 GB cần mảng 128 MB và `vm_free` đi qua từng ô.
  - Module, ngăn xếp, TEB, cửa API, trang KUSER đều đăng ký vào đây. Bỏ `mincore`.
  - Áp quyền từng section của PE sau khi dời địa chỉ và nối hàm nhập, theo đúng cờ section. Ghi vào vùng chỉ đọc phải ra lỗi truy cập.
  - Hạn số vùng nhớ của nhân, mặc định Linux 65.530, trên Android chưa kiểm. Mỗi lần đổi quyền xen kẽ tách thêm một vùng. Đếm số vùng, và khi gần hạn thì để các lỗ trống nhỏ đọc ghi được, chỉ nhớ quyền thật trong bảng.
- **Đạt khi:** VirtualQuery đi từ 0 tới hết không gian cho danh sách liền mạch, không chồng, khớp `/proc/self/maps`. 8 luồng cấp, trả, đổi quyền ngẫu nhiên 10 triệu lần, bảng và máy vẫn khớp. Tra một địa chỉ dưới 10 nano giây.

### MEM-03 · Con trỏ có thẻ và địa chỉ dưới 47 bit
Mốc: M1 | Cỡ: S | Mức: bắt buộc | Cần trước: AND-01
- **Vì sao:** bộ cấp phát của Android có thể gắn thẻ vào byte cao nhất của con trỏ. Chương trình Windows hay nhét dữ liệu vào 16 bit cao, hoặc coi con trỏ lớn hơn 47 bit là sai, nên con trỏ có thẻ sẽ hỏng.
- **Làm:**
  - Đầu `main`: tắt gắn thẻ cho heap của tiến trình bằng `mallopt`, và khai tắt MTE trong tệp mô tả app. Kiểm lại bằng cách cấp thử và xem byte cao.
  - Mọi con trỏ đưa cho khách phải có 17 bit cao bằng 0. Bản dịch để thử có kiểm ở cửa API, sai thì in tên hàm.
  - Khách đọc qua con trỏ có bit cao khác 0: x86 báo lỗi vì địa chỉ không chuẩn, còn ARM bỏ qua byte cao nhất nên có thể không báo. Mặc định cho qua. Công tắc kiểm chặt dành cho dò lỗi. Máy có 48 bit: không để hệ điều hành chọn địa chỉ trên 47 bit, `map_low` vẫn là đường chính.
- **Đạt khi:** bộ EXE thử chạy với chế độ kiểm con trỏ bật, 0 lần báo, trên Android bản mới nhất có thiết bị thử.

### MEM-04 · Giữ chỗ hàng chục tới hàng trăm GB
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: MEM-02
- **Vì sao:** Unreal Engine, .NET và V8 giữ chỗ rất lớn rồi dùng dần. Trên máy 39 bit cả không gian chỉ có 512 GB và phải chia cho mọi thứ.
- **Làm:**
  - Chia bản đồ: dải thấp cho EXE và KUSER, dải DLL, dải cấp nhỏ, dải giữ chỗ lớn cấp từ trên xuống. Thay `next_at` đi vòng bằng cây khoảng trống, chọn chỗ vừa nhất, cho dùng lại ngay. Tôn trọng địa chỉ gợi ý, MEM_TOP_DOWN và giới hạn trong MEM_ADDRESS_REQUIREMENTS.
  - Không đủ chỗ thì trả lỗi 8 ngay và rẻ, vì nhiều bộ cấp phát thử lại với cỡ nhỏ hơn.
  - `GetSystemInfo` và `GlobalMemoryStatusEx` nay báo 128 TB. Thêm công tắc báo không gian thật của máy. Mặc định chọn sau khi thử với ba bộ cấp phát: Unreal, .NET, V8. Giữ chỗ không tính vào bộ nhớ đã dùng: PROT_NONE và MAP_NORESERVE như nay.
  - Ghi log mọi lần giữ trên 1 GB, kèm module gọi, để biết game nào cần gì.
- **Đạt khi:** trên máy 39 bit, giữ một dải 64 GB và ba dải 32 GB cùng lúc với game đã nạp. Một game Unreal Engine 4 và một game Unreal Engine 5 qua được bước khởi tạo bộ nhớ.
- **Lùi:** chương trình đòi hơn máy có thì báo "cần không gian địa chỉ lớn hơn máy này cho phép".

### MEM-05 · Trang canh và ngăn xếp lớn dần
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: MEM-02, CPU-17
- **Vì sao:** chương trình bắt lỗi tràn ngăn xếp rồi chạy tiếp, như trình chạy kịch bản và .NET. Nay cả ngăn xếp cấp sẵn và tràn là thoát tiến trình.
- **Làm:**
  - Ngăn xếp theo SizeOfStackReserve và SizeOfStackCommit, có trang canh di chuyển. Chạm trang canh thì cam kết thêm, hạ StackLimit trong TEB, đặt trang canh mới.
  - Hết chỗ: ném C00000FD, để lại vùng đã xin qua SetThreadStackGuarantee cho bộ xử lý chạy. `_resetstkoflw` đặt lại trang canh.
  - VirtualQuery trên ngăn xếp phải cho thấy ba phần giữ chỗ, canh, đã cam kết, vì mã đo ngăn xếp dựa vào đó.
  - Hàm C của engine khi ghi vào bộ đệm khách nằm ở trang canh cũng phải kích hoạt đúng, trừ các hàm mà Windows trả lỗi 998 thay vì ném ngoại lệ.
  - Ngăn xếp của fiber theo cùng luật. Máy 16 KB: phần canh làm tròn lên một trang máy.
- **Đạt khi:** `seh.exe` thêm ca đệ quy vô hạn, bắt được, đặt lại, rồi tràn lần hai vẫn bắt được. `threads.exe` thêm 500 luồng với 1 MB giữ chỗ, RAM thật dùng dưới 64 MB.

### MEM-06 · Heap theo nghĩa Windows
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: MEM-02, MEM-03
- **Vì sao:** HeapAlloc nay là `malloc` của máy. HeapWalk chưa có, HeapLock không khoá gì, và chương trình có lỗi dùng sau khi trả vốn sống được trên Windows có thể chết ở đây.
- **Làm:**
  - `heap.c`: bộ cấp phát riêng. Cỡ nhỏ theo bậc 16 byte tới 16 KB, kho riêng từng luồng, trang lấy từ MEM-02 theo mảnh 64 KB. Cỡ lớn đi thẳng xuống vùng riêng.
  - Đầu khối 16 byte ngay trước con trỏ, con trỏ thẳng hàng 16. Khối vừa trả để yên một lúc rồi mới dùng lại, gần cách LFH làm.
  - Đủ nghĩa: HEAP_ZERO_MEMORY, HEAP_GENERATE_EXCEPTIONS, HEAP_NO_SERIALIZE, HEAP_REALLOC_IN_PLACE_ONLY, HEAP_CREATE_ENABLE_EXECUTE, cỡ tối đa của HeapCreate, HeapSummary, HeapWalk, HeapLock thật, HeapCompact, GetProcessHeaps, giá trị người dùng gắn vào khối, nhóm Rtl*Heap của ntdll, Heap32First và họ của nó.
  - `malloc` của CRT, GlobalAlloc, LocalAlloc, CoTaskMem, BSTR đều đi qua heap chính, vì có chương trình cấp bằng hàm này trả bằng hàm kia. Trả nhầm khối của heap khác: trả FALSE và ghi log, không chết. HeapDestroy bỏ cả mảnh thay vì đi từng khối. Trả RAM nhàn rỗi cho máy khi MEM-11 yêu cầu.
  - Chế độ dò lỗi: mỗi khối một trang canh phía sau, mẫu byte khi cấp và khi trả, danh sách rò rỉ lúc thoát, vết người cấp.
- **Đạt khi:** `sys.exe` thêm bộ thử heap, HeapWalk đếm đúng số khối và tổng byte. 8 luồng cấp trả hỗn hợp không chậm hơn `malloc` của máy. Bộ thử chạy ở chế độ dò lỗi không báo gì.

### MEM-07 · Section của ntdll, chỗ giữ sẵn và ánh xạ thế hệ mới
Mốc: M3 | Cỡ: L | Mức: nên | Cần trước: MEM-02, MEM-08
- **Vì sao:** bộ đệm vòng ánh xạ hai lần, trình giả lập và engine mới dùng VirtualAlloc2 với placeholder. Bộ giải nén và trình móc hàm gọi thẳng NtCreateSection. Cả hai nhóm nay chưa có.
- **Làm:**
  - Lõi chung `section_map()` trong `nt_core.c`, các hàm Win32 và Nt gọi vào đó: NtCreateSection, NtCreateSectionEx, NtOpenSection, NtMapViewOfSection, NtMapViewOfSectionEx, NtUnmapViewOfSectionEx, NtQuerySection, NtExtendSection.
  - VirtualAlloc2, MapViewOfFile3, UnmapViewOfFile2 với MEM_RESERVE_PLACEHOLDER, MEM_REPLACE_PLACEHOLDER, MEM_PRESERVE_PLACEHOLDER, MEM_COALESCE_PLACEHOLDERS. Thay chỗ bằng `mmap` MAP_FIXED trong lúc giữ khoá để không ai chen vào. Yêu cầu căn hàng và giới hạn địa chỉ. Chẻ placeholder theo bội 4 KB trên máy 16 KB: phần không chia hết thì trả lỗi rõ ràng.
  - SEC_IMAGE: đi qua bộ nạp của `pe.c`, chưa gọi điểm vào. SEC_RESERVE: cam kết dần bằng VirtualAlloc. Nhóm đọc ghi vùng nhớ Nt (NtReadVirtualMemory, NtWriteVirtualMemory, NtAllocateVirtualMemoryEx, NtLockVirtualMemory) làm cùng lúc.
- **Đạt khi:** bài thử bộ đệm vòng ánh xạ hai lần chạy 8 luồng, chẻ và gộp placeholder 100.000 lần, 0 sai. Các tên trên rời khỏi danh sách thiếu trong `docs/do-phu`.

### MEM-08 · Ánh xạ tệp đúng nghĩa và dùng chung giữa tiến trình
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: MEM-02
- **Vì sao:** game đọc kho dữ liệu lớn bằng MapViewOfFile. Trình khởi chạy và game nói chuyện qua vùng nhớ có tên.
- **Làm:**
  - Tệp bị cắt ngắn khi đang ánh xạ: máy báo SIGBUS, đổi thành C0000006 kèm địa chỉ. Đĩa đầy khi ghi cũng vậy.
  - View trùng nhau của cùng một tệp thấy chung dữ liệu, kể cả với ReadFile và WriteFile. View chép khi ghi giữ bản riêng.
  - Thư mục không hỗ trợ `mmap` ghi chung, như vài loại bộ nhớ ngoài của Android: đọc vào vùng riêng, ghi lại khi Flush và khi đóng, ghi log. FlushViewOfFile nay chỉ báo ghi sau. Giữ như thế và để FlushFileBuffers chờ thật.
  - View là vùng nhiều quyền: đổi quyền từng phần, gỡ view bằng địa chỉ bất kỳ bên trong.
  - Tên dùng chung giữa các tiến trình đi qua dịch vụ của NT-01, memfd truyền qua socket. Vùng chung phải thấy cùng địa chỉ thì dùng dải đã giữ sẵn. Gợi ý đọc: PrefetchVirtualMemory thành MADV_WILLNEED, đọc tuần tự thành MADV_SEQUENTIAL.
- **Đạt khi:** `files.exe` thêm ca tệp 3 GB ánh xạ từng khúc, ca cắt ngắn, ca chép khi ghi, đều đạt trên bộ nhớ trong và bộ nhớ ngoài.

### MEM-09 · Theo dõi trang bị ghi
Mốc: M7 | Cỡ: S | Mức: nên | Cần trước: MEM-02, CPU-16
- **Vì sao:** bộ dọn rác của .NET Framework và vài trình giả lập dùng MEM_WRITE_WATCH. Nay cờ này được nhận nhưng GetWriteWatch luôn báo lỗi.
- **Làm:**
  - Trang trong vùng theo dõi bắt đầu ở quyền chỉ đọc tại máy. Lượt ghi đầu vấp lỗi thì bật bit trong MEM-02 và cho ghi. GetWriteWatch gom bit, ResetWriteWatch gỡ quyền ghi lại.
  - Hàm C của engine và hệ điều hành ghi vào vùng này cũng phải tính: lời gọi hệ thống trả EFAULT thì chạm trang rồi gọi lại.
  - Máy 16 KB: báo cả bốn trang con là đã ghi. Báo thừa thì chậm, báo thiếu mới sai. Dùng chung bộ xử lý lỗi với mã tự sửa của CPU-16, thứ tự rõ ràng khi một trang có cả hai.
  - Vùng lớn thay đổi nhiều: thử `userfaultfd` hoặc cờ soft-dirty nếu máy cho, chưa kiểm trên Android.
- **Đạt khi:** `sys.exe` thêm ca 100.000 lượt ghi ngẫu nhiên từ 4 luồng, danh sách trả về chứa đủ mọi trang đã ghi. Vùng không theo dõi không chậm đi.

### MEM-10 · Bộ nhớ dùng chung với GPU
Mốc: M2 | Cỡ: M | Mức: bắt buộc | Cần trước: D3-01, MEM-02
- **Vì sao:** DXVK và VKD3D đưa thẳng con trỏ của `vkMapMemory` cho game. Bộ nhớ này có thể không qua bộ đệm CPU, và vài lệnh ARM không chạy được trên đó.
- **Làm:**
  - Mọi vùng do `vkMapMemory` trả về đăng ký vào MEM-02 kèm kiểu đệm, gỡ khi unmap. VirtualQuery báo MEM_COMMIT, đọc ghi, riêng.
  - Địa chỉ phải dưới 47 bit, và dưới 4 GB với chương trình 32 bit. Có `VK_EXT_map_memory_placed` thì chọn chỗ, không có thì kiểm và báo.
  - Mượn RAM của game cho GPU qua `VK_EXT_external_memory_host`: theo đúng mức căn hàng driver báo, làm tròn theo trang máy.
  - Trên vùng không đệm: không dùng DC ZVA, lệnh nguyên tử có thể báo lỗi. Bắt SIGBUS, chạy lệnh đó bằng đường thường có khoá, đánh dấu chỗ để lần dịch sau tránh.
  - Vùng đọc ngược từ GPU nên có bộ đệm và dọn đúng đoạn. Phần chọn loại nhớ thuộc chương 3, phần đo dùng `tools/bandocho.py`.
  - Khi CPU-03 xong thì đo riêng từng kiểu đọc ghi trên vùng này, vì kiểu nhanh trên RAM thường có thể chậm ở đây.
- **Đạt khi:** bài thử cho CPU ghi, chép bằng REP MOVS, LOCK XADD và đọc SSE lệch hàng trên từng loại nhớ mà driver đưa ra, không lỗi và đúng dữ liệu, trên cả Mali và Adreno.

### MEM-11 · Sống trong RAM của điện thoại
Mốc: M5 | Cỡ: L | Mức: bắt buộc | Cần trước: MEM-06, MEM-10, CPU-15
- **Vì sao:** Elden Ring ghi yêu cầu 12 GB RAM cho PC. Điện thoại 8 hay 12 GB còn phải nuôi Android và GPU dùng chung RAM. Vượt mức thì hệ thống giết app mà không báo trước.
- **Làm:**
  - Sổ RAM theo nhóm: heap khách, vùng cấp trực tiếp, module, mã dịch, nhớ GPU, bộ đệm của engine. Đọc PSS thật mỗi vài giây để hiệu chỉnh. Đưa vào sổ khung.
  - Hạn mức tính từ RAM máy và mức trống lúc mở, không theo tên máy. `GlobalMemoryStatusEx` trả số theo hạn mức đó, vì nhiều game chỉnh kho ảnh theo con số này. Có công tắc cho báo số khác, để dành cho game từ chối chạy.
  - Khi Android báo thiếu RAM: bỏ mã dịch nguội, trả trang rỗi của heap, MADV_PAGEOUT vùng lâu không dùng, làm trong khoảng luồng chính nghỉ. CreateMemoryResourceNotification phát tín hiệu cho game tự giảm.
  - MEM_RESET, OfferVirtualMemory, DiscardVirtualMemory thành MADV_FREE và MADV_DONTNEED. MEM_DECOMMIT vẫn trả RAM ngay như nay.
  - Truy vấn trả số thật: GetProcessMemoryInfo, QueryWorkingSet, QueryWorkingSetEx, GetProcessWorkingSetSize, GetPerformanceInfo. EmptyWorkingSet và SetProcessWorkingSetSize có tác dụng vừa phải. VirtualLock giữ trang bằng `mlock` khi máy cho.
  - Giới hạn cam kết: vượt thì VirtualAlloc trả lỗi 1455, game có lối xử lý. Còn hơn để cả tiến trình bị giết.
- **Đạt khi:** Elden Ring chơi 60 phút trên máy 12 GB không bị giết, và sổ RAM khớp PSS trong 5%. Bài xin 90% RAM máy nhận được lỗi 1455 chứ không bị giết.
- **Lùi:** máy quá ít RAM thì báo trước khi mở game, kèm con số cần và con số có.

### MEM-12 · Trang lớn và trượt TLB
Mốc: M6 | Cỡ: M | Mức: nên | Cần trước: MEM-06, CPU-24
- **Vì sao:** đo trên bộ dịch hiện dùng của Vigil PC, luồng chính trượt TLB dữ liệu khoảng 2,4 lần mỗi 1.000 lệnh. Trang lớn giảm được phần này nếu máy cho.
- **Làm:**
  - Đọc `/sys/kernel/mm/transparent_hugepage` và các cỡ trung gian lúc mở. Máy cho thì gọi MADV_HUGEPAGE cho mảnh heap lớn, `look`, bảng trang và vùng cấp từ 2 MB, đặt đầu vùng thẳng hàng 2 MB.
  - Vùng mã: máy thử hiện nay không cho trang lớn cho mã. Vẫn dò trên máy khác vì có nhân cho gộp trang của memfd.
  - Không bật bừa: trang lớn tăng RAM thật. Mỗi nhóm một công tắc để nhạc trưởng thử, và tự tắt khi MEM-11 báo thiếu RAM.
  - MEM_LARGE_PAGES tiếp tục trả lỗi 1314 như Windows khi thiếu đặc quyền. Chương trình đúng sẽ tự lùi. Không có trang lớn thì gom dữ liệu nóng của engine vào ít trang hơn.
- **Đạt khi:** trên máy cho trang lớn, trượt TLB dữ liệu giảm từ 20% trở lên và RAM thật tăng dưới 3%. Máy không cho thì không có gì thay đổi.

## Bảng tập lệnh mở rộng của x86-64

"Đã có" nghĩa là chạy đúng qua `make test`, chưa phải trên điện thoại. "JIT" là dịch thẳng, "C" là còn gọi về bộ thông dịch.

| Tập lệnh | Hôm nay | Việc | Ghi chú |
|---|---|---|---|
| Lệnh nguyên 64 bit cơ bản, CMOV, CX8, FXSR | Đã có, đa số JIT | CPU-06, CPU-07 | Thiếu vài lệnh hiếm, giải mã còn dễ dãi |
| x87 | Đã có, C, chậm | CPU-12 | Đúng tới từng bit so với CPU thật ở phần đã thử |
| MMX | Chưa có, CPUID không khai | CPU-12 | EMMS làm sớm ở CPU-07 |
| 3DNow!, 3DNow! mở rộng | Không làm | không | AMD đã bỏ. Báo lệnh lạ. PREFETCHW thì đã có, coi như NOP |
| SSE, SSE2, SSE3, SSSE3, SSE4.1, SSE4.2 | Đã có, đa số JIT | CPU-13, CPU-25 | Bản MMX của các lệnh này theo CPU-12 |
| SSE4a | Không làm | không | Chỉ AMD, không khai thì chương trình không dùng |
| POPCNT, CRC32, MOVBE, CMPXCHG16B, LAHF 64 bit | Đã có | CPU-05 | CMPXCHG16B còn ở C |
| TZCNT, LZCNT | Chạy được, CPUID chưa khai | CPU-10, CPU-11 | Khai cùng BMI1 và ABM |
| RDTSCP, XGETBV | Đã có | CPU-11, CPU-26 | XGETBV đang trả 3, chỉ có x87 và SSE |
| AES-NI, PCLMULQDQ | Chưa có | CPU-10 | Có lệnh ARM tương ứng |
| SHA (SHA-1, SHA-256) | Chưa có | CPU-10 | Có lệnh ARM tương ứng |
| SHA-512, SM3, SM4 dạng VEX | Không làm lúc này | không | Quá mới, không khai |
| AVX | Chưa có | CPU-08, CPU-09 | |
| F16C, FMA3 | Chưa có | CPU-09 | |
| AVX2 | Chưa có | CPU-09 | Đích mặc định của mức CPUID |
| FMA4, XOP, TBM, LWP | Không làm | không | AMD đã bỏ. Phải báo lệnh lạ thay vì hiểu nhầm thành POP (CPU-06) |
| BMI1, BMI2, ADX | Chưa có | CPU-10 | PDEP, PEXT nhanh khi có SVE2 BITPERM |
| VAES, VPCLMULQDQ (256 bit), GFNI, AVX-VNNI | Chưa có | CPU-10 | Tuỳ chọn, mặc định không khai |
| AVX-IFMA, AVX-VNNI-INT8, INT16, AVX-NE-CONVERT | Không làm lúc này | không | Chưa thấy game nào đòi |
| AVX-512 mọi nhánh (F, CD, BW, DQ, VL, IFMA, VBMI, VNNI, BF16, FP16...) | Không làm | không | 32 thanh ghi 512 bit và mặt nạ không vừa phần cứng này. Không khai thì chương trình dùng AVX2 |
| AVX10, AMX, APX | Không làm | không | Như trên |
| RDRAND, RDSEED | Chưa có | CPU-10 | |
| FSGSBASE, RDPID | Chưa có | CPU-07 | |
| XSAVE, XSAVEOPT, XSAVEC | Chưa có | CPU-11 | XSAVES là lệnh đặc quyền, không cần |
| CLFLUSH, PREFETCH, MOVNT | Đã có | CPU-23 | Coi như NOP hoặc lượt ghi thường |
| CLFLUSHOPT, CLWB, CLDEMOTE, PTWRITE | Một phần | CPU-07 | CLFLUSHOPT đã giải mã được, CLWB chưa |
| PAUSE | Đã có nhưng không làm gì | CPU-26 | |
| TSX (HLE, RTM) | Không khai | CPU-06 | Tiền tố HLE được bỏ qua. XBEGIN báo lệnh lạ như chip không có TSX |
| CET (ENDBR64, RDSSP, ngăn xếp bóng) | ENDBR64, RDSSP là NOP | không | Đúng cách của chip không bật CET |
| MPX, SGX, Key Locker, PKU, MOVDIRI, ENQCMD, UINTR, CLZERO, RDPRU, MCOMMIT, INVLPGB | Không làm | không | Không khai |
| MONITOR, MWAIT, MONITORX, MWAITX, UMWAIT, TPAUSE | Không làm | không | Không khai. UMWAIT có thể thêm bằng WFET nếu có chương trình cần |

## Bảng soát sót

| Nhóm | Việc lo |
|---|---|
| Chip ARM thật, khác biệt nhân lớn nhỏ, lỗi chip, bộ đệm lệnh | CPU-01 |
| Thứ tự ghi nhớ x86, rào, LRCPC, LSE2 | CPU-02, CPU-03, CPU-04 |
| Lệnh nguyên tử, lệch hàng, khoá vắt dòng, 16 byte | CPU-05 |
| Mã lệnh sai, LOCK sai, lệnh đặc quyền, INT 29h, UD2 | CPU-06 |
| ENTER, đoạn, LSL, RETF, AF, TF, SYSCALL (phần giải mã) | CPU-07. Bảng số hiệu SYSCALL do chương 2 |
| Mọi tập lệnh mở rộng | CPU-08 tới CPU-12, theo bảng ở trên |
| CPUID, XGETBV, XSAVE, CONTEXT có YMM, IsProcessorFeaturePresent | CPU-11 |
| NaN, số quá nhỏ, MXCSR, ngoại lệ số thực, RCPPS | CPU-13 |
| Phép thử lệnh với CPU thật | CPU-14 |
| Vùng mã, bỏ khối, thu hồi, đuổi mã cũ | CPU-15 |
| Mã tự sửa, JIT của game, bộ giải nén, móc hàm, FlushInstructionCache | CPU-16 |
| Ngoại lệ chính xác, REP dở dang, NX và DEP, DR0 tới DR3 | CPU-17 |
| Dịch nền, nhiều nấc, dịch trước theo `.pdata`, khựng khung | CPU-18 |
| Kho mã trên đĩa và an toàn của nó | CPU-19 |
| BL và RET, nhảy gián tiếp, gọi qua IAT, bảng `look` | CPU-20 |
| Tối ưu qua khối, siêu khối, chèn hàm con, cờ thừa, hằng số, mẫu ngắn | CPU-21, CPU-22 |
| memcpy, strlen, REP, SCAS, bố trí mã, chọn lệnh NEON | CPU-23, CPU-24, CPU-25, CPU-28 |
| PAUSE, vòng chờ, RDTSC, QueryPerformanceCounter | CPU-26 |
| Giá gọi API, gọi ngược, qsort, phát thẳng API, thay hàm theo băm | CPU-27, CPU-28 |
| Lấy mẫu, perf map, jitdump, đối chiếu lúc chạy, dò khối sai | CPU-29, CPU-30 |
| Dừng luồng ở điểm an toàn (SuspendThread) | Đã có trong `jit.c`, `run.c`, `nt_thread.c`. CPU-17 thêm điểm dò trong lệnh REP dài |
| Mã 32 bit, FS, dưới 4 GB, nhảy sang 64 bit | CPU-31, CPU-32 |
| Trang 16 KB, 39, 42, 47, 48 bit địa chỉ, KUSER, dải thấp | MEM-01 |
| VirtualAlloc, Free, Protect, Query, quyền section, hạn số vùng | MEM-02 |
| Thẻ con trỏ TBI, MTE, địa chỉ dưới 47 bit | MEM-03 |
| Giữ chỗ lớn, MEM_TOP_DOWN, giới hạn địa chỉ | MEM-04 |
| PAGE_GUARD, ngăn xếp, SetThreadStackGuarantee | MEM-05 |
| Heap*, Rtl*Heap, malloc, Global, Local, HeapWalk, Heap32 | MEM-06 |
| Vùng nhớ nhỏ của ntdll (RtlCreateMemoryZone, MemoryBlockLookaside) | MEM-06, viết trên heap khi có chương trình gọi |
| VirtualAlloc2, MapViewOfFile3, placeholder, NtCreateSection | MEM-07 |
| MapViewOfFile, vùng nhớ có tên, SIGBUS | MEM-08, cùng NT-01 |
| MEM_WRITE_WATCH, GetWriteWatch | MEM-09 |
| vkMapMemory, nhớ không đệm, mượn RAM cho GPU | MEM-10, cùng D3-01 |
| Hạn RAM, GlobalMemoryStatusEx, working set, Offer, Reclaim, VirtualLock | MEM-11 |
| Trang lớn, MEM_LARGE_PAGES, TLB | MEM-12 |
| AWE (AllocateUserPhysicalPages, MapUserPhysicalPages) | không làm: cần đặc quyền riêng trên Windows, trả lỗi thiếu đặc quyền |
| Enclave (CreateEnclave, LdrCallEnclave) | không làm: cần phần cứng SGX hoặc VBS, hàm hỏi trả "không hỗ trợ" |
| UMS (CreateUmsThreadContext) | không làm: Windows 11 đã bỏ |
| NUMA | Một nút duy nhất, các hàm Numa đã trỏ về hàm thường |
| Chế độ thật 16 bit, chương trình DOS và Windows 16 bit | không làm: Windows x64 cũng không chạy |
| Trình điều khiển nhân (.sys), lệnh vòng 0 | không làm: engine chỉ chạy chương trình thường |
| Điểm dừng dữ liệu bằng DR7 | không làm lúc này: cần cho trình gỡ lỗi, không cần để chơi |
| ARM64EC và EXE ARM64 của Windows | không làm trong 5.x: bộ nạp báo sai loại máy |
| Vượt chống gian lận, chống gỡ lỗi, bảo vệ bản quyền | không hỗ trợ |
