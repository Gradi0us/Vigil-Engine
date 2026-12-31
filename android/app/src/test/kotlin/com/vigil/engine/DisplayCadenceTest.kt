package com.vigil.engine

import org.junit.Assert.*
import org.junit.Test

class DisplayCadenceTest {
    @Test fun onlyDegradesDuringSevereHeatAndRestoresAfterCooldown() {
        val cadence = DisplayCadence()
        val rates = listOf(90f, 24f, 59.94f, 144f)
        assertFalse(cadence.thermal(2))
        assertEquals(3, cadence.select(rates))
        assertTrue(cadence.thermal(3))
        assertEquals(2, cadence.select(rates))
        assertFalse(cadence.thermal(6))
        assertFalse(cadence.thermal(2))
        assertFalse(cadence.thermal(-1))
        assertEquals(2, cadence.select(rates))
        assertTrue(cadence.thermal(1))
        assertEquals(3, cadence.select(rates))
    }

    @Test fun ignoresVideoRatesAndMalformedModes() {
        val cadence = DisplayCadence()
        cadence.thermal(4)
        assertEquals(-1, cadence.select(emptyList()))
        assertEquals(-1, cadence.select(listOf(Float.NaN, Float.POSITIVE_INFINITY, -1f, 0f)))
        assertEquals(2, cadence.select(listOf(30f, 120f, 90f)))
        assertEquals(0, cadence.select(listOf(50f, 24f)))
    }

    @Test fun usesObservedRefreshNotRequested() {
        val cadence = DisplayCadence()
        assertEquals(16_666_666L, cadence.period(60f, 144f))
        assertEquals(8_333_333L, cadence.period(120f, 60f))
        assertEquals(11_111_111L, cadence.period(null, 90f))
        assertEquals(16_666_666L, cadence.period(Float.NaN, 0f))
    }
}
