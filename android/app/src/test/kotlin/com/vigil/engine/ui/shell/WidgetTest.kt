package com.vigil.engine.ui.shell

import com.vigil.engine.Program
import com.vigil.engine.ui.shell.SafeArea.Corners
import com.vigil.engine.ui.shell.SafeArea.Edges
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import java.time.LocalDateTime

class WidgetTest {
    @Test fun zeroRadius() {
        val s = SafeArea.calculate(1f, Corners(0))
        assertEquals(0, s.left)
        assertEquals(0, s.top)
        assertEquals(10, s.barLeft)
        assertEquals(10, s.dockBottom)
        assertEquals(Box(14f, 36f, 772f, 310f), s.windowBounds(800, 360))
    }

    @Test fun arcAtMenuRow() {
        val s = SafeArea.calculate(1f, Corners(24))
        assertEquals(13, s.barLeft)
        assertEquals(s, SafeArea.calculate(1f))
        assertEquals(8, s.top)
        val big = SafeArea.calculate(1f, Corners(48))
        assertEquals(25, big.barRight)
        assertEquals(15, big.bottom)
        assertEquals(58, SafeArea.calculate(1f, Corners(48), rowY = 0).barLeft)
        assertEquals(10, SafeArea.calculate(1f, Corners(48), rowY = 48).barLeft)
    }

    @Test fun cutoutOnEitherSide() {
        val left = SafeArea.calculate(1f, Corners(48), Edges(left = 36))
        val right = SafeArea.calculate(1f, Corners(48), Edges(right = 36))
        assertEquals(left, right)
        assertEquals(36, left.left)
        assertEquals(36, left.right)
        assertEquals(46, right.barLeft)
        assertEquals(46, right.barRight)
        assertEquals(50, left.windowLeft)
        assertEquals(50, left.windowRight)
    }

    @Test fun rotatedWithDifferentRadii() {
        val a = SafeArea.calculate(1f, Corners(48, 24, 0, 0), Edges(left = 4))
        val b = SafeArea.calculate(1f, Corners(0, 0, 48, 24), Edges(right = 4))
        assertEquals(a.left, b.right)
        assertEquals(a.top, b.bottom)
        assertEquals(25, a.barLeft)
        assertEquals(14, b.barLeft)
        assertEquals(15, b.dockBottom)
    }

    @Test fun gesturesAndTopCutout() {
        val s = SafeArea.calculate(1f, Corners(48), Edges(top = 32), Edges(18, 0, 20, 26))
        assertEquals(20, s.left)
        assertEquals(30, s.barRight)
        assertEquals(32, s.barTop)
        assertEquals(68, s.windowTop)
        assertEquals(26, s.dockBottom)
        assertEquals(40, s.windowBottom)
    }

    @Test fun atDeviceDensity() {
        val s = SafeArea.calculate(3.5f, Corners(168), Edges(left = 112), Edges(bottom = 84))
        val grid = WidgetLayout.fit(s, 3.5f, 2800, 1260, 1134, 193, 7)
        assertEquals(147, s.barLeft)
        assertEquals(161, grid.left)
        assertEquals(126, grid.top)
        assertEquals(28, grid.gap)
        assertTrue(grid.y(WidgetKind.GAME) + grid.side <= 1260 - 84 - 193 - 28)
        assertTrue(grid.left + grid.wide + grid.gap <= 1134)
    }

    private fun grid(mask: Int, icons: Int = 324) =
        WidgetLayout.fit(SafeArea.calculate(1f), 1f, 800, 360, icons, 58, mask)

    @Test fun twoEvenRows() {
        val g = grid(7)
        assertEquals(116, g.side)
        assertEquals(240, g.wide)
        assertEquals(138, g.x(WidgetKind.MACHINE))
        assertEquals(160, g.y(WidgetKind.GAME))
        assertEquals(g.left + g.wide, g.x(WidgetKind.MACHINE) + g.side)
    }

    @Test fun masksReflowAndRespectIcons() {
        for (mask in 0..7) {
            val g = grid(mask, 230)
            assertEquals(mask, g.visible)
            for (kind in WidgetKind.entries) if (g.shows(kind)) {
                assertTrue(g.x(kind) + g.width(kind) + g.gap <= 230)
                assertTrue(g.y(kind) + g.side <= 284)
            }
        }
        assertEquals(14, grid(6).x(WidgetKind.MACHINE))
        assertEquals(36, grid(4).y(WidgetKind.GAME))
        assertEquals(0, grid(7, 120).visible)
    }

    @Test fun dateAndTime() {
        val now = LocalDateTime.of(2026, 12, 31, 9, 5)
        assertEquals("THỨ NĂM", WidgetText.viDay(now))
        assertEquals("Tháng 12", WidgetText.viMonth(now))
        assertEquals("09:05", WidgetText.clock(now))
        assertEquals("CHỦ NHẬT", WidgetText.viDay(now.plusDays(3)))
        assertEquals("", WidgetText.played(null, now))
        assertEquals("", WidgetText.played(now.plusMinutes(1), now))
    }

    @Test fun recentMustStillExistInLibrary() {
        val newer = Program("A", File("a.exe"))
        val older = Program("B", File("b.exe"))
        val list = listOf(older, newer)
        assertEquals(newer, recentProgram(listOf("gone", "a.exe", "b.exe"), list))
        assertNull(recentProgram(listOf("gone"), list))
        assertNull(recentProgram(emptyList(), list))
        assertNull(recentProgram(listOf("a.exe"), emptyList()))
    }

    @Test fun capacity() {
        assertEquals(75, WidgetData.used(1, 4))
        assertEquals(0, WidgetData.used(4, 4))
        assertEquals(100, WidgetData.used(0, Long.MAX_VALUE))
        assertNull(WidgetData.used(0, 0))
        assertNull(WidgetData.used(-1, 10))
        assertNull(WidgetData.used(11, 10))
    }
}
