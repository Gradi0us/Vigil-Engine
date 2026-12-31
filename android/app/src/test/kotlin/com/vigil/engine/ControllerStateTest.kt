package com.vigil.engine

import org.junit.Assert.*
import org.junit.Test

class ControllerStateTest {
    private data class State(val index: Int = 0, val on: Boolean = true, val buttons: Int = 0,
                             val lt: Int = 0, val rt: Int = 0, val lx: Int = 0, val ly: Int = 0,
                             val rx: Int = 0, val ry: Int = 0)
    private val packets = mutableListOf<State>()
    private val pad = ControllerState(0) { i, on, buttons, lt, rt, lx, ly, rx, ry ->
        packets.add(State(i, on, buttons, lt, rt, lx, ly, rx, ry))
    }

    @Test fun duplicateSamplesSkipJniButRetainEveryButtonEdge() {
        pad.connected(true)
        repeat(1000) {
            pad.motion(.02f, -.04f, 0f, 0f, 0f, 0f, 0f, 0f)
            pad.button(0x1000, true)
        }
        pad.button(0x1000, false)
        pad.button(0x1000, true)
        assertEquals(listOf(State(), State(buttons = 0x1000), State(), State(buttons = 0x1000)), packets)
    }

    @Test fun triggerHeldWhileWalking() {
        pad.connected(true)
        pad.trigger(true, true)
        pad.motion(1f, -1f, -.5f, .5f, 0f, .5f, 1f, -1f)
        assertEquals(State(buttons = 9, lt = 255, rt = 128, lx = 32767, ly = 32767, rx = -16383, ry = -16383), packets.last())
        pad.trigger(true, false)
        assertEquals(0, packets.last().lt)
        assertEquals(128, packets.last().rt)
    }

    @Test fun physicalAndTouchShareOneSlot() {
        pad.virtual(true)
        pad.overlay(1, 90, 30, 3000, 0, 0, 0)
        pad.connected(true)
        pad.motion(.5f, 1f, 1f, 0f, .5f, 0f, 0f, 0f)
        pad.button(0x1000, true)
        assertEquals(State(buttons = 0x1001, lt = 128, rt = 30, lx = 3000, rx = 32767), packets.last())
        pad.virtual(false)
        assertEquals(State(buttons = 0x1000, lt = 128, lx = 16384, ly = -32767, rx = 32767), packets.last())
        pad.connected(false)
        assertEquals(State(on = false), packets.last())
    }

    @Test fun disconnectAndReuseNeverReplayButtonsOrAxes() {
        pad.virtual(true)
        pad.overlay(1, 0, 0, 0, 0, 0, 0)
        pad.connected(true)
        pad.button(1, true)
        pad.button(0x4000, true)
        pad.trigger(false, true)
        pad.motion(1f, 0f, 0f, 1f, 0f, 0f, 0f, -1f)
        pad.connected(false)
        assertEquals(State(buttons = 1), packets.last())
        pad.connected(true)
        pad.virtual(false)
        assertEquals(State(), packets.last())
    }

    @Test fun focusLossIsIdempotentAndPreservesConnections() {
        pad.connected(true)
        pad.virtual(true)
        pad.trigger(false, true)
        pad.motion(0f, -.2f, .5f, .2f, .2f, 1f, 1f, -1f)
        pad.overlay(0x1000, 0, 0, 0, 0, 0, 0)
        pad.clear()
        val count = packets.size
        pad.clear()
        assertEquals(count, packets.size)
        assertEquals(State(), packets.last())
        pad.button(8, true)
        assertEquals(State(buttons = 8), packets.last())
    }

    @Test fun invalidAndOutOfRangeAxes() {
        pad.connected(true)
        pad.motion(Float.NaN, Float.POSITIVE_INFINITY, -7f, 8f, Float.NaN, 5f, 0f, 0f)
        assertEquals(State(rt = 255, rx = -32767, ry = -32767), packets.last())
    }

    @Test fun fractionalDragPreservesTravelAndSuppressesZeroPackets() {
        var x = 0; var y = 0; var calls = 0
        val drag = CameraDrag { dx, dy -> x += dx; y += dy; calls++ }
        drag.start(0f, 0f, 10)
        for (n in 1..100) drag.motion(n.toFloat(), -n.toFloat(), .25f, .25f)
        assertEquals(25, x); assertEquals(-25, y)
        assertTrue(calls in 25..50)
        assertFalse(drag.isTap(40))
    }

    @Test fun noPhantomSwipeOrCarryAcrossTaps() {
        var distance = 0
        val drag = CameraDrag { dx, _ -> distance += dx }
        drag.start(0f, 0f, 100)
        repeat(20) { drag.motion(1f, 0f, .3f, 1f) }
        assertTrue(drag.isTap(300))
        assertFalse(drag.isTap(350))
        drag.start(0f, 0f, 1000)
        drag.motion(1f, 0f, .3f, 1f)
        assertEquals(0, distance)
        drag.motion(30f, 0f, .3f, 1f)
        assertFalse(drag.isTap(1050))
    }
}
