package com.vigil.engine.ui.shell

import com.vigil.engine.ui.motion.GenieMesh
import kotlin.math.abs
import org.junit.Assert.*
import org.junit.Test

class DockMotionTest {
    @Test fun insertAndRemoveKeepExistingCentersAndZoom() {
        for (hz in listOf(60, 120)) {
            val a = DockMotion()
            val b = DockMotion()
            val new = DockMotion()
            a.place(74f, 1.5f, true, true)
            b.place(126f, 1.1f, true, true)
            a.place(48f, 1f, true, false)
            new.place(100f, 1f, true, false)
            b.place(152f, 1f, true, false)
            assertEquals(74f, a.center, 0f)
            assertEquals(126f, b.center, 0f)
            assertEquals(1.5f, a.scale, 0f)
            assertEquals(0f, new.scale, 0f)
            repeat(hz) {
                val before = new.amount
                a.advance(1.0 / hz, 48f, 1f)
                new.advance(1.0 / hz, 100f, 1f)
                b.advance(1.0 / hz, 152f, 1f)
                assertTrue(new.amount >= before)
                assertEquals(52f * (1 + new.amount), b.center - a.center, .002f)
            }
            assertEquals(1f, new.amount, 0f)
            new.place(100f, 1f, false, false)
            a.place(74f, 1f, true, false)
            b.place(126f, 1f, true, false)
            assertTrue(new.running)
            repeat(hz) {
                new.advance(1.0 / hz, 100f, 1f)
                a.advance(1.0 / hz, 74f, 1f)
                b.advance(1.0 / hz, 126f, 1f)
                assertEquals(52f * (1 + new.amount), b.center - a.center, .002f)
            }
            assertFalse(new.running)
            assertEquals(0f, new.scale, 0f)
        }
    }

    @Test fun swapThenReverseAndReinsertWithoutResettingVelocity() {
        val left = DockMotion()
        val right = DockMotion()
        left.place(40f, 1f, true, true)
        right.place(120f, 1f, true, true)
        left.place(120f, 1f, true, false)
        right.place(40f, 1f, false, false)
        repeat(5) {
            left.advance(1.0 / 120, 120f, 1f)
            right.advance(1.0 / 120, 40f, 1f)
        }
        val x = left.center
        val speed = left.velocity
        val size = right.scale
        assertTrue(speed > 0f && size > 0f && size < 1f)
        left.place(40f, 1f, true, false)
        right.place(120f, 1f, true, false)
        assertEquals(x, left.center, .0001f)
        assertEquals(speed, left.velocity, .0001f)
        assertEquals(size, right.scale, .0001f)
        repeat(120) {
            left.advance(1.0 / 120, 40f, 1f)
            right.advance(1.0 / 120, 120f, 1f)
        }
        assertEquals(40f, left.center, 0f)
        assertEquals(120f, right.center, 0f)
        assertEquals(1f, right.scale, 0f)
    }

    @Test fun glassEdgeLimitsAtBothRefreshRatesAndAfterMissedFrames() {
        for (hz in listOf(60, 120)) for (density in listOf(1f, 3.5f)) {
            val edge = DockEdge(density)
            edge.move(150 * density, 0.0, true)
            for (next in listOf(390f, 80f, 320f, 289f)) {
                val goal = next * density
                val initial = edge.value
                val velocity = edge.velocity
                edge.move(goal, 0.0, false)
                assertEquals(initial, edge.value, 0f)
                assertEquals(velocity, edge.velocity, 0f)
                repeat(if (next == 390f) 4 else 2 * hz) { frame ->
                    val before = edge.value
                    edge.move(goal, if (frame == 2) .05 else 1.0 / hz, false)
                    val dx = abs(edge.value - before)
                    assertTrue(dx <= density * 12f + .001f)
                    assertTrue(dx <= abs(goal - before) / 6f + .005f)
                }
                if (next != 390f) {
                    assertFalse(edge.running)
                    assertEquals(goal, edge.value, 0f)
                }
            }
        }
    }

    @Test fun calmSnapsEvenWhileMoving() {
        val motion = DockMotion()
        motion.place(0f, 1f, true, false)
        motion.advance(.01, 0f, 1f)
        motion.place(90f, 1f, true, true)
        assertFalse(motion.running)
        assertEquals(90f, motion.center, 0f)
        assertEquals(1f, motion.scale, 0f)
        val edge = DockEdge(3.5f)
        edge.move(500f, .01, false)
        edge.move(800f, 0.0, true)
        assertFalse(edge.running)
        assertEquals(800f, edge.value, 0f)
    }

    @Test fun displayedIconUsesScrolledTranslatedOriginAndBottomPivot() {
        val box = dockBounds(150f - 35f + 10f, 280f + 12f - 4f, 20f, 40f,
            1.5f, 1.5f, 0, 0, 40, 40)
        assertEquals(Box(115f, 268f, 60f, 60f), box)
    }

    @Test fun meshEndsAtRoundedInnerPictureForWideAndTallWindows() {
        for ((w, h) in listOf(480 to 170, 170 to 480)) {
            val layout = DockPreview(w, h, 40)
            val width = Math.round(layout.image.w)
            val height = Math.round(layout.image.h)
            val slot = Math.round(layout.slot)
            val x = (slot - width) / 2
            val y = (40 - height) / 2
            val dest = dockBounds(120f, 300f, slot / 2f, 40f, 1f, 1f, x, y, width, height)
            assertEquals(Box(120f + x, 300f + y, width.toFloat(), height.toFloat()), dest)
            val start = dockBounds(130f, 300f, slot / 2f, 40f, 1.5f, 1.5f, x, y, width, height)
            assertEquals(130f + x * 1.5f - slot * .25f, start.x, .0001f)
            assertEquals(280f + y * 1.5f, start.y, .0001f)
            for (image in listOf(start, dest)) {
                val mesh = GenieMesh()
                mesh.update(1f, 15f, 12f, 600f, 240f, image.x, image.y, image.w, image.h)
                for (row in 0..GenieMesh.ROWS) {
                    val at = row * (GenieMesh.COLS + 1) * 2
                    assertEquals(image.x, mesh.vertices[at], .001f)
                    assertEquals(image.right, mesh.vertices[at + GenieMesh.COLS * 2], .001f)
                    assertEquals(image.y + image.h * row / GenieMesh.ROWS, mesh.vertices[at + 1], .001f)
                }
            }
        }
    }
}
