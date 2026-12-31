package com.vigil.engine.ui.play

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test
import kotlin.math.roundToInt

class MenuLayoutTest {
    @Test fun releaseOfOpeningShortcutDoesNotDismissMenu() {
        val key = MenuBackKey()
        assertEquals(false, key.up(111, false))
        key.down(4)
        assertEquals(false, key.up(111, false))
        assertEquals(true, key.up(4, false))
        assertEquals(false, key.up(4, false))
        key.down(97)
        assertEquals(false, key.up(97, true))
        assertEquals(false, key.up(97, false))
    }

    @Test fun landscapeFitsWithCutoutCornersAndGestures() {
        for (d in listOf(1f, 1.33f, 2f, 2.625f, 3.5f, 4f)) {
            for (height in 280..360) {
                val h = (height * d).roundToInt()
                val w = ((800 - 56 - 48) * d).roundToInt()
                val layout = MenuLayout(w, h, d)
                with(layout) {
                    assertTrue(panelWidth <= w)
                    assertTrue(panelHeight <= h)
                    assertTrue(row >= (40 * d).roundToInt())
                    assertTrue(tiles >= hit)
                    assertEquals(panelHeight, 5 * gap + 5 * row + tiles)
                    assertTrue(4 * gap + 6 * row <= panelHeight)
                }
            }
        }
    }

    @Test fun narrowSafeAreaCapsWidth() {
        assertEquals(560, MenuLayout(560, 330, 1f).panelWidth)
        assertEquals(326 * 3.5f, MenuLayout(2800, 1260, 3.5f).panelHeight.toFloat(), .01f)
    }

    @Test fun paginatedItemsAreReachableOnce() {
        for (count in 0..67) for (capacity in 3..4) {
            val first = MenuPage(count, -1, capacity)
            assertEquals(0, first.index)
            assertEquals(first.last, MenuPage(count, 999, capacity).index)
            val all = (0..first.last).flatMap { MenuPage(count, it, capacity).items }
            assertEquals((0 until count).toList(), all)
        }
    }

    @Test fun trayPreservesUnsignedIdsAndRejectsInvalidRows() {
        val rows = trayItems("bad\n4294967295\t  \n9\t Demo \n4294967296\tx\n0\t" + "Z".repeat(70), "App")
        assertEquals(listOf(TrayItem(-1, "App #4294967295"), TrayItem(9, "Demo"),
            TrayItem(0, "Z".repeat(64))), rows)
        assertTrue(trayItems("", "App").isEmpty())
    }

    @Test fun titlePrefersDisplayNameAndHidesDirectories() {
        assertEquals("Game", gameTitle(" Game ", "/demo/program.exe", "App"))
        assertEquals("One Two", gameTitle(null, "D:\\folder\\One_Two.EXE", "App"))
        assertEquals("v1.3", gameTitle(" ", "/games/v1.3.exe", "App"))
        assertEquals("App", gameTitle(null, "", "App"))
    }
}
