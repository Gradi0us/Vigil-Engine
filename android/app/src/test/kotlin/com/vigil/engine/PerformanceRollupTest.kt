package com.vigil.engine

import org.junit.Assert.*
import org.junit.Test

class PerformanceRollupTest {
    @Test fun exitBeforeFirstFrameIsSeparateFromACompletedSession() {
        assertEquals("no_frame", PerformanceSchema.outcome("exit", 0, false))
        assertEquals("exit", PerformanceSchema.outcome("exit", 0, true))
        assertEquals("guest_error", PerformanceSchema.outcome("exit", 0x80004005L, false))
        assertEquals("user_exit", PerformanceSchema.outcome("user_exit", 0, false))
        val events = PerformanceSchema.events(mapOf("outcome" to "no_frame","guest_exit" to 0L, "phase" to "startup"))
        assertEquals(0L, events["vigil_failure"]?.get("guest_exit"))
        assertEquals("startup", events["vigil_failure"]?.get("phase"))
    }
    @Test fun dimensionsNeverCarryPathsAccountsOrSerials() {
        assertEquals("OpenTTD", PerformanceSchema.game(null, "C:\\user\\files\\OpenTTD.exe"))
        assertEquals("Game", PerformanceSchema.game("user@example.org", "/storage/1234/Game.EXE"))
        assertEquals("Game", PerformanceSchema.game("C:\\private\\test", "/any/Game.exe"))
        assertEquals("unknown", PerformanceSchema.game(null,"/path/123456789.exe"))
        assertEquals("Trò chơi 2", PerformanceSchema.game("Trò   chơi 2", "/a/b.exe"))
        assertNull(PerformanceSchema.label("log\nline"))
        assertNull(PerformanceSchema.label("/storage/emulated/0/folder"))
        assertNull(PerformanceSchema.label("0123456789abcdef"))
    }
    @Test fun familyUsesHardwareNotPhoneBrand() {
        assertEquals("qualcomm",PerformanceSchema.socFamily(null,"SM8750-AB",null))
        assertEquals("qualcomm",PerformanceSchema.socFamily(null,null,"qcom"))
        assertEquals("mediatek",PerformanceSchema.socFamily(null,"MT6993",null))
        assertEquals("samsung",PerformanceSchema.socFamily("Samsung","S5E9945",null))
        assertEquals("other",PerformanceSchema.socFamily(null,null,null))
    }
    @Test fun noFakeGpuDataNoRawLogAndNoUnboundedFields() {
        val events=PerformanceSchema.events(mapOf("game_name" to "Test", "path" to "/home/me",
            "device_model" to "Phone", "account" to "abc", "raw_log" to "crash", "pid" to 21,
            "first_frame_ms" to 600, "gpu_pct" to Double.NaN, "gpu_name" to "a@b", "outcome" to "exit"))
        assertEquals(setOf("vigil_session","vigil_hardware"), events.keys)
        for (e in events.values) for (key in listOf("pid","account","gpu_pct","raw_log","path","gpu_name"))
            assertFalse(e.containsKey(key))
    }
    @Test fun compilerAndErrorEventsAreSeparateAndBounded() {
        val roll = PerformanceRollup()
        roll.compiler(longArrayOf(1),null)
        assertFalse(roll.values().containsKey("pipe_count"))
        roll.compiler(longArrayOf(128,13000000,1,127,1,640,10,500000,4,3,67000),"Adreno 830")
        val v=roll.values() + mapOf("outcome" to "low_memory", "phase" to "startup", "graphics_api" to "d3d12")
        val events=PerformanceSchema.events(v)
        assertEquals(4, events.size)
        assertEquals(13.0,events["vigil_pipeline"]?.get("pipe_ms"))
        assertEquals(640L,events["vigil_pipeline"]?.get("pipe_reuse"))
        assertEquals("low_memory",events["vigil_failure"]?.get("outcome"))
        assertEquals("startup",events["vigil_failure"]?.get("phase"))
        assertFalse(events["vigil_session"]!!.containsKey("base_fps"))
        assertTrue(events.values.all { it.size<=25 })
        assertTrue(events.keys.all { it.length<=40 })
    }
    @Test fun stalledFramesAndUnequalPeriodsAreCounted() {
        val r=PerformanceRollup()
        fun add(t:Long,active:Boolean, fps:Double, level:Int?, fg:Boolean=false) =
            r.sample(t,active,fps, if(fg) 60.0 else null,fg,null,null,400.0,8,null,null,1024,0,null,level,
                26.5,4,12,2800,80.0 to 5.0)
        add(1000,false,0.0,5)
        add(2000,true,30.0,0,true)
        add(1000,true,0.0,null)
        add(60000,true,999.0,9)
        val v = r.values()
        assertEquals(20.0,v["base_fps"])
        assertEquals(60.0,v["output_fps"])
        assertEquals(1.0,v["zero_frame_s"])
        assertEquals(4.0,v["cpu_cores"])
        assertEquals(50.0,v["cpu_pct"])
        assertEquals(5,v["peak_thermal"])
        assertEquals(80.0,v["main_cpu_pct"])
        assertEquals("d3d12",v["graphics_api"])
        assertNull(v["gpu_pct"])
        assertNull(v["gpu_ms"])
    }
    @Test fun signal9IsNotAttributedToLowMemory() {
        val v=PerformanceSchema.events(mapOf("outcome" to "signal_9", "exit_status" to 9))
        assertEquals("signal_9",v["vigil_failure"]?.get("outcome"))
        assertEquals(9,v["vigil_failure"]?.get("exit_status"))
    }
}
