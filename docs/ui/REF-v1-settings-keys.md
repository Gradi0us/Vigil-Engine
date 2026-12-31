# REF-v1 · Khóa Cài đặt Vigil PC

Mặc định là giá trị hiệu dụng khi chưa có tùy chỉnh, trên bản cài mới. Bảng dùng kiểu của dữ liệu lưu. Cột mặc định dùng giá trị logic của hàng trong SettingsSpec, ∅ khi không có giá trị. Trừ các ngoại lệ ghi bên dưới, kho là SharedPreferences `vigil` của Store. Không ghi khi chỉ mở trang hoặc tìm kiếm.

| Khóa | Kiểu và giá trị lưu | Mặc định | Nơi đọc, ghi và ngoại lệ |
|---|---|---|---|
| `language` | String system, vi, en | system | Store.language/setLanguage, Look, kho vigil-language dùng chung tiến trình |
| `covers.online` | Boolean | false | LibraryUi, PcHomeActivity, DesktopActivity, tải ảnh bìa |
| `diagnostics-enabled` | Tệp UUID trong noBackupFilesDir | false | PerformanceReports.change/enabled, chỉ hiện khi bản dựng hỗ trợ |
| `intro.pc` | Boolean | false | LibraryUi, đã xem giới thiệu |
| `folders` | String các đường dẫn cách nhau bằng xuống dòng | "" | Store.folders/addFolder/dropFolder, Kho game |
| `home.last` | String đường dẫn chọn gần nhất | ∅ | PcHomeActivity, không tự chọn lại nếu thiếu |
| `home.pin.<uuid>` | String đường dẫn | ∅ | PinnedGame, phím tắt |
| `home.desktop` | Boolean | false | PcHomeActivity cũ, true mở Desktop. Ghi cùng ui.start khi người dùng đổi màn hình đầu |
| `ui.mode` | String light, dark, auto | auto | Ui.mode/dark, tự động theo Android |
| `ui.accent` | String blue, teal, purple, pink, orange, green, graphite | blue | Ui.accent/colors |
| `ui.glass` | Int 0–100 | 62 | Ui.glassAmount, phần trăm độ đục |
| `ui.calm` | Boolean | false | Ui.calm, cũng giảm khi Android tắt hiệu ứng |
| `ban.co` | Int 0 lớn, 1 vừa, 2 nhỏ | 2 | DesktopActivity.desktopPreset, lần mở PC sau |
| `ui.start` | String desktop, library | desktop | Ui.startDesktop, vỏ mới |
| `dock.size` | Int 70–130 | 100 | Ui.dockSize, phần trăm |
| `dock.zoom` | Int 0–100 | 55 | Ui.dockZoom, phần trăm |
| `dock.hide` | Boolean | false | Ui.dockHide |
| `ui.minimize` | String genie, scale | genie | Ui.genie |
| `cao` | Boolean | false | EngineControls.fast, Store.optString, đặt lại các ghi đè thuộc mức nhanh |
| `screen` | String W×H, ký tự x thường | 1280x720 | Store.base/screen, Launch |
| `frame` | Int 0 đầy màn hình, 1 kéo giãn, 2 giữ 16:9 | 0 | Store.frame, thiếu thì theo day |
| `day` | Boolean | true | Store.frame, true cho 0, false cho 2 |
| `metric` | Int 0 tắt, 1 gọn, 2 đầy đủ | 0 | Store.metricMode, Launch, thiếu thì theo fps |
| `fps` | Boolean | false | Store.metricMode, true cho 1 |
| `hint` | Boolean | true | Launch, PlayActivity, gợi ý hiệu năng |
| `opt.nhip.deu` | String 0/1 | true | EngineControls, SYNC_PACE |
| `opt.nhip.dem` | String 0/1 | false | EngineControls, SYNC_BUFFER |
| `opt.mem.ngansach` | String 0/1 | false | EngineControls, MEM_BUDGET |
| `opt.cpu.ghikhung` | String 0/1 trong giao diện | false | EnginePanel, CPU_FRAMELOG, giữ nguyên mức khác khi chỉ đọc |
| `opt.hinh.optics` | String 0–5 | 0 | Store.setOptics xóa khi 0. Giữ 1 tự động cũ, menu 0, 3, 4, 5, 2 |
| `opt.hinh.tile` | String 50, 55, 67, 75, 85, 100 | 100 | Store.setOptics xóa khi 100 |
| `opt.hinh.net` | String 0–3 | 0 | Store.setSharpness, RCAS |
| `opt.hinh.fluid` | String 0, 2 | 0 | Store.setFluid, FluidMotion |
| `opt.hinh.flow` | String 0/1 | false | Store.setFlow |
| `opt.gpu.astc` | String 0–3 | 0 | Store.setCompression xóa khi 0. Store.compression đọc cả Boolean true cũ thành 1 |
| `opt.cpu.cache` | String 0/1 hoặc thiếu | auto | HardwareSettings, Store.setOpt, tự động xóa khóa |
| `opt.mem.odia` | String 0/1 | 1 | MEM_DISK, Store.setMemory xóa khi chỉnh PAGE hoặc đặt RAM dương |
| `opt.he.driver` | String 0/1 | 0 | EnginePanel.COMPAT, RuntimeProfiles chuyển sang bit 1 khi chưa có hồ sơ PC |
| `opt.he.dichvu` | String 0/1 | 0 | EnginePanel.COMPAT, RuntimeProfiles chuyển sang bit 2 |
| `opt.ban.chung` | String 0/1 | 0 | RuntimeProfiles chuyển sang bit 8, Desktop buộc dùng chung trong môi trường |
| `opt.<name>` | String theo tùy chọn engine | ∅ | Store.optString chuyển các khóa động sang VIGIL_OPT. EngineControls dùng Engine.optList để tính mặc định theo cao, xóa ghi đè trùng mặc định |
| `VIGIL_RAM_MB` | Int 0 tự động hoặc 1 đến memoryMax | 0 | Store.setMemory/env, các mức nhanh 4096, 5120, 6144, 8192 MB |
| `VIGIL_PAGE_MB` | Int 0 tự động, -1 tắt, 2048, 4096, 8192, 12288 | 0 | Store.env, chỉ đề xuất mức vừa dung lượng sau khi chừa 2048 MB |
| `VIGIL_PAGE_GUARD_GB` | Int 16, 32, 64, 120 | 32 | Store.memory, -1 cũ đọc thành 120, còn lại ngoài miền về 32 |
| `VIGIL_PAGE_MBPS` | Int 0 tự động, 100, 250, 500, -1 tối đa | 0 | Store.env khi bật RAM ảo |
| `VIGIL_PAGE_CACHE_MB` | Int 0, 256, 512, 1024 | 0 | Store.env khi bật RAM ảo |
| `hw.gpu` | String auto, native, virtual, compat | auto | HardwareOptions.environment, VG_GPU_PROFILE |
| `hw.cpu` | String auto, compat, avx2, custom | auto | HardwareSettings, HardwareOptions.environment |
| `hw.cores` | Int 0 tự động hoặc 1–64 giới hạn theo máy | 0 | VG_CPU_CORES ở chế độ custom |
| `hw.avx` | Boolean | true | VG_AVX ở chế độ custom |
| `hw.disabled` | Int 0–15 | 0 | VG_CPU_DISABLE, bit tắt FMA3 1, F16C 2, BMI1 4, BMI2 8. Không xóa hai bit đầu khi tắt AVX |
| `hw.strict` | Boolean | false | VG_TSO_STRICT ở chế độ custom |
| `pad` | Int 0 tắt, 1 tay cầm, 2 phím và chuột | 0 | Launch, PadView.Mode |
| `drag` | Boolean | false | Launch, PlayActivity |
| `mouseCapture` | Boolean | false | PlayActivity, thiếu thì dùng drag |
| `storage.temp.mode` | String auto, internal, external | auto | TempStorage.configure, chỉ áp dụng cho thư mục tạm Windows |
| `extra` | String tham số bổ sung | "" | Store.extra/flags, Launch |
| `man.<path>` | Boolean true toàn màn hình, false cửa sổ, thiếu là tự động | auto | PcHomeActivity, DesktopActivity, theo cách mở nếu thiếu. PC riêng luôn toàn màn hình |
| `drive-<id>` | Tệp chứa một chữ số 0–4 | containing | GameDrive.read/save, xóa khi chọn ổ chứa EXE, ngoài ổ riêng về 0 |
| `screen-<id>` | Tệp chứa kích thước như screen | inherit | GameResolution.read/save, xóa để theo PC |
| `mode` | String auto, full, standard, custom | auto | RuntimeProfiles, trường trong profile-pc.json hoặc profile-<id>.json. Game thiếu tệp là inherit |
| `mask` | Int 0–31 | 0 | RuntimeProfiles, cùng tệp mode. Bit 1 driver, 2 dịch vụ, 4 HID, 8 màn hình chung, 16 sự kiện |
| `profile-<id>.json.scan` | Tệp JSON kết quả quét | ∅ | RuntimeProfiles.last/record, chỉ đọc trong Cài đặt |
| `ack.runtime.183.<slot>.<path>` | String warningKey | ∅ | EnvironmentUi, xác nhận cảnh báo cho game và ổ đã chọn |
| `moi-truong-da-cai.json` | Tệp JSON theo ổ | ∅ | GameDrive.ledger, MoiTruong.records và kiểm tra quyền gỡ thành phần |
| `mo.optics` | Boolean | true | EnginePanel, mở nhóm Optics |
| `mo.rcas` | Boolean | true | EnginePanel, mở nhóm RCAS |
| `mo.fluid` | Boolean | true | EnginePanel, mở nhóm FluidMotion |
| `mo.nen` | Boolean | true | EnginePanel, mở nhóm nén ảnh |
| `mo.lumina` | Boolean, nhánh cũ không ghi khi thiếu mức | true | EnginePanel.block, khối Lumina không có điều khiển |

## Quy tắc kế thừa

- `<id>` là SHA-256 dạng hex của đường dẫn tuyệt đối. `<path>` là đường dẫn của Program. Tệp cấu hình nằm trong filesDir. Ổ riêng lưu sổ cài đặt dưới pc-1 đến pc-4. Ổ đang quản lý trong trang Thành phần chỉ tồn tại trong phiên xem.
- Hai hàng dùng chung giữa PC và game là độ phân giải và chế độ trình điều khiển, kèm năm bit khi tùy chỉnh. Các cỡ là 848x480, 960x540, 1152x648, 1280x720, 1440x810, 1600x900, 1920x1080, 2240x1260, 2560x1440.
- Trả chế độ game về PC sẽ xóa hồ sơ riêng. Nếu PC dùng custom, trả một bit sẽ chép giá trị hiện tại của riêng bit đó. Với các chế độ khác, hỏi trước khi trả cả nhóm vì định dạng cũ không lưu kế thừa từng bit.
- Vỏ đăng ký `SettingsChanges.observe(root, redraw)` trên View gốc. Hàm nhận tên khóa của cả chín tùy chọn Ui, tự ngừng nghe khi View rời cửa sổ. Gọi close khi bỏ đăng ký hẳn. Hình nền hiện do Wall.make cung cấp, chưa có khóa lưu riêng.
