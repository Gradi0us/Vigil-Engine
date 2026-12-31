package com.vigil.engine.ui.glass

import com.vigil.engine.ui.theme.Palette
import com.vigil.engine.ui.theme.Ui
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class GlassTest {
    // Dùng đúng hai bảng màu mà không tạo Context hoặc sao chép mã màu giao diện.
    private fun palette(name: String): Palette {
        val factory = Ui::class.java.getDeclaredMethod(name, Int::class.javaPrimitiveType)
        factory.isAccessible = true
        return factory.invoke(Ui, 0) as Palette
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
