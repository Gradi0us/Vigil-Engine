package com.vigil.engine.ui.play

import com.vigil.engine.ui.theme.Dim
import kotlin.math.roundToInt

/** Kích thước theo pixel. Làm tròn từng hàng trước khi tính phần còn lại. */
internal class MenuLayout(width: Int, height: Int, private val density: Float) {
    private fun px(dp: Float) = (dp * density).roundToInt()
    val panelWidth = minOf(width, px(Dim.SETTINGS_WIDTH - Dim.GROUP_GAP * 2))
    val panelHeight = minOf(height, px(Dim.SETTINGS_HEIGHT.toFloat()))
    val hit = px(Dim.HIT)
    // Đầu, ba hàng, chân và năm khoảng cách. Ưu tiên giữ đủ chỗ cho hai dòng trong ô.
    val gap = ((panelHeight - 6 * hit - px(Dim.ROW_PAD)) / 5).coerceIn(0, px(Dim.GAP))
    val row = ((panelHeight - 5 * gap - hit - px(Dim.LOGO)) / 5).coerceIn(hit, px(Dim.ROW))
    val tiles = (panelHeight - 5 * gap - 5 * row).coerceAtLeast(0)
}

/** Phím mở menu có thể được nhả trong cửa sổ mới. */
internal class MenuBackKey {
    private var pressed: Int? = null

    fun down(code: Int) { pressed = code }
    fun up(code: Int, canceled: Boolean): Boolean {
        if (pressed != code) return false
        pressed = null
        return !canceled
    }
}

internal class MenuPage(count: Int, requested: Int, capacity: Int) {
    val last = (count - 1).coerceAtLeast(0) / capacity
    val index = requested.coerceIn(0, last)
    val items = index * capacity until minOf(count, (index + 1) * capacity)
}

internal data class TrayItem(val id: Int, val title: String)

internal fun trayItems(data: String, fallback: String): List<TrayItem> =
    data.lineSequence().mapNotNull { line ->
        val id = line.substringBefore('\t').toUIntOrNull() ?: return@mapNotNull null
        val title = line.substringAfter('\t', "").trim().take(64)
        TrayItem(id.toInt(), title.ifEmpty { "$fallback #$id" })
    }.toList()

internal fun gameTitle(title: String?, exe: String, fallback: String): String {
    val name = exe.substringAfterLast('/').substringAfterLast('\\')
    val base = if (name.endsWith(".exe", true)) name.dropLast(4) else name
    return title.orEmpty().trim().ifEmpty { base.replace('_', ' ').trim() }.ifEmpty { fallback }
}
