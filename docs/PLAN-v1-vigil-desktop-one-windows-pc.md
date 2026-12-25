# PLAN-v1-vigil-desktop-one-windows-pc

**Created**: 2026-12-25
**Last Updated**: 2026-12-25 — Bản đầu: khảo sát mã, đo RAM nhiều cửa sổ trên máy thật, tra tài liệu ngoài. Chưa viết mã.
**Research Target**: Biến Vigil Engine thành một máy Windows nhẹ trên điện thoại
**Mode**: Planning
**Level**: L3-Analyze
**Language**: vi
**Context**: `docs/CON-THIEU.md`, `engine/CONTRACT.md`, `docs/SOLUTION-v2-vigil-engine-diem-nang-cap.md`
**Status**: Completed (kế hoạch), chờ chủ dự án chốt mục 14
**Researcher**: Claude Agent (deep-research skill)

---

## Key Findings

| # | Finding | Chi tiết | Bằng chứng | Độ tin cậy |
|---|---------|----------|------------|------------|
| 1 | **Nền nhiều chương trình đã có** | Mỗi chương trình Windows đã là một tiến trình thật, có ống, vùng nhớ và khoá dùng chung. Thiếu đúng lớp cửa sổ chung | `engine/nt_proc.c` đầu tệp; `engine/nt_user.c:77-79` (bảng cửa sổ nằm riêng trong từng tiến trình) | CAO |
| 2 | **Mở thêm chương trình rất rẻ** | 1 cửa sổ: 47 MB. 4 cửa sổ: 27–29 MB mỗi cái, tổng khoảng 115 MB | Đo PSS trên vivo X300 Pro, 25/12/2026 (mục 8) | CAO cho chương trình nhỏ |
| 3 | **Cửa sổ chung còn giúp cả game** | Game do trình khởi động mở đang phải chép từng khung qua CPU. Chuyền ảnh GPU thẳng sẽ bỏ được bước này | Lời ghi đầu `android/chuyen_man.c`; `AHardwareBuffer_sendHandleToUnixSocket` (API 26) | CAO về cơ chế, chưa đo mức lợi |
| 4 | **Rust không làm app nhẹ đi** | 234 trên 341 MB là bộ Wine. Engine là hai thư viện gần trùng nhau, mỗi cái 12,3 MB | Danh sách tệp trong APK, 25/12/2026 | CAO |
| 5 | **`.sys` làm được một phần, không 100%** | Driver thuần phần mềm chạy được trong một tiến trình riêng. Driver phần cứng và chống gian lận mức nhân thì không | Danh sách thư Wine; Android không cho app chạy ở mức nhân | CAO |
| 6 | **.NET không nên viết lại** | Nhiệm vụ của engine là chạy đúng bộ .NET chính chủ, như Windows thật | .NET 11.0.1, gói 41,9 MB; giấy phép theo tệp | CAO |
| 7 | **Android 17 có trần RAM cho cả app** | Máy 12 GB: 8192 MiB khi hiện, 4096 MiB khi ở nền. Tắt trên máy thử nhưng máy khác có thể bật | Tài liệu AOSP; `am memory-limiter status` trả `disabled` | CAO |

> **Tin mới cần biết**
> - Từ cập nhật tháng 4/2026, chính Windows cũng thôi tin mặc định các driver ký kiểu cũ, và Microsoft khuyến khích chuyển phần xử lý ra khỏi nhân. Đuổi theo driver nhân là đuổi theo thứ đang thu hẹp.
> - Wine 11.18 (21/9/2026) thêm hỗ trợ `ntoskrnl`. Hướng "driver chạy trong tiến trình thường" là hướng có người đi trước.

## Table of Contents

1. Mục tiêu và ranh giới
2. SCQA
3. Kiến trúc
4. Lật ngược giả định
5. Bảy gói việc
6. Giao diện và animation
7. Rust và dung lượng
8. Số đo và ước lượng
9. Thứ tự ưu tiên
10. Phân công
11. Lịch
12. Rủi ro
13. Góc nhìn và mức trưởng thành
14. Việc chủ dự án cần chốt
15. Tổng hợp

---

## 1. Mục tiêu và ranh giới

**Mục tiêu:** mở app thấy một máy Windows duy nhất. Cài phần mềm bằng `.exe` hoặc `.msi`, thấy biểu tượng, mở nhiều cửa sổ, vào game không mất FPS.

"Giống Windows 100%" không đo được, nên thay bằng các mốc đo được:

| Mốc | Điều kiện đạt |
|---|---|
| Nhiều cửa sổ | 4 chương trình cùng hiện, chuyển qua lại, chép dán và kéo thả giữa chúng |
| Không hại game | FPS và RAM khi vào game toàn màn hình lệch không quá 1% so với không có desktop |
| Nhẹ | Desktop dùng tối đa 60 MB khi hiện, tối đa 10 MB khi game chạy, 0 khung vẽ khi đứng yên |
| Cài đặt | 20 bộ `.msi` công khai: cài, chạy, sửa, gỡ; gỡ xong ổ C: và registry sạch |
| Dịch vụ | Cài, chạy, dừng, tự khởi động lại đúng như tài liệu Microsoft |
| .NET | Bộ thử console, WinForms, rồi WPF chạy đúng |
| Driver | Driver mẫu thuần phần mềm nạp, nhận lệnh, gỡ được |

**Không làm:**
- Không giả làm nhân Windows để qua chống gian lận. Game đòi chống gian lận mức nhân sẽ được báo rõ là không chơi được.
- Không nạp driver phần cứng thật (card PCI, USB mức thấp).
- Không giảm chất lượng hình, không chỉnh riêng cho từng game hay từng máy.

## 2. SCQA

- **Tình huống:** engine chạy được game nặng, có tiến trình, registry, ổ C: dùng chung.
- **Vướng mắc:** mỗi chương trình tưởng mình có cả màn hình. Chưa có MSI, dịch vụ, .NET, driver, desktop.
- **Câu hỏi:** thêm gì, theo thứ tự nào, để thành một máy Windows mà không làm game chậm đi?
- **Trả lời:** làm lớp cửa sổ chung trước, desktop ngay sau đó, rồi dịch vụ và MSI, rồi .NET, cuối cùng là `.sys`.

## 3. Kiến trúc

```
                      VIGIL DESKTOP: ONE WINDOWS PC
┌───────────────────────────── Android app process ─────────────────────────┐
│  Shell (Kotlin)             Compositor (C)              Input router       │
│  boot logo, desktop,   <->  1 SurfaceControl layer  <-  touch, mouse,      │
│  dock, Start, files         per top window              keyboard, pad      │
└───────────┬──────────────────────┬───────────────────────────┬────────────┘
            │ commands             │ image handles + fences    │ events
┌───────────┴──────────────────────┴───────────────────────────┴────────────┐
│  Shared run dir:  p/ process   n/ pipe   m/ memory   sync   w/ WINDOWS NEW │
└──┬───────────────┬────────────────┬────────────────┬───────────────┬──────┘
   │               │                │                │               │
┌──┴───┐      ┌────┴────┐     ┌─────┴─────┐    ┌─────┴─────┐   ┌─────┴─────┐
│ Game │      │ App .exe│     │ services  │    │ msiexec   │   │ driver    │
│      │      │ or .NET │     │ .exe NEW  │    │ NEW       │   │ host NEW  │
└──────┘      └─────────┘     └───────────┘    └───────────┘   └───────────┘
```

| Phần | Trách nhiệm duy nhất | Nằm ở |
|---|---|---|
| Bảng cửa sổ `w/` | Số hiệu cửa sổ chung cả máy, chủ, vị trí, thứ tự, tiêu đề, cửa sổ đang chọn | `engine/nt_ban.c` mới, nối vào `nt_user.c` |
| Bộ ghép | Đặt từng lớp ảnh lên màn hình | `android/ghep.c` mới |
| Vỏ desktop | Mọi thứ người dùng thấy ngoài cửa sổ Windows | `android/lib`, dùng chung cho hai app |
| Dịch vụ | Sổ dịch vụ, khởi động, dừng | `engine/nt_dichvu.c` mới |
| Cài đặt MSI | Đọc gói, chạy trình tự, hoàn tác | `engine/nt_msi*.c` mới |
| Driver | Nạp `.sys`, chuyển lệnh | `engine/nt_driver*.c` mới |

### Đường đi của một khung hình

```
App window (GDI)            Compositor             Android display
     │ 1. draw into shared image │                       │
     │ 2. send frame no + fence >│                       │
     │                           │ 3. set layer image ──>│
     │<─ 4. image free to reuse ─│                       │

Fullscreen game:  Vulkan ──────────> the app surface directly (as today)
```

Game toàn màn hình mở thẳng vẫn giữ nguyên đường hiện tại, nên không mất FPS vì có desktop.

### Lựa chọn cho lớp cửa sổ

| Cách | Được | Mất | Kết luận |
|---|---|---|---|
| A. Mỗi cửa sổ một lớp của Android, ảnh chuyền bằng `AHardwareBuffer` | Phần cứng màn hình tự ghép, không chép qua CPU | Phải quản lý rào chờ giữa các tiến trình | **CHỌN** |
| B. Mọi cửa sổ chép vào một ảnh chung bằng CPU | Đơn giản, đã có sẵn trong `chuyen_man.c` | Chậm, nóng máy | Giữ làm dự phòng |
| C. Mỗi chương trình một Activity | Android lo cửa sổ | Sai thứ tự và chủ của cửa sổ Windows | Loại |
| D. Một tiến trình giữ hết trạng thái cửa sổ | Dễ đúng | Mỗi lệnh cửa sổ phải hỏi vòng | Loại |

Chú ý: `ASurfaceControl` không chuyền được giữa các tiến trình theo tài liệu đã tìm. Vì thế chỉ chuyền ảnh, còn lớp do app giữ.

## 4. Lật ngược giả định

1. **Giả định:** viết bằng Rust thì app nhẹ hơn. **Bằng chứng:** 234 MB trong APK là Wine, engine chỉ 24,5 MB, trong đó một nửa là bản trùng. **Thật ra:** gộp thư viện và tách gói Wine giảm nhiều hơn mọi việc đổi ngôn ngữ. Rust đáng dùng vì an toàn.
2. **Giả định:** nạp được `.sys` thì game chống gian lận sẽ chạy. **Bằng chứng:** người làm Wine ghi rằng tiến trình driver chỉ là tiến trình thường, không thấy bộ nhớ của game như nhân thật; bản này còn không được phép giả mạo. **Thật ra:** `.sys` chỉ mở thêm phần mềm tiện ích.
3. **Giả định:** nhiều cửa sổ sẽ ngốn RAM. **Bằng chứng:** 4 chương trình tốn khoảng 115 MB. **Thật ra:** thứ nặng là ứng dụng lớn và ảnh cửa sổ, không phải engine.
4. **Giả định:** cần viết .NET riêng mới giống Windows. **Bằng chứng:** Windows thật cũng chạy bộ .NET cài thêm; gói chạy x64 chỉ 41,9 MB. **Thật ra:** chỉ cần engine đủ đúng để chạy bộ đó.

## 5. Bảy gói việc

```
VIGIL DESKTOP
├── G0 Foundation    size, switches, contracts
├── G1 Windows       shared table, compositor, input, clipboard
├── G2 Desktop       boot logo, desktop, dock, Start, files, settings
├── G3 Services      registry list, start/stop, svchost style
├── G4 MSI           package, sequence, rollback, uninstall
├── G5 .NET          console -> WinForms -> WPF
└── G6 Drivers       load .sys, IOCTL, WDF
```

### G0. Nền
- Gộp `libvigilengine.so` và `libvigilrun.so`: tệp chạy chỉ còn vài chục KB, mở thư viện chung.
- Bật bảng định vị nén (RELR) nếu bản Android thấp nhất cho phép. Hiện `.rela.dyn` là 1,76 MB mỗi thư viện.
- Thêm công tắc `ban.chung`, `ban.gpu`, mặc định tắt cho tới khi đo xong.
- **Đạt khi:** mọi phép thử cũ giữ nguyên kết quả, app nhẹ đi khoảng 12 MB trước khi nén.

### G1. Cửa sổ chung
1. Bảng cửa sổ trong `w/`. Số hiệu là duy nhất cả máy. Chủ chết thì cửa sổ được dọn ngay, dựa vào khoá tệp `p/<pid>` đã có.
2. Gửi thông điệp giữa tiến trình: `PostMessage`, `SendMessage` có hạn chờ, `WM_COPYDATA`. Con trỏ không được chuyền thô.
3. `FindWindow`, `EnumWindows`, `GetWindowThreadProcessId`, `SetForegroundWindow` thấy cả máy.
4. Ảnh cửa sổ qua `AHardwareBuffer`, kèm rào chờ.
5. Bộ nhớ tạm, kéo thả, biểu tượng khay (`Shell_NotifyIcon` hiện chỉ trả 1).
6. Game mở từ trình khởi động dùng đường ảnh GPU thay cho chép CPU.
- **Đạt khi:** phép thử 4 tiến trình đè nhau, chuyển cửa sổ 1.000 lần, giết ngang một tiến trình mà màn hình vẫn đúng; Elden Ring không chậm đi.

### G2. Desktop
Chi tiết ở mục 6. **Đạt khi** dùng được cả bằng ngón tay lẫn chuột, và đạt mức RAM ở mục 1.

### G3. Dịch vụ
- Sổ dịch vụ ở `HKLM\SYSTEM\CurrentControlSet\Services`, đúng chỗ Windows để.
- Trạng thái, phụ thuộc, tự chạy, chạy theo yêu cầu, khởi động lại khi hỏng.
- Dịch vụ phải báo trong 30 giây như tài liệu Microsoft.
- Không có dịch vụ nào thì không có tiến trình nào chạy thêm. Vào game thì dịch vụ không liên quan không được khởi động mới.
- **Đạt khi:** EXE dịch vụ tự viết qua đủ vòng cài, chạy, tạm dừng, dừng, gỡ, và chết giữa chừng.

### G4. MSI
1. Đọc gói: phần tệp ghép và CAB đã có (`nt_them_cuaso2_stg.c`, `cab_folder`). Thêm bảng dữ liệu, kho chữ, câu truy vấn.
2. Chạy trình tự: điều kiện, thư mục, tính năng, thành phần, chép tệp, registry, lối tắt, dịch vụ.
3. Nhật ký hoàn tác ghi trước khi đổi. Hỏng giữa chừng thì trả lại như cũ. Nối với điểm khôi phục đã làm trong Vigil PC.
4. Hành động riêng bằng DLL và EXE. Loại viết bằng VBScript trả lỗi rõ ràng ở bản đầu.
5. `msiexec`, sửa, gỡ, danh sách phần mềm đã cài.
6. Kiểm chữ ký thật cho `WinVerifyTrust` (hiện không bao giờ báo hợp lệ). Chữ ký sai vẫn phải báo sai.

### G5. .NET
| Bước | Chạy được | Phần engine phải đúng |
|---|---|---|
| N1 | Console .NET mới, bản tự kèm bộ chạy | Giữ chỗ bộ nhớ lớn, theo dõi trang ghi, mã sinh lúc chạy, ngoại lệ |
| N2 | WinForms | GDI+, cửa sổ, COM |
| N3 | WPF | Direct3D 9, chữ, ảnh |
| N4 | .NET Framework 4.x cũ | Cần bộ thay thế, xem mục 14 |

Không kèm bộ .NET trong app. Người dùng cài bộ chính chủ của Microsoft như trên Windows, hoặc chương trình tự mang theo. Cách này tránh vướng giấy phép: một số tệp Windows của .NET không theo MIT.

### G6. Driver `.sys`

```
App ── DeviceIoControl ──> engine ── pipe + shared memory ──> driver host
                                                                  │
                             PE loader + JIT run DriverEntry, dispatch, IRP
                                                                  │
                             small ntoskrnl / hal / WDF written by us
```

| Bậc | Loại driver | Quyết định |
|---|---|---|
| T1 | Thuần phần mềm, chỉ nhận lệnh | Làm |
| T2 | Viết bằng khung WDF | Làm sau T1. Nguồn WDF của Microsoft theo MIT, dùng làm tài liệu |
| T3 | Ổ đĩa ảo, tay cầm ảo | Làm khi có phần mềm thật cần |
| T4 | Đụng phần cứng, thanh ghi điều khiển, bảng trang | Trả lỗi rõ, ghi nhật ký |
| T5 | Chống gian lận mức nhân | Không làm |

Mỗi driver mặc định tắt, người dùng tự bật. Driver hỏng chỉ chết tiến trình của nó, không kéo theo game.

## 6. Giao diện và animation

**Hướng:** cử chỉ của điện thoại, khái niệm của Windows.

```
┌──────────────────────────────────────────────┐
│  wallpaper                                   │
│  [icon] [icon]      ┌ Notepad ────── _ □ x ┐ │
│  [icon] [icon]      │ real Windows window  │ │
│                     └──────────────────────┘ │
│        ( Start  Files  Game  App   14:05 )   │
└──────────────────────────────────────────────┘
 swipe up from dock = Start        drag to edge = split in half
 hold dock = all windows           two fingers = right click
```

- **Khởi động:** logo Vigil dựng lên, ánh sáng quét qua, rồi logo thu nhỏ bay về đúng nút Start. Animation chạy song song với việc nạp thật, dài tối đa 1,2 giây, chạm để bỏ qua. Nạp xong sớm thì kết thúc sớm.
- **Cửa sổ:** mở từ biểu tượng, thu về dock. Kéo bám ngón tay 1:1, đảo chiều giữa chừng được. Chỉ đổi vị trí, tỉ lệ, độ mờ.
- **Đứng yên thì không vẽ.** Vào game thì bỏ toàn bộ ảnh của desktop.
- **Tôn trọng** cài đặt giảm chuyển động của Android.
- Dùng màu và biểu tượng nhà Vigil, không chép hình ảnh của Microsoft.

**three.js dùng ở đâu**

| Cách | Đẹp | Chi phí | Kết luận |
|---|---|---|---|
| three.js trong WebView trên máy | Cao | Thêm cả một trình duyệt vào RAM ngay lúc game cần; phản hồi trên diễn đàn three.js nói giật trên nhiều máy | Loại |
| Dựng thử bằng three.js trên máy tính, viết lại bằng shader của Android | Cao | Không thêm thư viện vào app | **CHỌN** |
| Video dựng sẵn | Trung bình | Không khớp thời gian nạp thật | Dự phòng |

Chưa có số đo trực tiếp giữa hai cách đầu. Bằng chứng về WebView là phản hồi người dùng, độ tin cậy THẤP; lý do chính để loại là RAM. Nếu cần chắc, đo ngay ở bước đầu của G2.

Máy từ Android 13 dùng AGSL, máy cũ hơn dùng OpenGL ES.

## 7. Rust và dung lượng

**Dùng Rust cho:** phần đọc gói MSI. Đây là mã mới, đọc dữ liệu từ nguồn không tin được, và tách biệt hẳn. Làm thử một phần này trước, đạt mới mở rộng.
**Giữ C cho:** bộ dịch CPU, đồ hoạ, cửa sổ. Viết lại 141.694 dòng đã thử kỹ chỉ thêm lỗi.
**Điều kiện giữ Rust:** tăng không quá 150 KB, chỉ một giao diện C, không thư viện ngoài, dừng hẳn khi lỗi. Không đạt thì viết bằng C. Cần sửa `CONTRACT.md`, vì hiện chỉ cho C.

> "Instead of moving fast and then later fixing the mess, we can move faster while fixing things." — Jeff Vander Stoep, Google, 13/11/2025

| Cách giảm | Giảm khoảng | Ghi chú |
|---|---|---|
| Tách bộ Wine thành gói tải thêm | 234 MB | Cần chủ dự án chốt. Game 32 bit vẫn cần gói này |
| Gộp hai thư viện engine | 12 MB trước khi nén | Làm ngay ở G0 |
| Bỏ các bản DXVK, VKD3D cũ | khoảng 10 MB | Chỉ bỏ sau khi xác nhận không cấu hình nào gọi tới |
| RELR | khoảng 1,5 MB | Phải đo |
| Đổi C sang Rust | 0 | Có thể tăng |

## 8. Số đo và ước lượng

**Đo ngày 25/12/2026**, vivo X300 Pro, không hiện hình, EXE 17 KB có một cửa sổ và một nút, `smaps_rollup`, một lượt:

| | PSS mỗi tiến trình | Bộ nhớ riêng |
|---|---|---|
| 1 chương trình | 46,9 MB | 20,6 MB |
| 4 chương trình | 27,5–29,4 MB | 18,6–20,6 MB |

**RAM khi có 4 cửa sổ (ước lượng):**

```
4 programs x 29 MB                        = 116 MB
4 images 1280x720 x 4 bytes x 2 buffers   =  29 MB
desktop shell                             =  60 MB (budget)
total                                     ~ 205 MB   (range 150-350)
```

So với trần 8192 MiB của Android 17 thì nhỏ. Nhưng Elden Ring dùng khoảng 13 GB tính cả bộ nhớ nén, nên **trong game nặng phải đóng hoặc cho ngủ các cửa sổ khác**. Trần này áp cho cả app chứ không chỉ một tiến trình.

**Lượng mã (ước lượng):** G1 4.000 dòng, G2 5.000, G3 1.500, G4 4.500, G5 2.500, G6 4.000. Tổng khoảng 21.500 dòng, sai số gấp rưỡi. Phần lâu là thử chứ không phải gõ.

**Mốc tham khảo:** Microsoft Research từng tách Windows 7 thành thư viện chạy được Excel, PowerPoint và Internet Explorer, chỉ thêm dưới 16 MB bộ nhớ và 64 MB đĩa, so với 512 MB và 4,8 GB của máy ảo (Porter và cộng sự, 2011). Tách nhỏ Windows theo cách này là khả thi.

## 9. Thứ tự ưu tiên

RICE = Tầm phủ (trên 10) × Tác động (1–5) × Tin cậy ÷ Công (nghìn dòng). Điểm do tác giả chấm, dùng để xếp thứ tự.

| Gói | Phủ | Tác động | Tin cậy | Công | Điểm |
|---|---|---|---|---|---|
| G1 Cửa sổ chung | 10 | 5 | 85% | 4 | 10,6 |
| G3 Dịch vụ | 4 | 3 | 90% | 1,5 | 7,2 |
| G2 Desktop | 10 | 4 | 90% | 5 | 7,2 |
| G5 .NET | 5 | 4 | 50% | 2,5 | 4,0 |
| G4 MSI | 6 | 4 | 75% | 4,5 | 4,0 |
| G6 Driver | 1 | 2 | 50% | 4 | 0,3 |

`.sys` điểm thấp nhất. Vẫn có trong kế hoạch vì chủ dự án yêu cầu, nhưng đứng cuối.

```
Next package?
  ├─ needs shared windows? ── yes ─> G1 done first
  ├─ installs a service? ──── yes ─> G3 before G4
  └─ no user program needs it? ───> last (G6)
```

## 10. Phân công

| Ai | Làm | Vì sao |
|---|---|---|
| **Claude (chính)** | G0, G1, G2, G6; phần bộ dịch CPU của G5; ghép, thử trên điện thoại | Sửa lõi cửa sổ và giao diện phải đi cùng nhau. Codex từng bị bộ lọc chặn ở việc mức thấp |
| **Codex thứ hai** | G3, rồi G4, rồi thư viện Windows còn thiếu cho G5 | Tệp mới, tách biệt, có tài liệu rõ, thử được trên máy tính |

Luật chung: mỗi bên một nhánh và thư mục riêng, chỉ ghi tệp được giao. Codex không commit. Claude đọc lại, chạy đủ bộ thử rồi mới ghép. Mỗi việc có phép thử sai trên mã cũ, đúng trên mã mới.

## 11. Lịch

Tính theo buổi làm của Claude và Codex. Đây là ước lượng, vì chưa gói nào được làm thử.

```
Session        1    2    3    4    5    6    7    8    9   10
Claude  G0    [=]
        G1    [====|====]
        G2         [====|====|====]
        G5-JIT                    [====|====]
        G6                                  [====|====|====]
Codex   G3    [====]
        G4         [====|====|====]
        G5-lib                    [====|====|====]
Gate              M1        M2        M3             M4
```

| Mốc | Người dùng thấy gì |
|---|---|
| **M1** | Hai chương trình Windows cùng hiện, kéo và đè lên nhau |
| **M2** | Bật app thấy logo rồi desktop; mở, đóng, chia đôi, quản lý tệp |
| **M3** | Cài `.msi`, thấy lối tắt, gỡ sạch; chạy chương trình .NET console |
| **M4** | WinForms chạy; driver mẫu nạp được |

**Điểm đổi hướng:** hai lần thử liên tiếp hỏng ở hai chỗ khác nhau thì dừng, xem lại thiết kế. Riêng G5: nếu N1 không chạy sau ba buổi, hoãn .NET và nói rõ lý do.

## 12. Rủi ro

| Rủi ro | Khả năng | Hậu quả | Cách giữ |
|---|---|---|---|
| Desktop làm game chậm | Trung bình | Cao | Game toàn màn hình đi thẳng; đo trước và sau; có công tắc |
| Hai tiến trình chờ nhau khi gửi thông điệp | Cao | Cao | Mọi lượt chờ có hạn; thử giết ngang tiến trình |
| Android giết app vì RAM | Trung bình | Cao | Ngủ cửa sổ nền khi vào game; đọc lý do thoát `MemoryLimiter` |
| Bộ cài phá ổ C: | Trung bình | Cao | Điểm khôi phục có trước, nhật ký hoàn tác |
| Gói MSI độc hại | Thấp | Cao | Đọc bằng mã an toàn, thử dữ liệu hỏng ngẫu nhiên |
| .NET lộ lỗi bộ dịch CPU | Cao | Trung bình | Bắt đầu từ console, mỗi lỗi thêm một phép thử |
| Chỉ có một điện thoại thử | Chắc chắn | Trung bình | Dò khả năng lúc chạy, luôn có đường dự phòng |

## 13. Góc nhìn và mức trưởng thành

| Góc nhìn | Quan tâm | Kết luận |
|---|---|---|
| Kỹ thuật | Không phá lõi đã ổn | Thêm lớp mới, giữ đường cũ |
| Người dùng | Mở là dùng, mượt | M1 và M2 có giá trị nhất |
| Vận hành | Lỗi tìm được | Mỗi tiến trình có nhật ký riêng |
| Bảo mật | Chạy phần mềm lạ | Mọi thứ nằm trong vùng của app; driver mặc định tắt |
| Sản phẩm | Khác gì các app dựa trên Wine | Một máy, một ổ C:, cài thẳng `.msi` |

**Tổng hợp:** cả năm góc nhìn gặp nhau ở một điểm: cửa sổ chung và desktop là phần đáng làm nhất, driver là phần đáng làm sau cùng. Không góc nào cần viết lại lõi.

| Mức | Khó khăn | Hỏng thường gặp | Ví dụ thật |
|---|---|---|---|
| Startup: một người, một máy thử | Phủ rộng, ít máy | Có mã nhưng chưa nối vào app | Bảng "có mã nhưng chưa thử" trong `CON-THIEU.md` |
| Scale-up: nhiều máy ARM | Driver GPU khác nhau, trần RAM khác nhau | Đúng máy này, hỏng máy kia | Trần RAM Android 17 từ 2048 tới 10240 MiB tuỳ máy |
| Enterprise: nhiều người góp mã | Giữ chất lượng, an toàn | Lỗi bộ nhớ | Google: thay đổi vừa và lớn bằng Rust bị rút lại ít hơn C++ khoảng 4 lần, đọc duyệt nhanh hơn khoảng 25% |

## 14. Việc chủ dự án cần chốt

| # | Câu hỏi | Đề xuất | Chặn gói |
|---|---|---|---|
| 1 | Tách bộ Wine thành gói tải thêm? | Có, nhưng sau khi game 32 bit chạy ổn bằng engine | Không |
| 2 | Cho dùng Rust ở phần đọc MSI? | Có, theo điều kiện mục 7 | G4 |
| 3 | Cho tải phần mềm miễn phí để thử (bộ `.msi`, bộ .NET chính chủ)? | Có, chỉ lấy từ trang gốc | G4, G5 |
| 4 | .NET Framework cũ: dùng Mono của Wine làm gói tuỳ chọn? | Để sau N1–N3. Giấy phép GPL/LGPL/MPL, phải tách riêng | N4 |

G0, G1, G2, G3 không cần chờ câu trả lời nào.

## 15. Tổng hợp

```
┌──────────────────── ONE WINDOWS PC ON A PHONE ─────────────────────┐
│                                                                    │
│  nt_proc (exists) ──> G1 shared windows ──> G2 desktop + boot logo │
│        │                     │                      │              │
│        │                     └──> launcher games:   └─ three.js    │
│        │                          no CPU copy          prototype   │
│        ├──> G3 services ──> G4 MSI ──> apps and shortcuts ──> G2   │
│        │                     └─ Rust parser (safety, not size)     │
│        ├──> G5 .NET  <── JIT correctness                           │
│        └──> G6 .sys host ──x── kernel anti-cheat (never)           │
│                                                                    │
│  Size:  drop duplicate lib -> Wine as add-on   (Rust saves 0)      │
│  Guard: fullscreen game path unchanged, each part has a switch     │
│  M1 two windows -> M2 desktop -> M3 MSI + .NET -> M4 WinForms, .sys│
└────────────────────────────────────────────────────────────────────┘
```

---

## Sources & References

### Source 1: Local
| File | Relevance |
|------|-----------|
| `engine/nt_proc.c`, `engine/nt_user.c`, `android/chuyen_man.c`, `android/screen_android.c` | Tiến trình, cửa sổ, đường khung hình |
| `engine/nt_core_sec.h`, `engine/nt_them_nhan2_dll.c`, `engine/nt_them_cuaso2.c` | Dịch vụ, MSI, .NET hiện trả lỗi cố định |
| NDK 27.1 `android/hardware_buffer.h`, `android/surface_control.h` | Chuyền ảnh giữa tiến trình, lớp hiển thị |

### Source 2: Live System
| Source | Query | Data |
|--------|-------|------|
| Điện thoại thử qua adb | `smaps_rollup`, `am memory-limiter status`, `/proc/meminfo` | RAM mỗi cửa sổ, trần RAM đang tắt |

### Source 3: External
| # | Source | URL | Relevance |
|---|--------|-----|-----------|
| 1 | AOSP, Memory Limiter | https://source.android.com/docs/core/perf/memory-limiter | Trần RAM theo máy |
| 2 | Android Developers Blog, 19/8/2026 | https://android-developers.googleblog.com/2026/08/app-broader-memory-limits.html | Cách nhận biết bị giết |
| 3 | Google Security Blog, 13/11/2025 | https://blog.google/security/rust-in-android-move-fast-fix-things/ | Trích dẫn, số liệu Rust |
| 4 | Porter và cộng sự (2011). Rethinking the Library OS from the Top Down. ASPLOS | https://www.microsoft.com/en-us/research/?p=160377 | Tách Windows thành thư viện [DATED] |
| 5 | Microsoft, bỏ tin driver ký chéo | https://techcommunity.microsoft.com/blog/windows-itpro-blog/advancing-windows-driver-security-removing-trust-for-the-cross-signed-driver-pro/4504818 | Chính sách driver 2026 |
| 6 | GamingOnLinux, Wine 11.18 | https://www.gamingonlinux.com/2026/09/wine-11-18-released-with-more-ntoskrnl-support-for-kernel-drivers/ | Hỗ trợ ntoskrnl |
| 7 | Danh sách thư Wine, giới hạn của tiến trình driver | https://list.winehq.org/mailman3/hyperkitty/list/wine-bugs@winehq.org/message/M3B54K5LLNX4GSVMH26K3NDB6K3LBUML | Kết quả tìm kiếm, chưa đọc cả chuỗi thư |
| 8 | Microsoft, Windows Driver Frameworks | https://github.com/microsoft/Windows-Driver-Frameworks | Giấy phép MIT |
| 9 | NuGet, bộ chạy .NET win-x64 | https://www.nuget.org/packages/Microsoft.NetCore.App.Runtime.win-x64 | Bản 11.0.1, 41,93 MB |
| 10 | Giấy phép .NET trên Windows | https://github.com/dotnet/core/blob/main/license-information-windows.md | Tệp không theo MIT |
| 11 | Microsoft Learn, bảng InstallExecuteSequence | https://learn.microsoft.com/en-ie/Windows/Win32/msi/installexecutesequence-table | Trình tự MSI |
| 12 | Microsoft Learn, rollback custom actions | https://learn.microsoft.com/en-ie/Windows/Win32/msi/rollback-custom-actions | Hoàn tác |
| 13 | Microsoft Learn, service entry point | https://learn.microsoft.com/en-us/windows/win32/services/service-entry-point | Hạn 30 giây |
| 14 | Diễn đàn three.js | https://discourse.threejs.org/t/problems-with-performance-on-mobile-devices/23734.md | Phản hồi người dùng, tin cậy thấp |

## Document Lineage

| Version | Document | Focus | Status |
|---------|----------|-------|--------|
| v1 | PLAN-v1-vigil-desktop-one-windows-pc.md | Kế hoạch đầy đủ | Current |

## Related Documents

| Document | Relationship | Status |
|----------|-------------|--------|
| `docs/CON-THIEU.md` | Danh sách phần thiếu, đầu vào | Active |
| `docs/SOLUTION-v2-vigil-engine-diem-nang-cap.md` | Tối ưu tốc độ, chạy song song | Active |
| `engine/CONTRACT.md` | Luật viết mã, cần sửa nếu dùng Rust | Active |

### Suggested Next Documents
- `SPEC-v1-vigil-desktop-shared-windows.md`: cấu trúc bảng `w/` và giao thức, viết ngay trước G1
- `TASK-v1-vigil-desktop-progress.md`: theo dõi tiến độ

## Token Summary

Không có bộ đếm chính xác trong phiên này. Đã dùng 16 lượt tìm web, 7 trang đọc trực tiếp, một lượt đo trên điện thoại.
