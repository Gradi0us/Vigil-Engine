package com.vigil.engine

import org.junit.Assert.*
import org.junit.Test

class PlayInputFocusTest {
    private var releases = 0
    private val focus = PlayInputFocus { releases++ }

    @Test fun pauseAndFocusLossInEitherOrderReleaseOnce() {
        for (pauseFirst in listOf(false, true)) {
            var count = 0
            val input = PlayInputFocus { count++ }
            input.update(true, true, true, 10)
            input.update(!pauseFirst, pauseFirst, true, 20)
            assertFalse(input.accepts(21))
            input.update(false, false, true, 30)
            input.update(pauseFirst, !pauseFirst, true, 40)
            assertFalse(input.accepts(41))
            assertEquals(1, count)
            input.update(true, true, true, 50)
            assertFalse(input.accepts(15)) // repeat from the previous window
            assertFalse(input.accepts(45)) // press started while away
            assertTrue(input.accepts(50))
        }
    }

    @Test fun surfaceReplacementClearsPadAndRejectsQueuedMotion() {
        var last = -1
        val pad = ControllerState(0) { _, on, _, _, _, lx, _, _, _ -> if (on) last = lx }
        pad.connected(true)
        val input = PlayInputFocus(pad::clear)
        fun move(time: Long) {
            if (input.accepts(time)) pad.motion(1f, 0f, 0f, 0f, 0f, 0f, 0f, 0f)
        }
        input.update(true, true, false, 1)
        move(2)
        assertEquals(0, last)
        input.update(true, true, true, 3)
        move(4)
        assertEquals(32767, last)
        input.update(true, true, false, 5)
        move(6)
        assertEquals(0, last)
        input.update(true, true, true, 7)
        move(6)
        assertEquals(0, last)
        move(8)
        assertEquals(32767, last)
    }

    @Test fun resizePreservesCurrentGestureButDialogEndsIt() {
        focus.update(true, true, true, 1)
        focus.update(true, true, true, 3)
        assertTrue(focus.accepts(2))
        assertEquals(0, releases)
        focus.update(true, false, true, 4)
        focus.update(true, true, true, 5)
        assertFalse(focus.accepts(2))
        assertTrue(focus.accepts(6))
        assertEquals(1, releases)
    }
}
