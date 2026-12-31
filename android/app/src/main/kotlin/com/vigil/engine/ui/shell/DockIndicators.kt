package com.vigil.engine.ui.shell

import com.vigil.engine.ui.glass.Contrast
import com.vigil.engine.ui.glass.Backdrop
import com.vigil.engine.ui.glass.GlassPane
import com.vigil.engine.ui.glass.GlassSamples
import com.vigil.engine.ui.theme.Ui

/** Lưu màu theo vị trí để cuộn Dock không cần lấy lại mẫu. */
internal class DockIndicators(private val glass: GlassPane, paper: Backdrop) {
    private val colors = IntArray(160)
    var changed: () -> Unit = {}
    init {
        glass.samples = GlassSamples(paper, colors.size, 18) { samples ->
            val center = glass.height - Ui.dp(glass.context, 2.5f)
            val row = (center * samples.rows / glass.height).toInt().coerceIn(0, samples.rows - 1)
            for (i in colors.indices) {
                val pixel = samples.pixels[colors.size * row + i]
                colors[i] = Contrast.foreground(pixel)
            }
            changed()
        }
    }

    fun apply(cell: DockCell, x: Float) {
        if (glass.width <= 0) return
        val i = (x * colors.size / glass.width).toInt().coerceIn(colors.indices)
        cell.indicator(colors[i])
    }
}
