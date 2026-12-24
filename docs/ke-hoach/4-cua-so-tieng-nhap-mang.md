# Chương 4: Cửa sổ, tiếng, nhập liệu và mạng

Chương này lo mọi thứ người dùng nhìn thấy, nghe thấy, chạm vào, cộng với đường mạng: user32, gdi32, chữ, hộp thoại, màn hình nền, mười mấy DLL tiếng và phim, tay cầm, bàn phím, winsock và TLS.
Phần đã có và không viết lại: cây cửa sổ, hàng đợi thông điệp, ghép màn hình bằng phần mềm, nút, nhãn, ô nhập một dòng, phần lớn phép vẽ GDI trên mặt 32 bit, bộ nhớ tạm trong một tiến trình, raw input chuột và phím, `waveOut` chạy đúng nhịp nhưng câm.
Phần chưa có gì: màn hình thật, phông chữ thật, menu, hộp thoại, COM của tiếng và phim, tay cầm, mọi hàm mạng.
Thứ tự làm: màn hình thật, lớp nhập chung và lớp tiếng chung trước (M1). Kế đó là phông chữ, hộp thoại, WASAPI, XAudio2, DirectSound, socket (M3). Menu, điều khiển, GDI+, vỏ Windows, trình khởi chạy đi sau (M3 tới M7).
Cách kiểm chung: cùng một EXE thử chạy trên Windows thật một lần để lấy bản ghi chuẩn, rồi so engine với bản ghi đó (GUI-02).
Rủi ro 1: hai tiến trình trở lên cùng có cửa sổ (GUI-10). Mã hiện giữ mọi thứ trong biến toàn cục của một tiến trình, nên phải tách trạng thái chung ra vùng nhớ dùng chung.
Rủi ro 2: phim trong game (SND-06, SND-07). Android có sẵn bộ giải mã H.264 và AAC nhưng thường không có WMV, WMA, và mỗi game nối Media Foundation một kiểu.
Rủi ro 3: chữ phải rộng đúng như Windows. Phông thay thế lệch một điểm mỗi chữ là chữ tràn khỏi nút, nên cần phông cùng số đo và cách làm tròn giống GDI (GUI-11, GUI-12).
Đường vẽ của Vulkan và DirectX thuộc chương 3. Chương này chỉ cấp cho nó một mặt vẽ đúng chỗ, đúng cỡ, đúng thứ tự.

---

## A. Cửa sổ và hình

### GUI-01 · Màn hình thật thay màn hình giả
Mốc: M1 | Cỡ: L | Mức: bắt buộc | Cần trước: AND-01
- **Vì sao:** `screen.c` chỉ có backend headless ghi ảnh ra tệp, còn `screen_android` mới là một dòng khai báo trong `screen.h`. Mọi EXE có cửa sổ đều cần việc này.
- **Làm:**
  - Viết `engine/screen_android.c` theo đúng `ScreenBackend` (`open`, `present`, `poll`). App giữ `SurfaceView`, đưa `Surface` xuống qua JNI, phía C đổi thành `ANativeWindow` và tự đếm lượt giữ bằng `ANativeWindow_acquire` và `ANativeWindow_release`.
  - `present`: đặt cỡ bộ đệm bằng `ANativeWindow_setBuffersGeometry` theo cỡ màn hình ảo để phần cứng tự phóng, khoá, chép, trả. Điểm ảnh của engine là BGRX còn cửa sổ Android là RGBX, nên phép chép phải đổi chỗ hai kênh bằng NEON và theo đúng `stride`.
  - Thêm danh sách vùng bẩn vào `present`. `ANativeWindow_lock` trả lại vùng thật sự phải vẽ (bộ đệm xoay vòng nên có thể rộng hơn), chỉ chép vùng đó.
  - Nhịp: một luồng có `ALooper` nhận `AChoreographer`, cấp mốc vsync cho `screen_show`. `DwmFlush` hiện chờ theo lưới 60 Hz cố định, phải đổi sang mốc này.
  - Mất mặt vẽ: app lo vòng đời (AND-13). Phía engine, hàm thả mặt vẽ chỉ được về khi khung đang chép đã xong. Trong lúc không có mặt vẽ, `present` về ngay, chương trình vẫn chạy, khung cuối nằm trong `desk` để vẽ lại khi có mặt mới.
  - `poll` được gọi khi đang giữ `gui_lock`, nên chỉ đọc vòng đệm không khoá của INP-01, không gọi Java. Có sự kiện mới thì gọi `screen_wake`, bỏ kiểu tự dậy hỏi theo `screen_poll_ms`.
  - Công tắc `VIGIL_SCREEN_BACKEND` chọn `headless` hoặc `android`, để phép thử cũ vẫn chạy ngay trên điện thoại.
- **Đạt khi:** `gui.exe` và `khoi.exe` chạy trên máy thật. Ảnh lấy bằng `PixelCopy` trùng từng điểm với ảnh headless của cùng khung ở tỉ lệ 1:1. Thả và gắn lại mặt vẽ 200 lần ngay giữa lúc đang chép không treo, không văng. Thời gian chép một khung 1280x720 được ghi vào sổ khung.
- **Lùi:** nếu khoá mặt vẽ từ C trục trặc trên máy nào, app vẽ một `Bitmap` lên `Canvas`, chậm hơn nhưng dùng được để thử.

### GUI-02 · Bản ghi chuẩn lấy từ Windows thật
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: không
- **Vì sao:** thứ tự thông điệp và từng điểm ảnh của GDI không có tài liệu đủ chi tiết. Không có chuẩn thì mỗi lần sửa cho chương trình này lại hỏng chương trình khác.
- **Làm:**
  - `guest/thong_diep.c`: chạy khoảng 40 tình huống (tạo, hiện, thu nhỏ, đổi cỡ, đổi tiêu điểm, đóng, hộp thoại, menu, cửa sổ con, hai luồng) và ghi mọi thông điệp nhận được kèm wParam, lParam đã bỏ phần ngẫu nhiên như HWND và giờ.
  - `guest/ve_gdi.c`: vẽ khoảng 200 ô nhỏ, mỗi ô một phép (đường, bút dày, đa giác, bo góc, chép ảnh, ROP, vùng cắt, kéo giãn), rồi ghi ra BMP.
  - `guest/chu.c`: in số đo chữ của các phông thường gặp ở nhiều cỡ, để kiểm GUI-11 và GUI-12.
  - Chạy một lần trên Windows 10 hoặc 11, cất kết quả vào `engine/tests/chuan/`. `run.sh` chạy cùng EXE trong engine rồi so. Chỗ cố ý khác thì ghi vào tệp ngoại lệ kèm lý do.
- **Đạt khi:** có đủ ba tệp chuẩn, `run.sh` in số dòng và số điểm ảnh khác, và con số đó chỉ được giảm qua mỗi bản.
- **Lùi:** việc này cần một máy Windows thật để chạy một lần. Khi chưa có, dùng tài liệu công khai của Microsoft làm chuẩn tạm và đánh dấu từng dòng là chưa kiểm.

### GUI-03 · Nhiều mặt vẽ cùng lúc: phần mềm và Vulkan
Mốc: M2 | Cỡ: L | Mức: bắt buộc | Cần trước: GUI-01, D3-05
- **Vì sao:** DXVK cần một mặt vẽ Vulkan cho đúng HWND, trong khi hộp thoại, trình khởi chạy và con trỏ vẫn vẽ bằng GDI. Một `ANativeWindow` đã bị CPU khoá thì Vulkan không nối vào được nữa.
- **Làm:**
  - Chia việc với chương 3: việc này giữ cây lớp (thứ tự, vị trí, cắt, độ trong) và các lớp phần mềm. D3-05 rồi D3-18 giữ ảnh và fence bên trong lớp Vulkan.
  - Từ Android 10 (API 29) mỗi cửa sổ cần lớp riêng là một `ASurfaceControl` con. Bản đầu cần `ANativeWindow` cho swapchain có sẵn thì app bọc lớp bằng `Surface(SurfaceControl)` rồi đưa xuống. Tầng ghép của Android lo chồng lớp, engine không tốn GPU.
  - Mỗi cửa sổ gốc có trường `lớp`: PHẦN MỀM hoặc VULKAN. Hàm `win_native_window(hwnd)` tạo lớp VULKAN và trả mặt vẽ cho `vulkan-1`. Các cửa sổ phần mềm nằm dưới và nằm trên cửa sổ Vulkan được ghép vào hai mặt chung, không mỗi cửa sổ một lớp.
  - Vị trí, cắt, độ trong, thứ tự của mọi lớp đổi trong một giao dịch (`ASurfaceTransaction`), để kéo cửa sổ không bị rách hai nửa.
  - Đường thẳng: một cửa sổ Vulkan phủ kín và không có gì đè lên thì ẩn hết lớp khác. Khung đi từ driver ra màn hình, không qua phép ghép nào của engine.
  - Trường hợp khó: swapchain nằm trong cửa sổ con (cắt theo cha); game vẽ GDI một màn chờ rồi mới tạo swapchain trên cùng HWND; `BitBlt` đọc từ cửa sổ Vulkan để chụp màn hình (đọc ngược qua chương 3); cửa sổ `WS_EX_LAYERED` nằm trên game; HWND bị huỷ khi swapchain còn sống.
  - `dwmapi`: `DwmGetCompositionTimingInfo` lấy số thật từ `AChoreographer`, `DwmSetWindowAttribute` nhận chế độ tối và che cửa sổ (cloak), `DwmExtendFrameIntoClientArea` đổi vùng khung. Ảnh thu nhỏ trả lỗi đúng mã cho tới GUI-19 và D3-44.
- **Đạt khi:** một EXE thử có cửa sổ Vulkan xoay tam giác, một hộp thoại GDI đè nửa trên và một cửa sổ trong suốt, kéo cả ba 60 giây không nhấp nháy. Khi game phủ kín, `dumpsys SurfaceFlinger` chỉ còn một lớp của app đang hiện.
- **Lùi:** Android 8 và 9 không có `SurfaceControl` cho app: dùng hai `SurfaceView` chồng nhau, một cho Vulkan, một trong suốt cho phần mềm, và chỉ cho một cửa sổ Vulkan cùng lúc.

### GUI-04 · Toàn màn hình, độ phân giải, xoay máy, DPI
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: GUI-01
- **Vì sao:** game đời D3D9 đổi độ phân giải bằng `ChangeDisplaySettings`, Unity và Unreal đọc `QueryDisplayConfig`. Hiện DPI luôn trả 96 và tần số màn hình là một số cố định.
- **Làm:**
  - Danh sách chế độ: cỡ thông dụng cộng cỡ thật của máy, tần số lấy từ `Display.getSupportedModes`. Đổi chế độ vẫn là đổi cỡ màn hình ảo như `gui_set_mode` đang làm, phần cứng phóng ảnh, giữ tỉ lệ, viền đen. Toạ độ chạm đi qua phép biến đổi ngược của cùng ma trận.
  - `CDS_FULLSCREEN` thuộc về tiến trình đã đặt nó: tiến trình thoát hoặc mất tiêu điểm thì trả chế độ cũ và gửi lại `WM_DISPLAYCHANGE`.
  - Xoay máy, gập mở, chia đôi màn hình: app báo cỡ mới (AND-14), engine chỉ đổi phép biến đổi, không đổi cỡ màn hình ảo, trừ khi người dùng bật chế độ theo cỡ máy.
  - DPI: người dùng chọn 100 tới 300%. Mỗi luồng có ngữ cảnh DPI. Chương trình không hiểu DPI thì được vẽ ở 96 rồi phóng, chương trình hiểu thì nhận `WM_DPICHANGED`, `GetDpiForWindow`, `GetSystemMetricsForDpi` đúng số.
  - `QueryDisplayConfig`, `GetDisplayConfigBufferSizes`, `DisplayConfigGetDeviceInfo`, `EnumDisplaySettingsEx`: một đường nối, một màn hình, số thật. D3-13 thử lại cùng các hàm này qua DXGI.
  - `SetDeviceGammaRamp`: cất bảng, áp bằng bảng tra khi chép khung phần mềm. Khung Vulkan thì đưa bảng cho chương 3.
  - Màn hình ngoài qua cáp hoặc không dây: báo là màn hình thứ hai, để mức sau.
- **Đạt khi:** EXE thử đổi qua mọi chế độ rồi bị giết giữa chừng, màn hình nền về đúng cỡ. Chạm vào bốn góc ở mọi cỡ và cả hai chiều xoay lệch không quá một điểm ảnh ảo.

### GUI-05 · Hộp thoại và MessageBox thật
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: GUI-01, INP-01
- **Vì sao:** `MessageBox` hiện chỉ in ra stderr rồi tự chọn câu trả lời, còn `DialogBoxParam` và `CreateDialogParam` là hằng số. Game báo lỗi, hỏi độ phân giải, hỏi giấy phép đều bằng hai thứ này.
- **Làm:**
  - Tệp mới `nt_dialog.c`. Đọc `DLGTEMPLATE` và `DLGTEMPLATEEX` (phông, lớp theo số hoặc tên, dữ liệu tạo thêm, canh 4 byte), đổi đơn vị hộp thoại sang điểm ảnh theo bề rộng trung bình của phông (`MapDialogRect`).
  - `DefDlgProc`: nút mặc định, `DM_GETDEFID`, giữ tiêu điểm khi mất kích hoạt, màu nền, `WM_NEXTDLGCTL`. `IsDialogMessage`: Tab, mũi tên trong nhóm, Enter, Esc, phím tắt có gạch chân.
  - Vòng lặp của hộp thoại chặn: khoá cửa sổ chủ, gửi `WM_INITDIALOG`, `WM_ENTERIDLE`, chịu được lồng nhau, chủ bị huỷ, `EndDialog` gọi ngay trong `WM_INITDIALOG`, `PostQuitMessage` bên trong vòng lặp.
  - `MessageBox` và `MessageBoxIndirect` dựng trên hộp thoại này: mọi bộ nút, biểu tượng, nút mặc định, `MB_TOPMOST`, `MB_SYSTEMMODAL`, Ctrl+C chép nội dung. Phải hiện được cả khi chương trình chưa tạo cửa sổ nào hoặc đang sắp văng.
  - Vùng chạm của nút tối thiểu 48 dp tính trên màn hình thật, nút nhỏ hơn thì nhận chạm rộng hơn hình vẽ.
  - `VIGIL_MSGBOX=auto` giữ hành vi cũ cho phép thử tự động. Mọi hộp thoại lỗi vẫn được ghi vào nhật ký.
- **Đạt khi:** ba tình huống hộp thoại của `thong_diep.exe` trùng bản ghi chuẩn. `hop_thoai.exe` có nút, ô nhập, nhóm chọn và hai hộp lồng nhau dùng được hết bằng ngón tay và bằng bàn phím. Hộp có danh sách sổ xuống chờ GUI-06.

### GUI-06 · Menu, điều khiển của user32, cửa sổ MDI
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: GUI-05, GUI-11
- **Vì sao:** menu hiện chỉ có handle giả. ListBox, ComboBox, ScrollBar, MDIClient tạo được nhưng trơ, chỉ có nền. Công cụ cấu hình của game đời D3D9 và trình sửa bản đồ dùng cả nhóm này.
- **Làm:**
  - Tệp mới `nt_menu.c`: bảng HMENU, nạp `MENU` và `MENUEX` từ tài nguyên, thanh menu nằm trong vùng khung (chỗ `MENU_H` đã chừa), cửa sổ bật lên lớp `#32768`, `TrackPopupMenuEx`, menu hệ thống, mục tự vẽ, `WM_INITMENU`, `WM_INITMENUPOPUP`, `WM_MENUSELECT`, `WM_MENUCOMMAND`, phím Alt và phím tắt.
  - Tệp mới `nt_ctl.c`, cùng kiểu `Native` với nút và nhãn: ListBox (nhiều cột, chọn nhiều, tự vẽ, không giữ chuỗi), ComboBox ba kiểu với danh sách bật ra khỏi cửa sổ cha, ScrollBar rời và thanh cuộn của cửa sổ. `SetScrollInfo` hiện chỉ cất số, phải vẽ, kéo, lặp khi giữ và gửi `WM_HSCROLL`, `WM_VSCROLL`.
  - Edit: nhiều dòng có cuộn, bôi đen nhiều dòng, hoàn tác, xuống dòng theo từ, tab stop, các lệnh `EM_*` còn thiếu, đo theo phông thật thay vì chia cho 8.
  - `ScrollWindowEx` dời điểm ảnh thật và chỉ vẽ lại phần lộ ra, thay cho việc vẽ lại hết như hiện nay.
  - MDI: `MDIClient`, `DefFrameProc`, `DefMDIChildProc`, xếp tầng, xếp ô, menu Window.
  - Vẽ: `DrawEdge`, `DrawFrameControl`, `DrawCaption`, `DrawState`, `DrawIconEx` có `DI_MASK`. `DlgDirList` và họ của nó đi qua danh sách tệp có sẵn.
- **Đạt khi:** EXE thử có đủ menu ba tầng, danh sách 100.000 dòng cuộn mượt, ô nhập nhiều dòng 1 MB. Chuỗi thông điệp menu trùng bản ghi chuẩn.

### GUI-07 · comctl32, RichEdit và giao diện theo chủ đề
Mốc: M7 | Cỡ: XL | Mức: bắt buộc | Cần trước: GUI-06, GUI-12, GUI-15
- **Vì sao:** bộ cài (NSIS, Inno Setup, InstallShield), trình khởi chạy cũ và phần mềm văn phòng dựng trên nhóm này. Hiện mười lớp điều khiển chung (ListView, TreeView, Toolbar...) chỉ là nền trống và ImageList là hằng số.
- **Làm:** làm theo thứ tự chương trình cần, mỗi nhóm một tệp `cc_*.c`.
  - Nhóm bộ cài: ImageList, ProgressBar, ListView (báo cáo, biểu tượng, danh sách ảo `LVS_OWNERDATA`), TreeView, Header, Tooltip, PropertySheet và Wizard, TaskDialog.
  - Nhóm ứng dụng: Tab, Toolbar, Rebar, StatusBar, Trackbar, UpDown, ComboBoxEx, SysLink, DateTimePicker, MonthCalendar, HotKey, IPAddress, Pager. Kèm DPA, DSA, MRU, `DrawShadowText`.
  - RichEdit (`riched20`, `msftedit`): thay cách mượn Edit hiện nay bằng cây đoạn văn có định dạng, đọc và ghi RTF qua `EM_STREAMIN`, `EM_STREAMOUT`, `ITextServices` để mức sau.
  - Hai đời: có manifest xin comctl32 bản 6 thì vẽ kiểu mới, không có thì vẽ kiểu cổ điển. Phần đọc manifest thuộc bộ nạp.
  - `uxtheme`: chủ đề tự vẽ bằng mã, một bảng phần và trạng thái cho Button, Edit, ComboBox, ScrollBar, Window, Menu, ListView, TreeView, Tab, Progress, Tooltip. `IsAppThemed` chỉ được trả đúng khi `DrawThemeBackground` đã vẽ thật. Vẽ có đệm (`BeginBufferedPaint`) dùng một DC nhớ. Không chép hình của Microsoft.
- **Đạt khi:** ba bộ cài mẫu (NSIS, Inno Setup, một bộ MFC) đi hết các trang bằng cảm ứng, không trang nào trống. ListView ảo một triệu dòng cuộn không khựng.
- **Lùi:** lớp nào chưa xong thì vẽ khung kèm tên lớp ở bản thử, để biết thiếu gì thay vì thấy ô trắng.

### GUI-08 · Thứ tự thông điệp, móc, tiêu điểm theo luồng, dấu nháy
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: GUI-02
- **Vì sao:** `SetWindowsHookEx` trả số giả nên phím tắt của engine game, công cụ chỉnh sửa và trình khởi chạy không nhận gì. `focus`, `active`, `capture` là biến chung cho cả tiến trình, trong khi Windows giữ riêng theo luồng.
- **Làm:**
  - Chuyển tiêu điểm, cửa sổ kích hoạt, bắt chuột, trạng thái dấu nháy vào một khối theo hàng đợi. `AttachThreadInput` cho hai hàng đợi dùng chung một khối. Tiền cảnh là một con trỏ tới hàng đợi.
  - Móc: chuỗi cho `WH_GETMESSAGE`, `WH_CALLWNDPROC`, `WH_CALLWNDPROCRET`, `WH_CBT`, `WH_KEYBOARD`, `WH_MOUSE`, `WH_MSGFILTER`, `WH_SHELL`, `WH_KEYBOARD_LL`, `WH_MOUSE_LL`. Móc mức thấp chạy trên luồng đã đặt nó, có hạn chờ, quá hạn thì bỏ qua để không treo nhập liệu. `CallNextHookEx`, `SetWinEventHook`, `NotifyWinEvent`.
  - Thứ tự ưu tiên của `PeekMessage`: thông điệp gửi, thông điệp đăng, nhập liệu, vẽ, hẹn giờ. Đối chiếu cờ `QS_*` và `MsgWaitForMultipleObjectsEx` với bản ghi chuẩn.
  - Dấu nháy: `CreateCaret`, `ShowCaret`, `HideCaret` đếm lồng nhau, nhấp nháy bằng đảo màu, tự ẩn khi vẽ.
  - `RegisterHotKey`, `GetLastInputInfo`, `WaitForInputIdle`, `GetDoubleClickTime`, `SwapMouseButton`, `BroadcastSystemMessage`, `WM_QUERYENDSESSION` khi app bị đóng, `BeginDeferWindowPos` làm một lượt, `LockWindowUpdate`, `AnimateWindow` (hiện ngay).
  - Cửa sổ chỉ nhận thông điệp đã có, cần thêm phép thử cho `HWND_MESSAGE` và `FindWindowEx`.
- **Đạt khi:** toàn bộ 40 tình huống của `thong_diep.exe` trùng bản ghi chuẩn, trừ dòng đã ghi ngoại lệ. Một chương trình đặt đủ mười loại móc chạy 10 phút không rò, không treo.

### GUI-09 · Bộ nhớ tạm, kéo thả, khay thông báo
Mốc: M7 | Cỡ: L | Mức: nên | Cần trước: GUI-08, NT-28
- **Vì sao:** chép chữ giữa phần mềm Windows và Android là việc hằng ngày. Trình khởi chạy ẩn xuống khay rồi người dùng không tìm lại được.
- **Làm:**
  - Bộ nhớ tạm: thêm chủ sở hữu, mở và đóng có loại trừ (hiện là hằng số), `WM_RENDERFORMAT` vẽ muộn, `WM_CLIPBOARDUPDATE`, đổi qua lại giữa `CF_DIB`, `CF_DIBV5`, `CF_BITMAP`, và định dạng `HTML Format`, RTF, `CF_HDROP`.
  - Nối Android: `ClipboardManager` chỉ cho đọc khi app đang có tiêu điểm, từ Android 12 mỗi lần đọc hiện thông báo. Vì vậy chỉ nghe tin có thay đổi, và chỉ đọc nội dung khi chương trình thật sự gọi `GetClipboardData`. Công tắc bật tắt nằm ở menu của AND-18. Không gọi Java khi đang giữ `gui_lock`.
  - OLE: `OleSetClipboard`, `OleGetClipboard`, `OleFlushClipboard`, `RegisterDragDrop`, `DoDragDrop` với `IDataObject`, `IDropSource`, `IDropTarget`. Kéo tệp từ app Android khác vào cửa sổ thành `CF_HDROP` hoặc `WM_DROPFILES` (`DragAcceptFiles`, `DragQueryFile`).
  - Khay: `Shell_NotifyIcon` mọi đời cấu trúc, gọi lại bằng thông điệp, bóng thông báo đổi thành thông báo Android (xin quyền từ Android 13). Khi chưa có thanh tác vụ (GUI-19), biểu tượng nằm trong ngăn kéo của app.
- **Đạt khi:** chép chữ tiếng Việt, ảnh và danh sách tệp hai chiều giữa hai EXE và giữa EXE với một app Android, không sai dấu. Chương trình ẩn xuống khay mở lại được.

### GUI-10 · Cửa sổ của nhiều tiến trình trên một màn hình
Mốc: M3 | Cỡ: XL | Mức: bắt buộc | Cần trước: NT-01, AND-06, GUI-03, GUI-08
- **Vì sao:** trình khởi chạy mở game rồi ở lại chờ, bộ cài mở bộ cài khác, Steam và mọi app nhúng trình duyệt chạy năm bảy tiến trình. Hiện `wins[]`, `tops`, `queues` là biến riêng của một tiến trình, con trỏ nằm thẳng trong cấu trúc.
- **Làm:**
  - Tách `Win` làm hai. Phần chung (vị trí, kiểu, thứ tự, cha, chủ, PID, TID, tên lớp, tiêu đề, cỡ mặt ảnh) nằm trong vùng nhớ dùng chung, nối nhau bằng số thứ tự thay cho con trỏ. Phần riêng (WndProc, dữ liệu thêm, thuộc tính, DC) ở lại tiến trình chủ.
  - Khoá: `gui_lock` thành khoá futex tự viết nằm trong vùng chung, ghi PID và TID của người giữ. Thư viện C của Android không có khoá chịu được chủ chết (robust mutex), nên khi môi giới của NT-01 báo một con đã chết thì phải nhả khoá hộ, rồi dọn cửa sổ, hàng đợi, móc của nó. Khoá này viết một lần, dùng chung với NT-02.
  - Tiến trình phiên là tiến trình `EngineActivity` (AND-05): làm chủ màn hình, vòng nhập liệu, tiền cảnh, bộ nhớ tạm. Mặt ảnh phần mềm nằm trong bộ nhớ chung.
  - Mặt Vulkan: tiến trình con của AND-06 không có Java nên không nhận được `Surface`. Nó vẽ vào `AHardwareBuffer`, gửi handle và fence qua socket cho tiến trình phiên trình hộ bằng `ASurfaceTransaction`. Đường này thêm một lần chuyển giao mỗi khung, phải đo. Khi trình khởi chạy mở game rồi thoát hoặc ẩn, tiến trình phiên có thể nhận chính game làm tiến trình chính để về đường thẳng.
  - `SendMessage` xuyên tiến trình: hàng thư trong vùng chung, đóng gói theo bảng các thông điệp có con trỏ (`WM_SETTEXT`, `WM_GETTEXT`, `WM_COPYDATA`, `LB_*`, `CB_*`). Thông điệp lạ có con trỏ thì chỉ chuyển giá trị như Windows. Trả lời qua futex, chịu được bên kia chết hoặc treo (`SendMessageTimeout`, `IsHungAppWindow`).
  - `EnumWindows`, `FindWindow`, `GetWindowThreadProcessId`, `AttachThreadInput`, `SetForegroundWindow` có luật chống cướp tiền cảnh, `SetParent` xuyên tiến trình (trình duyệt nhúng cần).
  - Móc toàn cục có DLL không tiêm vào tiến trình khác. Chỉ móc mức thấp chạy toàn phiên.
- **Đạt khi:** EXE cha mở ba EXE con, gửi qua lại 100.000 `WM_COPYDATA` và `SendMessage` lồng nhau không mất, không kẹt. Giết ngang một con bất kỳ, cửa sổ của nó biến mất và các tiến trình khác chạy tiếp. Phép thử cửa sổ một tiến trình không chậm đi quá mức nhiễu đo.
- **Lùi:** nếu khoá chung quá chậm, giữ bảng cửa sổ riêng ở mỗi tiến trình và chỉ gửi bản tóm tắt (vị trí, thứ tự, mặt ảnh) lên tiến trình phiên.

---

## B. Chữ và hình hai chiều

### GUI-11 · Bộ dựng chữ dùng FreeType
Mốc: M1 | Cỡ: L | Mức: bắt buộc | Cần trước: GUI-01
- **Vì sao:** `nt_gdi.c` vẽ mọi chữ bằng một phông 8x16 tự vẽ, chữ có dấu bị rút về chữ gốc và chữ Hán ra ô vuông. Bề rộng cố định làm vỡ bố cục của mọi hộp thoại.
- **Làm:**
  - Chọn FreeType, không tự viết. Lý do: phông của Android có cả đường cong TrueType, CFF, phông biến thể và ảnh màu, còn số đo của GDI phụ thuộc máy chạy lệnh tinh chỉnh (hinting) của TrueType. Tự viết đủ ngần ấy là một dự án riêng.
  - Giấy phép: FreeType có hai lựa chọn, ta theo FreeType License (kiểu BSD), phải ghi công trong trang giới thiệu của app. Ghim bản, chỉ bật các phần sfnt, truetype, cff, winfonts, smooth. `CONTRACT.md` hiện chỉ cho dùng libc, libm, pthread nên phải sửa thành có danh sách thư viện được phép.
  - Tệp mới `nt_font.c`: mở phông bằng ánh xạ bộ nhớ, bộ đệm hình chữ theo khoá (phông, cỡ, đậm giả, nghiêng giả, kiểu khử răng cưa), bỏ cái cũ nhất khi quá giới hạn byte.
  - Luật cỡ của GDI: `lfHeight` âm là cỡ em, dương là chiều cao ô theo `usWinAscent` cộng `usWinDescent`. Bề rộng làm tròn về số nguyên sau khi tinh chỉnh, có xét bảng `hdmx`.
  - Hàm phải ra số thật: `GetTextMetrics`, `GetOutlineTextMetrics`, `GetCharABCWidths*`, `GetGlyphOutline` (đường viền, ảnh 1 bit, ảnh xám), `GetGlyphIndices`, `GetFontData`, `GetKerningPairs`, `GetFontUnicodeRanges`, `GetTextExtentExPoint`, `SetTextJustification`. Nhiều game dựng bảng chữ bằng `GetGlyphOutline`.
  - Khử răng cưa: mặc định ảnh xám. Có công tắc ClearType, nhưng màn hình OLED xếp điểm con khác LCD và khung còn bị phóng, nên viền màu thường xấu hơn. Trộn có bảng độ đậm để chữ mảnh không nhạt.
  - Phông ảnh `.fon` và `.fnt` đọc qua phần winfonts. Giữ phông 8x16 cũ làm lưới đỡ khi không mở được tệp nào.
- **Đạt khi:** `chu.exe` cho bề rộng từng chữ của Liberation Sans, Carlito ở cỡ 8 tới 24 lệch không quá một điểm so với chuẩn Arial, Calibri. Câu thử tiếng Việt đủ 134 chữ có dấu hiện đúng. Vẽ lại một trang chữ đầy lần thứ hai không gọi FreeType.

### GUI-12 · Tìm phông, thay phông, và mượn chữ từ phông khác
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: GUI-11
- **Vì sao:** `EnumFontFamiliesEx` hiện trả đúng một phông. Game Nhật xin `MS Gothic`, trình khởi chạy xin `Segoe UI`, game cũ mang phông riêng nạp bằng `AddFontResourceEx`.
- **Làm:**
  - Nguồn phông: `C:\Windows\Fonts` của môi trường, phông đóng kèm engine, `/system/fonts` cùng `/system/etc/fonts.xml`, phông nạp riêng (`AddFontResourceEx`, `AddFontMemResourceEx`). Lập chỉ mục bảng `name`, `OS/2`, `cmap` một lần, cất ra tệp, làm lại khi tệp đổi.
  - Chọn phông bằng điểm phạt theo cách Microsoft mô tả: bảng mã, bề rộng cố định, họ, tên, đậm, nghiêng, cỡ. Nhận tên theo tiếng bản xứ. Đọc `FontSubstitutes` và `FontLink` trong registry.
  - Bảng thay mặc định: Arial, Times New Roman, Courier New sang Liberation; Calibri sang Carlito; Cambria sang Caladea; Segoe UI sang Selawik hoặc Noto Sans; Tahoma và Verdana sang một phông tự do có hệ số co bề ngang; MS Gothic, SimSun, Malgun Gothic sang Noto CJK của máy. Marlett, Wingdings, Segoe MDL2 thì tự vẽ những hình hay dùng.
  - Mượn chữ: thiếu hình trong phông chính thì đi theo chuỗi Latin, tiếng Việt, CJK theo ngôn ngữ của chương trình, ký hiệu, emoji. Dấu tiếng Việt tổ hợp (bảng mã 1258, NFD) gộp thành NFC trước khi tra.
  - Bảng mã: `VIETNAMESE_CHARSET`, `SHIFTJIS_CHARSET`, `GB2312_CHARSET`, `HANGUL_CHARSET`, `CHINESEBIG5_CHARSET` phải liệt kê đúng để chương trình không tưởng là thiếu phông.
  - Giấy phép: không đóng kèm phông của Microsoft. Người dùng chép từ máy Windows của họ vào `C:\Windows\Fonts` thì engine ưu tiên dùng. Phông đóng kèm phải là OFL hoặc Apache, kiểm lại độ phủ tiếng Việt của từng bản ghim (chưa kiểm).
- **Đạt khi:** một trang thử in 30 tên phông Windows phổ biến bằng tiếng Việt, Nhật, Trung, Hàn, không ô vuông nào. Lần mở thứ hai nạp chỉ mục dưới 20 ms, đo trên máy thử. Một game Nhật chạy bằng `MS Gothic` có cột chữ thẳng hàng.

### GUI-13 · Xếp chữ phức tạp và Uniscribe
Mốc: M7 | Cỡ: L | Mức: nên | Cần trước: GUI-12
- **Vì sao:** phần mềm văn phòng và ô nhập đa ngôn ngữ dùng `usp10.dll`, 44 hàm, chưa có hàm nào. DirectWrite (D3-43) cũng cần đúng bộ xếp chữ này, nên viết một lần ở đây.
- **Làm:**
  - `text_shape.c`: tách đoạn theo hệ chữ, chiều viết theo UAX 9, ngắt dòng theo UAX 14, tạo hình bằng HarfBuzz (giấy phép kiểu MIT cũ, ghi công). Bảng Unicode sinh bằng công cụ, không gõ tay. Đầu ra gồm số hình, vị trí thực, cụm ký tự, để GDI tự làm tròn còn DirectWrite giữ số thực.
  - Uniscribe: `ScriptItemize`, `ScriptShape`, `ScriptPlace`, `ScriptBreak`, `ScriptCPtoX`, `ScriptXtoCP`, `ScriptJustify`, bản OpenType, và nhóm `ScriptString*`. `gdi32` cũng xuất lại đúng các tên này.
  - `DrawText` và `ExtTextOut` chỉ rẽ sang đường này khi chuỗi có hệ chữ cần tạo hình, để đường thường vẫn nhanh.
  - Emoji màu: đọc ảnh màu trong phông của máy, trả cho D3-43. GDI vẽ bản một màu như Windows.
  - Chữ dọc, chữ thay thế theo tính năng OpenType: mức sau.
- **Đạt khi:** ảnh chữ Việt, Ả Rập, Hindi, Thái của EXE thử khớp mắt với bản chuẩn, vị trí con trỏ trong chuỗi lệch không quá một điểm ở 500 chuỗi. Chuỗi thuần Latin không chậm đi.
- **Lùi:** hệ chữ chưa tạo hình được thì in từng hình rời theo thứ tự, vẫn đọc được phần nào.

### GUI-14 · GDI hoàn chỉnh
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: GUI-02, GUI-11
- **Vì sao:** gdi32 đã có phần lớn phép chép và tô, nhưng đường dẫn, phép biến đổi, bảng màu hệ thống, siêu tệp còn là hằng số. Game 8 bit màu và trình khởi chạy có nút bo góc cần chúng.
- **Làm:**
  - Đường dẫn: `BeginPath` ghi điểm và loại điểm, `FlattenPath`, `WidenPath`, `StrokePath`, `FillPath`, `PathToRegion`, `SelectClipPath`, chữ thành đường dẫn. Dùng lại `poly_spans` đang có.
  - Biến đổi: `SetWorldTransform`, `ModifyWorldTransform`, `CombineTransform` ở `GM_ADVANCED`. Hàm `lx`, `ly` hiện nhận x, y rời nhau nên phải đổi sang nhận cả điểm. `PlgBlt`, chép ảnh có xoay, chữ xoay theo `lfEscapement`.
  - Bút hình học: đầu bút, nối góc, `SetMiterLimit`, nét đứt tự đặt. `ArcTo`, `AngleArc`, `PolyDraw`, `FrameRgn`, `FloodFill`, `LineDDA`, `SetBoundsRect`, `ScaleWindowExtEx`.
  - Vùng: `Rgn` là danh sách hình chữ nhật không xếp thứ tự, phép cắt chậm theo bình phương. Đổi sang dải xếp theo y rồi x, thêm phép thử với vùng 10.000 hình.
  - Bảng màu: `RealizePalette`, `AnimatePalette`, `GetSystemPaletteUse` cho chế độ 8 bit, đổi bảng là đổi màu cả màn hình ngay khung sau.
  - Siêu tệp: ghi và phát EMF, WMF, dạng nhúng trong bộ nhớ tạm. EMF+ đi cùng GUI-16.
  - Màu ICM: mọi thứ coi là sRGB, `SetICMMode` nhận, `GetICMProfile` trả một tệp hồ sơ sRGB tự sinh. Không đổi màu thật.
  - In ấn: `StartDoc` báo lỗi, danh sách máy in rỗng. Xuất PDF không nằm trong kế hoạch này.
- **Đạt khi:** ảnh của `ve_gdi.exe` lệch chuẩn dưới 0,5% số điểm, không ô nào lệch hình dạng. Một game 8 bit màu có xoay bảng màu chạy đúng màu.

### GUI-15 · Lớp ảnh chung và WIC
Mốc: M3 | Cỡ: L | Mức: nên | Cần trước: NT-28
- **Vì sao:** `icon_bits` chưa đọc biểu tượng nén PNG cỡ 256. Nhiều game nạp ảnh bằng `windowscodecs.dll`, qua DirectXTK hoặc D3DX. DLL này không nằm trong 60 DLL đã đếm nên dễ bị bỏ sót.
- **Làm:**
  - `img.c`: một giao diện mở, đọc hàng, ghi. Tự viết BMP, ICO, PNG (kèm giải nén deflate), GIF động, DDS không nén và BC1 tới BC7, TIFF cơ bản. JPEG dùng libjpeg-turbo (giấy phép kiểu BSD, ghi công) vì giải mã nhanh bằng NEON.
  - WIC: `IWICImagingFactory` và đời 2, bộ giải mã, khung, `FormatConverter`, `Scaler`, `Clipper`, `FlipRotator`, `ColorContext`, dòng dữ liệu, bộ ghi PNG, JPEG, BMP, đọc thẻ cơ bản. `WICConvertBitmapSource`, `WICCreateImagingFactory_Proxy`.
  - Nối dùng chung: `LoadImage`, biểu tượng, `OleLoadPicture`, GDI+, chụp màn hình thành PNG nén thật thay cho PNG không nén hiện nay.
  - Ảnh lấy từ tệp lạ nên mọi độ dài phải kiểm. Chạy phép thử bơm dữ liệu hỏng.
- **Đạt khi:** bộ ảnh PngSuite và 50 ảnh JPEG đủ kiểu ra đúng điểm ảnh. Một mẫu DirectXTK dùng `WICTextureLoader` hiện đúng ảnh. Bơm một triệu tệp hỏng không văng.

### GUI-16 · Bộ vẽ 2D có khử răng cưa và GDI+
Mốc: M7 | Cỡ: XL | Mức: bắt buộc | Cần trước: GUI-14, GUI-15
- **Vì sao:** WinForms và phần lớn trình khởi chạy viết bằng .NET vẽ mọi thứ bằng `gdiplus.dll`, 630 hàm, hiện chưa có hàm nào.
- **Làm:**
  - `ve2d.c`: tô đường dẫn theo độ phủ từng điểm (cộng dồn diện tích theo hàng, một lượt), nét bút có đầu và nối góc, chuyển màu thẳng, tròn và theo đường, tô bằng ảnh, cắt theo vùng, trộn alpha nhân sẵn, NEON ở vòng trong.
  - GDI+ là lớp C mỏng phía trên. Thứ tự: khởi động và `Graphics` từ HDC, từ HWND, từ ảnh; `Bitmap` và `LockBits`; `DrawImage` đủ biến thể, `ImageAttributes`, ma trận màu; cọ, bút, đường dẫn, vùng, ma trận; `DrawString`, `MeasureString`, `StringFormat`; siêu tệp EMF+; hiệu ứng.
  - Chế độ chất lượng (`SmoothingMode`, `InterpolationMode`, `PixelOffsetMode`, `TextRenderingHint`) phải đổi kết quả thật, vì chương trình canh nửa điểm ảnh theo chúng.
  - Bộ vẽ này cũng là nền phần mềm cho bản Direct2D đầu tiên (D3-42).
- **Đạt khi:** EXE thử 150 ô hình của GDI+ lệch trung bình dưới 2 mức màu so với chuẩn. Một ứng dụng WinForms mẫu có nút, lưới, biểu đồ hiện đủ (cần NT-43).
- **Lùi:** hàm chưa có trả `NotImplemented` và ghi tên vào nhật ký một lần, để xếp hàng làm theo mức dùng thật.

### GUI-17 · Bộ gõ: bàn phím Android nối vào IMM32 và TSF
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: INP-04, GUI-08
- **Vì sao:** `SE_TEXT` hiện chỉ đẩy từng ký tự đã chốt. Gõ Telex trên Gboard hay gõ Pinyin cần bước đang soạn, và nhiều chương trình đọc nó qua `ImmGetCompositionString`.
- **Làm:**
  - App dựng `InputConnection` riêng, chuyển `setComposingText`, `commitText`, `deleteSurroundingText`, `setSelection` thành sự kiện `SE_COMPOSE` có thứ tự.
  - Chương trình hiểu bộ gõ: gửi `WM_IME_STARTCOMPOSITION`, `WM_IME_COMPOSITION` với `GCS_COMPSTR`, `GCS_COMPATTR`, `GCS_CURSORPOS`, `GCS_RESULTSTR`, `WM_IME_ENDCOMPOSITION`, `WM_IME_CHAR`, `WM_IME_SETCONTEXT`, `WM_IME_NOTIFY`. Chương trình bỏ qua thì `DefWindowProc` tự đổi thành `WM_CHAR`.
  - Chương trình không hiểu bộ gõ: chữ đang soạn hiện trên bàn phím, hoặc theo cách các bộ gõ tiếng Việt trên Windows vẫn làm: gửi đúng số `VK_BACK` rồi gửi lại từ đã có dấu. Chọn theo việc cửa sổ có gọi hàm IMM hay không, có công tắc.
  - Cửa sổ ANSI nhận byte theo bảng mã của tiến trình, chữ ngoài BMP đi thành cặp.
  - Vị trí: `ImmSetCompositionWindow`, `ImmSetCandidateWindow`, `SetCaretPos` cho biết chỗ con trỏ, app đẩy khung hình lên để bàn phím không che ô đang gõ.
  - TSF (`msctf.dll`): `ITfThreadMgr`, `ITfDocumentMgr`, `ITfContext`, `ITextStoreACP` ở mức SDL, Chromium và Qt cần.
  - Hiện bàn phím khi ô nhập có tiêu điểm hoặc chương trình mở ngữ cảnh IMM. Game giữ ngữ cảnh mở suốt nên trong game phải có nút, không tự bật.
- **Đạt khi:** gõ "Tiếng Việt có dấu, khuỷu tay" bằng Telex trên hai bàn phím Android phổ biến vào ô Edit, vào ô chat của một game SDL và vào một ứng dụng nhúng Chromium, ra đúng từng chữ. Gõ một câu Pinyin và một câu tiếng Nhật chọn từ ứng viên cũng đúng.

---

## C. Vỏ Windows

### GUI-18 · Hộp thoại tệp và shell32
Mốc: M7 | Cỡ: XL | Mức: bắt buộc | Cần trước: GUI-07, GUI-09, NT-32, AND-19
- **Vì sao:** `GetOpenFileName` trả hằng số nên không phần mềm nào mở được tệp. shell32 còn thiếu 333 trong 386 hàm, bộ cài cần lối tắt và danh tính thư mục (PIDL).
- **Làm:**
  - Hộp thoại do engine tự vẽ để giữ được mẫu và hàm móc của chương trình (`OFN_ENABLEHOOK`, `OFN_ENABLETEMPLATE`, `CDN_*`). Có `GetOpenFileName`, `GetSaveFileName`, `IFileOpenDialog`, `IFileSaveDialog`, `SHBrowseForFolder`, `ChooseColor`, `ChooseFont`, `FindText`, `ReplaceText`. `PrintDlg` và `PageSetupDlg` trả về như người dùng bấm Hủy.
  - Nối bộ nhớ điện thoại: các ổ lấy từ bảng ổ đĩa của AND-19. Nút "Lấy từ điện thoại" mở trình chọn tệp của Android rồi chép vào Documents, vì tệp qua trình chọn không có đường dẫn thật.
  - Nền shell: PIDL và họ `IL*`, `IShellFolder`, `IShellItem`, `IShellItemArray`, `SHGetFileInfo`, `ExtractIconEx`, `SHGetImageList`, `SHFileOperation`, `IFileOperation`, thùng rác là thư mục thật, `SHChangeNotifyRegister`, thư mục đặc biệt.
  - Lối tắt: `IShellLink` đọc và ghi `.lnk` theo tài liệu công khai của Microsoft, kèm tham số, thư mục, biểu tượng.
  - `ShellExecuteEx` và `SHFileOperation` không giao diện đã có ở NT-32. Ở đây thêm hộp chọn chương trình để mở, hộp tiến độ và hỏi ghi đè, thực đơn ngữ cảnh. `SHAppBarMessage` nói chuyện với thanh tác vụ.
- **Đạt khi:** Notepad++ và 7-Zip mở, lưu, đổi tên, kéo thả tệp được. Bộ cài tạo lối tắt trên màn hình nền và trong menu Start, bấm vào chạy đúng tham số.

### GUI-19 · Màn hình nền, thanh tác vụ, menu Start
Mốc: M7 | Cỡ: XL | Mức: bắt buộc | Cần trước: GUI-10, GUI-18
- **Vì sao:** mục tiêu "gần như một Windows trên máy" cần một chỗ để nhìn thấy mọi chương trình đang mở và chuyển qua lại.
- **Làm:**
  - Vỏ là một chương trình dựng sẵn của engine tên `explorer.exe`, viết bằng C, dùng đúng user32 của engine. Nó tạo các lớp mà phần mềm Windows đi tìm: `Progman`, `Shell_TrayWnd`, `TrayNotifyWnd`. `GetShellWindow` trả về cửa sổ thật.
  - Màn hình nền: biểu tượng từ thư mục Desktop, ảnh nền, bấm giữ để ra menu ngữ cảnh, sắp xếp.
  - Thanh tác vụ: danh sách cửa sổ, khay (GUI-09), đồng hồ, nút bàn phím, nút hiện nền. Tự ẩn khi có cửa sổ toàn màn hình. Vùng làm việc (`SPI_GETWORKAREA`) trừ đi thanh này.
  - Menu Start: đọc `.lnk` trong hai thư mục Start Menu, tìm theo tên không dấu.
  - Chuyển cửa sổ: vuốt từ cạnh hoặc Alt+Tab, ảnh thu nhỏ lấy từ mặt ảnh đã có, nối luôn `DwmRegisterThumbnail`.
  - Màn hình điện thoại nhỏ: mặc định cửa sổ mới phóng to hết cỡ, thanh tiêu đề cao thêm cho ngón tay, kéo cạnh để chia đôi. Có chế độ "chỉ chạy game", không nạp vỏ để không tốn bộ nhớ.
- **Đạt khi:** mở cùng lúc Notepad++, 7-Zip và một game 2D, chuyển qua lại 100 lần bằng ngón tay không lỗi thứ tự. Vỏ ngồi không không làm khung nào và dùng dưới 1% một nhân.

### GUI-20 · Trình quản lý tệp, cài phần mềm, trang cài đặt
Mốc: M7 | Cỡ: XL | Mức: bắt buộc | Cần trước: GUI-19
- **Vì sao:** người dùng cần cài, gỡ, sao lưu và chỉnh phần mềm mà không phải biết tới thư mục của app.
- **Làm:**
  - Trình quản lý tệp trong vỏ: cây thư mục, danh sách, chép có tiến độ và huỷ được, đổi tên, tìm, thuộc tính, giải nén ZIP, mở bằng.
  - Cài phần mềm: chọn EXE hoặc MSI, chạy trong môi trường, theo dõi khoá `Uninstall` và lối tắt mới để hiện "đã cài xong, mở ngay". Trang gỡ cài đặt đọc cùng khoá đó. Phần chạy bộ cài nằm ở NT-40, NT-41.
  - Lối tắt ra màn hình chính Android bằng `ShortcutManager`, bấm là vào thẳng chương trình.
  - Trang cài đặt: độ phân giải, DPI, phông, tiếng, micro, bộ phím chạm, tay cầm, mạng theo từng chương trình, ngôn ngữ và múi giờ của Windows, ổ đĩa. Mỗi công tắc của engine có tên dễ hiểu và nút trả về mặc định.
  - Ghi thiết lập vào registry của môi trường khi Windows có khoá tương ứng, để chương trình đọc thấy đúng.
- **Đạt khi:** một người chưa dùng bao giờ cài được một phần mềm NSIS, tạo lối tắt ra màn hình chính, mở lại từ đó, rồi gỡ sạch, không cần hướng dẫn.

### GUI-21 · Trợ năng tối thiểu
Mốc: M7 | Cỡ: M | Mức: nên | Cần trước: GUI-07, GUI-19
- **Vì sao:** chữ của phần mềm máy tính quá nhỏ trên điện thoại, và người khiếm thị cần TalkBack đọc được ít nhất hộp thoại. Phần màn hình của app nằm ở AND-31, ở đây là phần bên trong cửa sổ Windows.
- **Làm:**
  - Kính lúp chụm hai ngón cho mọi cửa sổ, chủ đề tương phản cao qua `SPI_GETHIGHCONTRAST` và màu hệ thống, tôn trọng thiết lập giảm chuyển động của Android.
  - `oleacc`: `AccessibleObjectFromWindow`, `CreateStdAccessibleObject`, `LresultFromObject` cho điều khiển dựng sẵn. `UIAutomationCore` tối thiểu: trả nhà cung cấp mặc định để chương trình không văng.
  - App trưng cây `AccessibilityNodeProvider` dựng từ cây cửa sổ và điều khiển dựng sẵn, TalkBack đọc tên nút và bấm được.
- **Đạt khi:** dùng TalkBack đọc và trả lời được một `MessageBox` và đi hết một bộ cài NSIS.

---

## D. Tiếng và phim

### SND-01 · Lớp tiếng chung xuống AAudio
Mốc: M1 | Cỡ: L | Mức: bắt buộc | Cần trước: AND-01
- **Vì sao:** `waveOut` đã trả khối đúng nhịp nhưng `audio_sink` là NULL nên không ra tiếng. Mọi DLL tiếng về sau (WASAPI, XAudio2, DirectSound) đều phải đổ vào cùng một chỗ.
- **Làm:**
  - Tệp mới `snd.c`, `snd.h`. Mỗi nguồn phát có một vòng đệm số thực 32 bit, một người ghi một người đọc, không khoá. Hàm gọi lại của AAudio đọc các vòng, đổi tần số, trộn, chặn trên, đẩy ra. Trong hàm đó cấm khoá, cấm cấp bộ nhớ, cấm ghi nhật ký, cấm gọi mã Windows.
  - Dùng thẳng AAudio (có từ Android 8.0), không cần Oboe. Mở tiếng thất bại thì lùi về `AudioTrack` qua app. Xin độ trễ thấp, để máy tự chọn tần số và số kênh rồi đọc lại số thật.
  - Đổi tần số: bộ lọc sinc nhiều pha có cửa sổ, NEON, ba mức chất lượng, cùng tần số thì chép thẳng. Trộn 5.1 và 7.1 xuống hai kênh theo hệ số chuẩn, có công tắc.
  - Đồng hồ: `AAudioStream_getTimestamp` cho cặp (khung đã phát, giờ máy). `waveOutGetPosition`, `IAudioClock`, con trỏ phát của DirectSound và đồng hồ phim đều suy từ một hàm `snd_pos`. Vị trí không bao giờ lùi.
  - Nhịp trả khối của `wave_loop` đổi từ hẹn giờ sang lượng tiếng đã phát thật. Đường hẹn giờ giữ lại cho headless.
  - Hụt tiếng: mờ dần trong vài mili giây thay vì cắt cụt, tăng bộ đệm một nấc, yên một thời gian thì giảm lại. App đang làm vậy trong `aaudio_output.c` với 2 tới 6 nấc, dùng lại cách tính đó.
  - Đổi thiết bị: rút tai nghe, nối Bluetooth làm luồng AAudio bị ngắt. Mở lại từ một luồng khác, không mở trong hàm báo lỗi. Nguồn phát của chương trình không bị đóng, chỉ đổi phần cuối. Bluetooth thì bộ đệm lớn hơn và độ trễ báo lên phải là số thật.
  - App lo phần Java: xin tiêu điểm tiếng, có cuộc gọi thì nhỏ hoặc tắt, rút tai nghe thì tạm dừng. App ra nền: mờ dần rồi im. Nếu cả tiến trình bị đóng băng (AND-13) thì ngừng luôn luồng tiếng. Nếu người dùng cho chạy nền thì nguồn vẫn được tiêu thụ đúng nhịp để luồng tiếng của game không kẹt.
  - Backend thứ hai ghi ra WAV cho phép thử tự động.
- **Đạt khi:** `tieng.exe` phát sin 440 Hz qua `waveOut` 10 phút trên máy thật, 0 lần hụt, tệp WAV của backend thử liền pha. Rút cắm tai nghe 20 lần không mất tiếng, không treo. Độ trễ của luồng thấp hơn đường PulseAudio hiện tại, đã đo trung vị 100,06 ms (`project/TOUCH-AUDIO.md` của app).

### SND-02 · winmm đầy đủ: waveOut, mixer, mmio, MIDI, MCI
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: SND-01, SND-06
- **Vì sao:** `PlaySound`, `mmio`, MCI, MIDI đều đang là hằng số. Game cũ dùng `mmio` để đọc WAV của mình, dùng MCI cho nhạc CD, MP3 và phim mở đầu.
- **Làm:**
  - `waveOut`: `WAVE_MAPPER`, 8 tới 32 bit và số thực, nhiều kênh, vòng lặp khối, đổi cao độ và tốc độ, `waveOutMessage`, chữ lỗi đúng.
  - `mmio`: tệp, vùng nhớ, thủ tục đọc riêng, `mmioDescend`, `mmioAscend`, `mmioAdvance`, tạo khối RIFF.
  - `PlaySound`: tệp, tài nguyên, bộ nhớ, bí danh hệ thống, đồng bộ, lặp, cắt tiếng trước. `MessageBeep`. `mixer*` và `aux*`: một đường chính, một thanh âm lượng, có nút tắt tiếng.
  - MCI: lệnh chuỗi và lệnh mã cho `waveaudio`, `mpegvideo`, `sequencer`, `avivideo` (nối SND-08). `cdaudio` đọc các tệp nhạc người dùng để trong một thư mục, không có thì báo không có đĩa.
  - MIDI: bộ phát từ tệp âm mẫu SF2, `midiOut*`, `midiStream*`, `midiIn*` qua `MidiManager` của Android. App đang kèm một tệp SF2 và FluidSynth (LGPL). Viết bộ phát SF2 nhỏ của mình để khỏi kéo thêm thư viện, kiểm lại giấy phép tệp âm mẫu trước khi phát hành.
  - DirectMusic (`dmusic`, `dmime`, `dmsynth`): `IDirectMusicPerformance` phát MIDI và WAV, để mức sau.
- **Đạt khi:** EXE thử phát WAV qua `waveOut` và `PlaySound`, phát WAV, MP3, MIDI qua MCI. Một game cũ dùng nhạc CD phát đúng bài theo số thứ tự.

### SND-03 · WASAPI, và khung dựng đối tượng COM bằng C
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: SND-01
- **Vì sao:** FMOD, Wwise, Unity, SDL và cả bản XAudio2 của Microsoft mà game mang theo đều ra tiếng qua WASAPI. `CoCreateInstance` hiện luôn trả "chưa có lớp nào".
- **Làm:**
  - `com_host.h`: cách khai một đối tượng COM bằng C dùng chung cho mọi DLL của chương này. Bảng hàm ảo là mảng địa chỉ lấy từ `api_address`, đối tượng có số đếm nguyên tử, `QueryInterface` tra theo bảng IID. Một bảng CLSID dựng sẵn để `CoCreateInstance` và `DllGetClassObject` tìm thấy. Phần căn hộ, gộp đối tượng và đăng ký lớp nằm ở NT-28, dùng chung tệp này. Việc nào bắt đầu trước thì viết nó.
  - Thiết bị: `IMMDeviceEnumerator`, `IMMDevice`, `IMMDeviceCollection`, `IPropertyStore` (tên, định dạng, kiểu loa), `IMMNotificationClient`. Luôn có một thiết bị ảo mặc định, nên đổi tai nghe không làm chương trình nhận `AUDCLNT_E_DEVICE_INVALIDATED`.
  - `IAudioClient` tới đời 3: `GetMixFormat` số thực 48 kHz, chu kỳ 10 ms và chu kỳ nhỏ, `AUTOCONVERTPCM`, sự kiện báo mỗi khi máy đã tiêu thụ xong một chu kỳ, `GetCurrentPadding`, `GetStreamLatency` số thật. Chế độ độc quyền: nhận đúng định dạng của máy, bắt tay cỡ bộ đệm như tài liệu, không được thì trả đúng mã lỗi.
  - `IAudioRenderClient`, `IAudioClock` và đời 2, `IAudioStreamVolume`, `IChannelAudioVolume`, `ISimpleAudioVolume`, phiên tiếng, `IAudioEndpointVolume`, `IAudioMeterInformation`. Thu lại tiếng đang phát (loopback). `ActivateAudioInterfaceAsync`.
  - `avrt`: `AvSetMmThreadCharacteristics` nâng ưu tiên luồng bằng `setpriority` tới mức Android cho phép app (chưa kiểm trên từng máy), `AvRevert` trả lại. Phần tương ứng trong `mfplat` dùng chung.
  - Âm không gian: `ISpatialAudioClient` trả "không hỗ trợ" đúng mã ở bản đầu. Mức sau: trộn hai tai bằng HRTF tự do bản quyền, có công tắc.
- **Đạt khi:** `wasapi.exe` chạy chung, theo sự kiện, độc quyền, loopback, mỗi kiểu 10 phút 0 lần hụt khi máy rảnh, và không quá một lần mỗi phút khi mọi nhân bận. Một game Unity và một game dùng FMOD có tiếng.

### SND-04 · XAudio2, X3DAudio, XAPO, XACT
Mốc: M3 | Cỡ: XL | Mức: bắt buộc | Cần trước: SND-03, SND-06
- **Vì sao:** phần lớn game Windows đời 2006 tới nay phát tiếng bằng một trong các bản XAudio2 2.7, 2.8, 2.9, và X3DAudio tính vị trí nguồn. Game XNA và game Nhật dùng XACT.
- **Làm:**
  - Hai lựa chọn: tự viết, hoặc dùng FAudio (giấy phép zlib) làm lõi trộn. Đề nghị FAudio, vì nó đã có đủ XAudio2, X3DAudio, XAPO, XACT3 và là mã C dịch thẳng ra ARM64. Ta viết tầng nền riêng nối xuống SND-01, không kéo theo SDL, và ghi công trong app.
  - Vỏ COM tự viết: bảng hàm của 2.7 khác 2.8 (có `GetDeviceCount`, `Initialize`), 2.7 tạo qua `CoCreateInstance`, 2.8 và 2.9 qua `XAudio2Create`. Kèm các tên `xaudio2_9redist`, `x3daudio1_0` tới `1_7`, `xapofx1_*`, `xactengine3_*`. `xactengine2_*` có bảng hàm khác, chưa kiểm FAudio phủ được tới đâu.
  - Hàm gọi lại của game (`OnBufferEnd`, `OnProcessingPassStart`...) là mã Windows, chạy trên một luồng trộn riêng tạo bằng `thread_start_host`, không chạy trong hàm gọi lại của AAudio. Hiệu ứng XAPO do game viết cũng chạy ở luồng này.
  - Điểm dễ sai: thứ tự gọi lại, huỷ giọng khi đang phát, nhóm thao tác `CommitChanges`, điểm lặp, `SamplesPlayed` sau khi `FlushSourceBuffers`, đổi tỉ lệ tần số tức thời, bộ lọc, gửi nhiều đích.
  - Định dạng: PCM, số thực, MS ADPCM có sẵn. xWMA lấy từ SND-06.
  - Game mang theo DLL XAudio2 của Microsoft trong thư mục của nó: có công tắc cho dùng bản đó chạy trên WASAPI, để đối chứng.
- **Đạt khi:** các mẫu XAudio2 và XACT của DirectX SDK phát đúng. Ghi WAV đầu ra rồi so với bản ghi trên Windows, sai khác dưới -60 dB ở các bài không có hiệu ứng. 200 giọng cùng lúc tốn dưới 10% một nhân lớn trên máy thử.
- **Lùi:** nếu FAudio không khớp một bản XAudio2 nào, tự viết lõi trộn cho bản đó, giữ nguyên vỏ COM.

### SND-05 · DirectSound
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: SND-03
- **Vì sao:** gần như mọi game trước 2008 và các bộ giả lập dùng `dsound.dll`, hiện chưa có hàm nào.
- **Làm:**
  - `IDirectSound8`, bộ đệm chính và phụ, `Lock`, `Unlock` có vòng, `Play`, `Stop`, `SetCurrentPosition`, `DuplicateSoundBuffer`, âm lượng tính bằng một phần trăm dB, cân bằng trái phải, tần số 100 Hz tới 200 kHz.
  - Con trỏ phát và con trỏ ghi: game ghi ngay trước con trỏ phát, nên con trỏ ghi phải đi trước đúng bằng phần đã lấy đi trộn. Đây là lỗi hay gặp nhất, sinh tiếng lạch cạch hoặc lặp.
  - `IDirectSoundNotify`: báo khi con trỏ đi qua mốc, tính theo từng lô trộn.
  - Âm 3D: `IDirectSound3DBuffer`, `IDirectSound3DListener`, giảm theo khoảng cách, nón, Doppler. Hiệu ứng: dội, vọng, hợp xướng, chỉnh âm. EAX trả "không có", không giả vờ có.
  - Bộ đệm chính ghi thẳng (`DSSCL_WRITEPRIMARY`) cho game rất cũ. Tạo qua `CoCreateInstance` cũng phải được.
- **Đạt khi:** `dsound.exe` phát 32 tiếng ngắn chồng nhau, một dòng dài ghi theo con trỏ 10 phút không lạch cạch. Ba game đời 2000 tới 2007 có đủ nhạc, tiếng động, lời thoại.

### SND-06 · Lớp giải mã chung cho tiếng và phim, ACM
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: AND-01
- **Vì sao:** Media Foundation, DirectShow, XAudio2, MCI và ACM đều cần giải mã. Bản Wine hiện tại của app chưa có bộ giải mã phim, nên phim đen hoặc game văng (`PLAN-v4.0` của app).
- **Làm:**
  - `media.c`: một giao diện mở luồng, nạp gói, lấy khung, xả. Backend thứ nhất là `AMediaCodec` của NDK cho H.264, HEVC, VP8, VP9, AV1, MPEG-4, AAC, MP3, Opus, Vorbis, FLAC. Máy nào thiếu loại nào thì hỏi danh sách codec lúc chạy, không đoán theo tên máy.
  - Tự viết: MS ADPCM, IMA ADPCM, G.711, MPEG-1 và MPEG-2 hình cỡ nhỏ nếu máy không có, Cinepak, MJPEG (qua libjpeg-turbo).
  - WMV, VC-1, WMA, xWMA: Android thường không có. Đường khả thi là FFmpeg (LGPL 2.1, nối động, tách thành gói tải riêng, chỉ bật đúng các bộ giải mã này). Phải công bố mã nguồn phần FFmpeg đã dùng.
  - Bằng sáng chế: H.264, HEVC, AAC đi qua codec của máy nên không tự phân phối bộ giải mã. Với VC-1 và WMA, tình trạng từng nước chưa kiểm, cần người hiểu luật xem trước khi phát hành rộng.
  - Tách tệp: MP4, MKV, MP3, OGG qua `AMediaExtractor` với `AMediaDataSource` (Android 9 trở lên) để đọc từ luồng của game. ASF, AVI, MPEG-PS tự viết. Android 8 thì tự tách MP4.
  - Đầu ra hình: NV12 trong bộ nhớ, và đường `AHardwareBuffer` không chép cho D3-22, bật sau khi đường thường đã đúng.
  - `msacm32`: `acmStreamOpen`, `acmStreamConvert`, `acmStreamSize`, `acmFormatSuggest`, liệt kê định dạng, tất cả gọi xuống lớp này.
- **Đạt khi:** 40 tệp mẫu ngắn (mỗi loại hai tới ba tệp) giải mã đủ số khung, tiếng khớp bản giải mã chuẩn trên máy tính. Tệp hỏng và tệp cụt trả lỗi, không treo. Bảng loại nào máy nào chạy được in ra từ phép thử.
- **Lùi:** loại không giải mã được thì trả đúng mã lỗi "không có bộ giải mã". Phần lớn game sẽ bỏ qua phim và đi tiếp.

### SND-07 · Media Foundation
Mốc: M3 | Cỡ: XL | Mức: bắt buộc | Cần trước: SND-06, SND-03
- **Vì sao:** Unity, Unreal và nhiều game Nhật chiếu phim mở đầu bằng Media Foundation. Thiếu nó, game đứng ở màn hình đen vì chờ một sự kiện không bao giờ tới. Bink thì nằm trong DLL của game, không cần gì ở đây.
- **Làm:**
  - `mfplat`: `MFStartup`, thuộc tính, kiểu dữ liệu hình tiếng, `IMFSample`, bộ đệm 1D và 2D, hàng việc, kết quả bất đồng bộ, hàng sự kiện, `IMFByteStream` từ tệp, từ `IStream` và từ đối tượng của game.
  - `mfreadwrite`: `IMFSourceReader` đồng bộ và bất đồng bộ, tua, đổi sang NV12, YUY2, RGB32, PCM, số thực. Đây là lối phổ biến nhất nên làm trước.
  - Trình phát: `IMFMediaSession`, topology, `MFCreateAudioRenderer`, bộ vẽ hình EVR lên HWND, `IMFMediaEngine`, `mfplay`. Đồng hồ trình chiếu lấy từ `snd_pos` để hình theo tiếng.
  - Nối Direct3D: `IMFDXGIDeviceManager`, mẫu nằm trong texture D3D11. Đổi màu và đưa khung vào texture nằm ở D3-22.
  - Biến đổi MFT: đăng ký, liệt kê, bộ giải mã H.264, AAC, bộ đổi màu, bộ đổi tần số. `IMFSinkWriter` ghi MP4 bằng bộ mã hoá của máy, để mức sau.
  - Luật sống còn: mọi lỗi đi tới tận hàm gọi lại của game bằng đúng mã và đúng sự kiện (`MEError`, `MESessionEnded`). Không bao giờ để game chờ vô hạn. Nội dung có khoá bản quyền: trả "không hỗ trợ".
- **Đạt khi:** `mf.exe` chiếu MP4 qua ba lối (SourceReader, MediaSession, MediaEngine), hình và tiếng lệch dưới 40 ms sau 5 phút. Một game Unity và một game Unreal chiếu được phim, bấm bỏ qua được, chiếu lại được.
- **Lùi:** có công tắc theo từng game "bỏ qua phim": SourceReader báo hết phim ngay sau khung đầu.

### SND-08 · DirectShow, AVI và Windows Media
Mốc: M3 | Cỡ: XL | Mức: nên | Cần trước: SND-06, SND-05, GUI-05
- **Vì sao:** phim của game trước 2010 đi qua `quartz.dll` với tệp AVI, MPEG, WMV. Unreal Engine 3 và XNA đọc WMV bằng `wmvcore.dll`.
- **Làm:**
  - Đồ thị lọc: `IGraphBuilder`, `RenderFile`, `ICaptureGraphBuilder2`, nối chân tự động theo điểm ưu tiên, `IMediaControl`, `IMediaEventEx` (báo về HWND), `IMediaSeeking`, `IBasicAudio`, `IBasicVideo`, `IVideoWindow`.
  - Bộ lọc dựng sẵn: đọc tệp, tách AVI, MPEG, ASF, giải mã qua SND-06, `SampleGrabber`, bộ lọc rỗng, vẽ hình VMR-7, VMR-9, EVR, phát tiếng qua DirectSound. Bộ lọc do game mang theo là DLL COM thường, phải nạp được.
  - `avifil32` và `msvfw32`: `AVIFileOpen`, `AVIStreamGetFrame`, `ICDecompress`, `DrawDib`. Ghi AVI không nén.
  - `wmvcore`: `IWMSyncReader`, `IWMReader` ở mức đọc mẫu.
  - Indeo, Sorenson và các codec riêng: không tự viết. Game mang theo codec của nó thì dùng codec đó.
- **Đạt khi:** `dshow.exe` chiếu một AVI Cinepak, một MPEG-1, một WMV. Ba game đời 2002 tới 2009 chiếu phim mở đầu, tua và thoát không treo.

### SND-09 · Micro
Mốc: M7 | Cỡ: M | Mức: nên | Cần trước: SND-03, SND-05
- **Vì sao:** trò chuyện thoại, phần mềm thu âm, game hát.
- **Làm:**
  - Luồng thu của AAudio mở khi chương trình thật sự bắt đầu thu. App xin `RECORD_AUDIO` đúng lúc đó, từ chối thì chương trình thấy một micro câm, không thấy lỗi lạ.
  - Ba lối vào chung một nguồn: `waveIn*`, `IAudioCaptureClient`, `IDirectSoundCapture8`. Mỗi lối tự đổi tần số.
  - Mặc định dùng micro của máy khi tai nghe Bluetooth đang phát, vì bật micro Bluetooth kéo chất lượng tiếng phát xuống. Có nút chọn.
  - App ra nền thì ngừng thu. Luôn có dấu hiệu đang thu trong thanh của app.
- **Đạt khi:** `thu.exe` thu 60 giây qua cả ba lối, không mất mẫu. Từ chối quyền thì chương trình vẫn chạy.

---

## E. Nhập liệu

### INP-01 · Lớp nhập chung
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: AND-01
- **Vì sao:** `ScreenEvent` hiện chỉ có phím, chuột, chữ, đóng, và không có giờ xảy ra. Cảm ứng, tay cầm, thiết bị cắm rút chưa có chỗ đi.
- **Làm:**
  - Mở rộng `ScreenEvent`: giờ của sự kiện theo `CLOCK_MONOTONIC`, số thiết bị, số ngón, các loại mới `SE_TOUCH`, `SE_PAD`, `SE_DEVICE`, `SE_COMPOSE`, `SE_HWHEEL`, `SE_FOCUS`. Tay cầm không đi qua hàng đợi mà cập nhật một khối trạng thái có số phiên bản chẵn lẻ, để đọc không cần khoá.
  - Vòng đệm nhiều người ghi (luồng giao diện, luồng tay cầm), một người đọc, 1.024 ô, đầy thì gộp các lần dời chuột, không bao giờ bỏ sự kiện nhấn và nhả.
  - Giảm trễ: app gọi `requestUnbufferedDispatch` để Android không gom sự kiện chạm theo nhịp màn hình, và chuyển cả các mẫu lịch sử của `MotionEvent`.
  - Mất tiêu điểm, xoay máy, huỷ chạm: nhả hết phím, nút, cần đang giữ. Kẹt phím W sau khi có cuộc gọi là lỗi người dùng gặp ngay.
  - Raw input: `raw_ring` 256 ô dùng chung cho mọi cửa sổ, chuột 1.000 Hz ghi đè bản ghi chưa đọc. Chuyển sang vòng theo hàng đợi, làm `GetRawInputBuffer` thật (hiện luôn trả 0), `RIDEV_INPUTSINK`, `RIDEV_DEVNOTIFY`, `WM_INPUT_DEVICE_CHANGE`. `WM_MOUSEMOVE` được gộp, raw thì không.
  - Kịch bản `VIGIL_INPUT` đang có phải chạy được trên cả đường mới.
- **Đạt khi:** `nhap.exe` nhận 1.000 sự kiện chuột mỗi giây trong 60 giây, đếm đủ cả qua `WM_INPUT` lẫn `GetRawInputBuffer`. Chuyển app khi đang giữ năm phím, quay lại không phím nào kẹt.

### INP-02 · Bộ phím chạm trên màn hình
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: INP-01, AND-17
- **Vì sao:** đa số người chơi không có tay cầm. App đang có sẵn bộ phím chạm và người dùng đã chỉnh hồ sơ của họ.
- **Làm:**
  - App giữ quyền vẽ và xử lý bộ phím, engine chỉ nhận sự kiện. AND-17 tách giao diện Java và giữ nguyên định dạng hồ sơ. Việc này lo nghĩa của từng thao tác khi vào Windows, và các kiểu nút còn thiếu.
  - Kiểu nút: phím, tổ hợp phím, nút chuột, cần ảo, vùng xoay camera, bánh xe, nút giữ và nút bật tắt, tay cầm ảo chiếm một ô XInput, thanh nút phụ, con quay hồi chuyển thành chuột hoặc cần phải.
  - Vùng trống: kéo là di chuột, chạm là bấm trái, giữ là bấm phải, hai ngón là cuộn. Có chế độ chạm thẳng (con trỏ nhảy tới ngón tay) cho menu và phần mềm.
  - Tự đổi: chương trình hiện con trỏ thì chạm thẳng, ẩn con trỏ thì chuyển sang xoay camera (tín hiệu lấy từ INP-03).
  - Bộ phím vẽ ở lớp riêng, chỉ vẽ lại khi có thay đổi, để không tốn GPU của game. Có thể ẩn, và ẩn thì không còn vùng chạm vô hình.
- **Đạt khi:** hồ sơ cũ của app nạp vào chạy đúng. Mười ngón cùng lúc không lẫn nút. Bộ phím hiện nhưng đứng yên không làm tăng thời gian khung của `khoi.exe` quá nhiễu đo.

### INP-03 · Chuột thật, chế độ tương đối, con trỏ
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: INP-01, GUI-01
- **Vì sao:** game bắn súng ẩn con trỏ rồi đọc raw input hoặc tự kéo con trỏ về giữa bằng `SetCursorPos`. Con trỏ hiện chỉ là một mũi tên vẽ mềm sau công tắc.
- **Làm:**
  - Chuột cắm ngoài: khi chương trình ẩn con trỏ, bắt chuột, hoặc `ClipCursor` thì app gọi `requestPointerCapture` để nhận độ dời thô và không bị chặn ở mép màn hình. Thoát bằng một phím hoặc cử chỉ cố định.
  - Nhận ra chế độ tương đối bằng hành vi: con trỏ ẩn cộng với raw input đã đăng ký, hoặc `SetCursorPos` lặp lại về cùng một điểm. Không dùng danh sách tên game.
  - `SetCursorPos` không được sinh raw input. Độ dời đi vào raw là số thô, độ dời của con trỏ có nhân tốc độ theo `SPI_GETMOUSESPEED` và gia tốc nếu bật.
  - Con trỏ: đọc `.cur`, `.ani`, con trỏ một bit có đảo màu, con trỏ màu có alpha, điểm nóng. Vẽ ở lớp riêng (GUI-03) hoặc bằng `PointerIcon` khi là chuột thật. `SetSystemCursor`, `LoadCursorFromFile`, `GetCursorFrameInfo`, `CreateIconFromResourceEx` cỡ lớn. Các con trỏ chuẩn tự vẽ.
  - Bánh xe ngang, nút bên, `WM_NCMOUSELEAVE`, `WM_MOUSEHOVER`, `GetMouseMovePointsEx`, bánh xe gửi tới cửa sổ dưới con trỏ như Windows 10.
- **Đạt khi:** `nhap.exe` ở chế độ kéo về giữa: xoay chuột 10 vòng rồi về, tổng độ dời bằng không. Con trỏ động 32 khung chạy đúng nhịp, đổi con trỏ không làm game vẽ lại.

### INP-04 · Bàn phím thật, bố cục, bàn phím máy tính trên màn hình
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: INP-01
- **Vì sao:** engine mới có bàn phím Mỹ viết cứng. `GetKeyboardLayout`, `LoadKeyboardLayout`, `ActivateKeyboardLayout` là hằng số, chưa có phím chết và AltGr.
- **Làm:**
  - Phím vật lý: lấy mã quét của `KeyEvent` (mã evdev của Linux, khối chính trùng mã quét bộ 1), đổi sang mã Windows theo vị trí phím, không theo chữ. Phím mở rộng E0, Pause, PrintScreen, phím số có và không có NumLock.
  - Bố cục: bảng dữ liệu cho Mỹ, Anh, Việt, Pháp, Đức, Tây Ban Nha, Nga, Nhật, Hàn, sinh từ một tệp mô tả tự soạn. `ToUnicodeEx`, phím chết, AltGr, `VkKeyScanEx`, `MapVirtualKeyEx`, `GetKeyNameText` theo ngôn ngữ, `WM_INPUTLANGCHANGE`.
  - Lặp phím theo `SPI_GETKEYBOARDDELAY`, số lần lặp trong lParam, `WM_SYSKEYDOWN`, F10, Alt+Tab, phím Windows. Android giữ lại phím Home và vài tổ hợp, phải ghi rõ là không lấy được.
  - Bàn phím máy tính trên màn hình, do app vẽ: đủ F1 tới F12, Ctrl, Alt, Win, mũi tên, giữ phím bổ trợ. Bàn phím gõ chữ của Android đi theo GUI-17.
- **Đạt khi:** `nhap.exe` in ra đúng cặp mã quét và mã phím cho đủ 104 phím, so bản ghi chuẩn. Gõ `é`, `ß`, `ñ` bằng phím chết và AltGr đúng trên bố cục tương ứng.

### INP-05 · Tay cầm XInput, rung, cắm rút
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: INP-01
- **Vì sao:** mọi hàm đọc của `xinput1_4` hiện báo chưa cắm tay cầm. Đây là đường tay cầm của hầu hết game từ 2008.
- **Làm:**
  - App đọc `InputDevice`, đổi trục và nút thành trạng thái chuẩn (`AXIS_X`, `AXIS_Y`, `AXIS_Z`, `AXIS_RZ`, `AXIS_LTRIGGER` hoặc `AXIS_BRAKE`, mũ hướng). Có trang chỉnh lại nút cho tay cầm lạ, giữ hồ sơ `ExternalController` của app.
  - Bốn ô, gán theo thứ tự cắm và nhớ thiết bị. `dwPacketNumber` chỉ tăng khi trạng thái đổi. Không tự cắt vùng chết, game tự làm.
  - Rung: `VibratorManager` hai mô tơ từ Android 12, máy cũ hơn thì gộp thành một. Tay cầm không có mô tơ, hoặc đang dùng phím chạm: tuỳ chọn rung chính điện thoại. Rung phải tắt khi mất tiêu điểm.
  - `XInputGetCapabilities`, `XInputGetKeystroke`, pin, nút giữa (số thứ tự 100), `XInputEnable`. Đủ các tên `xinput1_1` tới `1_4`, `9_1_0`, `xinputuap`. Cắm rút báo `WM_DEVICECHANGE` qua `RegisterDeviceNotification`.
  - `joyGetPosEx` và `joyGetDevCaps` của winmm đọc cùng trạng thái.
- **Đạt khi:** `tay_cam.exe` thấy đủ 16 nút, 6 trục ở ít nhất ba loại tay cầm, rút ra cắm lại 20 lần về đúng ô. Gọi `XInputGetState` tốn dưới 1 micro giây trên máy thử.

### INP-06 · DirectInput 8 và đời trước
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: INP-05, SND-03
- **Vì sao:** game trước 2008 đọc phím, chuột, cần lái qua `dinput8.dll`. Bộ nạp mod phổ biến của Elden Ring cũng đứng ở đúng tên DLL này.
- **Làm:**
  - `DirectInput8Create`, `IDirectInput8A/W`, liệt kê, `CreateDevice`, `SetDataFormat` với các định dạng chuẩn và định dạng riêng, đọc tức thời và đọc có bộ đệm, `SetEventNotification`, `Acquire` mất khi mất tiêu điểm, mức hợp tác riêng và chung.
  - Tay cầm: khoảng giá trị, vùng chết, bão hoà, mũ hướng theo góc, `EnumObjects`, tên và mã hãng. Tay cầm XInput hiện thêm ở đây giống Windows (hai cò chung một trục), vì có game tránh trùng bằng cách đó.
  - Lực phản hồi: lực không đổi, tuần hoàn, dốc đổi thành mức rung gần đúng. Vô lăng có lực: không hỗ trợ.
  - `dinput.dll` đời 1 tới 7: vỏ mỏng trên cùng lõi. Hộp cấu hình và `BuildActionMap` trả kết quả rỗng hợp lệ.
  - Bộ nạp hiện lấy DLL dựng sẵn trước tệp cạnh EXE, nên DLL trung gian của mod sẽ bị bỏ qua. Bảng ghi đè DLL của AND-26 cho chọn "của game trước", sau đó DLL trung gian phải gọi ngược được về bản dựng sẵn khi nó nạp theo đường dẫn System32.
- **Đạt khi:** `dinput.exe` đọc đúng phím, chuột, tay cầm ở cả hai kiểu đọc. Ba game đời 2001 tới 2007 điều khiển được. Một DLL `dinput8.dll` trung gian tự viết được nạp và chuyển tiếp đúng.

### INP-07 · Các đường nhập đời mới: HID, GameInput, Windows.Gaming.Input, cảm ứng
Mốc: M7 | Cỡ: XL | Mức: nên | Cần trước: INP-05, INP-06
- **Vì sao:** SDL và Steam đọc tay cầm qua `hid.dll` và raw input. Game mới dùng GameInput. Phần mềm Windows 8 trở lên nhận `WM_POINTER`.
- **Làm:**
  - Thiết bị HID ảo: `SetupDiGetClassDevs`, `CreateFile` trên đường dẫn HID, `ReadFile`, `HidD_*`, `HidP_*` với bộ mô tả báo cáo tự soạn cho tay cầm chuẩn. Raw input kiểu HID dùng chung báo cáo này. Phần `setupapi` và `cfgmgr32` nằm ở NT-31.
  - DualSense và DualShock: Android chỉ trả nút, trục, rung, và cảm biến chuyển động (từ Android 12). Cắm cáp thì app có thể xin quyền USB để gửi báo cáo thô cho đèn và cò thích ứng. Qua Bluetooth không có đường thô cho app thường.
  - GameInput (`gameinput.dll`) và `Windows.Gaming.Input` (WinRT `Gamepad`, `RawGameController`): vỏ trên khối trạng thái của INP-05, cần `RoGetActivationFactory` của NT-30.
  - Cảm ứng thẳng: `WM_POINTERDOWN`, `WM_POINTERUPDATE`, `GetPointerInfo`, `GetPointerTouchInfo`, `GetPointerPenInfo` (lực bút, độ nghiêng), `RegisterTouchWindow` với `WM_TOUCH`, `WM_GESTURE` chụm và cuộn. Chương trình không nhận thì đổi thành chuột như Windows.
- **Đạt khi:** ứng dụng kiểm tra tay cầm của SDL thấy thiết bị qua cả HIDAPI và raw input. Phần mềm vẽ mẫu nhận 10 ngón và lực của bút.
- **Lùi:** chưa có thì `GameInputCreate` trả lỗi đúng mã, đa số game quay về XInput.

### INP-08 · Đo độ trễ từ chạm tới khung
Mốc: M1 | Cỡ: M | Mức: bắt buộc | Cần trước: INP-01, GUI-01, SYN-01
- **Vì sao:** mục tiêu là mượt và tức thì. Không đo thì mỗi thay đổi ở nhịp trình có thể thêm một khung trễ mà không ai biết.
- **Làm:**
  - Ghi sáu mốc cho sự kiện mới nhất của mỗi khung: giờ phần cứng của sự kiện, vào vòng đệm, chương trình lấy ra (`GetMessage`, `GetRawInputData`, `XInputGetState`), khung kế được nộp, GPU xong, lên màn hình. Mốc cuối lấy từ hàm báo hoàn tất của `ASurfaceTransaction` hoặc từ sổ khung. Từ M3, đường Vulkan dùng chung các mốc này với D3-19.
  - `do_tre.exe`: chạm thì đổi cả màn hình từ đen sang trắng, bản GDI và bản Vulkan. Chạy tự động bằng kịch bản và chạy tay.
  - Kiểm một lần bằng máy quay chậm 240 khung mỗi giây để biết phần nằm ngoài tầm đo của app (tấm nền, bộ xử lý cảm ứng).
  - Lớp hiện số trong game có thêm một dòng độ trễ trung vị và p95. Công tắc tắt hẳn, tắt thì không tốn gì.
- **Đạt khi:** có bảng độ trễ sáu đoạn cho `do_tre.exe` trên máy thử, tổng số đo trong app cộng phần cố định khớp máy quay trong một khung hình. Số này nằm trong bảng kết quả của mỗi bản.

---

## F. Mạng

### NET-01 · ws2_32 trên socket của Linux
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: không
- **Vì sao:** hầu hết game nhập `ws2_32.dll` dù chỉ chơi một mình, thiếu DLL là EXE không nạp được. Hiện có 0 trên 202 hàm.
- **Làm:**
  - Tệp mới `nt_net.c`. SOCKET là handle trong bảng chung, bọc một fd, để `CloseHandle`, `ReadFile`, `WriteFile`, `DuplicateHandle` cũng chạy trên socket.
  - Đổi hằng số: `AF_INET6` là 23 bên Windows và 10 bên Linux, `SOL_SOCKET`, `SO_*`, cờ `MSG_*`, `SO_RCVTIMEO` là mili giây dạng số. Bảng lỗi errno sang `WSAE*` riêng, lỗi giữ theo luồng.
  - Khác biệt hành vi phải theo Windows: nối không chặn trả `WSAEWOULDBLOCK` chứ không phải đang tiến hành; nối hỏng báo ở tập ngoại lệ của `select`; `recvfrom` bộ đệm nhỏ trả `WSAEMSGSIZE`; UDP nhận `WSAECONNRESET` khi cổng đích đóng (tắt được bằng `SIO_UDP_CONNRESET`); IPv6 mặc định chỉ IPv6; socket nghe dùng lại cổng đang ở TIME_WAIT; `SO_EXCLUSIVEADDRUSE`; `SO_REUSEADDR` khác nghĩa.
  - `select` với `fd_set` dạng mảng, quá 1.024 socket vẫn chạy (dùng `poll`), `WSAPoll`, `ioctlsocket`, `WSAIoctl` các mã thường dùng, `shutdown`, `linger`. Không để `SIGPIPE` giết tiến trình.
  - Phát rộng và phát nhóm cho game chơi mạng nội bộ: app giữ `MulticastLock` khi có socket cần. Cổng dưới 1024 không mở được trên Android, trả `WSAEACCES`.
  - `WSAStartup`, `WSAEnumProtocols`, `WSADuplicateSocket`, `wsock32` với số thứ tự cũ. Nhóm `WSC*`, `Wah*`, nhà cung cấp lớp: trả lỗi hợp lệ.
- **Đạt khi:** `mang.exe` chạy 60 phép thử TCP, UDP, IPv6, lỗi và hạn chờ, so bản ghi chuẩn trên Windows. Truyền 1 GB qua địa chỉ nội bộ đúng tới byte. Chương trình Go trong bộ thử mở được máy chủ HTTP.

### NET-02 · Socket bất đồng bộ
Mốc: M3 | Cỡ: L | Mức: bắt buộc | Cần trước: NET-01
- **Vì sao:** thư viện mạng của game, Go, Chromium, libuv dùng cổng hoàn tất. Game cũ dùng `WSAAsyncSelect` nhận tin qua cửa sổ.
- **Làm:**
  - Một luồng `epoll` cho cả tiến trình, theo mức sẵn sàng, giữ hàng thao tác đọc và ghi cho từng socket.
  - Chồng lấp: `WSASend`, `WSARecv`, `WSASendTo`, `WSARecvFrom`, `WSASendMsg`, `WSARecvMsg`. Thử làm ngay, chưa được thì xếp hàng. Xong thì điền `OVERLAPPED`, báo sự kiện, đẩy vào cổng hoàn tất đang có trong `nt_core.c`, hoặc gọi thủ tục hoàn tất khi luồng chờ kiểu báo được. Tôn trọng `FILE_SKIP_COMPLETION_PORT_ON_SUCCESS`.
  - Hàm mở rộng lấy qua `SIO_GET_EXTENSION_FUNCTION_POINTER`: `AcceptEx`, `ConnectEx`, `DisconnectEx`, `TransmitFile`, `GetAcceptExSockaddrs`.
  - `CancelIoEx` (hiện luôn báo không tìm thấy), đóng socket khi còn thao tác treo, thứ tự hoàn tất trên cùng socket.
  - `WSAEventSelect`, `WSAEnumNetworkEvents`, `WSAAsyncSelect` với luật bật lại từng loại tin sau khi gọi đúng hàm. Sai luật này là chương trình nhận tin dồn hoặc im hẳn. Nhóm `WSAAsyncGetHostByName`.
- **Đạt khi:** máy chủ vọng dùng cổng hoàn tất, 1.000 kết nối, 10 phút, không mất, không rò handle. `WSAAsyncSelect` trùng thứ tự tin với bản ghi chuẩn.

### NET-03 · Tên miền, giao diện mạng, thông tin kết nối
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: NET-01
- **Vì sao:** game hỏi địa chỉ máy, trạng thái mạng, và nhiều bộ kiểm tra bản quyền đọc `GetAdaptersInfo` lúc khởi động.
- **Làm:**
  - `getaddrinfo`, `GetAddrInfoW`, `GetAddrInfoExW`, `gethostbyname`, `getnameinfo` gọi thư viện C của Android, vì điện thoại không có `/etc/resolv.conf`. Đổi mã lỗi `EAI_*`. Tệp `hosts` của môi trường được tra trước.
  - `dnsapi`: `DnsQuery_W`, `DnsQueryEx`, `DnsFree` cho A, AAAA, CNAME, SRV, TXT, MX. Bản ghi ngoài A và AAAA dùng `android_res_nquery` (từ Android 10), máy cũ hơn báo không có.
  - `iphlpapi`: `GetAdaptersAddresses`, `GetAdaptersInfo`, `GetBestInterface`, `GetIpForwardTable`, `GetNetworkParams`, `NotifyAddrChange`. Địa chỉ lấy từ `getifaddrs`, cổng ra và DNS từ `ConnectivityManager`. Android không cho đọc địa chỉ MAC, nên sinh một địa chỉ loại tự quản, cố định cho mỗi môi trường, không lấy số nhận dạng của máy.
  - `GetTcpTable`, `GetExtendedTcpTable`: Android 10 chặn `/proc/net`, chỉ liệt kê socket của phiên này.
  - `IcmpSendEcho` qua socket ICMP không đặc quyền. `INetworkListManager` và `InternetGetConnectedState` báo đúng có mạng, không mạng, mạng tính tiền.
- **Đạt khi:** `mang.exe` phân giải tên qua Wi-Fi, mạng di động và khi bật VPN. Chuyển từ Wi-Fi sang di động, chương trình nhận báo đổi địa chỉ.

### NET-04 · TLS dùng chung và chứng chỉ của Android
Mốc: M7 | Cỡ: L | Mức: bắt buộc | Cần trước: NET-01
- **Vì sao:** winhttp, wininet và Schannel đều cần TLS. Trình khởi chạy và cập nhật không chạy nếu thiếu.
- **Làm:**
  - Thư viện: đề nghị mbedTLS bản hỗ trợ dài hạn (giấy phép Apache 2.0), vì là C thuần, dịch dễ bằng NDK, có TLS 1.2 và 1.3. Phương án hai là BoringSSL, nhanh hơn nhưng không hứa giữ giao diện. Không tự viết mật mã. Theo dõi và vá lỗ hổng là việc của mỗi bản phát hành.
  - Lớp `tls.c` chỉ có mở, bắt tay, đọc, ghi, đóng, lấy chuỗi chứng chỉ. winhttp, wininet dùng thẳng, Schannel (NT-27) dùng qua `InitializeSecurityContext`.
  - Chứng chỉ gốc: hỏi `X509TrustManager` của Android qua app, để theo đúng chứng chỉ người dùng đã thêm hoặc đã gỡ. Đọc thẳng thư mục hệ thống chỉ là đường lùi, vì từ Android 14 chỗ đó đã dời. Kho `ROOT` của crypt32 lấy cùng nguồn.
  - Sai chứng chỉ thì trả đúng mã lỗi. Engine không bao giờ tự bỏ qua kiểm tra. Chỉ bỏ khi chính chương trình đặt cờ, đúng như Windows.
  - ALPN, SNI, tiếp nối phiên, chứng chỉ phía khách. TLS 1.0 và 1.1 tắt, có công tắc theo chương trình cho máy chủ rất cũ.
- **Đạt khi:** nối được 30 địa chỉ thật thuộc nhiều hãng chứng chỉ. Bộ chứng chỉ hỏng (hết hạn, sai tên, tự ký) bị từ chối đủ, đúng mã.

### NET-05 · winhttp, wininet, urlmon
Mốc: M7 | Cỡ: XL | Mức: bắt buộc | Cần trước: NET-02, NET-04
- **Vì sao:** trình khởi chạy, bộ cài tải thêm, game báo điểm dùng một trong ba DLL này. Hiện cả ba là số không.
- **Làm:**
  - `http.c` dùng chung: HTTP/1.1 giữ kết nối, từng khúc, nén gzip, chuyển hướng, cookie, xác thực cơ bản, proxy của Android, WebSocket. HTTP/2 để mức sau.
  - winhttp: đồng bộ và bất đồng bộ với đúng thứ tự gọi lại trạng thái, `WinHttpQueryHeaders`, hạn chờ, `WinHttpCrackUrl`, `WinHttpGetProxyForUrl` không chạy tập lệnh PAC ở bản đầu. Đóng handle giữa lúc gọi lại đang chạy là trường hợp khó nhất.
  - wininet: phiên, `InternetOpenUrl`, `HttpSendRequestEx`, đọc bất đồng bộ, bộ đệm trên đĩa, kho cookie, FTP mức tối thiểu. Gopher, AppCache không làm.
  - urlmon: `URLDownloadToFile`, vùng bảo mật trả giá trị cố định. `BITS` (`IBackgroundCopyManager`) tối thiểu cho trình cập nhật.
  - `mshtml` và ActiveX trình duyệt: không làm. Ứng dụng nhúng WebView2 hay Chromium mang trình duyệt của nó.
- **Đạt khi:** `tai.exe` tải 100 MB qua cả ba DLL, đúng mã băm, có tạm dừng và tải tiếp. Trình cài đặt có bước tải của một thư viện phổ biến chạy hết.

### NET-06 · Quyền mạng, chế độ ngoại tuyến, riêng tư
Mốc: M3 | Cỡ: M | Mức: bắt buộc | Cần trước: NET-01
- **Vì sao:** phần mềm Windows chạy trong app có quyền mạng của app. Người dùng phải biết và chặn được. Game chơi một mình cũng cần câu trả lời "không có mạng" cho gọn, thay vì chờ hết giờ.
- **Làm:**
  - App khai `INTERNET`, `ACCESS_NETWORK_STATE`, `CHANGE_WIFI_MULTICAST_STATE`. Các bản Android mới đang thêm quyền riêng cho mạng nội bộ, phải kiểm lại khi nâng bản đích (chưa kiểm).
  - Mỗi chương trình có ba mức: cho phép, chỉ mạng trong nhà, chặn. Chặn ở một chỗ duy nhất trong `nt_net.c`, tiến trình con thừa hưởng.
  - Chế độ chặn trả lỗi ngay: `WSAENETUNREACH`, `WSAHOST_NOT_FOUND`, `ERROR_WINHTTP_CANNOT_CONNECT`, `InternetGetConnectedState` trả sai. Tới M3, mọi DLL mạng, kể cả winhttp và wininet chưa viết xong, phải nạp được và trả đúng các mã này. Elden Ring ở M5 chạy theo chế độ này.
  - `hnetcfg` và tường lửa Windows: `INetFwPolicy2` nhận lệnh thêm luật và trả thành công, không làm gì thật. UPnP: báo không có.
  - Riêng tư: engine không gửi số liệu đi đâu. Nhật ký mạng chỉ ghi tên máy chủ và số byte, chỉ khi người dùng bật, chỉ nằm trên máy. Không ghi nội dung, cookie, mật khẩu. Tên máy và tên người dùng Windows trong môi trường là tên chung, không lấy từ điện thoại.
- **Đạt khi:** đặt mức chặn rồi chạy `mang.exe`, không gói nào ra khỏi máy (kiểm bằng ứng dụng bắt gói). Mỗi hàm trả lỗi trong dưới 50 ms.

### NET-07 · Steam và các trình khởi chạy: làm được gì, không làm được gì
Mốc: M7 | Cỡ: L | Mức: nên | Cần trước: NET-05, GUI-10, NT-01, NT-27, D3-43
- **Vì sao:** người dùng sẽ hỏi ngay "có đăng nhập Steam được không". Câu trả lời phải dựa trên thử thật.
- **Làm:**
  - Danh sách thứ Steam cần, thử từng cái riêng trước khi thử cả bộ: tiến trình con và ống có tên, dịch vụ Windows, Chromium nhúng nhiều tiến trình (tắt hộp cát bằng tham số nếu hộp cát không chạy), DirectWrite, TLS, WebSocket, tệp ánh xạ dùng chung, `msi`, chữ ký Authenticode. Bản khách hiện hành là 32 hay 64 bit: chưa kiểm. Nếu có phần 32 bit thì phải chờ CPU-31 và NT-44.
  - Thứ tự thử: trình khởi chạy đơn giản của một hãng, GOG Galaxy, itch, Epic, rồi Steam.
  - Lớp phủ trong game của các trình khởi chạy móc vào hàm trình khung: mặc định tắt.
  - Đăng nhập, mua hàng, mật khẩu là việc của người dùng trong chính trình khởi chạy. Engine không đọc, không lưu.
  - **Không hỗ trợ, và nói rõ trong app:** chơi trực tuyến ở game có chống gian lận (EAC, BattlEye, Vanguard...), kể cả phần mạng của Elden Ring; driver nhân của bất kỳ phần mềm nào; mọi cách giả `steam_api`, giả giấy phép hay bỏ bước kiểm tra bản quyền. Game có bảo vệ bản quyền chạy được thì chạy, không chạy được thì ghi "không hỗ trợ". Dùng cùng câu chữ với NT-38.
- **Đạt khi:** có bảng kết quả từng trình khởi chạy qua năm bước: cài, mở, đăng nhập, tải một game nhỏ, chạy game đó ngoại tuyến. Mỗi ô trống ghi rõ thiếu hàm nào.
- **Lùi:** không chạy được trình khởi chạy thì người dùng chép game không khoá bản quyền từ máy tính của họ vào, như Vigil PC đang làm.

---

## Bảng soát sót

| Nhóm | Mã việc lo |
|---|---|
| Mặt vẽ thật, mất và gắn lại mặt vẽ, mốc vsync | GUI-01, vòng đời app ở AND-13 |
| Nhóm Elden Ring (M5) cần từ chương này | GUI-01, GUI-03, GUI-04, GUI-05, SND-01, SND-03, SND-04, INP-01 tới INP-06, NET-01, NET-06. Danh sách DLL thật của bản game đang có: chưa kiểm |
| user32: cửa sổ, lớp, vẽ lại, hẹn giờ, chữ, hình chữ nhật | đã có ở M0, kiểm lại bằng GUI-02 |
| user32: thứ tự thông điệp, móc, tiêu điểm theo luồng, dấu nháy, phím nóng, `HWND_MESSAGE`, phát rộng | GUI-08 |
| user32: hộp thoại, `MessageBox`, `IsDialogMessage` | GUI-05 |
| user32: menu, ListBox, ComboBox, ScrollBar, Edit nhiều dòng, MDI, `DrawFrameControl` | GUI-06 |
| user32: màn hình, chế độ, DPI, `QueryDisplayConfig`, xoay | GUI-04 |
| user32: biểu tượng, con trỏ, `.ani` | INP-03, GUI-15 |
| user32: bàn phím, bố cục, `ToUnicodeEx` | INP-04 |
| user32: chuột, raw input, `SendInput` | INP-01, INP-03 |
| user32: `WM_POINTER`, `WM_TOUCH`, cử chỉ, bút | INP-07 |
| user32: bộ nhớ tạm | GUI-09 |
| user32: cửa sổ nhiều tiến trình, `WM_COPYDATA`, `SetParent` chéo | GUI-10 |
| user32: cửa sổ trong suốt, `UpdateLayeredWindow`, vùng hình dạng | đã có, ghép với Vulkan ở GUI-03. Bản `Indirect` làm cùng GUI-03 |
| user32: nhiều desktop, window station | một phiên một desktop, handle giả đủ dùng. Không làm nhiều desktop vì phần mềm thường không cần |
| user32: DDE | không làm. Trả lỗi hợp lệ, vì chỉ bộ cài rất cũ gọi và có đường khác |
| user32: `RIM*`, `*UserTestToken*`, tiêm sự kiện, `Csr*`, hàm nội bộ không tài liệu | không làm, chỉ thành phần của Windows gọi |
| gdi32: chép ảnh, DIB, cọ, vùng, hình cơ bản | đã có, kiểm bằng GUI-02 |
| gdi32: đường dẫn, biến đổi, bút hình học, siêu tệp, bảng màu, gamma, ICM | GUI-14, gamma ở GUI-04 |
| gdi32: chữ, số đo, `GetGlyphOutline`, phông ảnh | GUI-11 |
| gdi32: liệt kê, thay, nạp phông | GUI-12 |
| gdi32: `Script*`, `Lpk*`; usp10 | GUI-13. `Lpk*` trả giá trị trung tính |
| gdi32: `ChoosePixelFormat`, `SwapBuffers` và `D3DKMT*` | D3-41 và D3-28 |
| gdi32: in ấn (`StartDoc`, winspool), `DdEntry*`, `Eng*`, `*OPM*`, `DDCCI*` | không làm. In chỉ báo không có máy in. Phần còn lại dành cho driver |
| msimg32: `AlphaBlend`, `TransparentBlt`, `GradientFill` | đã có. `DllInitialize`, `vSetDdrawflag` không cần |
| comctl32, RichEdit, uxtheme | GUI-07 |
| dwmapi | GUI-03, ảnh thu nhỏ ở GUI-19 và D3-44 |
| comdlg32, shell32, lối tắt, PIDL | GUI-18, phần không giao diện ở NT-32 |
| gdiplus | GUI-16 |
| windowscodecs (WIC), `OleLoadPicture`, biểu tượng PNG | GUI-15 |
| dwrite, d2d1, dcomp | D3-43, D3-42, D3-44, dựng trên GUI-11, GUI-12, GUI-13 và GUI-16 |
| imm32, msctf | GUI-17. Nhóm `CtfImm*` không làm vì là hàm nội bộ |
| oleacc, UIAutomation | GUI-21 |
| OLE kéo thả, khay thông báo | GUI-09 |
| Màn hình nền, thanh tác vụ, menu Start | GUI-19 |
| Trình quản lý tệp, cài và gỡ, lối tắt Android, cài đặt | GUI-20 |
| winmm: waveOut, mixer, aux, mmio, PlaySound, MCI, MIDI | SND-02, giờ và hẹn giờ đã có |
| winmm: waveIn | SND-09 |
| winmm: joystick | INP-05 |
| winmm: `gfx*`, driver cài thêm, hàm 16 bit | không làm, không còn phần mềm nào dùng |
| mmdevapi, audioses, avrt, âm không gian | SND-03 |
| xaudio2, x3daudio, xapofx, xactengine | SND-04 |
| dsound, EAX | SND-05. EAX không làm, báo không có |
| dmusic, dmsynth | SND-02, mức sau |
| msacm32, bộ giải mã | SND-06 |
| mfplat, mf, mfreadwrite, mfplay, mfmediaengine | SND-07. Nội dung có khoá bản quyền không hỗ trợ |
| quartz, qedit, avifil32, msvfw32, wmvcore | SND-08 |
| Bink, CRI, FMOD, Wwise | không cần làm, là mã của game, chỉ cần đường ra tiếng đúng |
| Khớp hình và tiếng, độ trễ tiếng, Bluetooth, chạy nền | SND-01 cấp đồng hồ, SND-07 và SND-08 dùng |
| SAPI (đọc chữ thành tiếng), camera | không làm trong 5.x, trả lỗi "không có thiết bị" |
| xinput1_1 tới 1_4, 9_1_0 | INP-05 |
| dinput, dinput8 | INP-06 |
| hid, raw input HID, GameInput, Windows.Gaming.Input, DualSense | INP-07 |
| Bộ phím chạm, con quay, tay cầm ảo | INP-02 |
| Bàn phím máy tính trên màn hình | INP-04 |
| Độ trễ chạm tới khung | INP-08 |
| ws2_32, wsock32 | NET-01, NET-02. `WSC*`, `Wah*` trả lỗi hợp lệ |
| mswsock | NET-02. `NSP*`, `Tcpip*_WSH*`, `rcmd` không làm vì chỉ nhà cung cấp mạng gọi |
| dnsapi, iphlpapi, ICMP, netlistmgr | NET-03. Sửa bảng định tuyến, đặt địa chỉ IP: không làm, Android không cho |
| TLS, chứng chỉ gốc | NET-04. Schannel và crypt32 ở NT-27, dùng chung lớp này |
| winhttp, wininet, urlmon, BITS | NET-05. AppCache, Gopher, quay số: không làm |
| Quyền INTERNET, chặn theo chương trình, tường lửa, riêng tư | NET-06 |
| Steam, Epic, GOG, chống gian lận | NET-07 |
| IPX, NetBEUI, Bluetooth socket, RAW socket | không làm. Android không cấp hoặc không còn ai dùng |
| DirectPlay (`dplayx`, `dpnet`) | không làm trong 5.x. Game cũ chỉ mất phần chơi mạng |
