package com.vigil.engine

import android.app.Activity
import android.app.AlertDialog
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
    enum class Page(val vi: String, val en: String) { SPEED("Hiệu năng", "Performance"), IMAGE("Hình ảnh", "Graphics"), MEMORY("Bộ nhớ", "Memory"), COMPAT("Tương thích", "Compatibility") }
    private class Item(val page: Page, val opts: List<String>, val vi: String, val en: String, val noteVi: String, val noteEn: String)
    private val items = listOf(
        Item(Page.SPEED, listOf("nhip.deu"), "Giãn đều khung hình", "Even frame pacing", "Chuyển động đều tay hơn. Tắt thì bấm nút nhạy hơn một chút.", "Smoother motion. Turning it off makes controls slightly quicker."),
        Item(Page.SPEED, listOf("nhip.dem"), "Thêm một khung đệm", "One extra buffered frame", "Thường được nhiều FPS hơn, đổi lại bấm nút trễ thêm một khung.", "Usually more FPS, at the cost of one frame of input delay."),
        Item(Page.MEMORY, listOf("mem.odia"), "Đưa phần ít dùng xuống ổ đĩa", "Move idle memory to storage", "Game lớn khó bị Android đóng hơn. Ghi thêm vào bộ nhớ máy khi chơi.", "Android is less likely to close big games. Writes more to phone storage while playing."),
        Item(Page.MEMORY, listOf("mem.ngansach"), "Báo VRAM theo RAM thật", "Report VRAM from real RAM", "Game tự chọn mức vừa với máy. Có game sẽ tự hạ độ nét của ảnh.", "Games pick a level that fits the phone. Some may lower texture detail."),
        Item(Page.COMPAT, listOf("he.dichvu"), "Tự chạy dịch vụ nền", "Start background services", "Bật nếu phần mềm báo thiếu dịch vụ Windows. Tốn thêm RAM.", "Turn on if a program says a Windows service is missing. Uses more RAM."),
        Item(Page.COMPAT, listOf("he.driver"), "Nạp driver phần mềm", "Load software drivers", "Thử khi phần mềm báo không mở được driver. Driver chống gian lận vẫn không chạy.", "Try this if a program can't open its driver. Anti-cheat drivers still won't run."))
    private val opts = try { Engine.optList() } catch (_: UnsatisfiedLinkError) { emptyList() }
    private fun t(vi: String, en: String) = Look.t(vi, en)
    private fun dp(v: Int) = (v * a.resources.displayMetrics.density + .5f).toInt()
    private fun words(s: String, size: Float, color: Int = Look.TEXT, bold: Boolean = false) = TextView(a).apply { text = s; textSize = size; setTextColor(color); if (bold) typeface = Typeface.create("sans-serif-medium", Typeface.NORMAL) }
    private fun normal(o: Engine.Opt) = o.def || o.fast && Store.fast(a)

    /** Chương trình mở từ màn hình nền thừa hưởng môi trường của tiến trình này; công tắc đổi được lúc chạy thì đổi luôn ở đây. */
    private fun apply(o: Engine.Opt? = null, on: Boolean = false) {
        val s = Store.optString(a)
        try { android.system.Os.setenv("VIGIL_OPT", if (s.isEmpty()) "ban.chung=1" else "$s;ban.chung=1", true) } catch (e: android.system.ErrnoException) { android.util.Log.w("Vigil", "opt", e) }
        if (o != null && o.live) Engine.optSet(o.name, on)
    }
    private fun line(title: String, note: String, right: View?, tag: String = "", warn: Boolean = false): LinearLayout {
        val left = LinearLayout(a).apply { orientation = LinearLayout.VERTICAL }
        left.addView(LinearLayout(a).apply { gravity = Gravity.CENTER_VERTICAL
            addView(words(title, 15f), LinearLayout.LayoutParams(-2, -2, 0f))
            if (tag.isNotEmpty()) addView(words(tag, 11f, if (warn) Look.RED else Look.DIM).apply { background = Look.round(0x1AFFFFFF, dp(6).toFloat()); setPadding(dp(6), dp(1), dp(6), dp(2)) }, LinearLayout.LayoutParams(-2, -2).apply { leftMargin = dp(8) }) })
        if (note.isNotEmpty()) left.addView(words(note, 12.5f, Look.DIM).apply { setPadding(0, dp(2), dp(12), 0); setLineSpacing(0f, 1.15f) })
        val row = LinearLayout(a).apply { gravity = Gravity.CENTER_VERTICAL; setPadding(0, dp(10), 0, dp(10)); addView(left, LinearLayout.LayoutParams(0, -2, 1f)); if (right != null) addView(right) }
        list.addView(row); return row
    }
    private fun choice(names: List<String>, now: Int, pick: (Int) -> Unit) = LinearLayout(a).apply {
        background = Look.round(0x14FFFFFF, dp(12).toFloat()); setPadding(dp(3), dp(3), dp(3), dp(3))
        names.forEachIndexed { i, s -> addView(words(s, 13.5f, if (i == now) Look.INK else Look.TEXT, i == now).apply { gravity = Gravity.CENTER; setPadding(dp(14), 0, dp(14), 0); minHeight = dp(40); background = Look.press(dp(9).toFloat(), if (i == now) Look.round(Look.TEAL, dp(9).toFloat()) else null); isSelected = i == now; setOnClickListener { if (i != now) pick(i) } }) }
    }
    @Suppress("DEPRECATION") private fun flip(on: Boolean, name: String, act: (Switch, Boolean) -> Unit) = Switch(a).apply { isChecked = on; contentDescription = name; setOnCheckedChangeListener { v, x -> if (v.isPressed || v.isAccessibilityFocused) act(this, x) } }
    private fun reset() { Store.setFast(a, false); for (o in opts) Store.setOpt(a, o.name, null); for (o in opts) if (o.name != "ban.chung") apply(o, o.def); again() }

    fun show(p: Page) {
        if (opts.isEmpty()) { line(t("Không nạp được engine", "The engine could not be loaded"), t("Cài lại app rồi thử lại.", "Reinstall the app and try again."), null); return }
        if (p == Page.SPEED) speed()
        if (p == Page.IMAGE) image()
        for (it in items) if (it.page == p) {
            val set = opts.filter { o -> o.name in it.opts }; if (set.isEmpty()) continue
            val title = t(it.vi, it.en)
            line(title, t(it.noteVi, it.noteEn), flip(set.all { o -> Store.optChoice(a, o.name) ?: normal(o) }, title) { _, x ->
                for (o in set) { Store.setOpt(a, o.name, if (x == normal(o)) null else x); apply(o, x) }
            })
        }
        if (p == Page.SPEED && (Store.fast(a) || opts.any { Store.optChoice(a, it.name) != null })) line(t("Về mặc định", "Reset to default"), t("Cho mọi thiết lập của engine.", "For every engine setting."),
            words(t("Đặt lại", "Reset"), 13.5f, Look.TEXT, true).apply { gravity = Gravity.CENTER; minHeight = dp(40); setPadding(dp(16), 0, dp(16), 0); background = Look.press(dp(12).toFloat(), Look.round(0x24FFFFFF, dp(12).toFloat())); setOnClickListener { reset() } })
        list.addView(words(t("Thay đổi có tác dụng với chương trình mở sau đó.", "Changes apply to programs opened afterwards."), 12.5f, Look.DIM).apply { setPadding(0, dp(10), 0, 0) })
    }
    private fun speed() {
        val prefs = Store.prefs(a)
        line(t("Mức chạy", "Performance"), if (Store.fast(a)) t("Nhanh hơn, máy ấm hơn và tốn pin hơn. Không đổi hình.", "Faster, warmer, uses more battery. Same image.") else t("Cân bằng giữa tốc độ, nhiệt và pin.", "Balances speed, heat and battery."),
            choice(listOf(t("Cân bằng", "Balanced"), t("Hiệu năng cao", "High")), if (Store.fast(a)) 1 else 0) { i -> Store.setFast(a, i == 1); for (o in opts) if (o.fast) { Store.setOpt(a, o.name, null); apply(o, normal(o)) }; apply(); again() })
        line(t("Hiện FPS", "Show FPS"), t("Số khung hình ở cạnh trên khi chơi.", "Frame rate at the top while playing."), flip(prefs.getBoolean("fps", true), "FPS") { _, x -> prefs.edit().putBoolean("fps", x).apply() })
    }
    private fun image() {
        val title = t("Mức nén ảnh", "Texture compression")
        val current = Store.compression(a)
        line(title, t("Áp dụng từ lần mở game sau trên máy không đọc được ảnh nén của PC.", "Applies next time you open a game on devices without PC texture support."), null)
        val levels = listOf(
            t("Tắt", "Off") to t("Giữ nguyên chất lượng, dùng nhiều RAM nhất.", "Original quality, highest RAM use."),
            t("Nhẹ", "Light") to t("Bớt RAM cho ảnh màu, giữ được nhiều chi tiết.", "Saves RAM on color textures and keeps fine detail."),
            t("Vừa", "Medium") to t("Tiết kiệm thêm RAM, bề mặt có thể bớt nổi.", "Saves more RAM. Surface detail may look flatter."),
            t("Mạnh", "Strong") to t("Dùng ít RAM nhất, ảnh lớn có thể mờ hơn.", "Lowest RAM use. Large textures may look softer."))
        levels.forEachIndexed { i, (name, note) ->
            val mark = android.widget.RadioButton(a).apply { isChecked = i == current; isClickable = false; isFocusable = false }
            line(name, note, mark).apply {
                isSelected = i == current
                setOnClickListener {
                    if (i == current) return@setOnClickListener
                    fun save() { Store.setCompression(a, i); this@EnginePanel.apply(); again() }
                    if (current == 0 && i > 0) AlertDialog.Builder(a, android.R.style.Theme_DeviceDefault_Dialog_Alert)
                        .setTitle("$title – $name").setMessage(t("Nén ảnh có thể làm giảm chất lượng hình ảnh. ", "Compression may lower image quality. ") + note)
                        .setPositiveButton(t("Bật", "Turn on")) { _, _ -> save() }
                        .setNegativeButton(t("Huỷ", "Cancel"), null).show()
                    else save()
                }
            }
        }
        val sizes = listOf("1280x720", "1600x900", "1920x1080")
        line(t("Độ phân giải game", "Game resolution"), t("Cho game mở toàn màn hình. Cao hơn thì nét hơn nhưng nặng hơn.", "For full-screen games. Higher is sharper but slower."), choice(listOf("720p", "900p", "1080p"), sizes.indexOf(Store.screen(a))) { i -> Store.prefs(a).edit().putString("screen", sizes[i]).apply(); again() })
    }
}
