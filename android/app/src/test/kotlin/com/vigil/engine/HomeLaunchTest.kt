package com.vigil.engine

import org.junit.Assert.*
import org.junit.Test

class HomeLaunchTest {
    @Test fun defaultAndSavedModes() {
        assertEquals(HomeLaunch.Route.FULL, HomeLaunch.route(0, null, true))
        assertEquals(HomeLaunch.Route.FULL, HomeLaunch.route(0, true, true))
        assertEquals(HomeLaunch.Route.WINDOW, HomeLaunch.route(0, false, true))
        assertEquals(HomeLaunch.Route.FULL, HomeLaunch.route(3, false, true))
    }

    @Test fun existingDesktopIsNotTerminated() {
        assertEquals(HomeLaunch.Route.RETURN_TO_DESK, HomeLaunch.route(0, null, false))
        assertEquals(HomeLaunch.Route.RETURN_TO_DESK, HomeLaunch.route(1, false, false))
        assertEquals(HomeLaunch.Route.WINDOW, HomeLaunch.route(0, false, false))
    }

    @Test fun doubleTapAndRepeatedCallbackStartOnlyOneSession() {
        val launch = HomeLaunch()
        val first = launch.begin()!!
        assertNull(launch.begin())
        assertTrue(launch.claim(first))
        assertFalse(launch.claim(first))
        assertNull(launch.begin())
        launch.clear()
        assertNotNull(launch.begin())
    }

    @Test fun lateWorkAfterCancelOrBackgroundCannotLaunchOrClearANewerSession() {
        val launch = HomeLaunch()
        val first = launch.begin()!!
        launch.clear(first)
        val next = launch.begin()!!
        assertFalse(launch.claim(first))
        launch.clear(first)
        assertTrue(launch.pending(next))
        launch.clear()
        assertFalse(launch.claim(next))
    }

    @Test fun restoresByPathWhenNamesAreDuplicatedAndOrderChanges() {
        val paths = listOf("/a/game.exe", "/b/game.exe")
        assertEquals(1, HomeLaunch.position(paths, paths[1]))
        assertEquals(0, HomeLaunch.position(paths.reversed(), paths[1]))
        assertEquals(0, HomeLaunch.position(paths, "/old/game.exe"))
        assertEquals(0, HomeLaunch.position(emptyList(), null))
    }
}
