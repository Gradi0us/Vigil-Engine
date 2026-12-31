package com.vigil.engine.ui.motion

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class MotionTest {
    private val rates = intArrayOf(60, 90, 120, 144)
    private val specs = arrayOf(Springs.WINDOW_OPEN, Springs.WINDOW_CLOSE, Springs.MINIMIZE,
        Springs.ZOOM, Springs.MOVE, Springs.SHEET, Springs.PAGE, Springs.KNOB, Springs.OVERVIEW,
        Springs.GAME, Springs.DOCK)

    @Test fun sameTrajectoryAtAllRefreshRates() {
        for (spec in specs) {
            val reference = Spring(spec.response, spec.damping)
            reference.to(100f)
            reference.advance(1.0 / 6)
            for (hz in rates) {
                val spring = Spring(spec.response, spec.damping)
                spring.to(100f)
                repeat(hz / 6) { spring.advance(1.0 / hz) }
                assertEquals(reference.value, spring.value, .0001f)
                assertEquals(reference.velocity, spring.velocity, .0001f)
            }
        }
    }

    @Test fun retargetKeepsPositionAndVelocityAndSettles() {
        for (spec in specs) for (hz in rates) {
            val spring = Spring(spec.response, spec.damping)
            spring.to(900f)
            repeat(hz / 12) { spring.advance(1.0 / hz) }
            val position = spring.value
            val velocity = spring.velocity
            assertTrue(velocity > 0)
            spring.to(-25f)
            assertEquals(position, spring.value, 0f)
            assertEquals(velocity, spring.velocity, 0f)
            repeat(3 * hz) {
                spring.advance(1.0 / hz)
                if (spec.damping == 1f) assertTrue(spring.value >= -25f)
            }
            assertFalse(spring.running)
            assertEquals(-25f, spring.value, 0f)
            assertEquals(0f, spring.velocity, 0f)
        }
    }

    @Test fun criticalDoesNotOvershootEvenWithFling() {
        for (hz in rates) for (initial in floatArrayOf(0f, 10000f)) {
            val spring = Spring(.4f, 1f)
            spring.to(1f, initial)
            repeat(hz * 2) {
                val before = spring.value
                spring.advance(1.0 / hz)
                assertTrue(spring.value in before..1f)
            }
            assertFalse(spring.running)
        }
    }

    @Test fun dragFollowsFingerResistsAtEdgesAndForgetsStaleSpeed() {
        val drag = DragTracker()
        drag.down(52f, 10f, 0)
        assertEquals(30f, drag.move(72f, 20), 0f)
        assertEquals(1000f, drag.velocity, .01f)
        assertEquals(130f, drag.predicted(.1f), .01f)
        val end = drag.move(242f, 40, 0f, 100f, 100f)
        assertEquals(150f, end, .01f)
        assertTrue(drag.move(342f, 60, 0f, 100f, 100f) - end < 20f)
        drag.move(342f, 400, 0f, 100f, 100f)
        assertEquals(0f, drag.velocity, 0f)
    }

    @Test fun genieLeadsAtBottomAndReversesWithoutFolding() {
        val mesh = GenieMesh()
        val vertices = mesh.vertices
        fun draw(t: Float) = mesh.update(t, 0f, 0f, 800f, 400f, 90f, 620f, 60f, 60f)
        draw(.25f)
        assertEquals(0f, vertices[0], 0f)
        assertTrue(vertices.last() > 400f)
        val saved = vertices.copyOf()
        for (frame in 0..100) {
            draw(frame / 100f)
            for (row in 1..GenieMesh.ROWS) {
                val i = row * (GenieMesh.COLS + 1) * 2
                assertTrue(vertices[i + 1] > vertices[i - 5])
                assertTrue(vertices[i + 4] > vertices[i])
            }
        }
        assertEquals(90f, vertices[0], .001f)
        assertEquals(680f, vertices.last(), .001f)
        draw(.25f)
        assertTrue(saved.contentEquals(vertices))
        draw(0f)
        assertEquals(400f, vertices.last(), 0f)
    }
}
