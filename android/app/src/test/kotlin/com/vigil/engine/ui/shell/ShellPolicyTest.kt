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

    @Test fun focusMinimizeAndClose() {
        val order = WindowOrder()
        fun hidden() = hideDock(false, order.front != null, false, false)
        assertFalse(hidden())
        order.show("library")
        assertTrue(hidden())
        order.show("settings")
        assertTrue(hidden())
        order.hide("settings", State.MINIMIZED)
        assertTrue(hidden())
        order.hide("library", State.CLOSING)
        assertFalse(hidden())
        order.show("settings")
        order.guest = true
        assertFalse(hidden())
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
        assertTrue(dock.touches(0f, 28f, 400f, 296f))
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
