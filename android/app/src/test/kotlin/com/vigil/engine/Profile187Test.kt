package com.vigil.engine

import org.junit.Assert.*
import org.junit.Test

class Profile187Test {
    @Test fun versionedLauncherCef() {
        val dir = java.nio.file.Files.createTempDirectory("cef-profile").toFile()
        try {
            val launcher = dir.resolve("Launcher.exe")
            val child = dir.resolve("1.20.1.392").apply { mkdir() }
            child.resolve("libcef.dll.old").createNewFile()
            assertFalse(RuntimeProfiles.bundledCef(launcher))
            child.resolve("libcef.dll").createNewFile()
            assertTrue(RuntimeProfiles.bundledCef(launcher))
            assertFalse(RuntimeProfiles.bundledCef(dir.resolve("game.exe")))
        } finally { dir.deleteRecursively() }
    }
    @Test fun simpleAuto() = assertFalse(RuntimeProfiles.isAdvanced("auto"))
    @Test fun simpleFull() = assertFalse(RuntimeProfiles.isAdvanced("full"))
    @Test fun simpleInheritance() = assertFalse(RuntimeProfiles.isAdvanced("inherit"))
    @Test fun advancedStandard() = assertTrue(RuntimeProfiles.isAdvanced("standard"))
    @Test fun advancedCustom() = assertTrue(RuntimeProfiles.isAdvanced("custom"))
    @Test fun cefMixedCase() = assertTrue(RuntimeProfiles.needsCef(listOf("LIBCEF.Dll")))
    @Test fun qtCefMixedCase() = assertTrue(RuntimeProfiles.needsCef(listOf("QcefView.DLL")))
    @Test fun cefBackupIgnored() = assertFalse(RuntimeProfiles.needsCef(listOf("libcef.dll.old")))
    @Test fun cefSuffixIgnored() = assertFalse(RuntimeProfiles.needsCef(listOf("altqcefview.dll")))
    @Test fun cefNoImports() = assertFalse(RuntimeProfiles.needsCef(emptyList()))
    @Test fun cefAlongsideDirect3d() = assertTrue(RuntimeProfiles.needsCef(listOf("d3d11.dll","libcef.dll")))
    @Test fun direct3dAlone() = assertFalse(RuntimeProfiles.needsCef(listOf("dxgi.dll","d3d12.dll")))
    @Test fun hidIdempotent() = assertEquals(28, RuntimeProfiles.withAutoHid("auto",28,listOf("hid.dll")))
    @Test fun noSysActivation() = assertEquals(0, RuntimeProfiles.withAutoHid("auto",0,listOf("driver.sys")))
    @Test fun noDllPrefix() = assertEquals(0, RuntimeProfiles.withAutoHid("auto",0,listOf("hid.dll.bak")))
    @Test fun invalidMaskRejected() = assertTrue(runCatching { RuntimeProfiles.withAutoHid("auto",32,emptyList()) }.isFailure)
    private fun env(mask: Int) = mutableMapOf("VIGIL_OPT" to "gpu.astc=1;he.driver=1",
        "VIGIL_SHARED_EVENTS" to "1","VIGIL_HID_REPORTS" to "1").also { ProfileEnv.apply(it,mask) }
    @Test fun cefLeavesHostOff() = assertTrue("he.driver=0" in env(24).getValue("VIGIL_OPT"))
    @Test fun hidDropsStaleSharing() = assertFalse(env(4).containsKey("VIGIL_SHARED_EVENTS"))
    @Test fun fullPreservesGraphics() = assertTrue("gpu.astc=1" in env(31).getValue("VIGIL_OPT"))
    @Test fun fullDoesNotForceTrace() = assertTrue(env(31).keys.none { it in setOf("VIGIL_HISTORY","VIGIL_TRACE") })
}
