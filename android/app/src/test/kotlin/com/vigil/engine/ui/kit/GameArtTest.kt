package com.vigil.engine.ui.kit

import com.vigil.engine.ui.glass.Contrast
import org.junit.Assert.*
import org.junit.Test

class GameArtTest {
    @Test fun dockBadgesAndCoverCropUseTheSameFrameAtAnyResolution() {
        for (side in listOf(16, 32, 48, 128, 256)) {
            assertEquals(78f, GameArt.iconSpan(side, side, false), .001f)
        }
        assertEquals(100f, GameArt.iconSpan(128, 128, true), .001f)
        assertEquals(150f, GameArt.iconSpan(128, 192, true), .001f)
        assertEquals(150f, GameArt.iconSpan(192, 128, false), .001f)
    }

    @Test fun gameTileUsesAStablePaletteAndACompleteInitial() {
        assertEquals("?", GameArt.initial("   "))
        assertEquals("Đ", GameArt.initial("  đường đua"))
        assertEquals("🎲", GameArt.initial("🎲 Game"))
        assertEquals(GameArt.iconColors("Portal"), GameArt.iconColors("PORTAL"))
        val colors = ('A'..'Z').map { GameArt.iconColors(it.toString()) }.toSet()
        assertEquals(8, colors.size)
        for (pair in colors) {
            assertEquals(255, pair.sky ushr 24)
            assertEquals(255, pair.base ushr 24)
            assertTrue(Contrast.luminance(pair.sky) > Contrast.luminance(pair.base))
        }
    }

    @Test fun smallImagesStayWithinBothLimits() {
        assertTrue(GameArt.isBadge(95, 140))
        assertFalse(GameArt.isBadge(96, 140))
        assertTrue(GameArt.isBadge(256, 256))
        assertFalse(GameArt.isBadge(384, 576))
        for (size in listOf(64, 144, 224, 504)) for (side in 2..95) {
            val span = GameArt.span(side, side, size, .52f)
            assertTrue(span <= size * .52f)
            assertTrue(span <= 2 * side)
        }
        assertEquals(64f, GameArt.span(32, 32, 403, .52f), .001f)
        assertEquals(74f, GameArt.span(256, 256, 100, .74f), .001f)
    }

    @Test fun opaqueSquareFillsTheCover() {
        assertTrue(GameArt.isPicture(256, 256, true))
        assertFalse(GameArt.isPicture(256, 256, false))
        assertFalse(GameArt.isPicture(48, 48, true))
    }

    @Test fun readableStableCaption() {
        val colors = ('A'..'Z').map { GameArt.colors(it.toString()) }.toSet()
        assertEquals(8, colors.size)
        assertEquals(GameArt.colors("Portal"), GameArt.colors("PORTAL"))
        for (pair in colors) assertTrue(Contrast.ratio(1.0, Contrast.luminance(pair.base)) >= 4.5)
    }
}
