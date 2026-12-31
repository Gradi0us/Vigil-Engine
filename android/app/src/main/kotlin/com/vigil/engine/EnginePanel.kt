package com.vigil.engine

import android.app.Activity
import android.graphics.Typeface
import android.view.Gravity
import android.view.View
import android.widget.LinearLayout
import android.widget.Switch
import android.widget.TextView

/**
 * Trang Vigil Engine trong Cài đặt. Chỉ có thứ người chơi thấy khác hoặc phải đánh đổi; công tắc kỹ thuật thì engine tự quyết,
 * danh sách đủ để dò lỗi nằm ở màn hình kho game (MainActivity.tune).
 */
class EnginePanel(private val a: Activity, private val list: LinearLayout, private val again: () -> Unit) {
    enum class Page(val vi: String, val en: String) { SPEED("Hiệu năng", "Performance"), VIGIL("Vigil Engine", "Vigil Engine"), IMAGE("Hình ảnh", "Graphics"), MEMORY("Bộ nhớ", "Memory"), COMPAT("Tương thích", "Compatibility"), ENV("Môi trường", "Environment") }
    private class Item(val page: Page, val opts: List<String>, val vi: String, val en: String, val noteVi: String, val noteEn: String)
    private val items = listOf(
        Item(Page.VIGIL, listOf("cpu.ghikhung"), "Ghi khung chậm", "Log slow frames", "Lưu 1 giây trước và sau mỗi đợt giật vào ketqua/khung-cham.csv.", "Save one second before and after each hitch to ketqua/khung-cham.csv."),
        Item(Page.SPEED, listOf("nhip.deu"), "Giãn đều khung hình", "Even frame pacing", "Chuyển động đều tay hơn. Tắt thì bấm nút nhạy hơn một chút.", "Smoother motion. Turning it off makes controls slightly quicker."),
        Item(Page.SPEED, listOf("nhip.dem"), "Thêm một khung đệm", "One extra buffered frame", "Thường được nhiều FPS hơn, đổi lại bấm nút trễ thêm một khung.", "Usually more FPS, at the cost of one frame of input delay."),
        Item(Page.MEMORY, listOf("mem.ngansach"), "Báo VRAM theo RAM thật", "Report VRAM from real RAM", "Game tự chọn mức vừa với máy. Có game sẽ tự hạ độ nét của ảnh.", "Games pick a level that fits the phone. Some may lower texture detail."),
        Item(Page.COMPAT, listOf("he.dichvu"), "Tự chạy dịch vụ nền", "Start background services", "Bật nếu phần mềm báo thiếu dịch vụ Windows. Tốn thêm RAM.", "Turn on if a program says a Windows service is missing. Uses more RAM."),
        Item(Page.COMPAT, listOf("he.driver"), "Nạp driver phần mềm", "Load software drivers", "Thử khi phần mềm báo không mở được driver. Driver chống gian lận vẫn không chạy.", "Try this if a program can't open its driver. Anti-cheat drivers still won't run."))
    private val opts = try { Engine.optList() } catch (_: UnsatisfiedLinkError) { emptyList() }
    private fun t(vi: String, en: String) = Look.t(vi, en)
    private fun dp(v: Int) = (v * a.resources.displayMetrics.density + .5f).toInt()
    private fun words(s: String, size: Float, color: Int = Look.TEXT, bold: Boolean = false) = TextView(a).apply { text = s; textSize = size; setTextColor(color); if (bold) typeface = Typeface.create("sans-serif-medium", Typeface.NORMAL) }
    private val controls = EngineControls(a, opts)
    private fun apply() = controls.publish()
    private fun line(title: String, note: String, right: View?, tag: String = "", warn: Boolean = false): LinearLayout {
        val left = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL }
        left.addView(LinearLayout(a).apply { gravity = Gravity.CENTER_VERTICAL
            addView(words(title, 15f), LinearLayout.LayoutParams(0, -2, 1f))
            if (tag.isNotEmpty()) addView(words(tag, 11f, if (warn) Look.RED else Look.DIM).apply { background = Look.round(0x1AFFFFFF, dp(6).toFloat()); setPadding(dp(6), dp(1), dp(6), dp(2)) }, LinearLayout.LayoutParams(-2, -2).apply { leftMargin = dp(8) }) })
        if (note.isNotEmpty()) left.addView(words(note, 12.5f, Look.DIM).apply { setPadding(0, dp(2), dp(12), 0); setLineSpacing(0f, 1.15f) })
        val row = LinearLayout(a).apply {
            gravity = Gravity.CENTER_VERTICAL
            setPadding(0, dp(10), 0, dp(10))
            if (right is LinearLayout) {
                orientation = LinearLayout.VERTICAL
                addView(left, LinearLayout.LayoutParams(-1, -2))
                addView(android.widget.HorizontalScrollView(a).apply { addView(right) })
            } else {
                addView(left, LinearLayout.LayoutParams(0, -2, 1f))
                if (right != null) addView(right)
            }
        }
        list.addView(row); return row
    }
    private fun choice(names: List<String>, now: Int, pick: (Int) -> Unit) = LinearLayout(a).apply {
        background = Look.round(0x14FFFFFF, dp(12).toFloat()); setPadding(dp(3), dp(3), dp(3), dp(3))
        names.forEachIndexed { i, s -> addView(words(s, 13.5f, if (i == now) Look.INK else Look.TEXT, i == now).apply { gravity = Gravity.CENTER; setPadding(dp(14), 0, dp(14), 0); minHeight = dp(40); background = Look.press(dp(9).toFloat(), if (i == now) Look.round(Look.TEAL, dp(9).toFloat()) else null); isSelected = i == now; setOnClickListener { if (i != now) pick(i) } }) }
    }
    @Suppress("DEPRECATION") private fun flip(on: Boolean, name: String, act: (Switch, Boolean) -> Unit) = Switch(a).apply { isChecked = on; contentDescription = name; setOnCheckedChangeListener { v, x -> if (v.isPressed || v.isAccessibilityFocused) act(this, x) } }
    fun language(changed: () -> Unit) {
        val codes = listOf("system", "vi", "en")
        val labels = listOf(t("Theo máy", "System"), t("Tiếng Việt", "Tiếng Việt"), "English")
        list.addView(words(t("Ngôn ngữ", "Language"), 15f))
        list.addView(android.widget.HorizontalScrollView(a).apply {
            addView(choice(labels, codes.indexOf(Store.language(a))) {
                Store.setLanguage(a, codes[it])
                changed()
            })
        })
    }

    private fun reset() { controls.reset(); again() }

    private var environmentSlot = 0
    private fun environment() {
        val drive = GameDrive(environmentSlot)
        line(t("Ổ C đang quản lý", "Manage drive C"),
            t("Chọn PC để xem và cài thành phần Windows. Game giữ lựa chọn riêng.",
                "Select a PC to manage its Windows components. Game assignments stay unchanged."),
            choice(GameDrive.SLOTS.map { GameDrive(it).title() }, drive.slot) { index ->
                environmentSlot = index
                again()
            })
        val top = line("Windows 10 · 64-bit · 19045",
            t("Engine khai báo bản này. Mở được chương trình 32-bit và 64-bit. Gói chưa thử có thể không hoạt động.",
              "Version reported by the engine. Runs 32-bit and 64-bit programs. Untested packages may fail."), null)
        val ui = EnvironmentUi(a)
        ui.work({
            val records = MoiTruong.records(a, drive)
            MoiTruong.catalog(a).map { p ->
                Triple(p, p.detected(a, drive), MoiTruong.owned(a, p, records.optJSONObject(p.id), drive))
            }
        }) { rows ->
            if (top.parent !== list) return@work
            for (installed in listOf(true, false)) {
                val group = rows.filter { it.second == installed }
                if (group.isEmpty()) continue
                list.addView(words(if (installed) t("Đã cài", "Installed") else t("Có thể cài", "Available"), 15f, Look.TEAL, true))
                for ((pkg, _, owned) in group) {
                    val button = if (installed && !owned || !installed && pkg.data.getString("trang_thai") == "chua_chay") null else words(
                        if (owned) t("Gỡ", "Remove") else t("Cài", "Install"), 14f, Look.TEXT, true).apply {
                        minHeight = dp(42); gravity = Gravity.CENTER
                        setPadding(dp(16), 0, dp(16), 0)
                        background = Look.press(dp(12).toFloat(), Look.round(0x24FFFFFF, dp(12).toFloat()))
                        setOnClickListener {
                            val refresh = { if (top.parent === list) again() }
                            if (owned) ui.remove(pkg, drive, refresh) else ui.install(listOf(pkg), drive) { refresh() }
                        }
                    }
                    val use = t(pkg.data.getString("use"), pkg.data.getString("en"))
                    val state = if (owned) t("Vigil đã cài", "Installed by Vigil") else if (installed) t("Có sẵn trong ổ C:", "Already on drive C:") else pkg.state()
                    line(pkg.title, state + " · " + use + " · ≈%.1f MB".format(pkg.size / 1e6), button)
                }
            }
        }
    }

    fun show(p: Page) {
        if (p == Page.ENV) return environment()
        if (opts.isEmpty()) { line(t("Không nạp được engine", "The engine could not be loaded"), t("Cài lại app rồi thử lại.", "Reinstall the app and try again."), null); return }
        if (p == Page.SPEED) speed()
        if (p == Page.VIGIL) vigil()
        if (p == Page.IMAGE) image()
        if (p == Page.MEMORY) memory()
        for (it in items) if (it.page == p) {
            val set = opts.filter { o -> o.name in it.opts }; if (set.isEmpty()) continue
            val title = t(it.vi, it.en)
            line(title, t(it.noteVi, it.noteEn), flip(set.all(controls::checked), title) { _, x ->
                for (o in set) controls.set(o, x)
            })
        }
        if (p == Page.SPEED && (Store.memoryKeys.any { Store.memory(a, it) != 0 } || Store.fast(a) || Store.optics(a) != 0 || Store.ratio(a) != 100 || Store.sharpness(a) != 0 || Store.compression(a) != 0 || opts.any { Store.optChoice(a, it.name) != null })) line(t("Về mặc định", "Reset to default"), t("Cho mọi thiết lập của engine.", "For every engine setting."),
            words(t("Đặt lại", "Reset"), 13.5f, Look.TEXT, true).apply { gravity = Gravity.CENTER; minHeight = dp(40); setPadding(dp(16), 0, dp(16), 0); background = Look.press(dp(12).toFloat(), Look.round(0x24FFFFFF, dp(12).toFloat())); setOnClickListener { reset() } })
        list.addView(words(t("Thay đổi có tác dụng với chương trình mở sau đó.", "Changes apply to programs opened afterwards."), 12.5f, Look.DIM).apply { setPadding(0, dp(10), 0, 0) })
    }
    private fun memory() {
        val info = android.app.ActivityManager.MemoryInfo()
        a.getSystemService(android.app.ActivityManager::class.java).getMemoryInfo(info)
        val total = (info.totalMem shr 20).toInt()
        val max = Store.memoryMax(info)
        val ram = Store.memory(a, Store.RAM).coerceIn(0, max)
        val page = Store.memory(a, Store.PAGE)
        val available = ((Store.root(a).usableSpace shr 20) - 2048).coerceAtLeast(0L)
        val game = if (ram == 0) max else ram
        fun gb(mb: Int) = "%.1f GB".format(mb / 1024.0)
        val estimate = if (ram == 0) t("Ước tính · ", "Estimate · ") else ""
        list.addView(words(estimate + t("Máy ${gb(total)} · Game ${gb(game)} · Android ${gb(total - game)}",
            "Device ${gb(total)} · Game ${gb(game)} · Android ${gb(total - game)}"), 13f, Look.TEXT, true))
        list.addView(LinearLayout(a).apply {
            background = Look.round(0x28FFFFFF, dp(5).toFloat())
            addView(View(a).apply { background = Look.round(Look.TEAL, dp(5).toFloat()) },
                LinearLayout.LayoutParams(0, -1, game.toFloat()))
            addView(View(a), LinearLayout.LayoutParams(0, -1, (total - game).toFloat()))
        }, LinearLayout.LayoutParams(-1, dp(9)).apply { topMargin = dp(8) })
        fun save(key: String, value: Int) { Store.setMemory(a, key, value); apply(); again() }
        fun custom() {
            val input = android.widget.EditText(a).apply {
                inputType = android.text.InputType.TYPE_CLASS_NUMBER
                hint = "1–$max MB"
                if (ram > 0) { setText(ram.toString()); selectAll() }
            }
            val dialog = GlassDialog(a).setTitle(t("RAM thật tối đa (MB)", "Maximum RAM (MB)"))
                .setView(input).setNegativeButton(t("Hủy", "Cancel"), null)
                .setPositiveButton(t("Đồng ý", "OK"), null).show()
            dialog.getButton(android.content.DialogInterface.BUTTON_POSITIVE).setOnClickListener {
                val n = input.text.toString().toIntOrNull()
                if (n == null || n !in 1..max) input.error = "1–$max MB"
                else { dialog.dismiss(); save(Store.RAM, n) }
            }
        }
        fun row(key: String, title: String, note: String, values: List<Int>, now: Int, names: List<String>? = null) {
            val labels = names ?: values.map {
                when {
                    it == 0 -> t("Tự động", "Auto")
                    it == -1 -> t("Tắt", "Off")
                    it == -2 -> t("Tự nhập", "Custom")
                    key == Store.CACHE || it % 1024 != 0 -> "$it MB"
                    else -> "${it / 1024} GB"
                }
            }
            line(title, note, null)
            val strip = android.widget.HorizontalScrollView(a)
            val buttons = choice(labels, values.indexOf(now)) { i ->
                if (values[i] == -2) custom() else save(key, values[i])
            }
            strip.addView(buttons)
            list.addView(strip, LinearLayout.LayoutParams(-1, -2))
            buttons.getChildAt(values.indexOf(now))?.let { v -> strip.post { strip.scrollTo(maxOf(0, v.right - strip.width), 0) } }
        }
        val presets = listOf(0, 4096, 5120, 6144, 8192, ram).distinct().filter { it <= max }.sorted()
        row(Store.RAM, t("RAM thật tối đa", "Maximum RAM"),
            t("Đặt thấp để Android còn RAM, nhưng game có thể phải nạp lại dữ liệu.", "A lower limit leaves more for Android but can make games reload data."),
            if (max > 0) presets + (-2) else presets, ram)
        val sizes = listOf(0, -1, 2048, 4096, 8192, 12288).filter { it <= available }
        row(Store.PAGE, t("RAM ảo", "Virtual RAM"),
            if (page !in sizes) t("Không đủ chỗ cho ${page / 1024} GB đã chọn, hãy chọn mức nhỏ hơn.", "Not enough space for the saved ${page / 1024} GB. Choose a smaller size.")
            else t("Game lớn ít bị đóng hơn nhưng sẽ ghi thêm vào bộ nhớ máy.", "Helps large games stay open but writes more to storage."), sizes, page)
        if (page == -1) return
        val guard = Store.memory(a, Store.GUARD)
        row(Store.GUARD, t("Bảo vệ bộ nhớ máy", "Storage protection"),
            if (guard == 120) t("Cho phép RAM ảo ghi tới 120 GB mỗi giờ có thể làm bộ nhớ máy mau mòn hơn.", "Allowing virtual RAM to write up to 120 GB per hour can wear out storage faster.")
            else t("Giới hạn ghi mỗi giờ giúp giảm hao mòn, nhưng RAM ảo có thể ngừng nhận dữ liệu.", "An hourly write limit reduces wear but can pause new writes to virtual RAM."),
            listOf(16, 32, 64, 120), guard, listOf(t("Cao · 16 GB", "High · 16 GB"), t("Cân bằng · 32 GB", "Balanced · 32 GB"),
                t("Thấp · 64 GB", "Low · 64 GB"), t("Rất thấp · 120 GB", "Very low · 120 GB")))
        val used = Store.writtenGB(a)?.let { String.format(java.util.Locale.getDefault(), "%.2f", it) } ?: "—"
        val amount = "$used / $guard GB"
        list.addView(words(t("Đã ghi $amount trong giờ qua", "Written in the last hour · $amount"), 13f, Look.TEXT, true))
        row(Store.MBPS, t("Tốc độ RAM ảo", "Virtual RAM speed"),
            t("Ghi và đọc trước nhanh hơn có thể làm chậm tác vụ khác. Game luôn đọc ngay khi cần.",
                "Faster writes and prefetch can slow other tasks. On-demand reads are never throttled."),
            listOf(0, 100, 250, 500, -1), Store.memory(a, Store.MBPS),
            listOf(t("Tự động", "Auto"), t("Nhẹ · 100 MB/s", "Light · 100 MB/s"), t("Vừa · 250 MB/s", "Medium · 250 MB/s"),
                t("Nhanh · 500 MB/s", "Fast · 500 MB/s"), t("Tối đa", "Max")))
        row(Store.CACHE, t("Đệm RAM ảo", "Virtual RAM cache"),
            t("Nạp lại nhanh hơn nhưng dùng một phần RAM thật.", "Reloads data faster but uses some physical RAM."),
            listOf(0, 256, 512, 1024), Store.memory(a, Store.CACHE))
    }
    private fun speed() {
        HardwareSettings.show(a, list)
        val prefs = Store.prefs(a)
        line(t("Mức chạy", "Performance"), if (Store.fast(a)) t("Nhanh hơn, máy ấm hơn và tốn pin hơn. Không đổi hình.", "Faster, warmer, uses more battery. Same image.") else t("Cân bằng giữa tốc độ, nhiệt và pin.", "Balances speed, heat and battery."),
            choice(listOf(t("Cân bằng", "Balanced"), t("Hiệu năng cao", "High")), if (Store.fast(a)) 1 else 0) { i -> controls.fast(i == 1); again() })
        line("Vigil Metric", t("Gọn chỉ hiện FPS. Tắt để ngừng ghi CSV.", "Compact shows FPS only. Off stops CSV logging."), null)
        list.pills(Store.metricLabels(), Store.metricMode(a)) { i -> prefs.edit().putInt("metric", i).apply(); again() }
    }
    // ---- Vigil Engine: cùng tên, cùng cách bày với bảng trong Vigil: mỗi công nghệ một khối gập, dòng đầu ghi mức đang chọn ----
    private fun block(key: String, title: String, now: String?, build: LinearLayout.() -> Unit) {
        val prefs = Store.prefs(a); var open = now != null && prefs.getBoolean("mo.$key", true)
        val body = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL; background = Look.round(0x14FFFFFF, dp(16).toFloat(), 0x1FFFFFFF, 1); setPadding(dp(14), dp(10), dp(14), dp(14)); build(); visibility = if (open) android.view.View.VISIBLE else android.view.View.GONE }
        val arrow = words("›", 20f, Look.DIM).apply { gravity = Gravity.CENTER; rotation = if (open) 90f else 0f }
        list.addView(LinearLayout(a).apply { gravity = Gravity.CENTER_VERTICAL; minimumHeight = dp(52); setPadding(dp(4), dp(4), dp(4), dp(4)); alpha = if (now == null) .45f else 1f
            addView(words(title, 16.5f, Look.TEXT, true), LinearLayout.LayoutParams(0, -2, 1f))
            addView(words(now ?: t("Đang phát triển", "In development"), 12.5f, Look.DIM, true).apply { setPadding(dp(8), 0, dp(8), 0) })
            if (now != null) { addView(arrow, LinearLayout.LayoutParams(dp(22), dp(22))); background = Look.press(dp(10).toFloat()); setOnClickListener { open = !open; prefs.edit().putBoolean("mo.$key", open).apply(); body.visibility = if (open) android.view.View.VISIBLE else android.view.View.GONE; arrow.animate().rotation(if (open) 90f else 0f).setDuration(160).start() } }
        })
        if (now != null) list.addView(body)
    }
    private fun LinearLayout.pills(names: List<String>, now: Int, slots: Int = names.size, pick: (Int) -> Unit) = addView(LinearLayout(a).apply {
        weightSum = slots.toFloat() // hàng cuối thiếu ô vẫn giữ bề rộng như hàng trên
        names.forEachIndexed { i, s -> addView(words(s, 14f, if (i == now) Look.INK else Look.TEXT, true).apply { gravity = Gravity.CENTER; minHeight = dp(42); setPadding(dp(2), dp(4), dp(2), dp(4)); background = Look.press(dp(10).toFloat(), Look.round(if (i == now) Look.TEAL else 0x1FFFFFFF, dp(10).toFloat())); isSelected = i == now; setOnClickListener { if (i != now) pick(i) } }, LinearLayout.LayoutParams(0, -2, 1f).apply { if (i > 0) marginStart = dp(6) }) }
    }, LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(8) })
    private fun vigil() {
        val mode = Store.optics(a)
        val percent = Store.ratio(a)
        val names = listOf(t("Tắt", "Off"), t("Tự động", "Auto"), t("Chỉ giảm độ phân giải", "Lower resolution only"),
            t("Siêu nhẹ", "Ultra light"), t("Cân bằng", "Balanced"), t("Cao cấp", "High quality"))
        val notes = listOf(
            t("Giữ nguyên độ phân giải dù đã chọn tỉ lệ thấp hơn.", "Keep the original resolution even if a lower ratio is saved."),
            t("Giữ ở 100% vì chưa đo được thời gian GPU đủ chính xác.", "Stays at 100% until reliable GPU timings are available."),
            t("Game vẽ ít điểm ảnh hơn rồi kéo hình lên như bình thường.", "Render fewer pixels and stretch the picture normally."),
            t("Phóng ảnh nhanh, chi tiết nhỏ có thể hơi mềm.", "Scale up quickly with slightly softer details."),
            t("Giữ đường viền rõ hơn khi phóng ảnh.", "Keep edges clearer as the picture scales up."),
            t("Làm mượt cả đường chéo nhưng tốn thêm sức GPU.", "Smooth diagonal lines at a higher GPU cost."))
        val modes = listOf(0, 3, 4, 5, 2)
        block("optics", "Vigil Optics", names[mode]) {
            addView(words(notes[mode], 12.5f, Look.DIM))
            // Cuộn riêng từng hàng để tên dài vẫn đọc được trên màn hình hẹp.
            fun row(labels: List<String>, selected: Int, pick: (Int) -> Unit) {
                val strip = android.widget.HorizontalScrollView(a).apply { isHorizontalScrollBarEnabled = false }
                val buttons = LinearLayout(a)
                strip.addView(buttons)
                labels.forEachIndexed { i, label ->
                    val active = i == selected
                    val button = words(label, 14f, if (active) Look.INK else Look.TEXT, true).apply {
                        gravity = Gravity.CENTER
                        minHeight = dp(44)
                        minimumWidth = dp(52)
                        setPadding(dp(12), 0, dp(12), 0)
                        background = Look.press(dp(10).toFloat(), Look.round(if (active) Look.TEAL else 0x1FFFFFFF, dp(10).toFloat()))
                        isSelected = active
                        setOnClickListener { if (!active) pick(i) }
                    }
                    buttons.addView(button, LinearLayout.LayoutParams(-2, -2).apply { if (i > 0) marginStart = dp(6) })
                    if (active) strip.post { strip.scrollTo(maxOf(0, button.right - strip.width), 0) }
                }
                addView(strip, LinearLayout.LayoutParams(-1, -2).apply { topMargin = dp(8) })
            }
            row(modes.map { names[it] }, modes.indexOf(mode)) { Store.setOptics(a, modes[it], percent); apply(); again() }
            addView(words(t("Tỉ lệ dựng so với màn hình", "Render size relative to display"), 12.5f, Look.DIM).apply { setPadding(0, dp(12), 0, 0) })
            row(Store.ratios.map { it.toString() + "%" }, Store.ratios.indexOf(percent)) {
                Store.setOptics(a, mode, Store.ratios[it]); apply(); again()
            }
            val hint = if (mode >= 2 && percent == 100) t("Ở 100% ảnh không cần phóng. ", "No scaling at 100%. ") else ""
            addView(words(hint + t("Áp dụng cho cả ảnh, kể cả chữ, từ lần mở game hoặc màn hình nền sau.",
                "Applies to the full frame, including text, next time you open the game or desktop."), 12.5f, Look.DIM).apply { setPadding(0, dp(10), 0, 0) })
        }
        val net = Store.sharpness(a); val nets = listOf(t("Tắt", "Off"), t("Nhẹ", "Lite"), t("Vừa", "Medium"), t("Mạnh", "Ultra"))
        block("rcas", "Vigil RCAS", nets[net]) {
            addView(words(t("Làm nét viền và chi tiết của hình, không tạo viền trắng. Đổi được ngay khi đang chơi.", "Sharpens edges and detail without white halos. Can be changed while playing."), 12.5f, Look.DIM))
            pills(nets, net) { i -> Store.setSharpness(a, i); apply(); again() }
        }
        val fluid = Store.fluid(a) / 2
        val motion = listOf(t("Tắt", "Off"), "2×")
        block("fluid", "Vigil FluidMotion", motion[fluid]) {
            addView(words(t("Chèn khung hình để chuyển động trông mượt hơn. Điều khiển không nhanh hơn, có thể trễ thêm chút. Tốn thêm GPU.",
                "Adds frames for smoother motion. Controls do not respond faster and may feel slightly delayed. Uses more GPU power."), 12.5f, Look.DIM))
            pills(motion, fluid) { i -> Store.setFluid(a, 2 * i); apply(); again() }
            val label = t("Dò chuyển động nhanh", "Fast motion search")
            addView(flip(Store.flow(a), label) { _, on -> Store.setFlow(a, on); apply() }.apply {
                text = label
                setTextColor(Look.TEXT)
                minHeight = dp(48)
            })
        }
        block("lumina", "Vigil Lumina", null) {}
        val level = Store.compression(a); val levels = listOf(t("Tắt", "Off"), t("Chất lượng", "Quality"), t("Vừa", "Medium"), t("Hiệu năng", "Performance"))
        block("nen", t("Nén ảnh", "Texture compression"), levels[level]) {
            addView(words(listOf(
                t("Giữ nguyên ảnh của game, tốn RAM nhất.", "Original textures, uses the most RAM."),
                t("Bớt nhiều RAM, gần như không thấy khác.", "Saves a lot of RAM, almost no visible change."),
                t("Nén mạnh hơn. Bề mặt gồ ghề có thể bớt nổi.", "Stronger compression. Bumpy surfaces may look flatter."),
                t("Nén mạnh nhất, ít RAM nhất. Ảnh lớn mờ đi thấy được.", "Strongest compression, lowest RAM use. Large textures look visibly softer."))[level] + t(" Có tác dụng từ lần mở game sau.", " Applies next time a game starts."), 12.5f, Look.DIM))
            pills(levels, level) { i -> Store.setCompression(a, i); apply(); again() }
        }
    }
    private fun image() {
        val prefs = Store.prefs(a)
        val sizes = Store.SIZES; val now = sizes.indexOf(Store.base(a))
        line(t("Độ phân giải game", "Game resolution"), t("Cao hơn thì nét hơn nhưng nặng hơn. Đang dùng ${Store.screen(a).replace("x", " × ")}. Có tác dụng từ lần mở game sau.", "Higher is sharper but slower. Now ${Store.screen(a).replace("x", " × ")}. Applies next time a game starts."), words("", 12f, Look.DIM))
        sizes.chunked(5).forEachIndexed { r, row -> list.pills(row.map { it.substringAfter('x') + "p" }, now - r * 5, 5) { i -> prefs.edit().putString("screen", row[i]).apply(); again() } }
        val frame = Store.frame(a)
        val shapes = listOf(t("Đầy màn hình", "Full screen"), t("Kéo giãn", "Stretch"), t("Giữ 16:9", "Keep 16:9"))
        val help = when (frame) {
            1 -> t("Kéo hình kín màn hình, có thể làm hình bị bè.", "Fills the screen, which can make objects look wider.")
            2 -> t("Giữ khung 16:9, chừa viền đen khi cần.", "Keeps a 16:9 frame with black bars when needed.")
            else -> t("Game dùng tỉ lệ màn hình. Nếu khác tỉ lệ, hình có viền đen để không bị méo.", "Uses the screen shape. Games with a different shape get black bars to avoid distortion.")
        }
        line(t("Khung hình", "Picture shape"), help,
            choice(shapes, frame) { i -> prefs.edit().putInt("frame", i).apply(); again() })
    }
}

/** Cả hai màn hình phải cập nhật môi trường cho chương trình mở sau đó. */
internal class EngineControls(private val a: android.content.Context, val opts: List<Engine.Opt>) {
    private fun normal(o: Engine.Opt) = o.def || o.fast && Store.fast(a)
    fun checked(o: Engine.Opt) = Store.optChoice(a, o.name) ?: normal(o)
    fun publish(o: Engine.Opt? = null, on: Boolean = false) {
        val s = Store.optString(a)
        try {
            android.system.Os.setenv("VIGIL_OPT", if (s.isEmpty()) "ban.chung=1" else "$s;ban.chung=1", true)
        } catch (e: android.system.ErrnoException) { android.util.Log.w("Vigil", "opt", e) }
        if (o != null && o.live) Engine.optSet(o.name, on)
    }
    fun set(o: Engine.Opt, on: Boolean) {
        Store.setOpt(a, o.name, on.takeUnless { it == normal(o) })
        publish(o, on)
    }
    fun fast(on: Boolean) {
        Store.setFast(a, on)
        for (o in opts) if (o.fast) {
            Store.setOpt(a, o.name, null)
            publish(o, normal(o))
        }
        publish()
    }
    fun reset() {
        HardwareSettings.reset(a)
        Store.setMemory(a, null)
        Store.setOptics(a, 0, 100)
        Store.setSharpness(a, 0)
        Store.setFluid(a, 0)
        Store.setFlow(a, false)
        Store.setCompression(a, 0)
        Store.setOpt(a, "hinh.net", null)
        Store.setFast(a, false)
        for (o in opts) Store.setOpt(a, o.name, null)
        for (o in opts) if (o.name != "ban.chung") publish(o, o.def)
    }
}
