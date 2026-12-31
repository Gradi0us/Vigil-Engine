package com.vigil.engine

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class DesktopOverlaysTest {
    @Test fun openingStartReleasesHeldKeysAndButtonsBeforeKeyUpIsDiverted() {
        val keys = mutableListOf<Pair<Int, Boolean>>()
        val buttons = mutableListOf<Pair<Int, Boolean>>()
        val input = PhysicalInput(
            { code, down -> keys.add(code to down) },
            { button, down -> buttons.add(button to down) },
            { _, _ -> }, { _ -> }
        )
        val overlays = DesktopOverlays<String>(input::releaseAll)
        assertTrue(input.key(1, 59, true))
        input.buttons(2, 1)
        overlays.sheet = "start"
        assertTrue(overlays.visible)
        assertEquals(listOf(59 to true, 59 to false), keys)
        assertEquals(listOf(0 to true, 0 to false), buttons)

        overlays.sheet = null
        assertFalse(overlays.visible)
        assertFalse(input.key(1, 59, false))
        assertTrue(input.key(1, 59, true))
        assertTrue(input.key(1, 59, false))
        assertEquals(4, keys.size)
    }

    @Test fun floatingMenuBlocksGuestUntilLastOverlayCloses() {
        var releases = 0
        val overlays = DesktopOverlays<String> { releases++ }
        overlays.menu = "window"
        assertTrue(overlays.visible)
        assertEquals(1, releases)
        overlays.menu = "program"
        overlays.sheet = "library"
        overlays.menu = null
        assertTrue(overlays.visible)
        assertEquals(1, releases)
        overlays.sheet = null
        assertFalse(overlays.visible)
        overlays.sheet = "files"
        assertEquals(2, releases)
    }
}
