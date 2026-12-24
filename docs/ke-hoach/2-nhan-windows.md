# Chương 2: Nhân Windows (mọi thứ nằm dưới hệ thống cửa sổ)

- **Gồm:** tiến trình, đồng bộ, giờ, tệp, registry, bộ nạp DLL, ntdll, ngoại lệ, thư viện C, mã hoá, COM, dịch vụ, bộ cài, .NET, tầng 32 bit cho API, ngôn ngữ và hộp cát. Cửa sổ, tiếng, tay cầm, mạng nằm ở chương 4; lệnh máy và JIT ở chương 1.
- **Hiện trạng:** đủ cho EXE thử chạy một mình. Danh sách `docs/do-phu/` cho thấy kernel32 có 839 trên 1.617 hàm, ntdll 152 trên 2.336, advapi32 108 trên 868, ole32 32 trên 527, oleaut32 9 trên 413. userenv, powrprof, wtsapi32, rpcrt4, setupapi, cfgmgr32, dbghelp, propsys, crypt32, ncrypt chưa có hàm nào ở đúng tên DLL.
- **Cách chọn việc:** không đuổi theo con số phủ. Một hàm chỉ được viết khi thuộc một nhóm có chương trình thật cần, có bài thử, và ghi rõ nhóm nào cố ý bỏ (bảng cuối chương).
- **Nối với chương khác:** heap, bảng trang, section và trang canh nằm ở MEM-02 tới MEM-09; giá của lời gọi API ở CPU-27; khung đối tượng COM viết bằng C ở SND-03; hộp thoại tệp và phần lớn shell32 ở GUI-18; bảng ổ đĩa ở AND-19. Chương này không ghi lại các việc đó.
- **Thứ tự làm:** M1 lo tiến trình con, giờ, đóng tiến trình, hộp cát. M2 mở đường cho DXVK bằng luật ghi đè DLL. M3 là phần lớn nhất: tệp, registry, bộ nạp, ntdll, ngoại lệ, thư viện C, mã hoá, COM. M5 chốt ranh giới với bảo vệ bản quyền, M6 gọt các hàm Windows nóng theo số đo. M7 mở bề rộng: 32 bit, bộ cài, .NET, dịch vụ.
- **Rủi ro 1:** ngoại lệ và tệp EXE dựng bằng trình dịch của Microsoft. Engine mới chỉ thử với mingw và Go; gần như mọi game thương mại dùng MSVC (NT-21, NT-22).
- **Rủi ro 2:** hai lớp khóa chung của engine (`slot_mu` cho bảng handle, `big` cho mọi đối tượng chờ) có thể thành nút cổ chai khi game chạy nhiều luồng (NT-04).
- **Rủi ro 3:** giới hạn của Android với app thường: bộ lọc lệnh gọi nhân, số tiến trình con, quyền tệp. Phần này chưa kiểm trên máy thật (NT-01, NT-08, NT-37, và AND-08, AND-11).

## A. Tiến trình, đồng bộ, giờ

### NT-01 · Tiến trình con và trao đổi giữa tiến trình
Mốc: M1 | Cỡ: L | Mức: bắt buộc | Cần trước: không
- **Vì sao:** trình khởi chạy mở EXE game, UnityCrashHandler64, bộ cài mở bộ cài con. `CreateProcess` hiện trả lỗi 50, `system()` chỉ hiểu vài lệnh, mã thoát bị cắt còn 8 bit.
- **Làm:** tệp mới `engine/nt_proc.c` (phía chương trình) và `engine/moigioi.c` (tiến trình môi giới, một cho mỗi ổ C:).
  - Mỗi tiến trình Windows là một tiến trình của máy, tạo bằng `posix_spawn` chính tệp `vigil-run`. Không `fork` rồi chạy tiếp, vì engine nhiều luồng và khóa đang giữ sẽ kẹt trong bản con. Trên Android dùng đường tiến trình sạch của AND-06; chỉ chương trình đầu tiên nằm trong `EngineActivity` (AND-05).
  - Môi giới nghe ở socket Unix kiểu gói, kiểm `SO_PEERCRED` cùng uid. Nó giữ bảng tiến trình: PID Windows riêng (bội của 4, không dùng `getpid`), pid của máy, PID mẹ, đường dẫn, mã thoát 32 bit, trạng thái.
  - Gói khởi động gửi qua một fd: đường dẫn EXE, dòng lệnh nguyên văn, môi trường, thư mục hiện tại, `STARTUPINFO`, cờ tạo, và danh sách handle thừa kế. Mỗi dòng của danh sách là {số handle, loại, quyền, fd hoặc số hiệu đối tượng chung}. Handle trong tiến trình con phải mang đúng số cũ.
  - `STARTUPINFOEX`: `UpdateProcThreadAttribute` phải cất thật danh sách `HANDLE_LIST` và `PARENT_PROCESS`; hiện chỉ trả 1.
  - `CREATE_SUSPENDED`: con nạp xong DLL thì đứng ở điểm vào, chờ `ResumeThread` của mẹ gửi qua môi giới.
  - Kết thúc: ghi mã 32 bit vào trang nhớ chung rồi mới `_exit`. Môi giới biết con chết nhờ socket đứt, nên con bị nhân giết vẫn có mã (0xC0000005 hay số tín hiệu đổi sang NTSTATUS).
  - Chờ tiến trình: đối tượng `OBJ_PROCESS` có trạng thái thật, gắn vào `wait_objs`. `GetExitCodeProcess`, `TerminateProcess`, `OpenProcess`, `GetProcessTimes` nhận tiến trình khác.
  - Tách dòng lệnh khi `lpApplicationName` là NULL: thử lần lượt "C:\Program", "C:\Program Files\a.exe" như Windows.
- **Đạt khi:** `guest/tientrinh.c` mới: mẹ mở 20 con, mỗi con đọc stdin qua ống thừa kế, trả mã 0x12345678, mẹ nhận đúng cả 20; con tự gây lỗi bộ nhớ thì mẹ thấy 0xC0000005; giết môi giới thì mọi con dừng trong 1 giây.
- **Lùi:** Android 12 trở lên có thể giết bớt tiến trình con (AND-11, chưa kiểm con số từng máy). Khi đó giới hạn số con cùng sống và báo rõ con nào bị máy giết.

### NT-02 · Đối tượng chung và ống có tên giữa các tiến trình
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: NT-01
- **Vì sao:** khóa "chỉ mở một bản", trình khởi chạy nói chuyện với game, trình duyệt nhúng trong trình khởi chạy, Unreal có tiến trình phụ biên dịch shader.
- **Làm:**
  - Vùng nhớ chung `memfd` do môi giới tạo, chia ô 64 byte: loại, số lượt giữ, từ trạng thái, khóa, hàng chờ. Futex dùng bản không PRIVATE. Khóa chịu được chủ chết là khóa chung với GUI-10, viết một lần.
  - Đối tượng riêng vẫn đi đường nhanh trong tiến trình. Chỉ nâng lên ô chung khi nó có tên, được thừa kế, hoặc được `DuplicateHandle` sang tiến trình khác. Việc nâng làm dưới khóa của đối tượng, người đang chờ được gọi dậy để chờ lại ở chỗ mới.
  - Chờ nhiều đối tượng: mỗi luồng có một futex riêng trong vùng chung, giống `Waiter` hiện nay. Không dựa vào `futex_waitv`, vì nhân của nhiều điện thoại chưa có.
  - Tiến trình chết giữa chừng: khóa trong ô ghi số luồng của máy; môi giới quét ô của tiến trình chết, nhả khóa, đánh dấu mutex bị bỏ rơi (WAIT_ABANDONED), bớt lượt giữ.
  - Tên: thư mục `Local\`, `Global\`, `Session\1\`, không gian tên riêng (`CreatePrivateNamespace`). Trùng tên khác loại trả ERROR_INVALID_HANDLE. Hiện `Local\` và `Global\` bị coi là một.
  - `CreateFileMapping` có tên truyền `memfd` qua môi giới, phần ánh xạ theo MEM-08. `DuplicateHandle` hai chiều. `ReadProcessMemory`, `WriteProcessMemory`, `VirtualAllocEx`, `CreateRemoteThread` cho tiến trình khác đi qua một luồng phục vụ nhỏ trong tiến trình đích, chỉ giữa các tiến trình cùng môi giới.
  - Ống có tên: tên ở môi giới, mỗi kết nối là một cặp socket. Kiểu thông điệp dùng dòng byte có đầu 4 byte độ dài, để thông điệp lớn không bị giới hạn bộ đệm gói. Đủ `ConnectNamedPipe`, `WaitNamedPipe`, `PeekNamedPipe` có xem trước nội dung, `TransactNamedPipe`, `CallNamedPipe`, `DisconnectNamedPipe`, `GetNamedPipeInfo`, `GetNamedPipeClientProcessId`, `ImpersonateNamedPipeClient` (không đổi gì). Mailslot làm trên cùng nền.
- **Đạt khi:** `guest/chung.c`: hai tiến trình chuyền event 100.000 lượt không mất lượt nào; giết bên giữ mutex thì bên kia nhận WAIT_ABANDONED; ống thông điệp 1 MB nguyên vẹn; chạy 1.000 vòng với bên con bị giết ngẫu nhiên mà không ai treo.
- **Lùi:** đường chờ chung quá phức tạp thì để môi giới làm trọng tài cho mọi lần chờ chung, chậm hơn nhưng đúng.

### NT-03 · Nhóm việc (job), gỡ lỗi và soi tiến trình khác
Mốc: M7 | Cỡ: L | Mức: nên | Cần trước: NT-02
- **Vì sao:** trình duyệt nhúng (CEF) và nhiều trình khởi chạy đặt con vào job để con chết theo; công cụ phát triển cần API gỡ lỗi. Job hiện chỉ là vỏ rỗng.
- **Làm:** bảng job ở môi giới: `KILL_ON_JOB_CLOSE`, giới hạn số tiến trình, thống kê, cổng hoàn tất báo con mở và đóng, job lồng nhau, `IsProcessInJob` thật.
  - `CreateToolhelp32Snapshot`, `EnumProcesses`, `NtQuerySystemInformation` lớp 5 liệt kê mọi tiến trình của môi giới, không lộ tiến trình Android.
  - `DebugActiveProcess`, `WaitForDebugEvent`, `ContinueDebugEvent`, `DEBUG_PROCESS`: tiến trình đích gửi sự kiện qua môi giới rồi đứng chờ. Cờ bước từng lệnh và điểm dừng phần cứng do CPU-07 và CPU-17 lo.
  - `CreateProcessAsUser`, `CreateProcessWithToken`: chạy như `CreateProcess`, giữ mức tin cậy ghi trong token.
- **Đạt khi:** `guest/job.c`: đóng handle job thì 5 cháu chết hết; một trình gỡ lỗi nhỏ đặt điểm dừng ở `main` của EXE khác và đọc đúng thanh ghi.

### NT-04 · Đường nhanh cho handle, chờ, pool luồng và cổng hoàn tất
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: CPU-01
- **Vì sao:** `handle_get` khóa `slot_mu` ở mọi lời gọi có handle, mọi `SetEvent` và mọi lượt chờ khóa `big`. Elden Ring có một luồng chính và 7 luồng phụ đánh thức nhau liên tục. Bản đo của Vigil PC cho thấy ntdll và nhân chiếm 10,2% CPU.
- **Làm:**
  - Bảng handle hai tầng, tầng dưới là khối 256 ô cấp một lần và không dời chỗ (bỏ `realloc`). Mỗi ô có một bit khóa ngay trong con trỏ; lấy tham chiếu chỉ chiếm bit đó.
  - Event, semaphore, mutex: trạng thái là một từ nguyên tử có bit "có người chờ". Không ai chờ thì `SetEvent`, `ReleaseSemaphore`, chờ một đối tượng đang sẵn sàng đều không khóa.
  - Có người chờ thì khóa từng đối tượng, chờ nhiều thì khóa theo thứ tự địa chỉ. Giữ thứ tự tới trước. `big` chỉ còn cho danh sách luồng.
  - Pool: ba mức ưu tiên callback, `TpAllocWork` và các hàm `Tp*` của ntdll trỏ vào cùng mã, pool riêng tôn trọng số luồng tối thiểu và tối đa (nay bỏ qua), nhiều lượt `RegisterWait` gộp vào một luồng chờ 64 đối tượng (nay mỗi lượt một luồng).
  - Thêm `CreateThreadpoolIo`, `StartThreadpoolIo`, `CancelThreadpoolIo`, `WaitForThreadpoolIoCallbacks`, `CloseThreadpoolIo`, `BindIoCompletionCallback`.
  - Cổng hoàn tất: gọi dậy luồng vào chờ sau cùng, giới hạn số luồng chạy cùng lúc, gói tin lấy từ kho sẵn thay vì `malloc`, đóng cổng khi đang chờ trả lỗi 735, bản Ex chờ được APC.
  - `InitializeSynchronizationBarrier`, `EnterSynchronizationBarrier`, `NtWaitForKeyedEvent`, `NtAlertThreadByThreadId`, `NtWaitForAlertByThreadId`.
  - Công tắc `VIGIL_WAIT=cu` quay về đường khóa chung để so.
- **Đạt khi:** bài `threads.exe` vẫn đạt; bài mới 8 luồng, mỗi cặp chuyền event 1 triệu lượt, tổng thời gian ngắn hơn đường cũ ít nhất ba lần trên máy ARM64 thật; công cụ dò tranh chấp không báo lỗi trong 10 phút.

### NT-05 · Ưu tiên, nhân CPU và sơ đồ máy
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: CPU-01
- **Vì sao:** game hỏi số nhân để chia việc và đặt ưu tiên cho luồng vẽ, luồng tiếng. Đo ở Vigil PC: 7 luồng phụ nằm 59% thời gian ở nhân nhỏ.
- **Làm:**
  - Ưu tiên thật = lớp tiến trình (`SetPriorityClass`, nay chỉ ghi nhớ) cộng mức luồng, đổi thành `nice` theo một bảng. TIME_CRITICAL và lớp tiếng của avrt xuống `nice` thấp nhất mà app được phép. Hỏi trước bằng `getrlimit(RLIMIT_NICE)`.
  - Sơ đồ: `GetLogicalProcessorInformationEx`, `GetSystemCpuSetInformation` (nay báo không hỗ trợ) và CPUID của CPU-11 phải khớp nhau, có cỡ L1, L2, L3 thật khi đọc được. Mặc định báo mọi nhân cùng loại, vì vài game xử lý sai chip lai. Công tắc `VIGIL_NHAN_LAI` điền `EfficiencyClass` từ `cpu_capacity` cho game biết dùng.
  - Ghim nhân: mặc định là gợi ý. Hai luồng game ghim vào hai nhân khác nhau thì engine giữ chúng khác nhân, nhưng không bắt chạy ở nhân yếu. Công tắc `VIGIL_GHIM=tat|goi-y|dung`. `SetThreadIdealProcessor` trả đúng giá trị cũ, `GetProcessAffinityMask` và `GetThreadGroupAffinity` khớp nhau.
  - `SetThreadInformation` lớp EcoQoS và lớp ưu tiên bộ nhớ, `SetProcessInformation` lớp tiết kiệm điện: nhận, đổi sang `nice` cao hơn.
  - `FlushProcessWriteBuffers` chuyển sang `membarrier` kiểu riêng tiến trình; bản đang dùng là kiểu toàn máy, chậm. Máy không cho gọi thì lùi theo AND-08.
  - Đưa vai trò luồng (vẽ, tiếng, phụ) cho AND-16 qua một hàm `luong_vai_tro(tid)`. Tập nhân được phép đổi khi app xuống nền thì ánh xạ lại.
- **Đạt khi:** `guest/nhan.c` in sơ đồ khớp với `/sys/devices/system/cpu` trên ba máy khác nhau; luồng đặt TIME_CRITICAL thức dậy muộn dưới 1 ms ở 99% số lần khi mọi nhân đang bận.

### NT-06 · Đồng hồ và hẹn giờ chính xác
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: CPU-01
- **Vì sao:** vòng game dùng `Sleep(1)`, QPC và hẹn giờ độ phân giải cao để giữ nhịp. Hiện có một lỗi thật: `GetTickCount64` dùng đồng hồ không tính lúc máy ngủ, còn trang 0x7FFE0000 dùng đồng hồ có tính, nên hai số lệch nhau sau khi điện thoại ngủ.
- **Làm:**
  - Một nguồn duy nhất trong `nt_shared.c`: `CNTVCT_EL0` nhân hệ số ra 10 MHz, cộng độ lệch lúc máy ngủ đọc lại khi app trở lại màn hình. QPC, `GetTickCount64`, `QueryInterruptTime`, `timeGetTime`, trang dùng chung và RDTSC (CPU-26) đều suy ra từ đó. `QueryUnbiasedInterruptTime` trừ phần ngủ.
  - `Sleep(1)`: ngủ bằng mốc tuyệt đối. Khi phần còn lại dưới ngưỡng đánh thức của máy (đo lúc khởi động) thì quay ngắn bằng `WFE`. Có công tắc, vì quay tốn điện.
  - `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION`, `NtSetTimerResolution` trả giá trị đang có hiệu lực thật, chu kỳ hẹn giờ không trôi.
  - Danh sách hẹn giờ xếp thẳng (`alarm_insert` đi tuần tự) đổi sang đống nhị phân để chịu được hàng nghìn hẹn giờ.
  - Luồng cập nhật trang 0x7FFE0000 mỗi 1 ms: khóa lại trang sau mỗi 5 giây; không ai đọc nữa thì luồng dừng hẳn.
- **Đạt khi:** `guest/dongho.c`: 10.000 lần `Sleep(1)`, trung vị dưới 1,3 ms và 99% dưới 2 ms trên máy thật; QPC, tick và trang dùng chung lệch nhau dưới 2 ms sau khi máy ngủ 5 phút; QPC không bao giờ lùi giữa các nhân.

### NT-07 · Đóng tiến trình sạch và đúng thứ tự
Mốc: M1 | Cỡ: S | Mức: bắt buộc | Cần trước: không
- **Vì sao:** thoát game mà treo hoặc mất tệp lưu là lỗi người chơi gặp mỗi lần chơi. `process_exit` hiện gọi DllMain đóng trong khi các luồng khác vẫn chạy, nên chúng có thể đụng vào DLL đã đóng.
- **Làm:** theo đúng thứ tự của Windows trong `process_exit`:
  - Dừng hẳn mọi luồng khác của khách ở ranh giới lệnh bằng `poll`. Luồng đang ngủ trong hàm chờ thì đánh thức và giữ lại; luồng của engine (tiếng, hẹn giờ, đọc tệp) dừng nhận việc mới.
  - Khóa mà luồng đã dừng còn giữ (khóa bộ nạp, khóa heap, critical section) được coi là của luồng đang đóng, để DllMain không kẹt. Đây là hành vi thật của Windows.
  - Chạy hàm dọn của FLS, TLS callback, DllMain lý do 0 theo thứ tự ngược lúc nạp, rồi đẩy hết dữ liệu tệp đang treo, đóng tệp có cờ xoá, trả mã 32 bit cho NT-01.
  - `TerminateProcess` bỏ qua mọi bước trên. `ExitProcess` gọi lần hai từ trong DllMain thì kết thúc ngay.
  - Hẹn giờ canh 5 giây: quá giờ thì ghi ngăn xếp luồng đang kẹt rồi thoát cứng. Người dùng bấm "Tắt" trong app đi qua cùng đường, thử đóng cửa sổ trước.
- **Đạt khi:** `guest/dong.c`: 50 luồng đang cấp phát, ghi tệp, giữ khóa khi `main` trả về; 1.000 lần chạy, không lần nào treo, không lỗi bộ nhớ, tệp ghi xong trước lúc thoát còn nguyên.

## B. Tệp

### NT-08 · Vào ra không chờ, không bộ đệm, và DirectStorage
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: NT-04
- **Vì sao:** game thế giới mở nạp dữ liệu bằng OVERLAPPED và cổng hoàn tất. Hiện mọi lần đọc đều làm xong ngay trong `ReadFile`, nên luồng gọi đứng chờ bộ nhớ flash. `CancelIo` là vỏ, `ReadFileEx` trả lỗi, `GetOverlappedResult` bỏ qua tham số chờ.
- **Làm:** tệp mới `engine/nt_io.c`.
  - Tệp mở với OVERLAPPED: thử `preadv2` với `RWF_NOWAIT` trước, dữ liệu có sẵn trong RAM thì xong ngay. Không có thì đặt trạng thái 0x103, đưa vào hàng đợi cho nhóm luồng đọc, trả lỗi 997.
  - Số luồng đọc bắt đầu bằng 4 và đo để chỉnh. Lượt đọc liền nhau trong cùng tệp thì gộp.
  - Báo xong theo đúng thứ tự: ghi số byte, ghi trạng thái, đặt event, bật cờ của đối tượng tệp, gửi gói vào cổng hoặc xếp APC cho `ReadFileEx`. Tôn trọng `SetFileCompletionNotificationModes`.
  - Hủy: `CancelIo`, `CancelIoEx`, `CancelSynchronousIo`. Lượt chưa chạy thì trả 995, lượt đang chạy thì để xong bình thường. Đóng handle khi còn lượt treo thì đối tượng tệp sống tới khi xong.
  - `FILE_FLAG_NO_BUFFERING`: kiểm căn lề 512 hay 4096 theo cỡ sector đã báo, sai thì lỗi 87. Dùng `O_DIRECT` khi hệ tệp nhận và căn 4096, còn lại đọc thường rồi thả bộ đệm bằng `posix_fadvise`.
  - `WRITE_THROUGH`, `SEQUENTIAL_SCAN`, `RANDOM_ACCESS` đổi thành gợi ý của máy. `ReadFileScatter`, `WriteFileGather` dùng `preadv`.
  - Ghi vào trang đang bị bộ dịch canh: giữ cách đi vòng qua bộ đệm của `fd_io`, và báo `code_changed`.
  - `io_uring`: không dùng, vì luật SELinux của Android cấm app gọi (đã đọc ở AND-07). `preadv2` và các lệnh lạ khác đi qua `sys_try` của AND-08.
  - DirectStorage: `dstorage.dll` và `dstoragecore.dll` đi kèm game, chạy như DLL Windows. Phần nhân chỉ cần đọc OVERLAPPED đúng, cổng hoàn tất đúng, và trả lời thật "không có đường tắt" cho câu hỏi về BypassIO và IoRing để nó tự lùi. Giải nén bằng GPU nằm ở chương 3.
- **Đạt khi:** `guest/docghi.c`: 64 lượt đọc treo trên tệp 2 GB, tổng kiểm đúng, luồng gọi không bị giữ quá 1 ms; hủy ngẫu nhiên 10.000 lượt không rò, không treo; tốc độ đọc 64 lượt đạt ít nhất 80% của công cụ đọc gốc trên cùng máy.

### NT-09 · Tra tên không phân biệt hoa thường và báo thay đổi thư mục
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: không
- **Vì sao:** khi tên không khớp nguyên văn, `path_host` mở và đọc hết thư mục ở mỗi cấp. Game hỏi hàng nghìn tệp mod hoặc tệp vá không tồn tại, mỗi lần đều quét lại.
- **Làm:**
  - Bộ nhớ đệm thư mục trong `nt_core.c`, làm chung một lần với AND-22: ở đây lo luật đúng, AND-22 đo và chỉnh trên kho chung. Khóa là (thiết bị, inode, giờ sửa), giá trị là bảng băm tên đã gập hoa thường sang tên thật. Gập bằng bảng `up_delta`, cùng luật với NTFS.
  - Mỗi lần tra chỉ `stat` thư mục để so giờ sửa, nên đúng cả khi tiến trình khác đổi tệp. Giờ sửa mới hơn 20 ms thì chưa tin, đọc lại, vì đồng hồ của hệ tệp có bước thô.
  - Nhớ cả kết quả "không có". Giới hạn 4.096 thư mục, bỏ cái lâu không dùng.
  - Hai tệp chỉ khác hoa thường trong một thư mục: ưu tiên khớp nguyên văn, ghi cảnh báo một lần.
  - `ReadDirectoryChangesW`, bản ExW, `FindFirstChangeNotification`: một luồng `inotify`, theo cả cây bằng cách gắn từng thư mục con. Tràn thì trả 0 byte và lỗi 1022, đúng luật Windows.
- **Đạt khi:** bài mở 100.000 tên không tồn tại trong thư mục 5.000 tệp, đọc thư mục không quá 5 lần (đếm bằng strace); 1.000 lần đổi tên xen kẽ giữa hai tiến trình không có kết quả cũ; bài theo dõi thư mục nhận đủ 10.000 thay đổi.

### NT-10 · Ngữ nghĩa tệp như NTFS
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: NT-01, NT-09
- **Vì sao:** lưu game, trình vá và bộ cài dựa vào luật chia sẻ, đổi tên khi đang mở, thuộc tính ẩn, luồng phụ. Hiện chỉ giữ được thuộc tính chỉ đọc, và luật chia sẻ chỉ đúng trong một tiến trình.
- **Làm:**
  - Chia sẻ qua tiến trình: bảng trong vùng chung, khóa là (thiết bị, inode), đếm số người đang mở theo từng quyền. Tệp đang được nạp làm module thì không cho xóa hay ghi.
  - Xóa: chờ handle cuối đóng, mở lại trong lúc đó trả lỗi 5; kiểu POSIX (lớp 21, 64) xóa tên ngay. `MoveFileEx` hoãn tới lần mở máy sau thì ghi danh sách, môi giới làm khi khởi động.
  - Thuộc tính ẩn, hệ thống, lưu trữ, giờ tạo: cất ở thuộc tính mở rộng `user.vigil.*`. Hệ tệp không nhận thì cất ở một tệp chỉ mục trong thư mục gốc của ổ.
  - Luồng phụ `ten:luong`: nhỏ thì vào thuộc tính mở rộng, lớn thì vào thư mục ẩn. `FindFirstStreamW` liệt kê thật.
  - Tên ngắn 8.3: chỉ tạo khi có người hỏi; `path_host` hiểu `PROGRA~1`.
  - Đường dài tới 32.767 ký tự với `\\?\`: bỏ các bộ đệm cố định `PMAX`, 1.024 và 1.400 byte trong `nt_core.c` và `pe.c`, `Module.path` cấp động.
  - Liên kết: `CreateSymbolicLink`, junction, `FSCTL_GET_REPARSE_POINT`, cờ mở chính liên kết. Đích luôn đổi qua ổ của engine, theo luật của NT-37.
  - Ổ đĩa: trên bảng ổ của AND-19, thêm `FindFirstVolume`, điểm gắn, `GetVolumeInformation`, cỡ sector, và loại ổ CD cho bộ cài nhiều đĩa.
  - Còn lại: `CopyFile2` có tiến độ, `ReplaceFile`, `SetEndOfFile` với tệp thưa, `FSCTL_SET_ZERO_DATA`, `FILE_ID_INFO`, `OpenFileById`, khóa vùng giữa tiến trình, `\\máy\thư-mục` trả lỗi 53.
- **Đạt khi:** `files.exe` mở rộng thành khoảng 300 phép kiểm. Cùng EXE chạy trên một máy Windows thật một lần để lấy kết quả chuẩn, engine phải giống từng dòng.
- **Lùi:** thẻ nhớ chia sẻ của Android có thể không nhận thuộc tính mở rộng (chưa kiểm). Khi đó dùng tệp chỉ mục cho cả ổ.

### NT-11 · Console và dấu nhắc lệnh
Mốc: M7 | Cỡ: L | Mức: nên | Cần trước: NT-01
- **Vì sao:** công cụ dòng lệnh, máy chủ game và bộ cài mở cửa sổ đen, chạy tệp .bat. Hiện console là màn hình của máy chủ, chưa có sự kiện chuột, chưa đọc lại được màn hình.
- **Làm:** bộ đệm màn hình thật (ô chữ và màu), `AllocConsole`, `AttachConsole`, `CreateConsoleScreenBuffer`, `ReadConsoleOutput`, `WriteConsoleInput`, sự kiện phím, chuột, đổi cỡ, chế độ VT, `CreatePseudoConsole`. Cửa sổ vẽ chữ do chương 4 vẽ, ở đây chỉ giữ dữ liệu.
  - `SetConsoleCtrlHandler` gọi hàm của chương trình thật, `GenerateConsoleCtrlEvent` gửi cho cả nhóm tiến trình.
  - `cmd.exe` nhỏ viết mới, chạy như EXE tích hợp: `echo`, `set`, `if`, `for` đơn giản, `call`, `start`, `copy`, `del`, `md`, `goto`, chuyển hướng, ống, `%~dp0`, `errorlevel`. Đủ cho tệp .bat của bộ cài và của người chơi, không nhằm đủ mọi lệnh.
- **Đạt khi:** 30 tệp .bat thử cho cùng kết quả với Windows thật; một chương trình vẽ khung bằng `WriteConsoleOutput` hiện đúng ô, đúng màu.

## C. Registry và môi trường

### NT-12 · Registry giữ được giữa các lần chạy
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: NT-01
- **Vì sao:** registry nằm trong bộ nhớ, tắt chương trình là mất. Game cũ cất cài đặt và khóa ngôn ngữ ở đây, bộ cài ghi hàng trăm mục cho tiến trình sau đọc.
- **Làm:** tệp mới `engine/nt_reg.c`, môi giới giữ bản chính.
  - Tệp trên đĩa: một ảnh chụp và một nhật ký chỉ ghi thêm, mỗi dòng nhật ký có CRC32. Mở lại sau khi mất điện thì đọc tới dòng hỏng đầu tiên. Nhật ký quá 4 MB thì ghi ảnh chụp mới vào tệp tạm rồi đổi tên.
  - Tiến trình khách giữ bản nhớ của khóa đã đọc, so với một số đếm thay đổi trong trang chung, nên đọc lặp lại không phải hỏi môi giới.
  - Liên kết: `CurrentControlSet`, `HKCR` là hai nhánh `Classes` chồng lên nhau, `HKU\<SID>` là `HKCU`. Hiện `HKCR` chỉ trỏ vào HKLM. Khung nhìn 32 bit `WOW6432Node` theo cờ `KEY_WOW64_*`.
  - `RegNotifyChangeKeyValue` báo event thật, nay trả 0 mà không bao giờ báo. Thêm `RegRenameKey`, `RegCopyTree`, `RegQueryMultipleValues`, `RegSaveKey`, `RegLoadAppKey`, `RegOverridePredefKey`.
  - Chỉ mục con và giá trị dùng bảng băm khi quá 32 mục (nay danh sách móc nối).
  - Lệnh `reg.exe`, `regedit /s` và công cụ xuất nhập tệp .reg cả hai kiểu chữ; AND-32 dùng lại để chuyển từ Wine.
- **Đạt khi:** ghi 100.000 giá trị rồi giết tiến trình ở điểm ngẫu nhiên, 200 lần, lần nào mở lại cũng đúng tới lần ghi cuối đã báo xong; nhập rồi xuất một tệp .reg cho ra đúng tệp cũ.

### NT-13 · Giá trị mặc định, môi trường và thư mục người dùng
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: NT-12
- **Vì sao:** game đọc registry để biết card hình, bộ nhớ hình, phiên bản DirectX, runtime đã cài. Thiếu thì báo máy yếu hoặc thoát.
- **Làm:** một tệp dữ liệu `engine/data/macdinh.reg`, nạp khi tạo ổ C: mới, thay cho bảng viết thẳng trong `reg_init`.
  - Các nhánh cần có: `Control\Class\{4d36e968-...}\0000` và `Control\Video` (tên GPU, phiên bản driver, `HardwareInformation.qwMemorySize`, điền từ Vulkan lúc chạy), `DirectX`, `GraphicsDrivers\HwSchMode`, `GameBar`, `GameConfigStore`, `Control Panel\Desktop`, `Fonts`, `FontSubstitutes`, `Time Zones` (dựng từ dữ liệu CLDR), `ProfileList`, `App Paths`, `Uninstall`, `Nls`.
  - Khóa "đã cài" (Visual C++, .NET, DirectX) chỉ có khi tệp thật sự có. Không tự ghi khóa của Steam hay trình khởi chạy khác.
  - `MachineGuid` sinh ngẫu nhiên cho mỗi ổ C: (nay là một hằng số chung). Tên máy, tên người dùng, số sê-ri không lấy từ điện thoại.
  - Thư mục: so đủ 16 byte của `KNOWNFOLDERID` (nay chỉ so 4 byte đầu), đủ khoảng 100 mã, `SHSetKnownFolderPath`, đọc lại từ `User Shell Folders`.
  - `userenv.dll`: `CreateEnvironmentBlock`, `DestroyEnvironmentBlock`, `GetUserProfileDirectory`, `GetAllUsersProfileDirectory`, `ExpandEnvironmentStringsForUser`, `LoadUserProfile`. Các hàm chính sách nhóm: không làm.
  - Môi trường lấy từ registry hệ thống rồi người dùng, `WM_SETTINGCHANGE` do chương 4 phát.
- **Đạt khi:** công cụ `guest/thongtin.c` in khoảng 200 giá trị, so với bản in từ một máy Windows thật: mọi khóa trong danh sách đều có, đúng kiểu dữ liệu.

## D. Bộ nạp, ntdll, lệnh gọi nhân

### NT-14 · API set, DLL chuyển tiếp và ghi đè DLL theo chương trình
Mốc: M2 | Cỡ: M | Mức: bắt buộc | Cần trước: không
- **Vì sao:** DXVK và VKD3D-Proton là các tệp `d3d11.dll`, `dxgi.dll`, `d3d12.dll` đặt cạnh EXE. Bộ nạp hiện luôn chọn bản tích hợp nếu trùng tên, nên khi chương 3 có `dxgi` tích hợp thì bản của DXVK sẽ không bao giờ được nạp.
- **Làm:** trong `pe.c`.
  - Bảng ghi đè: mỗi DLL là "tích hợp trước", "của game trước", "chỉ tích hợp" hoặc "tắt". Nguồn theo thứ tự ưu tiên: biến `VIGIL_DLL` khi chạy dòng lệnh, thiết lập từng app của AND-26, bảng mặc định của engine.
  - Mặc định: kernel32, ntdll, user32, ucrtbase là "chỉ tích hợp". Đồ hoạ, `dbghelp`, `d3dcompiler_47`, `xinput1_*`, `dinput8`, `winmm`, `version` là "của game trước nếu tệp nằm cạnh EXE", vì mod hay đặt DLL bọc ở đó. DLL bọc lại gọi bản trong System32 thì phải nhận bản tích hợp.
  - Danh tính module là đường dẫn đầy đủ. Nay chỉ so tên gốc nên hai DLL cùng tên ở hai thư mục bị coi là một.
  - `GetProcAddress` phải chặt: chỉ tìm trong DLL được hỏi và các chuyển tiếp có thật. Nay `builtin_proc` tìm lan sang DLL họ hàng, nên chương trình dò tính năng bị trả lời sai. Tìm lan chỉ dùng khi nối bảng nhập, kèm một dòng ghi chú.
  - API set: bảng đúng từng tên `api-ms-win-*` tới DLL chủ, con trỏ `ApiSetMap` trong PEB, `IsApiSetImplemented`. Tên `ext-ms-*` không có thì nạp thất bại; nay mọi tên đều thành kernel32.
  - Xuất theo số thứ tự: bảng đầy đủ cho oleaut32, ws2_32, comctl32, shlwapi, shell32, dsound, xinput.
- **Đạt khi:** bài thử có DLL giả `dxgi.dll` cạnh EXE, DLL này gọi tiếp bản trong System32, cả hai cùng sống với hai địa chỉ khác nhau; `GetProcAddress(kernel32, "sin")` trả NULL; mẫu D3D11 của chương 3 nạp đúng `d3d11.dll` của DXVK.

### NT-15 · Vỏ PE đầy đủ cho DLL tích hợp
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: NT-14
- **Vì sao:** thư viện móc hàm (MinHook, Detours), lớp phủ, mod và vài lớp bảo vệ đọc bảng xuất và mấy byte đầu của kernel32, ntdll. Hiện DLL tích hợp không có bảng xuất, và cửa API nằm ngoài vùng của module.
- **Làm:**
  - Dựng trong bộ nhớ một ảnh PE thật: `.text` chứa cửa API, `.rdata` chứa bảng xuất xếp theo tên và có chuyển tiếp, `.rsrc` có thông tin phiên bản. `GetModuleHandleEx` theo địa chỉ, `RtlPcToFileHeader`, `VirtualQuery` trên con trỏ hàm phải ra đúng DLL.
  - Cửa API mới dài 32 byte: `mov r11, rsp`, một lệnh nop 5 byte, rồi `F4 <số>`. Thư viện móc hàm cần ít nhất 5 byte lệnh dời được ở đầu hàm. JIT nhận ra cửa chưa bị sửa và bỏ qua phần đầu.
  - Trong ntdll, các hàm `Nt*` mang đúng dạng `mov r10, rcx; mov eax, số; syscall; ret` với số của bản 19045, để chương trình đọc số từ đó nhận số đúng. Việc chạy thì theo NT-20.
  - Trang cửa cho ghi được sau `VirtualProtect`; bị sửa thì báo `code_changed`.
  - Tệp trên đĩa: khi tạo ổ C:, ghi một DLL nhỏ có cùng bảng xuất vào `System32` cho mỗi DLL tích hợp, kèm dấu riêng của engine. Nhờ vậy kiểm tra tệp tồn tại, đọc phiên bản và ánh xạ SEC_IMAGE đều chạy.
- **Đạt khi:** một EXE thử dùng MinHook móc `CreateFileW` và `NtQueryInformationProcess`, gọi được bản gốc rồi gỡ móc; chương trình tự đi bảng xuất của kernel32 tìm thấy mọi hàm mà `GetProcAddress` tìm thấy.

### NT-16 · Thứ tự tìm DLL, manifest, side-by-side và nạp trễ
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: NT-14
- **Vì sao:** game Visual C++ 2005 và 2008 tìm CRT qua manifest, plugin nằm trong thư mục con, launcher đổi thư mục tìm. Hiện chỉ có ba chỗ tìm, và mọi hàm ActCtx là vỏ.
- **Làm:**
  - Thứ tự chuẩn: đã nạp, KnownDLLs, chuyển hướng của manifest và `.local`, thư mục EXE, System32, Windows, thư mục hiện tại, PATH. Thêm biến thể của `SetDllDirectory`, `SetDefaultDllDirectories`, `AddDllDirectory`, `LOAD_LIBRARY_SEARCH_*`, `LOAD_WITH_ALTERED_SEARCH_PATH`.
  - Bộ đọc XML nhỏ cho manifest trong tài nguyên và tệp `.manifest`: phụ thuộc, phiên bản, `supportedOS`, mức quyền, DPI, `longPathAware`, `activeCodePage`.
  - Hợp ngữ: tìm trong `WinSxS` rồi thư mục riêng của chương trình (`Microsoft.VC90.CRT\`). comctl32 bản 6 do chương 4 vẽ, ở đây chỉ chọn đúng bản.
  - Ngữ cảnh kích hoạt: ngăn xếp theo luồng trong TEB, `CreateActCtx`, `ActivateActCtx`, `FindActCtxSectionString`, `FindActCtxSectionGuid` cho COM không cần đăng ký, `QueryActCtxW`.
  - Nạp trễ: thiếu DLL thì ném 0xC06D007E, thiếu hàm thì 0xC06D007F để bộ xử lý của chương trình bắt được; nay engine dừng hẳn. Thêm `LdrResolveDelayLoadedAPI`, `QueryOptionalDelayLoadedAPI`.
  - Vòng đời: gỡ DLL thì gỡ cả phụ thuộc theo số lượt giữ, `LdrRegisterDllNotification`, `LdrLockLoaderLock`, DllMain trả 0 thì gỡ sạch. DLL chỉ có tài nguyên: `LOAD_LIBRARY_AS_DATAFILE` trả con trỏ có bit thấp như Windows.
- **Đạt khi:** `guest/nap/` gồm 12 DLL nhỏ kiểm từng luật tìm; một EXE Visual C++ 2008 dùng manifest tìm đúng CRT riêng; nạp rồi gỡ 1.000 lần không tăng bộ nhớ.

### NT-17 · Phiên bản Windows theo từng chương trình
Mốc: M3 | Cỡ: S | Mức: bắt buộc | Cần trước: NT-16
- **Vì sao:** có game cũ từ chối phiên bản lạ, có game mới đòi bản dựng tối thiểu. Các nguồn phiên bản phải nói cùng một số.
- **Làm:** một bản ghi `winver` lấy từ thiết lập của AND-26, mặc định 10.0.19045. Mọi nguồn đọc từ đó: PEB, trang 0x7FFE0000, `RtlGetVersion`, `VerifyVersionInfo`, registry, tài nguyên phiên bản của DLL hệ thống. Có sẵn các mức Windows XP, 7, 8.1, 10, 11.
  - `GetVersionEx` trả 6.2 khi manifest không khai `supportedOS`, đúng như Windows thật.
  - Hàm và API set ra đời sau phiên bản đang chọn thì `GetProcAddress` trả NULL. Bảng "có từ bản nào" chỉ cần cho khoảng 200 hàm hay bị dò.
- **Đạt khi:** `guest/phienban.c` hỏi bằng 8 cách, ở mỗi mức cả 8 cách khớp nhau và khớp bảng lấy từ Windows thật.

### NT-18 · EXE khó: đóng gói, TLS, mã sinh lúc chạy, .NET
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: NT-15, CPU-16, MEM-07
- **Vì sao:** nhiều EXE bị nén (UPX và loại tự viết), có TLS callback chạy trước điểm vào, mã tự giải nén vào vùng vừa ghi.
- **Làm:**
  - Bộ nạp: section không có dữ liệu trên đĩa, căn lề section dưới 4 KB, điểm vào ở section cuối, header ngắn, bảng nhập hỏng một phần, nhập từ chính EXE, EXE không có bảng dời mà chỗ đã bị chiếm. Quyền từng section theo MEM-02, và chương trình đổi quyền lại được trước khi tự giải nén.
  - TLS: chỉ mục dùng lại được khi gỡ DLL, quá 256 module vẫn chạy, callback thêm lúc đang chạy, thứ tự gọi khi luồng đóng.
  - Ánh xạ ảnh SEC_IMAGE của MEM-07 đọc bản sạch của DLL hệ thống trên đĩa phải ra ảnh hợp lệ do NT-15 ghi sẵn.
  - Hai khung nhìn của cùng một vùng, một để ghi, một để chạy: ghi ở khung này phải bỏ mã đã dịch ở khung kia. Giữ bảng "các khung nhìn của một vùng" và báo cho CPU-16 mọi địa chỉ ứng với chỗ vừa ghi.
  - Nhận dạng: EXE 32 bit, ARM64, .NET (thư mục dữ liệu 14), gói app Store, DOS và 16 bit. Mỗi loại một thông báo rõ, trả đúng mã lỗi 193 hoặc 216, dùng chung với AND-25.
- **Đạt khi:** `cpp.exe` và `go.exe` nén bằng UPX chạy giống bản gốc; bài TLS có 300 DLL; bài JIT hai khung nhìn sửa mã 1 triệu lần, không lần nào chạy mã cũ.

### NT-19 · ntdll, PEB, TEB và danh sách module
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: NT-08, NT-12, NT-15, MEM-07
- **Vì sao:** thư viện C++ của Microsoft, .NET, Go, bộ cài và lớp bảo vệ gọi thẳng ntdll. Thiếu 2.184 hàm, nhưng 462 hàm `Zw*` chỉ là tên khác của `Nt*`, và nhiều nhóm không chương trình nào dùng.
- **Làm:** tệp mới `engine/nt_ntdll.c`.
  - Đảo chiều: lõi chung trả NTSTATUS, `kernel32` và `ntdll` là hai vỏ. Nay vài hàm `Nt` gọi ngược hàm kernel32 qua `guest_call`.
  - Tên `Zw*` tự trỏ sang `Nt*` trong `slot_find`, không viết từng dòng. Bảng đổi NTSTATUS sang mã Win32 làm đủ theo tài liệu công khai của Microsoft.
  - Nhóm 1, đối tượng: event, mutant, semaphore, timer, section, thư mục đối tượng, liên kết, `NtDuplicateObject`, `NtQueryObject` (tên, loại, danh sách loại), `NtSignalAndWaitForSingleObject`.
  - Nhóm 2, tệp: `NtQueryDirectoryFile`, `NtQueryAttributesFile`, `NtQueryFullAttributesFile`, `NtQueryVolumeInformationFile`, `NtFsControlFile`, `NtDeviceIoControlFile`, `NtLockFile`, `NtCancelIoFile`, đủ lớp thông tin của `NtQueryInformationFile`.
  - Nhóm 3, registry. Nhóm 4, luồng: `NtCreateThreadEx`, `NtQueryInformationThread`, `NtSetInformationThread`, `NtGetContextThread`, `NtSuspendThread`, `NtQueueApcThreadEx`. Nhóm 5, bộ nhớ và section: do MEM-07 viết, ở đây chỉ gắn tên.
  - Nhóm 6, Rtl thuần tính toán: chuỗi, đường dẫn NT, bitmap, cây AVL, bảng băm, SID và ACL, địa chỉ IP, CRC, nén LZNT1 và XPRESS, giờ, số nguyên sang chữ. Nhóm 7, `Ldr*`. Nhóm 8, `NtQuerySystemInformation` thêm lớp 2, 5, 11, 16, 23, 64, 107, 164 với số liệu của chính engine.
  - PEB và TEB: khóa PEB, bitmap TLS, `ProcessHeaps`, `ImageSubsystem`, `ApiSetMap`, `LastStatusValue`, `DeallocationStack`, `SubSystemTib`, `FiberData`, `FlsData`, ngăn xếp ngữ cảnh. Cỡ và thứ tự trường của `LDR_DATA_TABLE_ENTRY` theo bản 19045, có băm tên và nút phụ thuộc. Danh sách thứ tự khởi tạo không được chứa EXE; nay có.
- **Đạt khi:** `guest/ntdll.c` khoảng 400 phép kiểm lấy kết quả chuẩn từ Windows thật; EXE Go và EXE Rust chạy hết bộ thử của chúng; chương trình đi ba danh sách module thấy đúng thứ tự như Windows.

### NT-20 · Bảng số gọi nhân cho syscall và int 2e
Mốc: M3 | Cỡ: S | Mức: bắt buộc | Cần trước: NT-19, CPU-07
- **Vì sao:** một số chương trình tự gọi nhân bằng `syscall` hay `int 2e` thay vì đi qua ntdll. Chương 1 lo phần giải mã và các ngắt `int 29h`, `int 2dh`; ở đây là phần tra số và gọi hàm.
- **Làm:**
  - Bảng số của bản 19045 trong `nt_ntdll.c`, cùng nguồn với số mà NT-15 ghi vào thân các hàm `Nt*`. Tham số đầu lấy ở R10, tham số trên ngăn xếp lệch thêm một ô, RCX và R11 mang địa chỉ về và cờ sau khi xong.
  - `int 2e` đi cùng đường. Ngoại lệ xảy ra trong lời gọi phải có địa chỉ là lệnh `syscall` của chương trình.
  - Chọn phiên bản Windows khác ở NT-17 thì đổi bảng số theo. Bản không có bảng thì dùng số của 19045 và ghi nhật ký.
  - Số lạ, gồm cả nhóm đồ hoạ từ 0x1000: trả 0xC000001C và ghi số ra nhật ký.
  - Sau khi CPU-06 xong, `IsProcessorFeaturePresent(23)` báo có như Windows, để CRT dừng khẩn bằng `int 29h`.
  - Đây là làm đúng hành vi của nhân cho mọi chương trình. Không thêm câu trả lời riêng cho lớp bảo vệ nào (NT-38).
- **Đạt khi:** `guest/syscall.S` gọi 20 hàm bằng cả hai cách, kết quả giống gọi qua ntdll, kể cả khi con trỏ tham số hỏng.

## E. Ngoại lệ, C++, gỡ lỗi

### NT-21 · Ngoại lệ trọn vẹn và nhanh
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: CPU-17, MEM-05
- **Vì sao:** Unity (Mono) và .NET biến lỗi con trỏ rỗng thành ngoại lệ, nhiều thư viện dùng ngoại lệ để điều khiển luồng. `ctx_from_cpu` và `ctx_to_cpu` hiện bỏ rơi 8 thanh ghi x87 và không trả lại từ điều khiển.
- **Làm:** trong `nt_seh.c`. Địa chỉ lỗi chính xác do CPU-17, CONTEXT mở rộng cho AVX do CPU-11, tràn ngăn xếp do MEM-05.
  - x87 trong CONTEXT: từ điều khiển, trạng thái, thẻ, 8 thanh ghi 80 bit, cả hai chiều.
  - Dọn khung lồng nhau: ngoại lệ mới trong lúc đang dọn (collided unwind), `__finally` nhảy ra ngoài, `RtlUnwindEx` nhiều tầng, `_local_unwind`, `__C_specific_handler` trong hàm bị tách đoạn. `longjmp` có khung khác 0 phải chạy `__finally` và hàm hủy; nay không chạy.
  - Lỗi trong hàm API viết bằng C: địa chỉ xấu do chương trình đưa thì ngoại lệ trỏ về trong DLL tích hợp rồi giải khung ra người gọi. Khóa của engine đang giữ phải được nhả. Quy ước: hàm C không đụng con trỏ của khách trong lúc giữ khóa, có công cụ soát.
  - Hàm Windows trả lỗi 998 thay vì ném (nhóm đọc ghi tệp, `IsBad*`) thì bắt ở trong, không để lọt ra.
  - Loại lỗi: số thực SSE khi mở mặt nạ (0xC000008D tới 0xC0000093), lỗi đọc trang từ tệp 0xC0000006, `RaiseFailFastException`, ngoại lệ không tiếp tục được.
  - Bộ lọc cuối cùng: `SetUnhandledExceptionFilter`, VEH, VCH gọi đúng thứ tự, đúng luồng; tham số của `UnhandledExceptionFilter` khi có trình gỡ lỗi của NT-03.
  - Tốc độ: nhớ kết quả tra `.pdata` theo địa chỉ, nhớ mã dọn đã giải của mỗi hàm, đường ném không cấp phát.
- **Đạt khi:** `seh.exe` mở rộng tới 150 phép kiểm, kết quả chuẩn lấy từ Windows thật; ném và bắt qua 10 khung không chậm hơn bản Wine và Box64 đang dùng, đo cùng máy.

### NT-22 · Bộ thử EXE dựng bằng MSVC thật
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: NT-20, NT-21
- **Vì sao:** `__CxxFrameHandler4`, mã khởi động CRT tĩnh, `/GS`, `/guard:cf` mới viết theo tài liệu, chưa chạy với tệp thật. Hầu hết game thương mại đi qua chúng trước khi vào `main`.
- **Làm:** thư mục `engine/guest-msvc/` có mã nguồn riêng, dựng bằng Visual Studio trên máy Windows của dịch vụ dựng tự động, tệp EXE và kết quả chuẩn tải về làm dữ liệu thử.
  - Ma trận: `/MT` và `/MD`; Visual Studio 2015, 2017, 2019, 2022; `/EHsc`, `/EHa`; `/O2`, `/Od`; `/guard:cf`; `/LTCG`.
  - C++: ném trong catch, ném lại, `exception_ptr`, `noexcept`, `catch(...)` bắt lỗi phần cứng, `_set_se_translator`, hàm hủy ném, mảng đối tượng, coroutine, kế thừa ảo, `thread_local`.
  - Hàm còn thiếu của vcruntime: `__RTDynamicCast`, `__RTtypeid`, `__RTCastToVoid` (mọi `dynamic_cast` cần), `__AdjustPointer`, `__BuildCatchObject`, `__CxxDetectRethrow`, `__CxxExceptionFilter`, `__DestructExceptionObject`, `_is_exception_typeof`, `_CreateFrameInfo`, `_FindAndUnlinkFrame`, `__intrinsic_abnormal_termination`.
  - Bảng cấu hình nạp: con trỏ kiểm tra luồng điều khiển trỏ vào hàm cho qua, cookie bảo vệ ngăn xếp được gieo.
- **Đạt khi:** mọi EXE của ma trận cho đầu ra giống hệt Windows, trên cả bộ thông dịch và JIT.
- **Lùi:** một phiên bản không đạt thì dùng `vcruntime140.dll` thật do người dùng cung cấp (NT-25), khi đó engine chỉ cần phần Rtl của ntdll đúng.

### NT-23 · dbghelp: đi ngăn xếp và ghi tệp sự cố
Mốc: M3 | Cỡ: M | Mức: nên | Cần trước: NT-21
- **Vì sao:** bộ bắt lỗi của Unreal và Unity gọi dbghelp. Thiếu 231 hàm nên khi game lỗi, chính bộ bắt lỗi lại làm engine dừng trước khi ghi được gì.
- **Làm:** `engine/nt_dbg.c`: `StackWalk64` và `StackWalkEx` dùng bộ giải khung sẵn có, `SymInitialize`, `SymFromAddr`, `SymGetModuleInfo64`, `SymGetLineFromAddr64` với tên lấy từ bảng xuất, `UnDecorateSymbolName`, `ImageNtHeader`, `ImageDirectoryEntryToData`, `EnumerateLoadedModules64`, `MakeSureDirectoryPathExists`, `MiniDumpWriteDump` ghi đủ luồng, module, ngoại lệ, vùng ngăn xếp theo định dạng công khai.
  - Khi chương trình chết mà không tự bắt, engine tự ghi tệp `.dmp` như vậy vào thư mục nhật ký của Vigil.
  - Đọc PDB: để sau.
- **Đạt khi:** tệp sự cố mở được bằng WinDbg trên máy Windows, ngăn xếp và thanh ghi đúng với nơi gây lỗi đã biết trước.

## F. Thư viện C

### NT-24 · Phần còn thiếu của msvcrt và ucrtbase
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: NT-01
- **Vì sao:** msvcrt thiếu 345 tên, ucrtbase thiếu 1.492. Phần lớn là tên phụ, nhưng `_popen`, `_spawn`, bản `_l`, số phức và hành vi khi tham số sai là thật.
- **Làm:**
  - Dọn con số trước: tên `_o_*` đã chạy nhờ luật bỏ tiền tố trong `builtin_proc`, tên không gạch dưới như `strdup` chỉ có trong thư viện nhập của mingw. Sửa `tools/dophu.py` để không đếm hai loại này.
  - `_popen`, `_wpopen`, `_pclose`, `_spawn*`, `_exec*`, `_cwait`, `system` qua NT-01 và `cmd.exe` nhỏ (chưa có thì chạy thẳng EXE nếu lệnh không có ký tự ống).
  - Tham số sai: không có bộ xử lý thì kết thúc 0xC0000409 như ucrt thật; nay chỉ trả lỗi rồi chạy tiếp. Công tắc `VIGIL_CRT_NHE=1` giữ cách cũ cho chương trình lỏng lẻo.
  - Locale: `setlocale` nhận tên Windows và tên ngắn, mỗi luồng một locale (`_configthreadlocale` nay là vỏ), họ `_mbs*_l` theo bảng mã của NT-36, `_wsetlocale`, `localeconv`.
  - Tệp văn bản rộng: `_O_U8TEXT`, `_O_U16TEXT`, `_O_WTEXT`, `ccs=`, dấu BOM. Đọc ghi lẫn lộn giữa hàm hẹp và rộng theo đúng lỗi của ucrt.
  - Số phức (58 hàm), hàm toán của Dinkumware (`_dtest`, `_dscale`, `_ld*`), `_fpieee_flt`, Bessel.
  - Thứ tự khởi động và kết thúc: `_initterm`, `atexit`, `_cexit`, `quick_exit`, `_onexit` theo từng DLL, `terminate`, `abort` có thông báo.
  - `qsort`, `bsearch` chạy trong mã khách theo CPU-27.
  - Kết quả hàm toán: dùng một thư viện toán cố định đi kèm engine, không dùng thư viện của máy, để mọi điện thoại cho cùng từng bit. Có khớp từng bit với ucrt hay không thì chưa kiểm; ghi sai lệch vào bảng.
- **Đạt khi:** `crt.exe` dựng bằng MSVC (NT-22) cho đầu ra giống Windows; 10 triệu giá trị ngẫu nhiên qua `printf`, `strtod`, `sin`, `pow` có bảng sai lệch, `printf` và `strtod` phải là 0.

### NT-25 · Gói Visual C++: tệp nào có sẵn, tệp nào người dùng đưa
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: NT-16, NT-22, NT-24
- **Vì sao:** game C++ cần `msvcp140.dll`. Nó xuất hàng nghìn tên C++ đã mã hoá, viết lại không đáng. Tệp của Microsoft không được đóng sẵn vào app.
- **Làm:**
  - Có sẵn trong engine: `msvcrt`, `ucrtbase`, `vcruntime140`, `vcruntime140_1`.
  - Người dùng đưa: `msvcp140` và các tệp phụ `_1`, `_2`, `_atomic_wait`, `_codecvt_ids`, `concrt140`, `vcomp140`, `mfc140u`; các đời `msvcr80` tới `msvcr120` cùng `msvcp80` tới `msvcp120`. Nay `msvcr80` tới `msvcr120` trỏ sang CRT chung; giữ làm đường lùi, vì các bản đó còn xuất tên C++ riêng.
  - Bộ lấy tệp: `engine/cab.c` đọc CAB (MSZIP, LZX) và lấy các CAB trong `vc_redist.x64.exe` hoặc `vcredist` cũ, chép tệp vào System32 hoặc WinSxS, không cần chạy bộ cài. Nguồn: thư mục `_CommonRedist` của game hoặc tệp người dùng tải từ trang của Microsoft.
  - Luật chọn: DLL cạnh EXE thắng, trừ `ucrtbase` và API set.
  - App báo rõ thiếu gói nào trước khi mở game, dùng lại phép dò của `RuntimeNeeds` trong Vigil PC.
- **Đạt khi:** ma trận `/MD` của NT-22 chạy với `msvcp140.dll` thật lấy bằng bộ lấy tệp; xoá tệp đi thì app báo đúng tên gói thiếu.
- **Lùi:** thư viện chuẩn C++ của Microsoft có mã nguồn mở, có thể tự dựng một bản thay thế. Chưa kiểm có đủ tương thích nhị phân không.

## G. Mã hoá

### NT-26 · BCrypt, CryptAPI, DPAPI
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: không
- **Vì sao:** game mã hoá tệp lưu, kiểm tệp dữ liệu bằng SHA, thư viện mạng và .NET dùng BCrypt cho mọi thứ. Nay `BCryptOpenAlgorithmProvider` chỉ nhận số ngẫu nhiên, `CryptCreateHash` chưa có.
- **Làm:** `engine/nt_crypto.c`, lõi thuật toán dùng mbedTLS (giấy phép Apache 2.0, cùng thư viện với NET-04), bật lệnh mã hoá của ARMv8 khi máy có.
  - BCrypt: MD5, SHA-1, SHA-2, HMAC; AES các kiểu ECB, CBC, CFB, GCM, CCM; 3DES, RC4; RSA với PKCS1, OAEP, PSS; ECDSA, ECDH P-256, P-384, P-521; PBKDF2, HKDF, KDF của TLS; băm nhiều luồng dữ liệu; handle giả của các thuật toán.
  - Định dạng khóa: `BCRYPT_RSAKEY_BLOB`, `ECCKEY_BLOB`, `KEY_DATA_BLOB`, DH, và đủ tên thuộc tính.
  - CryptAPI: ngữ cảnh có kho khóa cất trong registry, băm, `CryptDeriveKey`, `CryptImportKey`, `CryptEncrypt`, ký và kiểm chữ ký. `MD5Init`, `A_SHAInit` và họ hàng trong advapi32, ntdll. `SystemFunction040`, `041`.
  - NCrypt: kho khóa phần mềm, không giả TPM.
  - DPAPI: `CryptProtectData`, `CryptUnprotectData` bằng khóa ngẫu nhiên của từng ổ C:, cất trong vùng riêng của app. `CredRead`, `CredWrite`, `CredEnumerate` cất trên nền đó. Chép ổ C: sang máy khác thì phải mang khóa theo, có mục xuất trong app.
- **Đạt khi:** bộ véc-tơ thử công khai của NIST cho mọi thuật toán; `CryptProtectData` ghi ở lần chạy trước đọc được ở lần sau; AES-GCM nhanh ít nhất 80% so với chạy thẳng mbedTLS trên cùng máy.

### NT-27 · Chứng chỉ, chữ ký tệp và TLS kiểu Windows
Mốc: M7 | Cỡ: L | Mức: nên | Cần trước: NT-26, NET-04
- **Vì sao:** trình khởi chạy, trình duyệt nhúng và .NET mở kết nối an toàn qua Schannel và tra kho chứng chỉ Windows.
- **Làm:** `crypt32`: đọc X.509, kho ROOT, CA, MY dựng từ chứng chỉ gốc mà NET-04 lấy được, `CertGetCertificateChain`, `CertVerifyCertificateChainPolicy` cho tên máy chủ, `CryptDecodeObjectEx`, `CryptEncodeObject`, `CryptStringToBinary`, `CertNameToStr`, PKCS7, PKCS12.
  - `wintrust`: `WinVerifyTrust` kiểm thật chữ ký Authenticode của tệp. Không đủ chứng chỉ thì trả "không tin được", không bao giờ trả đúng cho qua.
  - `secur32`: `AcquireCredentialsHandle`, `InitializeSecurityContext`, `AcceptSecurityContext`, `EncryptMessage`, `DecryptMessage` là vỏ trên `tls.c` của NET-04. NTLM và Kerberos: không làm, trả SEC_E_SECPKG_NOT_FOUND.
- **Đạt khi:** một EXE curl dựng với Schannel tải được 20 trang, từ chối đúng 5 trang có chứng chỉ sai (hết hạn, sai tên, tự ký, bị cắt chuỗi, thuật toán yếu).

## H. COM, WMI, vỏ

### NT-28 · Nền COM
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: NT-12
- **Vì sao:** XAudio2, WASAPI, WIC, Media Foundation, DirectInput, hộp mở tệp đều đi qua COM. Nay `CoCreateInstance` luôn trả "chưa đăng ký", `CreateStreamOnHGlobal` trả chưa làm.
- **Làm:** `engine/nt_com.c`, là nền cho chương 3 và 4.
  - Khuôn viết đối tượng COM bằng C (`com_host.h`) dùng chung với SND-03; việc nào bắt đầu trước thì viết. Ở đây thêm phần gộp (aggregation) và đối tượng có dữ liệu riêng từng luồng.
  - Lớp tích hợp: bảng {CLSID, hàm tạo} do mỗi tệp đăng ký. Lớp ngoài: `InprocServer32` trong registry, manifest không cần đăng ký, `CoRegisterClassObject`, `DllGetClassObject`, `CoFreeUnusedLibraries`.
  - Căn hộ: STA và MTA theo luồng, `CoInitializeEx` đổi kiểu trả 0x80010106 (nay luôn thành công), MTA ngầm, `CoGetApartmentType`, `CoWaitForMultipleHandles` có bơm thông điệp.
  - Chuyển con trỏ giữa luồng trong một tiến trình: `CoMarshalInterThreadInterfaceInStream`, bảng giao diện toàn cục, bộ chuyển luồng tự do. Mặc định đưa thẳng con trỏ và AddRef. Lớp ngoài khai báo "Apartment" thì lời gọi được đưa về luồng chủ qua cửa sổ ẩn.
  - `IStream` trên HGLOBAL và trên tệp, `CoGetMalloc`, `IErrorInfo`, bảng đối tượng đang chạy, `CoGetObject`, moniker tệp. Hàm UUID của rpcrt4 (`UuidCreate`, `UuidToString`, `UuidFromString`); nay tên rpcrt4 chỉ trỏ sang bảng ole32 và các hàm này chưa có.
- **Đạt khi:** `guest/com.cpp`: DLL COM tự viết đăng ký bằng registry và bằng manifest, gọi qua ba kiểu căn hộ, đúng luồng, đúng số lượt giữ khi đóng; lớp WASAPI của SND-03 tạo được bằng `CoCreateInstance` từ luồng STA lẫn MTA.

### NT-29 · oleaut32 và propsys
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: NT-28
- **Vì sao:** WMI trả VARIANT và SAFEARRAY, WASAPI trả tên thiết bị trong PROPVARIANT. Gần như mọi EXE nhập oleaut32 theo số thứ tự, mà engine mới biết 8 số.
- **Làm:** `engine/nt_oleaut.c`: bảng số thứ tự đầy đủ; BSTR; `VariantCopy`, `VariantChangeType` với ma trận đổi kiểu; SAFEARRAY nhiều chiều; ngày kiểu OLE; DECIMAL, CY; phép tính `Var*`; `DispInvoke`, `DispCallFunc` (dựng lời gọi với tham số bất kỳ); `SetErrorInfo`; `OleLoadPicture` nối sang GUI-15.
  - propsys: `PropVariantToString`, `InitPropVariantFrom*`, kho thuộc tính trong bộ nhớ, tên và mã của các `PKEY` hay dùng.
- **Đạt khi:** 500 phép đổi kiểu lấy kết quả chuẩn từ Windows, giống hết; EXE nhập 30 hàm theo số chạy đúng.

### NT-30 · Thư viện kiểu, RPC tối thiểu và nền WinRT
Mốc: M7 | Cỡ: L | Mức: nên | Cần trước: NT-02, NT-29
- **Vì sao:** chương trình Visual Basic 6, bộ cài InstallShield, plugin Office và .NET dùng thư viện kiểu và COM giữa hai tiến trình.
- **Làm:** đọc tệp TLB hai định dạng (MSFT và SLTG), `ITypeLib`, `ITypeInfo`, `ITypeInfo::Invoke`, `LoadRegTypeLib`, `RegisterTypeLib`, `CreateStdDispatch`.
  - RPC trong cùng máy: kênh `ncalrpc` và `ncacn_np` chạy trên ống của NT-02, bộ mã hoá NDR và NDR64 cho kiểu cơ bản, cấu trúc, chuỗi, con trỏ, mảng. `NdrClientCall3`, `NdrServerCallAll`, `RpcServerRegisterIf`, `RpcBindingFromStringBinding`.
  - Proxy và stub chuẩn, `CoMarshalInterface` qua tiến trình, máy chủ COM là EXE (`LocalServer32`). DCOM qua mạng: không làm.
  - WinRT tối thiểu trong `combase`: `RoInitialize`, chuỗi HSTRING, `RoGetActivationFactory`, `RoActivateInstance`, `RoOriginateError`, bảng lớp tích hợp. INP-07 cần nó cho tay cầm đời mới. Lớp nào chưa có thì trả 0x80040154 để chương trình lùi.
- **Đạt khi:** một EXE máy chủ COM và một EXE khách gọi nhau 10.000 lần với chuỗi, mảng và giao diện lồng nhau; một EXE Visual Basic 6 đơn giản mở được form (cần NT-44).

### NT-31 · WMI và thông tin thiết bị
Mốc: M3 | Cỡ: L | Mức: nên | Cần trước: NT-13, NT-29
- **Vì sao:** game hỏi `Win32_VideoController` để biết card hình. Mẫu mã của Microsoft để phân biệt tay cầm XInput dùng `Win32_PNPEntity`, và rất nhiều game DirectInput chép lại mẫu đó. setupapi và cfgmgr32 thiếu toàn bộ.
- **Làm:** `engine/nt_thietbi.c`: một cây thiết bị duy nhất dựng từ thứ có thật: GPU từ Vulkan, tay cầm từ lớp nhập, loa, màn hình, ổ đĩa, CPU.
  - WMI: lớp `WbemLocator`, `IWbemServices`, `ExecQuery`, `CreateInstanceEnum`, `IEnumWbemClassObject`. Bộ đọc WQL nhỏ: SELECT, FROM, WHERE với `=`, `<>`, `LIKE`, AND, OR. Lớp: VideoController, Processor, OperatingSystem, ComputerSystem, BIOS, BaseBoard, PhysicalMemory, DiskDrive, LogicalDisk, PNPEntity, SoundDevice, DesktopMonitor, Process, NetworkAdapter. Bản không đồng bộ gọi lại từ pool.
  - setupapi: `SetupDiGetClassDevs`, `SetupDiEnumDeviceInfo`, `SetupDiEnumDeviceInterfaces`, `SetupDiGetDeviceInterfaceDetail`, `SetupDiGetDeviceRegistryProperty`, `SetupDiOpenDevRegKey` (EDID của màn hình). cfgmgr32: `CM_Get_Device_ID`, `CM_Get_Parent`, `CM_Get_DevNode_Property`, `CM_Register_Notification`, danh sách giao diện.
  - `DeviceIoControl`: `IOCTL_STORAGE_QUERY_PROPERTY` (không có độ trễ dò đầu đọc), kích cỡ ổ, `IOCTL_VOLUME_GET_VOLUME_DISK_EXTENTS`. `GetSystemFirmwareTable` trả bảng SMBIOS dựng sẵn, ghi hãng là "Vigil Engine".
  - Mọi số hiệu phần cứng là số ngẫu nhiên cố định theo ổ C:, không phải số của điện thoại.
  - Cài driver bằng tệp INF: không làm.
- **Đạt khi:** mẫu `IsXInputDevice` của Microsoft phân biệt đúng tay cầm; một EXE thử hỏi 14 lớp WMI và nhận đủ trường, đúng kiểu; công cụ dxdiag dạng dòng lệnh của bên thứ ba in được phần hiển thị.

### NT-32 · Phần shell32 và shlwapi mà game cần
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: NT-01, NT-28
- **Vì sao:** thư viện của engine game dùng shlwapi để xử lý đường dẫn và luồng, game mở trang web và mở EXE phụ bằng `ShellExecute`. PIDL đầy đủ, lối tắt, hộp thoại và thùng rác do GUI-18 làm ở M7.
- **Làm:** `engine/nt_shell.c`.
  - `ShellExecuteEx`: EXE thì tạo tiến trình và trả handle khi có cờ xin, `http` và `https` thì nhờ app mở trình duyệt sau khi hỏi người dùng, tài liệu thì tra liên kết tệp trong registry, không có thì trả SE_ERR_NOASSOC. Động từ `runas` theo NT-33. `FindExecutable`, `WinExec`.
  - `SHFileOperation` chép, dời, xoá, đổi tên không hiện cửa sổ; nay trả chưa làm.
  - PIDL dạng đường dẫn đơn giản để `SHGetPathFromIDList`, `ILCreateFromPath`, `ILFree`, `SHParseDisplayName`, `SHGetFolderLocation` đi về nhất quán. GUI-18 thay phần ruột sau.
  - `SHGetMalloc` trả đối tượng thật (nay NULL). `SHGetFileInfo` phần tên, loại và thuộc tính.
  - shlwapi: 291 hàm còn thiếu, theo thứ tự đường dẫn, URL, `SHCreateStreamOnFileEx`, `SHCreateMemStream`, `IStream_*`, `SHReg*`, `StrFormat*`, `AssocQueryString`, `QISearch`, chuyển màu. Nhóm hộp thoại và bảng thuộc tính: chuyển GUI-18.
- **Đạt khi:** bài thử đường dẫn và URL 400 trường hợp giống Windows; `ShellExecute` mở trang web hiện đúng một câu hỏi trong app; mở EXE phụ rồi chờ nó xong nhận đúng mã thoát.

## I. Quyền, hệ thống, dịch vụ, ngôn ngữ

### NT-33 · Token, SID, quyền và UAC
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: không
- **Vì sao:** thư viện đa tiến trình và bộ cài dựng mô tả bảo mật rồi đọc lại. Nay `ConvertStringSecurityDescriptorToSecurityDescriptor` trả mô tả rỗng, `SetEntriesInAcl` trả danh sách trống, `AddAccessAllowedAce` không ghi gì.
- **Làm:** `engine/nt_quyen.c`.
  - Phần thuần bộ nhớ làm đúng hết: SID, ACL, ACE các loại, mô tả bảo mật dạng tuyệt đối và tương đối, SDDL hai chiều, `AccessCheck`, `MapGenericMask`, `CreateWellKnownSid`, `LookupAccountSid`, `LookupPrivilegeName`, LUID.
  - Token là đối tượng thật: người dùng, nhóm, quyền, mức tin cậy, kiểu nâng quyền, `DuplicateTokenEx`, `CreateRestrictedToken`, giả danh theo luồng (`SetThreadToken`, `RevertToSelf`).
  - UAC: chương trình thường chạy với token không nâng quyền. Manifest đòi quản trị, hoặc `runas`, thì chạy với token đã nâng, không hỏi, vì nâng quyền chỉ có nghĩa trong ổ C: ảo và không cho thêm quyền gì trên điện thoại.
  - Tệp và khóa registry trả mô tả bảo mật mặc định hợp lệ. Engine cất mô tả được đặt nhưng không dùng nó để chặn; ghi vào Program Files và HKLM luôn được, để game cũ không cần chế độ ảo hoá.
  - LSA, chính sách kiểm toán, EFS, Safer: trả "không có quyền" hoặc "không hỗ trợ", không trả thành công giả.
- **Đạt khi:** 200 chuỗi SDDL đổi đi đổi lại giống Windows; `guest/sys.c` thêm 80 phép kiểm token và ACL; thư viện hộp cát của trình duyệt nhúng khởi động được ở chế độ tắt hộp cát.

### NT-34 · Phiên, nguồn điện, hiệu năng, nhật ký sự kiện
Mốc: M3 | Cỡ: M | Mức: nên | Cần trước: không
- **Vì sao:** wtsapi32 và powrprof chưa có hàm nào. Unity, Unreal và SDL đăng ký báo ngủ và khóa màn hình; vài thư viện đo xung CPU qua `CallNtPowerInformation`.
- **Làm:**
  - wtsapi32: liệt kê phiên, `WTSQuerySessionInformation`, `WTSRegisterSessionNotification` (báo khi app xuống nền), `WTSEnumerateProcesses`, `WTSFreeMemory`.
  - powrprof: `CallNtPowerInformation` lớp 11, `PowerGetActiveScheme`, đọc và ghi giá trị của kế hoạch điện trong registry, `PowerRegisterSuspendResumeNotification`, chế độ hiệu năng hiệu lực. `GetSystemPowerStatus` lấy pin thật. `SetThreadExecutionState` giữ màn hình sáng qua app. `SetSuspendState`: từ chối.
  - psapi: `QueryWorkingSetEx`, `GetPerformanceInfo` (nay trả toàn số 0), `EnumDeviceDrivers`, `EnumPageFiles`. `CreateMemoryResourceNotification` nối với báo thiếu RAM của Android. `GetProcessIoCounters` đếm thật. `pdh.dll`: bộ đếm CPU, RAM, đĩa của chính tiến trình.
  - `GlobalMemoryStatusEx`: báo mức mà app thật sự cho game dùng, không báo cả RAM của máy.
  - ETW: nhận đăng ký, `EventEnabled` trả 0, `StartTrace` trả từ chối. Nhật ký sự kiện ghi vào tệp, `ReportEvent` và `ReadEventLog` dùng chung tệp đó. WER ghi vào nhật ký sự cố của NT-23, không gửi đi đâu.
- **Đạt khi:** bài thử nhận đủ ba thông báo khi app xuống nền, trở lại, và khi cắm sạc; mọi hàm trong danh sách trả giá trị hợp lý theo bảng khoảng cho phép.

### NT-35 · Dịch vụ Windows tối thiểu
Mốc: M7 | Cỡ: L | Mức: nên | Cần trước: NT-02, NT-12
- **Vì sao:** trình khởi chạy và bộ cài đặt dịch vụ nền, MSI cũng là một dịch vụ. Nay `OpenSCManager` luôn từ chối.
- **Làm:** quản lý dịch vụ nằm trong môi giới, danh sách cất ở `CurrentControlSet\Services`. `CreateService`, `StartService`, `ControlService`, `QueryServiceStatusEx`, `ChangeServiceConfig2`, `EnumServicesStatusEx`, `StartServiceCtrlDispatcher`, `RegisterServiceCtrlHandlerEx`, `SetServiceStatus`, phụ thuộc, tự khởi động lại. Lệnh `sc.exe`, `net start`.
  - Dịch vụ chỉ chạy khi có chương trình của ổ C: đang chạy. Tắt chương trình cuối thì dừng dịch vụ theo đúng trình tự.
  - Hỏi trạng thái dịch vụ của Windows mà engine không có: trả 1060, trừ các dịch vụ engine làm thật vai trò đó (tiếng, nhật ký sự kiện, RPC).
  - Driver nhân (`SERVICE_KERNEL_DRIVER`): ghi được cấu hình, khởi động thì trả lỗi 1275. Không có tầng nhân để nạp, kể cả driver của chống gian lận.
- **Đạt khi:** một EXE dịch vụ thử cài, chạy, dừng, gỡ; phụ thuộc hai tầng chạy đúng thứ tự.

### NT-36 · Ngôn ngữ: bảng mã, so chuỗi, chuẩn hoá, thông điệp
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: không
- **Vì sao:** game Nhật cũ cần bảng mã 932, phần mềm Việt cũ cần 1258. Nay mọi bảng mã một byte đều dùng bảng 1252, chỉ có vùng en-US, `NormalizeString` trả nguyên văn, và `ACP` là UTF-8 cho mọi chương trình.
- **Làm:** `engine/nt_nls.c` và `tools/nls.py`. Công cụ dựng một tệp `nls.bin` từ dữ liệu Unicode, CLDR và các bảng mã của Microsoft mà Unicode công bố.
  - Bảng mã: 437, 720, 737, 775, 850, 852, 855, 857, 858, 862, 866, 874, 932, 936, 949, 950, 1250 tới 1258, 10000, 20127, 20866, 28591 tới 28605, 51932, 54936, 65000, 65001. Byte dẫn, ký tự gần đúng, `CP_ACP` theo chương trình.
  - `ACP` mặc định đổi thành 1252 như Windows tiếng Anh, chọn được theo từng EXE; UTF-8 khi manifest xin. Mọi hàm bản A phải đổi qua `ACP` ở một chỗ duy nhất, thay cách coi mọi chuỗi hẹp là UTF-8 hiện nay. Việc này đụng cả `STR` trong `nt_core.c`, `nt_user.c`, `nt_gdi.c`.
  - Tiếng Việt: chữ dựng sẵn và chữ tổ hợp, 1258 dùng dấu tổ hợp nên khi đổi phải tách và ghép dấu thanh.
  - `NormalizeString` bốn dạng, `IsNormalizedString`, `FoldString`, `IdnToAscii`, `GetStringTypeW` theo dữ liệu Unicode (nay đoán theo khoảng).
  - So chuỗi: `CompareString`, `LCMapString` với khóa sắp xếp, `FindNLSString`, luật riêng cho vi, ja, ko, zh, sv, de. Bảng trọng số lấy từ CLDR nên thứ tự có thể khác Windows ở ký tự hiếm; ghi rõ trong tài liệu.
  - Vùng: `GetLocaleInfoEx` cho khoảng 40 vùng, tên tháng ngày, tiền tệ, lịch, `SetThreadLocale`, `EnumSystemLocalesEx`, `GetUserPreferredUILanguages`, `MUI` và lùi ngôn ngữ của tài nguyên.
  - `FormatMessage`: đọc bảng thông điệp trong module (cờ FROM_HMODULE, nay bỏ qua), bảng lỗi hệ thống tự viết bằng tiếng Anh và tiếng Việt cho mã Win32, NTSTATUS, Winsock, HRESULT hay gặp.
- **Đạt khi:** đổi hai chiều mọi ký tự của mọi bảng mã khớp bảng công bố; bộ thử chuẩn hoá của Unicode đạt hết; EXE thử đặt `ACP` 932 mở đúng tệp tên tiếng Nhật; đoạn văn tiếng Việt qua 1258 và UTF-16 đi về nguyên vẹn.

### NT-37 · Hộp cát: EXE được đụng tới gì trên điện thoại
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: NT-01, AND-05, AND-19
- **Vì sao:** engine và mã Windows ở chung một vùng địa chỉ, nên EXE xấu ghi đè được engine. Vì vậy ranh giới tin cậy phải là tiến trình, không phải bảng kiểm trong engine. Nay ổ Z: mở thẳng gốc của máy.
- **Làm:**
  - Tiến trình chạy EXE đã tách khỏi thư viện của app ở AND-05. Không truyền cho nó mã đăng nhập, khóa, tệp cấu hình của app; môi trường được lọc sạch; lời gọi ngược sang Java chỉ có một danh sách ngắn đã biết.
  - Môi giới coi mọi thông điệp từ EXE là dữ liệu lạ: kiểm độ dài, kiểm số hiệu, chỉ cho đụng tới tiến trình và tệp thuộc ổ của mình. `TerminateProcess` chỉ nhận PID trong bảng.
  - Ổ Z: tắt và ổ khác theo bảng của AND-19; mỗi thư mục người dùng chọn được đặt chỉ đọc.
  - Đường dẫn: giải từng cấp, liên kết trỏ ra ngoài ổ thì từ chối. Dùng `openat2` nếu máy cho, không thì tự đi từng cấp.
  - Bộ lọc `seccomp` của riêng engine cho tiến trình khách: cấm `ptrace` và cấm chạy tệp ngoài `vigil-run`. Bật sau khi NT-01 ổn định.
  - Mạng theo ba mức của NET-06. Micro, vị trí, danh bạ: app không xin quyền nếu chưa có tính năng cần tới.
  - Trang giới thiệu ghi rõ điều hộp cát không bảo đảm: EXE độc hại vẫn đọc và xoá được mọi thứ trong ổ mà người dùng đã cho nó.
- **Đạt khi:** `guest/xau.c` thử 30 cách ra ngoài (dấu `..`, liên kết, `\\?\`, `/proc`, gọi cửa API với số lạ, gửi gói hỏng cho môi giới), không cách nào đọc được tệp mốc đặt ngoài ổ; gửi 1 triệu gói ngẫu nhiên không làm môi giới chết.

### NT-38 · Chống gian lận và bảo vệ bản quyền: ranh giới rõ ràng
Mốc: M5 | Cỡ: S | Mức: bắt buộc | Cần trước: NT-20, NT-39
- **Vì sao:** Elden Ring có chế độ trực tuyến kèm chống gian lận. Dự án chỉ chạy ngoại tuyến, đúng cách Vigil PC đang làm, và không được tạo cảm giác rằng engine giúp vượt bảo vệ.
- **Làm:**
  - Tệp `docs/khong-ho-tro.md` và thông báo trong app: chống gian lận có driver nhân, chống gian lận chạy ở tầng người dùng, bảo vệ bản quyền gắn phần cứng đều "không hỗ trợ". Trò chơi cần chúng để vào mạng thì chỉ chơi được phần ngoại tuyến nếu chính trò chơi cho phép. Cùng một câu chữ với NET-07.
  - App nhận ra tệp của các hệ chống gian lận quen thuộc cạnh EXE để báo trước. Không nạp, không thay, không giả câu trả lời của chúng.
  - Luật cho người viết mã: hàm nhân chỉ được trả lời như Windows trả lời một chương trình bất kỳ. Cấm nhánh mã theo tên lớp bảo vệ, cấm giấu hoặc bịa thông tin để qua kiểm tra. Engine tự nhận là Vigil ở SMBIOS và chuỗi CPU.
  - Lỗi do hành vi nhân sai (sai mã trả về, sai CONTEXT) thì vẫn sửa, vì đó là tính đúng cho mọi chương trình, và phải kèm bài thử không dính tới lớp bảo vệ nào.
- **Đạt khi:** `tools/soatma.sh` không tìm thấy tên lớp bảo vệ nào trong mã engine ngoài bảng nhận diện để báo; mở một game có chống gian lận nhân thì app báo trước khi chạy.

### NT-39 · Hàm chưa có và hàm vỏ: báo rõ, không chết thầm
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: TST-01
- **Vì sao:** gọi một hàm chưa có làm engine dừng ngay, kể cả khi hàm đó không quan trọng. Ngược lại, hơn 140 hàm trả hằng số trong các DLL của chương này có thể gây lỗi thầm lặng.
- **Làm:**
  - `tools/kieutra.py` đọc khai báo hàm từ tệp tiêu đề của mingw, sinh bảng kiểu trả về. Hàm chưa có trả đúng kiểu thất bại: HRESULT 0x80004001, NTSTATUS 0xC0000002, BOOL 0 với lỗi 120, LSTATUS 120, con trỏ NULL. Ba chế độ: dừng, trả thất bại, hỏi.
  - Mỗi hàm thiếu hoặc vỏ bị gọi thì ghi một lần vào `thieu.json` của lần chạy, kèm tên EXE và nơi gọi. Bảng kết quả tự động của chương 6 gom lại thành thứ tự việc phải làm theo số game cần.
  - `vigil-run --check` quét cả thư mục game, gồm DLL và bảng nạp trễ, để biết trước.
  - Soát từng hàm vỏ của kernel32 (82), advapi32 (26), shell32 (18), ole32 (9), ntdll (2), ucrt (2), bcrypt, psapi: hoặc trả hằng số là đúng (ghi chú tại chỗ), hoặc trỏ tới việc trong chương này.
  - Quét nốt sau mỗi mốc: hàm nào có trong `thieu.json` của từ hai game trở lên thì phải viết trước khi sang mốc sau.
- **Đạt khi:** không còn hàm vỏ nào thiếu ghi chú; bộ 50 EXE của chương 6 chạy hết mà không lần nào dừng vì hàm chưa có.

## J. Bề rộng và tốc độ

### NT-40 · Bộ cài NSIS và Inno Setup
Mốc: M7 | Cỡ: M | Mức: bắt buộc | Cần trước: NT-33, NT-44, GUI-18
- **Vì sao:** phần lớn phần mềm miễn phí và game mua lẻ phát hành bằng hai loại này, và phần khởi động của chúng gần như luôn là 32 bit.
- **Làm:** chạy bộ cài thật, không tự bung. Các chỗ phải đúng: tự giải nén vào thư mục tạm, mở lại chính mình với quyền nâng, tạo lối tắt, khóa `Uninstall`, đăng ký DLL bằng `regsvr32`, thay tệp đang mở lúc khởi động lại, `SetupAPI` phần đọc INF và CAB, `RestartManager` tối thiểu, `msiexec` nối sang NT-41.
  - Màn hình cài phần mềm và danh sách lối tắt mới do GUI-20 lo.
- **Đạt khi:** 20 bộ cài phổ biến (10 NSIS, 10 Inno) cài, chạy được chương trình, rồi gỡ sạch tệp và khóa registry.

### NT-41 · MSI
Mốc: M7 | Cỡ: XL | Mức: nên | Cần trước: NT-25, NT-35, NT-44
- **Vì sao:** gói runtime của Microsoft, phần mềm văn phòng và nhiều trình khởi chạy cài bằng tệp .msi.
- **Làm:** `engine/msi/`: đọc tệp phức hợp OLE (`StgOpenStorage`), bảng cơ sở dữ liệu MSI, câu SQL tối thiểu của MSI, thứ tự hành động, điều kiện, thư mục, tính năng, thành phần, tệp từ CAB, registry, lối tắt, dịch vụ, hành động tuỳ biến gọi DLL và EXE, hoàn tác khi lỗi, sửa và gỡ, transform. `msi.dll` cho phần API mà bộ cài gọi, `msiexec.exe` cho dòng lệnh. Giao diện hộp thoại của MSI vẽ bằng GUI-06 và GUI-07, chế độ im lặng làm trước.
- **Đạt khi:** `vc_redist.x64.exe` thật và 10 gói .msi phổ biến cài im lặng thành công, gỡ ra không để lại khóa thừa.
- **Lùi:** chưa xong thì giữ cách lấy tệp thẳng của NT-25 cho các gói runtime.

### NT-42 · .NET hiện đại (CoreCLR) như một chương trình khách
Mốc: M7 | Cỡ: L | Mức: bắt buộc | Cần trước: NT-18, NT-19, NT-21, NT-26, NT-36, MEM-04, MEM-09
- **Vì sao:** nhiều công cụ và game mới (Godot C#, MonoGame, FNA, trình khởi chạy) mang theo CoreCLR. Nó là thử thách tổng hợp nặng nhất cho nhân Windows.
- **Làm:** không viết lại .NET. Chạy đúng bản Windows x64 của nó, tự mang theo hoặc người dùng cài. Danh sách phải đúng:
  - Dừng luồng ở điểm bất kỳ và lấy CONTEXT chính xác, sửa địa chỉ về trên ngăn xếp, `QueueUserAPC2` kiểu đặc biệt, để bộ dọn rác dừng được mọi luồng.
  - Lỗi đọc địa chỉ gần 0 thành ngoại lệ qua VEH, `RtlInstallFunctionTableCallback`, `RtlAddGrowableFunctionTable` cho mã sinh lúc chạy.
  - Hai khung nhìn ghi và chạy của cùng vùng (NT-18). Có thể tắt bằng biến môi trường của .NET, nhưng không được phụ thuộc vào cách đó.
  - Theo dõi trang đã ghi của MEM-09 và vùng giữ chỗ rất lớn của MEM-04.
  - `FlushProcessWriteBuffers` nhanh (NT-05), thông tin nhóm nhân và NUMA, ICU hoặc NLS, ống có tên cho chẩn đoán.
- **Đạt khi:** bản Windows x64 của .NET 8 chạy chương trình thử gồm async, dọn rác nhiều luồng, phản chiếu, biểu thức chính quy, tệp nén, JSON, 1 giờ không lỗi; một game MonoGame mẫu vào được cảnh chơi.

### NT-43 · .NET Framework và chương trình .NET cũ
Mốc: M7 | Cỡ: XL | Mức: nên | Cần trước: NT-30, NT-42, NT-44
- **Vì sao:** game XNA, công cụ Windows Forms, trình khởi chạy cũ. Lưu ý: game Unity không cần phần này, vì Unity mang theo Mono riêng, sẽ kiểm ngay từ M3.
- **Làm:** `mscoree.dll` tích hợp: `_CorExeMain`, `CLRCreateInstance`, `ICLRMetaHost`, chọn phiên bản theo tệp `.config`.
  - Đường chính: bản Mono cho Windows x64 và x86 đặt ở `C:\Windows\Mono`, theo giấy phép của Mono, tải riêng khi cần.
  - Đường phụ: .NET Framework của Microsoft do người dùng tự cài bằng bộ cài chính thức. Đường này cần MSI, dịch vụ và WMI chạy tốt; chưa kiểm.
  - Windows Forms cần GUI-07 và GUI-16. WPF cần D3D9 và bộ dựng chữ riêng: để sau cùng.
- **Đạt khi:** 10 chương trình Windows Forms và 5 game XNA mã mở chạy qua cảnh đầu.
- **Lùi:** chương trình không chạy với Mono thì ghi vào bảng tương thích, không vá riêng từng tên.

### NT-44 · Tầng 32 bit cho Windows API
Mốc: M7 | Cỡ: XL | Mức: bắt buộc | Cần trước: NT-02, NT-10, NT-12, NT-19, NT-21, NT-36, CPU-32
- **Vì sao:** gần như mọi game trước 2012, bộ cài và phần mềm văn phòng nhẹ là 32 bit. Lệnh máy ở CPU-31, vùng 4 GB thấp và đoạn FS ở CPU-32; ở đây là con trỏ 4 byte và cấu trúc khác cỡ.
- **Làm:**
  - PEB32, TEB32, danh sách module 32 bit, handle và con trỏ cắt còn 32 bit.
  - `tools/cau32.py`: đọc tệp tiêu đề bằng trình phân tích của clang, so bố cục cấu trúc 32 và 64 bit, sinh mã đổi hai chiều cho tham số, cấu trúc lồng con trỏ, mảng con trỏ và giao diện COM. Hàm mà công cụ không chắc (chỗ `void *` hay hợp) thì viết tay, có danh sách.
  - Mỗi hàm cần đúng số byte tham số để dọn ngăn xếp kiểu `stdcall`; `cdecl`, `fastcall`, `thiscall` cho CRT và C++. Tên xuất có trang trí `_Ten@8`.
  - Gọi ngược: thủ tục cửa sổ, callback, hàm so sánh, điểm vào luồng theo quy ước 32 bit.
  - Ngoại lệ 32 bit khác hẳn: chuỗi bộ xử lý ở `fs:[0]`, `_except_handler3`, `_except_handler4`, `__CxxFrameHandler3` bản x86, `RtlUnwind`, CONTEXT 32 bit.
  - Chuyển hướng `System32` sang `SysWOW64`, `WOW6432Node`, `Program Files (x86)`, `IsWow64Process`, `GetNativeSystemInfo`, tiến trình 32 bit mở tiến trình 64 bit và ngược lại.
  - CRT 32 bit: x87 là số thực mặc định, `_ftol2`, hàm `_CI*`, khung bảo vệ. FILE và locale có bố cục khác.
- **Đạt khi:** toàn bộ EXE thử của `engine/guest` dựng lại bản 32 bit và đạt; công cụ in tỷ lệ hàm được đổi tự động; 5 game Direct3D 9 32 bit vào được cảnh chơi cùng chương 3.
- **Lùi:** nhóm hàm nào chưa đổi được thì NT-39 báo rõ tên, không cho chạy với cấu trúc sai cỡ.

### NT-45 · Gọt hàm Windows nóng theo hồ sơ game thật
Mốc: M6 | Cỡ: M | Mức: bắt buộc | Cần trước: CPU-27, CPU-29, NT-04, NT-08
- **Vì sao:** CPU-27 làm rẻ lối vào API. Việc này làm rẻ chính các hàm. Ở bản Wine, ntdll và nhân chiếm 10,2% CPU của Elden Ring lúc nóng; để vượt bản đó thì phần của engine phải nhỏ hơn, và phải biết bằng số đo.
- **Làm:**
  - Thống kê theo hàm: số lần gọi, tổng thời gian, thời gian nằm trong lệnh gọi nhân của Linux, luồng nào gọi. Bật bằng `--stats` và công tắc trong app, ghi vào sổ khung theo từng khung.
  - Lấy hồ sơ 60 giây ở cùng một cảnh, cùng máy, của ít nhất ba game khác loại. Xếp hạng theo thời gian nằm trên đường găng, không theo tổng.
  - Với mỗi hàm trong nhóm chiếm 90% thời gian: bỏ khóa thừa, bỏ lệnh gọi nhân thừa (ví dụ `lseek` sau mỗi lần đọc, `futex` khi không ai chờ), gộp đổi quyền trang, tránh chép hai lần, dùng NEON cho chép và dò chuỗi.
  - Critical section và SRW: thời gian quay trước khi ngủ chọn theo số đo của máy, và cho nhạc trưởng thử. Giá trị quay mà game đặt vẫn được tôn trọng làm trần.
  - Mỗi thay đổi một công tắc, so A B B A theo quy trình của SYN-01, ghi cả lần không lãi.
- **Đạt khi:** có bảng 20 hàm nóng nhất trước và sau cho ba game; tổng phần Windows API và lệnh gọi nhân trên đường găng nhỏ hơn bản Wine và Box64 ở cùng cảnh, cùng máy.

## Bảng soát sót

| Nhóm | Việc lo |
|---|---|
| kernel32: tiến trình, `CreateProcess*`, thuộc tính luồng khởi động, `WinExec` | NT-01 |
| kernel32: job, `JobObject*`, gỡ lỗi `Debug*`, `WaitForDebugEvent*`, toolhelp | NT-03 |
| kernel32: ống có tên, mailslot, không gian tên riêng, biên (`BoundaryDescriptor`) | NT-02 |
| kernel32: event, semaphore, mutex, rào đồng bộ, pool luồng, `Threadpool*`, cổng hoàn tất | NT-04 |
| kernel32: ưu tiên, nhân, `CpuSet*`, NUMA, nhóm nhân, `SetThreadInformation` | NT-05 |
| kernel32: giờ, hẹn giờ, `QueryIdleProcessorCycleTime`, múi giờ | NT-06, NT-13 |
| kernel32: heap, `Heap32*`, `Global*`, `Local*`; thông báo thiếu RAM | MEM-06; NT-34 |
| Đóng tiến trình, thứ tự DllMain, `FatalExit` | NT-07 |
| kernel32: bộ nhớ ảo, `VirtualAlloc2`, trang ghi, `PrefetchVirtualMemory`, `Offer*`, trang lớn, trang canh | MEM-02 tới MEM-09, MEM-12 |
| kernel32: đọc ghi, hủy, scatter và gather, IoRing | NT-08 (IoRing: trả "không hỗ trợ") |
| kernel32: đường dẫn, tìm tệp, báo thay đổi, `Find*Volume*`, gắn ổ, tên ngắn, luồng phụ, liên kết | NT-09, NT-10 |
| kernel32: console, `PseudoConsole`, bí danh console | NT-11 (bí danh và phông console cũ: không làm) |
| kernel32: tài nguyên, `EnumResource*Ex`, `BeginUpdateResource`, MUI | NT-16, NT-36, sửa tài nguyên ở NT-40 |
| kernel32: ActCtx, `DllDirectory`, API set, nạp trễ | NT-14, NT-16 |
| kernel32: NLS, vùng, lịch, IDN, `Geo*`, `FoldString`, `FormatMessage` | NT-36 |
| kernel32: hồ sơ .ini (`WriteProfile*`, `PrivateProfileStruct*`), atom, LZ, `IsBad*` | NT-39 (quét nốt) |
| kernel32: XState, `CopyContext`; `RaiseFailFast` | CPU-11; NT-21 |
| kernel32: WER, `RegisterApplicationRestart`, khôi phục | NT-23, NT-34 |
| kernel32: gói ứng dụng Store (`Package*`, `AppPolicy*`, `State*`) | không làm phần app Store; trả đúng "không phải gói" |
| kernel32: cổng nối tiếp `Comm*` | không làm: điện thoại không có, trả lỗi 2 khi mở COMn |
| kernel32: băng từ, VDM và DOS, enclave, UMS, giao dịch `*Transacted`, trang vật lý AWE, firmware ghi | không làm: phần cứng hoặc tính năng đã bị Windows bỏ; trả lỗi đúng |
| kernel32: hàm nội bộ `Base*`, `Basep*`, `Quirk*`, `Termsrv*`, `Werp*`, `uaw_*` | không làm: không có tài liệu, chương trình thường không nhập |
| ntdll: `Nt*`, `Rtl*`, `Ldr*`, `Zw*`, PEB, TEB | NT-19 |
| ntdll: `Tp*` | NT-04 |
| ntdll: `Etw*`, `Evt*` | NT-34 (nhận, không ghi vết) |
| ntdll: `Alpc*`, `Csr*`, `Ship*`, `Sb*`, WNF, giao dịch, enclave, boot, `NtLoadDriver` | không làm: giao thức riêng của các tiến trình hệ thống |
| Lệnh `syscall`, `int 2e`; `int 29h` và ngắt khác | NT-20; CPU-06 |
| Trang dùng chung 0x7FFE0000 | NT-06, NT-17 |
| advapi32: `Reg*` | NT-12 |
| advapi32: token, SID, ACL, SDDL, `Trustee*`, `Logon*` | NT-33 (đăng nhập tài khoản khác: từ chối) |
| advapi32: dịch vụ `*Service*` | NT-35 |
| advapi32: `Crypt*`, `Cred*`, `SystemFunction0xx`, MD4, MD5, SHA | NT-26 (ngoài 036, 040, 041: không làm) |
| advapi32: ETW, `Event*`, `Trace*`, nhật ký sự kiện, `Perf*`, `Wmi*` nội bộ | NT-34 |
| advapi32: EFS, `Audit*`, `Safer*`, `Lsa*`, tắt máy từ xa | không làm: chính sách máy chủ; trả từ chối |
| psapi | NT-03, NT-34 |
| version (`VerInstallFile`, `VerFindFile`) | NT-39, NT-40 |
| userenv | NT-13 (chính sách nhóm: không làm) |
| powrprof, wtsapi32 | NT-34 (điều khiển từ xa, kênh ảo RDP: không làm) |
| secur32 | NT-27 (NTLM, Kerberos, SASL: không làm) |
| rpcrt4: UUID | NT-28 |
| rpcrt4: NDR, `Rpc*`, proxy và stub | NT-30 (RPC qua mạng ngoài máy: không làm) |
| setupapi, cfgmgr32: liệt kê thiết bị | NT-31 (cài driver: không làm) |
| setupapi: INF, CAB, hàng đợi tệp | NT-40 |
| dbghelp | NT-23 (máy chủ ký hiệu và PDB: để sau) |
| msvcrt, ucrtbase | NT-24, `qsort` nhanh ở CPU-27 |
| vcruntime140, ngoại lệ C++, RTTI | NT-21, NT-22 |
| msvcp140, concrt140, vcomp140, mfc | NT-25 (người dùng cung cấp tệp) |
| CRT gỡ lỗi (`ucrtbased`, `msvcp140d`) | không làm: Microsoft không cho phân phối; tệp người dùng đặt cạnh EXE vẫn nạp |
| shell32, shlwapi | NT-32; hộp thoại, PIDL đầy đủ, lối tắt ở GUI-18; khay, kéo thả ở GUI-09 |
| ole32: nền, luồng, căn hộ | NT-28 |
| ole32: tệp phức hợp `Stg*` | NT-41 |
| ole32: nhúng và liên kết OLE, `Ole*` có cửa sổ, DCOM | OLE có cửa sổ ở chương 4, DCOM: không làm |
| ole32: hàm `*_UserMarshal`, moniker hợp | NT-30 |
| oleaut32: VARIANT, SAFEARRAY, số thứ tự | NT-29 |
| oleaut32: thư viện kiểu | NT-30 |
| combase: `Ro*`, HSTRING | NT-30 |
| propsys | NT-29 |
| WMI (`wbemprox`) | NT-31 |
| bcrypt, bcryptprimitives, ncrypt | NT-26 (TPM: không làm) |
| crypt32, wintrust, Schannel | NT-27 trên NET-04 (`CryptProtectData` ở NT-26) |
| pdh | NT-34 |
| msi, msiexec, `regsvr32`, `reg`, `sc`, `cmd` | NT-41, NT-40, NT-12, NT-35, NT-11 |
| mscoree, CoreCLR, Mono, .NET Framework | NT-42, NT-43 |
| Java | chạy bản Windows x64 đi kèm như chương trình thường; kiểm cùng NT-42, không có việc riêng |
| Chương trình 32 bit | NT-44, CPU-31, CPU-32 |
| Chương trình 16 bit, DOS | không làm: Windows x64 cũng không chạy |
| EXE ARM64 của Windows | không làm trong 5.x: nhận dạng và báo (NT-18) |
| App Store (UWP, WinRT) | không làm trong 5.x: cần cả hệ thống gói riêng. Chương trình thường gọi vài lớp WinRT thì NT-30 lo |
| Driver nhân Windows, chống gian lận, bảo vệ gắn phần cứng | không hỗ trợ (NT-35, NT-38) |
| Tiến trình đa người dùng, miền Windows, Active Directory | không làm: máy chỉ có một người dùng ảo |
| An toàn của điện thoại | NT-37, NET-06, AND-19 |
| Tốc độ của chính các hàm Windows | NT-04, NT-08, NT-09, NT-45 |
| Hàm chưa có và hàm vỏ | NT-39 |
