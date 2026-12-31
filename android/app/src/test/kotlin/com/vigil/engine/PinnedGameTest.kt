package com.vigil.engine

import org.junit.Assert.*
import org.junit.Test
import java.io.File

class PinnedGameTest {
    private val token = "45fef048-6a97-495e-82a4-41508eaee815"
    private val action = "com.vigil.pc.PLAY.$token"

    @Test fun onlyOpaqueLocalIds() {
        for (bad in listOf(null, "android.intent.action.MAIN", token, action + " ", action + ".exe",
            "com.vigil.pc.PLAY./sdcard/other.exe", action.replace("-495e", "-295e"), action + "\n")) {
            val pin = PinnedGame()
            assertFalse(pin.offer(bad, false, false))
            assertNull(pin.take())
        }
    }
    @Test fun consumedOnlyOnceEvenAcrossScans() {
        val pin = PinnedGame()
        assertTrue(pin.offer(action, false, false))
        assertEquals(token, pin.take())
        assertNull(pin.take())
    }
    @Test fun recentTasksAndRecreationAreNotFreshLaunches() {
        val pin = PinnedGame()
        for (pair in listOf(true to false, false to true, true to true)) {
            assertTrue(pin.offer(action, false, false))
            assertFalse(pin.offer(action, pair.first, pair.second))
            assertNull(pin.take())
        }
    }
    @Test fun normalOpenCancelsPendingShortcut() {
        val pin = PinnedGame()
        pin.offer(action, false, false)
        pin.offer("android.intent.action.MAIN", false, false)
        assertNull(pin.take())
    }
    @Test fun sameNameUsesExactLiveEntryAndItsCurrentArguments() {
        val a = Program("Game", File("/usb/One/game.exe"))
        val b = Program("Game", File("/usb/Two/game.exe"), listOf("--current"), driveSlot = 2)
        assertSame(b, PinnedGame.resolve(b.exe.path, listOf(a,b)))
        assertNull(PinnedGame.resolve(b.exe.path, listOf(a)))
        assertNull(PinnedGame.resolve(b.exe.path, listOf(b,b)))
        assertNull(PinnedGame.resolve(null, listOf(a,b)))
        assertNull(PinnedGame.resolve(b.exe.path.uppercase(), listOf(a,b)))
    }
}
