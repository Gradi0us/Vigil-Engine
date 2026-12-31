package com.vigil.engine.ui.shell

import com.vigil.engine.ui.glass.Contrast
import com.vigil.engine.ui.theme.Dim
import com.vigil.engine.ui.theme.Palette
import com.vigil.engine.ui.theme.Ui
import kotlin.math.roundToInt
import org.junit.Assert.*
import org.junit.Test

class ControlCenterTest {
    @Test fun fitsLandscapeWithAndWithoutMediaControl() {
        for (d in listOf(1f, 1.5f, 2.625f, 3.5f, 4f)) {
            fun px(n: Float) = (n * d).roundToInt()
            for (bottom in listOf(16f, 32f)) {
                val available = px(360f) - px(Dim.MENU_BAR + Dim.SPACE) - px(bottom)
                for (volume in listOf(false, true)) {
                    val panel = ControlLayout(d, available, volume)
                    val rows = panel.row * 3 + panel.gap + panel.note
                    val levels = panel.gap + panel.slider * (if (volume) 2 else 1)
                    assertEquals(panel.height, panel.heading + rows + levels + panel.gap)
                    assertTrue(panel.height <= available)
                    assertTrue(panel.width + 2 * panel.gap <= px(800f))
                    assertTrue(panel.row >= px(Dim.HIT))
                    assertTrue(panel.slider >= px(Dim.HIT))
                }
            }
        }
    }

    @Test fun contrastIncludingPressedAndHover() {
        fun over(base: Int, tint: Int) = Contrast.mix(base, tint, tint ushr 24)
        for (name in listOf("day", "night")) {
            val method = Ui::class.java.getDeclaredMethod(name, Int::class.javaPrimitiveType)
            method.isAccessible = true
            val p = method.invoke(Ui, 0) as Palette
            val colors = ControlColors(p)
            // Phép ghép và độ chói tăng theo từng kênh, hai đầu đen/trắng chặn mọi nền.
            for (back in listOf(0, 0xffffff)) {
                val glass = over(back, colors.veil)
                val tile = over(glass, colors.tile)
                fun check(text: Int, bg: Int) {
                    val ratio = Contrast.ratio(Contrast.luminance(text), Contrast.luminance(bg))
                    assertTrue("$name $ratio", ratio >= 4.5)
                }
                check(p.text, glass)
                for (overlay in listOf(0, p.press, p.hover)) {
                    check(over(p.text, overlay), over(tile, overlay))
                    check(over(colors.detail, overlay), over(tile, overlay))
                }
            }
        }
    }

    @Test fun restoreHudAndGamepadModes() {
        assertEquals(listOf(1, 1, 2), (0..2).map { hudMode(true, it) })
        assertEquals(listOf(0, 0, 0), (0..2).map { hudMode(false, it) })
        assertEquals(listOf(1, 1, 1), (0..2).map { padMode(true, it) })
        assertEquals(listOf(0, 0, 2), (0..2).map { padMode(false, it) })
    }
}
