package com.vigil.engine.ui.apps

import android.view.InputDevice
import android.view.KeyEvent
import com.vigil.engine.ui.theme.Dim
import org.junit.Assert.*
import org.junit.Test

class AppsAppTest {
    @Test fun printablePhysicalKeysStartSearch() {
        val keyboard = InputDevice.SOURCE_KEYBOARD
        val down = KeyEvent.ACTION_DOWN
        assertTrue(startsAppSearch(keyboard, down, 0, '7'.code))
        assertTrue(startsAppSearch(keyboard, down, KeyEvent.META_SHIFT_ON, 'Đ'.code))
        assertFalse(startsAppSearch(keyboard, KeyEvent.ACTION_UP, 0, 's'.code))
        assertFalse(startsAppSearch(InputDevice.SOURCE_GAMEPAD, down, 0, 's'.code))
        for (meta in listOf(KeyEvent.META_CTRL_ON, KeyEvent.META_META_ON, KeyEvent.META_ALT_ON))
            assertFalse(startsAppSearch(keyboard, down, meta, 's'.code))
        for (code in listOf(0, 8, 9, 13, 32, 127))
            assertFalse(startsAppSearch(keyboard, down, 0, code))
    }

    @Test fun firstIconHasSixteenDpClearance() {
        assertEquals(16f, APPS_TOP + Dim.SPACE, 0f)
    }
}
