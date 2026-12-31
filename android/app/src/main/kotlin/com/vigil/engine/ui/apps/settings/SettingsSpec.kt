package com.vigil.engine.ui.apps.settings

import java.text.Normalizer
import java.util.Locale
import kotlin.math.roundToInt

data class Words(val vi: String, val en: String = vi)
enum class Section(val label: Words, val block: Int) {
    PC(Words("Vigil PC"), 0),
    GENERAL(Words("Chung", "General"), 1),
    LOOK(Words("Giao diện", "Appearance"), 1),
    DESK(Words("Màn hình nền & Dock", "Desktop & Dock"), 1),
    SPEED(Words("Hiệu năng", "Performance"), 2),
    IMAGE(Words("Đồ họa", "Graphics"), 2),
    ENGINE(Words("Vigil Game Engine"), 2),
    MEMORY(Words("Bộ nhớ", "Memory"), 2),
    HARDWARE(Words("Phần cứng ảo", "Virtual hardware"), 2),
    WINDOWS(Words("Windows"), 3),
    INPUT(Words("Tay cầm và phím", "Gamepad & keys"), 3),
    DISKS(Words("Ổ đĩa và save", "Drives & saves"), 3),
    ADVANCED(Words("Nâng cao", "Advanced"), 4)
}

enum class Kind { TOGGLE, CHOICE, SLIDER, ACTION, INFO, PAGE }
enum class Scope { PC, GAME, BOTH }
enum class Condition { ALWAYS, DIAGNOSTICS, CUSTOM_CPU, AVX, PAGING, CUSTOM_DRIVER, EXE, SHARED, INTERNAL }

data class Visibility(
    val game: Boolean = false, val exe: Boolean = false, val shared: Boolean = true,
    val diagnostics: Boolean = false, val cpu: String = "auto", val avx: Boolean = true,
    val paging: Boolean = true, val driver: String = "auto"
) {
    fun allows(row: Setting): Boolean {
        if (row.scope != Scope.BOTH && (row.scope == Scope.GAME) != game) return false
        return when (row.whenShown) {
            Condition.ALWAYS -> true
            Condition.DIAGNOSTICS -> diagnostics
            Condition.CUSTOM_CPU -> cpu == "custom"
            Condition.AVX -> cpu == "custom" && avx
            Condition.PAGING -> paging
            Condition.CUSTOM_DRIVER -> driver == "custom"
            Condition.EXE -> exe
            Condition.SHARED -> shared
            Condition.INTERNAL -> false
        }
    }
}

data class Option(val value: Any, val label: Words = Words(value.toString()))
data class Setting(
    val id: String, val section: Section, val title: Words, val kind: Kind,
    val key: String? = null, val default: Any? = null, val options: List<Option> = emptyList(),
    val note: Words = Words(""), val group: Words = Words(""), val keywords: String = "",
    val scope: Scope = Scope.PC, val whenShown: Condition = Condition.ALWAYS,
    val restart: Boolean = false, val parent: String? = null, val bit: Int = 0,
    val range: IntRange = 0..100, val gameKey: String? = null
) {
    fun availableOptions(current: Any?) =
        if (key == "opt.hinh.optics" && current == 1) options + Option(1, Words("Tự động", "Auto"))
        else options

    val percentStep get() = if (key == ICON_SCALE) 5 else 1
    fun percent(value: Any?): Int {
        if (key != ICON_SCALE) return (value as Int).coerceIn(range)
        val scale = (value as? Float)?.takeIf { it.isFinite() } ?: 1f
        return (scale.coerceIn(.75f, 1.5f) * 20).roundToInt() * percentStep
    }
    val divisions get() = (range.last - range.first) / percentStep
    fun sliderPosition(percent: Int) = (percent - range.first).toFloat() / (range.last - range.first)
    fun sliderPercent(position: Float) = range.first + (position * divisions).roundToInt() * percentStep
    fun sliderValue(percent: Int): Any = if (key == ICON_SCALE) percent / 100f else percent

    fun keyFor(game: Boolean) = if (game) gameKey ?: key else key
    fun maskAfter(mask: Int, enabled: Boolean): Int {
        val set = if (key == "hw.disabled") !enabled else enabled
        return if (set) mask or bit else mask and bit.inv()
    }
    fun bitEnabled(mask: Int) = (mask and bit != 0) != (key == "hw.disabled")
}

internal const val ICON_SCALE = "ui.icon.scale"
internal val engineSummary = Words("Tinh chỉnh độ nét và chuyển động.", "Tune detail and motion in games.")
internal val engineLink = Words("Độ nét, tỉ lệ dựng và chuyển động", "Sharpness, render scale and motion")
internal val engineFooter = Words("Áp dụng từ lần mở game sau.", "Changes apply the next time you launch a game.")

internal fun engineEnabled(value: (String) -> Any?) = engineCount(value) > 0

internal fun engineCount(value: (String) -> Any?) =
    listOf("opt.hinh.optics", "opt.hinh.net", "opt.hinh.fluid", "opt.gpu.astc")
        .count { (value(it) as? Int ?: 0) > 0 }

internal object SettingsLayout {
    const val SIDEBAR = 184
    const val LABEL_WIDTH = SIDEBAR - 60
    const val LABEL_SIZE = 12
    const val INSET = 12
    const val TOP = 8
    const val CARD_GAP = 6
    const val FEATURE = 44
    const val INTRO = 54
    const val HEADING = 21
}

private val marks = Regex("\\p{M}+")
private val spaces = Regex("\\s+")
private fun fold(text: String) = Normalizer.normalize(text.lowercase(Locale.ROOT), Normalizer.Form.NFD)
    .replace(marks, "").replace('đ', 'd').trim()

class SettingsSpec(val rows: List<Setting> = catalog()) {
    val byId = rows.associateBy { it.id }
    val keys = rows.flatMap { listOfNotNull(it.key, it.gameKey) }.toSet()
    private val offline = rows.map { row ->
        if (row.whenShown == Condition.DIAGNOSTICS) row.copy(whenShown = Condition.ALWAYS, note = Words(
            "Bản này không hỗ trợ gửi báo cáo.", "Report sharing is unavailable in this build."))
        else row
    }
    fun visible(state: Visibility) = (if (state.diagnostics) rows else offline).filter(state::allows)
    private val index = (rows + offline).distinct().associateWith { row ->
        fold(buildString {
            for (w in listOf(row.title, row.note, row.group, row.section.label) + row.options.map { it.label }) {
                append(w.vi).append(' ').append(w.en).append(' ')
            }
            append(row.key.orEmpty()).append(' ').append(row.keywords)
        })
    }
    fun search(query: String, state: Visibility): List<Setting> {
        val terms = fold(query).split(spaces)
        return visible(state).filter { row -> terms.all { it in index.getValue(row) } }
    }
    companion object {
        val standard by lazy { SettingsSpec() }
        val sizes = listOf("848x480", "960x540", "1152x648", "1280x720", "1440x810", "1600x900",
            "1920x1080", "2240x1260", "2560x1440")
        val ratios = listOf(50, 55, 67, 75, 85, 100)
    }
}

private fun choice(v: Any, vi: String, en: String = vi) = Option(v, Words(vi, en))
private val off = choice(0, "Tắt", "Off")
private val auto = choice(0, "Tự động", "Auto")
private val automatic = choice("auto", "Tự động", "Auto")
private val custom = choice("custom", "Tùy chỉnh", "Custom")
private fun mb(n: Int) = choice(n, if (n >= 1024 && n % 1024 == 0) "${n / 1024} GB" else "$n MB")

private fun catalog() = buildList {
    var section = Section.PC
    var heading = Words("")
    fun row(id: String, vi: String, en: String, kind: Kind = Kind.INFO, default: Any? = null,
            options: List<Option> = emptyList(), note: Words = Words(""), words: String = "",
            scope: Scope = Scope.PC, show: Condition = Condition.ALWAYS, restart: Boolean = false,
            parent: String? = null, key: String? = if (default != null) id else null,
            bit: Int = 0, group: Words = heading, range: IntRange = 0..100, gameKey: String? = null) {
        add(Setting(id, section, Words(vi, en), kind, key, default, options, note, group, words,
            scope, show, restart, parent, bit, range, gameKey))
    }
    heading = Words("Thông tin máy", "Device information")
    row("device", "Máy và chip", "Device and chip", words = "android cpu")
    row("version", "Phiên bản", "Version", words = "windows vigil engine")
    row("physical", "Bộ nhớ máy", "Device memory", words = "ram")
    row("free", "Ổ C", "Drive C", words = "dung lượng trống free space")
    row("health", "Kiểm tra hệ thống", "System health", Kind.ACTION, words = "nhiệt mạng Vulkan")
    heading = Words("")
    section = Section.GENERAL
    row("language", "Ngôn ngữ", "Language", Kind.CHOICE, "system",
        listOf(choice("system", "Theo máy", "System"), choice("vi", "Tiếng Việt"), choice("en", "English")))
    val privacy = Words("Quyền riêng tư", "Privacy")
    row("covers.online", "Tải ảnh bìa qua mạng", "Download covers online", Kind.TOGGLE, false,
        note = Words("Chỉ gửi tên game đã lọc đến Steam.", "Only cleaned game titles are sent to Steam."), group = privacy)
    row("diagnostics-enabled", "Chia sẻ chẩn đoán", "Share diagnostics", Kind.TOGGLE, false,
        note = Words("Gửi tên game, mẫu máy, chip, FPS, nhiệt và lỗi tới Firebase sau phiên toàn màn hình. Không gửi đường dẫn hay nhật ký thô.",
            "Send game title, model, chip, FPS, temperature and errors to Firebase after full-screen sessions. No paths or raw logs."),
        show = Condition.DIAGNOSTICS, group = privacy)
    row("man.<path>", "Cách mở", "Launch mode", Kind.CHOICE, "auto",
        listOf(automatic, choice(false, "Cửa sổ Desktop", "Desktop window"), choice(true, "Toàn màn hình", "Full screen")),
        scope = Scope.GAME, show = Condition.SHARED)
    row("drive-<id>", "Môi trường của game", "Game environment", Kind.CHOICE, "containing",
        note = Words("PC riêng có ổ C và save riêng, luôn chạy toàn màn hình. Dùng cùng PC cho bộ cài và game.",
            "Private PCs have separate drives and saves and run full screen. Use the same PC for setup and play."),
        scope = Scope.GAME, show = Condition.EXE)
    row("openDrive", "Mở ổ C đã chọn", "Open selected C drive", Kind.ACTION, scope = Scope.GAME, show = Condition.EXE)
    section = Section.LOOK
    row("ui.mode", "Giao diện", "Appearance", Kind.CHOICE, "auto",
        listOf(choice("light", "Sáng", "Light"), choice("dark", "Tối", "Dark"), automatic))
    row("ui.accent", "Màu nhấn", "Accent color", Kind.CHOICE, "blue",
        listOf(choice("blue", "Xanh dương", "Blue"), choice("teal", "Xanh ngọc", "Teal"),
            choice("purple", "Tím", "Purple"), choice("pink", "Hồng", "Pink"), choice("orange", "Cam", "Orange"),
            choice("green", "Xanh lá", "Green"), choice("graphite", "Than chì", "Graphite")))
    row("ui.glass", "Độ đục của kính", "Glass opacity", Kind.SLIDER, 62, words = "trong suốt transparency")
    row("ui.calm", "Giảm chuyển động", "Reduce motion", Kind.TOGGLE, false)
    row("wall", "Hình nền", "Wallpaper", note = Words("Hình nền có sẵn của Vigil", "Built-in Vigil wallpaper"))
    section = Section.DESK
    heading = Words("Kích thước", "Size")
    row("dock.size", "Cỡ Dock", "Dock size", Kind.SLIDER, 100, range = 70..130)
    row(ICON_SCALE, "Cỡ biểu tượng trên nền", "Desktop icon size", Kind.SLIDER, 1f, range = 75..150,
        words = "desktop màn hình nền icon")
    row("ban.co", "Cỡ chữ và cửa sổ", "Text and window size", Kind.CHOICE, 2,
        listOf(choice(0, "Lớn", "Large"), choice(1, "Vừa", "Medium"), choice(2, "Nhỏ", "Small")), restart = true)
    heading = Words("Màn hình nền và Dock", "Desktop & Dock")
    row("ui.start", "Màn hình mở đầu", "Start screen", Kind.CHOICE, "desktop",
        listOf(choice("desktop", "Desktop"), choice("library", "Kho game", "Game library")))
    row("dock.zoom", "Độ phồng", "Magnification", Kind.SLIDER, 55)
    row("dock.hide", "Tự ẩn Dock", "Automatically hide Dock", Kind.TOGGLE, false)
    row("ui.minimize", "Hiệu ứng thu nhỏ", "Minimize effect", Kind.CHOICE, "genie",
        listOf(choice("genie", "Hút vào Dock", "Genie"), choice("scale", "Thu nhỏ", "Scale")))
    section = Section.SPEED
    heading = Words("Chế độ chơi", "Gameplay")
    row("cao", "Hiệu năng cao", "High performance", Kind.TOGGLE, false,
        note = Words("Máy ấm hơn và tốn pin hơn.", "Increases heat and battery use."))
    row("metric", "Vigil Metric", "Vigil Metric", Kind.CHOICE, 0,
        listOf(off, choice(1, "Gọn", "Compact"), choice(2, "Đầy đủ", "Full")),
        Words("Gọn chỉ hiện FPS. Tắt để ngừng ghi CSV.", "Compact shows FPS. Off stops CSV logging."))
    row("hint", "Gợi ý hiệu năng", "Performance hints", Kind.TOGGLE, true)
    val pace = Words("Nhịp khung", "Frame pacing")
    row("opt.nhip.deu", "Giãn đều khung hình", "Even frame pacing", Kind.TOGGLE, true,
        note = Words("Mượt hơn nhưng nút bấm trễ hơn một chút.", "Smoother motion with slightly more input lag."), group = pace)
    row("opt.nhip.dem", "Thêm một khung đệm", "Extra buffered frame", Kind.TOGGLE, false,
        note = Words("Có thể tăng FPS, đổi lại trễ thêm một khung.", "May raise FPS with one frame of lag."), group = pace)
    heading = Words("Mặc định", "Defaults")
    row("reset", "Đặt lại engine", "Reset engine settings", Kind.ACTION, words = "mặc định default", restart = true)
    section = Section.IMAGE
    heading = Words("Hiển thị", "Display")
    row("screen", "Độ phân giải game", "Game resolution", Kind.CHOICE, "1280x720",
        SettingsSpec.sizes.map { choice(it, it.substringAfter('x') + "p") },
        Words("Toàn màn hình", "Full screen"),
        scope = Scope.BOTH, gameKey = "screen-<id>")
    row("frame", "Khung hình", "Picture shape", Kind.CHOICE, 0, listOf(choice(0, "Đầy màn hình", "Full screen"),
        choice(1, "Kéo giãn", "Stretch"), choice(2, "Giữ 16:9", "Keep 16:9")))
    heading = Words("")
    section = Section.ENGINE
    row("opt.hinh.optics", "Vigil Optics", "Vigil Optics", Kind.CHOICE, 0, listOf(off,
        choice(3, "Siêu nhẹ", "Ultra light"), choice(4, "Cân bằng", "Balanced"), choice(5, "Cao cấp", "High quality"),
        choice(2, "Chỉ giảm độ phân giải", "Lower resolution only")),
        Words("Phóng ảnh độ phân giải thấp.", "Upscale low-res frames."), restart = true)
    row("opt.hinh.tile", "Tỉ lệ dựng", "Render scale", Kind.CHOICE, 100,
        SettingsSpec.ratios.map { choice(it, "$it%") },
        Words("Giảm tỉ lệ để giảm tải GPU.", "Lower the scale to ease GPU load."), restart = true)
    row("opt.hinh.net", "Vigil RCAS", "Vigil RCAS", Kind.CHOICE, 0,
        listOf(off, choice(1, "Nhẹ", "Lite"), choice(2, "Vừa", "Medium"), choice(3, "Mạnh", "Ultra")),
        Words("Làm nét đường viền và chi tiết.", "Sharpen edges and details."))
    row("opt.hinh.fluid", "Vigil FluidMotion", "Vigil FluidMotion", Kind.CHOICE, 0, listOf(off, choice(2, "2×")),
        Words("Chèn khung hình cho chuyển động mượt.", "Add frames for smoother motion."))
    row("opt.hinh.flow", "Dò chuyển động nhanh", "Fast motion search", Kind.TOGGLE, false,
        note = Words("Giảm thời gian dò chuyển động.", "Find motion faster for FluidMotion."))
    row("opt.gpu.astc", "Nén ảnh", "Texture compression", Kind.CHOICE, 0, listOf(off, choice(1, "Chất lượng", "Quality"),
        choice(2, "Vừa", "Medium"), choice(3, "Hiệu năng", "Performance")),
        Words("Giảm RAM, có thể làm mờ chi tiết.", "Save RAM with less texture detail."))
    section = Section.MEMORY
    heading = Words("Bộ nhớ game", "Game memory")
    row("VIGIL_RAM_MB", "RAM thật tối đa", "Maximum RAM", Kind.CHOICE, 0,
        listOf(auto) + listOf(4096, 5120, 6144, 8192).map(::mb))
    row("opt.mem.ngansach", "Báo VRAM theo RAM thật", "Report VRAM from real RAM", Kind.TOGGLE, false)
    row("VIGIL_PAGE_MB", "RAM ảo", "Virtual RAM", Kind.CHOICE, 0,
        listOf(auto, choice(-1, "Tắt", "Off")) + listOf(2048, 4096, 8192, 12288).map(::mb),
        Words("Giảm lỗi thiếu RAM, tăng ghi đĩa.", "Fewer memory errors, more disk writes."))
    heading = Words("Ghi đĩa và bộ đệm", "Disk writes and cache")
    row("VIGIL_PAGE_GUARD_GB", "Giới hạn ghi mỗi giờ", "Hourly write limit", Kind.CHOICE, 32,
        listOf(16, 32, 64, 120).map { choice(it, "$it GB") },
        Words("Ghi nhiều có thể làm bộ nhớ máy mau mòn.", "Heavy writes may wear out storage."), show = Condition.PAGING)
    row("written", "Đã ghi trong giờ qua", "Written in the last hour", show = Condition.PAGING)
    row("VIGIL_PAGE_MBPS", "Tốc độ RAM ảo", "Virtual RAM speed", Kind.CHOICE, 0,
        listOf(auto) + listOf(100, 250, 500).map { choice(it, "$it MB/s") } + choice(-1, "Tối đa", "Max"),
        show = Condition.PAGING)
    row("VIGIL_PAGE_CACHE_MB", "Đệm RAM ảo", "Virtual RAM cache", Kind.CHOICE, 0,
        listOf(auto) + listOf(256, 512, 1024).map(::mb), show = Condition.PAGING)
    section = Section.HARDWARE
    heading = Words("Thiết bị mô phỏng", "Emulated devices")
    row("hw.gpu", "GPU", "GPU", Kind.CHOICE, "auto", listOf(automatic, choice("native", "GPU thật", "Native GPU"),
        choice("virtual", "Vigil Virtual GPU"), choice("compat", "Tương thích", "Compatibility")), restart = true)
    row("hw.cpu", "CPU x64", "CPU x64", Kind.CHOICE, "auto", listOf(automatic,
        choice("compat", "Không AVX", "No AVX"), choice("avx2", "AVX2"), custom), restart = true)
    row("cpu", "Tùy chỉnh CPU", "Custom CPU", Kind.PAGE, show = Condition.CUSTOM_CPU)
    row("hw.cores", "Số lõi hiển thị", "Reported cores", Kind.CHOICE, 0,
        listOf(auto) + (1..64).map { Option(it) }, parent = "cpu", show = Condition.CUSTOM_CPU, restart = true)
    row("hw.avx", "AVX / AVX2", "AVX / AVX2", Kind.TOGGLE, true, parent = "cpu", show = Condition.CUSTOM_CPU, restart = true)
    for ((i, name) in listOf("FMA3", "F16C", "BMI1", "BMI2").withIndex()) {
        row(name, name, name, Kind.TOGGLE, 0, key = "hw.disabled", bit = 1 shl i, parent = "cpu",
            show = if (i < 2) Condition.AVX else Condition.CUSTOM_CPU, restart = true)
    }
    row("hw.strict", "Thứ tự bộ nhớ nghiêm ngặt", "Strict memory ordering", Kind.TOGGLE, false,
        parent = "cpu", show = Condition.CUSTOM_CPU, restart = true)
    row("opt.cpu.cache", "Bộ nhớ đệm JIT", "JIT disk cache", Kind.CHOICE, "auto",
        listOf(automatic, choice("0", "Tắt", "Off"), choice("1", "Bật", "On")), restart = true)
    section = Section.WINDOWS
    heading = Words("Trình điều khiển Windows", "Windows drivers")
    row("mode", "Trình điều khiển", "Driver mode", Kind.CHOICE, "auto",
        listOf(automatic, choice("full", "Đầy đủ", "Full Driver"), choice("standard", "Tiêu chuẩn", "Standard"), custom),
        Words("Áp dụng khi mở lại game.", "Applies on the next launch."), scope = Scope.BOTH)
    val flags = listOf(Words("Driver phần mềm", "Software drivers"), Words("Dịch vụ Windows", "Windows services"),
        Words("HID nâng cao · Thử nghiệm", "Advanced HID · Experimental"), Words("Màn hình chung", "Shared desktop"),
        Words("Sự kiện liên tiến trình", "Shared events"))
    for ((i, name) in flags.withIndex()) row("driver.$i", name.vi, name.en, Kind.TOGGLE, 0, key = "mask",
        bit = 1 shl i, scope = Scope.BOTH, show = Condition.CUSTOM_DRIVER)
    row("scan", "Lần kiểm tra gần nhất", "Last scan", scope = Scope.GAME, words = "dll sys")
    heading = Words("")
    row("components", "Thành phần Windows", "Windows components", Kind.PAGE, words = "môi trường gỡ cài Java")
    row("slot", "Ổ C đang quản lý", "Manage drive C", Kind.CHOICE, 0, parent = "components", key = null,
        note = Words("Không đổi ổ của game.", "Game assignments stay unchanged."))
    section = Section.INPUT
    heading = Words("Điều khiển trong game", "In-game controls")
    row("pad", "Nút ảo", "Touch controls", Kind.CHOICE, 0,
        listOf(off, choice(1, "Tay cầm ảo", "Gamepad"), choice(2, "Phím và chuột ảo", "Keys & mouse")))
    row("drag", "Kéo để xoay góc nhìn", "Drag to look around", Kind.TOGGLE, false)
    row("mouseCapture", "Khóa chuột khi chơi", "Capture mouse in games", Kind.TOGGLE, false)
    heading = Words("Kết nối", "Connections")
    row("devices", "Thiết bị nhập", "Input devices", words = "chuột mouse keyboard controller")
    row("bluetooth", "Ghép đôi Bluetooth", "Pair Bluetooth devices", Kind.ACTION)
    section = Section.DISKS
    heading = Words("Lưu trữ", "Storage")
    row("otg", "Thiết bị OTG", "OTG devices", Kind.ACTION, words = "usb ổ rời external")
    row("storage.temp.mode", "Tệp tạm", "Temporary files", Kind.CHOICE, "auto", listOf(automatic,
        choice("internal", "Bộ nhớ trong", "Internal storage"), choice("external", "Ổ rời OTG", "External storage")), restart = true)
    row("clean", "Dọn tệp tạm OTG", "Clear temporary OTG files", Kind.ACTION)
    heading = Words("Dữ liệu game", "Game data")
    row("export", "Xuất save", "Export saves", Kind.ACTION, words = "vsave")
    row("import", "Nhập save", "Import saves", Kind.ACTION, words = "vsave")
    row("previous", "Bản cũ", "Previous saves", Kind.ACTION, words = "bak backup")
    row("folders", "Thư mục game", "Game folders", default = "")
    section = Section.ADVANCED
    heading = Words("Chẩn đoán và tối ưu", "Diagnostics and tuning")
    row("opt.cpu.ghikhung", "Ghi khung chậm", "Log slow frames", Kind.TOGGLE, false,
        note = Words("Ghi vào ketqua/khung-cham.csv.", "Write to ketqua/khung-cham.csv."))
    row("extra", "Tham số bổ sung", "Extra arguments", Kind.ACTION, "", words = "VIGIL_OPT flags")
    row("report", "Xuất bảng tối ưu", "Export optimization report", Kind.ACTION)
    for ((key, value) in mapOf("day" to true, "fps" to false, "home.desktop" to false,
        "opt.he.driver" to "0", "opt.he.dichvu" to "0", "opt.ban.chung" to "0", "opt.mem.odia" to "1",
        "intro.pc" to false, "home.last" to null, "home.pin.<uuid>" to null, "ack.runtime.183.<slot>.<path>" to null,
        "opt.<name>" to null, "profile-<id>.json.scan" to null, "moi-truong-da-cai.json" to null) +
        listOf("optics", "rcas", "fluid", "lumina", "nen").associate { "mo.$it" to true }) {
        row(key, key, key, default = value, show = Condition.INTERNAL, key = key)
    }
}
