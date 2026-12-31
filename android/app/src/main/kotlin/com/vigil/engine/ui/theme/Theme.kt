package com.vigil.engine.ui.theme

import android.content.Context
import android.content.res.Configuration
import android.graphics.Typeface
import android.graphics.fonts.Font
import android.graphics.fonts.FontFamily
import android.provider.Settings
import android.widget.TextView
import com.vigil.engine.R
import com.vigil.engine.Store

/** Màu nhấn người dùng chọn được. Mặc định xanh dương. */
enum class Accent(val key: String, val vi: String, val en: String, val light: Int, val dark: Int) {
    BLUE("blue", "Xanh dương", "Blue", 0xFF0A7AFF.toInt(), 0xFF2B8CFF.toInt()),
    TEAL("teal", "Xanh ngọc", "Teal", 0xFF17917F.toInt(), 0xFF3DC2AE.toInt()),
    PURPLE("purple", "Tím", "Purple", 0xFF8E44C9.toInt(), 0xFFB06BEA.toInt()),
    PINK("pink", "Hồng", "Pink", 0xFFD93A7C.toInt(), 0xFFF2619B.toInt()),
    ORANGE("orange", "Cam", "Orange", 0xFFD9730B.toInt(), 0xFFF59331.toInt()),
    GREEN("green", "Xanh lá", "Green", 0xFF2E9444.toInt(), 0xFF4DBE63.toInt()),
    GRAPHITE("graphite", "Than chì", "Graphite", 0xFF6E7178.toInt(), 0xFF92959C.toInt()),
}

/** Màu theo vai trò. Thành phần chỉ dùng tên vai trò, không viết mã màu tại chỗ. */
class Palette(
    val dark: Boolean,
    val accent: Int,
    val onAccent: Int,
    val text: Int,          // chữ chính
    val text2: Int,         // chữ phụ, vẫn đạt 4,5:1 trên window và group
    val text3: Int,         // chữ mờ: chỉ cho nhãn không bắt buộc đọc
    val window: Int,        // nền nội dung cửa sổ
    val sidebar: Int,       // sắc phủ thanh bên
    val group: Int,         // nền nhóm hàng trong Cài đặt
    val line: Int,          // đường ngăn
    val fill: Int,          // nền nút, ô nhập, công tắc tắt
    val press: Int,         // lớp phủ khi bấm
    val hover: Int,         // lớp phủ khi rê chuột
    val select: Int,        // nền mục đang chọn khi cửa sổ không ở trước
    val glass: Int,         // sắc phủ kính; độ đục nhân theo Ui.glassAmount
    val edge: Int,          // viền mảnh quanh cửa sổ và kính
    val scrim: Int,         // lớp tối dưới hộp thoại
    val red: Int, val yellow: Int, val green: Int, // ba nút cửa sổ
    val danger: Int,
)

/** Cỡ và khoảng cách, đơn vị dp. */
object Dim {
    const val SETTINGS_WIDTH = 700
    const val SETTINGS_HEIGHT = 326
    const val SPACE = 4f
    const val GAP = 2 * SPACE
    const val GROUP_GAP = 4 * SPACE
    const val HAIRLINE = .5f
    const val FOCUS = 1f
    const val STROKE = 2f
    const val SIDE_ICON = 24f
    const val GLYPH = 20f
    const val PLATE_GLYPH = 18f
    const val LOGO = 32f
    const val SEARCH_ICON = 16f
    const val SEARCH_GAP = 6f
    const val CONTROL = 32f
    const val NAV = 30f
    const val CHECK_STROKE = 1.5f
    const val KNOB = 20f
    const val SLIDER_END = KNOB / 2 + SPACE
    const val MENU_BAR = 28f; const val MENU_BAR_HIT = 40f
    const val TITLE = 44f                 // thanh công cụ cửa sổ
    const val LIGHT = 13f; const val LIGHT_GAP = 8f   // ba nút cửa sổ
    const val SIDEBAR = 176f; const val SIDE_ROW = 36f
    const val ROW = 44f; const val ROW_PAD = 12f
    const val WINDOW_R = 16f; const val GROUP_R = 11f; const val CONTROL_R = 7f; const val MENU_R = 12f; const val DOCK_R = 22f
    const val DOCK_ICON = 46f; const val DOCK_CELL = 52f
    const val HIT = 40f
    const val SEARCH_START = GAP + SEARCH_ICON + SEARCH_GAP
    const val CARD_PAD = GAP - (LOGO - SIDE_ICON) / 2
    const val CONTROL_INSET = (HIT - CONTROL) / 2
    const val SIDE_INSET = (HIT - SIDE_ROW) / 2
    const val NAV_INSET = (HIT - NAV) / 2
    /** Góc đồng tâm: góc con = góc cha trừ khoảng đệm. */
    fun inner(parent: Float, pad: Float) = (parent - pad).coerceAtLeast(4f)
}

/** Cỡ chữ, đơn vị sp. */
object Type { const val TITLE = 20f; const val HEAD = 15f; const val BODY = 13f; const val NOTE = 11f; const val SECTION = 12f }

object Ui {
    const val ICON_SCALE = "ui.icon.scale"
    const val ICON_POSITIONS = "ui.icon.positions"
    const val WINDOWS = "ui.windows.v2"
    internal const val BLACK = 0xFF000000.toInt()
    internal const val WHITE = 0xFFFFFFFF.toInt()
    const val MODE = "ui.mode"            // auto | light | dark
    const val ACCENT = "ui.accent"        // Accent.key
    const val GLASS = "ui.glass"          // 0 trong suốt nhất .. 100 đục nhất
    const val CALM = "ui.calm"            // giảm chuyển động
    const val START = "ui.start"          // desktop | library
    const val DOCK_SIZE = "dock.size"     // phần trăm, 70..130
    const val DOCK_ZOOM = "dock.zoom"     // phần trăm phồng, 0..100
    const val DOCK_HIDE = "dock.hide"     // tự ẩn
    const val MINIMIZE = "ui.minimize"    // genie | scale

    private fun p(c: Context) = Store.prefs(c)
    fun iconScale(c: Context) = p(c).getFloat(ICON_SCALE, 1f).let {
        if (it.isFinite()) it.coerceIn(.75f, 1.5f) else 1f
    }
    fun mode(c: Context) = p(c).getString(MODE, "auto") ?: "auto"
    fun dark(c: Context) = when (mode(c)) {
        "light" -> false
        "dark" -> true
        else -> c.applicationContext.resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK == Configuration.UI_MODE_NIGHT_YES
    }
    fun accent(c: Context) = p(c).getString(ACCENT, null).let { k -> Accent.entries.firstOrNull { it.key == k } } ?: Accent.BLUE
    fun glassAmount(c: Context) = p(c).getInt(GLASS, 62).coerceIn(0, 100) / 100f
    fun calm(c: Context) = p(c).getBoolean(CALM, false) ||
        Settings.Global.getFloat(c.contentResolver, Settings.Global.ANIMATOR_DURATION_SCALE, 1f) == 0f
    fun startDesktop(c: Context) = p(c).getString(START, "desktop") != "library"
    fun dockSize(c: Context) = p(c).getInt(DOCK_SIZE, 100).coerceIn(70, 130) / 100f
    fun dockZoom(c: Context) = p(c).getInt(DOCK_ZOOM, 55).coerceIn(0, 100) / 100f
    fun dockHide(c: Context) = p(c).getBoolean(DOCK_HIDE, false)
    fun genie(c: Context) = p(c).getString(MINIMIZE, "genie") != "scale"

    @Volatile private var last: Pair<String, Palette>? = null
    fun colors(c: Context): Palette {
        val dark = dark(c); val accent = accent(c); val key = "$dark/${accent.key}"
        last?.let { if (it.first == key) return it.second }
        return (if (dark) night(accent.dark) else day(accent.light)).also { last = key to it }
    }
    private fun day(accent: Int) = Palette(false, accent, 0xFFFFFFFF.toInt(),
        text = 0xFF1D1D1F.toInt(), text2 = 0xFF5F6066.toInt(), text3 = 0xFF8A8B91.toInt(),
        window = 0xFFF6F6F7.toInt(), sidebar = 0xD9E9EAED.toInt(), group = 0xFFFFFFFF.toInt(),
        line = 0x17000000, fill = 0x14000000, press = 0x1F000000, hover = 0x0D000000, select = 0x1F000000,
        glass = 0xFFF4F5F8.toInt(), edge = 0x26000000, scrim = 0x33000000,
        red = 0xFFFF5D55.toInt(), yellow = 0xFFFDBB2C.toInt(), green = 0xFF2AC43F.toInt(), danger = 0xFFD22F27.toInt())
    private fun night(accent: Int) = Palette(true, accent, 0xFFFFFFFF.toInt(),
        text = 0xFFF2F2F4.toInt(), text2 = 0xFFB0B1B8.toInt(), text3 = 0xFF85868D.toInt(),
        window = 0xFF1E1F22.toInt(), sidebar = 0xD926272B.toInt(), group = 0xFF2A2B2F.toInt(),
        line = 0x1AFFFFFF, fill = 0x1FFFFFFF, press = 0x29FFFFFF, hover = 0x12FFFFFF, select = 0x29FFFFFF,
        glass = 0xFF25262B.toInt(), edge = 0x33FFFFFF, scrim = 0x66000000,
        red = 0xFFFF5D55.toInt(), yellow = 0xFFFDBB2C.toInt(), green = 0xFF2AC43F.toInt(), danger = 0xFFFF6A61.toInt())

    private val faces = java.util.concurrent.ConcurrentHashMap<Int, Typeface>()
    /** Phông giao diện (Inter, OFL). weight: 400 thường, 500 vừa, 600 đậm. */
    fun face(c: Context, weight: Int = 400): Typeface = faces.getOrPut(weight) {
        try {
            val font = Font.Builder(c.applicationContext.resources, R.font.vigil_ui)
                .setFontVariationSettings("'wght' $weight, 'opsz' 14").setWeight(weight).build()
            Typeface.CustomFallbackBuilder(FontFamily.Builder(font).build()).setSystemFallback("sans-serif").build()
        } catch (_: java.io.IOException) { null } ?: Typeface.create("sans-serif", if (weight >= 600) Typeface.BOLD else Typeface.NORMAL)
    }
    fun style(v: TextView, size: Float = Type.BODY, weight: Int = 400, color: Int = colors(v.context).text) = v.apply {
        // Dấu kép của Inter (Ấ, Ổ, Ễ) vượt ascent của dòng chữ.
        typeface = face(context, weight); textSize = size; setTextColor(color); includeFontPadding = true
        letterSpacing = if (size >= 18f) -.015f else -.005f
    }
    fun dp(c: Context, v: Number) = v.toFloat() * c.resources.displayMetrics.density
    fun px(c: Context, v: Number) = (dp(c, v) + .5f).toInt()
}
