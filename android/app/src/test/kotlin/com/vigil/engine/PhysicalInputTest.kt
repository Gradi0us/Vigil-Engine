package com.vigil.engine

import org.junit.Assert.*
import org.junit.Test

class PhysicalInputTest {
    private val events = mutableListOf<String>()
    private val input = PhysicalInput(
        { key, down -> (key != 999).also { if (it) events.add("key $key $down") } },
        { b, down -> events.add("button $b $down") },
        { x, y -> events.add("motion $x $y") },
        { n -> events.add("wheel $n") }
    )
    @Test fun disconnectDuringSprint() {
        input.key(10, 59, true)
        input.key(10, 51, true)
        input.buttons(20, 2)
        input.disconnect(10)
        assertEquals(listOf("key 59 true", "key 51 true", "button 1 true", "key 59 false", "key 51 false"), events)
        input.releaseAll()
        input.releaseAll()
        assertEquals(6, events.size)
        assertEquals("button 1 false", events.last())
    }
    @Test fun overlappingKeyboardsAndAutoRepeat() {
        assertFalse(input.key(1, 999, true))
        input.key(1, 51, true)
        input.key(1, 51, true)
        input.key(2, 51, true)
        input.disconnect(1)
        input.key(2, 51, false)
        assertEquals(listOf("key 51 true", "key 51 true", "key 51 false"), events)
    }
    @Test fun simultaneousButtonsAndDuplicateEvents() {
        input.buttons(1, 31)
        input.buttons(1, 31)
        input.buttons(2, 1)
        input.disconnect(1)
        assertEquals(9, events.size)
        assertFalse(events.contains("button 0 false"))
        input.resetPointer()
        assertEquals("button 0 false", events.last())
    }
    @Test fun slowMovementAndWheel() {
        repeat(4) { input.relative(2, .25f, -.25f) }
        input.wheel(2, 1f)
        input.wheel(2, -.5f)
        assertEquals(listOf("motion 1 -1", "wheel 120", "wheel -60"), events)
    }
    @Test fun unplugClearsResidualMotion() {
        input.relative(4, .75f, 0f)
        input.disconnect(4)
        input.relative(4, .5f, 0f)
        input.resetPointer()
        input.relative(4, .5f, 0f)
        assertTrue(events.isEmpty())
    }
}
