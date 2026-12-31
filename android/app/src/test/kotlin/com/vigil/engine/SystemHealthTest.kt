package com.vigil.engine

import org.junit.Assert.assertEquals
import org.junit.Test

class SystemHealthTest {
    @Test fun lowSpaceThresholds() {
        val gib = 1L shl 30
        assertEquals(SystemHealth.Status.ERROR,SystemHealth.spaceStatus(5*gib-1))
        assertEquals(SystemHealth.Status.WARNING,SystemHealth.spaceStatus(5*gib))
        assertEquals(SystemHealth.Status.WARNING,SystemHealth.spaceStatus(15*gib-1))
        assertEquals(SystemHealth.Status.PASS,SystemHealth.spaceStatus(15*gib))
    }
    @Test fun missingSpaceIsNotSuccessful() {
        assertEquals(SystemHealth.Status.UNKNOWN,SystemHealth.spaceStatus(-1L))
        assertEquals(SystemHealth.Status.ERROR,SystemHealth.spaceStatus(0L))
    }
}
