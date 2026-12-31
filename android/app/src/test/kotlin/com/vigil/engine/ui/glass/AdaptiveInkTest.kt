package com.vigil.engine.ui.glass

import com.vigil.engine.ui.theme.Ui
import org.junit.Assert.*
import org.junit.Test

class AdaptiveInkTest {
    private fun check(samples: IntArray, ink: AdaptiveInk) {
        for (pixel in samples) {
            val background = Contrast.luminance(Contrast.over(pixel, ink.overlay))
            for (color in listOf(ink.foreground, ink.readable(0x2ac43f), ink.readable(0x0a7aff),
                ink.readable(0xfdbb2c), ink.readable(0x5f6066))) {
                assertTrue(Contrast.ratio(Contrast.luminance(color), background) >= 4.5)
            }
        }
    }

    @Test fun oppositeEndsOfTheSameBarCanUseOppositeInk() {
        val dark = intArrayOf(0x142338, 0x101222, 0x352f5c)
        val bright = intArrayOf(0xeeeeee, 0xfffbfa, 0xbde4fa)
        val left = AdaptiveInk.choose(dark, 12)
        val right = AdaptiveInk.choose(bright, 12)
        assertEquals(Ui.WHITE, left.foreground)
        assertEquals(Ui.BLACK, right.foreground)
        assertEquals(12, left.overlay ushr 24)
        assertEquals(12, right.overlay ushr 24)
        check(dark, left)
        check(bright, right)
    }

    @Test fun indicatorPassesAcrossTheEntireGreyScaleAndColoredBackgrounds() {
        for (n in 0..255) for (color in intArrayOf(n * 0x010101, n shl 8, 0xff00ff or (n shl 8))) {
            val ink = Contrast.foreground(color)
            assertTrue(Contrast.ratio(Contrast.luminance(ink), Contrast.luminance(color)) >= 4.5)
        }
    }

    @Test fun mixedAndTintedSurfacesProtectEachSample() {
        for (tint in listOf(0xf4f5f8, 0x25262b)) for (alpha in 0..255 step 5) {
            val samples = intArrayOf(0, 0xffffff, 0xff0000, 0x00ff00, 0x0000ff, 0x777777)
            for (i in samples.indices) samples[i] = Contrast.mix(samples[i], tint, alpha)
            check(samples, AdaptiveInk.choose(samples))
            check(samples, AdaptiveInk.choose(samples, target = 5.5))
        }
    }
}
