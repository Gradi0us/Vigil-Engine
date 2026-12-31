package com.vigil.engine

import org.junit.Assert.*
import org.junit.Test

class HardwareOptionsTest {
    @Test fun featureMasksAndDependencies() {
        assertEquals(listOf(1, 2, 4, 8), HardwareOptions.isaBits.map { it.second })
        for (bits in 0..31) for (avx in listOf(true,false)) {
            val profile = HardwareOptions("auto","custom",0,avx,bits,true)
            val env = profile.environment()
            val mask = bits and (if (avx) 15 else 12)
            assertEquals(if (mask == 0) null else mask.toString(), env["VG_CPU_DISABLE"])
            assertEquals("1", env["VG_TSO_STRICT"])
            assertEquals(if (avx) "1" else "0", env["VG_AVX"])
        }
    }
    @Test fun overridesStayInCustomMode() {
        val custom = HardwareOptions("auto","custom",2,true,15,true)
        for (mode in listOf("auto","compat","avx2")) {
            assertEquals(HardwareOptions("auto",mode,0,true).environment(),
                custom.copy(cpu=mode).environment())
        }
    }
    @Test fun defaultsLeaveEngineUnchanged() {
        assertTrue(HardwareOptions("auto", "auto", 5, false).environment().isEmpty())
        assertTrue(HardwareOptions("unknown", "other", 7, true).environment().isEmpty())
    }
    @Test fun independentModes() {
        for (gpu in listOf("native", "virtual", "compat")) {
            assertEquals(mapOf("VG_GPU_PROFILE" to gpu, "VG_AVX" to "0"),
                HardwareOptions(gpu, "compat", 8, true).environment())
        }
        assertEquals(mapOf("VG_AVX" to "1"), HardwareOptions("auto", "avx2", 2, false).environment())
    }
    @Test fun customCoresAndAvx() {
        assertEquals(mapOf("VG_AVX" to "0", "VG_CPU_CORES" to "4"),
            HardwareOptions("auto", "custom", 4, false).environment())
        for (count in listOf(-1, 0, 65))
            assertEquals(mapOf("VG_AVX" to "1"), HardwareOptions("auto", "custom", count, true).environment())
    }
}
