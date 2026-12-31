package com.vigil.engine

import org.junit.Assert.*
import org.junit.Test

class MetricRowsTest {
    private fun sample(fg: Double? = null, full: Boolean = true) =
        metricRows(full, 400.0, 8, "0:300 4:2400 7:n/a", null, 3145728, 2048, 1024, 32.0, fg)
    @Test fun availableOnly() {
        val rows = sample()
        assertEquals(listOf("CPU", "GPU", "RAM", "FPS"), rows.map { it.label })
        assertEquals(MetricRow("CPU","50","%","2400","MHz"), rows.first())
        assertEquals("VRAM MiB", rows[1].unit)
        assertEquals("3", rows[1].value)
        assertEquals("1", rows[2].second)
        assertFalse(rows.last().fg)
        assertEquals(listOf(MetricRow("FPS","0","")),
            metricRows(true,0.0,0,"n/a",null,null,null,null,0.0,null))
    }
    @Test fun zeroVramAndApi() {
        val rows = metricRows(true,0.0,8,"n/a",null,0,null,null,30.0,null,11)
        assertEquals(MetricRow("GPU","0","VRAM MiB"), rows[1])
        assertEquals("D3D11", rows.last().api)
    }
    @Test fun generated() {
        assertEquals(MetricRow("FPS","61","",fg=true), sample(61.0,false).single())
        assertEquals(MetricRow("FPS","32",""), sample(0.0).last())
    }
    @Test fun heatSourcesStaySeparate() {
        fun rows(full: Boolean, status: Int?, temp: Double?) =
            metricRows(full,0.0,0,"",null,null,null,null,23.0,null,12,status,temp)
        assertEquals(31.6, batteryDegrees(316)!!, .0001)
        assertNull(batteryDegrees(null))
        assertNull(batteryDegrees(Int.MIN_VALUE))
        assertEquals(MetricRow("BAT","31.6","°C", thermal = 2), rows(true,2,31.6).first())
        assertEquals(MetricRow("OS","0/6","",thermal = 0), rows(true,0,null).first())
        assertEquals(MetricRow("BAT","30.0","°C"), rows(true,7,30.0).first())
        assertEquals("FPS", rows(true,-1,Double.NaN).single().label)
        assertEquals("FPS", rows(false,3,32.0).single().label)
    }
    @Test fun thermalTraceWrapsAndKeepsGaps() {
        val trace = HeatTrace()
        repeat(60) { trace.record(it % 7) }
        trace.record(null)
        trace.record(9)
        trace.record(0)
        assertEquals(60,trace.size)
        assertEquals(3,trace[0])
        assertEquals(listOf(-1,-1,0), (57..59).map { trace[it] })
    }
}
