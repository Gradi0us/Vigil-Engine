package com.vigil.engine

import com.vigil.engine.ui.shell.LeaveForGame
import com.vigil.engine.ui.shell.LeaveForGame.Event
import com.vigil.engine.ui.shell.LeaveForGame.Phase
import org.junit.Assert.*
import org.junit.Test

class LeaveForGameTest {
    private val signals = listOf(Event.READY, Event.SAVED, Event.STOPPED)
    private val orders = signals.flatMap { a ->
        (signals - a).map { b -> listOf(a, b, (signals - a - b).single()) }
    }

    @Test fun everyOrderRetiresOnceAndOnlyAfterAllThree() {
        assertEquals(6, orders.size)
        for (order in orders) {
            val gate = LeaveForGame()
            val turn = gate.begin(false)!!
            assertNull(gate.begin(false))
            for ((index, event) in order.withIndex()) {
                assertEquals(order.toString(), index == 2, gate.accept(turn, event, false))
                assertFalse(gate.accept(turn, event, false))
            }
            assertEquals(Phase.RETIRED, gate.phase)
            assertNull(gate.begin(false))
        }
    }

    @Test fun failureOrReturnAtEveryBoundaryInvalidatesOldCallbacks() {
        for (order in orders) for (before in 0..2) for (reason in listOf(Event.FAILED, Event.RETURNED)) {
            val gate = LeaveForGame()
            val old = gate.begin(false)!!
            order.take(before).forEach { assertFalse(gate.accept(old, it, false)) }
            assertFalse(gate.accept(old, reason, false))
            assertEquals(Phase.UI, gate.phase)
            val next = gate.begin(false)!!
            Event.entries.forEach { assertFalse(gate.accept(old, it, false)) }
            assertTrue(gate.pending(next))
            assertFalse(gate.accept(next, Event.SAVED, false))
            assertFalse(gate.accept(next, Event.STOPPED, false))
            assertTrue(gate.accept(next, Event.READY, false))
        }
    }

    @Test fun stoppedAndSavedWithoutFrameNeverRetires() {
        val gate = LeaveForGame()
        val turn = gate.begin(false)!!
        repeat(3) {
            assertFalse(gate.accept(turn, Event.SAVED, false))
            assertFalse(gate.accept(turn, Event.STOPPED, false))
        }
        assertFalse(gate.presented)
        assertFalse(gate.accept(turn, Event.FAILED, false))
        assertFalse(gate.accept(turn, Event.READY, false))
        assertEquals(Phase.UI, gate.phase)
    }

    @Test fun windowsBlockBeforeAndDuringLaunch() {
        for (order in orders) for (at in order.indices) {
            val gate = LeaveForGame()
            assertNull(gate.begin(true))
            val turn = gate.begin(false)!!
            order.forEachIndexed { i, event -> assertFalse(gate.accept(turn, event, i == at)) }
            assertEquals(Phase.UI, gate.phase)
        }
    }

    @Test fun shortcutNeedsFreshActionAndCannotReplayAfterRestore() {
        val pin = PinnedGame()
        val action = "com.vigil.pc.PLAY.52ac8ef9-39d1-4b15-81d6-47c879dfee25"
        val gate = LeaveForGame()
        assertTrue(pin.offer(action, false, false))
        val turn = pin.take()?.let { gate.begin(false) }!!
        assertNull(pin.take())
        assertFalse(pin.offer(action, true, false))
        assertFalse(pin.offer(action, false, true))
        assertNull(pin.take())
        assertFalse(gate.accept(turn, Event.READY, false))
        assertFalse(gate.accept(turn, Event.STOPPED, false))
        assertTrue(gate.accept(turn, Event.SAVED, false))
    }

    @Test fun scrollAnchorIsIndependentOfPlayedGameAndSurvivesReordering() {
        val mark = ScrollMark("/b/game.exe", -27)
        val played = "/a/game.exe"
        assertEquals(2, mark.index(listOf(played, "/c/game.exe", mark.path), played))
        assertEquals(1, mark.index(listOf("/c/game.exe", played), played))
        assertEquals(0, mark.index(emptyList(), played))
        assertEquals(-27, mark.offset)
    }
}
