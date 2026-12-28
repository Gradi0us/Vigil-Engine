package com.vigil.engine

import org.junit.Assert.*
import org.junit.Test

class ProfileEnvTest {
    @Test fun autoHidOnlyAddsReportsForMandatoryEngineImports() {
        val hid = listOf("user32.dll", "HID.DLL")
        assertEquals(4, RuntimeProfiles.withAutoHid("auto", 0, hid))
        assertEquals(28, RuntimeProfiles.withAutoHid("auto", 24, hid))
        assertEquals(24, RuntimeProfiles.withAutoHid("auto", 24, listOf("myhid.dll", "hid.sys")))
        assertEquals(0, RuntimeProfiles.withAutoHid("auto", 0, emptyList()))
        assertEquals(0, RuntimeProfiles.withAutoHid("standard", 0, hid))
        assertEquals(31, RuntimeProfiles.withAutoHid("full", 31, hid))
        for (mask in 0..31) assertEquals(mask, RuntimeProfiles.withAutoHid("custom", mask, hid))
    }

    @Test fun allCombinations() {
        for (mask in 0..31) {
            val env = linkedMapOf("VIGIL_OPT" to "cao;he.driver=0;gpu.astc=2;ban.chung=1;he.dichvu=0;he.driver=1")
            ProfileEnv.apply(env,mask)
            val flags = env.getValue("VIGIL_OPT").split(';')
            assertEquals(listOf("cao","gpu.astc=2"),flags.take(2))
            assertEquals(5,flags.size)
            for ((key,bit) in listOf("he.driver" to 1, "he.dichvu" to 2, "ban.chung" to 8)) {
                assertTrue("$key mask $mask", flags.contains("$key=" + if (mask and bit != 0) "1" else "0"))
            }
            assertEquals(mask and 4 != 0,env.containsKey("VIGIL_HID_REPORTS"))
            assertEquals(mask and 16 != 0,env.containsKey("VIGIL_SHARED_EVENTS"))
        }
    }

    @Test fun fullToStandard() {
        val env = linkedMapOf("VIGIL_OPT" to "gpu.astc=2")
        ProfileEnv.apply(env,31)
        ProfileEnv.apply(env,0)
        assertEquals(mapOf("VIGIL_OPT" to "gpu.astc=2;he.driver=0;he.dichvu=0;ban.chung=0"),env)
    }

    @Test fun invalidFlags() {
        for (mask in listOf(-1,32,Int.MAX_VALUE)) {
            val env = linkedMapOf<String,String>()
            assertTrue(runCatching { ProfileEnv.apply(env,mask) }.isFailure)
            assertTrue(env.isEmpty())
        }
    }
}
