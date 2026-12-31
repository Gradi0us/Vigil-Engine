package com.vigil.engine.ui.glass

import com.vigil.engine.ui.theme.Palette
import com.vigil.engine.ui.theme.Ui
import com.vigil.engine.ui.theme.Accent
import com.vigil.engine.ui.kit.SidebarColors
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class GlassTest {
    // Dùng đúng hai bảng màu mà không tạo Context hoặc sao chép mã màu giao diện.
    private fun palette(name: String, accent: Int = 0): Palette {
        val factory = Ui::class.java.getDeclaredMethod(name, Int::class.javaPrimitiveType)
        factory.isAccessible = true
        return factory.invoke(Ui, accent) as Palette
    }

    @Test fun contrastForBothPalettes() {
        val pixels = intArrayOf(0, 0xffffff, 0x808080, 0xff0000, 0x00ff00, 0x0000ff,
            0xffff00, 0xff00ff, 0x00ffff)
        for (name in arrayOf("night", "day")) {
            val colors = palette(name)
            val text = Contrast.luminance(colors.text)
            for (color in pixels) {
                val base = intArrayOf(color)
                val alpha = Contrast.alpha(colors.text, colors.glass, 20, base)
                val result = Contrast.mix(color, colors.glass, alpha)
                assertTrue(alpha in 20..255)
                assertTrue(Contrast.ratio(text, Contrast.luminance(result)) >= 4.5)
                val requested = Contrast.mix(color, colors.glass, 20)
                if (Contrast.ratio(text, Contrast.luminance(requested)) < 4.5) assertTrue(alpha > 20)
                else assertEquals(20, alpha)
                assertEquals(255, Contrast.alpha(colors.text, colors.glass, 255, base))
            }
            val alpha = Contrast.alpha(colors.text, colors.glass, 10, pixels)
            val mean = pixels.map { Contrast.luminance(Contrast.mix(it, colors.glass, alpha)) }.average()
            assertTrue(Contrast.ratio(text, mean) >= 4.5)
        }
    }

    @Test fun saturatedSamplesKeepNeutralAndClipChannels() {
        assertEquals(0x808080, Contrast.saturate(0x808080, 1.6f))
        assertEquals(0xff0000, Contrast.saturate(0xff0000, 1.6f))
        for (name in arrayOf("night", "day")) {
            val colors = palette(name)
            for (r in 0..255 step 17) for (g in 0..255 step 17) for (b in 0..255 step 17) {
                val color = Contrast.saturate((r shl 16) or (g shl 8) or b, 1.5f)
                val alpha = Contrast.alpha(colors.text, colors.glass, 0, intArrayOf(color))
                val bg = Contrast.mix(color, colors.glass, alpha)
                assertTrue(Contrast.ratio(Contrast.luminance(colors.text), Contrast.luminance(bg)) >= 4.5)
            }
        }
    }

    @Test fun defaultTintAndSliderEndpoints() {
        for (style in arrayOf(GlassStyle.DOCK, GlassStyle.MENU_BAR, GlassStyle.MENU, GlassStyle.PANEL,
            GlassStyle.SIDEBAR, GlassStyle.TOOLBAR, GlassStyle.KNOB)) {
            val floor = when (style) {
                GlassStyle.SIDEBAR -> GlassStyle.SIDEBAR_MIN
                GlassStyle.MENU -> GlassStyle.MENU_MIN
                else -> 0
            }
            assertEquals(floor, style.opacity(-1f))
            assertEquals(255, style.opacity(2f))
            var previous = -1
            for (i in 0..100) {
                val current = style.opacity(i / 100f)
                assertTrue(current >= previous)
                previous = current
            }
            if (style === GlassStyle.SIDEBAR) assertTrue(style.opacity(.62f) in 215..235)
            else if (style === GlassStyle.MENU) assertTrue(style.opacity(.62f) in 190..225)
            else assertTrue(style.opacity(.62f) < 100)
            if (!style.text) assertTrue(style.opacity(.62f) < 42)
        }
    }

    @Test fun lensAndBlurBudgets() {
        assertFalse(GlassStyle.DOCK.text)
        assertFalse(GlassStyle.KNOB.text)
        assertTrue(GlassStyle.DOCK.blur in 3f..4f)
        assertTrue(GlassStyle.SIDEBAR.blur in 28f..36f)
        assertTrue(GlassStyle.SIDEBAR.saturate in .6f..1f)
        assertTrue(GlassStyle.PANEL.blur in 8f..10f)
        assertTrue(GlassStyle.PANEL.text)
        // Menu nằm trên mọi nội dung: mờ mịn và ít màu hơn để chữ luôn rõ.
        assertTrue(GlassStyle.MENU.blur in 20f..28f)
        assertTrue(GlassStyle.MENU.saturate in 1f..1.2f)
        assertTrue(GlassStyle.MENU.text)
        for (style in arrayOf(GlassStyle.MENU, GlassStyle.PANEL, GlassStyle.DOCK)) {
            assertTrue(style.bend in 24f..40f)
            assertTrue(style.rim in 16f..22f)
            if (style !== GlassStyle.MENU) {
                assertTrue(style.saturate in 1.5f..1.8f)
                assertTrue(style.scale >= .5f)
            }
        }
        for (style in arrayOf(GlassStyle.MENU_BAR, GlassStyle.SIDEBAR)) {
            assertEquals(0f, style.rim, 0f)
            assertEquals(0f, style.shadow, 0f)
            assertTrue(style.text)
        }
    }

    @Test fun sidebarContrastAtWallpaperExtremesAndWhilePressed() {
        for (accent in Accent.entries) for (dark in listOf(true, false)) {
            val col = if (dark) palette("night", accent.dark) else palette("day", accent.light)
            val ink = SidebarColors(col)
            for (overlay in listOf(0, col.hover, (col.hover and 0xffffff) or ((col.hover ushr 25) shl 24))) {
                fun verify(fg: Int, bg: Int, minimum: Double) {
                    val ratio = Contrast.ratio(Contrast.luminance(Contrast.over(fg, overlay)),
                        Contrast.luminance(Contrast.over(bg, overlay)))
                    assertTrue("$accent dark=$dark ratio=$ratio minimum=$minimum", ratio >= minimum)
                }
                verify(col.onAccent, ink.selected, 4.5)
                verify(col.onAccent, ink.plate(col.accent), 3.0)
                for (wall in listOf(0, 0xffffff, 0x00ffff, 0xff00ff, 0xffff00, 0x808080)) {
                    for (amount in listOf(0f, .62f, 1f)) {
                        val base = Contrast.mix(wall, col.sidebar, GlassStyle.SIDEBAR.opacity(amount))
                        for (bg in listOf(base, Contrast.over(base, col.line))) {
                            verify(col.text, bg, 4.5)
                            verify(ink.icon, bg, 3.0)
                        }
                    }
                }
            }
        }
    }

    @Test fun absoluteBlackAndWhite() {
        assertEquals(21.0, Contrast.ratio(Contrast.luminance(0), Contrast.luminance(0xffffff)), .0001)
        assertEquals(1.0, Contrast.ratio(.2, .2), 0.0)
    }

    @Test fun downgradeOnlyAfterContinuousSlowFramesAndOnlyOnce() {
        val frames = SlowFrames()
        repeat(5) { frames.sample(11, 10) }
        frames.sample(10, 10)
        repeat(5) { frames.sample(11, 10) }
        assertFalse(frames.reduced)
        frames.pause()
        frames.sample(11, 10)
        assertFalse(frames.reduced)
        repeat(5) { frames.sample(11, 10) }
        assertTrue(frames.reduced)
        frames.pause()
        repeat(50) { frames.sample(12, 10) }
        assertTrue(frames.reduced)
        assertEquals(66, frames.slow)
    }
}
