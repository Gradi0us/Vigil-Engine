package com.vigil.engine.ui.kit

import com.vigil.engine.ui.apps.settings.Section
import com.vigil.engine.ui.apps.settings.SettingsLayout
import com.vigil.engine.ui.theme.Dim
import java.io.File
import kotlin.math.roundToInt
import org.junit.Assert.assertTrue
import org.junit.Assert.assertEquals
import org.junit.Test

class KitMathTest {
    @Test fun sidebarAndCardShareColumns() {
        fun px(dp: Float) = (dp * 3.5f).roundToInt()
        val rowLeft = 2 * px(Dim.GAP)
        val cardLeft = px(Dim.GAP) + px(Dim.CARD_PAD)
        assertEquals(98, rowLeft + px(Dim.SIDE_ICON) / 2)
        assertEquals(98, cardLeft + px(Dim.LOGO) / 2)
        assertEquals(168, rowLeft + px(Dim.SIDE_ICON) + px(Dim.GAP))
        assertEquals(168, cardLeft + px(Dim.LOGO) + px(Dim.CARD_PAD))
        assertEquals(126, px(Dim.HIT) - 2 * px(Dim.SIDE_INSET))
        assertEquals(112, px(Dim.HIT) - 2 * px(Dim.CONTROL_INSET))
        assertEquals(105, px(Dim.HIT - 2 * Dim.NAV_INSET))
        assertEquals(21, px(Dim.SEARCH_START - Dim.GAP - Dim.SEARCH_ICON))
    }

    @Test fun settingsLabelsFitAtDefaultScale() {
        val file = generateSequence(File("").absoluteFile) { it.parentFile }
            .map { it.resolve("android/app/src/main/res/font/vigil_ui.ttf") }.first { it.isFile }
        // android.jar hides java.awt at compile time; the test JVM still has it.
        val fontClass = Class.forName("java.awt.Font")
        val contextClass = Class.forName("java.awt.font.FontRenderContext")
        val base = fontClass.getMethod("createFont", Int::class.java, File::class.java).invoke(null, 0, file)
        val font = fontClass.getMethod("deriveFont", Float::class.java).invoke(base, SettingsLayout.LABEL_SIZE * 3.5f)
        val context = contextClass.getConstructor(Class.forName("java.awt.geom.AffineTransform"), Boolean::class.java, Boolean::class.java)
            .newInstance(null, true, true)
        val canDisplay = fontClass.getMethod("canDisplayUpTo", String::class.java)
        val bounds = fontClass.getMethod("getStringBounds", String::class.java, contextClass)
        val width = Class.forName("java.awt.geom.RectangularShape").getMethod("getWidth")
        val available = SettingsLayout.LABEL_WIDTH * 3.5f
        for (section in Section.entries) for (text in listOf(section.label.vi, section.label.en)) {
            assertEquals(text, -1, canDisplay.invoke(font, text))
            assertTrue(text, (width.invoke(bounds.invoke(font, text, context)) as Double) <= available)
        }
    }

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
