package com.vigil.engine.ui.shell

import com.vigil.engine.ui.glass.Contrast
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Palette
import kotlin.math.roundToInt

/** Thu gọn ba hàng nút trước khi đụng vùng chạm của thanh trượt. */
internal class ControlLayout(private val density: Float, available: Int, volume: Boolean) {
    private fun px(dp: Float) = (dp * density).roundToInt()
    val gap = px(Dim.GAP)
    val width = px(2 * (Dim.SIDEBAR + Dim.GROUP_GAP))
    val heading = px(Dim.HIT)
    val note = px(Dim.SIDE_ICON)
    val slider = px(Dim.HIT)
    private val fixed = heading + note + 3 * gap + slider * (if (volume) 2 else 1)
    val row = ((available - fixed) / 3).coerceIn(px(Dim.HIT), px(Dim.ROW + Dim.SPACE))
    val height = fixed + 3 * row
}

internal class ControlColors(p: Palette) {
    // Lớp phủ chung giữ chữ ngoài ô rõ cả khi người dùng kéo độ đục về 0.
    val veil = (p.glass and 0xffffff) or (200 shl 24)
    val tile = Contrast.mix(p.group, p.onAccent, if (p.dark) 16 else 0) or (228 shl 24)
    val detail = Contrast.mix(p.text2, p.text, 152) or (255 shl 24)
}

internal fun hudMode(enabled: Boolean, original: Int) = if (enabled) maxOf(1, original) else 0
internal fun padMode(enabled: Boolean, original: Int) = when {
    enabled -> 1
    original == 2 -> 2
    else -> 0
}
