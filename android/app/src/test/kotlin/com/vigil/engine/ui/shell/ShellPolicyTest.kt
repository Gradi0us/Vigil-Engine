package com.vigil.engine.ui.shell

import com.vigil.engine.PinnedGame
import com.vigil.engine.ui.motion.Spring
import com.vigil.engine.ui.motion.Springs
import org.junit.Assert.*
import org.junit.Test

class ShellPolicyTest {
    @Test fun startupSpringsSettleWithinSixTenthsAtSixtyHz() {
        for (spec in listOf(Springs.WINDOW_OPEN, Springs.WINDOW_CLOSE, Springs.ZOOM, Springs.DOCK)) {
            val spring = Spring(spec.response, spec.damping)
            spring.to(1f)
            repeat(36) { spring.advance(1.0 / 60.0) }
            assertFalse(spec.toString(), spring.running)
            assertEquals(1f, spring.value, 0f)
        }
    }

    @Test fun focusAloneNeverHidesDockAndOverlapDoesNotRequireFocus() {
        val dock = Box(175f, 292f, 450f, 58f)
        val library = DesktopWindow(Box(63f, 36f, 674f, 244f), false)
        val low = DesktopWindow(Box(0f, 100f, 200f, 200f), false)
        val order = WindowOrder()
        val windows = mapOf("library" to library, "other" to low)
        fun hidden() = hideDock(false, dock, windows.filterKeys { order[it] == State.VISIBLE }.values.toList(), false)
        assertFalse(hidden())
        order.show("library")
        assertFalse(hidden())
        order.show("other")
        order.show("library")
        assertTrue(hidden())
        order.guest = true
        assertTrue(hidden())
        for (state in listOf(State.MINIMIZED, State.BEHIND, State.CLOSING)) {
            order.hide("other", state)
            assertFalse(hidden())
            order.show("other")
        }
        low.bounds.y -= 8
        assertFalse(hidden())
        low.bounds.y += 1
        assertTrue(hidden())
    }

    @Test fun maximizedOrAutoHiddenDockCanBeRevealed() {
        val dock = Box(175f, 292f, 450f, 58f)
        val full = listOf(DesktopWindow(Box(0f, 0f, 800f, 280f), true))
        assertTrue(hideDock(false, dock, full, false))
        assertTrue(hideDock(false, dock, emptyList(), true))
        assertFalse(hideDock(true, dock, full, true))
    }

    @Test fun coverageCountsUnionOnceAndIncludesExactlyOneQuarter() {
        val tile = Box(10f, 20f, 100f, 80f)
        fun rect(x: Int, y: Int, w: Int, h: Int) =
            DesktopWindow(Box(x.toFloat(), y.toFloat(), w.toFloat(), h.toFloat()), false)
        val strip = rect(-10, 0, 40, 150)
        assertFalse(tile.coveredBy(emptyList()))
        assertFalse(tile.coveredBy(listOf(rect(10, 20, 100, 19))))
        assertTrue(tile.coveredBy(listOf(rect(10, 20, 100, 20))))
        assertFalse(tile.coveredBy(listOf(strip, strip, rect(110, 20, 50, 80))))
        assertFalse(tile.coveredBy(listOf(strip, rect(20, 20, 14, 80))))
        assertTrue(tile.coveredBy(listOf(strip, rect(20, 20, 15, 80))))
        assertTrue(tile.coveredBy(listOf(strip, rect(100, 60, 10, 40))))
        assertFalse(tile.coveredBy(listOf(rect(0, 0, 10, 20))))
        assertFalse(Box().coveredBy(listOf(strip)))
    }

    @Test fun guestPlacementOnlyMovesOrdinaryWindowsThatCanFit() {
        val area = Box(20f, 36f, 760f, 240f)
        val w = Win(1, 42, 9, 40, 60, 800, 320, "game")
        assertEquals(area, w.initialBounds(area, 800, 360))
        assertNull(w.copy(state = 1).initialBounds(area, 800, 360))
        assertNull(w.copy(state = 13).initialBounds(area, 800, 360))
        assertNull(w.copy(state = 10).initialBounds(area, 800, 360))
        assertNull(w.copy(l = 0, t = 0, b = 360).initialBounds(area, 800, 360))
        assertNull(w.copy(r = 400, b = 200).initialBounds(area, 800, 360))
        assertEquals(Box(40f, 116f, 360f, 160f),
            w.copy(state = 1, r = 400, t = 160).initialBounds(area, 800, 360))
    }

    @Test fun openingAndSavedBoundsRespectDockAndSafeEdges() {
        val safe = SafeArea.calculate(3.5f, SafeArea.Corners(168),
            SafeArea.Edges(left = 112), SafeArea.Edges(bottom = 84))
        val max = safe.windowBounds(2800, 1260)
        assertEquals(161f, max.x)
        assertEquals(1127f, max.bottom)
        for (height in listOf(155, 203, 251)) {
            val initial = safe.initialBounds(2800, 1260, height, 28)
            val layout = WindowLayout(max, 1176f, 616f, initial)
            val first = layout.place(2359f, 924f, null, null, 84f)
            val damaged = Box(-400f, 5000f, 3000f, 1500f)
            assertEquals(initial, layout.place(0f, 0f, damaged, null, 84f))
            val next = layout.place(2450f, 1141f, null, first, 84f)
            for (b in listOf(first, next)) {
                assertTrue(b.x >= max.x && b.right <= max.right && b.y >= max.y)
                assertTrue(b.bottom <= 1260 - 84 - height - 28)
            }
            assertEquals(max, layout.target(Snap.FULL, Box()))
        }
    }

    @Test fun revealOverridesEvenFullScreenUntilDismissed() {
        assertFalse(hideDock(true, true, true, true))
        assertTrue(hideDock(false, true, true, true))
        assertFalse(hideDock(true, false, true, false))
        assertTrue(hideDock(false, false, true, false))
        assertTrue(hideDock(false, false, false, true))
    }

    @Test fun dockUsesItsRestingRectEvenWhileHidden() {
        val dock = Box(175f, 296f, 450f, 58f)
        assertTrue(dock.touches(0f, 0f, 800f, 360f))
        assertFalse(dock.touches(0f, 28f, 400f, 296f))
        assertTrue(dock.touches(0f, 28f, 400f, 297f))
        assertFalse(dock.touches(625f, 300f, 800f, 340f))
        assertTrue(dock.touches(400f, 28f, 800f, 360f))
        assertFalse(dock.touches(0f, 28f, 400f, 295f))
        assertFalse(dock.touches(0f, 300f, 174f, 360f))
        assertFalse(dock.touches(626f, 300f, 800f, 360f))
        assertFalse(dock.touches(230f, 355f, 400f, 360f))
        assertFalse(dock.touches(230f, 300f, 230f, 300f))
    }

    @Test fun slideNeverBecomesTapOnReturnOrRelease() {
        val tap = DockTap(8)
        tap.down(100f, 100f)
        assertTrue(tap.track(104f, 105f))
        assertFalse(tap.track(152f, 100f))
        assertFalse(tap.track(100f, 100f))
        tap.down(100f, 100f)
        assertFalse(tap.track(106f, 106f))
        tap.down(100f, 100f)
        tap.cancel()
        assertFalse(tap.track(100f, 100f))
    }

    @Test fun initialPlacementWithCutoutAndCascade() {
        val layout = WindowLayout(Box(24f, 28f, 776f, 332f), 336f, 176f)
        val first = layout.initial(674f, 264f, null, 24f)
        assertEquals(Box(75f, 62f, 674f, 264f), first)
        assertEquals(Box(99f, 86f, 674f, 264f), layout.initial(674f, 264f, first, 24f))
        val settings = layout.initial(700f, 326f, first, 24f)
        assertTrue(settings.x >= 24 && settings.right <= 800 && settings.y >= 28 && settings.bottom <= 360)
        assertEquals(Box(24f, 28f, 776f, 332f), layout.initial(900f, 400f, first, 24f))
    }

    @Test fun desktopIconsStayAlignedWithClockForOneFourAndFifteenGames() {
        val safe = SafeArea.calculate(3.5f, SafeArea.Corners(168),
            SafeArea.Edges(left = 112), SafeArea.Edges(bottom = 84))
        val right = 2800 - safe.iconRight(35)
        assertEquals(2800 - safe.barRight - 35, right)
        val bounds = safe.initialBounds(2800, 1260, 203, 28)
        for (count in listOf(1, 4, 15)) {
            val grid = DesktopGrid(count, right - safe.left, bounds.h.toInt(), 3.5f)
            assertEquals(count, grid.size)
            assertEquals(2, grid.rows)
            assertEquals((count + 1) / 2 * 308, grid.width)
            for (i in 0 until count) {
                val x = right - grid.width + grid.x(i)
                val y = safe.windowTop + grid.y(i)
                assertEquals(right - i / 2 * 308, x + grid.cellWidth)
                assertEquals(safe.windowTop + i % 2 * 301, y)
                assertTrue(x >= safe.left && y + grid.cellHeight <= bounds.bottom)
            }
        }
    }

    @Test fun desktopIconsReflowWithoutScrollingOrLeavingSafeArea() {
        val grid = DesktopGrid(20, 550, 270, 1f)
        assertEquals(15, grid.size)
        assertEquals(3, grid.rows)
        assertEquals(0, grid.x(14))
        assertEquals(172, grid.y(14))
        assertEquals(4, DesktopGrid(15, 176, 172, 1f).size)
        assertEquals(0, DesktopGrid(4, 176, 85, 1f).width)
        assertEquals(0, DesktopGrid(4, 0, 200, 1f).width)
    }

    @Test fun desktopFillsRightColumnFirstAndSkipsEmptyCells() {
        assertEquals(listOf(6, 4, 2, 0, 7, 5, 3, 1), desktopOrder(5, 4, 2))
        for (n in 0..15) for (cols in 1..4) for (rows in 1..5) {
            val grid = desktopOrder(n, cols, rows)
            assertEquals((0 until n).toList(), grid.filter { it < n }.sorted())
            if (n > 0) assertEquals(0, grid[cols - 1])
        }
    }

    @Test fun forwardOnlyFreshOpaqueShortcutActions() {
        val action = "com.vigil.pc.PLAY.45fef048-6a97-495e-82a4-41508eaee815"
        assertEquals(action, PinnedGame.entry(action, false, false))
        val main = "android.intent.action.MAIN"
        assertEquals(main, PinnedGame.entry(action, true, false))
        assertEquals(main, PinnedGame.entry(action, false, true))
        assertEquals(main, PinnedGame.entry("com.vigil.pc.PLAY./game.exe", false, false))
        assertEquals(main, PinnedGame.entry(null, false, false))
    }
}
