package com.vigil.engine.ui.kit

import org.junit.Assert.assertEquals
import org.junit.Test

class KitMathTest {
    @Test fun continuousAndStepped() {
        assertEquals(.123f, quantize(.123f, 0), 0f)
        assertEquals(.25f, quantize(.13f, 4), 0f)
        assertEquals(.5f, quantize(.375f, 4), 0f)
        assertEquals(1f, quantize(2f, 12), 0f)
        assertEquals(0f, quantize(-1f, 7), 0f)
        assertEquals(0f, fraction(Float.NaN), 0f)
        assertEquals(1f, quantize(.5f, 1), 0f)
    }
    @Test fun dragKeepsOffsetAndClamps() {
        assertEquals(.3f, dragPosition(45f, 45f, .3f, 16f), 0f)
        assertEquals(.55f, dragPosition(49f, 45f, .3f, 16f), .0001f)
        assertEquals(0f, dragPosition(0f, 45f, .3f, 16f), 0f)
        assertEquals(1f, dragPosition(60f, 45f, .3f, 16f), 0f)
        assertEquals(.3f, dragPosition(60f, 45f, .3f, 0f), 0f)
    }
    @Test fun flipAndClamp() {
        assertEquals(80, menuTop(40, 80, 110, 360))
        assertEquals(180, menuTop(300, 340, 120, 360))
        assertEquals(0, menuTop(70, 110, 500, 360))
        assertEquals(624, menuLeft(780, 176, 800))
        assertEquals(424, menuLeft(600, 176, 800, 176))
        assertEquals(296, menuLeft(120, 176, 800, 176))
    }
    @Test fun alignSelectedCenter() {
        assertEquals(76, menuTop(160, 200, 208, 360, 104))
        assertEquals(0, menuTop(0, 40, 208, 360, 184))
        assertEquals(152, menuTop(320, 360, 208, 360, 24))
    }
    @Test fun alignNearEdgesWithScrolling() {
        for (mid in 20..340 step 5) for (index in 0..17) {
            val center = 24 + 40 * index
            val content = 728
            val h = menuHeight(mid, center, content, 360)
            val top = menuTop(mid - 20, mid + 20, h, 360, center)
            val scroll = (center - mid + top).coerceIn(0, content - h)
            assertEquals(mid, top + center - scroll)
            assertEquals(true, top >= 0 && h >= 40 && top + h <= 360)
        }
    }
    @Test fun skipSeparatorsAndLockedChoices() {
        val items = booleanArrayOf(false, true, false, true, false)
        assertEquals(1, nextChoice(-1, 1, items))
        assertEquals(3, nextChoice(1, -1, items))
        assertEquals(1, nextChoice(3, 1, items))
        assertEquals(-1, nextChoice(-1, 1, BooleanArray(3)))
        assertEquals(-1, nextChoice(-1, 1, BooleanArray(0)))
    }
}
