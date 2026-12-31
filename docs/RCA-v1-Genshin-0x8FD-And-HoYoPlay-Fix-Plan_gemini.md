# RCA & Kế Hoạch Sửa Lỗi Toàn Diện: Genshin Impact (`0x8FD` / `0x901`) & HoYoPlay (`Waiting` 120s) trên Vigil-Engine

**Ngày lập**: 2026-12-29  
**Phiên bản**: v1 (`_gemini`)  
**Phạm vi**: Branch `engine/r19-windows-runtime` (`D:\Vivo\Vigil-Engine-R18-IPC`) · Builds `R18.10`–`R21.4` (`522`–`640`)  
**Chế độ nghiên cứu**: `/deep-research` L3-Analyze (RCA + Fix Plan, MECE, Pyramid, Inversion, RICE, UC5 Multi-Viewpoint)  
**Nguyên tắc bất khả xâm phạm**: **Tuyệt đối không** bypass, spoof, patch hoặc vô hiệu hóa anti-cheat (`HoYoKProtect.sys` / `mhyprot2.sys`). Chỉ sửa các lỗi Windows API / OS / Networking / Graphics / Media hợp lệ và đối chiếu trên Windows PC baseline.

---

## 1. Tóm tắt Kết luận (Pyramid Principle — Conclusion First)

> [!IMPORTANT]
> **Kết luận cốt lõi:** `GenshinImpact.exe` chạy trực tiếp **không** chết vì thiếu VC++ Redist, thiếu D3D11, hay lỗi DNS/TLS. Trên Build `639`, game mở thành công 2 socket port `443`, nhận hơn `30 KB` phản hồi, nhưng **tự thoát với mã `0x8FD` (`2301`) sau `2.94–4.63s`** đúng `1 ms` sau khi kiểm tra **`NtQueryInformationThread(class = 17 / ThreadHideFromDebugger)`** — vì `engine/nt_thread.c` đang xử lý `NtSetInformationThread(17)` như một **no-op**, không lưu cờ trạng thái trên `ThreadObj`, khiến `NtQueryInformationThread(17)` luôn trả về `0`!

### Bảng phát hiện trọng yếu (Key Findings)

| # | Phát hiện | Bằng chứng trực tiếp | Độ tin cậy |
|---|-----------|---------------------|------------|
| 1 | **`0x8FD` (`2301`) xảy ra ngay 1 ms sau probe `ThreadHideFromDebugger` (`0x11`)** | `game639-2-full.log:363-368`: `ms=343019855` gọi `thread_query_size` (`0x11`, trả `0xC0000004`), rồi `thread_query` (`0x11`), ngay `ms=343019856` gọi `exit code=000008fd`. | **HIGH** (100% quan sát trực tiếp) |
| 2 | **Bug thực sự nằm trong `engine/nt_thread.c:2653,2671`** | `NtSetInformationThread` với `k == 17` chỉ bỏ qua không trả `ST_CLASS` nhưng **không ghi cờ** vào `ThreadObj`; `NtQueryInformationThread` với `k == 17` luôn memcpy `v[6] = { 0 }` (`1 byte = 0`), và `NtSetInformationThread(17)` cũng không kiểm tra `Length == 0`. | **HIGH** (đọc code trực tiếp) |
| 3 | **Genshin direct chưa load tới `D3D11`, `UnityPlayer`, hay `HoYoKProtect.sys`** | `R21-GAME-COMPATIBILITY.md`: `LoadLibraryExW = 17` (chỉ 17 DLL nền), `10/10` lần đều thoát `0x8FD` ở `2943–4629 ms` (cả Auto và Full Driver). | **HIGH** |
| 4 | **Chưa có Windows PC Baseline cho `GenshinImpact.exe` chạy trực tiếp** | `R21-GAME-COMPATIBILITY.md`: Lần chạy đối chứng trên Windows PC bị hủy ở bước UAC elevation prompt; chưa xác minh được `GenshinImpact.exe` chạy tay (không qua HoYoPlay / không admin) có tự thoát `0x8FD` trên Windows thật hay không. | **HIGH** |
| 5 | **HoYoPlay (`Waiting` 120s) kẹt ở tầng Custom TLS / Winsock sau khi nhận `4023` byte** | `hyp640-2-full.transport.json`: 58/70 socket của `hyp.exe` (`23189`) và `hyphelper.exe` (`23330`) đều gửi `517` byte (`ClientHello`), nhận đúng `4023` byte (`ServerHello + Cert`), rồi **im lặng ~`29.993s`** cho tới khi đóng (`0` event `[R21CERT]`). | **HIGH** |
| 6 | **4 nguồn lỗi hệ thống đi kèm vẫn tồn tại trên Build `639–640`** | Full Driver trả `1060` cho 6 service (`RpcSs`, `RpcEptMapper`, `nsi`, `Dnscache`, `BFE`, `mpssvc`); `msmpeg2vdec.dll` & `msvproc.dll` lỗi `126`; Mali-G1-Ultra thiếu `D3D11 FL11_1` (`0x887A0004`); KMDF chỉ có 10 hàm `WdfIoTarget` nội bộ. | **HIGH** |

---

## 2. Phân loại MECE Toàn bộ Nguồn Lỗi Hiện Tại

Hệ sinh thái lỗi xung quanh Genshin Impact & HoYoPlay trên `Vigil-Engine` (Build `522`–`640`) chia thành **6 nhóm độc lập (MECE)**:

### Nhóm A — NT Thread Information / Anti-Debug State Bug (`0x8FD` / `0x901`) [P0 - Chặn cửa ngay tại giây thứ 3]
* **Triệu chứng:**
  * Build `522`–`579` (`R18.x`): Thoát với `0x901` (`2305`) sau `4.808s` dù đã cài đủ VC++ `14.38.33130` x64 (`12` DLL xác nhận trong `codex-genshin.log`).
  * Build `635`–`639` (`R21.x`): Chuyển sang thoát với `0x8FD` (`2301`) sau `2943–4629 ms` trên `10/10` lần thử (6 lần OTG + 4 lần TEMP, cả Auto lẫn Full Driver).
* **Bằng chứng log (`D:\Vivo\docs\R1818\game639-2-full.log`):**
  * Line `11`: `ms=343016992 pid=24621 ... image=genshinimpact.exe event=cert_pe_read code=00000000`
  * Line `16`: `[R1811] pid=24621 tid=256 missing=3 category=ssl_config ext=other disposition=3 reason=lookup trailing=0`
  * Line `54–238`: `socket=4` và `socket=8` kết nối port `443` (`connected code=0`), gửi `517` + `93` byte, nhận thành công dữ liệu TLS (`4598 + 300 + 1455` B trên `socket=4`; `4329 + 9908 + 2848 + 2848 + 4260 + 829` B trên `socket=8`), đóng sạch.
  * Line `363–368`:
    * `ms=343019855 ... event=thread_query_size code=00000011` (`0x11` = `17` = `ThreadHideFromDebugger`)
    * `ms=343019855 ... event=thread_query code=00000011`
    * `ms=343019856 ... event=exit code=000008fd`
  * Line `391`: `slot=6 ntdll.NtQueryInformationThread/Nc0000004@343019855383`
* **Nguyên nhân gốc trong code (`D:\Vivo\Vigil-Engine-R18-IPC\engine\nt_thread.c`):**
  * Struct `ThreadObj` (`nt_thread.c:224-256`) **không có trường `bool hide_from_debugger;`**.
  * `NtSetInformationThread` (`nt_thread.c:2666-2674`):
    ```c
    else if (k != 17 && k != 5 && k != 6 && k != 14 && k != 18 && k != 22 && k != 24 && k != 38 && k != 43) st = ST_CLASS;
    ```
    Hàm chấp nhận `k == 17` nhưng không lưu trạng thái nào, đồng thời không kiểm tra chuẩn Windows NT (`ThreadInformationLength == 0` và `ThreadInformation == NULL`; nếu sai phải trả `STATUS_INFO_LENGTH_MISMATCH` `0xC0000004`).
  * `NtQueryInformationThread` (`nt_thread.c:2645-2665`):
    ```c
    u64 v[6] = { 0 };
    ...
    case 17: case 16: n = k == 17 ? 1 : 4; break;
    ...
    memcpy(P(void, 2), v, n);
    ```
    Vì `v` luôn khởi tạo bằng `0` và `case 17:` không gán `v[0] = o->hide_from_debugger ? 1 : 0`, bất kỳ luồng nào đã gọi `NtSetInformationThread(hThread, ThreadHideFromDebugger, NULL, 0)` rồi kiểm tra lại qua `NtQueryInformationThread(hThread, ThreadHideFromDebugger, &hidden, 1, &retLen)` đều nhận `hidden == 0` — dấu hiệu kinh điển của môi trường giả lập / debugger hook đối với các launcher/stub bảo vệ của game!

### Nhóm B — Windows PC Baseline & Ranh giới Anti-Cheat (`HoYoKProtect.sys`) [P0 - Gate kiểm chứng]
* **Thiếu Windows PC Baseline:** Theo `R21-GAME-COMPATIBILITY.md`, chưa có bản chạy đối chứng `GenshinImpact.exe` trực tiếp trên Windows thật (lần chạy thử bị hủy ở hộp thoại UAC elevate). Cần xác minh xem trên Windows thật, việc chạy thẳng `GenshinImpact.exe` (không qua `launcher.exe`/`HoYoPlay`, không đủ quyền admin hoặc thiếu tham số khởi động) có trả mã `0x8FD` hay `0x901` hay không.
* **Ranh giới Kernel Anti-Cheat (`HoYoKProtect.sys` / `mhyprot2.sys`):**
  * Ngay cả khi vượt qua cửa `0x8FD` (hoặc chạy từ HoYoPlay), phiên bản Genshin Impact hiện đại nạp driver kernel `HoYoKProtect.sys` (KMDF/`WDFLDR.SYS`) qua Service Control Manager (`OpenSCManagerW` / `CreateServiceW` / `StartServiceW`).
  * Trên Wine/Proton cũng như môi trường user-mode emulator, `HoYoKProtect.sys` thất bại với mã NTSTATUS như `0xC0000142` (`STATUS_DLL_INIT_FAILED`) hoặc `0xC0000355` (`STATUS_DRIVER_FAILED_PRIOR_UNLOAD` / lỗi khởi tạo driver) nếu không có hạ tầng kernel thật.
  * **Quy tắc tuân thủ:** Không giả mạo phản hồi anti-cheat, không patch binary, không bypass `HoYoKProtect.sys`. Nếu sau khi sửa toàn bộ Windows API hợp lệ mà game vẫn dừng ở bước nạp `HoYoKProtect.sys`, đó là ranh giới phần cứng/kernel hợp pháp cần báo cáo rõ.

### Nhóm C — HoYoPlay Launcher (`Waiting` 120s & Custom TLS / Winsock Stall) [P0 - Treo UI Launcher]
* **Triệu chứng:** `hyp.exe` + `hyphelper.exe` kẹt ở trạng thái `Waiting` hết `120s` (`3/3` lần test trên Build `639`, `R21.3-MASTER-REPORT.md`).
* **Bằng chứng từ `D:\Vivo\docs\R1818\hyp640-2-full.transport.json` & `R21-NETWORK-DIAGNOSIS.md`:**
  * WinHTTP & DNS hoạt động bình thường (`dns` `0–40 ms`, `winhttp_tls` `8–165 ms`, HTTP 200 tới `sg-downloader-api.hoyoverse.com`).
  * Nhưng HoYoPlay dùng **Custom TLS chạy thẳng trên Winsock** (`0` event `[R21CERT]`).
  * Trong `hyp640-2-full.transport.json`, có **58/70 socket** (`23189/*` và `23330/*`) lặp lại y hệt một kịch bản:
    * `connect` -> `connect_return` (`115` / `WSAEWOULDBLOCK`) -> `connected (0)`
    * `send` đúng **`517` byte** (TLS `ClientHello`)
    * `recv` đúng **`4023` byte** (hoặc `2840 + 1183 = 4023` byte — tương ứng TLS `ServerHello` + `Certificate` chain)
    * **Đứng im hoàn toàn ~`29.993s` (`quiet_ms: 29893..29997`) rồi `close`!**
  * Trong khi đó, chỉ 3 socket (`23189/1`, `23189/2`, `23189/5`) nhận `3544` byte rồi gửi tiếp `64` + `325..352` byte (`ClientKeyExchange` / `Finished`) và giao tiếp bình thường!
* **Nguyên nhân gốc (2 giả thuyết cần xác nhận bằng trace Winsock/Crypto):**
  1. **Verify Certificate Chain thất bại âm thầm trong stack TLS của Qt/Chromium/BoringSSL** với chứng chỉ `4023` byte (khác endpoint `3544` byte): thiếu hàm Windows CryptoAPI (`CertGetCertificateChain`, `CertVerifyCertificateChainPolicy`, `CryptQueryObject`) hoặc thiếu Root CA trong store hệ thống, khiến client ngưng gửi `ClientKeyExchange` hoặc kẹt ở bước kiểm tra OCSP/CRL.
  2. **Mất tín hiệu đánh thức I/O (`WSAEnumNetworkEvents` / `WSAEventSelect` / `select` / IOCP)** sau khi nhận mảnh `2840 + 1183` byte (`182–203` lần `WSAEWOULDBLOCK = 10035` được ghi nhận trong `R21-NETWORK-DIAGNOSIS.md`).

### Nhóm D — SCM / Dịch vụ Hệ thống (`1060`) & Cross-Process RPC [P1 - Ảnh hưởng Launcher/Installer/Anti-Cheat Loader]
* **Bằng chứng (`R21.2-SERVICES.md`, `R21.3-MASTER-REPORT.md`):**
  * Chế độ `Full Driver` vẫn trả lỗi `1060` (`ERROR_SERVICE_DOES_NOT_EXIST`) cho 6 dịch vụ nền tảng Windows: `RpcSs`, `RpcEptMapper`, `nsi`, `Dnscache`, `BFE`, `mpssvc`.
  * Có 5 mục SCM báo trạng thái `1` (`SERVICE_STOPPED`), và chưa có cross-process `RpcSs` broker đầy đủ.
  * Hệ quả: Bất kỳ thành phần nào của launcher hoặc game dùng WMI, COM out-of-proc, RPC endpoint mapper, hoặc `OpenServiceW("Dnscache"/"BFE"/"RpcSs")` đều thất bại hoặc timeout.

### Nhóm E — Media Foundation DLLs (`Error 126`) [P2 - Chặn Cutscene / Launcher Video]
* **Bằng chứng (`R21.3-MEDIA.md`):**
  * `QA657` (`MFCreateSourceReaderFromURL` H.264 baseline) đã pass, nhưng `LoadLibrary("msmpeg2vdec.dll")` và `LoadLibrary("msvproc.dll")` vẫn trả lỗi `126` (`ERROR_MOD_NOT_FOUND`).
  * Cutscene / video intro trong Unity hoặc launcher WebView/QtMultimedia có thể crash hoặc treo đen màn hình khi gọi trực tiếp các DLL giải mã này.

### Nhóm F — Graphics (`D3D11 FL11_1` `0x887A0004`) & KMDF (`WdfIoTarget`) [P1/P2 - Giai đoạn Render & Driver]
* **D3D11 / Vulkan (`R21.4-D3D11-FL111-CONFORMANCE.md`, `R21.4-VULKAN-CAPABILITIES.md`):**
  * GPU Mali-G1-Ultra báo `d3d11_missing=0x02` (thiếu `vertexPipelineStoresAndAtomics`) và `d3d11_forced_samples=0x1f`, nên **chỉ đạt `D3D_FEATURE_LEVEL_11_0`**, yêu cầu `FL11_1` trả `0x887A0004` (`DXGI_ERROR_UNSUPPORTED`).
  * Đường compute giả lập UAV hiện chỉ phủ `Draw`/`DrawInstanced` point list (không PS/depth/RT), thiếu `DrawIndexed*`, `Draw*Indirect`, `GS`/`HS`/`DS`.
* **KMDF (`R21-NT-KERNEL-KMDF.md`):**
  * `nt_driver_wdf.c` mới có 10 hàm `WdfIoTarget` cho thiết bị WDM tự tạo; thiếu target theo tên/thiết bị ngoài, thiếu chuyển tiếp IRP đầy đủ, PnP và trạng thái nguồn D0/D3.

---

## 3. Phân tích Nguyên nhân Gốc (5 Whys & Causal Chain + INVERSION)

### 3.1. Chuỗi nhân quả `0x8FD` (`GenshinImpact.exe` Direct)

```
[App khởi tạo] ──► Load 17 DLL, đọc cert PE, mở 2 socket 443 (nhận >30 KB OK)
       │
       ▼
[Anti-debug / Integrity check tại ms=343019855]
  Gọi NtSetInformationThread(CurrentThread, ThreadHideFromDebugger=17, NULL, 0)
       │
       ├──► BUG trong engine/nt_thread.c:2671: k==17 là no-op, KHÔNG ghi trạng thái!
       │
       ▼
  Gọi NtQueryInformationThread(CurrentThread, 17, &buf, 1, &ret)
       │
       ├──► BUG trong engine/nt_thread.c:2653: trả về v[0] = 0 (chưa ẩn!)
       │
       ▼
[App kết luận môi trường bất thường / bị gắn hook] ──► exit(0x8FD) tại ms=343019856
```

**5 Whys cho `0x8FD`:**
1. *Tại sao game thoát ở giây thứ 3–4 với mã `0x8FD`?* Vì hàm kiểm tra bảo vệ tự thoát ngay sau lệnh `NtQueryInformationThread(class=17)`.
2. *Tại sao lệnh `NtQueryInformationThread(17)` lại khiến game thoát?* Vì nó trả về `0` (`FALSE`) thay vì `1` (`TRUE`) sau khi luồng vừa yêu cầu ẩn khỏi debugger.
3. *Tại sao nó trả về `0`?* Vì `NtQueryInformationThread` trong `nt_thread.c:2653` đọc từ mảng `u64 v[6] = { 0 }` mà không đọc bất kỳ biến thành viên nào của `ThreadObj`.
4. *Tại sao `ThreadObj` không có biến lưu trạng thái này?* Vì `NtSetInformationThread` (`nt_thread.c:2671`) chỉ liệt kê `k != 17` để khỏi trả lỗi `ST_CLASS`, biến `ThreadHideFromDebugger` thành một stub rỗng.
5. *Tại sao khi qua được `0x8FD` game vẫn có thể gặp blocker tiếp theo?* Vì chưa có Windows PC baseline để biết tham số/quyền cần thiết khi chạy thẳng `.exe`, và sau bước stub này game sẽ tiến tới nạp UnityPlayer + `HoYoKProtect.sys`.

### 3.2. INVERSION — "Làm thế nào để kế hoạch sửa lỗi này THẤT BẠI?" (Bắt buộc >= 3 điểm có bằng chứng)

1. **Bẫy 1: Nhầm `0x8FD` là lỗi D3D11 hoặc thiếu DLL, lao vào sửa Graphics/Media trước.**
   * *Bằng chứng:* `game639-2-full.log` và `R21-GAME-COMPATIBILITY.md` chứng minh `GenshinImpact.exe` mới nạp `17` DLL (`LoadLibraryExW=17`) và chưa hề chạm tới D3D11 hay `UnityPlayer.dll` trước khi exit `0x8FD`. Sửa `D3D11 FL11_1` hay `msmpeg2vdec.dll` **không giúp game sống thêm 1 ms nào**.
2. **Bẫy 2: Sửa `NtQueryInformationThread(17)` bằng cách luôn hardcode trả về `1`.**
   * *Bằng chứng:* Theo chuẩn Windows NT (và bộ test Wine/ntdll), một luồng **chưa từng** gọi `NtSetInformationThread(ThreadHideFromDebugger)` thì `NtQueryInformationThread(17)` **bắt buộc phải trả `0`**; đồng thời nếu gọi `NtSetInformationThread(17)` với `Length != 0` hoặc `Buffer != NULL` thì phải trả `0xC0000004` (`STATUS_INFO_LENGTH_MISMATCH`). Nếu hardcode luôn trả `1`, app kiểm tra sanity check trước khi set sẽ phát hiện giả mạo ngay lập tức!
3. **Bẫy 3: Tập trung vào WinHTTP mà bỏ quên Custom TLS trên Winsock ở HoYoPlay.**
   * *Bằng chứng:* `R21-NETWORK-DIAGNOSIS.md` và `hyp640-2-full.transport.json` cho thấy WinHTTP pass 100% (`8–165 ms`), nhưng HoYoPlay có `0` event `[R21CERT]` và `58/70` socket kẹt đúng `~29.993s` sau khi nhận `4023` byte qua Winsock thô (`send 517` -> `recv 4023`). Không trace được lý do client im lặng sau `4023` byte thì HoYoPlay vẫn treo `Waiting 120s` mãi mãi.

---

## 4. Kế hoạch Sửa lỗi & Thứ tự Thực thi (Fix Plan + RICE + Stop Gates)

### 4.1. Bảng xếp hạng ưu tiên RICE

| Hạng | Hạng mục sửa | Reach | Impact (1-5) | Confidence | Effort (tuần) | Điểm RICE | Ghi chú |
|---|---|---|---|---|---|---|---|
| **1** | **Sửa `ThreadHideFromDebugger` (`17`) trong `nt_thread.c`** | 100 | 5 | 95% | 0.1 | **4750** | Chặn trực tiếp lỗi `0x8FD` ở giây thứ 3; ~15 dòng C. |
| **2** | **Chạy Windows PC Baseline cho `GenshinImpact.exe` direct** | 100 | 4 | 90% | 0.1 | **3600** | Xác nhận `0x8FD` trên Windows thật khi chạy không tham số/không admin. |
| **3** | **Trace & sửa kẹt `517 -> 4023 -> 30s idle` của HoYoPlay** | 90 | 5 | 80% | 0.5 | **720** | So sánh cert store (`CertGetCertificateChain`) vs `WSAEnumNetworkEvents`/`10035`. |
| **4** | **Đăng ký 6 service cốt lõi (`RpcSs`, `nsi`, `Dnscache`, `BFE`, `mpssvc`, `RpcEptMapper`)** | 80 | 4 | 85% | 0.5 | **544** | Dứt điểm lỗi `1060` trên `Full Driver`. |
| **5** | **Bổ sung `msmpeg2vdec.dll` & `msvproc.dll` (tránh error `126`)** | 50 | 3 | 85% | 0.5 | **255** | Cần cho cutscene & Qt/WebView media của HoYoPlay/game. |
| **6** | **Hoàn thiện `D3D11 FL11_1` (`DrawIndexed*`/`Indirect`) & KMDF PnP/Power** | 60 | 4 | 70% | 2.0 | **84** | Quan trọng cho render/game sau khi qua giai đoạn init. |

### 4.2. Chi tiết kỹ thuật & Bản sửa đề xuất (Spec)

#### Bước 1 (P0): Sửa đúng chuẩn Windows NT cho `ThreadHideFromDebugger` (`engine/nt_thread.c`)
* **Tại `ThreadObj` (`engine/nt_thread.c:224-256`):** Thêm trường trạng thái per-thread:
  ```c
  bool hide_from_debugger;
  ```
* **Tại `NtSetInformationThread` (`engine/nt_thread.c:2666-2674`):**
  * Khi `k == 17` (`ThreadHideFromDebugger`):
    * Kiểm tra chuẩn NT: nếu `U32(3) != 0` (`ThreadInformationLength != 0`) hoặc `arg(c, 2) != 0` (`ThreadInformation != NULL`), trả `0xC0000004` (`STATUS_INFO_LENGTH_MISMATCH`).
    * Ngược lại, đặt `o->hide_from_debugger = true;` (một chiều, không thể tắt lại theo hành vi Windows NT).
* **Tại `NtQueryInformationThread` (`engine/nt_thread.c:2653`):**
  * Khi `k == 17`:
    ```c
    case 17: n = 1; v[0] = o->hide_from_debugger ? 1 : 0; break;
    case 16: n = 4; break; // ThreadIsIoPending
    ```
  * *Lưu ý:* Kiểm tra `U32(3) != n` -> trả `0xC0000004` vẫn giữ nguyên (khớp đúng hành vi probe `thread_query_size` ở line `363` của log!).

#### Bước 2 (P0): Xác minh Windows PC Baseline & Chốt Stop Gate
1. Chạy `GenshinImpact.exe` trực tiếp trên Windows PC (có và không có admin, có và không có HoYoPlay args) để ghi nhận exit code đối chứng.
2. Build lại Vigil-Engine với bản sửa `nt_thread.c` ở Bước 1, chạy lại `GenshinImpact.exe` và đối chiếu log `[R182]` / `[R186]`.
3. **Stop Gate Anti-Cheat:** Nếu sau khi vượt qua `NtQueryInformationThread(17)` mà game nạp tới `HoYoKProtect.sys` và dừng do kernel anti-cheat yêu cầu driver thật không thể chạy trong user-mode sandbox, **dừng lại và báo cáo trung thực** — tuyệt đối không spoof driver anti-cheat.

#### Bước 3 (P0): Giải mã & Sửa kẹt Custom TLS `517 -> 4023 -> 30s idle` của HoYoPlay
1. Bật log chi tiết cho `hyp.exe` (`23189`) và `hyphelper.exe` (`23330`) tại 2 điểm ngay sau `recv` `4023` byte:
   * Các lời gọi **CryptoAPI / Cert Store** (`CertOpenStore`, `CertGetCertificateChain`, `CertVerifyCertificateChainPolicy`, `CryptQueryObject`).
   * Các lời gọi **Winsock polling/async** (`WSAEventSelect`, `WSAEnumNetworkEvents`, `select`, `WSARecv`, `ioctlsocket(FIONREAD)`) khi trả `10035` (`WSAEWOULDBLOCK`).
2. So sánh sự khác biệt giữa gói `3544` byte (thành công trên `23189/1,2,5`) và gói `4023` byte (treo `29.993s` trên 58 socket):
   * Nếu thiếu hàm kiểm tra chuỗi chứng chỉ hoặc thiếu Root CA tương ứng -> bổ sung API Crypto/Store chuẩn Windows.
   * Nếu `WSAEnumNetworkEvents` / `select` không báo `FD_READ` hoặc `FD_WRITE` lại sau khi đọc hết `2840 + 1183` byte -> sửa state machine thông báo socket trong tầng Winsock/AFD.

#### Bước 4 (P1): Đóng các lỗ hổng SCM (`1060`), Media (`126`), và D3D11/KMDF
* **Services (`R21.2-SERVICES.md`):** Đăng ký trạng thái tối thiểu hợp lệ trong SCM registry/table cho 6 service (`RpcSs`, `RpcEptMapper`, `nsi`, `Dnscache`, `BFE`, `mpssvc`) và hoàn thiện `RpcSs` broker cho các lời gọi `OpenServiceW` / RPC cơ bản.
* **Media (`R21.3-MEDIA.md`):** Cung cấp stub/shim hợp chuẩn cho `msmpeg2vdec.dll` và `msvproc.dll` (tránh lỗi `LoadLibrary` `126`) đồng bộ với đường `MFCreateSourceReaderFromURL` đã pass `QA657`.
* **Graphics (`R21.4-D3D11-FL111-CONFORMANCE.md`, `R21.4-VULKAN-CAPABILITIES.md`):** Xử lý đúng khả năng Mali-G1-Ultra (báo chuẩn `FL11_0` khi thiếu `vertexPipelineStoresAndAtomics`, không giả mạo bit cap) và mở rộng compute/indirect path cho `DrawIndexed*` / `Indirect` ở giai đoạn sau.

---

## 5. Phân tích Đa chiều (UC5 Multi-Viewpoint) & Maturity Ladder

### 5.1. Đa chiều (4 góc nhìn)

| Góc nhìn | Đánh giá hiện trạng | Hành động ưu tiên |
|---|---|---|
| **Runtime / NT Kernel** | Rất sát thực tế nhưng `nt_thread.c` bỏ quên trạng thái boolean của `ThreadHideFromDebugger`, gây chết oan ở `3.0s`. | Lưu trạng thái `hide_from_debugger` trên `ThreadObj` + kiểm tra `Length == 0`. |
| **Networking / TLS** | WinHTTP sạch (`8–165 ms`), nhưng Custom TLS trên Winsock của HoYoPlay kẹt `~30s` sau `ServerHello+Cert` (`4023` B). | Trace CryptoAPI + Winsock `WSAEWOULDBLOCK` trên các socket `4023` B. |
| **Anti-Cheat / Compliance** | Chưa chạm tới `HoYoKProtect.sys` vì đã rớt từ `0x8FD`. | Tuyệt đối không bypass; tách bạch rạch ròi lỗi NT API (`0x8FD`) với rào cản kernel driver. |
| **QA / Verification** | Đã có telemetry rất tốt (`game639-2-full.log`, `hyp640-2-full.transport.json`), nhưng thiếu Windows PC baseline cho direct `.exe`. | Chạy bổ sung 1 baseline trực tiếp trên Windows PC để khóa giả thuyết. |

### 5.2. Maturity Ladder (Mức trưởng thành tương thích Genshin/HoYoPlay)

* **L1 — Process Boot & Init (Hiện tại ở đây):** Nạp `17` DLL, mở 2 socket `443`, gãy tại `0x8FD` (`NtQueryInformationThread(17)`).
* **L2 — User-mode Runtime & Launcher Ready (Mục tiêu ngắn hạn):** Sửa `ThreadHideFromDebugger`, thông suốt Custom TLS của HoYoPlay (`hyp.exe`), đóng lỗi SCM `1060`.
* **L3 — Anti-Cheat Boundary Evaluation:** Tiến tới điểm nạp `UnityPlayer.dll` và `HoYoKProtect.sys`; đánh giá ranh giới kernel hợp pháp.
* **L4 — D3D11 / Media Rendering:** Hoàn thiện `DrawIndexed*`, `msmpeg2vdec.dll`, `FL11_0`/`FL11_1` conformance trên Mali-G1-Ultra.
* **L5 — Full Playable Parity:** Ổn định dài hạn (không còn trong phạm vi nếu `HoYoKProtect.sys` chặn ở L3).

---

## 6. Synthesis Diagram (UC1 — Bản đồ Sửa lỗi Tổng thể)

```
┌───────────────────────────────────────────────────────────────────────────┐
│                    MỤC TIÊU: KHẮC PHỤC LỖI GENSHIN & HOYOPLAY              │
└───────────────────────────────┬───────────────────────────────────────────┘
                                │
        ┌───────────────────────┴───────────────────────┐
        ▼                                               ▼
[LUỒNG 1: GENSHIN DIRECT (0x8FD)]               [LUỒNG 2: HOYOPLAY (Waiting 120s)]
  1. Sửa nt_thread.c (P0):                        1. Trace sau recv 4023 B (P0):
     • ThreadObj.hide_from_debugger                  • CryptoAPI Cert Chain
     • NtSetInformationThread(17)                    • WSAEnumNetworkEvents / 10035
  2. Chạy Windows PC Baseline (P0)                2. Sửa SCM 6 service lỗi 1060 (P1)
  3. Kiểm tra lại -> Đạt tới Unity/AC             3. Bổ sung msmpeg2vdec/msvproc (P2)
        │
        ▼
 [STOP GATE: HoYoKProtect.sys]
  • KHÔNG bypass / spoof anti-cheat
  • Nếu kernel driver chặn -> Báo cáo dừng
```

---

## 7. Nguồn Tham khảo & Bằng chứng (Citation Mandate)

1. **Telemetry & Log nội bộ (quan sát trực tiếp):**
   * `D:\Vivo\docs\R1818\game639-2-full.log` (lines `11`, `16`, `54-238`, `363-368`, `386-395`)
   * `D:\Vivo\docs\R1818\hyp640-2-full.transport.json` (`58` socket `quiet_after_rx` `~29.993s`, `send 517` -> `recv 4023`)
   * `D:\Vivo\codex-genshin.log` (Build `579`, VC++ `14.38.33130` x64, exit `0x901` sau `4.808s`)
2. **Mã nguồn & Báo cáo Vigil-Engine:**
   * `D:\Vivo\Vigil-Engine-R18-IPC\engine\nt_thread.c` (`ThreadObj` lines `224-256`, `NtQueryInformationThread` `2645-2665`, `NtSetInformationThread` `2666-2674`)
   * `D:\Vivo\Vigil-Engine-R18-IPC\docs\R21.3-MASTER-REPORT.md`, `R21-GAME-COMPATIBILITY.md`, `R21-NETWORK-DIAGNOSIS.md`, `R21.2-SERVICES.md`, `R21.3-MEDIA.md`, `R21.4-D3D11-FL111-CONFORMANCE.md`, `R21.4-VULKAN-CAPABILITIES.md`, `R21-NT-KERNEL-KMDF.md`
3. **Tài liệu kỹ thuật & Cộng đồng bên ngoài:**
   * *Microsoft Learn / Windows NT Internals*: `NtSetInformationThread` & `ThreadHideFromDebugger` (`0x11`) — yêu cầu `ThreadInformationLength == 0` và `ThreadInformation == NULL`, trả `STATUS_INFO_LENGTH_MISMATCH` (`0xC0000004`) nếu sai độ dài; `NtQueryInformationThread(0x11)` trả `BOOLEAN` (`1 byte`).
   * *Wine / Proton Compatibility Reports*: Genshin Impact `HoYoKProtect.sys` / `mhyprot2.sys` và các lỗi `0x8FD` / `0x901` / `0xC0000142` liên quan đến khởi tạo môi trường / anti-cheat kernel driver khi chạy ngoài Windows chuẩn.

---

## 8. Document Lineage & Token/Scope Summary

| Phiên bản | Tài liệu | Trạng thái |
|---|---|---|
| v1 | `RCA-v1-Genshin-0x8FD-And-HoYoPlay-Fix-Plan_gemini.md` (tài liệu này) | ✅ Hiện hành |

* **Phạm vi kiểm tra:** Đọc log `game639-2-full.log`, `hyp640-2-full.transport.json`, `codex-genshin.log`, hệ thống báo cáo `R18`–`R21.4`, và kiểm tra trực tiếp `engine/nt_thread.c`. Không chỉnh sửa mã nguồn hay can thiệp thiết bị đang chạy.
