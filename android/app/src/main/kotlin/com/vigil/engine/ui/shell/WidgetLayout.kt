package com.vigil.engine.ui.shell

import com.vigil.engine.ui.theme.Dim
import kotlin.math.roundToInt

internal enum class WidgetKind(val bit: Int) { CLOCK(1), MACHINE(2), GAME(4) }

/** Lưới dùng chung cho phép đo, bố trí và bài thử. */
internal data class WidgetLayout(
    val left: Int, val top: Int, val side: Int, val gap: Int, val visible: Int
) {
    val wide get() = side * 2 + gap
    fun shows(kind: WidgetKind) = visible and kind.bit != 0
    fun x(kind: WidgetKind) = left + if (kind == WidgetKind.MACHINE && shows(WidgetKind.CLOCK)) side + gap else 0
    fun y(kind: WidgetKind) = top + if (kind == WidgetKind.GAME && visible and SQUARES != 0) side + gap else 0
    fun width(kind: WidgetKind) = if (kind == WidgetKind.GAME) wide else side

    companion object {
        private const val SQUARES = 3
        const val ALL = 7
        const val PAD = Dim.MENU_BAR / 2
        const val SIDE = Dim.ROW * 2 + PAD * 2
        const val WIDE = SIDE * 2 + Dim.LIGHT_GAP

        fun fit(
            safe: SafeArea, density: Float, width: Int, height: Int, iconsLeft: Int,
            dockHeight: Int, mask: Int
        ): WidgetLayout {
            val gap = (Dim.LIGHT_GAP * density).roundToInt()
            val space = minOf(width - safe.windowRight, iconsLeft - gap) - safe.windowLeft
            val room = height - safe.dockBottom - dockHeight - gap - safe.windowTop
            val rows = if (mask and SQUARES != 0 && mask and WidgetKind.GAME.bit != 0) 2 else 1
            val columns = if ((mask and ALL) in 1..2) 1 else 2
            val side = minOf((SIDE * density).roundToInt(), (room - (rows - 1) * gap) / rows,
                (space - (columns - 1) * gap) / columns)
            // Né vùng biểu tượng khi khung quá hẹp để đọc số.
            val visible = if (side >= (Dim.ROW * 2 * density).roundToInt()) mask and ALL else 0
            return WidgetLayout(safe.windowLeft, safe.windowTop, side.coerceAtLeast(0), gap, visible)
        }
    }
}
